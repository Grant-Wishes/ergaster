#ifndef LAB_NONLINEAR_DRIVER_H
#define LAB_NONLINEAR_DRIVER_H
/* State shared by the path-controlled driver (nonlinear_solve.c) and the arc-length driver (nonlinear_arc.c). Internal. */
#include "nonlinear_internal.h"
#include "lab/nonlinear_shell.h"
#include "lab/ldlt.h"
typedef struct {
    const LabProject *project;
    LabStructuralResult *result;
    LabStructuralNonlinear settings;
    LabSparse *matrix;
    const unsigned char *fixed;
    LabMaterialState *trial;
    double *prescribed,*previous,*internal,*rhs,*correction,*base,*old_force,*temperatures;
    double *contact_area;
    LabNonlinearShellTable *shell;
    /* Phase 25A, plastic shells: the history of the last assembly (rewritten by every assemble, copied to the result at a commit), the layers, the plastic work committed with the last accepted point (the merit of the line search is the incremental potential) */
    LabShellLayerState *layer_trial,*layer_scratch;unsigned layers;bool plastic;double work_committed,plastic_limit,yield_reference;
    /* Direct skyline LDLT of the reduced tangent (shell studies): solves and inertia. */
    LabLdltSymbolic *symbolic;LabLdlt *factor;bool direct;
    /* Accepted-state bookkeeping shared by the main loop and the critical-point search. */
    size_t nodes;unsigned components;double *slope,committed_load,committed_thermal;unsigned accepted_negative;bool bracketed;
    size_t contact_count;
    double force_scale,length;
    LabComputeCancel cancel;void *user;
} Nonlinear;
/* Thin non-static views of the driver internals that the arc-length driver reuses unchanged. */
LabResult lab_nl_assemble(Nonlinear *n,double thermal);
/* The same assembly, but for the data of STABILITY (inertia, eigenpairs, the tangent of the predictor): of a plastic shell run the matrix is the CONTINUUM elastoplastic tangent of the state just reached (the layers that are on their yield surface
   count as loading), not the algorithmic tangent of the step that reached it; elastic runs: identical to lab_nl_assemble. */
LabResult lab_nl_assemble_stability(Nonlinear *n,double thermal);
double lab_nl_residual(Nonlinear *n,double load);
void lab_nl_classify(Nonlinear *n,LabNonlinearIncrement *record,LabLdltInertia *inertia);
void lab_nl_commit(Nonlinear *n,LabNonlinearIncrement *record,double advance);
LabResult lab_nl_restore(Nonlinear *n);
double lab_nl_displacement_norm(const Nonlinear *n,const double *v);
/* Arc-length path following (nonlinear_arc.c). Fills the arc fields of the result; `outcome` receives the termination and the load factor
   of the last published equilibrium. */
typedef struct {unsigned termination;double final_load;bool branch_failed;char message[320];} LabArcOutcome;
LabResult lab_nl_arc_run(Nonlinear *n,LabNonlinearProgress progress,void *progress_user,LabArcOutcome *outcome);
#endif
