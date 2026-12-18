#include "lab/job.h"
#include "lab/dependency.h"
#include "lab/verification.h"
#include "lab/nonlinear.h"
#include "lab/reduced_structural.h"
#include "lab/structural_metrics.h"
#include "lab/mode_tracking.h"
#include "lab/collapse.h"
#include "lab/thermal_fem.h"
#include "lab/cfd.h"
#include "lab/experiment.h"
#include "lab/platform.h"
#include "internal.h"
#include "text.h"
#include <limits.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>
typedef struct {const LabProject *base;LabVerificationDefinition definition;LabVerificationCancel cancel;void *context;uint64_t hash;unsigned steps,budget;double cfd_dt;char unit[32];LabComputeBackend backend;LabComputeStats compute;
 /* Mode tracking keeps every level's sampled modes until the physical mode is followed from the finest level. */
 LabModeSet modes[LAB_VERIFICATION_LEVELS];bool retried[LAB_VERIFICATION_LEVELS];unsigned current,mode_request;LabVerificationQuantity quantity;} Run;
static void run_release(Run *run){for(unsigned i=0;i<LAB_VERIFICATION_LEVELS;i++)lab_mode_set_free(run->modes+i);}
static void compute_record(Run *run,const LabComputeStats *stats){LabComputeStats prior=run->compute;run->compute=*stats;run->compute.peak_bytes=prior.peak_bytes>stats->peak_bytes?prior.peak_bytes:stats->peak_bytes;run->compute.allocations+=prior.allocations;run->compute.uploaded_bytes+=prior.uploaded_bytes;run->compute.downloaded_bytes+=prior.downloaded_bytes;run->compute.device_seconds+=prior.device_seconds;}
static bool cancelled(Run *r){return r->cancel&&r->cancel(r->context);}
static LabResult edit(LabEditor *e,LabCommand c){return lab_apply(e,&c);}
/* Phase 24D. What a level of the ladder changes in the target study: ONE definition, used by the run (mesh_control) and by the dependency of the evidence (dependency.c). */
bool lab_verification_level_apply(LabStructuralStudy *s,LabStructuralNonlinear *n,const LabVerificationDefinition *v,double resolution,unsigned modes){
 const unsigned kind=v->kind;
 if(s->type==2&&(kind==2||kind==4)){
  if(kind==4&&n->control==LAB_NONLINEAR_CONTROL_ARC_LENGTH){n->arc_initial=n->arc_maximum=resolution;n->arc_minimum=fmin(n->arc_minimum?n->arc_minimum:LAB_ARC_MINIMUM_DEFAULT,resolution);}   /* arc-length: the dimensionless arc length is the refinement control */
  else if(kind==4){n->initial_step=n->maximum_step=resolution;n->minimum_step=fmin(n->minimum_step,resolution);}
  else n->force_tolerance=n->displacement_tolerance=resolution;
  return true;
 }
 /* 17 Dec 2026: a structural mesh ladder of ratio 2 on a solid sweep (no idealization, no thin-wall layers, no refinement sphere) meshes level k as the first level refined k
    times (size = initial, refinement = k): the same profile, and extrusion slices that double at every level (structural/mesh.c), so that every direction is
    refined by the ratio. Level 0, other ratios, the other meshes and the heat ladders (domain 1) keep size = resolution. */
 if(kind==0){
  unsigned level=0;if(v->domain==0&&v->ratio==2&&s->idealization==0&&!s->thin_layers&&!(s->local_radius>0))while(level<15&&v->initial/pow(v->ratio,level)!=resolution)level++;
  if(level>0&&level<15&&ldexp(resolution,(int)level)==v->initial){s->size=v->initial;s->refinement=level;}else{s->size=resolution;s->refinement=0;}
 }else s->tolerance=resolution;
 if(modes&&s->idealization&&(s->type==1||s->type==3)&&s->modes<modes)s->modes=modes>12?12:modes;
 return false;
}
static LabResult mesh_control(LabEditor *e,LabId id,const LabVerificationDefinition *v,double resolution,unsigned modes){
 LabStructuralStudy s=*lab_structural_study(lab_project(e),id);
 LabStructuralNonlinear n=lab_structural_nonlinear_defaults(id);
 for(size_t i=0;i<lab_structural_nonlinear_count(lab_project(e));i++)if(lab_structural_nonlinear_at(lab_project(e),i)->study==id)n=*lab_structural_nonlinear_at(lab_project(e),i);
 if(lab_verification_level_apply(&s,&n,v,resolution,modes))return edit(e,(LabCommand){.kind=LAB_SET_STRUCTURAL_NONLINEAR,.id=n.id,.structural_nonlinear=n});
 return edit(e,(LabCommand){.kind=LAB_SET_STRUCTURAL_STUDY,.id=id,.structural_study=s});
}
/* Trilinear interpolation samples the same physical location on every grid.
   Boundary extrapolation is deliberately avoided. */
