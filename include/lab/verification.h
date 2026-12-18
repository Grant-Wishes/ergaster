#ifndef LAB_VERIFICATION_H
#define LAB_VERIFICATION_H
#include "lab/core.h"
#include "lab/spd.h"
#include "lab/compute.h"
#include "lab/compute_result.h"
#define LAB_VERIFICATION_VERSION 1
#define LAB_VERIFICATION_LEVELS 16
/* A change between two levels at or below max(64 eps |f|, LAB_VERIFICATION_ZERO_CHANGE x (absolute_tolerance + relative_tolerance x |f|)) is a zero change
   (roundoff and solver noise): it never makes a trend OSCILLATORY or DIVERGING and yields no observed order; a ladder of zero changes is STATIONARY. */
#define LAB_VERIFICATION_ZERO_CHANGE 1e-6
/* Levels run coarse to fine. Resolution is h, dt, tolerance or macro dt in SI.
   design_hash excludes ONLY the selected refinement control. */
typedef enum {LAB_REFINE_SPACE,LAB_REFINE_TIME,LAB_REFINE_TOLERANCE,LAB_REFINE_COUPLING,LAB_REFINE_LOAD_STEP} LabRefinementKind;
typedef enum {LAB_NUM_UNVERIFIED,LAB_NUM_POOR,LAB_NUM_FAIR,LAB_NUM_GOOD,LAB_NUM_STRONG} LabNumericalConfidence;
typedef enum {LAB_TREND_INSUFFICIENT,LAB_TREND_MONOTONIC,LAB_TREND_OSCILLATORY,LAB_TREND_DIVERGING,LAB_TREND_STATIONARY} LabConvergenceTrend;
enum {LAB_VERIFY_FAILED_SOLVER=1,LAB_VERIFY_MODEL_WARNING=2,LAB_VERIFY_BALANCE_FAILED=4,LAB_VERIFY_IRREGULAR_RATIO=8,LAB_VERIFY_ROUNDOFF=16,LAB_VERIFY_ORDER_UNSTABLE=32,LAB_VERIFY_NOT_REFINED=64,LAB_VERIFY_BALANCE_UNMEASURED=128,
 LAB_VERIFY_STRESS_SINGULAR=256,LAB_VERIFY_STRESS_HOTSPOT=512,LAB_VERIFY_MODE_UNCERTAIN=1024,LAB_VERIFY_STRESS_UNVERIFIED=2048,
 LAB_VERIFY_UNSTABLE_EQUILIBRIUM=4096,LAB_VERIFY_STABILITY_UNKNOWN=8192,
 LAB_VERIFY_PATH_INCOMPLETE=16384, /* a level ended at a critical point: its value belongs to the last stable equilibrium, not to the requested load */
 LAB_VERIFY_PARTIAL_PATH=32768};    /* Phase 23H-close: a level published a PARTIAL arc-length path (a cause other than a requested stop): its value belongs to the part that was followed */
/* Equilibrium stability of a nonlinear shell level (inertia of the reduced tangent, Phase 23D-B). NOT_APPLICABLE: linear, modal or
   solid studies. A level whose load path stopped at a critical point has termination 1 (never converged). */
typedef enum {LAB_EVIDENCE_STABILITY_NOT_APPLICABLE,LAB_EVIDENCE_STABILITY_STABLE,LAB_EVIDENCE_STABILITY_UNSTABLE,LAB_EVIDENCE_STABILITY_UNKNOWN} LabEvidenceStability;
/* What a structural study level measures. The class selects the extra evidence evaluated
   in addition to the ordinary monotonic/order/GCI analysis. */
typedef enum {LAB_QUANTITY_GENERIC,LAB_QUANTITY_STRESS_PEAK,LAB_QUANTITY_STRESS_REGION,LAB_QUANTITY_TRACKED_MODE,
 /* Equivalent stress of a stress classification line at a FIXED physical position (Phase 23E): classified like a stress, never a moving maximum. */
 LAB_QUANTITY_STRESS_LINEARIZED} LabVerificationQuantity;
/* Stress classification of the governing metric (never a probability of correctness). */
typedef enum {LAB_STRESS_NOT_APPLICABLE,LAB_STRESS_CONVERGED,LAB_STRESS_HOTSPOT_SENSITIVE,LAB_STRESS_SINGULARITY_SUSPECTED,LAB_STRESS_UNVERIFIED} LabStressStatus;
/* Tracked physical eigenmode (or cluster of nearly degenerate modes) across refinement. LOST means no correlated
   mode or cluster (MAC / subspace capture < 0.80). TRACKED_CLUSTER, CLUSTER_SPLIT and CLUSTER_MERGED are verified
   statuses: the critical factor is the cluster minimum and the subspace of the cluster is stable. CLUSTER_UNCERTAIN is
   a cluster link with capture 0.80..0.90; CLUSTER_TRUNCATED means modes inside the cluster window may be missing. */
