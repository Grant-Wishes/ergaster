#ifndef LAB_THERMAL_H
#define LAB_THERMAL_H
#include "lab/mechanics.h"
#include "lab/circuit.h"
#define LAB_THERMAL_ACCESSORS(X) \
 X(thermal_material,LabThermalMaterial) X(thermal_node,LabThermalNode) \
 X(thermal_connection,LabThermalConnection) X(thermal_boundary,LabThermalBoundary) \
 X(thermal_coupling,LabThermalCoupling) X(thermal_settings,LabThermalSettings)
#define ACCESS(n,t) size_t lab_##n##_count(const LabProject *p);const t *lab_##n##_at(const LabProject *p,size_t i);const t *lab_##n(const LabProject *p,LabId id);
LAB_THERMAL_ACCESSORS(ACCESS)
#undef ACCESS
LabThermalSettings lab_thermal_defaults(void);
LabResult lab_thermal_capacity(const LabProject *p,LabCadCache *cad,const LabThermalNode *node,double *capacity,bool *analytic);
typedef struct LabThermalRuntime LabThermalRuntime;
typedef struct { LabId id;double temperature,capacity,generated,conducted,environment,stored_energy,peak_temperature,threshold_time;bool derived,analytic;unsigned warnings; } LabThermalState;
typedef struct { double time,stored_energy,source_energy,environment_energy,energy_residual,residual,roundoff_residual,maximum_temperature,seconds;uint64_t steps;unsigned iterations,nonlinear_iterations,line_searches,warnings;size_t memory_bytes;bool steady; } LabThermalDiagnostics;
enum { LAB_THERMAL_WARNING_LIMIT=1,LAB_THERMAL_WARNING_VALIDITY=2,LAB_THERMAL_WARNING_TIMESTEP=4 };
/* Runtime owns all work buffers, borrows immutable definition until destroy.
   Failed solve leaves temperatures/accounting intact. No step allocations. */
LabResult lab_thermal_create(const LabProject *p,LabThermalRuntime **out);
void lab_thermal_destroy(LabThermalRuntime *t);
LabResult lab_thermal_reset(LabThermalRuntime *t);
LabResult lab_thermal_step(LabThermalRuntime *t,double dt,const double *energy,size_t count);
LabResult lab_thermal_steady(LabThermalRuntime *t,const double *power,size_t count);
const LabThermalState *lab_thermal_state(const LabThermalRuntime *t,LabId node);
const LabThermalState *lab_thermal_state_at(const LabThermalRuntime *t,size_t index);
const LabThermalDiagnostics *lab_thermal_diagnostics(const LabThermalRuntime *t);
double lab_thermal_connection_flow(const LabThermalRuntime *t,LabId connection);
/* Same-definition runtime checkpoints for partitioned trial steps. */
uint64_t lab_thermal_definition_hash(const LabThermalRuntime *runtime);
LabResult lab_thermal_clone(const LabThermalRuntime *source,LabThermalRuntime **out);
LabResult lab_thermal_copy_state(LabThermalRuntime *destination,const LabThermalRuntime *source);
LabResult lab_thermal_exchange_view(LabThermalRuntime *view,const double *temperature,size_t count);
size_t lab_thermal_phase_count(const LabProject *p);
const LabThermalPhase *lab_thermal_phase_at(const LabProject *p,size_t i);
const LabThermalPhase *lab_thermal_phase(const LabProject *p,LabId id);
/* The phase change of a base material, or NULL. */
const LabThermalPhase *lab_thermal_phase_of(const LabProject *p,LabId material);
#endif
