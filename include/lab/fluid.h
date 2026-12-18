#ifndef LAB_FLUID_H
#define LAB_FLUID_H
#include "lab/thermal.h"
size_t lab_fluid_medium_count(const LabProject *p);
const LabFluidMedium *lab_fluid_medium_at(const LabProject *p,size_t i);
const LabFluidMedium *lab_fluid_medium(const LabProject *p,LabId id);
size_t lab_fluid_node_count(const LabProject *p);
const LabFluidNode *lab_fluid_node_at(const LabProject *p,size_t i);
const LabFluidNode *lab_fluid_node(const LabProject *p,LabId id);
size_t lab_fluid_component_count(const LabProject *p);
const LabFluidComponent *lab_fluid_component_at(const LabProject *p,size_t i);
const LabFluidComponent *lab_fluid_component(const LabProject *p,LabId id);
size_t lab_fluid_study_count(const LabProject *p);
const LabFluidStudy *lab_fluid_study_at(const LabProject *p,size_t i);
const LabFluidStudy *lab_fluid_study(const LabProject *p,LabId id);
size_t lab_fluid_bc_count(const LabProject *p);
const LabFluidBC *lab_fluid_bc_at(const LabProject *p,size_t i);
const LabFluidBC *lab_fluid_bc(const LabProject *p,LabId id);
size_t lab_fluid_interface_count(const LabProject *p);
const LabFluidInterface *lab_fluid_interface_at(const LabProject *p,size_t i);
const LabFluidInterface *lab_fluid_interface(const LabProject *p,LabId id);
LabFluidStudy lab_fluid_defaults(void);
typedef struct LabFluidNetwork LabFluidNetwork;
typedef struct {LabId id;double pressure,temperature,volume,level,heat,net_flow;} LabFluidNodeState;
typedef struct {LabId id;double flow,mass_flow,velocity,reynolds,pressure_drop,pump_power;} LabFluidBranchState;
typedef struct {double time,residual,mass_residual,pressure_residual,stored_energy,source_energy,solid_energy,reservoir_energy,energy_residual,seconds;unsigned iterations,warnings;size_t memory_bytes;} LabFluidDiagnostics;
LabResult lab_fluid_network_create(const LabProject *p,LabFluidNetwork **out);
void lab_fluid_network_destroy(LabFluidNetwork *n);
LabResult lab_fluid_network_reset(LabFluidNetwork *n);
LabResult lab_fluid_network_solve(LabFluidNetwork *n);
/* Returned solid_energy indexed exactly as project thermal nodes; optional.
   Frozen solid temperatures over interval; equal/opposite exchange in joules. */
LabResult lab_fluid_network_step(LabFluidNetwork *n,double dt,const LabThermalRuntime *solid,double *solid_energy,size_t count);
const LabFluidNodeState *lab_fluid_network_node(const LabFluidNetwork *n,LabId id);
const LabFluidBranchState *lab_fluid_network_branch(const LabFluidNetwork *n,LabId id);
const LabFluidDiagnostics *lab_fluid_network_diagnostics(const LabFluidNetwork *n);
/* Signed pressure loss, excluding hydrostatic head; pump rise negative. */
double lab_fluid_pressure_loss(const LabFluidMedium *m,const LabFluidComponent *c,double flow,double *reynolds);
/* Same-definition runtime checkpoints for partitioned trial steps. */
LabResult lab_fluid_network_copy_state(LabFluidNetwork *destination,const LabFluidNetwork *source);
#endif
