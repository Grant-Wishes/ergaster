#ifndef LAB_SST_H
#define LAB_SST_H
#include "lab/core.h"
/* SST-2003m, per-unit-mass equations. Pure point evaluation; no state mutation.
   gradient_dot is grad(k).grad(omega); strain2 = 2 S_ij S_ij. */
typedef struct {
    double f1, f2, viscosity, sigma_k, sigma_omega;
    double production_k, production_omega, destruction_k, destruction_omega;
    double cross_diffusion;
} LabSstClosure;
LabResult lab_sst_evaluate(double density, double kinematic_viscosity, double k,
    double omega, double distance, double strain2, double gradient_dot,
    LabSstClosure *out);
/* Intensity is a fraction, length in metres; k=1.5(UI)^2,
   omega=sqrt(k)/(beta_star^.25 length). No hidden inlet defaults. */
LabResult lab_sst_initialize(double speed, double intensity, double length,
    double *k, double *omega);
#endif
