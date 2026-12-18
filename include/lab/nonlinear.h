#ifndef LAB_NONLINEAR_H
#define LAB_NONLINEAR_H
#include "lab/structural.h"

#define LAB_PROPERTY_TABLE_LIMIT 64
/* Bounded borrowed table. Kelvin abscissas must be strictly increasing.
   A one-point table is constant only at that temperature unless clamp is set. */
typedef struct { double temperature, value; } LabPropertyPoint;
typedef enum { LAB_PROPERTY_REJECT, LAB_PROPERTY_CLAMP } LabPropertyRange;
typedef struct { const LabPropertyPoint *points; size_t count; LabPropertyRange range; } LabPropertyTable;
LabResult lab_property_validate(const LabPropertyTable *table);
LabResult lab_property_value(const LabPropertyTable *table,double temperature,double *value,bool *clamped);
LabResult lab_property_integral(const LabPropertyTable *table,double from,double to,double *integral,bool *clamped);

/* Engineering strain ordering xx yy zz xy yz xz; stress shear is tensor shear.
   Thermal strain is the integral of alpha(T) from the stress-free reference.
   Properties have already been evaluated at the local temperature. */
typedef struct {
    double young,poisson,yield,hardening,thermal_strain,plastic_limit;
    bool plastic;
} LabConstitutiveProperties;
typedef struct {
    double plastic_strain[6],equivalent_plastic_strain;
    double plastic_work,dissipation;
} LabMaterialState;
/* Phase 25A: history of one layer of a plastic shell at one in-plane Gauss point (shell_plastic.h): plastic strain (xx, yy, engineering xy), equivalent plastic strain, dissipation and plastic work per unit volume. */
typedef struct {double ep[3],kappa,dissipation,work;} LabShellLayerState;
typedef struct {
    double stress[6],tangent[6][6],elastic_energy,hardening_energy;
    double equivalent_stress,yield_stress,consistency_residual;
    LabMaterialState state;
    bool yielded,validity_warning;
} LabMaterialTrial;
/* Pure trial evaluation, no allocations. Neither committed state nor output is
   changed on failure. The caller commits trial.state only after equilibrium. */
LabResult lab_material_trial(const LabConstitutiveProperties *properties,
    const double strain[6],const LabMaterialState *committed,LabMaterialTrial *trial);

#define LAB_NONLINEAR_QUADRATURE 14
typedef struct {
    double force[30],tangent[30][30];
    double strain[LAB_NONLINEAR_QUADRATURE][6],cauchy[LAB_NONLINEAR_QUADRATURE][6];
    LabMaterialTrial integration[LAB_NONLINEAR_QUADRATURE];
    double volume,minimum_jacobian,maximum_strain;
} LabNonlinearElement;
unsigned lab_nonlinear_quadrature(unsigned order,unsigned point,double barycentric[4],double *weight);
/* Total Lagrangian elastic or small-strain J2. Geometry + plasticity is rejected.
   Reference corners define the affine T4/T10 geometry, never overwritten.
   Properties and committed state have one entry per quadrature point. */
LabResult lab_nonlinear_element(const LabVec3 reference[4],unsigned order,bool geometric,
    const double displacement[30],const LabConstitutiveProperties *properties,
    const LabMaterialState *committed,LabNonlinearElement *out);

/* Phase 23D-B: stability of an accepted equilibrium, from the inertia of the REDUCED tangent (prescribed and
   constrained DOFs excluded) at the converged state. STABLE: all pivots positive (no negative eigenvalue);
   UNSTABLE: at least one negative pivot with a reliable factorization; UNKNOWN: inertia unavailable (iterative
   solver, quasi-null pivot, or element growth beyond LAB_LDLT_GROWTH_LIMIT). The classification belongs to the
   CONTROL of the path: a load-controlled equilibrium that is unstable may be stable under displacement control. */
typedef enum { LAB_STABILITY_UNKNOWN,LAB_STABILITY_STABLE,LAB_STABILITY_UNSTABLE } LabEquilibriumStability;
typedef enum { LAB_NONLINEAR_SOLVER_AUTO,LAB_NONLINEAR_SOLVER_DIRECT,LAB_NONLINEAR_SOLVER_ITERATIVE } LabNonlinearSolverChoice;
/* Phase 23H: how the path is driven. PATH: structural.path (load, displacement or thermal factors, the historical load /
   displacement control). ARC_LENGTH: the load factor is an unknown, constrained by an arc length (shell studies, direct solver). */
