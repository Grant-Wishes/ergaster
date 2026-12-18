#include "../numerics/compute_solve.h"
#ifndef LAB_CFD_INTERNAL_H
#define LAB_CFD_INTERNAL_H
#include "lab/cfd.h"
#include "lab/sparse.h"
#include "internal.h"
#include "../compute/cartesian.h"
#include "rans_internal.h"
#include "compressible_internal.h"
struct LabCfd {LabRans *rans;LabCompressible *gas;LabProject definition;LabFluidStudy s;LabFluidMedium m;LabFluidBC bc[6];LabCfdGrid grid;LabCfdDiagnostics d;LabCfdSample samples[256];size_t sample_count;size_t pitch,size,cells;double *temperature_correction,*temperature_trial_correction;double *w,*wn;double *u,*v,*p,*t,*un,*vn,*tn,*rhs,*solution;unsigned char *fixed;LabSparse matrix;LabSparseExecution execution;LabCartesianCompute *cartesian;bool periodic[3],outlet,sealed;uint64_t definition_hash;};
#define CFD_AT(c,i,j) ((size_t)(j)*(c)->pitch+(size_t)(i))
LabResult lab_cfd_classify(LabCfd *c);
uint64_t lab_cfd_definition_hash(const LabProject *p);
LabResult lab_cfd3_create(const LabProject *p,LabId study,LabCfd **out);
LabResult lab_cfd3_step(LabCfd *c,double dt,const LabThermalRuntime *solid,double *energy,size_t count);
double lab_cfd3_rate(const LabCfd *c);
LabResult lab_cfd_compute_sync(const LabCfd *c);
LabResult lab_cfd_compute_step(LabCfd *c,double dt,const LabThermalRuntime *solid,double *energy,size_t count);
#endif
