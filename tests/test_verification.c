#include "lab/verification.h"
#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <string.h>
static LabVerificationStudy sequence(void){LabVerificationStudy s={.version=1,.kind=LAB_REFINE_SPACE,.count=4,.metric="displacement",.unit="m",.relative_tolerance=.01};for(size_t i=0;i<s.count;i++){double h=ldexp(.1,-(int)i);s.levels[i]=(LabVerificationLevel){.resolution=h,.value=2+3*h*h,.residual=1e-11,.solver_tolerance=1e-9,.balance=1e-12,.balance_tolerance=1e-8,.balance_measured=true,.converged=true,.design_hash=5,.solver_version=1,.model_version=1};}return s;}
static LabResult solve(void *ctx,double h,LabVerificationLevel *out){(void)ctx;*out=sequence().levels[0];out->value=2+3*h*h;return (LabResult){.code=LAB_OK};}
static bool cancelled(void *ctx){return ctx!=NULL;}
/* v0.1 (17 Dec 2026): a change at or below the zero floor, max(64 eps |f|, LAB_VERIFICATION_ZERO_CHANGE x (absolute + relative x |f|)), is a zero change. A beam that
   is exact at every level (the strut of the demo: the same tip value up to solver noise) read DIVERGING when its noise grew from one level to the next. */
