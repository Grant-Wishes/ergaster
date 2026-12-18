#include "lab/verification.h"
#include "internal.h"
#include <math.h>
#include <float.h>
#include <string.h>
static bool finite_nonnegative(double x){return isfinite(x)&&x>=0;}
static LabResult invalid(const char *text){return lab_result(LAB_INVALID,0,text);}
const char *lab_numerical_confidence_name(LabNumericalConfidence v){static const char *n[]={"UNVERIFIED","POOR","FAIR","GOOD","STRONG"};return (unsigned)v<5?n[v]:"INVALID";}
const char *lab_convergence_trend_name(LabConvergenceTrend v){static const char *n[]={"INSUFFICIENT","MONOTONIC","OSCILLATORY","DIVERGING","STATIONARY"};return (unsigned)v<5?n[v]:"INVALID";}
const char *lab_evidence_stability_name(LabEvidenceStability v){static const char *n[]={"NOT_APPLICABLE","STABLE","UNSTABLE","UNKNOWN"};return (unsigned)v<4?n[v]:"UNKNOWN";}
const char *lab_stress_status_name(LabStressStatus v){static const char *n[]={"NOT_APPLICABLE","CONVERGED","HOTSPOT_SENSITIVE","SINGULARITY_SUSPECTED","UNVERIFIED"};return (unsigned)v<5?n[v]:"INVALID";}
const char *lab_mode_status_name(LabModeStatus v){static const char *n[]={"NOT_APPLICABLE","TRACKED","MODE_ORDER_CHANGED","MODE_CORRELATION_UNCERTAIN","MODE_LOST","TRACKED_CLUSTER","CLUSTER_SPLIT","CLUSTER_MERGED","CLUSTER_CORRELATION_UNCERTAIN","CLUSTER_TRUNCATED","LOAD_ZONE_MODE","SUPPORT_ZONE_MODE"};return (unsigned)v<12?n[v]:"INVALID";}
/* Statuses under which the tracked mode or cluster is a trustworthy identity of the critical factor. */
bool lab_mode_status_accepted(LabModeStatus v){return v==LAB_MODE_TRACKED||v==LAB_MODE_ORDER_CHANGED||v==LAB_MODE_TRACKED_CLUSTER||v==LAB_MODE_CLUSTER_SPLIT||v==LAB_MODE_CLUSTER_MERGED;}
const char *lab_peak_origin_name(unsigned o){return o==LAB_PEAK_SUPPORT?"SUPPORT":o==LAB_PEAK_LOAD?"LOAD_INTRODUCTION":"OTHER";}
const char *lab_verification_warning(unsigned bit){switch(bit){
case LAB_VERIFY_STRESS_SINGULAR:return "Governing raw stress keeps growing with refinement: singularity suspected, not a converged value";
case LAB_VERIFY_STRESS_HOTSPOT:return "Stress maximum is mesh/hotspot sensitive; use the converged region metric";
case LAB_VERIFY_STRESS_UNVERIFIED:return "Stress metric lacks evidence to classify convergence";
case LAB_VERIFY_MODE_UNCERTAIN:return "MODE_CORRELATION_UNCERTAIN: tracked physical mode is not reliably correlated across levels";case LAB_VERIFY_FAILED_SOLVER:return "Solver failed or residual exceeds its recorded tolerance";case LAB_VERIFY_MODEL_WARNING:return "Model validity warnings remain unresolved";case LAB_VERIFY_BALANCE_FAILED:return "Measured conservation criterion failed";case LAB_VERIFY_IRREGULAR_RATIO:return "Unequal refinement ratios: extrapolation withheld";case LAB_VERIFY_ROUNDOFF:return "Changes indistinguishable from roundoff or solver noise (below a millionth of the acceptance tolerance): read as zero, order indeterminate";case LAB_VERIFY_ORDER_UNSTABLE:return "Observed orders inconsistent across triplets";case LAB_VERIFY_NOT_REFINED:return "Two successive refinement changes have not met tolerance";case LAB_VERIFY_BALANCE_UNMEASURED:return "Conservation has not been measured";case LAB_VERIFY_UNSTABLE_EQUILIBRIUM:return "An accepted equilibrium is unstable: the reduced tangent has negative eigenvalues (stability depends on the load control)";case LAB_VERIFY_STABILITY_UNKNOWN:return "Equilibrium stability is not established: no inertia of the tangent (iterative solver or unusable factorization)";case LAB_VERIFY_PARTIAL_PATH:return "PARTIAL_PATH: an arc-length level ended before any requested stop (arc length at its minimum, no convergence or the increment capacity); its value belongs to the part of the path that was followed";case LAB_VERIFY_PATH_INCOMPLETE:return "CRITICAL_POINT: a nonlinear path stopped at the last stable equilibrium before an inertia change; its value is not the state at the requested load and is not a capacity";default:return "Unknown numerical warning";}}