typedef enum { LAB_NONLINEAR_CONTROL_PATH,LAB_NONLINEAR_CONTROL_ARC_LENGTH } LabNonlinearControl;
#define LAB_ARC_INITIAL_DEFAULT .05
#define LAB_ARC_MINIMUM_DEFAULT 1e-6
#define LAB_ARC_MAXIMUM_DEFAULT .25
#define LAB_ARC_ITERATIONS_DEFAULT 5
typedef enum { LAB_STABILITY_POLICY_STOP_AT_CRITICAL,LAB_STABILITY_POLICY_CONTINUE_FLAGGED } LabStabilityPolicy;
/* How a nonlinear run ended. A PUBLISHED result carries only COMPLETE (the whole requested path was solved) or CRITICAL_POINT
   (the path stopped at the last stable equilibrium before an inertia change: the fields are NOT the state at the requested
   load, `complete` is false and nothing in the result means converged-to-target). Every other ending is an error return with
   no result; its name is STEP_TOO_SMALL, MAX_ITERATIONS or NO_CONVERGENCE. None of them is an estimate of the capacity: a
   limit point of a load-controlled path ends as STEP_TOO_SMALL because no equilibrium exists beyond it. */
typedef enum { LAB_NONLINEAR_TERMINATION_COMPLETE,LAB_NONLINEAR_TERMINATION_CRITICAL_POINT,LAB_NONLINEAR_TERMINATION_STEP_TOO_SMALL,LAB_NONLINEAR_TERMINATION_MAX_ITERATIONS,LAB_NONLINEAR_TERMINATION_NO_CONVERGENCE,
    /* Phase 23H, arc-length control: the REQUESTED stopping criteria (the path was followed as far as the user asked: complete = true)... */
    LAB_NONLINEAR_TERMINATION_LAMBDA_TARGET,LAB_NONLINEAR_TERMINATION_MAX_DISPLACEMENT,LAB_NONLINEAR_TERMINATION_MAX_STEPS,LAB_NONLINEAR_TERMINATION_MAX_PATH_LENGTH,LAB_NONLINEAR_TERMINATION_LAMBDA_NONPOSITIVE,LAB_NONLINEAR_TERMINATION_MAX_CRITICAL_POINTS,
    /* ...and the endings that leave a PARTIAL but valid path (complete = false, published with the cause): arc length below its minimum,
       no convergence at the minimum arc length, the attempted-increment capacity. */
    LAB_NONLINEAR_TERMINATION_ARC_STEP_TOO_SMALL,LAB_NONLINEAR_TERMINATION_ARC_NO_CONVERGENCE,LAB_NONLINEAR_TERMINATION_ARC_CAPACITY } LabNonlinearTermination;