static LabResult sample(const LabCfd *c,double x,double y,double z,LabCfdProbe *out){
 const LabCfdGrid *g=lab_cfd_grid(c);double q[3]={x*g->nx-.5,y*g->ny-.5,g->nz?z*g->nz-.5:0},t[3];unsigned lo[3],n[3]={g->nx,g->ny,g->nz?g->nz:1};*out=(LabCfdProbe){0};
 for(unsigned a=0;a<3;a++){q[a]=fmax(0,fmin(n[a]-1,q[a]));lo[a]=(unsigned)floor(q[a]);t[a]=q[a]-lo[a];}
 for(unsigned k=0;k<2;k++)for(unsigned j=0;j<2;j++)for(unsigned i=0;i<2;i++){double weight=(i?t[0]:1-t[0])*(j?t[1]:1-t[1])*(k?t[2]:1-t[2]);if(weight==0)continue;LabCfdProbe v;LabResult r=g->nz?lab_cfd_probe3(c,lo[0]+i,lo[1]+j,lo[2]+k,&v):lab_cfd_probe(c,lo[0]+i,lo[1]+j,&v);if(r.code)return r;if(v.solid)return lab_result(LAB_INVALID,0,"verification metric probe intersects solid");out->u+=weight*v.u;out->pressure+=weight*v.pressure;out->temperature+=weight*v.temperature;}
 return lab_result(LAB_OK,0,"fixed physical metric sample");
}
static const char *structural_unit(unsigned metric){return metric==0||metric==9?"m":metric==1||metric==10?"Pa":metric==2?"Hz":metric==3||metric==6||metric==11||metric==12?"1":metric==4||metric==8?"N":"J";}
/* One structural refinement level: the requested metric plus RAW stress and mode evidence.
   Metrics 0..5 keep their Phase 11-18 definitions; 6 is the lowest factor, replaced by the tracked
   physical-mode factor after correlation; 7 energy; 8 reaction; 9 region displacement; 10 region stress. */
