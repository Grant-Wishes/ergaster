#ifndef LAB_SIMULATION_H
#define LAB_SIMULATION_H
#include "lab/mechanics.h"
#include "lab/mixed_signal.h"
#include "lab/thermal.h"
#include "lab/fluid.h"
typedef struct { double w,x,y,z; } LabQuat;
typedef struct {
 LabId id,entity,material; unsigned motion; LabVec3 position,velocity,angular_velocity,force,torque;
 LabVec3 applied_force,applied_torque;
 LabQuat orientation; LabMassProperties mass; LabVec3 initial_center; LabMatrix initial_world;
 double inverse_mass,inverse_inertia[9],linear_damping,angular_damping;bool kinematic_one_step;
} LabBodyState;
typedef struct { LabVec3 minimum,maximum; } LabAabb;
typedef struct {
 LabId a,b; LabVec3 point,normal; double penetration,normal_impulse,restitution_bias; LabVec3 friction_impulse; unsigned lifetime;
} LabContact;
typedef struct { LabId id; double position,velocity,reaction_force,reaction_torque,error,effort; bool at_limit; } LabJointState;
typedef struct {
 double time,maximum_penetration,maximum_joint_error,residual,kinetic_energy,potential_energy;
 double contact_velocity_residual,friction_impulse_change;unsigned actual_substeps;bool smooth_integration;
 double broad_seconds,narrow_seconds,solver_seconds,energy_change; uint64_t steps; size_t bodies,pairs,contacts,joints,memory_bytes;
} LabSimulationDiagnostics;
typedef enum { LAB_EVENT_FORCE,LAB_EVENT_POINT_FORCE,LAB_EVENT_TORQUE,LAB_EVENT_IMPULSE,LAB_EVENT_ANGULAR_IMPULSE,LAB_EVENT_ACTUATOR,LAB_EVENT_KINEMATIC,LAB_EVENT_PAUSE,LAB_EVENT_LOCAL_POINT_FORCE,LAB_EVENT_DIGITAL } LabRuntimeEventType;
typedef struct { uint64_t step; LabRuntimeEventType type; LabId target; LabVec3 value,point; double scalar; } LabRuntimeEvent;
typedef struct LabSimulationInstance LabSimulationInstance;
typedef struct { double interval,seconds,electrical_conversion_energy,mechanical_work,energy_residual;unsigned warnings,strong_iterations;double strong_residual,relaxation;bool strong_converged; } LabCouplingDiagnostics;
const LabFluidNetwork *lab_simulation_fluid(const LabSimulationInstance *s);
const LabThermalRuntime *lab_simulation_thermal(const LabSimulationInstance *s);
double lab_simulation_thermal_pending(const LabSimulationInstance *s);
LabResult lab_simulation_flush_thermal(LabSimulationInstance *s);
const LabMixedSignal *lab_simulation_mixed(const LabSimulationInstance *s);
const LabCouplingDiagnostics *lab_simulation_coupling(const LabSimulationInstance *s);
LabResult lab_simulation_sensor(const LabSimulationInstance *s,LabId sensor,double *value);
LabResult lab_simulation_create(const LabProject *project,LabSimulationInstance **out);
void lab_simulation_destroy(LabSimulationInstance *s);
LabResult lab_simulation_reset(LabSimulationInstance *s);
LabResult lab_simulation_step(LabSimulationInstance *s);
LabResult lab_simulation_event(LabSimulationInstance *s,LabRuntimeEvent event);
/* Fixed steps accumulated from UI elapsed time. Explicit cap avoids unbounded UI stalls. */
LabResult lab_simulation_advance(LabSimulationInstance *s,double elapsed,double speed,unsigned max_steps);
const LabBodyState *lab_simulation_body(const LabSimulationInstance *s,LabId id);
const LabBodyState *lab_simulation_body_at(const LabSimulationInstance *s,size_t i);
const LabJointState *lab_simulation_joint_at(const LabSimulationInstance *s,size_t i);
const LabContact *lab_simulation_contact_at(const LabSimulationInstance *s,size_t i);
const LabSimulationDiagnostics *lab_simulation_diagnostics(const LabSimulationInstance *s);
const LabSimulationSettings *lab_simulation_settings(const LabSimulationInstance *s);
const LabProject *lab_simulation_definition(const LabSimulationInstance *s);
size_t lab_simulation_event_count(const LabSimulationInstance *s);
const LabRuntimeEvent *lab_simulation_event_at(const LabSimulationInstance *s,size_t i);
typedef struct { unsigned type;LabId body;LabVec3 center,size;LabQuat rotation;LabAabb bounds; } LabColliderView;
size_t lab_simulation_collider_count(const LabSimulationInstance *s);
bool lab_simulation_collider_view(const LabSimulationInstance *s,size_t i,LabColliderView *out);
bool lab_simulation_joint_geometry(const LabSimulationInstance *s,size_t i,LabVec3 *a,LabVec3 *b,LabVec3 *axis);
LabMatrix lab_simulation_entity_matrix(const LabBodyState *body);
LabQuat lab_quat_identity(void);
LabQuat lab_quat_product(LabQuat a,LabQuat b);
LabQuat lab_quat_normalize(LabQuat q);
LabVec3 lab_quat_rotate(LabQuat q,LabVec3 v);
#endif
