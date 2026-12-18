#include "lab/collapse.h"
#include "agent_internal.h"
#include "lab/nonlinear.h"
#include "lab/nonlinear_shell.h"
#include "lab/reduced_structural.h"
#include "lab/structural_metrics.h"
#include "lab/cross_fidelity.h"
#include "lab/submodel.h"
#include "lab/mode_tracking.h"
#include "internal.h"
#include "lab/platform.h"
#include <math.h>
#include <limits.h>
#include <inttypes.h>
#include <string.h>
#include <sys/stat.h>
#include <errno.h>
#include <stdlib.h>
static bool idarg(const LabJson *j,unsigned a,const char *key,LabId *id){return lab_json_id(j,lab_json_get(j,a,key),id);}
static const char *solver_name(unsigned v){return v==LAB_NONLINEAR_SOLVER_DIRECT?"direct_skyline_ldlt":v==LAB_NONLINEAR_SOLVER_ITERATIVE?"iterative_minres_ic0":"auto";}
/* JSON numbers cannot be NaN or infinite: those are written as null. */
static void jnum(LabJsonWriter *w,double v){if(isfinite(v))lab_json_write(w,"%.17g",v);else lab_json_write(w,"null");}
static const char *branch_status_name(unsigned v){return v==1?"OK":v==2?"SUSPECT":v==3?"FAILED":"NOT_REQUESTED";}
/* Phase 23H: arc-length path following. Everything needed to draw the equilibrium curve and to audit the classification of each critical point. */
static void arc_summary(LabJsonWriter *w,const LabNonlinearResult *r){
 lab_json_write(w,"{\"load_scale\":%.17g,\"arc_length_total\":%.17g,\"final_branch\":%u,\"critical_point_count\":%u,\"target_error\":%.17g,",r->arc_load_scale,r->arc_length_total,r->final_branch,r->critical_point_count,r->arc_target_error);
 lab_json_write(w,"\"norm\":\"RMS over the nodes of (translation / bounding-box diagonal) and rotation (rad), plus (load factor / load_scale); dimensionless\",\"sign_rule\":\"continuity with the previous secant, never the sign of the determinant\",\"constraint\":\"Riks normal plane through the predicted point (pseudo-arclength), linear in the correction\",");
 lab_json_write(w,"\"counters\":{\"factorizations\":%u,\"cutbacks\":%u,\"pivot_step_changes\":%u,\"jump_rejections\":%u,\"turn_rejections\":%u,\"unknown_inertia_points\":%u,\"localization_probes\":%u,\"target_probes\":%u},",r->arc_factorizations,r->arc_cutbacks,r->arc_pivot_step_changes,r->arc_jump_rejections,r->arc_turn_rejections,r->arc_unknown_points,r->arc_probes,r->arc_target_probes);
 lab_json_write(w,"\"thresholds\":{\"rho\":%.17g,\"near_degenerate_steps\":2,\"step_jump\":0.5,\"tangent_turn_cosine\":0.5},\"branches\":[",LAB_CRITICAL_RHO_THRESHOLD);
 for(unsigned b=0;b<r->branch_count&&b<LAB_ARC_BRANCH_LIMIT;b++){const LabNonlinearBranch *v=r->branches+b;
  lab_json_write(w,"%s{\"branch\":%u,\"role\":\"%s\",\"status\":\"%s\",\"points\":%u,\"termination\":\"%s\",\"arc_length\":%.17g,",b?",":"",b,b==0?"fundamental":b==1?"secondary along +mode":"secondary along -mode",b==0?"OK":branch_status_name(v->status),v->points,lab_nonlinear_termination_name(v->termination),v->arc_length);
  lab_json_write(w,"\"switch\":{\"attempts\":%u,\"xi\":",v->attempts);jnum(w,v->xi);lab_json_write(w,",\"distance_from_fundamental\":");jnum(w,v->distance);lab_json_write(w,",\"amplitude_ratio\":");jnum(w,v->amplitude);
  lab_json_write(w,",\"lambda_start\":");jnum(w,v->lambda_start);lab_json_write(w,",\"negative_eigenvalues_expected\":");if(v->negative_expected==UINT_MAX||!v->attempts)lab_json_write(w,"null");else lab_json_write(w,"%u",v->negative_expected);
  lab_json_write(w,",\"negative_eigenvalues_observed\":");if(v->negative_observed==UINT_MAX||!v->attempts)lab_json_write(w,"null");else lab_json_write(w,"%u",v->negative_observed);lab_json_write(w,"}}");}
 lab_json_write(w,"],\"critical_points\":[");
 for(unsigned k=0;k<r->critical_point_count;k++){const LabNonlinearCriticalPoint *c=r->critical_points+k;
  lab_json_write(w,"%s{\"index\":%u,\"branch\":%u,\"type\":\"%s\",\"tests_agree\":%s,\"negative_eigenvalues_before\":%u,\"negative_eigenvalues_after\":%u,",k?",":"",k,c->branch,lab_critical_kind_name(c->kind),c->tests_agree?"true":"false",c->negative_lo,c->negative_hi);
  lab_json_write(w,"\"load_factor\":");jnum(w,c->lambda_critical);lab_json_write(w,",\"load_factor_extremum\":");jnum(w,c->lambda_extremum);lab_json_write(w,",\"load_factor_lower\":");jnum(w,c->lambda_lo);lab_json_write(w,",\"load_factor_upper\":");jnum(w,c->lambda_hi);
  lab_json_write(w,",\"arc_length\":");jnum(w,c->s_critical);lab_json_write(w,",\"arc_length_lower\":");jnum(w,c->s_lo);lab_json_write(w,",\"arc_length_upper\":");jnum(w,c->s_hi);
  lab_json_write(w,",\"increment_lower\":");if(c->index_lo==UINT_MAX)lab_json_write(w,"null");else lab_json_write(w,"%u",c->index_lo);lab_json_write(w,",\"increment_upper\":%u,",c->index_hi);
  lab_json_write(w,"\"localization\":{\"probes\":%u,\"unconverged_probes\":%u,\"unknown_probes\":%u,\"tolerance_met\":%s,\"relative_width\":",c->probes,c->unconverged_probes,c->unknown_probes,c->tolerance_met?"true":"false");jnum(w,c->relative_width);
  lab_json_write(w,",\"detecting_step\":");jnum(w,c->step_arc);lab_json_write(w,"},\"tests\":{\"algebraic\":{\"rho_lower\":");jnum(w,c->rho_lo);lab_json_write(w,",\"rho_upper\":");jnum(w,c->rho_hi);
  lab_json_write(w,",\"definition\":\"|phi.F_ref| / (||phi||_W ||F_ref||_{W^-1}) with K phi = mu W phi\"},\"geometric\":{\"sign_change_of_dlambda_ds\":");
  if(c->flip<0)lab_json_write(w,"null");else lab_json_write(w,"%s",c->flip?"true":"false");lab_json_write(w,",\"dlambda_ds_lower\":");jnum(w,c->tangent_load_lo);lab_json_write(w,",\"dlambda_ds_upper\":");jnum(w,c->tangent_load_hi);
  lab_json_write(w,"},\"inertia\":{\"change\":%u}},\"eigenvalues\":{\"mu_lower\":",c->negative_hi>c->negative_lo?c->negative_hi-c->negative_lo:c->negative_lo-c->negative_hi);jnum(w,c->mu_lo);lab_json_write(w,",\"mu_upper\":");jnum(w,c->mu_hi);
  lab_json_write(w,",\"second_lower\":");jnum(w,c->mu_second_lo);lab_json_write(w,",\"second_upper\":");jnum(w,c->mu_second_hi);lab_json_write(w,",\"ritz_residual\":");jnum(w,c->ritz_residual);
  lab_json_write(w,",\"near_degenerate\":%s,\"degeneracy_unknown\":%s,\"predicted_distance_to_next_in_steps\":",c->near_degenerate?"true":"false",c->degeneracy_unknown?"true":"false");jnum(w,c->predicted_distance);
  lab_json_write(w,"},\"quadratic_coefficient\":");jnum(w,c->quadratic_coefficient);lab_json_write(w,",\"growth_lower\":");jnum(w,c->growth_lo);lab_json_write(w,",\"growth_upper\":");jnum(w,c->growth_hi);
  lab_json_write(w,",\"mode\":");if(c->mode_stored)lab_json_write(w,"{\"stored\":true,\"index\":%u,\"command\":\"structural.result.critical_mode\"}",c->mode_index);else lab_json_write(w,"null");lab_json_write(w,"}");}
 lab_json_write(w,"]}");
}
/* Stability evidence of a load-controlled path: inertia of the reduced tangent at every accepted equilibrium. */
static void stability_summary(LabJsonWriter *w,const LabNonlinearResult *r){
 const bool whole=lab_nonlinear_termination_complete(r->termination)&&r->complete;   /* COMPLETE, or an arc-length run that ended by a requested stop */
 const char *state=!r->inertia_available||r->unknown_increments?"UNVERIFIED":r->termination==LAB_NONLINEAR_TERMINATION_CRITICAL_POINT?"STOPPED_AT_CRITICAL_POINT":!whole?"PARTIAL_PATH":r->unstable_increments?"UNSTABLE_INCREMENTS_PRESENT":"ALL_ACCEPTED_INCREMENTS_STABLE";
 lab_json_write(w,"{\"solver\":\"%s\",\"solver_requested\":\"%s\",\"inertia_available\":%s,\"stability_verified\":%s,\"stable_path\":%s,\"summary\":\"%s\",\"policy\":\"%s\",\"policy_applied\":%s,\"termination\":\"%s\",\"unstable_increments\":%u,\"unknown_increments\":%u,\"inertia_changes\":%u,",solver_name(r->solver),solver_name(r->solver_requested),r->inertia_available?"true":"false",r->inertia_available&&!r->unknown_increments?"true":"false",r->inertia_available&&!r->unknown_increments&&!r->unstable_increments&&whole?"true":"false",state,r->stability_policy==LAB_STABILITY_POLICY_CONTINUE_FLAGGED?"continue_flagged":"stop_at_critical",r->inertia_available?"true":"false",lab_nonlinear_termination_name(r->termination),r->unstable_increments,r->unknown_increments,r->inertia_changes);
 lab_json_write(w,"\"direct_profile_entries\":%zu,\"direct_bytes\":%zu,\"direct_height\":%zu,\"solver_note\":",r->direct_profile_entries,r->direct_bytes,r->direct_height);lab_json_quote(w,r->solver_note);
 lab_json_write(w,",\"stability_depends_on_control\":\"inertia is that of the reduced tangent with constrained and prescribed DOFs held; a load-controlled equilibrium may be stable under displacement control\",\"critical_point\":");
 if(!r->critical_found)lab_json_write(w,"null");
 else{const LabNonlinearCritical *c=&r->critical;lab_json_write(w,"{\"kind\":\"inertia_change\",\"nature\":\"%s\",\"segment\":%u,\"load_factor_lower\":%.17g,\"load_factor_upper\":%.17g,\"negative_eigenvalues_lower\":%u,\"negative_eigenvalues_upper\":%u,\"quasi_null_pivots_upper\":%u,\"progress_lower\":%.17g,\"progress_upper\":%.17g,\"displacement_factor_lower\":%.17g,\"displacement_factor_upper\":%.17g,\"relative_width\":%.17g,\"tolerance\":%.17g,\"tolerance_met\":%s,\"probes\":%u,\"unconverged_probes\":%u,\"capacity_exhausted\":%s}",r->control==LAB_NONLINEAR_CONTROL_ARC_LENGTH&&r->critical_point_count?lab_critical_kind_name(r->critical_points[0].kind):"not classified (limit point or bifurcation requires arc-length analysis)",c->segment,c->load_lo,c->load_hi,c->negative_lo,c->negative_hi,c->quasi_null_hi,c->progress_lo,c->progress_hi,c->displacement_lo,c->displacement_hi,c->relative_width,c->tolerance,c->tolerance_met?"true":"false",c->probes,c->unconverged_probes,c->capacity_exhausted?"true":"false");}
 lab_json_write(w,"}");
}
/* Phase 25A: what a layered J2 shell path established, in the words of the collapse requirement (docs/COLLAPSE_REQUIREMENT.md): the first yield, the first event and the collapse load factor (or the lower bound),
   the energy balance and the diagnostics of the declared simplifications. */