static LabResult structural_level(Run *run,const LabVerificationDefinition *v,const LabProject *p,const LabStructuralResult *s,LabVerificationLevel *level){
 const bool reduced=s->reduced!=NULL,tracking=reduced&&s->mode_count&&((v->metric==2&&!s->reduced->buckling)||(v->metric==6&&s->reduced->buckling));
 const double all_lo[3]={-1e9,-1e9,-1e9},all_hi[3]={1e9,1e9,1e9},lo[3]={v->x0,v->y0,v->z0},hi[3]={v->x1,v->y1,v->z1};
 double value=NAN;LabStressRegion region={0};bool stress=false;
 level->elements=lab_structural_element_count(s);level->dofs=s->diagnostics.dofs;
 switch(v->metric){
  case 0:value=s->diagnostics.maximum_displacement;break;
  case 1:value=s->diagnostics.maximum_stress;if(!s->nonlinear){LabResult st=lab_structural_stress_region(s,3,0,0,all_lo,all_hi,&region);if(st.code)return st;stress=true;level->peak_x=region.raw_peak_position.x;level->peak_y=region.raw_peak_position.y;level->peak_z=region.raw_peak_position.z;}break;
  case 2:value=s->mode_count&&(!reduced||!s->reduced->buckling)?s->frequencies[0]:NAN;break;
  case 3:value=s->nonlinear?s->nonlinear->maximum_plastic_strain:NAN;break;
  case 4:value=s->nonlinear?s->nonlinear->increments[s->nonlinear->increment_count-1].reaction:NAN;break;
  case 5:value=s->nonlinear?s->nonlinear->plastic_work:NAN;break;
  case 6:value=reduced&&s->reduced->buckling&&s->mode_count?s->reduced->factors[0]:NAN;break;
  case 7:value=s->mode_count?NAN:s->diagnostics.strain_energy;break;
  case 8:{LabResult st=lab_structural_reaction(s,v->axis,&value);if(st.code)return st;break;}
  case 9:{LabResult st=lab_structural_region_displacement(s,v->axis,lo,hi,&value,NULL);if(st.code)return st;break;}
  case 10:{LabResult st=lab_structural_stress_region(s,v->axis,v->statistic,v->percentile,lo,hi,&region);if(st.code)return st;value=region.value;stress=true;level->peak_x=region.peak.x;level->peak_y=region.peak.y;level->peak_z=region.peak.z;break;}
  case 11:value=s->nonlinear&&s->nonlinear->control==LAB_NONLINEAR_CONTROL_ARC_LENGTH&&v->axis<s->nonlinear->critical_point_count?s->nonlinear->critical_points[v->axis].lambda_critical:NAN;break;   /* load factor of critical point number `axis` of an arc-length path */
  case 12:{   /* collapse load factor of an elastoplastic shell path (Phase 25A): the first of a limit point, a loss of stability, the exhaustion of the allowable plastic strain; a lower bound when none happened */
   LabCollapse c;if(!s->nonlinear||s->nonlinear->control!=LAB_NONLINEAR_CONTROL_ARC_LENGTH||lab_collapse_of(s,&c).code||!(c.collapse_load>0))break;
   value=c.collapse_load;level->collapse_event=c.event;level->collapse_reached=c.load_reached;level->collapse_stable=c.load_stable;level->collapse_yield=c.yield_load;level->collapse_kappa=c.kappa_at_collapse;level->collapse_limit=c.plastic_limit;level->collapse_balance=c.energy_balance;
   level->collapse_flags=(c.lower_bound?LAB_COLLAPSE_LOWER_BOUND:0)|(c.stability_unknown?LAB_COLLAPSE_STABILITY_UNKNOWN:0)|(c.event_confirmed?LAB_COLLAPSE_CONFIRMED:0)|(c.yielded?LAB_COLLAPSE_YIELDED:0)|(c.stalled?LAB_COLLAPSE_STALLED:0)|(c.path_complete?LAB_COLLAPSE_PATH_COMPLETE:0);
   break;}
 }
 if(!isfinite(value))return lab_result(LAB_INVALID,v->target,"metric is unavailable for this structural study type");
 level->value=value;
 if(stress){level->raw_peak=region.raw_peak;level->region_mean=region.mean;level->region_percentile=region.percentile95;level->region_elements=region.elements;level->peak_origin=region.raw_peak_origin;level->fit_residual=region.fit_residual;run->quantity=v->metric==1?LAB_QUANTITY_STRESS_PEAK:LAB_QUANTITY_STRESS_REGION;
  if(reduced&&s->reduced->mesh.representation==2){double indicator;if(!lab_shell_recovery_error(s,&indicator).code)level->recovery_error=indicator;}}
 level->residual=v->metric==2||v->metric==6?s->mode_residuals[0]:s->diagnostics.residual;level->solver_tolerance=v->metric==2||v->metric==6?1e-6:lab_structural_study(p,v->target)->tolerance;
 if(s->nonlinear){LabStructuralNonlinear settings=lab_structural_nonlinear_defaults(v->target);for(size_t ni=0;ni<lab_structural_nonlinear_count(p);ni++)if(lab_structural_nonlinear_at(p,ni)->study==v->target)settings=*lab_structural_nonlinear_at(p,ni);level->solver_tolerance=settings.force_tolerance;level->converged=s->nonlinear->complete;
  /* Stability class of the load-controlled path (nonlinear shells only; solids carry no inertia). */
  const LabNonlinearResult *nl=s->nonlinear;level->termination=nl->control==LAB_NONLINEAR_CONTROL_ARC_LENGTH&&!nl->complete&&lab_nonlinear_termination_complete(nl->termination)?LAB_NONLINEAR_TERMINATION_ARC_NO_CONVERGENCE:nl->termination;   /* an arc-length run whose requested secondary branch failed is a partial path whatever its last stop was */
  if(nl->formulation==1){
   if(nl->control==LAB_NONLINEAR_CONTROL_ARC_LENGTH){
    /* An arc-length path crosses its critical points on purpose: the fundamental branch beyond a bifurcation is unstable by design. The class of the
       level is that of the path UP TO the first critical point (where the metric of a critical-load study lives), and a termination that is not a requested
       criterion marks the path incomplete (1). */
    size_t limit=nl->critical_point_count&&nl->critical_points[0].index_lo!=UINT_MAX?nl->critical_points[0].index_lo:nl->increment_count;bool unstable=false,unknown=!nl->inertia_available;
    for(size_t k=0;k<limit&&k<nl->increment_count;k++){const LabNonlinearIncrement *w=nl->increments+k;if(!w->accepted)continue;if(w->stability==LAB_STABILITY_UNSTABLE)unstable=true;if(w->stability==LAB_STABILITY_UNKNOWN)unknown=true;}
    level->stability=unstable?LAB_EVIDENCE_STABILITY_UNSTABLE:unknown?LAB_EVIDENCE_STABILITY_UNKNOWN:LAB_EVIDENCE_STABILITY_STABLE;
   }else
   level->stability=nl->unstable_increments?LAB_EVIDENCE_STABILITY_UNSTABLE:(!nl->inertia_available||nl->unknown_increments)?LAB_EVIDENCE_STABILITY_UNKNOWN:LAB_EVIDENCE_STABILITY_STABLE;
   level->negative_eigenvalues=nl->increment_count?nl->increments[nl->increment_count-1].negative:0;
   if(nl->critical_found){level->critical_lower=nl->critical.load_lo;level->critical_upper=nl->critical.load_hi;}
  }}
 level->balance=s->diagnostics.equilibrium;level->balance_measured=v->metric!=2&&v->metric!=6;/* 4096 (unresolved thin wall) is a property of one resolution; 8192 (partial spectrum) is judged by the cluster completeness, not of the study: refinement exists to cross it. It is recorded as the wall thickness below. */
 level->warnings=s->diagnostics.warnings&~(16u|64u|4096u|8192u);level->minimum_thickness=lab_structural_mean_wall_thickness(s);level->solver_version=LAB_FEM_SOLVER_VERSION;level->model_version=LAB_STRUCTURAL_MODEL_VERSION;
 if(tracking){
  LabModeSet *set=run->modes+run->current;lab_mode_set_free(set);LabResult st=lab_mode_sample(s,set);if(st.code)return st;
  run->quantity=LAB_QUANTITY_TRACKED_MODE;level->lowest_value=value;level->eigen_residual=s->mode_residuals[0];level->mac_previous=1;
 }
 snprintf(run->unit,sizeof run->unit,"%s",structural_unit(v->metric));
 return lab_result(LAB_OK,v->target,"structural refinement level metrics");
}
static LabResult solve_level(void *context,double resolution,LabVerificationLevel *out){Run *run=context;const LabVerificationDefinition *v=&run->definition;lab_progress_report(LAB_PHASE_LEVEL,(double)run->steps,(double)v->levels);LabEditor *e=lab_editor_create();LabCadCache *cad=NULL;LabStructuralResult *structure=NULL;LabThermalFemResult *heat=NULL;LabCfd *cfd=NULL;LabExperiment *experiment=NULL;LabResult status=lab_result(LAB_OOM,v->id,"verification candidate allocation");if(!e||!lab_project_clone(&e->project,run->base))goto done;const LabProject *p=lab_project(e);LabVerificationLevel level={.resolution=resolution,.design_hash=run->hash,.model_version=1,.solver_version=1,.converged=true,.balance_tolerance=1e-6};
#define TRY(x) do{status=(x);if(status.code)goto done;}while(0)
 if(cancelled(run)){status=lab_result(LAB_CONFLICT,v->id,"verification cancelled between levels");goto done;}
 if(v->domain<=1){cad=lab_cad_cache_create();if(!cad)goto done;}
 if(v->domain==0){if(++run->steps>run->budget){status=lab_result(LAB_CONFLICT,v->id,"verification solve budget exhausted");goto done;}TRY(mesh_control(e,v->target,v,resolution,run->mode_request));TRY(lab_structural_solve_controlled(p,cad,v->target,NULL,NULL,run->backend,run->cancel,run->context,&structure));/* AUTO is decided for every level from its own size (a 2k-DOF first level must not pin a 114k-DOF finest level to the CPU); the result records the backend actually used. */compute_record(run,&structure->compute);level.structural_solver=structure->solver;TRY(structural_level(run,v,p,structure,&level));if(v->kind==0)level.resolution=structure->reduced?structure->reduced->mesh.maximum_edge:structure->mesh.maximum_edge;} else if(v->domain==1){LabThermalFemStudy s=*lab_thermal_fem_study(p,v->target);if(v->kind==0)TRY(mesh_control(e,s.mesh_study,v,resolution,0));else if(v->kind==2)s.tolerance=resolution;else{if(!s.type){status=lab_result(LAB_INVALID,v->target,"time refinement requires transient thermal FEM");goto done;}double steps=ceil(v->duration/resolution-1e-12);if(steps<1||steps>10000){status=lab_result(LAB_INVALID,v->target,"thermal verification step budget 10000");goto done;}s.steps=(unsigned)steps;s.dt=v->duration/steps;level.resolution=s.dt;}TRY(edit(e,(LabCommand){.kind=LAB_SET_THERMAL_FEM_STUDY,.id=s.id,.thermal_fem_study=s}));unsigned steps=s.type?s.steps:1;if(steps>run->budget-run->steps){status=lab_result(LAB_CONFLICT,v->id,"thermal verification budget exhausted");goto done;}run->steps+=steps;TRY(lab_thermal_fem_solve_controlled(p,cad,v->target,run->backend,run->cancel,run->context,&heat));compute_record(run,&heat->compute);level.value=heat->maximum;level.residual=heat->residual;level.solver_tolerance=s.tolerance;level.balance=heat->balance;level.balance_measured=true;level.solver_version=LAB_THERMAL_SOLVER_VERSION;level.model_version=LAB_THERMAL_MODEL_VERSION;level.warnings=heat->warnings;if(v->kind==0)level.resolution=heat->mesh.maximum_edge;snprintf(run->unit,sizeof run->unit,"K");}
 else if(v->domain==2){LabFluidStudy s=*lab_fluid_study(p,v->target);if(v->kind==0){double nx=ceil(s.width/resolution),ny=ceil(s.height/resolution),nz=s.nz?ceil(s.depth/resolution):0;if(nx<4||ny<4||nx>256||ny>256||(nz&&(nz<4||nz>128))){status=lab_result(LAB_INVALID,s.id,"verification grid exceeds supported bounds");goto done;}s.nx=(unsigned)nx;s.ny=(unsigned)ny;s.nz=(unsigned)nz;level.resolution=fmax(s.width/nx,s.height/ny);if(nz)level.resolution=fmax(level.resolution,s.depth/nz);}else if(v->kind==1)s.dt=resolution;else s.tolerance=resolution;if(v->kind==0)s.dt=run->cfd_dt;s.dt=v->duration/ceil(v->duration/s.dt-1e-12);if(v->kind==1)level.resolution=s.dt;TRY(edit(e,(LabCommand){.kind=LAB_SET_FLUID_STUDY,.id=s.id,.fluid_study=s}));TRY(lab_cfd_create(p,s.id,&cfd));TRY(lab_cfd_set_compute(cfd,run->backend));lab_cfd_compute_cancel(cfd,run->cancel,run->context);unsigned steps=0;while(lab_cfd_diagnostics(cfd)->time<v->duration-1e-12){if(++steps>1000000||++run->steps>run->budget||cancelled(run)){status=lab_result(LAB_CONFLICT,v->id,"verification step budget/cancel");goto done;}double dt=fmin(s.dt,v->duration-lab_cfd_diagnostics(cfd)->time);status=lab_cfd_step(cfd,dt,NULL,NULL,0);if(status.code)goto done;}const LabCfdDiagnostics *d=lab_cfd_diagnostics(cfd);LabCfdProbe center,left,right;TRY(sample(cfd,.5,.5,.5,&center));TRY(sample(cfd,.25,.5,.5,&left));TRY(sample(cfd,.75,.5,.5,&right));compute_record(run,lab_cfd_compute(cfd));level.value=v->metric==0?center.u:v->metric==1?d->maximum_velocity:v->metric==2?left.pressure-right.pressure:right.temperature;level.residual=d->pressure_residual;level.solver_tolerance=s.tolerance;const LabFluidMedium *medium=lab_fluid_medium(p,s.medium);double mass_scale=medium->density*fmax(fabs(d->inflow),fabs(d->outflow));level.balance=fmax(d->mass_imbalance/fmax(mass_scale,1e-12),fabs(d->stored_energy-d->boundary_energy)/fmax(1,fmax(fabs(d->stored_energy),fabs(d->boundary_energy))));level.balance_measured=true;level.warnings=d->warnings;
 if(s.flow_model==1){LabSstDiagnostics turbulence;lab_cfd_sst_diagnostics(cfd,&turbulence);level.converged=d->steady&&turbulence.transport_converged;level.residual=fmax(d->pressure_residual/s.tolerance,fmax(turbulence.k_residual,turbulence.omega_residual)/s.turbulence_tolerance);level.solver_tolerance=1;}
 if(s.flow_model==2){LabGasDiagnostics gas;lab_cfd_gas_diagnostics(cfd,&gas);double volume=s.width*s.height*s.depth,mass=s.reference_pressure/(s.gas_constant*s.temperature)*volume,energy=s.reference_pressure/(s.gas_gamma-1)*volume;level.balance=fmax(fabs(gas.mass)/mass,fabs(gas.energy)/energy);level.residual=0;level.solver_tolerance=1;}
 level.solver_version=LAB_CFD_SOLVER_VERSION;level.model_version=LAB_FLUID_MODEL_VERSION;snprintf(run->unit,sizeof run->unit,"%s",v->metric==2?"Pa":v->metric==3?"K":"m/s");}
 else {level.solver_version=2;LabSimulationSettings ms=lab_settings_count(p)?*lab_settings_at(p,0):lab_simulation_preset(1);LabElectricalSettings es=p->esettings_count?p->esettings[0]:lab_electrical_defaults();LabThermalSettings ts=lab_thermal_settings_count(p)?*lab_thermal_settings_at(p,0):lab_thermal_defaults();if(v->kind==2){if(!p->devices_count){status=lab_result(LAB_INVALID,v->id,"circuit tolerance refinement requires electrical devices");goto done;}es.relative_tolerance=resolution;}else if(v->kind==3&&!ts.coupling_mode){if(!p->thermal_nodes_count){status=lab_result(LAB_INVALID,v->id,"coupling refinement requires thermal nodes");goto done;}ts.interval=fmax(1,ceil(resolution/ms.dt-1e-12))*ms.dt;level.resolution=ts.interval;}else{ms.dt=v->duration/ceil(v->duration/resolution-1e-12);es.coupling_interval=ms.dt;es.dt_max=fmin(es.dt_max,ms.dt);level.resolution=ms.dt;}TRY(edit(e,(LabCommand){.kind=LAB_CONFIGURE_SIMULATION,.id=ms.id,.simulation=ms}));if(p->devices_count)TRY(edit(e,(LabCommand){.kind=LAB_CONFIGURE_ELECTRICAL,.id=es.id,.electrical=es}));if(p->thermal_nodes_count)TRY(edit(e,(LabCommand){.kind=LAB_CONFIGURE_THERMAL,.id=ts.id,.thermal_settings=ts}));TRY(lab_experiment_create(p,100000,&experiment));LabSimulationInstance *sim=lab_experiment_runtime(experiment);double dt=lab_simulation_settings(sim)->dt,nsteps=round(v->duration/dt);if(nsteps<1||nsteps>1000000||fabs(nsteps*dt-v->duration)>1e-10){status=lab_result(LAB_INVALID,v->id,"verification duration must align with runtime step, <=1M steps");goto done;}for(unsigned i=0;i<(unsigned)nsteps;i++){if(++run->steps>run->budget||cancelled(run)){status=lab_result(LAB_CONFLICT,v->id,"verification budget/cancel");goto done;}TRY(lab_experiment_step(experiment));}TRY(lab_experiment_finish(experiment));size_t channel=SIZE_MAX;for(size_t i=0;i<lab_experiment_channels(experiment);i++){const LabMeasurementChannel *ch=lab_experiment_channel(experiment,i);if(ch->kind==v->metric&&ch->source==v->source){channel=i;snprintf(run->unit,sizeof run->unit,"%s",ch->unit);break;}}if(channel==SIZE_MAX){status=lab_result(LAB_NOT_FOUND,v->source,"verification measurement channel missing");goto done;}LabChannelStatistics statistics;TRY(lab_experiment_statistics(experiment,channel,&statistics));level.value=statistics.final;const LabSimulationDiagnostics *d=lab_simulation_diagnostics(sim);level.residual=d->contact_velocity_residual/1e-5;level.solver_tolerance=1;const LabThermalRuntime *t=lab_simulation_thermal(sim);if(t){const LabThermalDiagnostics *td=lab_thermal_diagnostics(t);level.balance=fabs(td->energy_residual)/fmax(1,fmax(fabs(td->stored_energy),fmax(fabs(td->source_energy),fabs(td->environment_energy))));level.balance_measured=true;level.warnings|=lab_thermal_diagnostics(t)->warnings;}const LabMixedSignal *mixed=lab_simulation_mixed(sim);if(mixed){level.residual=fmax(level.residual,lab_circuit_diagnostics(lab_mixed_circuit(mixed))->residual);level.warnings|=lab_circuit_diagnostics(lab_mixed_circuit(mixed))->warnings;}const LabCouplingDiagnostics *coupling=lab_simulation_coupling(sim);if(ts.coupling_mode&&!coupling->strong_converged)level.converged=false;}
 level.result_hash=lab_definition_hash(p);if(!level.result_hash){status=lab_result(LAB_OOM,v->id,"verification result identity");goto done;}*out=level;status=lab_result(LAB_OK,v->id,"isolated refinement level complete");
 done:lab_experiment_destroy(experiment);lab_cfd_destroy(cfd);lab_thermal_fem_destroy(heat);lab_structural_result_destroy(structure);lab_cad_cache_destroy(cad);lab_editor_destroy(e);return status;
#undef TRY
}
void lab_verification_destroy(LabVerificationResult *r){if(r){lab_editor_destroy(r->definition);free(r);}}
/* Follow the physical mode (or cluster) backwards from the finest level. The finest level must be complete: when every
   computed mode lies inside the cluster window of its lowest factor a member may be missing, so it is re-solved once with
   the full block of modes (LAB_CLUSTER_MAX); if the spectrum is still not closed the study is CLUSTER_TRUNCATED. Coarse levels
   that lost the mode are re-solved once with the maximum mode count before being dropped, and the series is compacted afterwards. */
