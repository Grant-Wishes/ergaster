#include "../mechanics/runtime.h"
#include <math.h>
#include <stdlib.h>
#include <time.h>
#include "lab/platform.h"
static double seconds(void){return lab_monotonic_seconds();}
LabResult lab_simulation_sensor(const LabSimulationInstance *s,LabId id,double *value){
    if(!s||!value)return lab_result(LAB_INVALID,id,"invalid sensor query");
    const LabSensorDefinition *sensor=lab_sensor(&s->definition,id);if(!sensor)return lab_result(LAB_NOT_FOUND,id,"sensor missing");
    const LabIndexEntry *ref=lab_index(&s->definition,sensor->joint);if(!ref||ref->kind!=LAB_ID_JOINT)return lab_result(LAB_REFERENCE_MISSING,id,"sensor joint missing");
    const LabJointState *joint=&s->joints[ref->index].state;double raw=sensor->type==LAB_SENSOR_ANGLE?joint->position:joint->velocity;
    if(sensor->type==LAB_SENSOR_ANGLE&&sensor->resolution)raw=round(raw/(2*LAB_PI)*sensor->resolution)*(2*LAB_PI)/sensor->resolution;
    *value=raw*sensor->scale+sensor->offset;return lab_result(LAB_OK,id,"noiseless functional encoder sampled");
}
static LabResult sample(void *context,LabId id,double *value){return lab_simulation_sensor(context,id,value);}
LabResult lab_coupling_create(LabSimulationInstance *s){
    const LabProject *p=&s->definition;
    if(!p->devices_count&&!p->controllers_count&&!p->signals_count&&!p->enets_count)return lab_result(LAB_OK,0,"mechanics-only instance");
    LabElectricalSettings cfg=p->esettings_count?p->esettings[0]:lab_electrical_defaults();
    s->settings.dt=fmin(s->settings.dt,cfg.coupling_interval);s->coupling.interval=s->settings.dt;
    s->motor_integrals=calloc(p->devices_count?p->devices_count:1,sizeof(double));
    s->motor_conversion=calloc(p->devices_count?p->devices_count:1,sizeof(double));
    s->motor_speeds=calloc(p->devices_count?p->devices_count:1,sizeof(double));
    if(!s->motor_integrals||!s->motor_conversion||!s->motor_speeds)return lab_result(LAB_OOM,0,"coupling workspace allocation failed");
    return lab_mixed_create(p,sample,s,&s->mixed);
}
LabResult lab_coupling_before(LabSimulationInstance *s){
    if(!s->mixed)return lab_strong_enabled(s)?lab_strong_advance(s,(s->diagnostics.steps+1)*s->settings.dt):lab_result(LAB_OK,0,"no coupled domains");
    double start=seconds();
    for(size_t i=0;i<s->joint_count;i++)s->joints[i].motor_effort=0;
    for(size_t i=0;i<s->definition.devices_count;i++){
        const LabElectricalDevice *d=&s->definition.devices[i];if(d->type!=LAB_E_MOTOR)continue;
        const LabIndexEntry *ref=lab_index(&s->definition,d->joint);Joint *joint=&s->joints[ref->index];
        const LabDeviceState *state=lab_circuit_device(lab_mixed_circuit(s->mixed),d->id);
        s->motor_integrals[i]=state->current_integral;s->motor_conversion[i]=state->conversion_energy;s->motor_speeds[i]=joint->state.velocity;
        LabResult r=lab_mixed_motor_speed(s->mixed,d->id,joint->state.velocity);if(r.code)return r;
        if(d->parameter[1]>0&&s->settings.dt>5*d->parameter[1]/d->parameter[0])s->coupling.warnings|=1;
    }
    LabResult r=lab_strong_enabled(s)?lab_strong_advance(s,(s->diagnostics.steps+1)*s->settings.dt):lab_mixed_advance(s->mixed,(s->diagnostics.steps+1)*s->settings.dt);if(r.code)return r;
    for(size_t i=0;i<s->definition.devices_count;i++){
        const LabElectricalDevice *d=&s->definition.devices[i];if(d->type!=LAB_E_MOTOR)continue;
        const LabIndexEntry *ref=lab_index(&s->definition,d->joint);Joint *j=&s->joints[ref->index];
        const LabDeviceState *state=lab_circuit_device(lab_mixed_circuit(s->mixed),d->id);
        double average=(state->current_integral-s->motor_integrals[i])/s->settings.dt,effort=d->parameter[2]*average;
        LabVec3 axis=lab_quat_rotate(j->b==SIZE_MAX?lab_quat_identity():s->bodies[j->b].orientation,j->axis_b);
        LabVec3 torque=lab_mul(axis,effort);s->bodies[j->a].torque=lab_add(s->bodies[j->a].torque,torque);
        if(j->b!=SIZE_MAX)s->bodies[j->b].torque=lab_sub(s->bodies[j->b].torque,torque);
        j->motor_effort+=effort;s->motor_integrals[i]=effort;
        s->coupling.electrical_conversion_energy+=state->conversion_energy-s->motor_conversion[i];
    }
    s->coupling.seconds=seconds()-start;
    return lab_result(LAB_OK,0,"electrical substeps averaged into joint torque");
}
void lab_coupling_after(LabSimulationInstance *s){
    if(!s->mixed)return;
    for(size_t i=0;i<s->definition.devices_count;i++){
        const LabElectricalDevice *d=&s->definition.devices[i];if(d->type!=LAB_E_MOTOR)continue;
        const LabIndexEntry *ref=lab_index(&s->definition,d->joint);
        s->coupling.mechanical_work+=s->motor_integrals[i]*s->settings.dt*.5*(s->motor_speeds[i]+s->joints[ref->index].state.velocity);
    }
    s->coupling.energy_residual=s->coupling.mechanical_work-s->coupling.electrical_conversion_energy;
}
const LabMixedSignal *lab_simulation_mixed(const LabSimulationInstance *s){return s?s->mixed:NULL;}
const LabCouplingDiagnostics *lab_simulation_coupling(const LabSimulationInstance *s){return s?&s->coupling:NULL;}