typedef struct {bool same_sign,has_previous;double d_last,d_previous,rel_last,ratio,previous_ratio;} Increments;
static Increments increments(const double *f,size_t n){
 Increments r={0};double d1=f[n-2]-f[n-3],d2=f[n-1]-f[n-2];r.d_last=d2;r.d_previous=d1;r.rel_last=fabs(d2)/fmax(fabs(f[n-1]),DBL_MIN);
 r.same_sign=d1*d2>0;r.ratio=d1!=0?d2/d1:0;
 if(n>=4){double d0=f[n-3]-f[n-4];if(d0*d1>0){r.has_previous=true;r.previous_ratio=d1/d0;}}
 return r;
}
/* Phase 23F. The thresholds on the ratio of successive increments (0.6 converged, 0.8 non-decaying, 0.7 with a large last change) are the ones of a refinement
   ratio of two: a series of order p has the ratio 2^-p. When the ratios between the levels are not all equal (a ladder in an integer number of layers:
   1.5, 1.33, 1.5) the raw ratio of increments is not a convergence rate; the observed order of each triplet is solved from
   (f3 - f2) / (f2 - f1) = (h3^p - h2^p) / (h2^p - h1^p) as in the GCI procedure for non-uniform refinement (Celik et al., 2008), but with the SIGN kept (no
   absolute values): increments that grow give p <= 0 and a ratio >= 1, so a divergent series can never be read as converged. The ratio used by the thresholds is
   then 2^-p. A ladder with one constant ratio keeps the raw ratio (bit for bit as before). */
