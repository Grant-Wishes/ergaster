#ifndef LAB_RUNTIME_INTERNAL_H
#define LAB_RUNTIME_INTERNAL_H
#include "lab/simulation.h"
#include "lab/broadphase.h"
#include "internal.h"
typedef struct { unsigned type; size_t body; LabVec3 center,size; LabQuat initial_rotation; } Shape;
typedef struct { size_t a,b; } Pair;
typedef struct { LabJointDefinition definition; size_t a,b; LabVec3 anchor_a,anchor_b,axis_a,axis_b; LabQuat relative; LabJointState state; LabVec3 reaction_linear,reaction_angular; double previous_angle,motor_effort; } Joint;
struct LabSimulationInstance {
 LabFluidNetwork *fluid;
 LabThermalRuntime *thermal;double *thermal_energy,*thermal_previous;uint64_t thermal_stride;
 LabMixedSignal *mixed;LabCouplingDiagnostics coupling;double *motor_integrals,*motor_conversion,*motor_speeds;
 LabProject definition; LabSimulationSettings settings; LabBodyState *bodies,*initial,*backup; size_t count;
 Shape *shapes; size_t shape_count; LabBroadphase *broad; Pair *pairs;size_t pair_count,pair_capacity;
 size_t *contact_heads,*contact_next,contact_hash_capacity;
 LabContact *contacts,*old_contacts;size_t contact_count,old_count,contact_capacity;
 Joint *joints;size_t joint_count; double *targets; LabRuntimeEvent *events;size_t event_count,event_capacity;
 LabSimulationDiagnostics diagnostics; double accumulator,initial_energy,previous_constraint_dt; bool paused,failed,sealed;
};
LabVec3 rv(const double a[3]);
double norm(LabVec3 v);
LabQuat conjugate(LabQuat q);
LabVec3 inertia_apply(const LabBodyState *b,LabVec3 v,bool inverse);
void body_impulse(LabBodyState *b,LabVec3 impulse,LabVec3 point);
LabVec3 point_velocity(const LabBodyState *b,LabVec3 point);
LabVec3 shape_support(const Shape *shape,const LabBodyState *b,LabVec3 direction);
LabResult collision_update(LabSimulationInstance *s);
bool lab_strong_enabled(const LabSimulationInstance *s);
LabResult lab_strong_advance(LabSimulationInstance *s,double target);
LabResult lab_thermal_coupling_create(LabSimulationInstance *s);
LabResult lab_thermal_coupling_before(LabSimulationInstance *s);
LabResult lab_thermal_coupling_after(LabSimulationInstance *s);
LabResult lab_thermal_coupling_reset(LabSimulationInstance *s);
LabResult lab_coupling_create(LabSimulationInstance *s);
LabResult lab_coupling_before(LabSimulationInstance *s);
void lab_coupling_after(LabSimulationInstance *s);
void measure_joints(LabSimulationInstance *s);
void solve_constraints(LabSimulationInstance *s);
size_t body_index(const LabSimulationInstance *s,LabId id);
#endif
