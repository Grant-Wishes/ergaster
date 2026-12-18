#include "../numerics/compute_solve.h"
#ifndef LAB_COMPUTE_CARTESIAN_H
#define LAB_COMPUTE_CARTESIAN_H
#include "lab/cfd.h"
#include "lab/sparse.h"
/* Derived execution descriptor: no authoritative project, geometry or solver
   state lives here. CPU and device use the same pointwise Cartesian equations. */
typedef struct {LabFluidStudy s;LabFluidMedium m;LabFluidBC bc[6];LabCfdGrid grid;size_t size,cells;bool periodic[3];} LabCartesian;
typedef struct LabCartesianCompute LabCartesianCompute;
typedef struct {double metric[16],rate,adv_rate,momentum_seconds,pressure_seconds,thermal_seconds;LabComputeSolve pressure;bool mass_incompatible,cfl_exceeded;} LabCartesianStep;
#ifdef __cplusplus
extern "C" {
#endif
LabComputeStatus lab_cartesian_create(LabSparseExecution *execution,const LabCartesian *grid,const double *u,const double *v,const double *w,const double *t,const double *p,LabCartesianCompute **out);
void lab_cartesian_destroy(LabCartesianCompute *c);
LabComputeStatus lab_cartesian_checkpoint(LabCartesianCompute *c,bool save);
LabComputeStatus lab_cartesian_rate(LabCartesianCompute *c,double *rate);
LabComputeStatus lab_cartesian_step(LabCartesianCompute *c,double dt,const double wall[6],LabCartesianStep *result);
LabComputeStatus lab_cartesian_download(LabCartesianCompute *c,double *u,double *v,double *w,double *t,double *p);
#ifdef __cplusplus
}
#endif
#endif
