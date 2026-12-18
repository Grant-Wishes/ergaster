#ifndef LAB_TEST_COMPUTE_H
#define LAB_TEST_COMPUTE_H
/* Canonical science tests opt in explicitly; production never reads this env. */
#include "lab/thermal_fem.h"
#include "lab/cfd.h"
#include <stdlib.h>
#include <string.h>
static inline LabComputeBackend test_compute_backend(void){const char *s=getenv("LAB_TEST_COMPUTE");return s&&!strcmp(s,"cuda")?LAB_COMPUTE_CUDA:LAB_COMPUTE_CPU;}
static inline LabResult test_compute_structural(const LabProject *p,LabCadCache *cad,LabId id,const LabThermalRuntime *thermal,LabStructuralResult **out){return lab_structural_solve_compute(p,cad,id,thermal,NULL,test_compute_backend(),out);}
static inline LabResult test_compute_field(const LabProject *p,LabCadCache *cad,LabId id,const LabFemTemperatureField *field,LabStructuralResult **out){return lab_structural_solve_compute(p,cad,id,NULL,field,test_compute_backend(),out);}
static inline LabResult test_compute_heat(const LabProject *p,LabCadCache *cad,LabId id,LabThermalFemResult **out){return lab_thermal_fem_solve_compute(p,cad,id,test_compute_backend(),out);}
static inline LabResult test_compute_cfd(const LabProject *p,LabId id,LabCfd **out){LabResult r=lab_cfd_create(p,id,out);if(!r.code)r=lab_cfd_set_compute(*out,test_compute_backend());if(r.code){lab_cfd_destroy(*out);*out=NULL;}return r;}
static inline LabResult test_compute_cached_cfd(const LabProject *p,LabId id,LabCfdCache *cache,LabCfd **out){LabResult r=lab_cfd_create_cached(p,id,cache,out);if(!r.code)r=lab_cfd_set_compute(*out,test_compute_backend());if(r.code){lab_cfd_destroy(*out);*out=NULL;}return r;}
#define lab_cfd_create_cached test_compute_cached_cfd
#define lab_structural_solve test_compute_structural
#define lab_structural_solve_field test_compute_field
#define lab_thermal_fem_solve test_compute_heat
#define lab_cfd_create test_compute_cfd
#endif