static void plasticity_summary(LabJsonWriter *w,const LabStructuralResult *result){
 const LabNonlinearResult *r=result->nonlinear;LabCollapse c;const bool have=!lab_collapse_of(result,&c).code;
 lab_json_write(w,"{\"model\":\"layered plane-stress J2, isotropic hardening, large rotations with small corotational strains; transverse shear and drilling elastic\",\"layers\":%u,\"through_thickness_rule\":\"Gauss-Lobatto, both surfaces included\"",r->shell_layers);
 lab_json_write(w,",\"maximum_equivalent_plastic_strain\":");jnum(w,r->maximum_plastic_strain);
 lab_json_write(w,",\"plastic_work_J\":");jnum(w,r->plastic_work);lab_json_write(w,",\"dissipation_J\":");jnum(w,r->dissipation);lab_json_write(w,",\"hardening_energy_J\":");jnum(w,r->hardening_energy);
 lab_json_write(w,",\"maximum_total_strain\":");jnum(w,r->maximum_total_strain);lab_json_write(w,",\"total_strain_field\":%.17g",LAB_SHELL_STRAIN_FIELD);
 lab_json_write(w,",\"transverse_shear_ratio\":");jnum(w,r->shear_ratio);lab_json_write(w,",\"transverse_shear_note\":\"sqrt(3) x 1.5 Q / t over the initial yield stress, the largest element: how much the elastic transverse shear would matter\"");
 lab_json_write(w,",\"corner_points\":%u,\"displacement_planes\":%u,\"collapse\":",r->plastic_corner_points,r->plastic_displacement_planes);
 if(!have){lab_json_write(w,"null}");return;}
 lab_json_write(w,"{\"event\":\"%s\",\"event_confirmed\":%s,\"collapse_load_factor\":",lab_collapse_event_name(c.event),c.event_confirmed?"true":"false");jnum(w,c.collapse_load);
 lab_json_write(w,",\"lower_bound\":%s,\"event_bracket\":[",c.lower_bound?"true":"false");jnum(w,c.event_low);lab_json_write(w,",");jnum(w,c.event_high);
 lab_json_write(w,"],\"first_yield_load_factor\":");if(c.yielded)jnum(w,c.yield_load);else lab_json_write(w,"null");
 lab_json_write(w,",\"first_yield_bracket\":[");jnum(w,c.yield_load_low);lab_json_write(w,",");jnum(w,c.yield_load_high);
 lab_json_write(w,"],\"load_factor_reached\":");jnum(w,c.load_reached);lab_json_write(w,",\"load_factor_stable\":");jnum(w,c.load_stable);
 lab_json_write(w,",\"stability_unknown\":%s,\"ductility\":{\"allowable_plastic_strain\":",c.stability_unknown?"true":"false");jnum(w,c.plastic_limit);
 lab_json_write(w,",\"reached\":%s,\"load_factor\":",c.ductility_reached?"true":"false");if(c.ductility_reached)jnum(w,c.ductility_load);else lab_json_write(w,"null");
 lab_json_write(w,"},\"plastic_strain_at_collapse\":");jnum(w,c.kappa_at_collapse);lab_json_write(w,",\"total_strain_at_collapse\":");jnum(w,c.strain_at_collapse);lab_json_write(w,",\"transverse_shear_ratio_at_collapse\":");jnum(w,c.shear_ratio_at_collapse);
 lab_json_write(w,",\"energy_balance\":");jnum(w,c.energy_balance);lab_json_write(w,",\"energy_balance_note\":\"|external work - elastic energy - plastic work| / the larger of the external work and elastic energy + plastic work\"");
 lab_json_write(w,",\"path_complete\":%s,\"stalled\":%s,\"meaning\":\"the load factor of the first of a limit point, a loss of stability or the plastic strain reaching its allowable; without an event it is the largest load reached while stable, a lower bound for this discretization\"}}",c.path_complete?"true":"false",c.stalled?"true":"false");
}
static void nonlinear_summary(LabJsonWriter *w,const LabStructuralResult *result){
 const LabNonlinearResult *r=result->nonlinear;
 if(!r){lab_json_write(w,"null");return;}
 unsigned newton=0,searches=0;for(size_t i=0;i<r->increment_count;i++){newton+=r->increments[i].iterations;searches+=r->increments[i].line_searches;}
 const LabNonlinearIncrement *last=r->increments+r->increment_count-1;
 lab_json_write(w,"{\"version\":%u,\"complete\":%s,\"geometry\":\"%s\",\"accepted\":%u,\"rejected\":%u,\"newton_iterations\":%u,\"line_searches\":%u,\"force_residual\":%.17g,\"displacement_correction\":%.17g,\"maximum_equivalent_plastic_strain\":%.17g,\"plastic_work_J\":%.17g,\"dissipation_J\":%.17g,\"plastic_heat_J\":%.17g,\"external_work_J\":%.17g,\"contact_energy_J\":%.17g,\"work_residual_J\":%.17g,\"minimum_J\":%.17g,\"quadrature_points_per_element\":%u,\"mesh_verification\":\"separate refinement evidence required\",\"formulation_version\":%u,\"membrane_energy_J\":%.17g,\"bending_energy_J\":%.17g,\"shear_energy_J\":%.17g,\"drilling_energy_J\":%.17g,\"load_semantics\":\"%s\",\"stress_frame\":\"%s\",\"minimum_J_definition\":\"%s\",\"termination\":\"%s\",\"stability\":",r->version,r->complete?"true":"false",r->formulation==1?"corotational MITC4 v1":r->geometric?"total Lagrangian elastic":"small strain",r->accepted,r->rejected,newton,searches,last->residual,last->correction,r->maximum_plastic_strain,r->plastic_work,r->dissipation,r->plastic_heat,r->external_work,r->contact_energy,r->energy_residual,r->minimum_jacobian,r->quadrature,r->formulation,r->membrane_energy,r->bending_energy,r->shear_energy,r->drilling_energy,r->formulation==1?"dead reference forces; shell applied couples and offsets unsupported":"solid load and thermal path",r->formulation==1?"current corotating element frame":"global Cartesian",r->formulation==1?"minimum current/reference projected corner area ratio":"minimum deformation determinant",lab_nonlinear_termination_name(r->termination));
 stability_summary(w,r);
 lab_json_write(w,",\"control\":\"%s\",\"arc_length\":",r->control==LAB_NONLINEAR_CONTROL_ARC_LENGTH?"arc_length":"path");
 if(r->control==LAB_NONLINEAR_CONTROL_ARC_LENGTH)arc_summary(w,r);else lab_json_write(w,"null");
 lab_json_write(w,",\"plasticity\":");if(r->shell_layers)plasticity_summary(w,result);else lab_json_write(w,"null");
 lab_json_write(w,"}");
}
void lab_agent_spd_evidence(LabJsonWriter *w,const LabSpdEvidence *e){
 const LabSpdFactorEvidence *f=&e->factor;const LabPcgEvidence *c=&e->pcg;
 lab_json_write(w,"{\"requested\":%u,\"selected\":%u,\"fallbacks\":%u,\"solves\":%u,\"scaled\":%s,\"reordered\":%s,\"assembly_reused\":%s,\"reused\":%s,\"warm_start\":%s,\"factor_attempts\":%u,\"shift\":%.17g,\"drop_tolerance\":%.17g,\"factor_entries\":%zu,\"diagonal_min\":%.17g,\"diagonal_max\":%.17g,\"scale_min\":%.17g,\"scale_max\":%.17g,\"pivot_min\":%.17g,\"pivot_max\":%.17g,\"setup_seconds\":%.17g,\"iterations\":%u,\"true_residual\":%.17g,\"residual_checks\":%u,\"residual_replacements\":%u,\"outcome\":%u",e->requested,e->selected,e->fallbacks,e->solves,e->scaled?"true":"false",e->reordered?"true":"false",e->assembly_reused?"true":"false",e->reused?"true":"false",e->warm_start?"true":"false",f->attempts,f->shift,f->drop_tolerance,f->entries,f->diagonal_min,f->diagonal_max,f->scale_min,f->scale_max,f->pivot_min,f->pivot_max,f->setup_seconds,c->iterations,c->residual,c->true_residual_checks,c->residual_replacements,c->outcome);lab_json_write(w,",\"ic_attempts\":%u,\"ic_shift\":%.17g,\"bandwidth_before\":%zu,\"bandwidth_after\":%zu,\"attempts\":[",e->ic_attempts,e->ic_shift,f->bandwidth_before,f->bandwidth_after);for(unsigned i=0;i<e->attempt_count;i++){const LabSpdAttempt *a=e->attempts+i;lab_json_write(w,"%s{\"policy\":%u,\"outcome\":%u,\"iterations\":%u,\"shift\":%.17g,\"residual\":%.17g}",i?",":"",a->policy,a->outcome,a->iterations,a->shift,a->residual);}lab_json_write(w,"]}");
}
static void summary(LabJsonWriter *w,const LabStructuralResult *r,size_t id){const LabFemDiagnostics *d=&r->diagnostics;lab_json_write(w,"{\"id\":\"%zu\",\"study\":\"%" PRIu64 "\",\"revision\":\"%" PRIu64 "\",\"mesh_hash\":\"%" PRIu64 "\",\"complete\":%s,\"termination\":\"%s\",\"model_version\":1,\"solver_version\":%u,\"mesher_version\":%u,\"nodes\":%zu,\"elements\":%zu,\"dofs\":%zu,\"constrained\":%zu,\"nonzeros\":%zu,\"iterations\":%u,\"residual\":%.17g,\"equilibrium\":%.17g,\"mass_kg\":%.17g,\"maximum_displacement_m\":%.17g,\"maximum_von_mises_Pa\":%.17g,\"strain_energy_J\":%.17g,\"minimum_quality\":%.17g,\"warnings\":%u,\"modes\":%u,\"stress_recovery\":\"%s\"",id,r->study,r->revision,lab_structural_mesh_hash(r),!r->nonlinear||r->nonlinear->complete?"true":"false",lab_nonlinear_termination_name(r->nonlinear?r->nonlinear->termination:LAB_NONLINEAR_TERMINATION_COMPLETE),LAB_FEM_SOLVER_VERSION,r->mesher_version?r->mesher_version:(r->reduced?3u:LAB_FEM_MESHER_VERSION),lab_structural_node_count(r),lab_structural_element_count(r),d->dofs,d->constrained,d->nonzeros,d->iterations,d->residual,d->equilibrium,d->mass,d->maximum_displacement,d->maximum_stress,d->strain_energy,(r->reduced?r->reduced->mesh.minimum_quality:r->mesh.minimum_quality),d->warnings,r->mode_count,r->reduced?(r->reduced->mesh.representation==1?"beam section axial+bending normal stress estimate":"shell centroid top/bottom plane stress; raw resultants available"):r->nonlinear?"quadrature-weighted summary; raw_nonlinear_quadrature is authoritative":"raw centroid; T10 quadrature available");lab_json_write(w,",\"memory_estimate_bytes\":%.0f,\"memory_budget_bytes\":%.0f,\"idealization\":%u,\"buckling\":%s,\"model_verified\":false,\"warning_messages\":[",lab_structural_estimate_bytes(lab_structural_node_count(r),lab_structural_element_count(r),d->nonzeros,3),r->memory_budget_bytes,r->reduced?r->reduced->mesh.representation:0,r->reduced&&r->reduced->buckling?"true":"false");bool first=true;for(unsigned bit=1;bit<=LAB_FEM_SECTION_MISMATCH;bit<<=1)if(d->warnings&bit){if(!first)lab_json_write(w,",");first=false;lab_json_quote(w,lab_fem_warning(bit));}lab_json_write(w,"]");
 if(r->dynamic){const LabDynamicResult *h=r->dynamic;   /* Phase 25B: transient dynamics; the fields above are those of the peak step */
  lab_json_write(w,",\"dynamic\":{\"method\":\"Newmark average acceleration\",\"steps\":%zu,\"dt_s\":%.17g,\"function\":%u,\"mass_damping\":%.17g,\"stiffness_damping\":%.17g,\"peak_step\":%u,\"peak_time_s\":%.17g,\"peak_displacement_m\":%.17g,\"energy_residual\":%.17g,\"final_work_J\":%.17g,\"final_dissipated_J\":%.17g,\"solver_iterations\":%u,\"factor_seconds\":%.17g,\"step_seconds\":%.17g}",
   h->steps-1,h->dt,h->function,h->mass_damping,h->stiffness_damping,h->peak_step,h->peak_time,h->peak_displacement,h->energy_residual,h->work[h->steps-1],h->dissipated[h->steps-1],h->solver_iterations,h->factor_seconds,h->step_seconds);}if(r->reduced)lab_json_write(w,",\"idealization_evidence\":{\"span_to_section_depth\":%.17g,\"warnings\":%u,\"scope\":\"prismatic idealization; review local connections, thickness stress and open-section warping; buckling is not collapse\"}",r->reduced->slenderness,r->reduced->warnings);lab_json_write(w,",\"compute\":");lab_agent_compute_metadata(w,&r->compute);lab_json_write(w,",\"nonlinear\":");nonlinear_summary(w,r);lab_json_write(w,",\"fluid_source\":");lab_agent_fluid_source(w,&r->fluid_source);lab_json_write(w,",\"solver\":");lab_agent_spd_evidence(w,&r->solver);lab_json_write(w,",\"timing\":{\"mesh\":%.17g,\"assembly\":%.17g,\"linear\":%.17g,\"recovery\":%.17g}}",d->mesh_seconds,d->assembly_seconds,d->linear_seconds,d->recovery_seconds);}
