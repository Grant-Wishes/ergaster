#ifndef LAB_NONLINEAR_INTERNAL_H
#define LAB_NONLINEAR_INTERNAL_H
#include "lab/nonlinear.h"
#include "lab/sparse.h"
LabResult lab_nonlinear_validate(const LabProject *p);
const LabStructuralNonlinear *lab_nonlinear_settings(const LabProject *p,LabId study);
const LabStructuralPlastic *lab_nonlinear_plastic(const LabProject *p,LabId material);
LabResult lab_nonlinear_properties(const LabProject *p,LabId material,double temperature,LabConstitutiveProperties *properties,bool *clamped);
LabResult lab_nonlinear_run(const LabProject *p,LabStructuralResult *result,
    const unsigned char *fixed,LabSparse *matrix,LabComputeCancel cancel,void *user,LabNonlinearProgress progress,void *progress_user);
LabResult lab_nonlinear_store(const LabStructuralResult *result,const char *directory);
LabResult lab_nonlinear_load(LabStructuralResult *result,const char *directory);
void lab_fem_principal(const double stress[6],double principal[3]);
#endif