const char *lab_nonlinear_termination_name(unsigned value);
/* True for COMPLETE and for the REQUESTED arc-length stopping criteria (the path was followed as far as asked). */
bool lab_nonlinear_termination_complete(unsigned value);
const char *lab_critical_kind_name(unsigned value);
/* The termination named by an error code of a nonlinear run, or NULL when the code is not an ending of the load path. */
const char *lab_nonlinear_termination_for_code(LabCode code);
const char *lab_equilibrium_stability_name(unsigned value);
typedef struct LabNonlinearIncrement {
    unsigned segment,iterations,line_searches,accepted,linear_iterations;
    double progress,increment,load,displacement,thermal,residual,correction,linear_residual;
    double maximum_displacement,maximum_plastic_strain,reaction,contact_force,elastic_energy,plastic_work,external_work;
    /* Phase 25A, plastic shells (zero otherwise): dissipation (J), the largest ratio of the elastic trial stress to the yield stress at this accepted point (>= 1: some layer yielded in this increment),
       the largest total strain at a surface layer, the largest transverse-shear ratio sqrt(3) x 1.5 Q / (t yield) of an element. */
    double dissipation,yield_ratio,maximum_total_strain,shear_ratio;
    /* Inertia of the converged reduced tangent: negative / quasi-null pivots, stability class, smallest |pivot|/row scale. */
    unsigned stability,negative,quasi_null;double minimum_scaled_pivot;
    /* Phase 23H arc-length path (zero otherwise): branch (0 fundamental, 1 secondary along +mode, 2 along -mode), accumulated dimensionless arc
       length s of the branch up to this point, the arc length of the step, the load-factor component of the unit tangent dlambda/ds (scaled by
       arc_load_scale: the SIGN is the geometric test of the classification), and the rejection reason of an attempt that did not become a path point. */
    unsigned branch,reason;double arc_length,arc_step,tangent_load;
    /* Per-step evidence of the path-following (Phase 23H): normalised Schur denominator of the bordered system, ||x_conv - x_pred|| / ds, cosine
       between the new unit tangent and the previous one, element growth of the factorization, sign(det K) and sign(det K) * sign(dlambda/ds). */
    double schur,jump,turn_cosine,growth,constraint_residual,bordered_residual;int determinant_sign,bordered_sign;
} LabNonlinearIncrement;
/* Inertia change between two accepted load-controlled states. No claim about its nature (limit point or
   bifurcation): only that the number of negative eigenvalues of the reduced tangent changed inside the bracket. */
typedef struct {
    unsigned segment,negative_lo,negative_hi,quasi_null_hi,probes,unconverged_probes;
    bool tolerance_met,capacity_exhausted;
    double progress_lo,progress_hi,load_lo,load_hi,displacement_lo,displacement_hi,thermal_lo,thermal_hi,relative_width,tolerance;
} LabNonlinearCritical;
/* Phase 23H, arc-length control. Critical points of the fundamental path (and of a branch). Two independent tests and the inertia must
   agree: ALGEBRAIC rho = |phi^T F_ref| / (||phi||_W ||F_ref||_{W^-1}), GEOMETRIC the sign of dlambda/ds on both sides, INERTIA the change of the number of
   negative eigenvalues of the reduced tangent across the bracket. INDETERMINATE is a result, never a forced classification. */