static void evidence(LabJsonWriter *w,const LabNumericalEvidence *e){
 lab_json_write(w,"{\"version\":%u,\"confidence\":",e->version);lab_json_quote(w,lab_numerical_confidence_name(e->confidence));lab_json_write(w,",\"trend\":");lab_json_quote(w,lab_convergence_trend_name(e->trend));lab_json_write(w,",\"criterion_met\":%s,\"warnings\":%u,\"termination\":\"%s\",\"path_complete\":%s,\"extrapolation_available\":%s,\"order_stable\":%s",e->criterion_met?"true":"false",e->warnings,lab_nonlinear_termination_name(e->path_complete?LAB_NONLINEAR_TERMINATION_COMPLETE:LAB_NONLINEAR_TERMINATION_CRITICAL_POINT),e->path_complete?"true":"false",e->extrapolation_available?"true":"false",e->order_stable?"true":"false");
 if(e->extrapolation_available){lab_json_write(w,",\"observed_order\":%.17g,\"extrapolated_value\":%.17g,\"estimated_error\":%.17g,\"gci_absolute\":%.17g",e->observed_order,e->extrapolated_value,e->estimated_error,e->gci_absolute);if(e->gci_relative_available)lab_json_write(w,",\"gci_relative\":%.17g",e->gci_relative);}
 lab_json_write(w,",\"warning_messages\":[");bool first=true;for(unsigned bit=1;bit<=32768;bit<<=1)if(e->warnings&bit){if(!first)lab_json_write(w,",");first=false;lab_json_quote(w,lab_verification_warning(bit));}lab_json_write(w,"]}");
}
static void values(LabJsonWriter *w,const double *v,size_t n){lab_json_write(w,"[");for(size_t i=0;i<n;i++)lab_json_write(w,"%s%.17g",i?",":"",v[i]);lab_json_write(w,"]");}
/* Conservative comparison of frozen definitions. Equal resultants alone do not
   establish equal boundary/load distributions or idealization applicability. */
static void cross_model_identity(const LabStructuralResult *a,const LabStructuralResult *b,bool *design,bool *boundary){
 const LabProject *x=lab_project(a->definition),*y=lab_project(b->definition);*design=true;*boundary=a->study==b->study;
#define TABLE(name,type) if(strncmp(#name,"structural_",11)&&strncmp(#name,"verification_",13)){if(x->name##_count!=y->name##_count)*design=false;else if(x->name##_count&&memcmp(x->name,y->name,x->name##_count*sizeof(type)))*design=false;}
 LAB_TABLES(TABLE)
#undef TABLE
 if(x->structural_materials_count!=y->structural_materials_count|| (x->structural_materials_count&&memcmp(x->structural_materials,y->structural_materials,x->structural_materials_count*sizeof *x->structural_materials)))*design=false;
 if(x->structural_sections_count!=y->structural_sections_count||(x->structural_sections_count&&memcmp(x->structural_sections,y->structural_sections,x->structural_sections_count*sizeof *x->structural_sections)))*design=false;
 if(x->structural_boundaries_count!=y->structural_boundaries_count||(x->structural_boundaries_count&&memcmp(x->structural_boundaries,y->structural_boundaries,x->structural_boundaries_count*sizeof *x->structural_boundaries)))*boundary=false;
 if(x->structural_loads_count!=y->structural_loads_count||x->structural_bcs_count!=y->structural_bcs_count||x->structural_regions_count!=y->structural_regions_count)*boundary=false;
 else {
  for(size_t i=0;i<x->structural_loads_count;i++)if(memcmp(x->structural_loads+i,y->structural_loads+i,sizeof *x->structural_loads))*boundary=false;
  for(size_t i=0;i<x->structural_regions_count;i++)if(memcmp(x->structural_regions+i,y->structural_regions+i,sizeof *x->structural_regions))*boundary=false;
  for(size_t i=0;i<x->structural_bcs_count;i++){LabStructuralBC u=x->structural_bcs[i],v=y->structural_bcs[i];if(u.rx||u.ry||u.rz||v.rx||v.ry||v.rz)*boundary=false;u.mask&=7;v.mask&=7;if(memcmp(&u,&v,sizeof u))*boundary=false;}
 }
}
static bool vec3_arg(const LabJson *j,unsigned a,const char *key,double out[3]){unsigned v=lab_json_get(j,a,key);if(!v||j->nodes[v].type!=LJ_ARRAY)return false;unsigned k=0;for(unsigned n=j->nodes[v].child;n;n=j->nodes[n].next){if(k==3||!lab_json_number(j,n,out+k)||!isfinite(out[k])||fabs(out[k])>1e9)return false;k++;}return k==3;}
static void fidelity_json(LabJsonWriter *w,const LabCrossFidelity *c){
 const char *model[3]={"beam","shell","solid"},*pair[3]={"shell_vs_beam","solid_vs_shell","solid_vs_beam"};
 lab_json_write(w,"{\"scope\":");lab_json_quote(w,c->scope);
 lab_json_write(w,",\"equivalence_preconditions_satisfied\":%s,\"idealization_mismatches\":%u,\"unexplained_differences\":%u,\"statement\":",c->preconditions_satisfied?"true":"false",c->mismatches,c->unexplained);
 lab_json_quote(w,"differences are classified per quantity and pair against declared allowances; no single error percentage and no correction factor is applied");
 lab_json_write(w,",\"quantities\":[");
 for(size_t k=0;k<c->rows;k++){const LabFidelityRow *r=c->row+k;if(k)lab_json_write(w,",");lab_json_write(w,"{\"name\":");lab_json_quote(w,r->name);lab_json_write(w,",\"unit\":");lab_json_quote(w,r->unit);lab_json_write(w,",\"note\":");lab_json_quote(w,r->note);lab_json_write(w,",\"values\":{");
  bool first=true;for(unsigned i=0;i<3;i++)if(r->available[i]){lab_json_write(w,"%s\"%s\":%.17g",first?"":",",model[i],r->value[i]);first=false;}
  lab_json_write(w,"},\"pairs\":{");first=true;
  for(unsigned i=0;i<3;i++){if(r->classification[i]==LAB_DIFF_NOT_APPLICABLE&&r->difference[i]==0&&!(r->available[i==0?LAB_FID_SHELL:LAB_FID_SOLID]&&r->available[i==1?LAB_FID_SHELL:LAB_FID_BEAM]))continue;lab_json_write(w,"%s\"%s\":{\"relative_difference\":%.17g,\"classification\":",first?"":",",pair[i],r->difference[i]);lab_json_quote(w,lab_fidelity_class_name(r->classification[i]));lab_json_write(w,",\"allowance_discretization\":%.17g,\"allowance_model\":%.17g}",r->allowance_discretization[i],r->allowance_model[i]);first=false;}
  lab_json_write(w,"}}");}
 lab_json_write(w,"],\"mode_pairs\":[");
 for(unsigned k=0;k<c->pair_count;k++){const LabModePair *p=c->pair+k;if(k)lab_json_write(w,",");
  lab_json_write(w,"{\"beam_mode\":%u,\"beam_Hz\":%.17g,\"torsion_fraction\":%.17g,\"best_mac\":%.17g,\"paired\":%s",p->beam,p->beam_hz,p->torsion_fraction,p->mac,p->paired?"true":"false");
  if(p->paired)lab_json_write(w,",\"shell_mode\":%u,\"shell_Hz\":%.17g,\"relative_difference\":%.17g",p->shell,p->shell_hz,(p->shell_hz-p->beam_hz)/p->beam_hz);
  if(!p->paired&&p->shell_hz>0)lab_json_write(w,",\"explained_by_shell_mode\":%u,\"shell_Hz\":%.17g",p->shell,p->shell_hz); /* no shape partner: the closed-form model predicts this shell mode */
  if(p->vlasov_hz>0)lab_json_write(w,",\"vlasov_uncoupled_Hz\":%.17g",p->vlasov_hz);
  lab_json_write(w,",\"classification\":");lab_json_quote(w,lab_fidelity_class_name(p->classification));lab_json_write(w,"}");}
 lab_json_write(w,"],\"open_section\":");
 if(c->open_section){lab_json_write(w,"{\"model\":\"Vlasov thin-wall closed form; explains a Beam difference, never corrects it\",\"shear_centre_offset_m\":%.17g,\"warping_length_m\":%.17g,\"length_over_warping_length\":%.17g,\"torque_about_shear_centre_Nm\":%.17g,\"tip_twist_rad\":%.17g,\"twist_displacement_at_centroid_m\":%.17g,\"observed_over_predicted\":%.17g,\"beam\":\"centroid axis, Saint-Venant torsion only, no shear-centre kinematics, no warping\"}",c->shear_centre_offset,c->warping_length,c->length_over_warping,c->torque_shell,c->twist_rad,c->twist_displacement,c->twist_explained_ratio);}
 else lab_json_write(w,"null");
 lab_json_write(w,"}");
}

static void resultant_json(LabJsonWriter *w,LabResultant v){lab_json_write(w,"{\"force_N\":[%.17g,%.17g,%.17g],\"moment_Nm\":[%.17g,%.17g,%.17g]}",v.force.x,v.force.y,v.force.z,v.moment.x,v.moment.y,v.moment.z);}
static void submodel_json(LabJsonWriter *w,const LabProject *p,const LabStructuralResult *r){
 const LabSubmodelEvidence *v=r->submodel;if(!v){lab_json_write(w,"null");return;}
 const LabStructuralSubmodel *now=lab_structural_submodel(p,v->definition),*then=lab_structural_submodel(lab_project(r->definition),v->definition);
 bool stale=!now||!then||memcmp(now,then,sizeof *now)||lab_submodel_parent_hash(p,v->global_study)!=v->global_definition_hash;
 lab_json_write(w,"{\"status\":\"%s\",\"transfer_version\":%u,\"global_study\":\"%" PRIu64 "\",\"global_revision\":\"%" PRIu64 "\",\"global_mesh_hash\":\"%" PRIu64 "\",\"global_definition_hash\":\"%" PRIu64 "\",\"transfer_hash\":\"%" PRIu64 "\",\"mapped_nodes\":%zu,\"maximum_offset_m\":%.17g,\"mapping_seconds\":%.17g,\"interfaces\":[",stale?"SUBMODEL_STALE":v->balanced?"LOCAL_UNVERIFIED":"SUPPORT_TRANSFER_INVALID",v->version,v->global_study,v->global_revision,v->global_mesh_hash,v->global_definition_hash,v->transfer_hash,v->mapped_nodes,v->maximum_offset,v->mapping_seconds);
 for(unsigned k=0;k<2;k++){lab_json_write(w,"%s{\"measured\":%s,\"local_reaction\":",k?",":"",v->interface_measured[k]?"true":"false");resultant_json(w,v->local_interface[k]);lab_json_write(w,",\"global_section\":");resultant_json(w,v->global_interface[k]);lab_json_write(w,",\"force_discrepancy\":%.17g,\"moment_discrepancy\":%.17g}",v->force_discrepancy[k],v->moment_discrepancy[k]);}
 lab_json_write(w,"],\"diagnostic_status\":");lab_json_quote(w,stale?"SUBMODEL_STALE":lab_submodel_diagnostic_status(v));
 lab_json_write(w,",\"cut_policy\":%u,\"released_dofs\":%zu,\"interface_half_reaction_work_J\":[%.17g,%.17g]",v->cut_policy,v->released_dofs,v->interface_work[0],v->interface_work[1]);
 lab_json_write(w,",\"interface_applied_traction\":[");resultant_json(w,v->interface_traction[0]);lab_json_write(w,",");resultant_json(w,v->interface_traction[1]);lab_json_write(w,"]");
 lab_json_write(w,",\"junction_projection\":{\"status\":\"%s\",\"nodes\":%zu,\"maximum_incident_branches\":%u,\"gradient_residual\":%.17g,\"maximum_correction_m\":%.17g,\"core_radius_m\":%.17g,\"validated\":false}",v->projected_nodes?"JUNCTION_PROJECTED":"JUNCTION_COMPATIBLE",v->projected_nodes,v->maximum_incident_branches,v->maximum_projection_residual,v->maximum_projection_correction,v->maximum_junction_radius);
 lab_json_write(w,",\"cut_quality\":{\"junction_nodes\":%zu,\"maximum_competing_wall_displacement_m\":%.17g,\"zone_node_fraction\":[%.17g,%.17g],\"discrete_section_actions\":[%s,%s],\"centroid_section_estimate\":[",v->junction_nodes,v->maximum_mapping_disagreement,v->cut_zone_fraction[0],v->cut_zone_fraction[1],v->discrete_interface[0]?"true":"false",v->discrete_interface[1]?"true":"false");resultant_json(w,v->centroid_interface[0]);lab_json_write(w,",");resultant_json(w,v->centroid_interface[1]);
 lab_json_write(w,"]},\"error_budget\":{\"global_discretization\":\"GLOBAL_BOUNDARY_UNCONVERGED\",\"global_model_form\":\"independent section/junction idealization comparison required\",\"local_discretization\":\"LOCAL_REFINEMENT_UNVERIFIED\",\"cut_location\":\"independent cut study required\",\"hotspot\":\"raw peak retained; separate singularity evidence required\"},\"certified\":false,\"scope\":\"cut diagnostics are not proof; independent global/local/cut/reference evidence required\"}");
}


