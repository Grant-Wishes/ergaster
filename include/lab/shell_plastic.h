#ifndef LAB_SHELL_PLASTIC_H
#define LAB_SHELL_PLASTIC_H
#include "lab/nonlinear.h"
/* Phase 25A: J2 (von Mises) plasticity for the layered shell. Plane stress, small strains in the corotational frame, linear isotropic hardening
   (perfect plasticity when hardening = 0), the properties of the solid kernel (LabConstitutiveProperties: young, poisson, yield, hardening, plastic).
   Vectors are (xx, yy, xy) with ENGINEERING shear strain gamma = 2 eps_xy and tensor stress tau = sigma_xy, so that stress . strain is the work density.
   docs/PLASTICITY_SHELL.md is the specification. Everything here is allocation-free, pure, deterministic and independent of the element geometry. */

/* LabShellLayerState (nonlinear.h): the history of one layer at one in-plane Gauss point. ep: plastic strain (xx, yy, engineering xy); the out-of-plane plastic strain is -(xx+yy) (isochoric) and is never needed. */

/* One plane-stress update. The committed state is read, never written; the new state is in `state`. */
typedef struct {
 double stress[3],tangent[3][3];       /* tangent: d stress / d strain, consistent (algorithmic), symmetric */
 LabShellLayerState state;
 double elastic_energy;                /* 1/2 stress . (strain - ep_new), per unit volume */
 double equivalent_stress,yield_stress;/* von Mises stress and the yield stress after the update */
 double trial_ratio;                   /* von Mises stress of the elastic trial / yield stress of the committed state: >= 1 means the layer yields in this update */
 double multiplier;                    /* plastic multiplier = increment of the equivalent plastic strain */
 bool yielded;unsigned iterations;
} LabShellPlaneTrial;
/* LAB_OK, LAB_FEM_INVALID_MATERIAL (bad properties), LAB_INVALID (bad strain or history), LAB_MATERIAL_RETURN_MAPPING_FAILED (the scalar equation did not converge). Nothing is written on failure.
   On-surface rule: a layer with kappa > 0 whose elastic trial lies within 1e-9 of the yield surface from inside is treated as plastic with a zero multiplier (its tangent is then the continuum
   elastoplastic one), so that re-evaluating a committed state gives the tangent the next increment sees, independently of the last bit of the stress. */
LabResult lab_shell_plane_trial(const LabConstitutiveProperties *properties,const double strain[3],const LabShellLayerState *committed,LabShellPlaneTrial *out);

/* The through-thickness rule: Gauss-Lobatto points on [-1, 1] (both surfaces included, so the first yield at a surface is captured) and weights (sum 2), 3 <= n <= LAB_SHELL_LAYER_LIMIT,
   exact for polynomials of degree 2n-3. Built once per run (it is not cheap), read-only afterwards. false for another n. */
/* The declared field of the corotational small-strain formulation: a total strain beyond this at a surface layer raises the model warning (large rotations are exact, strains are not finite-strain). */
#define LAB_SHELL_STRAIN_FIELD .05
#define LAB_SHELL_LAYER_LIMIT 41
#define LAB_SHELL_LAYERS_DEFAULT 11
typedef struct {unsigned n;double xi[LAB_SHELL_LAYER_LIMIT],weight[LAB_SHELL_LAYER_LIMIT];} LabShellRule;
bool lab_shell_rule(unsigned n,LabShellRule *rule);

/* The layered section of a shell element at one in-plane point. strain = membrane strain (xx, yy, xy engineering), curvature = (kappa_x, kappa_y, kappa_xy) of the shell with eps(z) = strain + z curvature.
   Resultants N (force per length), M (moment per length), the section tangent
       [dN]   [Dmm Dmb] [d strain   ]
       [dM] = [Dbm Dbb] [d curvature]
   and the new state of every layer. `old` and `fresh` have rule->n entries and must not overlap; `fresh` is written only on success. The through-thickness plastic strain,
   dissipation, plastic work, elastic energy per unit area and the extremes over the layers are summed/maximised. */
typedef struct {
 double force[3],moment[3],tangent[6][6];
 double elastic_energy,dissipation,plastic_work,hardening_energy;
 double maximum_kappa,maximum_trial_ratio,maximum_equivalent;
 double top_stress[3],bottom_stress[3];     /* stresses of the layers at +t/2 and -t/2 (the surfaces are Lobatto points) */
 bool yielded;unsigned layers_yielded;
} LabShellSection;
LabResult lab_shell_section_trial(const LabConstitutiveProperties *properties,double thickness,const LabShellRule *rule,const double strain[3],const double curvature[3],const LabShellLayerState *old,LabShellLayerState *fresh,LabShellSection *out);
#endif