static double g_order(double x,double y,double p){ /* (x^p - y^p) / (1 - x^p), x = h2/h1, y = h3/h1 */
 if(fabs(p)<1e-9)return log(x/y)/-log(x);
 double xp=pow(x,p);return (xp-pow(y,p))/(1-xp);
}
static double signed_order(double h1,double h2,double h3,double r){
 double x=h2/h1,y=h3/h1,lo=-10,hi=20;
 if(r>=g_order(x,y,lo))return lo;
 if(r<=g_order(x,y,hi))return hi;
 for(unsigned i=0;i<80;i++){double mid=.5*(lo+hi);if(g_order(x,y,mid)>r)lo=mid;else hi=mid;}
 return .5*(lo+hi);
}
static bool uniform_ratio(const LabVerificationStudy *s){
 double first=0;
 for(size_t i=1;i<s->count;i++){double r=s->levels[i-1].resolution/s->levels[i].resolution;if(i==1)first=r;else if(fabs(r-first)>1e-6*fmax(r,first))return false;}
 return true;
}
static Increments level_increments(const LabVerificationStudy *s,const double *f){
 size_t n=s->count;Increments r=increments(f,n);
 if(uniform_ratio(s))return r;
 double d1=f[n-2]-f[n-3],d2=f[n-1]-f[n-2];
 if(d1*d2>0)r.ratio=pow(2,-signed_order(s->levels[n-3].resolution,s->levels[n-2].resolution,s->levels[n-1].resolution,d2/d1));
 if(r.has_previous){double d0=f[n-3]-f[n-4];r.previous_ratio=pow(2,-signed_order(s->levels[n-4].resolution,s->levels[n-3].resolution,s->levels[n-2].resolution,d1/d0));}
 return r;
}
/* Robust companion (weighted region mean) must itself be settled before a moving maximum is called a hotspot. */
static bool robust_settled(const LabVerificationStudy *s){
 double f[LAB_VERIFICATION_LEVELS]={0};for(size_t i=0;i<s->count;i++)f[i]=s->levels[i].region_mean;
 Increments r=level_increments(s,f);return r.rel_last<=.03&&(!r.same_sign||fabs(r.ratio)<=.8||r.rel_last<=.01);
}
static LabStressStatus classify_stress(const LabVerificationStudy *s,const LabNumericalEvidence *e,double *ratio,double *robust_ratio){
 size_t n=s->count;*ratio=0;*robust_ratio=0;
 if(n<3||(e->warnings&LAB_VERIFY_FAILED_SOLVER))return LAB_STRESS_UNVERIFIED;
 const LabVerificationLevel *fine=s->levels+n-1;
 if(s->quantity==LAB_QUANTITY_STRESS_REGION&&fine->region_elements<20)return LAB_STRESS_UNVERIFIED;
 /* the elements must resolve the wall: the measured local size when the series has one (stress classification lines), else the requested size */
 if(fine->minimum_thickness>0&&(fine->local_size>0?fine->local_size:fine->resolution)>2*fine->minimum_thickness)return LAB_STRESS_UNVERIFIED;
 /* Thresholds scale with the study's own relative tolerance (defaults reproduce 0.5%/1%/2%/3%/5%). */
 double tol=fmin(.1,fmax(.005,s->relative_tolerance));
 double f[LAB_VERIFICATION_LEVELS]={0},m[LAB_VERIFICATION_LEVELS]={0};for(size_t i=0;i<n;i++){f[i]=s->levels[i].value;m[i]=s->levels[i].region_mean;}
 Increments q=level_increments(s,f),mean=level_increments(s,m);*ratio=q.ratio;*robust_ratio=mean.ratio;bool robust=robust_settled(s);
 if(!q.same_sign){
  if(q.rel_last<=.5*tol&&robust)return LAB_STRESS_CONVERGED;
  return q.rel_last<=tol&&robust?LAB_STRESS_HOTSPOT_SENSITIVE:LAB_STRESS_UNVERIFIED;
 }
 if(fine->fit_residual>.03)return LAB_STRESS_UNVERIFIED; /* the straight-line support extrapolation does not describe the field */
 if(q.rel_last<=.05*tol)return LAB_STRESS_CONVERGED;      /* noise-level plateau */
 bool singular=q.rel_last>.25*tol&&((q.ratio>=.8&&(!q.has_previous||q.previous_ratio>=.8))||(q.rel_last>2.5*tol&&q.ratio>=.7));
 if(singular)return LAB_STRESS_SINGULARITY_SUSPECTED;
 if(q.ratio>=.8)return LAB_STRESS_UNVERIFIED;             /* changes that do not decay cannot be called converged */
 bool gci_ok=!(e->gci_relative_available&&e->gci_relative>2.5*tol);
 if(q.ratio<=.6&&q.rel_last<=1.5*tol&&gci_ok){
  const LabVerificationLevel *previous=fine-1;double dx=fine->peak_x-previous->peak_x,dy=fine->peak_y-previous->peak_y,dz=fine->peak_z-previous->peak_z,shift=sqrt(dx*dx+dy*dy+dz*dz);
  return shift>2*fine->resolution&&s->quantity==LAB_QUANTITY_STRESS_PEAK?LAB_STRESS_HOTSPOT_SENSITIVE:LAB_STRESS_CONVERGED;
 }
 return robust?LAB_STRESS_HOTSPOT_SENSITIVE:LAB_STRESS_UNVERIFIED;
}
/* Mode-correlation thresholds follow the Modal Assurance Criterion: >=0.90 correlated, 0.80..0.90 uncertain, below that the
   physical mode is lost. A cluster link uses the subspace capture of the tracked mode instead of a single-vector MAC.
   Precedence: lost > load-zone mode > truncated cluster > uncertain (cluster or single mode) > accepted statuses.
   Accepted statuses keep what happened: order change, split or merge of the cluster, cluster identity, plain tracking. */