typedef enum {LAB_MODE_NOT_APPLICABLE,LAB_MODE_TRACKED,LAB_MODE_ORDER_CHANGED,LAB_MODE_CORRELATION_UNCERTAIN,LAB_MODE_LOST,
 LAB_MODE_TRACKED_CLUSTER,LAB_MODE_CLUSTER_SPLIT,LAB_MODE_CLUSTER_MERGED,LAB_MODE_CLUSTER_UNCERTAIN,LAB_MODE_CLUSTER_TRUNCATED,LAB_MODE_LOAD_ZONE,LAB_MODE_SUPPORT_ZONE} LabModeStatus;
enum {LAB_PEAK_OTHER,LAB_PEAK_SUPPORT,LAB_PEAK_LOAD};
enum {LAB_MODE_FLAG_SWITCHED=1,LAB_MODE_FLAG_CLUSTER=2,LAB_MODE_FLAG_AMBIGUOUS=4,LAB_MODE_FLAG_DRIFT=8,LAB_MODE_FLAG_SPLIT=16,LAB_MODE_FLAG_MERGED=32};
typedef struct {
 double resolution,value,residual,solver_tolerance,balance,balance_tolerance;
 uint64_t design_hash,result_hash;unsigned solver_version,model_version,warnings;
 bool converged,balance_measured;LabSpdEvidence structural_solver;
 /* Structural mesh size. Stress evidence: RAW element-centroid values only (Pa). */
 uint64_t elements,dofs;
 double raw_peak,region_mean,region_percentile,recovery_error,minimum_thickness,fit_residual; /* fit_residual: relative RMS misfit of a support extrapolation, 0 otherwise */
 double local_size; /* Phase 23F: measured size of the elements around a fixed line (0: not measured); the resolution rule of a stress series reads it before `resolution` */
 double peak_x,peak_y,peak_z;uint64_t region_elements;unsigned peak_origin;
 /* Tracked-mode evidence: factor of sorted index 0, rank of the tracked physical mode,
    MAC with the previous (coarser) level's tracked mode and the runner-up correlation. */
 double lowest_value,mac_previous,mac_second,eigen_residual,mode_centroid;unsigned mode_rank,mode_flags;
 /* Cluster evidence (mac_previous is the subspace capture when the link is a cluster): modes inside the window of the tracked mode,
    identity span used to explain the next finer level, principal-angle diagnostics against the next finer cluster, load-zone energy. */
 unsigned cluster_size,identity_span;double subspace_min,subspace_mean,zone_energy,support_zone_energy,distortion_fraction;
 /* Nonlinear shell stability evidence: worst class over the accepted path, negative eigenvalues of the final tangent, termination
    (0 complete, 1 critical point) and the load-factor bracket of the first inertia change (zero when none). */
 unsigned stability,negative_eigenvalues,termination;double critical_lower,critical_upper;
 /* Phase 25A, metric 12 (the collapse load factor of an elastoplastic shell path; `value` is the collapse load factor, or the lower bound when no event happened). collapse_event: LabCollapseEvent (collapse.h);
    collapse_flags: LAB_COLLAPSE_* below. collapse_reached: the largest load factor of the path; collapse_stable: the largest load factor reached while stable and before the event; collapse_yield: first yield;
    collapse_kappa: the largest equivalent plastic strain up to the collapse; collapse_limit: the allowable plastic strain of the material (0: none); collapse_balance: |work residual| / max(external work,
    elastic energy + plastic work). */
 unsigned collapse_event,collapse_flags;double collapse_reached,collapse_stable,collapse_yield,collapse_kappa,collapse_limit,collapse_balance;
} LabVerificationLevel;
enum {LAB_COLLAPSE_LOWER_BOUND=1,LAB_COLLAPSE_STABILITY_UNKNOWN=2,LAB_COLLAPSE_CONFIRMED=4,LAB_COLLAPSE_YIELDED=8,LAB_COLLAPSE_STALLED=16,LAB_COLLAPSE_PATH_COMPLETE=32};
typedef struct {
 unsigned version;LabId target;LabRefinementKind kind;size_t count;
 LabVerificationQuantity quantity;unsigned dropped_levels; /* coarse levels without a correlated mode */
 double cluster_window;unsigned finest_cluster;bool cluster_complete; /* tracked modes: window, modes of the finest cluster, no member can be missing */
 char metric[96],unit[32];double absolute_tolerance,relative_tolerance;
 LabVerificationLevel levels[LAB_VERIFICATION_LEVELS];
} LabVerificationStudy;
typedef struct {
 unsigned version,warnings;size_t count;LabNumericalConfidence confidence;
 LabConvergenceTrend trend;bool criterion_met,extrapolation_available,order_stable;
 double absolute_change[LAB_VERIFICATION_LEVELS],relative_change[LAB_VERIFICATION_LEVELS];
 double observed_order,extrapolated_value,estimated_error,gci_absolute,gci_relative;
 bool gci_relative_available;
 LabStressStatus stress_status;double stress_ratio,stress_robust_ratio;unsigned stress_origin;
 LabModeStatus mode_status;double mode_minimum_mac,subspace_minimum;unsigned mode_switches,cluster_splits,cluster_merges,cluster_members;
 LabBackendEquivalence backend_equivalence;LabSpdEvidence structural_solver[LAB_VERIFICATION_LEVELS];
 LabEvidenceStability stability_status;unsigned unstable_levels,unknown_levels,critical_levels; /* worst class and the number of levels in each state; critical_levels: levels that ended at a critical point */
 unsigned partial_levels,termination; /* levels that ended on a partial arc-length path (ARC_*); termination: the code (LabNonlinearTermination) of the first level that did not end by a requested stop, 0 when there is none */
 bool path_complete; /* every level ended by COMPLETE or by a requested arc-length stop; otherwise termination names the first level that did not */
} LabNumericalEvidence;
typedef struct {double absolute_l2,relative_l2,maximum;bool relative_available;} LabFieldDifference;
typedef struct {double incoming,outgoing,stored,model_sink,residual,normalized;bool satisfied;} LabBalance;
LabResult lab_verification_evaluate(const LabVerificationStudy *study,LabNumericalEvidence *out);
/* True only when the evidence may be presented as verified: criterion met, solves converged,
   and for stress/mode quantities a CONVERGED stress status or a correlated tracked mode. */
