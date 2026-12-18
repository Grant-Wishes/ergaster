#ifndef LAB_COMPUTE_RESULT_H
#define LAB_COMPUTE_RESULT_H
#include "lab/compute.h"
#include "lab/core.h"
/* Execution provenance companion to backend-neutral scientific fields.
   Current result archives require explicit execution provenance. */
LabResult lab_compute_store(const char *directory,const LabComputeStats *stats,uint64_t identity);
LabResult lab_compute_load(const char *directory,LabComputeStats *stats,uint64_t identity);
typedef struct {bool measured,passed;double maximum_absolute,relative_l2,absolute_tolerance,relative_tolerance;size_t count;} LabBackendEquivalence;
LabResult lab_compute_equivalence(const double *cpu,const double *candidate,size_t count,double absolute_tolerance,double relative_tolerance,LabBackendEquivalence *evidence);
LabResult lab_compute_equivalence_store(const char *directory,const LabBackendEquivalence *evidence,uint64_t identity);
LabResult lab_compute_equivalence_load(const char *directory,LabBackendEquivalence *evidence,uint64_t identity);
#endif