static LabModeStatus classify_modes(const LabVerificationStudy *s,double *minimum,unsigned *switches,unsigned *splits,unsigned *merges,double *subspace){
 *minimum=1;*switches=*splits=*merges=0;*subspace=1;bool uncertain=s->count<3,lost=false,cluster_uncertain=false,cluster=s->finest_cluster>1; /* trimmed coarse levels are reported, not penalized: too few remaining levels are */
 for(size_t i=0;i<s->count;i++){
  const LabVerificationLevel *v=s->levels+i;if(v->mode_flags&LAB_MODE_FLAG_SWITCHED)(*switches)++;
  if(v->mode_flags&LAB_MODE_FLAG_SPLIT)(*splits)++;
  if(v->mode_flags&LAB_MODE_FLAG_MERGED)(*merges)++;
  if(v->mode_flags&LAB_MODE_FLAG_CLUSTER)cluster=true;
  if(v->mode_flags&LAB_MODE_FLAG_DRIFT)uncertain=true;
  if(i&&v->subspace_min>0)*subspace=fmin(*subspace,v->subspace_min);
  if(!i)continue;
  *minimum=fmin(*minimum,v->mac_previous);
  if(v->mac_previous<.80)lost=true;
  else if(v->mac_previous<.90||(v->mode_flags&LAB_MODE_FLAG_AMBIGUOUS)){uncertain=true;if(v->mode_flags&LAB_MODE_FLAG_CLUSTER)cluster_uncertain=true;}
 }
 if(lost)return LAB_MODE_LOST;
 if(s->count&&s->levels[s->count-1].zone_energy>=.80)return LAB_MODE_LOAD_ZONE;
 if(s->count&&s->levels[s->count-1].support_zone_energy>=.80)return LAB_MODE_SUPPORT_ZONE;
 if(s->finest_cluster>0&&!s->cluster_complete)return LAB_MODE_CLUSTER_TRUNCATED;
 if(uncertain)return cluster_uncertain?LAB_MODE_CLUSTER_UNCERTAIN:LAB_MODE_CORRELATION_UNCERTAIN;
 if(*switches)return LAB_MODE_ORDER_CHANGED;
 if(*splits)return LAB_MODE_CLUSTER_SPLIT;
 if(*merges)return LAB_MODE_CLUSTER_MERGED;
 return cluster?LAB_MODE_TRACKED_CLUSTER:LAB_MODE_TRACKED;
}
LabResult lab_verification_evaluate(const LabVerificationStudy *s,LabNumericalEvidence *out){
 if(!s||!out||s->version!=LAB_VERIFICATION_VERSION||(unsigned)s->kind>LAB_REFINE_LOAD_STEP||(unsigned)s->quantity>LAB_QUANTITY_STRESS_LINEARIZED||s->dropped_levels>LAB_VERIFICATION_LEVELS||s->count<1||s->count>LAB_VERIFICATION_LEVELS||!memchr(s->metric,0,sizeof s->metric)||!s->metric[0]||!memchr(s->unit,0,sizeof s->unit)||!finite_nonnegative(s->absolute_tolerance)||!finite_nonnegative(s->relative_tolerance)||(s->absolute_tolerance==0&&s->relative_tolerance==0)||!finite_nonnegative(s->cluster_window)||s->cluster_window>.25+1e-9||s->finest_cluster>16)return invalid("invalid verification definition/version/tolerances");
 LabNumericalEvidence e={.version=LAB_VERIFICATION_VERSION,.count=s->count,.trend=LAB_TREND_INSUFFICIENT,.confidence=LAB_NUM_UNVERIFIED,.path_complete=true};
 bool regular=true,stationary=true,monotonic=true,decreasing=true,last_zero=false;double ratio=0,last_delta=0,last_abs=0,last_counted=0,previous_order=0;size_t order_count=0;bool stable=true;
 for(size_t i=0;i<s->count;i++){
  const LabVerificationLevel *v=s->levels+i;e.structural_solver[i]=v->structural_solver;
  if(!lab_spd_evidence_valid(&v->structural_solver))return invalid("invalid structural solver evidence");
  if(!finite_nonnegative(v->raw_peak)||!finite_nonnegative(v->region_mean)||!finite_nonnegative(v->region_percentile)||!finite_nonnegative(v->recovery_error)||!finite_nonnegative(v->minimum_thickness)||!finite_nonnegative(v->fit_residual)||!finite_nonnegative(v->local_size)||!isfinite(v->peak_x)||!isfinite(v->peak_y)||!isfinite(v->peak_z)||!finite_nonnegative(v->lowest_value)||!finite_nonnegative(v->mac_previous)||v->mac_previous>1+1e-9||!finite_nonnegative(v->mac_second)||v->mac_second>1+1e-9||!finite_nonnegative(v->eigen_residual)||!finite_nonnegative(v->mode_centroid)||v->mode_centroid>1+1e-9||v->peak_origin>LAB_PEAK_LOAD||v->mode_rank>=64||v->mode_flags>63||v->cluster_size>16||v->identity_span>16||!finite_nonnegative(v->subspace_min)||v->subspace_min>1+1e-9||!finite_nonnegative(v->subspace_mean)||v->subspace_mean>1+1e-9||!finite_nonnegative(v->zone_energy)||v->zone_energy>1+1e-9||!finite_nonnegative(v->support_zone_energy)||v->support_zone_energy>1+1e-9||!finite_nonnegative(v->distortion_fraction)||v->distortion_fraction>1+1e-9)return invalid("invalid structural stress/mode evidence");
  if(!isfinite(v->resolution)||v->resolution<=0||!isfinite(v->value)||!finite_nonnegative(v->residual)||!isfinite(v->solver_tolerance)||v->solver_tolerance<=0||!finite_nonnegative(v->balance)||!finite_nonnegative(v->balance_tolerance)||!v->solver_version||!v->model_version)return invalid("nonfinite/invalid verification level");
  if(i&&(v->resolution>=s->levels[i-1].resolution||v->design_hash!=s->levels[0].design_hash||v->solver_version!=s->levels[0].solver_version||v->model_version!=s->levels[0].model_version))return lab_result(LAB_CONFLICT,s->target,"refinement requires decreasing resolution and matching design/model/solver identity");
  if(!v->converged||v->residual>v->solver_tolerance||(v->structural_solver.solves&&v->structural_solver.pcg.outcome!=LAB_PCG_CONVERGED))e.warnings|=LAB_VERIFY_FAILED_SOLVER;
  if(v->warnings)e.warnings|=LAB_VERIFY_MODEL_WARNING;
  if(v->stability==LAB_EVIDENCE_STABILITY_UNSTABLE){e.warnings|=LAB_VERIFY_UNSTABLE_EQUILIBRIUM;e.unstable_levels++;}
  if(v->stability==LAB_EVIDENCE_STABILITY_UNKNOWN){e.warnings|=LAB_VERIFY_STABILITY_UNKNOWN;e.unknown_levels++;}
  /* termination is the code of LabNonlinearTermination: 0 COMPLETE and 5..10 (the requested arc-length stops) leave a complete path; 1 is a critical point of a
     load-controlled path, 11..13 a partial arc-length path. 2..4 never accompany a published result. */
  if(v->termination>13||(v->termination>=2&&v->termination<=4))return invalid("invalid nonlinear termination evidence");
  if(v->termination==1){e.critical_levels++;e.warnings|=LAB_VERIFY_PATH_INCOMPLETE;if(!e.termination)e.termination=v->termination;}
  else if(v->termination>=11){e.partial_levels++;e.warnings|=LAB_VERIFY_PARTIAL_PATH;if(!e.termination)e.termination=v->termination;}
  {static const unsigned severity[4]={0,1,3,2};if(v->stability>3)return invalid("invalid nonlinear stability evidence");if(severity[v->stability]>severity[e.stability_status])e.stability_status=(LabEvidenceStability)v->stability;}
  if(!v->balance_measured)e.warnings|=LAB_VERIFY_BALANCE_UNMEASURED;else if(v->balance>v->balance_tolerance)e.warnings|=LAB_VERIFY_BALANCE_FAILED;
  if(!i)continue;
  double delta=v->value-s->levels[i-1].value,change=fabs(delta),scale=fmax(fabs(v->value),fabs(s->levels[i-1].value));
  if(!isfinite(delta))return invalid("overflow in verification differences");
  e.absolute_change[i]=change;e.relative_change[i]=scale>0?change/scale:0;
  /* A change at or below the zero floor is a zero change: the roundoff of the value itself, or a millionth of the change the study accepts as converged
     (LAB_VERIFICATION_ZERO_CHANGE x (absolute + relative x scale)), whichever is larger. Solver and assembly noise (a beam that is exact at every level differs by 1e-13 ... 4e-12
     between levels) lives there. A zero change never makes a ladder OSCILLATORY or DIVERGING, never yields an observed order, and a ladder of zero changes is
     STATIONARY; the reported absolute and relative changes stay the raw ones. Before this rule a growing noise (1.25e-14, then 5.07e-14) read DIVERGING. */
  double roundoff=64*DBL_EPSILON*fmax(scale,DBL_MIN),zero_floor=fmax(roundoff,LAB_VERIFICATION_ZERO_CHANGE*(s->absolute_tolerance+s->relative_tolerance*scale));
  bool zero=change<=zero_floor;double counted=zero?0:delta;
  if(!zero)stationary=false;else e.warnings|=LAB_VERIFY_ROUNDOFF;
  double r=s->levels[i-1].resolution/v->resolution;if(!isfinite(r))return invalid("overflow in refinement ratio");
  if(i==1)ratio=r;else if(fabs(r-ratio)>1e-6*fmax(r,ratio))regular=false;
  if(i>1){if(counted*last_counted<0)monotonic=false;if(fabs(counted)>fabs(last_counted)*(1+1e-8))decreasing=false;
   if(!zero&&!last_zero&&delta*last_delta>0&&last_abs>change&&regular&&ratio>1.01){double order=log(last_abs/change)/log(ratio);if(isfinite(order)&&order>0&&order<20){if(order_count&&fabs(order-previous_order)>.2*fmax(order,previous_order))stable=false;previous_order=order;order_count++;e.observed_order=order;}}
  }
  last_delta=delta;last_abs=change;last_counted=counted;last_zero=zero;
 }
 if(!regular)e.warnings|=LAB_VERIFY_IRREGULAR_RATIO;
 if(!stable)e.warnings|=LAB_VERIFY_ORDER_UNSTABLE;
 if(s->count>=3)e.trend=stationary?LAB_TREND_STATIONARY:!monotonic?LAB_TREND_OSCILLATORY:!decreasing?LAB_TREND_DIVERGING:LAB_TREND_MONOTONIC;
 if(s->count>=3){
  e.criterion_met=true;for(size_t i=s->count-2;i<s->count;i++){double scale=fmax(fabs(s->levels[i].value),fabs(s->levels[i-1].value));if(e.absolute_change[i]>s->absolute_tolerance+s->relative_tolerance*scale)e.criterion_met=false;}
 }
 if(!e.criterion_met)e.warnings|=LAB_VERIFY_NOT_REFINED;
 /* Extrapolation describes discretization, never tolerance-refinement algebraic
    error. Three points estimate order; a fourth checks order stability. */
 if(s->kind!=LAB_REFINE_TOLERANCE&&s->count>=3&&e.trend==LAB_TREND_MONOTONIC&&regular&&stable&&order_count==s->count-2&&!(e.warnings&(LAB_VERIFY_FAILED_SOLVER|LAB_VERIFY_ROUNDOFF))){
  double denominator=expm1(e.observed_order*log(ratio)),fine=s->levels[s->count-1].value;
  e.extrapolated_value=fine+last_delta/denominator;e.estimated_error=fabs(last_delta/denominator);e.gci_absolute=1.25*e.estimated_error;
  e.extrapolation_available=isfinite(e.extrapolated_value)&&isfinite(e.gci_absolute);e.order_stable=order_count>=2;
  if(e.extrapolation_available&&fabs(fine)>DBL_MIN){e.gci_relative=e.gci_absolute/fabs(fine);e.gci_relative_available=isfinite(e.gci_relative);}
 }
 if(e.warnings&(LAB_VERIFY_FAILED_SOLVER|LAB_VERIFY_BALANCE_FAILED))e.confidence=LAB_NUM_POOR;
 else if(s->count>=3){e.confidence=e.criterion_met?LAB_NUM_GOOD:LAB_NUM_FAIR;if((e.warnings&LAB_VERIFY_MODEL_WARNING)||e.trend==LAB_TREND_OSCILLATORY||e.trend==LAB_TREND_DIVERGING)e.confidence=LAB_NUM_FAIR;if(e.confidence==LAB_NUM_GOOD&&e.extrapolation_available&&e.order_stable&&!(e.warnings&LAB_VERIFY_BALANCE_UNMEASURED))e.confidence=LAB_NUM_STRONG;}
 if(s->quantity==LAB_QUANTITY_STRESS_PEAK||s->quantity==LAB_QUANTITY_STRESS_REGION||s->quantity==LAB_QUANTITY_STRESS_LINEARIZED){
  e.stress_status=classify_stress(s,&e,&e.stress_ratio,&e.stress_robust_ratio);e.stress_origin=s->levels[s->count-1].peak_origin;
  if(e.stress_status==LAB_STRESS_SINGULARITY_SUSPECTED){e.warnings|=LAB_VERIFY_STRESS_SINGULAR;if(e.confidence>LAB_NUM_POOR)e.confidence=LAB_NUM_POOR;}
  else if(e.stress_status==LAB_STRESS_HOTSPOT_SENSITIVE){e.warnings|=LAB_VERIFY_STRESS_HOTSPOT;if(e.confidence>LAB_NUM_FAIR)e.confidence=LAB_NUM_FAIR;}
  else if(e.stress_status==LAB_STRESS_UNVERIFIED){e.warnings|=LAB_VERIFY_STRESS_UNVERIFIED;if(e.confidence>LAB_NUM_FAIR)e.confidence=LAB_NUM_FAIR;}
 }
 if(s->quantity==LAB_QUANTITY_TRACKED_MODE){
  e.mode_status=classify_modes(s,&e.mode_minimum_mac,&e.mode_switches,&e.cluster_splits,&e.cluster_merges,&e.subspace_minimum);e.cluster_members=s->finest_cluster;
  if(!lab_mode_status_accepted(e.mode_status)){e.warnings|=LAB_VERIFY_MODE_UNCERTAIN;if(e.confidence>LAB_NUM_POOR)e.confidence=LAB_NUM_POOR;}
 }
 /* A path that stopped at a critical point is not evidence about the requested load: never better than POOR. */
 if(e.warnings&(LAB_VERIFY_PATH_INCOMPLETE|LAB_VERIFY_PARTIAL_PATH)&&e.confidence>LAB_NUM_POOR)e.confidence=LAB_NUM_POOR;
 /* An unstable accepted equilibrium is never GOOD evidence; an unestablished stability caps the confidence at FAIR. */
 if(e.warnings&LAB_VERIFY_UNSTABLE_EQUILIBRIUM){if(e.confidence>LAB_NUM_POOR)e.confidence=LAB_NUM_POOR;}
 else if(e.warnings&LAB_VERIFY_STABILITY_UNKNOWN){if(e.confidence>LAB_NUM_FAIR)e.confidence=LAB_NUM_FAIR;}
 e.path_complete=e.critical_levels==0&&e.partial_levels==0;
 *out=e;return lab_result(LAB_OK,s->target,"numerical evidence evaluated; not physical validation");
}
bool lab_evidence_verified(const LabVerificationStudy *s,const LabNumericalEvidence *e){
 if(!s||!e||s->count<3||!e->criterion_met||(e->warnings&(LAB_VERIFY_FAILED_SOLVER|LAB_VERIFY_BALANCE_FAILED|LAB_VERIFY_UNSTABLE_EQUILIBRIUM|LAB_VERIFY_PATH_INCOMPLETE|LAB_VERIFY_PARTIAL_PATH)))return false;
 if((s->quantity==LAB_QUANTITY_STRESS_PEAK||s->quantity==LAB_QUANTITY_STRESS_REGION||s->quantity==LAB_QUANTITY_STRESS_LINEARIZED)&&e->stress_status!=LAB_STRESS_CONVERGED)return false;
 if(s->quantity==LAB_QUANTITY_TRACKED_MODE&&!lab_mode_status_accepted(e->mode_status))return false;
 return e->confidence>=LAB_NUM_GOOD;
}
LabResult lab_verification_field_difference(const double *a,const double *b,const double *w,size_t n,LabFieldDifference *out){
 if(!a||!b||!out||!n||n>10000000)return invalid("field difference requires aligned fields, 1..10000000 entries");
 double norm=0,base=0,maximum=0,weight=0;
 for(size_t i=0;i<n;i++){double wi=w?w[i]:1,d=b[i]-a[i];if(!isfinite(a[i])||!isfinite(b[i])||!finite_nonnegative(wi)||!isfinite(d))return invalid("nonfinite field/weight");norm=hypot(norm,sqrt(wi)*d);base=hypot(base,sqrt(wi)*b[i]);maximum=fmax(maximum,fabs(d));weight+=wi;}
 if(!isfinite(norm)||!isfinite(base)||!isfinite(weight)||weight<=0)return invalid("field norm overflow or zero measure");
 if(base>0&&!isfinite(norm/base))return invalid("relative field norm overflow");
 *out=(LabFieldDifference){.absolute_l2=norm/sqrt(weight),.maximum=maximum,.relative_available=base>0,.relative_l2=base>0?norm/base:0};return lab_result(LAB_OK,0,"weighted RMS and relative L2 on aligned fields");
}
LabResult lab_verification_balance(double in,double outflow,double stored,double sink,double atol,double rtol,LabBalance *out){
 if(!out||!isfinite(in)||!isfinite(outflow)||!isfinite(stored)||!isfinite(sink)||!finite_nonnegative(atol)||!finite_nonnegative(rtol))return invalid("nonfinite balance");
 double residual=in-outflow-stored-sink,scale=fmax(fmax(fabs(in),fabs(outflow)),fmax(fabs(stored),fabs(sink)));
 if(!isfinite(residual))return invalid("balance overflow");
 *out=(LabBalance){in,outflow,stored,sink,residual,scale>0?residual/scale:0,fabs(residual)<=atol+rtol*scale};return lab_result(LAB_OK,0,"explicit transfers, storage and model sinks");
}
LabResult lab_verification_run(const LabVerificationStudy *definition,LabVerificationSolve solve,LabVerificationCancel cancel,void *context,LabVerificationStudy *completed,LabNumericalEvidence *evidence){
 if(!definition||!solve||!completed||!evidence||definition->count<1||definition->count>LAB_VERIFICATION_LEVELS)return invalid("invalid verification runner");
 LabVerificationStudy result=*definition;
 for(size_t i=0;i<result.count;i++){if(cancel&&cancel(context))return lab_result(LAB_CONFLICT,result.target,"verification cancelled; no partial evidence published");double h=result.levels[i].resolution;LabResult r=solve(context,h,result.levels+i);if(r.code)return r;result.levels[i].resolution=h;}
 LabNumericalEvidence e;LabResult r=lab_verification_evaluate(&result,&e);if(r.code)return r;*completed=result;*evidence=e;return r;
}