typedef enum { LAB_CRITICAL_LIMIT_POINT,LAB_CRITICAL_SIMPLE_BIFURCATION,LAB_CRITICAL_MULTIPLE_BIFURCATION,LAB_CRITICAL_INDETERMINATE } LabCriticalKind;
#define LAB_CRITICAL_RHO_THRESHOLD 1e-4   /* rho above: the mode is not orthogonal to the load vector (limit point); at or below: bifurcation */
#define LAB_CRITICAL_CLUSTER_WINDOW .05   /* two bifurcation-type critical points of the fundamental path closer than this fraction of the load factor are a cluster */
#define LAB_CRITICAL_MODE_LIMIT 16        /* critical modes stored (vectors of 6 values per node) */
#define LAB_CRITICAL_POINT_LIMIT 64       /* critical points recorded per run */
#define LAB_ARC_BRANCH_LIMIT 3            /* 0 fundamental, 1 secondary along +mode, 2 secondary along -mode */
typedef struct {
    unsigned branch,kind,negative_lo,negative_hi,probes,unconverged_probes,unknown_probes,index_lo,index_hi;
    bool tolerance_met,near_degenerate,degeneracy_unknown,mode_stored,tests_agree;int flip;  /* flip: sign of dlambda/ds changes across the bracket (1 yes, 0 no, -1 undecided) */
    unsigned mode_index;                                    /* index of the stored mode, UINT_MAX when none */
    double s_lo,s_hi,s_critical,lambda_lo,lambda_hi,lambda_critical,lambda_extremum;   /* critical: from the root of mu(s) with cubic Hermite lambda(s); extremum: the maximum/minimum of the same cubic (limit points) */
    double mu_lo,mu_hi,mu_second_lo,mu_second_hi,ritz_residual,rho_lo,rho_hi,tangent_load_lo,tangent_load_hi,s_second,step_arc,relative_width;
    double quadratic_coefficient,growth_lo,growth_hi;
    double predicted_distance;                              /* |s_2 - s_c| / step, the near-degeneracy evidence */
} LabNonlinearCriticalPoint;
/* Branch switching report (one entry per branch followed). status: 0 not requested, 1 OK, 2 SUSPECT (a check disagrees), 3 FAILED (not accepted). */
typedef struct {
    unsigned status,attempts,negative_expected,negative_observed,points,termination;
    double xi,distance,amplitude,lambda_start,arc_length;
} LabNonlinearBranch;
typedef struct LabNonlinearResult {
    unsigned version,geometric,quadrature,accepted,rejected,formulation;
    /* Solver and stability evidence (Phase 23D-B). solver / solver_requested: LabNonlinearSolverChoice (used: 1 direct skyline
       LDLT with inertia, 2 iterative MINRES+IC(0) without inertia). termination: LabNonlinearTermination. */
    unsigned solver,solver_requested,stability_policy,termination,inertia_changes,unstable_increments,unknown_increments;
    bool inertia_available,critical_found;
    size_t direct_profile_entries,direct_bytes,direct_height;
    char solver_note[224];
    LabNonlinearCritical critical;
    /* Phase 23H arc-length control (control 0 = structural.path and everything below zero). */
    unsigned plastic_displacement_planes;   /* Phase 25A: attempts made with the displacement-only constraint plane after three failures at a corner of a plastic path */
    unsigned plastic_corner_points;   /* Phase 25A: accepted points of a plastic run whose geometric tests (jump, backward, turn) were overridden by an inertia change: the corner of the path is the critical point */
    unsigned control,critical_point_count,final_branch,branch_count,arc_factorizations,arc_cutbacks,arc_pivot_step_changes,arc_direction_rejections,arc_jump_rejections,arc_turn_rejections,arc_unknown_points,arc_probes,arc_target_probes;
    double arc_load_scale,arc_length_total,arc_target_error;
    LabNonlinearCriticalPoint critical_points[LAB_CRITICAL_POINT_LIMIT];
    LabNonlinearBranch branches[LAB_ARC_BRANCH_LIMIT];
    size_t mode_count,mode_size;double *modes;   /* mode_count vectors of mode_size = 6 * nodes values, unit norm in the scaled metric */
    double membrane_energy,bending_energy,shear_energy,drilling_energy;
    size_t point_count,increment_count;
    LabMaterialState *state;
    double *strain,*stress,*yield_stress,*contact_gap,*contact_pressure;
    LabNonlinearIncrement *increments;
    double maximum_plastic_strain,plastic_work,dissipation,plastic_heat,hardening_energy;
    /* Phase 25A, J2 plasticity of shells. shell_layers: Gauss-Lobatto points through the thickness (0: the shell is elastic). shell_state: the committed history, element x 4 Gauss points x layers.
       plastic_field: per element, the largest equivalent plastic strain over its layers. yield_ratio: the largest yield ratio of the elastic trial at the last evaluation (>= 1: a layer yields). */
    unsigned shell_layers;LabShellLayerState *shell_state;double *plastic_field,yield_ratio,maximum_total_strain,shear_ratio;
    double external_work,contact_energy,energy_residual,minimum_jacobian;
    double assembly_seconds,linear_seconds,constitutive_seconds,contact_seconds;
    bool complete;
} LabNonlinearResult;
void lab_nonlinear_result_destroy(LabNonlinearResult *result);
/* Borrowed progress view valid only during the callback. No persistent edits
   or reentrant solves on the same runtime from an observer. */
typedef void (*LabNonlinearProgress)(void *user,const LabNonlinearIncrement *increment);
LabResult lab_structural_solve_observed(const LabProject *project,LabCadCache *cad,LabId study,
    const LabThermalRuntime *thermal,const LabFemTemperatureField *field,
    LabComputeCancel cancel,void *cancel_user,LabNonlinearProgress progress,void *progress_user,
    LabStructuralResult **result);
/* Phase 24B-E: backend, cooperative stop and path observer together (what a job worker calls). */
LabResult lab_structural_solve_job(const LabProject *project,LabCadCache *cad,LabId study,LabComputeBackend backend,LabComputeCancel cancel,void *cancel_user,LabNonlinearProgress progress,void *progress_user,LabStructuralResult **result);
#endif
