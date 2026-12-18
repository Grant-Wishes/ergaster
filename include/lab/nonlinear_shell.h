#ifndef LAB_NONLINEAR_SHELL_H
#define LAB_NONLINEAR_SHELL_H
#include "lab/reduced_structural.h"
#include "lab/shell_plastic.h"
/* CR-MITC4 v1: total spatial rotation vectors (exponential map), rectangular
   reference element, small corotated strains. Exact energy gradient and exact
   Hessian (consistent tangent), all in double. Output is transactional;
   reference geometry is immutable. Deterministic, no hidden state, safe to call
   concurrently on distinct outputs.
   The element is evaluated by second-order forward AD over the few quantities
   each local coordinate actually depends on (docs/PHASE23D_NONLINEAR_SHELL_*). */
typedef struct {
 double force[24],tangent[576],local[24],energy[4],minimum_area_ratio;
 LabVec3 frame[3];
 LabReducedElementResult stress;
 /* Phase 25A, filled by the plastic evaluation only (zero for an elastic element), per element: dissipation, plastic work and hardening energy (J), the largest equivalent plastic strain, the
    largest yield ratio of the elastic trial (>= 1: a layer yields in this evaluation), the largest total strain at a surface, the layers that yielded. energy[0] + energy[1] is then the elastic
    energy of the layered membrane and bending part (energy[1] = 1/2 M . curvature, energy[0] the rest). */
 double dissipation,plastic_work,hardening_energy,maximum_kappa,maximum_trial_ratio,maximum_total_strain;
 unsigned layers_yielded;
} LabNonlinearShellElement;
/* Self-contained evaluation: derives the reference quantities on every call. */
LabResult lab_nonlinear_shell_element(const LabVec3 reference[4],double thickness,
 double young,double poisson,const double displacement[24],LabNonlinearShellElement *out);

/* Per-run reference cache: reference frame/geometry of each element and the
   separated reference stiffness forms, shared between elements with identical
   (a,b,thickness,E,nu). Built from one mesh; an assembly must call
   lab_nonlinear_shell_table_matches() so a table never outlives its mesh. */
typedef struct LabNonlinearShellReference LabNonlinearShellReference;
typedef struct LabNonlinearShellTable LabNonlinearShellTable;
/* young/poisson: one value per mesh element. An element whose reference is
   invalid (non-rectangular, bad material) is kept but flagged: its table entry
   is NULL and lab_nonlinear_shell_element() reproduces the exact error. */
LabResult lab_nonlinear_shell_table_create(const LabReducedMesh *mesh,const double *young,const double *poisson,LabNonlinearShellTable **out);
void lab_nonlinear_shell_table_destroy(LabNonlinearShellTable *table);
bool lab_nonlinear_shell_table_matches(const LabNonlinearShellTable *table,const LabReducedMesh *mesh);
size_t lab_nonlinear_shell_table_unique(const LabNonlinearShellTable *table);
const LabNonlinearShellReference *lab_nonlinear_shell_table_element(const LabNonlinearShellTable *table,size_t element);
LabResult lab_nonlinear_shell_evaluate(const LabNonlinearShellReference *reference,const double displacement[24],LabNonlinearShellElement *out);
/* Phase 25A: J2 plasticity through the thickness (docs/PLASTICITY_SHELL.md). The membrane and bending parts of the local response are the layered integral of the plane-stress J2 law in
   2x2 Gauss points and `layers` Gauss-Lobatto points (src/structural/shell_plastic.c); transverse shear and the drilling penalty stay elastic; the kinematics (corotational frame, rotation vectors)
   is untouched. History per element: 4 Gauss points x `layers` LabShellLayerState, gauss-major. An element is plastic when lab_nonlinear_shell_table_set_plastic was called for it. */
LabResult lab_nonlinear_shell_table_set_layers(LabNonlinearShellTable *table,unsigned layers);
unsigned lab_nonlinear_shell_table_layers(const LabNonlinearShellTable *table);
LabResult lab_nonlinear_shell_table_set_plastic(LabNonlinearShellTable *table,size_t element,const LabConstitutiveProperties *material);
bool lab_nonlinear_shell_plastic(const LabNonlinearShellReference *reference);
/* `committed` and `trial` have 4 * layers entries and do not overlap. The committed state is read, never written; the trial state is written on success only. lab_nonlinear_shell_evaluate refuses a plastic reference. */
LabResult lab_nonlinear_shell_evaluate_plastic(const LabNonlinearShellReference *reference,const double displacement[24],const LabShellLayerState *committed,LabShellLayerState *trial,LabNonlinearShellElement *out);
/* Convert rotation-vector work-conjugate reaction to spatial torque. */
LabVec3 lab_nonlinear_shell_spatial_moment(LabVec3 theta,LabVec3 generalized);
#endif
