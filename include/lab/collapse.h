#ifndef LAB_COLLAPSE_H
#define LAB_COLLAPSE_H
#include "lab/nonlinear.h"
/* Phase 25A. The collapse of an elastoplastic shell path, read from the recorded path of ONE solve. Nothing here solves anything: it walks the accepted points of the fundamental path in order and the
   critical points the arc-length driver located, and states what happened first. docs/COLLAPSE_REQUIREMENT.md has the reasoning.

   THE COLLAPSE LOAD FACTOR is the load factor of the first of
     * a LIMIT POINT of the fundamental path (the load maximum; the stationary value of the located bracket),
     * a BIFURCATION of the fundamental path (the first inertia change that is not a limit point: the load of the located bracket),
     * an inertia change that the driver could not classify (UNCLASSIFIED: the lower end of its bracket, which is the conservative value),
     * the exhaustion of the DUCTILITY: the load factor at which the largest equivalent plastic strain of the model reaches the declared allowable (interpolated on the accepted points).
   When none of them happened the path ended without a collapse and `collapse_load` is the largest load factor it reached while STABLE: a LOWER BOUND for the discretized model (`lower_bound`), never an estimate.
   A bifurcation is not a proof of collapse (an imperfection-free path can be stable beyond the tangent-modulus load) and not a proof of capacity: the requirement treats it as UNDETERMINED. */
typedef enum {LAB_COLLAPSE_NO_EVENT,LAB_COLLAPSE_LIMIT_POINT,LAB_COLLAPSE_BIFURCATION,LAB_COLLAPSE_UNCLASSIFIED,LAB_COLLAPSE_DUCTILITY,LAB_COLLAPSE_EVENTS} LabCollapseEvent;
const char *lab_collapse_event_name(LabCollapseEvent event);
typedef struct {
 bool available;                   /* a shell path with accepted points; false for any other result */
 bool plastic;                     /* the shell has a plastic material */
 double plastic_limit;             /* the declared allowable equivalent plastic strain (the smallest of the plastic materials of the study); 0 when there is none */
 bool yielded;double yield_load,yield_load_low,yield_load_high;   /* the load factor of the first yield, interpolated between the accepted points that bracket it */
 double load_reached;              /* the largest load factor of an accepted point of the fundamental path */
 double load_stable;               /* the largest load factor of an accepted point reached while STABLE and before the event */
 bool stability_unknown;           /* an accepted point before the event had no inertia (iterative solver, quasi-null pivot): "stable until here" is not established */
 LabCollapseEvent event;           /* the first event along the path */
 bool event_confirmed;             /* the tests that classify a critical point agreed and its bracket met the tolerance; for ductility: always true */
 double event_load,event_low,event_high;   /* the load factor of the event and the bracket it was located in */
 bool ductility_reached;double ductility_load;   /* the load factor at which the plastic strain reached the allowable (when it did, even after another event) */
 double collapse_load;             /* the collapse load factor, or the lower bound */
 bool lower_bound;                 /* no event: collapse_load is the largest stable load factor reached */
 double maximum_kappa;             /* the largest equivalent plastic strain of the whole path */
 double kappa_at_collapse;         /* ... up to the event (the accepted points before it, in path order) */
 double strain_at_collapse;        /* the largest total strain at a surface layer up to the event: the declared field of the formulation is 5 % */
 double shear_ratio_at_collapse;   /* the largest transverse-shear ratio sqrt(3) x 1.5 Q / (t yield) up to the event: the elastic transverse shear is a good assumption when it is small */
 double plastic_work,dissipation,elastic_energy,external_work,energy_residual,energy_balance;   /* J; energy_balance = |residual| / max(external work, elastic energy + plastic work) */
 bool path_complete;unsigned termination;   /* the path ended by a requested criterion; LabNonlinearTermination */
 bool stalled;                     /* the path ended because the step could not be taken (a mechanism, a corner the continuation could not cross, no convergence) */
 unsigned critical_points,corner_points;
} LabCollapse;
/* The summary of a nonlinear shell result. `plastic_limit` 0: no allowable (ductility is not an event). LAB_INVALID when the result has no nonlinear shell path. */
LabResult lab_collapse_summary(const LabNonlinearResult *path,double plastic_limit,LabCollapse *out);
/* The same for a stored result: the allowable is the smallest `plastic_limit` of the plastic materials of the regions of its study, from the definition the result carries. */
LabResult lab_collapse_of(const LabStructuralResult *result,LabCollapse *out);
#endif
