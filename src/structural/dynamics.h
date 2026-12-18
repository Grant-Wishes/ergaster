#ifndef LAB_DYNAMICS_INTERNAL_H
#define LAB_DYNAMICS_INTERNAL_H
#include "lab/structural.h"
#include "../numerics/compute_solve.h"
/* Phase 25B transient dynamics of a linear structural study (type 4), see LabStructuralDynamic and LabDynamicResult. stiffness and
   either the sparse mass (same pattern or a subset) or the lumped mass vector; load is the static load vector of the study. The
   result's displacement receives the peak field; result->dynamic the history. */
LabResult lab_dynamic_solve(LabStructuralResult *result,const LabSparse *stiffness,const LabSparse *mass,const double *lumped,const unsigned char *fixed,const double *load,
                            const LabStructuralStudy *study,const LabStructuralDynamic *dynamic,unsigned components,LabComputeCancel cancel,void *user);
LabResult lab_dynamic_store(const LabStructuralResult *result,const char *directory);
LabResult lab_dynamic_load(LabStructuralResult *result,const char *directory);
#endif