/* Phase 23G-B: the nodal-force variant of an SCL level (conforming mesh plane) as a JSON object. */
static void nodal_json(LabJsonWriter *w,const LabStructuralResult *r,const double *line,double half_width_override){
 double thickness=sqrt(pow(line[3]-line[0],2)+pow(line[4]-line[1],2)+pow(line[5]-line[2],2));
 LabSclNodal v;LabResult st=lab_structural_scl_nodal(r,line,line+3,line+6,half_width_override>0?half_width_override:.5*thickness,&v);
 if(st.code||!v.conforming){lab_json_write(w,"{\"conforming\":false}");return;}
 lab_json_write(w,"{\"conforming\":true,\"plane\":%.17g,\"plane_offset\":%.17g,\"half_width\":%.17g,\"strip_area_m2\":%.17g,\"strip_nodes\":%u,\"membrane_vm\":%.17g,\"membrane_bending_vm\":%.17g,\"surface_vm\":[%.17g,%.17g],\"traction_m\":[%.17g,%.17g,%.17g],\"traction_b\":[%.17g,%.17g,%.17g]}",
  v.plane,v.plane_offset,v.half_width,v.gram[0],v.strip_nodes,v.membrane_vm,v.membrane_bending_vm,v.surface_vm[0],v.surface_vm[1],v.traction_m[0],v.traction_m[1],v.traction_m[2],v.traction_b[0],v.traction_b[1],v.traction_b[2]);
}
static LabResult structural_dispatch(LabAgentHost *h,AgentSession *s,const LabProject *p,const char *name,const LabJson *j,unsigned a,LabJsonWriter *w){
 LabComputeBackend backend;LabResult preference=lab_agent_compute_backend(s,j,a,&backend);if(preference.code)return preference;LabId id=0;LabResult status=lab_result(LAB_OK,0,"structural result");
 if(!strcmp(name,"structural.result.list")){lab_json_write(w,"{\"items\":[");for(size_t i=0;i<s->structural_count;i++){if(i)lab_json_write(w,",");summary(w,s->structural_runs[i],i+1);}lab_json_write(w,"]}");return status;}

 if(!strcmp(name,"structural.fidelity.compare")){
  LabFidelityRequest q={.axis=2};const char *keys[3]={"beam","shell","solid"};
  for(unsigned i=0;i<3;i++){unsigned n=lab_json_get(j,a,keys[i]);if(!n)continue;LabId rid;if(!lab_json_id(j,n,&rid)||!rid||rid>s->structural_count)return lab_result(LAB_INVALID,0,"invalid structural result ID for fidelity comparison");q.result[i]=s->structural_runs[rid-1];}
  const char *modal_keys[2]={"beam_modal","shell_modal"};
  for(unsigned i=0;i<2;i++){unsigned n=lab_json_get(j,a,modal_keys[i]);if(!n)continue;LabId rid;if(!lab_json_id(j,n,&rid)||!rid||rid>s->structural_count)return lab_result(LAB_INVALID,0,"invalid structural modal result ID for fidelity comparison");q.modal[i]=s->structural_runs[rid-1];}
  double v;unsigned n;if((n=lab_json_get(j,a,"axis"))&&(!lab_json_number(j,n,&v)||v<0||v>2||floor(v)!=v))return lab_result(LAB_INVALID,0,"axis must be 0, 1 or 2");
  if(n)q.axis=(unsigned)v;
  if((n=lab_json_get(j,a,"stress_axis"))&&(!lab_json_number(j,n,&v)||v<0||v>2||floor(v)!=v))return lab_result(LAB_INVALID,0,"stress_axis must be 0, 1 or 2");
  q.stress_axis=n?(unsigned)v:0;
  if(!vec3_arg(j,a,"section_lo",q.section_lo)||!vec3_arg(j,a,"section_hi",q.section_hi)||!vec3_arg(j,a,"stress_lo",q.stress_lo)||!vec3_arg(j,a,"stress_hi",q.stress_hi))return lab_result(LAB_INVALID,0,"explicit finite section and stress boxes required");
  LabCrossFidelity c;status=lab_cross_fidelity(&q,&c);if(status.code)return status;fidelity_json(w,&c);return status;
 }
 if(!strcmp(name,"structural.result.region")){
  if(!idarg(j,a,"id",&id)||!id||id>s->structural_count)return lab_result(LAB_NOT_FOUND,id,"structural result not found");
  const LabStructuralResult *r=s->structural_runs[id-1];
  double lo[3],hi[3],v;unsigned n;
  if(!vec3_arg(j,a,"lo",lo)||!vec3_arg(j,a,"hi",hi)||!(lo[0]<hi[0])||!(lo[1]<hi[1])||!(lo[2]<hi[2]))return lab_result(LAB_INVALID,id,"explicit non-empty finite lo/hi box required");
  unsigned axis=0,statistic=0;double percentile=95;if((n=lab_json_get(j,a,"axis"))&&(!lab_json_number(j,n,&v)||v<0||v>3||floor(v)!=v))return lab_result(LAB_INVALID,id,"axis 0..3 (3 = von Mises)");
  if(n)axis=(unsigned)v;
  if((n=lab_json_get(j,a,"statistic"))&&(!lab_json_number(j,n,&v)||v<0||v>3||floor(v)!=v))return lab_result(LAB_INVALID,id,"statistic 0 maximum, 1 mean, 2 percentile, 3 nominal support stress");
  if(n)statistic=(unsigned)v;
  if((n=lab_json_get(j,a,"percentile"))&&(!lab_json_number(j,n,&v)||v<50||v>100))return lab_result(LAB_INVALID,id,"percentile 50..100");
  if(n)percentile=v;
  /* Stress and displacement are independent views of the same explicit box: a thin node slab has nodes but no element centroid. */
  LabStressRegion region;LabResult stress=lab_structural_stress_region(r,axis,statistic,percentile,lo,hi,&region);
  double mean=0;uint64_t nodes=0;LabResult displacement=axis<3?lab_structural_region_displacement(r,axis,lo,hi,&mean,&nodes):lab_result(LAB_INVALID,id,"displacement axis 0..2");
  if(stress.code&&displacement.code)return stress.code!=LAB_REFERENCE_MISSING?stress:lab_result(LAB_REFERENCE_MISSING,id,"region contains neither an element centroid nor a massive node");
  lab_json_write(w,"{\"semantics\":\"RAW centroid regional statistics; global VM peak also includes solid quadrature; no smoothing or excluded peak; statistic 3 extrapolates the RAW slab envelope to the support station\",\"component\":");lab_json_quote(w,axis==3?"von_mises":axis==0?"normal_X":axis==1?"normal_Y":"normal_Z");
  if(!stress.code){
   lab_json_write(w,",\"statistic\":%u,\"value_Pa\":%.17g,\"region\":{\"elements\":%" PRIu64 ",\"measure\":%.17g,\"maximum_Pa\":%.17g,\"mean_Pa\":%.17g,\"percentile95_Pa\":%.17g,\"maximum_position_m\":[%.17g,%.17g,%.17g]},\"global_raw_peak\":{\"Pa\":%.17g,\"position_m\":[%.17g,%.17g,%.17g],\"origin\":",statistic,region.value,region.elements,region.measure,region.maximum,region.mean,region.percentile95,region.peak.x,region.peak.y,region.peak.z,region.raw_peak,region.raw_peak_position.x,region.raw_peak_position.y,region.raw_peak_position.z);
   lab_json_quote(w,lab_peak_origin_name(region.raw_peak_origin));lab_json_write(w,",\"inside_region\":%s}",region.raw_peak_position.x>=lo[0]&&region.raw_peak_position.x<=hi[0]&&region.raw_peak_position.y>=lo[1]&&region.raw_peak_position.y<=hi[1]&&region.raw_peak_position.z>=lo[2]&&region.raw_peak_position.z<=hi[2]?"true":"false");
   if(statistic==3)lab_json_write(w,",\"nominal_support\":{\"station_m\":%.17g,\"fit_relative_rms\":%.17g,\"slabs\":%u,\"semantics\":\"straight-line fit of the RAW per-slab envelope, evaluated at the support station\"}",region.extrapolation_station,region.fit_residual,region.fit_slabs);
  }else lab_json_write(w,",\"region\":{\"elements\":0}");
  double indicator;if(r->reduced&&r->reduced->mesh.representation==2&&!lab_shell_recovery_error(r,&indicator).code)lab_json_write(w,",\"recovery_error_indicator\":%.17g",indicator);
  if(!displacement.code)lab_json_write(w,",\"displacement\":{\"axis\":%u,\"mass_weighted_mean_m\":%.17g,\"nodes\":%" PRIu64 "}",axis,mean,nodes);
  lab_json_write(w,"}");return status;
 }
 if(!strcmp(name,"structural.result.compare")){LabId b;if(!idarg(j,a,"a",&id)||!idarg(j,a,"b",&b)||!id||!b||id>s->structural_count||b>s->structural_count)return lab_result(LAB_INVALID,0,"invalid structural result IDs");const LabStructuralResult *x=s->structural_runs[id-1],*y=s->structural_runs[b-1];bool same_design,same_boundary;cross_model_identity(x,y,&same_design,&same_boundary);lab_json_write(w,"{\"same_CAD_material_section\":%s,\"equivalent_load_support_definition\":%s,\"idealization_applicability_verified\":false,\"comparison_scope\":\"same design and equivalent boundary definitions required; local load distribution and model applicability require engineering review\",\"a\":",same_design?"true":"false",same_boundary?"true":"false");summary(w,x,id);lab_json_write(w,",\"b\":");summary(w,y,b);lab_json_write(w,",\"mass_change_kg\":%.17g,\"displacement_change_m\":%.17g,\"stress_change_Pa\":%.17g,\"displacement_relative_change\":%.17g}",y->diagnostics.mass-x->diagnostics.mass,y->diagnostics.maximum_displacement-x->diagnostics.maximum_displacement,y->diagnostics.maximum_stress-x->diagnostics.maximum_stress,(y->diagnostics.maximum_displacement-x->diagnostics.maximum_displacement)/fmax(fabs(x->diagnostics.maximum_displacement),1e-30));return status;}
 if(!strcmp(name,"structural.convergence")){unsigned ids=lab_json_get(j,a,"ids");double threshold=.05;unsigned tn=lab_json_get(j,a,"threshold");if(!ids||j->nodes[ids].type!=LJ_ARRAY||(tn&&!lab_json_number(j,tn,&threshold)))return lab_result(LAB_INVALID,0,"result ID array and threshold required");const LabStructuralResult *results[16];size_t count=0;for(unsigned n=j->nodes[ids].child;n;n=j->nodes[n].next){LabId rid;if(count==16||!lab_json_id(j,n,&rid)||!rid||rid>s->structural_count)return lab_result(LAB_INVALID,0,"invalid convergence result ID");results[count++]=s->structural_runs[rid-1];}LabFemConvergence c;LabResult result=lab_structural_convergence(results,count,threshold,&c);if(result.code)return result;lab_json_write(w,"{\"converged\":%s,\"threshold\":%.17g,\"displacement_m\":",c.converged?"true":"false",c.threshold);values(w,c.displacement,c.count);lab_json_write(w,",\"relative_changes\":");values(w,c.relative_change,c.count);lab_json_write(w,",\"numerical_evidence\":");evidence(w,&c.evidence);lab_json_write(w,"}");return result;}
 if(!strcmp(name,"structural.submodel.scl.series")){
  /* Many stress classification lines of the refined local results in ONE call: per line the SCL quantities of every level and the
     NumericalEvidence of the two series the certification uses (metric 4 membrane+bending, metric 5 membrane). */
  double tolerance=.03,nodal_half_width=0;unsigned array=lab_json_get(j,a,"ids"),lines=lab_json_get(j,a,"lines"),tn=lab_json_get(j,a,"tolerance"),hn=lab_json_get(j,a,"nodal_half_width");
  if(!array||j->nodes[array].type!=LJ_ARRAY||!lines||j->nodes[lines].type!=LJ_ARRAY||(tn&&!lab_json_number(j,tn,&tolerance))||(hn&&(!lab_json_number(j,hn,&nodal_half_width)||!(nodal_half_width>=0)||nodal_half_width>1)))return lab_result(LAB_INVALID,0,"SCL series arguments");
  const LabStructuralResult *results[16];size_t count=0;for(unsigned n=j->nodes[array].child;n;n=j->nodes[n].next){LabId rid;if(count==16||!lab_json_id(j,n,&rid)||!rid||rid>s->structural_count)return lab_result(LAB_INVALID,0,"local result IDs");results[count++]=s->structural_runs[rid-1];}
  for(size_t k=0;k<count;k++){const LabSubmodelEvidence *v=results[k]->submodel;const LabStructuralSubmodel *now=v?lab_structural_submodel(p,v->definition):NULL,*then=v?lab_structural_submodel(lab_project(results[k]->definition),v->definition):NULL;if(!v||!now||!then||memcmp(now,then,sizeof *now)||lab_submodel_parent_hash(p,v->global_study)!=v->global_definition_hash)return lab_result(LAB_CONFLICT,0,"SUBMODEL_STALE: changed global or transfer definition");}
  double numbers[9*64];size_t total=0;for(unsigned n=j->nodes[lines].child;n;n=j->nodes[n].next){if(total==sizeof numbers/sizeof *numbers||!lab_json_number(j,n,numbers+total)||!isfinite(numbers[total])||fabs(numbers[total])>1e9)return lab_result(LAB_INVALID,0,"SCL lines: at most 64 lines of nine finite numbers (start, end, axial)");total++;}
  if(total%9||!total||count<3)return lab_result(LAB_INVALID,0,"SCL lines: nine numbers per line (start, end, axial) and at least three local results");
  lab_json_write(w,"{\"local_study\":\"%" PRIu64 "\",\"tolerance\":%.17g,\"transfer\":",results[0]->study,tolerance);submodel_json(w,p,results[count-1]);lab_json_write(w,",\"lines\":[");
  for(size_t line=0;line<total/9;line++){
   const double *q=numbers+9*line;lab_json_write(w,"%s{\"levels\":[",line?",":"");
   LabResult first={0};
   for(size_t k=0;k<count;k++){
    LabSclResult v;LabResult one=lab_structural_scl(results[k],q,q+3,q+6,0,&v);
    if(one.code){first=one;lab_json_write(w,"%s{\"error\":",k?",":"");lab_json_quote(w,one.message);lab_json_write(w,"}");continue;}
    const LabStructuralStudy *st=lab_structural_study(lab_project(results[k]->definition),results[k]->study);
    lab_json_write(w,"%s{\"resolution\":%.17g,\"membrane_vm\":%.17g,\"membrane_bending_vm\":%.17g,\"surface_vm\":[%.17g,%.17g],\"membrane_bending_six_component_vm\":%.17g,\"total_vm_maximum\":%.17g,\"peak_difference\":%.17g,\"peak_tensor\":%.17g,\"pieces\":%u,\"elements\":%u,\"cut_pieces\":%u,\"thickness\":%.17g,\"local_size\":%.17g,\"local_elements\":%u,\"layers\":%u,\"nodal\":",k?",":"",st->thin_layers?v.thickness/st->thin_layers:ldexp(st->size,-(int)st->refinement),v.membrane_vm,v.membrane_bending_vm,v.surface_vm[0],v.surface_vm[1],v.membrane_bending_all6_vm,v.total_vm_maximum,v.peak_difference,v.peak_tensor,v.pieces,v.elements_crossed,v.cut_pieces,v.thickness,v.local_size,v.local_elements,st->thin_layers);
    nodal_json(w,results[k],q,nodal_half_width);lab_json_write(w,"}");
   }
   lab_json_write(w,"]");
   for(unsigned metric=4;metric<=5;metric++){
    lab_json_write(w,",\"%s\":",metric==4?"membrane_bending":"membrane");
    if(first.code){lab_json_write(w,"null");continue;}
    LabVerificationStudy study;LabNumericalEvidence ev;LabResult built=lab_submodel_verify_scl(results,count,metric,q,q+3,q+6,tolerance,&study,&ev);
    if(built.code){lab_json_write(w,"{\"error\":");lab_json_quote(w,built.message);lab_json_write(w,"}");continue;}
    lab_json_write(w,"{\"levels\":[");
    for(size_t k=0;k<count;k++)lab_json_write(w,"%s{\"resolution\":%.17g,\"value\":%.17g,\"converged\":%s,\"residual\":%.17g,\"solver_tolerance\":%.17g}",k?",":"",study.levels[k].resolution,study.levels[k].value,study.levels[k].converged?"true":"false",study.levels[k].residual,study.levels[k].solver_tolerance);
    lab_json_write(w,"],\"trend\":");lab_json_quote(w,lab_convergence_trend_name(ev.trend));lab_json_write(w,",\"confidence\":");lab_json_quote(w,lab_numerical_confidence_name(ev.confidence));
    lab_json_write(w,",\"criterion_met\":%s,\"GCI_absolute\":%.17g,\"stress_evidence\":{\"status\":",ev.criterion_met?"true":"false",ev.gci_absolute);lab_json_quote(w,lab_stress_status_name(ev.stress_status));
    lab_json_write(w,",\"increment_ratio\":%.17g,\"robust_increment_ratio\":%.17g},\"evidence_verified\":%s,\"warnings\":%u}",ev.stress_ratio,ev.stress_robust_ratio,lab_evidence_verified(&study,&ev)?"true":"false",ev.warnings);
   }
   lab_json_write(w,"}");
  }
  lab_json_write(w,"]}");return status;
 }
 if(!strcmp(name,"structural.submodel.evidence")){
  double lo[3],hi[3],axial[3]={1,0,0},metric=0,tolerance=.03;unsigned array=lab_json_get(j,a,"ids"),mn=lab_json_get(j,a,"metric"),tn=lab_json_get(j,a,"tolerance"),xn=lab_json_get(j,a,"axial");if(!array||j->nodes[array].type!=LJ_ARRAY||!vec3_arg(j,a,"lo",lo)||!vec3_arg(j,a,"hi",hi)||(xn&&!vec3_arg(j,a,"axial",axial))||(mn&&!lab_json_number(j,mn,&metric))||(tn&&!lab_json_number(j,tn,&tolerance))||metric<0||metric>5||floor(metric)!=metric)return lab_result(LAB_INVALID,0,"local evidence arguments");
  const LabStructuralResult *results[16];size_t count=0;for(unsigned n=j->nodes[array].child;n;n=j->nodes[n].next){LabId rid;if(count==16||!lab_json_id(j,n,&rid)||!rid||rid>s->structural_count)return lab_result(LAB_INVALID,0,"local result IDs");results[count++]=s->structural_runs[rid-1];}
  for(size_t k=0;k<count;k++){const LabSubmodelEvidence *v=results[k]->submodel;const LabStructuralSubmodel *now=v?lab_structural_submodel(p,v->definition):NULL,*then=v?lab_structural_submodel(lab_project(results[k]->definition),v->definition):NULL;if(!v||!now||!then||memcmp(now,then,sizeof *now)||lab_submodel_parent_hash(p,v->global_study)!=v->global_definition_hash)return lab_result(LAB_CONFLICT,0,"SUBMODEL_STALE: changed global or transfer definition");}
  LabVerificationStudy study;LabNumericalEvidence ev;status=metric>=4?lab_submodel_verify_scl(results,count,(unsigned)metric,lo,hi,axial,tolerance,&study,&ev):lab_submodel_verify(results,count,(unsigned)metric,lo,hi,tolerance,&study,&ev);if(status.code)return status;lab_json_write(w,"{\"metric\":%u,\"local_study\":\"%" PRIu64 "\",\"lo\":[%.17g,%.17g,%.17g],\"hi\":[%.17g,%.17g,%.17g],\"transfer\":",(unsigned)metric,results[0]->study,lo[0],lo[1],lo[2],hi[0],hi[1],hi[2]);submodel_json(w,p,results[count-1]);lab_json_write(w,",\"numerical_evidence\":");evidence(w,&ev);lab_json_write(w,",\"evidence_verified\":%s,\"levels\":[",lab_evidence_verified(&study,&ev)?"true":"false");for(size_t k=0;k<count;k++)lab_json_write(w,"%s{\"mesh_m\":%.17g,\"value\":%.17g,\"raw_peak_Pa\":%.17g,\"balance\":%.17g,\"transfer_hash\":\"%" PRIu64 "\"}",k?",":"",study.levels[k].resolution,study.levels[k].value,study.levels[k].raw_peak,study.levels[k].balance,results[k]->submodel->transfer_hash);lab_json_write(w,"]}");return status;
 }
 if(!idarg(j,a,"id",&id))return lab_result(LAB_INVALID,0,"stable study/result ID required");
 if(!strcmp(name,"structural.submodel.solve")||!strcmp(name,"structural.solve")){double budget_mb=0;unsigned bn=lab_json_get(j,a,"memory_budget_mb");if(bn&&(!lab_json_number(j,bn,&budget_mb)||!(budget_mb>=0)||budget_mb>1e9))return lab_result(LAB_INVALID,id,"memory_budget_mb must be a number of megabytes (0: automatic)");lab_structural_set_memory_budget_mb(budget_mb);}
 if(!strcmp(name,"structural.submodel.solve")){
  LabId parent;if(!idarg(j,a,"global",&parent)||!parent||parent>s->structural_count)return lab_result(LAB_INVALID,id,"global static result ID required");
  if(AGENT_EXPERIMENTS(s)>=s->max_experiments)return lab_result(LAB_CONFLICT,id,"experiment budget exhausted");
  {LabResult gate=lab_agent_resource_gate(h,id);if(gate.code)return gate;}
  LabCadCache *cad=lab_cad_cache_create();if(!cad)return lab_result(LAB_OOM,id,"submodel CAD cache");LabStructuralResult *r=NULL;
  status=lab_submodel_solve(p,cad,id,s->structural_runs[parent-1],backend,lab_agent_compute_cancel,s,&r);lab_cad_cache_destroy(cad);
  if(!status.code){s->structural_runs[s->structural_count++]=r;status.id=s->structural_count;summary(w,r,s->structural_count);}return status;
 }
 if(!strcmp(name,"structural.section.properties")){LabSectionProperties section;double d[4];status=lab_structural_section_evaluate(p,id,&section,d);if(status.code)return status;lab_json_write(w,"{\"area_m2\":%.17g,\"Iy_m4\":%.17g,\"Iz_m4\":%.17g,\"J_m4\":%.17g,\"shear_area_y_m2\":%.17g,\"shear_area_z_m2\":%.17g,\"centroid_y_m\":%.17g,\"centroid_z_m\":%.17g,\"torsion_approximation\":%u,\"warping_supported\":false,\"beam_element_models_warping\":false,\"open_section\":",section.area,section.iy,section.iz,section.j,section.ay,section.az,section.cy,section.cz,section.torsion_approximation);if(section.warping_model)lab_json_write(w,"{\"model\":\"thin-wall midline closed form (Vlasov)\",\"shear_center_offset_y_m\":%.17g,\"shear_center_offset_z_m\":%.17g,\"warping_constant_m6\":%.17g,\"used_by_beam_element\":false,\"note\":\"analytic reference for explaining Beam versus Shell differences; the beam axis is the centroid axis with Saint-Venant torsion only\"}",section.sc_y,section.sc_z,section.cw);else lab_json_write(w,"null");lab_json_write(w,",\"dimensions_m\":");values(w,d,4);lab_json_write(w,"}");return status;}
 if(!strcmp(name,"structural.solve")||!strcmp(name,"structural.mesh.inspect")){
  if(!s->fem_cache)s->fem_cache=lab_fem_cache_create();
  if(!s->structural_workspace)s->structural_workspace=lab_structural_workspace_create();
  LabCadCache *cad=lab_cad_cache_create();if(!cad||!s->fem_cache||!s->structural_workspace){lab_cad_cache_destroy(cad);return lab_result(LAB_OOM,id,"FEM evaluation cache");}
  if(!strcmp(name,"structural.mesh.inspect")&&lab_structural_study(p,id)&&lab_structural_study(p,id)->idealization){LabReducedMesh m={0};status=lab_reduced_mesh(p,cad,id,&m);if(!status.code)lab_json_write(w,"{\"idealization\":%u,\"nodes\":%zu,\"elements\":%zu,\"dofs\":%zu,\"minimum_quality\":%.17g,\"maximum_edge_m\":%.17g,\"hash\":\"%" PRIu64 "\"}",m.representation,m.node_count,m.element_count,6*m.node_count,m.minimum_quality,m.maximum_edge,m.hash);lab_reduced_mesh_free(&m);}
  else if(!strcmp(name,"structural.mesh.inspect")){const LabFemMesh *m=NULL;status=lab_fem_cached_mesh(s->fem_cache,p,cad,id,&m);if(!status.code)lab_json_write(w,"{\"nodes\":%zu,\"elements\":%zu,\"boundary_facets\":%zu,\"minimum_volume_m3\":%.17g,\"minimum_quality\":%.17g,\"maximum_quality\":%.17g,\"minimum_edge_m\":%.17g,\"maximum_edge_m\":%.17g,\"bad_elements\":%u,\"hash\":\"%" PRIu64 "\",\"cache_builds\":%zu",m->node_count,m->element_count,m->facet_count,m->minimum_volume,m->minimum_quality,m->maximum_quality,m->minimum_edge,m->maximum_edge,m->bad_elements,m->hash,lab_fem_cache_builds(s->fem_cache));if(!status.code){LabFemQuality q;if(!lab_fem_mesh_quality(m,&q).code)lab_json_write(w,",\"thin_layers\":%u,\"aspect_ratio_max\":%.17g,\"aspect_ratio_mean\":%.17g,\"dihedral_min_deg\":%.17g,\"dihedral_max_deg\":%.17g,\"scaled_jacobian_min\":%.17g,\"minimum_altitude_m\":%.17g,\"aspect_histogram\":[%zu,%zu,%zu,%zu,%zu],\"aspect_classes\":\"<2, 2-4, 4-8, 8-16, >=16\"",lab_structural_study(p,id)->thin_layers,q.maximum_aspect,q.mean_aspect,q.minimum_dihedral,q.maximum_dihedral,q.minimum_jacobian,q.minimum_altitude,q.aspect_histogram[0],q.aspect_histogram[1],q.aspect_histogram[2],q.aspect_histogram[3],q.aspect_histogram[4]);lab_json_write(w,"}");}}
  else if(AGENT_EXPERIMENTS(s)>=s->max_experiments)status=lab_result(LAB_CONFLICT,id,"experiment budget exhausted");
  else if((status=lab_agent_resource_gate(h,id)).code){}
  else {
   const LabThermalRuntime *thermal=NULL;LabId run=0;unsigned input=lab_json_get(j,a,"thermal_experiment");if(input&&(!idarg(j,a,"thermal_experiment",&run)||!run||run>s->run_count||!lab_experiment_complete(s->runs[run-1])))status=lab_result(LAB_INVALID,id,"thermal source must be a completed experiment");
   else{if(run)thermal=lab_simulation_thermal(lab_experiment_simulation(s->runs[run-1]));LabStructuralResult *result=NULL;LabId thermal_field=0;unsigned field_arg=lab_json_get(j,a,"thermal_fem_result");if(field_arg){if(input||!idarg(j,a,"thermal_fem_result",&thermal_field)||!thermal_field||thermal_field>s->thermal_fem_count)status=lab_result(LAB_INVALID,id,"choose one valid spatial or lumped thermal source");else{const LabThermalFemResult *t=s->thermal_fem_runs[thermal_field-1];LabFemTemperatureField field={t->mesh.hash,t->mesh.node_count,t->temperature};status=lab_structural_solve_reusing(s->structural_workspace,p,cad,id,NULL,&field,backend,lab_agent_compute_cancel,s,&result);}}else status=lab_structural_solve_reusing(s->structural_workspace,p,cad,id,thermal,NULL,backend,lab_agent_compute_cancel,s,&result);if(!status.code){s->structural_runs[s->structural_count++]=result;status.id=s->structural_count;summary(w,result,s->structural_count);}}
  }
  lab_cad_cache_destroy(cad);return status;
 }
 if(!id||id>s->structural_count)return lab_result(LAB_NOT_FOUND,id,"structural result not found");
 const LabStructuralResult *r=s->structural_runs[id-1];
 if(!strcmp(name,"structural.stress.scl")){
  double a0[3],a1[3],ax[3]={1,0,0},samples=0;unsigned sn=lab_json_get(j,a,"samples"),an=lab_json_get(j,a,"axial");
  if(!vec3_arg(j,a,"start",a0)||!vec3_arg(j,a,"end",a1)||(an&&!vec3_arg(j,a,"axial",ax))||(sn&&!lab_json_number(j,sn,&samples))||samples<0||samples>4096||floor(samples)!=samples)return lab_result(LAB_INVALID,id,"SCL arguments");
  LabSclResult v;status=lab_structural_scl(r,a0,a1,ax,(unsigned)samples,&v);if(status.code)return status;
  lab_json_write(w,"{\"thickness_m\":%.17g,\"wall_frame\":{\"axial\":",v.thickness);values(w,v.axial,3);lab_json_write(w,",\"tangent\":");values(w,v.tangent,3);lab_json_write(w,",\"normal\":");values(w,v.normal,3);
  lab_json_write(w,",\"component_order\":\"t1t1,t2t2,nn,t1t2,t2n,nt1\"},\"membrane_tensor_Pa\":");values(w,v.membrane,6);lab_json_write(w,",\"bending_tensor_Pa\":");values(w,v.bending,6);
  lab_json_write(w,",\"bending_scope\":\"in-plane components only (t1t1,t2t2,t1t2); nn,t2n,nt1 are membrane-only\",\"bending_six_component_diagnostic_Pa\":");values(w,v.bending_all6,6);
  lab_json_write(w,",\"membrane_vm_Pa\":%.17g,\"surface_vm_Pa\":[%.17g,%.17g],\"membrane_bending_vm_Pa\":%.17g,\"membrane_bending_six_component_vm_Pa\":%.17g",v.membrane_vm,v.surface_vm[0],v.surface_vm[1],v.membrane_bending_vm,v.membrane_bending_all6_vm);
  lab_json_write(w,",\"peak\":{\"status\":\"NOT_ASSESSED\",\"resolution\":\"PEAK_NOT_RESOLVED: the layers across the wall resolve the linear stress, not a notch peak\",\"total_vm_maximum_Pa\":%.17g,\"difference_vm_Pa\":%.17g,\"tensor_vm_Pa\":%.17g}",v.total_vm_maximum,v.peak_difference,v.peak_tensor);
  lab_json_write(w,",\"integration\":{\"method\":\"%s\",\"samples\":%u,\"pieces\":%u,\"elements\":%u,\"cut_pieces\":%u,\"coverage\":%.17g,\"local_size_m\":%.17g,\"local_elements\":%u}}",v.method?"simpson":"exact piecewise",v.method,v.pieces,v.elements_crossed,v.cut_pieces,v.coverage,v.local_size,v.local_elements);return status;
 }
 if(!strcmp(name,"structural.stress.section")){
  double position,origin[3]={0,0,0},axis_value=0;unsigned an=lab_json_get(j,a,"axis"),pn=lab_json_get(j,a,"position"),on=lab_json_get(j,a,"origin");
  if(!pn||!lab_json_number(j,pn,&position)||(an&&!lab_json_number(j,an,&axis_value))||axis_value<0||axis_value>2||floor(axis_value)!=axis_value||(on&&!vec3_arg(j,a,"origin",origin)))return lab_result(LAB_INVALID,id,"section arguments: position (m), optional axis 0..2 and origin");
  LabSectionResultant v;status=lab_structural_section_resultant(r,(unsigned)axis_value,position,origin,&v);if(status.code)return status;
  lab_json_write(w,"{\"axis\":%u,\"position_m\":%.17g,\"force_N\":[%.17g,%.17g,%.17g],\"moment_Nm\":[%.17g,%.17g,%.17g],\"area_m2\":%.17g,\"elements\":%u,\"origin_m\":[%.17g,%.17g,%.17g],\"meaning\":\"integral of sigma e_axis and of (x - origin) x sigma e_axis over the plane; equals the external force and moment of the loads on the part with x_axis > position\"}",(unsigned)axis_value,position,v.force[0],v.force[1],v.force[2],v.moment[0],v.moment[1],v.moment[2],v.area,v.elements,origin[0],origin[1],origin[2]);return status;
 }
 if(!strcmp(name,"structural.stress.plane")){
  double position,origin[3]={0,0,0},axis_value=0;unsigned an=lab_json_get(j,a,"axis"),pn=lab_json_get(j,a,"position"),on=lab_json_get(j,a,"origin");
  if(!pn||!lab_json_number(j,pn,&position)||(an&&!lab_json_number(j,an,&axis_value))||axis_value<0||axis_value>2||floor(axis_value)!=axis_value||(on&&!vec3_arg(j,a,"origin",origin)))return lab_result(LAB_INVALID,id,"plane arguments: position (m), optional axis 0..2 and origin");
  LabPlaneResultant v;status=lab_structural_plane_resultant(r,(unsigned)axis_value,position,origin,&v);if(status.code)return status;
  lab_json_write(w,"{\"axis\":%u,\"position_m\":%.17g,\"conforming\":%s,\"plane_m\":%.17g,\"plus_elements\":%zu,\"straddling_elements\":%zu,\"plane_nodes\":%zu,\"beyond_nodes\":%zu,\"traction_force_N\":[%.17g,%.17g,%.17g],\"traction_moment_Nm\":[%.17g,%.17g,%.17g],\"beyond_force_N\":[%.17g,%.17g,%.17g],\"beyond_moment_Nm\":[%.17g,%.17g,%.17g],\"applied_beyond_N\":[%.17g,%.17g,%.17g],\"reaction_beyond_N\":[%.17g,%.17g,%.17g],\"identity_force\":%.17g,\"identity_moment\":%.17g,\"origin_m\":[%.17g,%.17g,%.17g],\"meaning\":\"traction resultant of the plane from the nodal forces of the elements on its + side (sigma e_axis integrated); beyond = sum of (reaction + force) at the nodes with x_axis > plane, equal to round-off whatever the solver tolerance\"}",
   (unsigned)axis_value,position,v.conforming?"true":"false",v.plane,v.plus_elements,v.straddling,v.plane_nodes,v.beyond_nodes,v.traction_force[0],v.traction_force[1],v.traction_force[2],v.traction_moment[0],v.traction_moment[1],v.traction_moment[2],v.beyond_force[0],v.beyond_force[1],v.beyond_force[2],v.beyond_moment[0],v.beyond_moment[1],v.beyond_moment[2],v.applied_beyond[0],v.applied_beyond[1],v.applied_beyond[2],v.reaction_beyond[0],v.reaction_beyond[1],v.reaction_beyond[2],v.identity_force,v.identity_moment,origin[0],origin[1],origin[2]);return status;
 }
 if(!strcmp(name,"structural.mesh.quality")){
  if(r->reduced||r->mesh.order==0)return lab_result(LAB_INVALID,id,"mesh quality requires a solid result");
  unsigned ln=lab_json_get(j,a,"lines"),rn=lab_json_get(j,a,"radius"),nn=lab_json_get(j,a,"near_threshold"),fn=lab_json_get(j,a,"far_threshold");double radius=0,near_threshold=.2,far_threshold=.02;
  if(!ln||j->nodes[ln].type!=LJ_ARRAY||!rn||!lab_json_number(j,rn,&radius)||!(radius>=0)||radius>1||(nn&&!lab_json_number(j,nn,&near_threshold))||(fn&&!lab_json_number(j,fn,&far_threshold)))return lab_result(LAB_INVALID,id,"quality arguments: lines (six numbers each: start, end), radius (m), optional near_threshold and far_threshold");
  size_t total=0;for(unsigned n=j->nodes[ln].child;n;n=j->nodes[n].next)total++;if(total%6||total>6*4096)return lab_result(LAB_INVALID,id,"quality lines: six numbers per line, at most 4096 lines");
  double *numbers=malloc((total?total:1)*sizeof *numbers);if(!numbers)return lab_result(LAB_OOM,id,"quality lines");
  size_t k=0;for(unsigned n=j->nodes[ln].child;n;n=j->nodes[n].next){if(!lab_json_number(j,n,numbers+k)||!isfinite(numbers[k])){free(numbers);return lab_result(LAB_INVALID,id,"quality lines: finite numbers");}k++;}
  LabQualityNear q;status=lab_structural_quality_near(&r->mesh,numbers,total/6,radius,near_threshold,far_threshold,&q);free(numbers);if(status.code)return status;
  lab_json_write(w,"{\"elements\":%zu,\"lines\":%zu,\"radius_m\":%.17g,\"near_threshold\":%.17g,\"far_threshold\":%.17g,\"scaled_jacobian_min\":%.17g,\"near_elements\":%zu,\"near_scaled_jacobian_min\":%.17g,\"below_near_threshold_near\":%zu,\"below_far_threshold\":%zu}",q.elements,total/6,radius,near_threshold,far_threshold,q.minimum,q.near_elements,q.minimum_near,q.below_near,q.below_far);return status;
 }
 if(!strcmp(name,"structural.stress.linearize")){double a0[3],a1[3],intervals=64;unsigned n=lab_json_get(j,a,"intervals");if(!vec3_arg(j,a,"start",a0)||!vec3_arg(j,a,"end",a1)||(n&&!lab_json_number(j,n,&intervals))||intervals<2||intervals>256||floor(intervals)!=intervals)return lab_result(LAB_INVALID,id,"stress path arguments");LabStressLinearization v;status=lab_structural_linearize(r,(LabVec3){a0[0],a0[1],a0[2]},(LabVec3){a1[0],a1[1],a1[2]},(unsigned)intervals,&v);if(status.code)return status;lab_json_write(w,"{\"membrane_tensor_Pa\":");values(w,v.membrane,6);lab_json_write(w,",\"bending_tensor_Pa\":");values(w,v.bending,6);lab_json_write(w,",\"membrane_vm_Pa\":%.17g,\"linearized_vm_Pa\":%.17g,\"path_raw_peak_Pa\":%.17g,\"global_raw_peak_Pa\":%.17g,\"samples\":%u}",v.membrane_vm,v.linearized_vm,v.path_raw_peak,v.global_raw_peak,v.samples);return status;}
 if(!strcmp(name,"structural.submodel.result.inspect")){if(!r->submodel)return lab_result(LAB_INVALID,id,"not a local submodel result");submodel_json(w,p,r);return status;}
 if(!strcmp(name,"structural.boundary.reactions")){
  LabId bid;double offset=0,limit=64;unsigned on=lab_json_get(j,a,"offset"),ln=lab_json_get(j,a,"limit");if(!idarg(j,a,"boundary",&bid)||(on&&!lab_json_number(j,on,&offset))||(ln&&!lab_json_number(j,ln,&limit))||offset<0||offset>1e9||floor(offset)!=offset||limit<1||limit>64||floor(limit)!=limit)return lab_result(LAB_INVALID,id,"support reaction page arguments");const LabProject *definition=lab_project(r->definition);const LabStructuralBoundary *b=lab_structural_boundary(definition,bid);const LabStructuralBC *bc=b?lab_structural_bc(definition,b->source):NULL;if(!bc||bc->study!=r->study)return lab_result(LAB_INVALID,id,"support definition required");size_t n=lab_structural_node_count(r),total=0,written=0;unsigned c=lab_structural_components(r),mask=b->kind==3||b->kind==6?(c==6?63:7):b->kind==4?7:1u<<bc->axis;unsigned char *selected=calloc(n,1);if(!selected)return lab_result(LAB_OOM,id,"support reaction selection");status=lab_boundary_select(r,b->source,selected);if(status.code){free(selected);return status;}lab_json_write(w,"{\"items\":[");for(size_t i=0;i<n;i++)if(selected[i]){if(total++<(size_t)offset||written>=(size_t)limit)continue;LabVec3 point=lab_structural_nodes(r)[i];double reaction[6]={0};for(unsigned k=0;k<c;k++)if(mask&(1u<<k))reaction[k]=r->reaction[c*i+k];if(r->nonlinear&&r->nonlinear->formulation==1){const double *u=r->displacement+6*i;point.x+=u[0];point.y+=u[1];point.z+=u[2];LabVec3 m=lab_nonlinear_shell_spatial_moment((LabVec3){u[3],u[4],u[5]},(LabVec3){reaction[3],reaction[4],reaction[5]});reaction[3]=m.x;reaction[4]=m.y;reaction[5]=m.z;}lab_json_write(w,"%s{\"node\":%zu,\"position_m\":[%.17g,%.17g,%.17g],\"force_N\":[%.17g,%.17g,%.17g],\"nodal_moment_Nm\":[%.17g,%.17g,%.17g]}",written++?",":"",i,point.x,point.y,point.z,reaction[0],reaction[1],reaction[2],reaction[3],reaction[4],reaction[5]);}free(selected);lab_json_write(w,"],\"total\":%zu,\"next\":%zu}",total,(size_t)offset+written);return status;
 }
 if(!strcmp(name,"structural.boundary.resultants")){
  LabId boundary;if(!idarg(j,a,"boundary",&boundary))return lab_result(LAB_INVALID,id,"boundary definition ID required");LabBoundaryEvidence e;status=lab_boundary_inspect(r,boundary,&e);if(status.code)return status;
  lab_json_write(w,"{\"requested\":");resultant_json(w,e.requested);lab_json_write(w,",\"applied\":");resultant_json(w,e.applied);lab_json_write(w,",\"reaction\":");resultant_json(w,e.reaction);lab_json_write(w,",\"force_error\":%.17g,\"moment_error\":%.17g,\"application_measure\":%.17g,\"nodes\":%zu,\"global_force_equilibrium_residual\":%.17g,\"global_moment_equilibrium_residual\":%.17g}",e.force_error,e.moment_error,e.measure,e.nodes,e.equilibrium_force,e.equilibrium_moment);return status;
 }
 if(!strcmp(name,"structural.result.zones")){
  LabStressRegion stress;double lo[3]={-1e9,-1e9,-1e9},hi[3]={1e9,1e9,1e9};status=lab_structural_stress_region(r,3,0,95,lo,hi,&stress);if(status.code)return status;LabId source=0;LabHotspotClass cls=lab_boundary_classify(r,0,stress.raw_peak_position,&source);
  lab_json_write(w,"{\"raw_peak_Pa\":%.17g,\"hotspot_class\":\"%s\",\"source\":\"%" PRIu64 "\",\"load_zone_gate\":\"LOAD_ZONE_UNVERIFIED\",\"support_zone_gate\":\"SUPPORT_ZONE_UNVERIFIED\",\"modes\":[",r->diagnostics.maximum_stress,lab_hotspot_name(cls),source);
  LabModeSet modes={0};LabResult sampled=r->mode_count?lab_mode_sample(r,&modes):lab_result(LAB_OK,0,"no modes");
  for(unsigned k=0;k<r->mode_count;k++){double load=modes.load_fraction[k],support=modes.support_fraction[k],structure=1-load-support;LabResult part=sampled;if(!modes.explicit_regions)part.code=LAB_INVALID;lab_json_write(w,"%s{\"mode\":%u,\"measured\":%s,\"load_fraction\":%.17g,\"support_fraction\":%.17g,\"structural_fraction\":%.17g,\"classification\":\"%s\"}",k?",":"",k,part.code?"false":"true",load,support,structure,part.code?"UNCLASSIFIED":load>=.8?"LOAD_INTRODUCTION":support>=.8?"SUPPORT_ZONE":modes.distortion_fraction[k]>.5?"LOCAL_STRUCTURAL_PLATE":"GLOBAL_MEMBER");}
  lab_mode_set_free(&modes);
  lab_json_write(w,"],\"participation_measure\":\"canonical surface-measure displacement squared; not strain energy\",\"submodel\":");submodel_json(w,p,r);lab_json_write(w,"}");return status;
 }
 if(!strcmp(name,"structural.result.nonlinear")){if(!r->nonlinear)return lab_result(LAB_INVALID,id,"result is not nonlinear");nonlinear_summary(w,r);return status;}
 if(!strcmp(name,"structural.curve")){
  if(!r->nonlinear)return lab_result(LAB_INVALID,id,"result has no incremental path");
  double offset=0,limit=64;unsigned on=lab_json_get(j,a,"offset"),ln=lab_json_get(j,a,"limit");
  if((on&&!lab_json_number(j,on,&offset))||(ln&&!lab_json_number(j,ln,&limit))||offset<0||floor(offset)!=offset||offset>r->nonlinear->increment_count||limit<1||limit>64||floor(limit)!=limit)return lab_result(LAB_INVALID,id,"curve offset/count invalid; maximum page 64");
  size_t begin=(size_t)offset,end=begin+(size_t)limit;if(end>r->nonlinear->increment_count)end=r->nonlinear->increment_count;
  lab_json_write(w,"{\"total\":%zu,\"next\":%zu,\"increments\":[",r->nonlinear->increment_count,end);
  for(size_t k=begin;k<end;k++){const LabNonlinearIncrement *v=r->nonlinear->increments+k;lab_json_write(w,"%s{\"segment\":%u,\"accepted\":%s,\"load_factor\":%.17g,\"displacement_factor\":%.17g,\"maximum_displacement_m\":%.17g,\"reaction_N\":%.17g,\"contact_force_N\":%.17g,\"plastic_strain\":%.17g,\"plastic_work_J\":%.17g,\"dissipation_J\":%.17g,\"yield_ratio\":%.17g,\"iterations\":%u,\"residual\":%.17g,\"correction\":%.17g,",k>begin?",":"",v->segment,v->accepted?"true":"false",v->load,v->displacement,v->maximum_displacement,v->reaction,v->contact_force,v->maximum_plastic_strain,v->plastic_work,v->dissipation,v->yield_ratio,v->iterations,v->residual,v->correction);
   if(v->accepted&&v->stability!=LAB_STABILITY_UNKNOWN)lab_json_write(w,"\"negative_eigenvalues\":%u,",v->negative);else lab_json_write(w,"\"negative_eigenvalues\":null,");
   lab_json_write(w,"\"quasi_null_pivots\":%u,\"stability\":\"%s\",\"minimum_scaled_pivot\":%.17g",v->quasi_null,v->accepted?lab_equilibrium_stability_name(v->stability):"NOT_ACCEPTED",v->minimum_scaled_pivot);
   if(r->nonlinear->control==LAB_NONLINEAR_CONTROL_ARC_LENGTH){
    /* arc-length path: branch (0 fundamental, 1 along +mode, 2 along -mode), arc length s, dlambda/ds of the unit tangent (normalised by the load scale) and the per-step evidence */
    lab_json_write(w,",\"branch\":%u,\"arc_length\":",v->branch);jnum(w,v->arc_length);lab_json_write(w,",\"arc_step\":");jnum(w,v->arc_step);lab_json_write(w,",\"dlambda_ds\":");jnum(w,v->tangent_load);
    lab_json_write(w,",\"determinant_sign\":%d,\"bordered_sign\":%d,\"rejection_reason\":%u,\"schur\":",v->determinant_sign,v->bordered_sign,v->reason);jnum(w,v->schur);
    lab_json_write(w,",\"step_jump\":");jnum(w,v->jump);lab_json_write(w,",\"tangent_cosine\":");jnum(w,v->turn_cosine);lab_json_write(w,",\"growth\":");jnum(w,v->growth);
    lab_json_write(w,",\"constraint_residual\":");jnum(w,v->constraint_residual);lab_json_write(w,",\"bordered_residual\":");jnum(w,v->bordered_residual);}
   lab_json_write(w,"}");}
  lab_json_write(w,"]}");return status;
 }
 if(!strcmp(name,"structural.result.dynamic")){
  /* Phase 25B: the time history of a transient result, paged by step (step 0 is t = 0) */
  const LabDynamicResult *h=r->dynamic;double offset=0,limit=64;unsigned on=lab_json_get(j,a,"offset"),ln=lab_json_get(j,a,"limit");
  if(!h)return lab_result(LAB_INVALID,id,"result has no transient history (study type 4)");
  if((on&&!lab_json_number(j,on,&offset))||(ln&&!lab_json_number(j,ln,&limit))||offset<0||floor(offset)!=offset||limit<1||limit>256||floor(limit)!=limit)return lab_result(LAB_INVALID,id,"step offset >= 0, limit 1..256");
  size_t begin=(size_t)offset,end=begin+(size_t)limit;if(begin>h->steps)return lab_result(LAB_INVALID,id,"step offset beyond the history");if(end>h->steps)end=h->steps;
  lab_json_write(w,"{\"steps\":%zu,\"dt_s\":%.17g,\"peak_step\":%u,\"energy_residual\":%.17g,\"items\":[",h->steps,h->dt,h->peak_step,h->energy_residual);
  for(size_t k=begin;k<end;k++){if(k>begin)lab_json_write(w,",");
   lab_json_write(w,"{\"step\":%zu,\"time_s\":%.17g,\"load_factor\":%.17g,\"maximum_displacement_m\":%.17g,\"kinetic_J\":%.17g,\"strain_J\":%.17g,\"work_J\":%.17g,\"dissipated_J\":%.17g}",k,h->time[k],h->load_factor[k],h->maximum_displacement[k],h->kinetic[k],h->strain[k],h->work[k],h->dissipated[k]);}
  lab_json_write(w,"],\"next_offset\":%zu}",end);return lab_result(LAB_OK,id,"transient history");
 }
 if(!strcmp(name,"structural.result.plastic")){
  /* Phase 25A: the plastic zones of a layered J2 shell, paged by element: the largest equivalent plastic strain over the layers and Gauss points of each element (the maximum through the thickness) and its centroid */
  const LabNonlinearResult *h=r->nonlinear;double offset=0,limit=64;unsigned on=lab_json_get(j,a,"offset"),ln=lab_json_get(j,a,"limit");
  if(!h||!h->shell_layers||!h->plastic_field||!r->reduced)return lab_result(LAB_INVALID,id,"result has no layered plastic shell state");
  if((on&&!lab_json_number(j,on,&offset))||(ln&&!lab_json_number(j,ln,&limit))||offset<0||floor(offset)!=offset||limit<1||limit>256||floor(limit)!=limit)return lab_result(LAB_INVALID,id,"element offset >= 0, limit 1..256");
  const size_t count=r->reduced->mesh.element_count,begin=(size_t)offset;size_t end=begin+(size_t)limit;if(begin>count)return lab_result(LAB_INVALID,id,"element offset beyond the mesh");if(end>count)end=count;
  size_t yielded=0;double top=0;for(size_t k=0;k<count;k++){yielded+=h->plastic_field[k]>0;top=fmax(top,h->plastic_field[k]);}
  lab_json_write(w,"{\"layers\":%u,\"elements\":%zu,\"plastic_elements\":%zu,\"maximum_equivalent_plastic_strain\":",h->shell_layers,count,yielded);jnum(w,top);
  lab_json_write(w,",\"next\":%zu,\"semantics\":\"per element, the largest equivalent plastic strain over its Gauss points and layers (the maximum through the thickness); the history of every layer is in structural.result.element\",\"values\":[",end);
  for(size_t k=begin;k<end;k++){const LabReducedElement *e=r->reduced->mesh.elements+k;LabVec3 c={0,0,0};for(unsigned q=0;q<e->count;q++)c=lab_add(c,r->reduced->mesh.nodes[e->node[q]]);c=lab_mul(c,1./e->count);
   lab_json_write(w,"%s{\"element\":%zu,\"centroid_m\":[%.17g,%.17g,%.17g],\"plastic_strain\":",k>begin?",":"",k,c.x,c.y,c.z);jnum(w,h->plastic_field[k]);lab_json_write(w,"}");}
  lab_json_write(w,"]}");return status;
 }
 if(!strcmp(name,"structural.result.critical_mode")){
  /* Phase 23H: the stored critical mode of an arc-length result, paged by node: 6 values per node (3 translations, 3 rotation components),
     unit norm in the scaled metric, the sign convention of nonlinear_arc.c. */
  double index,offset=0,limit=64;unsigned xn=lab_json_get(j,a,"index"),on=lab_json_get(j,a,"offset"),ln=lab_json_get(j,a,"limit");
  const LabNonlinearResult *h=r->nonlinear;
  if(!h||h->control!=LAB_NONLINEAR_CONTROL_ARC_LENGTH)return lab_result(LAB_INVALID,id,"result has no arc-length critical points");
  if(!xn||!lab_json_number(j,xn,&index)||index<0||floor(index)!=index||index>=h->critical_point_count||(on&&!lab_json_number(j,on,&offset))||(ln&&!lab_json_number(j,ln,&limit))||offset<0||floor(offset)!=offset||limit<1||limit>256||floor(limit)!=limit)return lab_result(LAB_INVALID,id,"critical point index required; node offset >= 0, limit 1..256");
  const LabNonlinearCriticalPoint *c=h->critical_points+(size_t)index;
  if(!c->mode_stored||c->mode_index>=h->mode_count)return lab_result(LAB_INVALID,id,"no mode is stored for this critical point");
  const double *mode=h->modes+(size_t)c->mode_index*h->mode_size;size_t nodes=h->mode_size/6,begin=(size_t)offset,end=begin+(size_t)limit;if(begin>nodes)return lab_result(LAB_INVALID,id,"node offset beyond the mesh");if(end>nodes)end=nodes;
  lab_json_write(w,"{\"critical_point\":%u,\"type\":\"%s\",\"load_factor\":",(unsigned)index,lab_critical_kind_name(c->kind));jnum(w,c->lambda_critical);
  lab_json_write(w,",\"eigenvalue\":");jnum(w,fabs(c->mu_lo)<=fabs(c->mu_hi)?c->mu_lo:c->mu_hi);lab_json_write(w,",\"nodes\":%zu,\"next\":%zu,\"normalisation\":\"K phi = mu W phi, W = diag(1/L^2 translations, 1 rotations); sum W phi^2 = 1; the lowest DOF index among the largest scaled components is positive\",\"values\":[",nodes,end);
  for(size_t k=begin;k<end;k++){lab_json_write(w,"%s{\"node\":%zu,\"u\":[",k>begin?",":"",k);for(unsigned q=0;q<6;q++){if(q)lab_json_write(w,",");jnum(w,mode[6*k+q]);}lab_json_write(w,"]}");}
  lab_json_write(w,"]}");return status;
 }
 if(!strcmp(name,"structural.result.contact")){
  double node;unsigned arg=lab_json_get(j,a,"node");if(!r->nonlinear||!lab_json_number(j,arg,&node)||node<0||floor(node)!=node||node>=lab_structural_node_count(r))return lab_result(LAB_INVALID,id,"nonlinear result and valid node required");size_t at=(size_t)node;
  lab_json_write(w,"{\"gap_m\":%.17g,\"pressure_Pa\":%.17g,\"active\":%s}",r->nonlinear->contact_gap[at],r->nonlinear->contact_pressure[at],r->nonlinear->contact_pressure[at]>0?"true":"false");return status;
 }
 if(!strcmp(name,"structural.result.summary")){summary(w,r,id);return status;}
 if(!strcmp(name,"structural.mode.list")){
  bool buckling=r->reduced&&r->reduced->buckling;
  lab_json_write(w,buckling?"{\"buckling_factors\":" : "{\"frequencies_Hz\":");
  values(w,buckling?r->reduced->factors:r->frequencies,r->mode_count);
  lab_json_write(w,",\"eigen_residuals\":");values(w,r->mode_residuals,r->mode_count);
  lab_json_write(w,",\"orthogonality_residual\":%.17g,\"outer_iterations\":[",r->mode_orthogonality);
  for(unsigned i=0;i<r->mode_count;i++)lab_json_write(w,"%s%u",i?",":"",r->mode_iterations[i]);
  lab_json_write(w,"],\"inner_iterations\":[");
  for(unsigned i=0;i<r->mode_count;i++)lab_json_write(w,"%s%u",i?",":"",r->mode_inner_iterations[i]);
  lab_json_write(w,"]");
  if(buckling){
   lab_json_write(w,",\"preload_study\":\"%" PRIu64 "\",\"preload_residual\":%.17g,\"reference_resultant_N\":%.17g,\"critical_resultant_N\":[",r->study,r->reduced->preload_residual,r->reduced->reference_load);
   for(unsigned i=0;i<r->mode_count;i++)lab_json_write(w,"%s%.17g",i?",":"",r->reduced->factors[i]*r->reduced->reference_load);
   lab_json_write(w,"],\"interpretation\":\"factor multiplies the entire reference pattern; net force can be zero for balanced loads; not collapse strength\"");
  }
  lab_json_write(w,",\"mass_matrix\":\"%s\",\"amplitude\":\"%s; arbitrary visualization\"}",buckling?"initial stress geometric stiffness":r->reduced||r->mesh.order==2?"consistent":"lumped",buckling?"K-normalized":"M-normalized");return status;
 }
 if(!strcmp(name,"structural.result.probe")){
  unsigned node=lab_json_get(j,a,"node"),element=lab_json_get(j,a,"element");double index;if((node!=0)==(element!=0)||!lab_json_number(j,node?node:element,&index)||index<0||floor(index)!=index||index>=(double)(node?lab_structural_node_count(r):lab_structural_element_count(r)))return lab_result(LAB_INVALID,id,"one valid node or element local index required");size_t k=(size_t)index;
  bool nonlinear_shell=r->nonlinear&&r->nonlinear->formulation==1;
  LabVec3 current_frame[3];
  if(element&&nonlinear_shell){
   unsigned recovered=lab_json_get(j,a,"recovered");
   if(recovered&&j->nodes[recovered].type==LJ_BOOL&&!strcmp(j->nodes[recovered].text,"true"))return lab_result(LAB_UNSUPPORTED_NONLINEAR_COMBINATION,id,"nonlinear shell recovered stress requires validated current-frame tensor recovery");
   const LabReducedElement *mesh=r->reduced->mesh.elements+k;const LabProject *definition=lab_project(r->definition);
   const LabStructuralMaterial *material=lab_structural_material(definition,lab_structural_region(definition,mesh->region)->material);
   LabVec3 points[4];double u[24];for(unsigned i=0;i<4;i++){points[i]=r->reduced->mesh.nodes[mesh->node[i]];memcpy(u+6*i,r->displacement+6*mesh->node[i],6*sizeof(double));}
   LabNonlinearShellElement local;LabResult frame_status=lab_nonlinear_shell_element(points,mesh->thickness,material->young,material->poisson,u,&local);if(frame_status.code)return frame_status;
   memcpy(current_frame,local.frame,sizeof current_frame);
  }
  if(node){unsigned components=lab_structural_components(r);LabVec3 p3=lab_structural_nodes(r)[k];lab_json_write(w,"{\"position_m\":[%.17g,%.17g,%.17g],\"displacement_m\":",p3.x,p3.y,p3.z);values(w,r->displacement+components*k,3);lab_json_write(w,",\"reaction_N\":");values(w,r->reaction+components*k,3);if(r->reduced){lab_json_write(w,",\"rotation_rad\":");values(w,r->displacement+6*k+3,3);lab_json_write(w,",\"reaction_moment_Nm\":");if(nonlinear_shell){const double *u=r->displacement+6*k,*q=r->reaction+6*k;LabVec3 moment=lab_nonlinear_shell_spatial_moment((LabVec3){u[3],u[4],u[5]},(LabVec3){q[3],q[4],q[5]});double m[3]={moment.x,moment.y,moment.z};values(w,m,3);lab_json_write(w,",\"rotation_vector_conjugate_reaction_Nm\":");values(w,q+3,3);lab_json_write(w,",\"rotation_semantics\":\"total spatial exponential-map vector; reaction_moment is spatial torque\"");}else values(w,r->reaction+6*k+3,3);}lab_json_write(w,"}");}
  else if(r->reduced){const LabReducedElementResult *e=r->reduced->elements+k;const LabReducedElement *mesh=r->reduced->mesh.elements+k;const LabVec3 *frame=nonlinear_shell?current_frame:mesh->frame;lab_json_write(w,"{\"region\":\"%" PRIu64 "\",\"wall\":%u,\"thickness_m\":%.17g,\"maximum_stress_Pa\":%.17g",mesh->region,mesh->wall,mesh->thickness,e->maximum_stress);
   if(mesh->count==2){lab_json_write(w,",\"local_end_actions_N_Nm\":");values(w,e->end_force,12);}else{lab_json_write(w,",\"membrane_N_per_m\":");values(w,e->membrane,3);lab_json_write(w,",\"bending_N\":");values(w,e->bending,3);lab_json_write(w,",\"transverse_shear_N_per_m\":");values(w,e->shear,2);lab_json_write(w,",\"top_Pa\":");values(w,e->top,3);lab_json_write(w,",\"mid_Pa\":");values(w,e->mid,3);lab_json_write(w,",\"bottom_Pa\":");values(w,e->bottom,3);
    lab_json_write(w,",\"stress_frame_configuration\":\"%s\"",nonlinear_shell?"current corotating":"reference");
    if(nonlinear_shell&&r->nonlinear->shell_layers&&r->nonlinear->shell_state){   /* Phase 25A: the committed history of the layers of this element, four Gauss points, from the bottom surface to the top */
     const unsigned layers=r->nonlinear->shell_layers;const LabShellLayerState *states=r->nonlinear->shell_state+(size_t)k*4*layers;
     lab_json_write(w,",\"plastic\":{\"layers\":%u,\"maximum_equivalent_plastic_strain\":",layers);jnum(w,r->nonlinear->plastic_field[k]);lab_json_write(w,",\"gauss_points\":[");
     for(unsigned g=0;g<4;g++){lab_json_write(w,"%s{\"equivalent_plastic_strain\":[",g?",":"");for(unsigned q=0;q<layers;q++){if(q)lab_json_write(w,",");jnum(w,states[g*layers+q].kappa);}
      lab_json_write(w,"],\"plastic_strain_xx_yy_xy\":[");for(unsigned q=0;q<layers;q++){const LabShellLayerState *t=states+g*layers+q;lab_json_write(w,"%s[%.17g,%.17g,%.17g]",q?",":"",t->ep[0],t->ep[1],t->ep[2]);}lab_json_write(w,"]}");}
     lab_json_write(w,"]}");}
    lab_json_write(w,",\"stress_semantics\":{\"values\":\"RAW element-centroid plane stress xx,yy,xy in the reported element frame (normal = x cross y; top = +normal side); tension positive; transverse shear and through-thickness stress excluded from von Mises\",\"frame_x\":[%.17g,%.17g,%.17g],\"frame_y\":[%.17g,%.17g,%.17g],\"frame_normal\":[%.17g,%.17g,%.17g]}",frame[0].x,frame[0].y,frame[0].z,frame[1].x,frame[1].y,frame[1].z,frame[2].x,frame[2].y,frame[2].z);
    unsigned rn=lab_json_get(j,a,"recovered");if(rn&&j->nodes[rn].type==LJ_BOOL&&!strcmp(j->nodes[rn].text,"true")&&mesh->count==4){
     LabShellCornerStress (*corners)[4]=calloc(r->reduced->mesh.element_count,sizeof *corners);if(!corners)return lab_result(LAB_OOM,id,"recovered shell stress");
     LabResult rs=lab_shell_recover_corners(r,corners);if(rs.code){free(corners);return rs;}
     lab_json_write(w,",\"recovered\":{\"semantics\":\"RECOVERED per-wall area-weighted nodal average of raw centroid stress; for visualization and error indication only, never certification\",\"corners\":[");
     for(unsigned c=0;c<4;c++){if(c)lab_json_write(w,",");lab_json_write(w,"{\"top_Pa\":");values(w,corners[k][c].top,3);lab_json_write(w,",\"mid_Pa\":");values(w,corners[k][c].mid,3);lab_json_write(w,",\"bottom_Pa\":");values(w,corners[k][c].bottom,3);lab_json_write(w,"}");}
     lab_json_write(w,"]}");free(corners);}
   }lab_json_write(w,"}");}
  else{const LabFemElementResult *e=r->elements+k;lab_json_write(w,"{\"region\":\"%" PRIu64 "\",\"raw_strain\":",r->mesh.elements[k].region);values(w,e->strain,6);lab_json_write(w,",\"raw_stress_Pa\":");values(w,e->stress,6);lab_json_write(w,",\"principal_Pa\":");values(w,e->principal,3);lab_json_write(w,",\"von_mises_Pa\":%.17g,\"temperature_K\":%.17g,\"integration_point_stress_Pa\":[",e->von_mises,e->temperature);for(unsigned ip=0;ip<(r->mesh.order==2||r->temperature_field?4u:1u);ip++){if(ip)lab_json_write(w,",");values(w,e->integration_stress[ip],6);}lab_json_write(w,"]");if(r->nonlinear){const LabNonlinearResult *nl=r->nonlinear;lab_json_write(w,",\"raw_nonlinear_quadrature\":[");for(unsigned q=0;q<nl->quadrature;q++){size_t at=k*nl->quadrature+q;lab_json_write(w,"%s{\"equivalent_plastic_strain\":%.17g,\"current_yield_Pa\":%.17g,\"plastic_strain\":",q?",":"",nl->state[at].equivalent_plastic_strain,nl->yield_stress[at]);values(w,nl->state[at].plastic_strain,6);lab_json_write(w,",\"strain\":");values(w,nl->strain+6*at,6);lab_json_write(w,",\"cauchy_stress_Pa\":");values(w,nl->stress+6*at,6);lab_json_write(w,"}");}lab_json_write(w,"]");}lab_json_write(w,"}");}return status;
 }
 if(!strcmp(name,"structural.result.store")){char directory[1024];if(!h->save_directory[0]||(mkdir(h->save_directory,0700)&&errno!=EEXIST))return lab_result(LAB_IO,id,"authorized project directory unavailable");snprintf(directory,sizeof directory,"%s/structural-%s-%" PRIu64,h->save_directory,s->token,id);status=lab_structural_store(r,directory);if(!status.code){lab_json_write(w,"{\"path\":");lab_json_quote(w,directory);lab_json_write(w,"}");}return status;}
 return lab_result(LAB_INVALID,id,"unknown structural operation");
}
LabResult lab_agent_structural(LabAgentHost *h,AgentSession *s,const LabProject *p,const char *name,const LabJson *j,unsigned a,LabJsonWriter *w){
 bool armed=false;LabResult deadline=(strcmp(name,"structural.solve")&&strcmp(name,"structural.submodel.solve"))?lab_result(LAB_OK,0,"no deadline"):lab_agent_call_deadline(j,a,s,&armed);if(deadline.code)return deadline;
 LabResult status=structural_dispatch(h,s,p,name,j,a,w);if(armed)s->call_deadline=0;return status;
}
