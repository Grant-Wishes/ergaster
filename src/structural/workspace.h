#ifndef LAB_STRUCTURAL_WORKSPACE_H
#define LAB_STRUCTURAL_WORKSPACE_H
#include "../numerics/compute_solve.h"
#include "lab/structural.h"
struct LabStructuralWorkspace {
 LabSparse stiffness;LabSparseExecution execution;
 uint64_t assembly_key;double *mass,*thermal_force,*temperature;double total_mass,thermal_self_energy;
 unsigned warnings,policy;unsigned char *fixed;LabComputeBackend backend;
};
void lab_structural_workspace_reset(LabStructuralWorkspace *workspace);
#endif
