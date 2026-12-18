#include "../numerics/compute_solve.h"
#include "cartesian.h"
#ifndef LAB_HAS_CUDA
static LabComputeStatus unavailable(void){return (LabComputeStatus){LAB_COMPUTE_UNAVAILABLE,"CUDA structured-grid backend not compiled"};}
LabComputeStatus lab_cartesian_create(LabSparseExecution *execution,const LabCartesian *grid,const double *u,const double *v,const double *w,const double *t,const double *p,LabCartesianCompute **out){(void)execution;(void)grid;(void)u;(void)v;(void)w;(void)t;(void)p;if(out)*out=NULL;return unavailable();}
LabComputeStatus lab_cartesian_checkpoint(LabCartesianCompute *c,bool save){(void)c;(void)save;return unavailable();}
void lab_cartesian_destroy(LabCartesianCompute *c){(void)c;}
LabComputeStatus lab_cartesian_rate(LabCartesianCompute *c,double *rate){(void)c;(void)rate;return unavailable();}
LabComputeStatus lab_cartesian_step(LabCartesianCompute *c,double dt,const double wall[6],LabCartesianStep *result){(void)c;(void)dt;(void)wall;(void)result;return unavailable();}
LabComputeStatus lab_cartesian_download(LabCartesianCompute *c,double *u,double *v,double *w,double *t,double *p){(void)c;(void)u;(void)v;(void)w;(void)t;(void)p;return unavailable();}
#endif