static void zero_changes(void){
 LabVerificationStudy s=sequence();LabNumericalEvidence e;s.absolute_tolerance=1e-9;s.relative_tolerance=.03;
 /* identical values: STATIONARY, converged, no order and no extrapolation */
 for(size_t i=0;i<s.count;i++)s.levels[i].value=2.5e-3;
 assert(!lab_verification_evaluate(&s,&e).code&&e.trend==LAB_TREND_STATIONARY&&e.criterion_met&&e.observed_order==0&&!e.extrapolation_available&&e.confidence==LAB_NUM_GOOD&&lab_evidence_verified(&s,&e));
 /* the same value with solver noise that grows (1.25e-14, then 5.07e-14 and 3.9e-12 on 2.5 mm): STATIONARY with the roundoff warning, never DIVERGING; the raw changes are reported */
 const double growing[4]={0,1.25e-14,6.32e-14,3.9632e-12};for(size_t i=0;i<s.count;i++)s.levels[i].value=2.5e-3+growing[i];
 assert(!lab_verification_evaluate(&s,&e).code&&e.trend==LAB_TREND_STATIONARY&&(e.warnings&LAB_VERIFY_ROUNDOFF)&&e.criterion_met&&e.observed_order==0&&!e.extrapolation_available);
 assert(e.absolute_change[3]>3.8e-12&&e.absolute_change[3]<4e-12);
 /* noise of alternating sign: STATIONARY, not OSCILLATORY */
 const double alternating[4]={0,1e-13,-2e-13,3e-13};for(size_t i=0;i<s.count;i++)s.levels[i].value=2.5e-3+alternating[i];
 assert(!lab_verification_evaluate(&s,&e).code&&e.trend==LAB_TREND_STATIONARY);
 /* the floor is a millionth of what the study accepts (here 7.6e-11 m): changes that grow above it are still a DIVERGING ladder */
 const double diverging[4]={0,1e-10,1e-9,1e-8};for(size_t i=0;i<s.count;i++)s.levels[i].value=2.5e-3+diverging[i];
 assert(!lab_verification_evaluate(&s,&e).code&&e.trend==LAB_TREND_DIVERGING);
 /* a ladder that converges into the noise: MONOTONIC, the order of the triplet that is not noise (2), no extrapolation from a noise change */
 s=sequence();s.absolute_tolerance=1e-9;s.relative_tolerance=.03;s.levels[3].value=s.levels[2].value+1e-15;
 assert(!lab_verification_evaluate(&s,&e).code&&e.trend==LAB_TREND_MONOTONIC&&(e.warnings&LAB_VERIFY_ROUNDOFF)&&fabs(e.observed_order-2)<1e-9&&!e.extrapolation_available);
 /* the analytic ladder itself is untouched by the rule: order 2, extrapolated to 2 */
 s=sequence();s.absolute_tolerance=1e-9;s.relative_tolerance=.03;assert(!lab_verification_evaluate(&s,&e).code&&e.trend==LAB_TREND_MONOTONIC&&!(e.warnings&LAB_VERIFY_ROUNDOFF)&&fabs(e.observed_order-2)<1e-10&&e.extrapolation_available&&fabs(e.extrapolated_value-2)<1e-12);
 /* the floor needs a tolerance: with none given the study is refused as before */
 s.absolute_tolerance=0;s.relative_tolerance=0;assert(lab_verification_evaluate(&s,&e).code==LAB_INVALID);
 puts("verification: zero changes (identical values, growing or alternating solver noise) read STATIONARY; growth above the floor stays DIVERGING PASS");
}
/* Singularity-aware stress classification and tracked-mode status from synthetic level sequences. */
static LabVerificationStudy stress_study(LabVerificationQuantity q,const double *value,const double *mean,size_t n){
 LabVerificationStudy s={.version=1,.kind=LAB_REFINE_SPACE,.count=n,.quantity=q,.metric="stress",.unit="Pa",.relative_tolerance=.02};
 for(size_t i=0;i<n;i++)s.levels[i]=(LabVerificationLevel){.resolution=ldexp(.01,-(int)i),.value=value[i],.region_mean=mean[i],.region_percentile=mean[i],.raw_peak=value[i],.region_elements=200,.residual=1e-11,.solver_tolerance=1e-9,.balance=1e-12,.balance_tolerance=1e-8,.balance_measured=true,.converged=true,.design_hash=7,.solver_version=1,.model_version=1};
 return s;
}
static LabStressStatus stress_of(LabVerificationQuantity q,const double *value,const double *mean,size_t n,LabNumericalEvidence *e){LabVerificationStudy s=stress_study(q,value,mean,n);assert(!lab_verification_evaluate(&s,e).code);return e->stress_status;}
static void stress_and_modes(void){
 LabNumericalEvidence e;const double flat[4]={20,20,20,20};
 double converged[]={100e6,105e6,106e6};assert(stress_of(LAB_QUANTITY_STRESS_REGION,converged,flat,3,&e)==LAB_STRESS_CONVERGED&&e.stress_ratio<.3&&lab_evidence_verified(&(LabVerificationStudy){0},&e)==false);
 /* A point-load/support peak: same-sign increments that do not decay (log-type, R=1) or grow (power law, R>1). */
 double logarithmic[]={40e6,50e6,60e6,70e6},power[]={42.4e6,49.8e6,60.2e6};assert(stress_of(LAB_QUANTITY_STRESS_PEAK,logarithmic,flat,4,&e)==LAB_STRESS_SINGULARITY_SUSPECTED&&(e.warnings&LAB_VERIFY_STRESS_SINGULAR)&&e.confidence<=LAB_NUM_POOR);
 assert(stress_of(LAB_QUANTITY_STRESS_PEAK,power,flat,3,&e)==LAB_STRESS_SINGULARITY_SUSPECTED&&e.stress_ratio>1.3);
 /* Slowly decaying (0.6<R<0.8) maximum with a settled robust companion is a hotspot, not a singularity. */
 double hotspot[]={100e6,108e6,113e6};assert(stress_of(LAB_QUANTITY_STRESS_PEAK,hotspot,flat,3,&e)==LAB_STRESS_HOTSPOT_SENSITIVE&&(e.warnings&LAB_VERIFY_STRESS_HOTSPOT)&&e.confidence<=LAB_NUM_FAIR);
 /* The same moving maximum with an unsettled robust metric cannot be classified. */
 double drifting[]={20e6,30e6,45e6};assert(stress_of(LAB_QUANTITY_STRESS_PEAK,hotspot,drifting,3,&e)==LAB_STRESS_UNVERIFIED);
 /* Sampling-level oscillation (<1%) is converged; a larger alternating swing is not. */
 double noise[]={38.3e6,37.4e6,37.7e6},swing[]={30e6,45e6,34e6};assert(stress_of(LAB_QUANTITY_STRESS_REGION,noise,flat,3,&e)==LAB_STRESS_CONVERGED);assert(stress_of(LAB_QUANTITY_STRESS_REGION,swing,flat,3,&e)==LAB_STRESS_UNVERIFIED);
 /* Increments that hardly decay (R ~ 0.9, 0.45 % steps) are not convergence; a noise-level plateau is; a poor support fit never is. */
 double creeping[]={100e6,100.5e6,100.95e6};assert(stress_of(LAB_QUANTITY_STRESS_REGION,creeping,flat,3,&e)==LAB_STRESS_UNVERIFIED);
 double plateau[]={100e6,100.05e6,100.09e6};assert(stress_of(LAB_QUANTITY_STRESS_REGION,plateau,flat,3,&e)==LAB_STRESS_CONVERGED);
 LabVerificationStudy poor=stress_study(LAB_QUANTITY_STRESS_REGION,converged,flat,3);poor.levels[2].fit_residual=.08;assert(!lab_verification_evaluate(&poor,&e).code&&e.stress_status==LAB_STRESS_UNVERIFIED);
 /* Too few levels, too few region elements, or a failed solve: UNVERIFIED, never CONVERGED. */
 assert(stress_of(LAB_QUANTITY_STRESS_REGION,converged,flat,2,&e)==LAB_STRESS_UNVERIFIED);
 LabVerificationStudy few=stress_study(LAB_QUANTITY_STRESS_REGION,converged,flat,3);few.levels[2].region_elements=5;assert(!lab_verification_evaluate(&few,&e).code&&e.stress_status==LAB_STRESS_UNVERIFIED);
 LabVerificationStudy failed=stress_study(LAB_QUANTITY_STRESS_REGION,converged,flat,3);failed.levels[1].converged=false;assert(!lab_verification_evaluate(&failed,&e).code&&e.stress_status==LAB_STRESS_UNVERIFIED);
 LabVerificationStudy thin=stress_study(LAB_QUANTITY_STRESS_REGION,converged,flat,3);for(size_t i=0;i<3;i++)thin.levels[i].minimum_thickness=1e-3/8;assert(!lab_verification_evaluate(&thin,&e).code&&e.stress_status==LAB_STRESS_UNVERIFIED);
 LabVerificationStudy generic=sequence();assert(!lab_verification_evaluate(&generic,&e).code&&e.stress_status==LAB_STRESS_NOT_APPLICABLE&&e.mode_status==LAB_MODE_NOT_APPLICABLE);
 /* Verified only for a CONVERGED stress with GOOD confidence. */
 double settled[]={100e6,101e6,101.2e6,101.25e6};LabVerificationStudy ok=stress_study(LAB_QUANTITY_STRESS_REGION,settled,flat,4);ok.relative_tolerance=.02;assert(!lab_verification_evaluate(&ok,&e).code&&e.stress_status==LAB_STRESS_CONVERGED&&lab_evidence_verified(&ok,&e));
 LabVerificationStudy peak=stress_study(LAB_QUANTITY_STRESS_PEAK,logarithmic,flat,4);assert(!lab_verification_evaluate(&peak,&e).code&&!lab_evidence_verified(&peak,&e));
 /* Tracked modes: correlated, order change (still correlated), uncertain and lost. */
 LabVerificationStudy modes=sequence();modes.quantity=LAB_QUANTITY_TRACKED_MODE;for(size_t i=0;i<modes.count;i++){modes.levels[i].mac_previous=i?.99:1;modes.levels[i].lowest_value=modes.levels[i].value;}
 assert(!lab_verification_evaluate(&modes,&e).code&&e.mode_status==LAB_MODE_TRACKED&&e.mode_switches==0&&lab_evidence_verified(&modes,&e));
 modes.levels[1].mode_flags=LAB_MODE_FLAG_SWITCHED;modes.levels[1].mode_rank=1;assert(!lab_verification_evaluate(&modes,&e).code&&e.mode_status==LAB_MODE_ORDER_CHANGED&&e.mode_switches==1&&lab_evidence_verified(&modes,&e));
 modes.levels[2].mac_previous=.85;assert(!lab_verification_evaluate(&modes,&e).code&&e.mode_status==LAB_MODE_CORRELATION_UNCERTAIN&&(e.warnings&LAB_VERIFY_MODE_UNCERTAIN)&&e.confidence<=LAB_NUM_POOR&&!lab_evidence_verified(&modes,&e)&&fabs(e.mode_minimum_mac-.85)<1e-12);
 modes.levels[2].mac_previous=.99;modes.levels[3].mode_flags=LAB_MODE_FLAG_AMBIGUOUS;assert(!lab_verification_evaluate(&modes,&e).code&&e.mode_status==LAB_MODE_CORRELATION_UNCERTAIN);
 modes.levels[3].mode_flags=0;modes.levels[3].mac_previous=.55;assert(!lab_verification_evaluate(&modes,&e).code&&e.mode_status==LAB_MODE_LOST&&!lab_evidence_verified(&modes,&e));
 modes.levels[3].mac_previous=.99;modes.dropped_levels=1;assert(!lab_verification_evaluate(&modes,&e).code&&e.mode_status==LAB_MODE_ORDER_CHANGED&&lab_evidence_verified(&modes,&e));  /* trimmed coarse levels are reported, not penalized */
 {LabVerificationStudy two=modes;two.count=2;assert(!lab_verification_evaluate(&two,&e).code&&e.mode_status==LAB_MODE_CORRELATION_UNCERTAIN&&!lab_evidence_verified(&two,&e));}  /* fewer than three correlated levels */
 modes.dropped_levels=0;modes.levels[1].mac_previous=1.5;assert(lab_verification_evaluate(&modes,&e).code);
 /* Phase 20 clusters. Accepted identities: cluster minimum with a stable subspace, split and merge events. Never verified: uncertain or truncated clusters,
    a mode that lives in the load-introduction zone, drift from the finest level. Precedence: lost, load zone, truncated, uncertain, then the accepted statuses. */
 {
  LabVerificationStudy c=sequence();c.quantity=LAB_QUANTITY_TRACKED_MODE;c.cluster_window=.0125;c.finest_cluster=2;c.cluster_complete=true;
  for(size_t i=0;i<c.count;i++){c.levels[i].mac_previous=i?.99:1;c.levels[i].lowest_value=c.levels[i].value;c.levels[i].cluster_size=2;c.levels[i].subspace_min=i?.97:0;c.levels[i].subspace_mean=i?.98:0;}
  assert(!lab_verification_evaluate(&c,&e).code&&e.mode_status==LAB_MODE_TRACKED_CLUSTER&&e.cluster_members==2&&fabs(e.subspace_minimum-.97)<1e-12&&lab_evidence_verified(&c,&e)&&lab_mode_status_accepted(e.mode_status));
  c.levels[1].mode_flags=LAB_MODE_FLAG_CLUSTER;c.finest_cluster=1;assert(!lab_verification_evaluate(&c,&e).code&&e.mode_status==LAB_MODE_TRACKED_CLUSTER&&lab_evidence_verified(&c,&e));   /* a cluster link alone */
  c.levels[2].mode_flags=LAB_MODE_FLAG_SPLIT;assert(!lab_verification_evaluate(&c,&e).code&&e.mode_status==LAB_MODE_CLUSTER_SPLIT&&e.cluster_splits==1&&lab_evidence_verified(&c,&e));
  c.levels[2].mode_flags=LAB_MODE_FLAG_MERGED;assert(!lab_verification_evaluate(&c,&e).code&&e.mode_status==LAB_MODE_CLUSTER_MERGED&&e.cluster_merges==1&&lab_evidence_verified(&c,&e));
  c.levels[2].mode_flags=LAB_MODE_FLAG_SWITCHED|LAB_MODE_FLAG_MERGED;assert(!lab_verification_evaluate(&c,&e).code&&e.mode_status==LAB_MODE_ORDER_CHANGED);                       /* an order change keeps its own name */
  c.levels[2].mode_flags=0;c.levels[1].mac_previous=.85;assert(!lab_verification_evaluate(&c,&e).code&&e.mode_status==LAB_MODE_CLUSTER_UNCERTAIN&&!lab_evidence_verified(&c,&e)&&(e.warnings&LAB_VERIFY_MODE_UNCERTAIN)&&e.confidence<=LAB_NUM_POOR);
  c.levels[1].mac_previous=.85;c.levels[1].mode_flags=0;assert(!lab_verification_evaluate(&c,&e).code&&e.mode_status==LAB_MODE_CORRELATION_UNCERTAIN);                              /* the same capture on a single-mode link */
  c.levels[1].mac_previous=.99;c.levels[1].mode_flags=LAB_MODE_FLAG_CLUSTER;
  c.cluster_complete=false;assert(!lab_verification_evaluate(&c,&e).code&&e.mode_status==LAB_MODE_CLUSTER_TRUNCATED&&!lab_evidence_verified(&c,&e)&&!lab_mode_status_accepted(e.mode_status));   /* a member may be missing */
  c.finest_cluster=0;assert(!lab_verification_evaluate(&c,&e).code&&e.mode_status==LAB_MODE_TRACKED_CLUSTER);                       /* no cluster information recorded: nothing to be incomplete */
  c.finest_cluster=2;c.cluster_complete=true;c.levels[c.count-1].zone_energy=.85;assert(!lab_verification_evaluate(&c,&e).code&&e.mode_status==LAB_MODE_LOAD_ZONE&&!lab_evidence_verified(&c,&e));
  c.levels[c.count-1].zone_energy=0;c.levels[c.count-1].support_zone_energy=.85;assert(!lab_verification_evaluate(&c,&e).code&&e.mode_status==LAB_MODE_SUPPORT_ZONE&&!lab_evidence_verified(&c,&e)&&!lab_mode_status_accepted(e.mode_status));c.levels[c.count-1].support_zone_energy=0;
  c.levels[c.count-1].zone_energy=.79;assert(!lab_verification_evaluate(&c,&e).code&&lab_evidence_verified(&c,&e));
  c.levels[0].mode_flags=LAB_MODE_FLAG_DRIFT;assert(!lab_verification_evaluate(&c,&e).code&&e.mode_status==LAB_MODE_CORRELATION_UNCERTAIN&&!lab_evidence_verified(&c,&e));   /* drift on the FIRST level counts */
  c.levels[0].mode_flags=0;c.levels[2].mac_previous=.5;c.cluster_complete=false;c.levels[c.count-1].zone_energy=.9;assert(!lab_verification_evaluate(&c,&e).code&&e.mode_status==LAB_MODE_LOST);   /* lost outranks everything */
  c.levels[2].mac_previous=.99;c.cluster_complete=true;c.levels[c.count-1].zone_energy=1.5;assert(lab_verification_evaluate(&c,&e).code);                                              /* invalid evidence is rejected */
  c.levels[c.count-1].zone_energy=0;c.cluster_window=.3;assert(lab_verification_evaluate(&c,&e).code);c.cluster_window=.0125;c.finest_cluster=17;assert(lab_verification_evaluate(&c,&e).code);
  assert(strcmp(lab_mode_status_name(LAB_MODE_TRACKED_CLUSTER),"TRACKED_CLUSTER")==0&&strcmp(lab_mode_status_name(LAB_MODE_CLUSTER_TRUNCATED),"CLUSTER_TRUNCATED")==0&&strcmp(lab_mode_status_name(LAB_MODE_LOAD_ZONE),"LOAD_ZONE_MODE")==0&&strcmp(lab_mode_status_name(LAB_MODE_CLUSTER_UNCERTAIN),"CLUSTER_CORRELATION_UNCERTAIN")==0);
 }
 puts("verification: singularity-aware stress classification and tracked-mode status PASS");
}
int main(void){
 stress_and_modes();
 LabVerificationStudy s=sequence(),completed;LabNumericalEvidence e;
 assert(!lab_verification_evaluate(&s,&e).code);assert(e.confidence==LAB_NUM_STRONG&&e.criterion_met&&e.order_stable&&e.extrapolation_available);assert(fabs(e.observed_order-2)<1e-10&&fabs(e.extrapolated_value-2)<1e-12);assert(fabs(e.gci_absolute-1.25*3*.0125*.0125)<1e-12);
 s.count=2;assert(!lab_verification_evaluate(&s,&e).code&&e.confidence==LAB_NUM_UNVERIFIED&&!e.extrapolation_available);
 s=sequence();s.levels[3].value=2.003;assert(!lab_verification_evaluate(&s,&e).code&&e.trend==LAB_TREND_OSCILLATORY&&!e.extrapolation_available);
 s=sequence();s.levels[3].value=1;assert(!lab_verification_evaluate(&s,&e).code&&e.trend==LAB_TREND_DIVERGING&&!e.criterion_met);
 s=sequence();for(size_t i=0;i<s.count;i++)s.levels[i].value=0;assert(!lab_verification_evaluate(&s,&e).code&&e.trend==LAB_TREND_STATIONARY&&!e.extrapolation_available);
 zero_changes();
 s=sequence();s.levels[2].resolution*=.9;assert(!lab_verification_evaluate(&s,&e).code&&(e.warnings&LAB_VERIFY_IRREGULAR_RATIO)&&!e.extrapolation_available);
 s=sequence();s.levels[3].value+=5e-4;assert(!lab_verification_evaluate(&s,&e).code&&(e.warnings&LAB_VERIFY_ORDER_UNSTABLE)&&!e.extrapolation_available);
 s=sequence();s.levels[1].converged=false;assert(!lab_verification_evaluate(&s,&e).code&&e.confidence==LAB_NUM_POOR&&!e.extrapolation_available);
 s=sequence();s.levels[2].balance=.1;assert(!lab_verification_evaluate(&s,&e).code&&e.confidence==LAB_NUM_POOR);
 s=sequence();s.levels[2].warnings=1;assert(!lab_verification_evaluate(&s,&e).code&&e.confidence==LAB_NUM_FAIR);
 /* Phase 23D-B: stability evidence of nonlinear shell levels. */
 s=sequence();assert(!lab_verification_evaluate(&s,&e).code&&e.stability_status==LAB_EVIDENCE_STABILITY_NOT_APPLICABLE&&!(e.warnings&(LAB_VERIFY_UNSTABLE_EQUILIBRIUM|LAB_VERIFY_STABILITY_UNKNOWN)));
 for(size_t i=0;i<s.count;i++)s.levels[i].stability=LAB_EVIDENCE_STABILITY_STABLE;
 assert(!lab_verification_evaluate(&s,&e).code&&e.stability_status==LAB_EVIDENCE_STABILITY_STABLE&&e.confidence==LAB_NUM_STRONG&&lab_evidence_verified(&s,&e));
 s.levels[2].stability=LAB_EVIDENCE_STABILITY_UNKNOWN;assert(!lab_verification_evaluate(&s,&e).code&&e.stability_status==LAB_EVIDENCE_STABILITY_UNKNOWN&&(e.warnings&LAB_VERIFY_STABILITY_UNKNOWN)&&e.confidence==LAB_NUM_FAIR&&e.unknown_levels==1);
 s.levels[3].stability=LAB_EVIDENCE_STABILITY_UNSTABLE;assert(!lab_verification_evaluate(&s,&e).code&&e.stability_status==LAB_EVIDENCE_STABILITY_UNSTABLE&&(e.warnings&LAB_VERIFY_UNSTABLE_EQUILIBRIUM)&&e.confidence==LAB_NUM_POOR&&e.unstable_levels==1&&!lab_evidence_verified(&s,&e));
 s=sequence();s.levels[1].termination=1;s.levels[1].converged=false;assert(!lab_verification_evaluate(&s,&e).code&&e.critical_levels==1&&(e.warnings&LAB_VERIFY_FAILED_SOLVER));
 /* Phase 23E-0: a level that stopped at a critical point is an incomplete path whatever else the level says. */
 s=sequence();assert(!lab_verification_evaluate(&s,&e).code&&e.path_complete&&e.critical_levels==0&&!(e.warnings&LAB_VERIFY_PATH_INCOMPLETE)&&lab_evidence_verified(&s,&e));
 for(size_t i=0;i<s.count;i++)s.levels[i].termination=1;
 assert(!lab_verification_evaluate(&s,&e).code&&!e.path_complete&&e.critical_levels==s.count&&(e.warnings&LAB_VERIFY_PATH_INCOMPLETE)&&e.confidence<=LAB_NUM_POOR&&!lab_evidence_verified(&s,&e));
 assert(strstr(lab_verification_warning(LAB_VERIFY_PATH_INCOMPLETE),"CRITICAL_POINT"));
 s=sequence();s.levels[2].termination=1;assert(!lab_verification_evaluate(&s,&e).code&&!e.path_complete&&e.critical_levels==1&&(e.warnings&LAB_VERIFY_PATH_INCOMPLETE)&&!lab_evidence_verified(&s,&e));
 /* Phase 23H-close: the requested stops of an arc-length run (5..10) leave a complete path; a PARTIAL arc-length path (11..13) is incomplete with its own warning and its own code;
    2..4 never accompany a published result and 14 does not exist. */
 s=sequence();for(size_t i=0;i<s.count;i++)s.levels[i].termination=5+(unsigned)(i%6);
 assert(!lab_verification_evaluate(&s,&e).code&&e.path_complete&&e.partial_levels==0&&e.critical_levels==0&&e.termination==0&&!(e.warnings&(LAB_VERIFY_PATH_INCOMPLETE|LAB_VERIFY_PARTIAL_PATH))&&lab_evidence_verified(&s,&e));
 s=sequence();s.levels[1].termination=12;assert(!lab_verification_evaluate(&s,&e).code&&!e.path_complete&&e.partial_levels==1&&e.critical_levels==0&&e.termination==12&&(e.warnings&LAB_VERIFY_PARTIAL_PATH)&&!(e.warnings&LAB_VERIFY_PATH_INCOMPLETE)&&e.confidence<=LAB_NUM_POOR&&!lab_evidence_verified(&s,&e));
 s=sequence();s.levels[0].termination=11;s.levels[2].termination=1;assert(!lab_verification_evaluate(&s,&e).code&&e.partial_levels==1&&e.critical_levels==1&&e.termination==11&&(e.warnings&LAB_VERIFY_PARTIAL_PATH)&&(e.warnings&LAB_VERIFY_PATH_INCOMPLETE));
 assert(strstr(lab_verification_warning(LAB_VERIFY_PARTIAL_PATH),"PARTIAL_PATH"));
 s=sequence();s.levels[1].termination=3;assert(lab_verification_evaluate(&s,&e).code==LAB_INVALID);
 s=sequence();s.levels[1].termination=14;assert(lab_verification_evaluate(&s,&e).code==LAB_INVALID);
 s=sequence();s.levels[1].stability=9;assert(lab_verification_evaluate(&s,&e).code==LAB_INVALID);
 s=sequence();s.levels[1].design_hash++;assert(lab_verification_evaluate(&s,&e).code==LAB_CONFLICT);
 s=sequence();s.levels[1].value=NAN;memset(&e,0x42,sizeof e);LabNumericalEvidence before=e;assert(lab_verification_evaluate(&s,&e).code&&!memcmp(&e,&before,sizeof e));
 s=sequence();s.kind=LAB_REFINE_TOLERANCE;assert(!lab_verification_evaluate(&s,&e).code&&!e.extrapolation_available);
 s=sequence();s.kind=LAB_REFINE_COUPLING;assert(!lab_verification_run(&s,solve,cancelled,NULL,&completed,&e).code&&e.confidence==LAB_NUM_STRONG);assert(lab_verification_run(&s,solve,cancelled,&s,&completed,&e).code==LAB_CONFLICT);
 double a[]={1,2,3},b[]={2,4,6},w[]={1,2,1};LabFieldDifference f;assert(!lab_verification_field_difference(a,b,w,3,&f).code&&fabs(f.relative_l2-.5)<1e-15&&f.maximum==3);w[1]=-1;assert(lab_verification_field_difference(a,b,w,3,&f).code);
 LabBalance balance;assert(!lab_verification_balance(10,3,6,1,1e-12,1e-9,&balance).code&&balance.satisfied);assert(!lab_verification_balance(10,3,6,0,1e-12,1e-9,&balance).code&&!balance.satisfied);assert(lab_verification_balance(NAN,0,0,0,1e-9,0,&balance).code);
 puts("verification: analytic order/extrapolation/GCI, rejection gates, balances, aligned fields, runner cancellation PASS");
}