static LabResult track_modes(Run *run,const LabVerificationDefinition *v,LabVerificationResult *r){
 unsigned n=v->levels;LabModeTrack t;bool extended=false;
 /* Buckling subspace iteration converges all requested modes within its 15-vector block up to about eight modes;
    modal studies allow twelve. A failed retry simply leaves the level as it was. */
 const bool buckling=r->study.quantity==LAB_QUANTITY_TRACKED_MODE&&v->metric==6;
 for(;;){
  LabResult status=lab_mode_track(run->modes,n,&t);if(status.code)return status;
  if((!t.complete||(n>1&&(t.flags[n-1]&LAB_MODE_FLAG_AMBIGUOUS)))&&!extended&&run->modes[n-1].modes<LAB_CLUSTER_MAX){
   extended=true;run->mode_request=LAB_CLUSTER_MAX;run->current=n-1;
   LabVerificationLevel previous=r->study.levels[n-1];status=solve_level(run,v->initial/pow(v->ratio,n-1),r->study.levels+n-1);
   if(status.code){r->study.levels[n-1]=previous;if(status.code==LAB_CANCELLED||status.code==LAB_CONFLICT)return status;if(!run->modes[n-1].modes)return status;}
   continue;
  }
  if(!t.first)break;
  unsigned lost=(unsigned)t.first-1,limit=buckling?8:12;
  if(run->modes[lost].modes>=limit||run->retried[lost])break;
  run->retried[lost]=true;run->mode_request=limit;run->current=lost;
  LabVerificationLevel previous=r->study.levels[lost];status=solve_level(run,v->initial/pow(v->ratio,lost),r->study.levels+lost);
  if(status.code){r->study.levels[lost]=previous;if(status.code==LAB_CANCELLED||status.code==LAB_CONFLICT)return status;break;}
 }
 /* Coarse levels whose mesh cannot represent the mode (weak MAC to the next finer level) are trimmed,
    never averaged in: the remaining series must be a chain of well-correlated levels (>= 0.90). */
 for(unsigned k=(unsigned)t.first;k+1<n;k++){if(t.mac_previous[k+1]>=.90&&!(t.flags[k+1]&LAB_MODE_FLAG_AMBIGUOUS)&&!(t.flags[k]&LAB_MODE_FLAG_DRIFT))break;t.first=k+1;}   /* a leading level is kept only if its link to the next is clean and it does not drift from the finest */
 for(unsigned k=(unsigned)t.first;k<n;k++){
  LabVerificationLevel *level=r->study.levels+k;
  level->value=t.value[k];level->lowest_value=t.lowest[k];level->mode_rank=t.rank[k];level->mac_previous=t.mac_previous[k];level->mac_second=t.mac_second[k];level->mode_flags=t.flags[k];
  level->cluster_size=t.cluster[k];level->identity_span=t.span[k];level->subspace_min=t.subspace_min[k];level->subspace_mean=t.subspace_mean[k];level->zone_energy=lab_mode_zone_energy(run->modes+k,t.vrank[k]);level->support_zone_energy=run->modes[k].support_fraction[t.vrank[k]];level->distortion_fraction=run->modes[k].distortion_fraction[t.vrank[k]];
  level->eigen_residual=run->modes[k].residuals[t.vrank[k]];level->residual=level->eigen_residual;level->mode_centroid=lab_mode_span_centroid(run->modes+k,t.vrank[k]);
 }
 r->study.cluster_window=t.window;r->study.finest_cluster=t.finest_cluster;r->study.cluster_complete=t.complete;
 /* The first retained level has no coarser partner: its own link flags describe nothing, but drift from the finest level still does. */
 if(t.first){memmove(r->study.levels,r->study.levels+t.first,(n-t.first)*sizeof *r->study.levels);r->study.count=n-t.first;r->study.dropped_levels=(unsigned)t.first;}
 r->study.levels[0].mac_previous=1;r->study.levels[0].mode_flags&=~(LAB_MODE_FLAG_AMBIGUOUS|LAB_MODE_FLAG_CLUSTER|LAB_MODE_FLAG_SPLIT|LAB_MODE_FLAG_MERGED);r->study.levels[0].subspace_min=r->study.levels[0].subspace_mean=0;
 return lab_result(LAB_OK,v->id,"tracked physical mode or cluster across refinement levels");
}
LabResult lab_verification_execute_compute(const LabProject *p,LabId id,LabVerificationCancel cancel,void *context,unsigned budget,LabComputeBackend backend,LabVerificationResult **out){if(!p||!out||!budget||(unsigned)backend>LAB_COMPUTE_AUTO)return lab_result(LAB_INVALID,id,"verification arguments");*out=NULL;const LabVerificationDefinition *v=lab_verification_study(p,id);if(!v)return lab_result(LAB_NOT_FOUND,id,"verification study missing");if(backend==LAB_COMPUTE_CUDA&&v->domain>2)return lab_result(LAB_GPU_UNSUPPORTED_OPERATION,id,"coupled lumped/mechanical verification retained on CPU");if(backend==LAB_COMPUTE_AUTO&&v->domain!=0)backend=LAB_COMPUTE_CPU;LabResult status=lab_validate(p);if(status.code)return status;LabVerificationResult *r=calloc(1,sizeof *r);if(!r)return lab_result(LAB_OOM,id,"verification result");r->definition=lab_editor_create();if(!r->definition||!lab_project_clone(&r->definition->project,p)){lab_verification_destroy(r);return lab_result(LAB_OOM,id,"verification frozen definition");}r->id=id;r->revision=lab_project_revision(p);r->definition_hash=lab_definition_hash(p);Run run={.base=lab_project(r->definition),.definition=*v,.cancel=cancel,.context=context,.hash=r->definition_hash,.budget=budget,.backend=backend,.compute={.backend=LAB_COMPUTE_CPU,.version=1,.precision_bits=64}};if(!run.hash){lab_verification_destroy(r);return lab_result(LAB_OOM,id,"verification identity");}if(v->domain==2&&v->kind==0){const LabFluidStudy *s=lab_fluid_study(p,v->target);const LabFluidMedium *m=lab_fluid_medium(p,s->medium);double h=v->initial/pow(v->ratio,v->levels-1),inv[3]={ceil(s->width/h)/s->width,ceil(s->height/h)/s->height,s->nz?ceil(s->depth/h)/s->depth:0},speed[3]={fabs(s->u)+fabs(s->ax)*v->duration,fabs(s->v)+fabs(s->ay)*v->duration,fabs(s->w)+fabs(s->az)*v->duration};for(size_t i=0;i<lab_fluid_bc_count(p);i++){const LabFluidBC *b=lab_fluid_bc_at(p,i);if(b->study==s->id){speed[0]=fmax(speed[0],fabs(b->u));speed[1]=fmax(speed[1],fabs(b->v));speed[2]=fmax(speed[2],fabs(b->w));}}double rate=0,diff=fmax(m->viscosity/m->density,m->conductivity/(m->density*m->specific_heat));for(unsigned a=0;a<3;a++)rate+=speed[a]*inv[a]+2*diff*inv[a]*inv[a];if(s->flow_model==2){double sound=sqrt(s->gas_gamma*s->gas_constant*s->temperature);rate=0;for(unsigned a=0;a<3;a++)rate+=(speed[a]+2*sound)*inv[a];}run.cfd_dt=fmin(s->dt,.2/fmax(rate,1e-30));}r->study=(LabVerificationStudy){.version=1,.target=v->target,.kind=(LabRefinementKind)v->kind,.count=v->levels,.absolute_tolerance=v->absolute_tolerance,.relative_tolerance=v->relative_tolerance};snprintf(r->study.metric,sizeof r->study.metric,"%s",v->name);double start=lab_monotonic_seconds();for(unsigned i=0;i<v->levels;i++){run.current=i;run.mode_request=v->domain==0&&(v->metric==2||v->metric==6)?(i+1<v->levels?6:4):0;status=solve_level(&run,v->initial/pow(v->ratio,i),r->study.levels+i);if(status.code){run_release(&run);lab_verification_destroy(r);return status;}}
 r->study.quantity=run.quantity;
 if(run.quantity==LAB_QUANTITY_TRACKED_MODE){status=track_modes(&run,v,r);if(status.code){run_release(&run);lab_verification_destroy(r);return status;}}
 run_release(&run);snprintf(r->study.unit,sizeof r->study.unit,"%s",run.unit);status=lab_verification_evaluate(&r->study,&r->evidence);if(status.code){lab_verification_destroy(r);return status;}r->seconds=lab_monotonic_seconds()-start;r->steps=run.steps;r->compute=run.compute;*out=r;return lab_result(LAB_OK,id,"verification evidence complete; inspect criteria and warnings");}

LabResult lab_verification_execute(const LabProject *p,LabId id,LabVerificationCancel cancel,void *context,LabVerificationResult **out){return lab_verification_execute_limit(p,id,cancel,context,1000000,out);}

LabResult lab_verification_execute_limit(const LabProject *p,LabId id,LabVerificationCancel cancel,void *context,unsigned budget,LabVerificationResult **out){return lab_verification_execute_compute(p,id,cancel,context,budget,LAB_COMPUTE_CPU,out);}
