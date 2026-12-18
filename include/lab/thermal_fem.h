#ifndef LAB_THERMAL_FEM_H
#define LAB_THERMAL_FEM_H
#include "lab/structural.h"
#define LAB_THERMAL_FEM_VERSION 1
#define LAB_TF_ACCESS(n,t) size_t lab_thermal_fem_##n##_count(const LabProject *p);const t *lab_thermal_fem_##n##_at(const LabProject *p,size_t i);const t *lab_thermal_fem_##n(const LabProject *p,LabId id);
LAB_TF_ACCESS(study,LabThermalFemStudy)
LAB_TF_ACCESS(bc,LabThermalFemBC)
#undef LAB_TF_ACCESS
typedef struct {LabId study;uint64_t revision;LabEditor *definition;LabFemMesh mesh;double *temperature,*reaction;double time,minimum,maximum,energy,heat_input,balance,residual,seconds,mesh_seconds,assembly_seconds,linear_seconds;LabId plastic_source;uint64_t plastic_revision;double plastic_heat_j,plastic_duration_s;unsigned iterations,warnings,steps;LabComputeStats compute;LabFluidTransferEvidence fluid_source;
 /* Phase 25B phase change (NULL / 0 without thermal.phase records): nodal liquid fraction of the final state (latent-mass weighted),
    latent part of `energy` (energy is sensible plus latent), molten volume, Newton iterations over all steps. */
 double *liquid_fraction,latent_energy,molten_volume;unsigned phase_iterations,phase_factorizations;} LabThermalFemResult;
LabResult lab_thermal_fem_solve(const LabProject *p,LabCadCache *cad,LabId study,LabThermalFemResult **out);
LabResult lab_thermal_fem_solve_controlled(const LabProject *p,LabCadCache *cad,LabId study,LabComputeBackend backend,LabComputeCancel cancel,void *user,LabThermalFemResult **out);
LabResult lab_thermal_fem_solve_compute(const LabProject *p,LabCadCache *cad,LabId study,LabComputeBackend backend,LabThermalFemResult **out);
/* One-way, uniform-in-time pulse of committed plastic dissipation. The source
   result is borrowed, immutable and must share the thermal reference mesh. */
LabResult lab_thermal_fem_solve_plastic_heat(const LabProject *p,LabCadCache *cad,LabId study,const LabStructuralResult *plastic,double duration_s,LabComputeBackend backend,LabComputeCancel cancel,void *user,LabThermalFemResult **out);
/* Borrowed node-count field, one heat rate in watts per node. */
LabResult lab_thermal_fem_solve_heat_field(const LabProject *p,LabCadCache *cad,LabId study,const LabFemLoadField *load,LabComputeBackend backend,LabThermalFemResult **out);
void lab_thermal_fem_destroy(LabThermalFemResult *result);
LabResult lab_thermal_fem_store(const LabThermalFemResult *r,const char *directory);
LabResult lab_thermal_fem_load(const char *directory,LabThermalFemResult **out);
#endif