bool lab_evidence_verified(const LabVerificationStudy *study,const LabNumericalEvidence *evidence);
LabResult lab_verification_field_difference(const double *coarse,const double *fine,const double *weights,size_t count,LabFieldDifference *out);
LabResult lab_verification_balance(double incoming,double outgoing,double stored,double model_sink,double absolute_tolerance,double relative_tolerance,LabBalance *out);
/* Callback runs on an isolated candidate. Failure/cancel publishes no evidence;
   caller owns cancellation, result lifetime and engineering transactions. */
typedef LabResult (*LabVerificationSolve)(void *context,double resolution,LabVerificationLevel *out);
typedef bool (*LabVerificationCancel)(void *context);
LabResult lab_verification_run(const LabVerificationStudy *definition,LabVerificationSolve solve,LabVerificationCancel cancel,void *context,LabVerificationStudy *completed,LabNumericalEvidence *evidence);
const char *lab_numerical_confidence_name(LabNumericalConfidence value);
const char *lab_convergence_trend_name(LabConvergenceTrend value);
const char *lab_stress_status_name(LabStressStatus value);
const char *lab_evidence_stability_name(LabEvidenceStability value);
const char *lab_mode_status_name(LabModeStatus value);
bool lab_mode_status_accepted(LabModeStatus value); /* TRACKED, ORDER_CHANGED, TRACKED_CLUSTER, CLUSTER_SPLIT, CLUSTER_MERGED: the identity of the critical factor is established */
const char *lab_peak_origin_name(unsigned origin);
const char *lab_verification_warning(unsigned bit);
size_t lab_verification_study_count(const LabProject *p);
const LabVerificationDefinition *lab_verification_study_at(const LabProject *p,size_t i);
const LabVerificationDefinition *lab_verification_study(const LabProject *p,LabId id);
typedef struct {LabId id;uint64_t revision,definition_hash;LabVerificationStudy study;LabNumericalEvidence evidence;LabEditor *definition;double seconds;unsigned steps;LabComputeStats compute;} LabVerificationResult;
LabResult lab_verification_execute(const LabProject *p,LabId study,LabVerificationCancel cancel,void *context,LabVerificationResult **out);
LabResult lab_verification_execute_compute(const LabProject *p,LabId study,LabVerificationCancel cancel,void *context,unsigned budget,LabComputeBackend backend,LabVerificationResult **out);
LabResult lab_verification_execute_limit(const LabProject *p,LabId study,LabVerificationCancel cancel,void *context,unsigned budget,LabVerificationResult **out);
LabResult lab_verification_compare(const LabVerificationResult *a,const LabVerificationResult *b,bool *same_design,bool *numerical_changed);
void lab_verification_destroy(LabVerificationResult *result);
LabResult lab_verification_store(const LabVerificationResult *r,const char *directory);
LabResult lab_verification_load(const char *directory,LabVerificationResult **out);
#endif
