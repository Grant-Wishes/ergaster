#ifndef LAB_MODAL_INTERNAL_H
#define LAB_MODAL_INTERNAL_H
#include "lab/structural.h"
#include "../numerics/compute_solve.h"
LabResult lab_modal_solve(LabStructuralResult *result,const LabSparse *stiffness,const LabSparse *mass,const unsigned char *fixed,const LabStructuralStudy *study,LabSparseExecution *execution);
#endif
