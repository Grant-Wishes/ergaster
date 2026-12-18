#include "runtime.h"
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include <time.h>
#include "lab/platform.h"
size_t body_index(const LabSimulationInstance *s,LabId id) {
    const LabIndexEntry *entry=lab_index(&s->definition,id);
    return entry&&entry->kind==LAB_ID_BODY?entry->index:SIZE_MAX;
}
static bool inverse(const double *a,double *m) {
    double d=a[0]*(a[4]*a[8]-a[5]*a[7])-a[1]*(a[3]*a[8]-a[5]*a[6])+a[2]*(a[3]*a[7]-a[4]*a[6]);
    if(!isfinite(d)||d<=0)return false;
    m[0]=(a[4]*a[8]-a[5]*a[7])/d;
    m[1]=(a[2]*a[7]-a[1]*a[8])/d;
    m[2]=(a[1]*a[5]-a[2]*a[4])/d;
    m[3]=(a[5]*a[6]-a[3]*a[8])/d;
    m[4]=(a[0]*a[8]-a[2]*a[6])/d;
    m[5]=(a[2]*a[3]-a[0]*a[5])/d;
    m[6]=(a[3]*a[7]-a[4]*a[6])/d;
    m[7]=(a[1]*a[6]-a[0]*a[7])/d;
    m[8]=(a[0]*a[4]-a[1]*a[3])/d;
    return true;
}
static LabQuat matrix_quat(LabMatrix m) {
    double trace=m.v[0]+m.v[5]+m.v[10];
    LabQuat q;
    if(trace>0) {
        double s=2*sqrt(trace+1);
        q=(LabQuat) {
            s/4,(m.v[9]-m.v[6])/s,(m.v[2]-m.v[8])/s,(m.v[4]-m.v[1])/s
        };
    }
    else if(m.v[0]>m.v[5]&&m.v[0]>m.v[10]) {
        double s=2*sqrt(1+m.v[0]-m.v[5]-m.v[10]);
        q=(LabQuat) {
            (m.v[9]-m.v[6])/s,s/4,(m.v[1]+m.v[4])/s,(m.v[2]+m.v[8])/s
        };
    }
    else if(m.v[5]>m.v[10]) {
        double s=2*sqrt(1+m.v[5]-m.v[0]-m.v[10]);
        q=(LabQuat) {
            (m.v[2]-m.v[8])/s,(m.v[1]+m.v[4])/s,s/4,(m.v[6]+m.v[9])/s
        };
    }
    else {
        double s=2*sqrt(1+m.v[10]-m.v[0]-m.v[5]);
        q=(LabQuat) {
            (m.v[4]-m.v[1])/s,(m.v[2]+m.v[8])/s,(m.v[6]+m.v[9])/s,s/4
        };
    }
    return lab_quat_normalize(q);
}
static LabResult reference_point(const LabProject *p,LabCadCache *cache,const LabRigidBodyDefinition *b,LabId ref,const double anchor[3],LabVec3 *out) {
    LabVec3 local=rv(anchor);
    if(ref) {
        const LabFeature *f=lab_feature(p,ref);
        const LabEvaluatedFeature *ev=lab_cad_feature(cache,ref);
        if(!f||f->part!=b->entity||!ev)return lab_result(LAB_REFERENCE_MISSING,ref,"joint construction reference missing");
        if(ev->status.code)return ev->status;
        if(f->type!=LAB_FEATURE_PLANE)return lab_result(LAB_REFERENCE_AMBIGUOUS,ref,"joint reference must be a construction plane or entity origin");
        LabExpressionResult r=lab_project_expression(p,b->entity,f->expression[0],LAB_LENGTH);
        if(!r.ok)return lab_result(LAB_EVALUATION,ref,r.message);
        local=lab_plane_point(f->plane,r.quantity.value,anchor[0],anchor[1],anchor[2]);
    }
    *out=lab_matrix_point(lab_entity_matrix(p,b->entity),local);
    return lab_result(LAB_OK,ref,"reference resolved");
}
static void initial_energy(LabSimulationInstance *s) {
    s->diagnostics.kinetic_energy=0;
    s->diagnostics.potential_energy=0;
    for(size_t i=0;i<s->count;i++) {
        const LabBodyState *b=&s->bodies[i];
        s->diagnostics.kinetic_energy+=.5*b->mass.mass*lab_dot(b->velocity,b->velocity)+.5*lab_dot(b->angular_velocity,inertia_apply(b,b->angular_velocity,false));
        s->diagnostics.potential_energy-=b->mass.mass*lab_dot(rv(s->settings.gravity),b->position);
    }
    s->initial_energy=s->diagnostics.kinetic_energy+s->diagnostics.potential_energy;
}
void lab_simulation_destroy(LabSimulationInstance *s) {
    if(!s)return;
    lab_fluid_network_destroy(s->fluid);lab_thermal_destroy(s->thermal);free(s->thermal_energy);free(s->thermal_previous);
    lab_mixed_destroy(s->mixed);
    free(s->motor_integrals);free(s->motor_conversion);free(s->motor_speeds);
    lab_project_free(&s->definition);
    free(s->bodies);
    free(s->initial);
    free(s->backup);
    free(s->shapes);
    lab_broadphase_destroy(s->broad);
    free(s->pairs);
    free(s->contacts);
    free(s->old_contacts);
    free(s->contact_heads);
    free(s->contact_next);
    free(s->joints);
    free(s->targets);
    free(s->events);
    free(s);
}
LabResult lab_simulation_create(const LabProject *project,LabSimulationInstance **out) {
    if(!project||!out)return lab_result(LAB_INVALID,0,"invalid simulation arguments");
    *out=NULL;
    LabResult r=lab_validate(project);
    if(r.code)return r;
    LabSimulationInstance *s=calloc(1,sizeof *s);
    LabCadCache *cache=lab_cad_cache_create();
    if(!s||!cache) {
        lab_simulation_destroy(s);
        lab_cad_cache_destroy(cache);
        return lab_result(LAB_OOM,0,"simulation allocation failed");
    }
    if(!lab_project_clone(&s->definition,project)) {
        r=lab_result(LAB_OOM,0,"definition snapshot allocation failed");
        goto fail;
    }
    s->settings=project->settings_count?project->settings[0]:lab_simulation_preset(1);
    s->count=project->bodies_count;
    s->shape_count=project->colliders_count;
    s->joint_count=project->joints_count;
    if(s->count>2000) {
        r=lab_result(LAB_CONFLICT,0,"CPU instance capacity is 2000 bodies");
        goto fail;
    }
    s->pair_capacity=s->shape_count*(s->shape_count+1)/2+1;
    s->contact_capacity=s->count*64+16;
    s->contact_hash_capacity=16;
    while(s->contact_hash_capacity<s->contact_capacity*2)s->contact_hash_capacity*=2;
#define ALLOC(field,count) do{s->field=calloc((count)?(count):1,sizeof *s->field);if(!s->field){r=lab_result(LAB_OOM,0,"simulation buffer allocation failed");goto fail;}}while(0)
    ALLOC(bodies,s->count);
    ALLOC(initial,s->count);
    ALLOC(backup,s->count);
    ALLOC(shapes,s->shape_count);
    ALLOC(pairs,s->pair_capacity);
    ALLOC(contacts,s->contact_capacity);
    ALLOC(old_contacts,s->contact_capacity);
    ALLOC(contact_heads,s->contact_hash_capacity);
    ALLOC(contact_next,s->contact_capacity);
    ALLOC(joints,s->joint_count);
    ALLOC(targets,project->actuators_count);
#undef ALLOC
    s->broad=lab_broadphase_create(s->shape_count?s->shape_count:1);
    if(!s->broad) {
        r=lab_result(LAB_OOM,0,"broad-phase allocation failed");
        goto fail;
    }
    r=lab_cad_update(cache,project);
    if(r.code)goto fail;
    for(size_t i=0;i<s->count;i++) {
        const LabRigidBodyDefinition *d=&project->bodies[i];
        LabBodyState *b=&s->bodies[i];
        b->id=d->id;
        b->entity=d->entity;
        b->motion=d->motion;
        b->material=lab_entity_material(project,d->entity);
        b->orientation=lab_quat_identity();
        b->initial_world=lab_entity_matrix(project,d->entity);
        b->linear_damping=d->linear_damping;
        b->angular_damping=d->angular_damping;
        b->velocity=rv(d->velocity);
        b->angular_velocity=rv(d->angular_velocity);
        /* Retain editable initial conditions for motion-type changes, but static
           bodies must never impart a fictitious contact surface velocity. */
        if(d->motion==LAB_STATIC)b->velocity=b->angular_velocity=lab_vec(0,0,0);
        if(d->motion==LAB_DYNAMIC) {
            r=lab_mass_properties(project,cache,d,&b->mass);
            if(r.code)goto fail;
            if(!inverse(b->mass.inertia,b->inverse_inertia)) {
                r=lab_result(LAB_EVALUATION,d->id,"inertia is singular/nonpositive");
                goto fail;
            }
            b->inverse_mass=1/b->mass.mass;
            b->position=b->mass.center;
        }
        else b->position=lab_matrix_point(b->initial_world,lab_vec(0,0,0));
        if(!isfinite(norm(b->position))||!isfinite(norm(b->velocity))||!isfinite(norm(b->angular_velocity))){r=lab_result(LAB_EVALUATION,b->id,"nonfinite initial body state");goto fail;}
        for(unsigned k=0;k<16;k++)if(!isfinite(b->initial_world.v[k])){r=lab_result(LAB_EVALUATION,b->id,"nonfinite scene transform");goto fail;}
        b->initial_center=b->position;
    }
    for(size_t i=0;i<s->shape_count;i++) {
        const LabColliderDefinition *d=&project->colliders[i];
        Shape *sh=&s->shapes[i];
        sh->type=d->type;
        sh->body=body_index(s,d->body);
        LabBodyState *b=&s->bodies[sh->body];
        LabVec3 center=rv(d->center);
        sh->size=rv(d->size);
        LabMatrix m=b->initial_world;
        double scales[3];
        for(int k=0;k<3;k++) {
            scales[k]=hypot(hypot(m.v[k],m.v[4+k]),m.v[8+k]);
            for(int j=0;j<3;j++)m.v[4*j+k]/=scales[k];
        }
        LabVec3 x=lab_vec(m.v[0],m.v[4],m.v[8]),y=lab_vec(m.v[1],m.v[5],m.v[9]),z=lab_vec(m.v[2],m.v[6],m.v[10]);
        if(fabs(lab_dot(x,y))+fabs(lab_dot(x,z))+fabs(lab_dot(y,z))>1e-8) {
            r=lab_result(LAB_EVALUATION,d->id,"sheared scene transforms require explicit geometry conversion");
            goto fail;
        }
        sh->initial_rotation=matrix_quat(m);
        if(d->automatic&&d->type!=LAB_COLLIDER_PLANE) {
            LabVec3 lo,hi;
            const LabComponent *g=lab_component(project,b->entity,LAB_GEOMETRY);
            if(g) {
                hi=lab_mul(rv(g->value.box.size),.5);
                lo=lab_mul(hi,-1);
            }
            else {
                LabMeasurements measure;
                r=lab_cad_measure(cache,b->entity,&measure);
                if(r.code)goto fail;
                lo=measure.minimum;
                hi=measure.maximum;
            }
            center=lab_mul(lab_add(lo,hi),.5);
            LabVec3 size=lab_sub(hi,lo);
            sh->size=lab_vec(size.x*scales[0],size.y*scales[1],size.z*scales[2]);
            if(sh->type==LAB_COLLIDER_SPHERE)sh->size.x=norm(sh->size)/2;
            else if(sh->type==LAB_COLLIDER_CYLINDER||sh->type==LAB_COLLIDER_CAPSULE) {
                double radius=hypot(sh->size.x,sh->size.y)/2,height=sh->size.z;
                sh->size=lab_vec(radius,height,0);
            }
        }
        else {
            sh->size.x*=scales[0];
            sh->size.y*=sh->type==LAB_COLLIDER_BOX?scales[1]:scales[2];
            sh->size.z*=scales[2];
            if(sh->type!=LAB_COLLIDER_BOX&&sh->type!=LAB_COLLIDER_PLANE&&(fabs(scales[0]-scales[1])>1e-9||fabs(scales[0]-scales[2])>1e-9)) {
                r=lab_result(LAB_EVALUATION,d->id,"manual curved collider requires uniform scale");
                goto fail;
            }
        }
        sh->center=lab_sub(lab_matrix_point(b->initial_world,center),b->position);
        size_t handle;
        r=lab_broadphase_insert(s->broad,i+1,(LabAabb) {
            0
        },&handle);
        if(r.code)goto fail;
    }
    for(size_t i=0;i<s->joint_count;i++) {
        Joint *j=&s->joints[i];
        j->definition=project->joints[i];
        j->a=body_index(s,j->definition.a);
        j->b=body_index(s,j->definition.b);
        LabVec3 a,b;
        r=reference_point(project,cache,lab_body(project,j->definition.a),j->definition.reference_a,j->definition.anchor_a,&a);
        if(r.code)goto fail;
        if(j->b!=SIZE_MAX) {
            r=reference_point(project,cache,lab_body(project,j->definition.b),j->definition.reference_b,j->definition.anchor_b,&b);
            if(r.code)goto fail;
        }
        else {
            if(j->definition.reference_b) {
                r=lab_result(LAB_REFERENCE_MISSING,j->definition.reference_b,"world anchor cannot reference a Part feature");
                goto fail;
            }
            b=rv(j->definition.anchor_b);
        }
        j->anchor_a=lab_sub(a,s->bodies[j->a].position);
        j->anchor_b=j->b==SIZE_MAX?b:lab_sub(b,s->bodies[j->b].position);
        LabMatrix m=s->bodies[j->a].initial_world;
        LabVec3 axis=rv(j->definition.axis);
        j->axis_a=lab_normalize(lab_sub(lab_matrix_point(m,axis),lab_matrix_point(m,lab_vec(0,0,0))));
        j->axis_b=j->axis_a;
        j->relative=lab_quat_identity();
        j->state.id=j->definition.id;
    }
    for(size_t i=0;i<project->actuators_count;i++)s->targets[i]=project->actuators[i].target;
    memcpy(s->initial,s->bodies,s->count*sizeof *s->bodies);
    s->paused=true;
    s->diagnostics.bodies=s->count;
    s->diagnostics.joints=s->joint_count;
    s->diagnostics.memory_bytes=sizeof *s+lab_project_bytes(&s->definition)+s->count*3*sizeof *s->bodies+s->shape_count*(sizeof *s->shapes)+s->pair_capacity*sizeof *s->pairs+2*s->contact_capacity*sizeof *s->contacts+lab_broadphase_bytes(s->broad)+s->joint_count*sizeof *s->joints+(s->contact_hash_capacity+s->contact_capacity)*sizeof(size_t);
    measure_joints(s);
    initial_energy(s);
    r=lab_coupling_create(s);if(r.code)goto fail;
    r=lab_thermal_coupling_create(s);if(r.code)goto fail;
    if(project->fluid_nodes_count){r=lab_fluid_network_create(project,&s->fluid);if(r.code)goto fail;r=lab_fluid_network_solve(s->fluid);if(r.code)goto fail;s->diagnostics.memory_bytes+=lab_fluid_network_diagnostics(s->fluid)->memory_bytes;}
    if(!isfinite(s->initial_energy)){r=lab_result(LAB_EVALUATION,0,"nonfinite initial energy");goto fail;}
    lab_cad_cache_destroy(cache);
    *out=s;
    return lab_result(LAB_OK,0,"simulation instance created");
    fail:lab_cad_cache_destroy(cache);
    lab_simulation_destroy(s);
    return r;
}
LabResult lab_simulation_reset(LabSimulationInstance *s) {
    if(!s||s->sealed)return lab_result(LAB_CONFLICT,0,"simulation missing or sealed by completed experiment");
    memcpy(s->bodies,s->initial,s->count*sizeof *s->bodies);
    s->contact_count=s->old_count=s->event_count=0;
    s->failed=false;
    s->paused=true;
    s->accumulator=0;
    size_t memory=s->diagnostics.memory_bytes;
    s->diagnostics=(LabSimulationDiagnostics) {
        .bodies=s->count,.joints=s->joint_count,.memory_bytes=memory
    };
    for(size_t i=0;i<s->joint_count;i++) {
        s->joints[i].state=(LabJointState) {
            .id=s->joints[i].definition.id
        };
        s->joints[i].previous_angle=0;s->joints[i].motor_effort=0;
    }
    for(size_t i=0;i<s->definition.actuators_count;i++)s->targets[i]=s->definition.actuators[i].target;
    measure_joints(s);
    initial_energy(s);
    s->coupling=(LabCouplingDiagnostics){.interval=s->settings.dt};
    if(s->mixed){LabResult r=lab_mixed_reset(s->mixed);if(r.code){s->failed=true;return r;}}
    LabResult thermal=lab_thermal_coupling_reset(s);if(thermal.code)s->failed=true;
    return thermal.code?thermal:lab_result(LAB_OK,0,"simulation reset");
}
LabResult lab_simulation_event(LabSimulationInstance *s,LabRuntimeEvent event) {
    if(!s||s->sealed||event.type>LAB_EVENT_DIGITAL||!isfinite(norm(event.value))||!isfinite(norm(event.point))||!isfinite(event.scalar))return lab_result(LAB_INVALID,event.target,"invalid runtime event");
    size_t index=body_index(s,event.target),act=SIZE_MAX;
    if(event.type==LAB_EVENT_DIGITAL){
        if(!s->mixed||!lab_signal(&s->definition,event.target)||event.scalar<0||event.scalar>3||event.scalar!=floor(event.scalar))return lab_result(LAB_INVALID,event.target,"invalid digital input event");
    }
    else if(event.type==LAB_EVENT_ACTUATOR) {
        for(size_t i=0;i<s->definition.actuators_count;i++)if(s->definition.actuators[i].id==event.target)act=i;
        if(act==SIZE_MAX)return lab_result(LAB_NOT_FOUND,event.target,"actuator missing");
    }
    else if(event.type!=LAB_EVENT_PAUSE) {
        if(index==SIZE_MAX)return lab_result(LAB_NOT_FOUND,event.target,"runtime body missing");
        if(event.type==LAB_EVENT_KINEMATIC&&s->bodies[index].motion!=LAB_KINEMATIC)return lab_result(LAB_CONFLICT,event.target,"kinematic target requires kinematic body");
    }
    if(s->event_count==s->event_capacity) {
        size_t cap=s->event_capacity?s->event_capacity*2:64;
        if(cap>1000000)return lab_result(LAB_CONFLICT,0,"runtime event capacity exceeded");
        LabRuntimeEvent *v=realloc(s->events,cap*sizeof *v);
        if(!v)return lab_result(LAB_OOM,0,"event log allocation failed");
        s->events=v;
        s->event_capacity=cap;
    }
    event.step=s->diagnostics.steps;
    s->events[s->event_count++]=event;
    LabBodyState *b=index==SIZE_MAX?NULL:&s->bodies[index];
    switch(event.type) {
        case LAB_EVENT_DIGITAL:{LabResult r=lab_mixed_schedule_signal(s->mixed,event.target,(unsigned)event.scalar,s->diagnostics.time);if(r.code){s->event_count--;return r;}break;}
        case LAB_EVENT_FORCE:b->force=lab_add(b->force,event.value);
        break;
        case LAB_EVENT_POINT_FORCE:b->force=lab_add(b->force,event.value);
        b->torque=lab_add(b->torque,lab_cross(lab_sub(event.point,b->position),event.value));
        break;
        case LAB_EVENT_LOCAL_POINT_FORCE: {
            LabVec3 point=lab_matrix_point(lab_simulation_entity_matrix(b),event.point);
            b->force=lab_add(b->force,event.value);
            b->torque=lab_add(b->torque,lab_cross(lab_sub(point,b->position),event.value));
            break;
        }
        case LAB_EVENT_TORQUE:b->torque=lab_add(b->torque,event.value);
        break;
        case LAB_EVENT_IMPULSE:body_impulse(b,event.value,event.point);
        break;
        case LAB_EVENT_ANGULAR_IMPULSE:b->angular_velocity=lab_add(b->angular_velocity,inertia_apply(b,event.value,true));
        break;
        case LAB_EVENT_ACTUATOR:s->targets[act]=event.scalar;
        break;
        case LAB_EVENT_KINEMATIC:b->kinematic_one_step=true;
        b->velocity=lab_mul(lab_sub(event.value,b->position),1/s->settings.dt);
        break;
        case LAB_EVENT_PAUSE:s->paused=event.scalar!=0;
        break;
    }
    return lab_result(LAB_OK,event.target,"runtime event applied and logged");
}
/* Exact held-force translation with linear damping and explicit midpoint angular
   dynamics. Only selected for globally smooth, unconstrained configurations. */
static LabQuat rotate_step(LabQuat q,LabVec3 omega,double dt){double speed=norm(omega);if(speed<1e-30)return q;double angle=.5*speed*dt,k=sin(angle)/speed;return lab_quat_normalize(lab_quat_product((LabQuat){cos(angle),omega.x*k,omega.y*k,omega.z*k},q));}
static LabVec3 angular_rate(const LabBodyState *b){return lab_sub(inertia_apply(b,lab_sub(b->torque,lab_cross(b->angular_velocity,inertia_apply(b,b->angular_velocity,false))),true),lab_mul(b->angular_velocity,b->angular_damping));}
static void smooth_body(LabBodyState *b,LabVec3 g,double dt){LabVec3 acceleration=lab_add(g,lab_mul(b->force,b->inverse_mass));double d=b->linear_damping,phi=dt,psi=.5*dt*dt,decay=1;if(d*dt>1e-6){decay=exp(-d*dt);phi=-expm1(-d*dt)/d;psi=(dt-phi)/d;}else if(d>0){double z=d*dt;decay=exp(-z);phi=dt*(1-z/2+z*z/6);psi=dt*dt*(.5-z/6+z*z/24);}b->position=lab_add(b->position,lab_add(lab_mul(b->velocity,phi),lab_mul(acceleration,psi)));b->velocity=lab_add(lab_mul(b->velocity,decay),lab_mul(acceleration,phi));LabBodyState mid=*b;mid.orientation=rotate_step(b->orientation,b->angular_velocity,dt/2);mid.angular_velocity=lab_add(b->angular_velocity,lab_mul(angular_rate(b),dt/2));LabVec3 omega=lab_add(b->angular_velocity,lab_mul(angular_rate(&mid),dt));b->orientation=rotate_step(b->orientation,mid.angular_velocity,dt);b->angular_velocity=omega;}
LabResult lab_simulation_step(LabSimulationInstance *s) {
    if(!s||s->failed||s->sealed)return lab_result(LAB_CONFLICT,0,"simulation failed or missing; reset required");
    memcpy(s->backup,s->bodies,s->count*sizeof *s->bodies);
    double macro_dt=s->settings.dt,dt=macro_dt;
    unsigned substeps=s->settings.substeps?s->settings.substeps:1;
    if(s->settings.maximum_rotation>0)for(size_t i=0;i<s->count;i++){double required=ceil(norm(s->bodies[i].angular_velocity)*macro_dt/s->settings.maximum_rotation);if(required>128)return lab_result(LAB_EVALUATION,s->bodies[i].id,"mechanical subdivision exceeds 128; reduce macro dt");if(required>substeps)substeps=(unsigned)required;}
    bool smooth=s->settings.integration==1&&!s->shape_count&&!s->joint_count;
    s->diagnostics.actual_substeps=substeps;s->diagnostics.smooth_integration=smooth;
    LabResult r=lab_thermal_coupling_before(s);if(r.code)goto failed;
    r=lab_coupling_before(s);if(r.code)goto failed;
    dt=macro_dt/substeps;s->settings.dt=dt;
    if(s->previous_constraint_dt>0&&s->previous_constraint_dt!=dt)for(size_t i=0;i<s->contact_count;i++){double scale=dt/s->previous_constraint_dt;s->contacts[i].normal_impulse*=scale;s->contacts[i].friction_impulse=lab_mul(s->contacts[i].friction_impulse,scale);}
    s->previous_constraint_dt=dt;
    double total_solver=0;
    for(unsigned sub=0;sub<substeps;sub++){
    for(size_t i=0;i<s->count;i++) {
        LabBodyState *b=&s->bodies[i];
        if(b->motion!=LAB_DYNAMIC)continue;
        b->applied_force=lab_add(b->force,lab_mul(rv(s->settings.gravity),b->mass.mass));b->applied_torque=b->torque;
        if(smooth){smooth_body(b,rv(s->settings.gravity),dt);continue;}
        b->velocity=lab_mul(lab_add(b->velocity,lab_mul(lab_add(rv(s->settings.gravity),lab_mul(b->force,b->inverse_mass)),dt)),1/(1+b->linear_damping*dt));
        LabVec3 gyro=lab_cross(b->angular_velocity,inertia_apply(b,b->angular_velocity,false));
        b->angular_velocity=lab_mul(lab_add(b->angular_velocity,lab_mul(inertia_apply(b,lab_sub(b->torque,gyro),true),dt)),1/(1+b->angular_damping*dt));
    }
    r=collision_update(s);
    if(r.code)goto failed;
    double start=lab_monotonic_seconds();
    solve_constraints(s);
    double end=lab_monotonic_seconds();
    total_solver+=end-start;
    s->diagnostics.kinetic_energy=s->diagnostics.potential_energy=0;
    for(size_t i=0;i<s->count;i++) {
        LabBodyState *b=&s->bodies[i];
        if(b->motion!=LAB_STATIC&&!(smooth&&b->motion==LAB_DYNAMIC)) {
            b->position=lab_add(b->position,lab_mul(b->velocity,dt));
            LabQuat dq=lab_quat_product((LabQuat) {
                0,b->angular_velocity.x,b->angular_velocity.y,b->angular_velocity.z
            },b->orientation);
            b->orientation=lab_quat_normalize((LabQuat) {
                b->orientation.w+dq.w*dt/2,b->orientation.x+dq.x*dt/2,b->orientation.y+dq.y*dt/2,b->orientation.z+dq.z*dt/2
            });
        }
        if(sub+1==substeps&&b->kinematic_one_step) {
            b->velocity=lab_vec(0,0,0);
            b->kinematic_one_step=false;
        }
        if(sub+1==substeps)b->force=b->torque=lab_vec(0,0,0);
        if(!isfinite(norm(b->position))||!isfinite(norm(b->velocity))||!isfinite(norm(b->angular_velocity))||norm(b->position)>1e12||norm(b->velocity)>1e12||norm(b->angular_velocity)>1e12) {
            r=lab_result(LAB_EVALUATION,b->id,"nonfinite or out-of-range runtime state; step rolled back");
            goto failed;
        }
        s->diagnostics.kinetic_energy+=.5*b->mass.mass*lab_dot(b->velocity,b->velocity)+.5*lab_dot(b->angular_velocity,inertia_apply(b,b->angular_velocity,false));
        s->diagnostics.potential_energy-=b->mass.mass*lab_dot(rv(s->settings.gravity),b->position);
    }
    measure_joints(s);
    }
    s->settings.dt=macro_dt;s->diagnostics.solver_seconds=total_solver;
    lab_coupling_after(s);
    if(!isfinite(s->coupling.mechanical_work)||!isfinite(s->coupling.electrical_conversion_energy)||!isfinite(s->coupling.energy_residual)){r=lab_result(LAB_EVALUATION,0,"nonfinite coupling work; reset required");goto failed;}
    s->diagnostics.energy_change=s->diagnostics.kinetic_energy+s->diagnostics.potential_energy-s->initial_energy;
    if(!isfinite(s->diagnostics.kinetic_energy)||!isfinite(s->diagnostics.potential_energy)||!isfinite(s->diagnostics.energy_change)){r=lab_result(LAB_EVALUATION,0,"nonfinite runtime energy; step rolled back");goto failed;}
    r=lab_thermal_coupling_after(s);if(r.code)goto failed;
    s->diagnostics.steps++;
    s->diagnostics.time=s->diagnostics.steps*macro_dt;
    return lab_result(LAB_OK,0,"stepped");
    failed:s->settings.dt=macro_dt;memcpy(s->bodies,s->backup,s->count*sizeof *s->bodies);
    s->failed=true;
    s->paused=true;
    return r;
}
LabResult lab_simulation_advance(LabSimulationInstance *s,double elapsed,double speed,unsigned cap) {
    if(!s||!isfinite(elapsed)||!isfinite(speed)||elapsed<0||speed<0||speed>100||!cap)return lab_result(LAB_INVALID,0,"invalid simulation clock input");
    if(s->paused)return lab_result(LAB_OK,0,"paused");
    s->accumulator+=elapsed*speed;
    unsigned n=0;
    while(s->accumulator>=s->settings.dt&&n++<cap) {
        LabResult r=lab_simulation_step(s);
        if(r.code)return r;
        s->accumulator-=s->settings.dt;
    }
    return lab_result(LAB_OK,0,s->accumulator>=s->settings.dt?"simulation behind wall clock":"advanced");
}
const LabBodyState *lab_simulation_body(const LabSimulationInstance *s,LabId id) {
    if(!s)return NULL;
    size_t i=body_index(s,id);
    return i==SIZE_MAX?NULL:&s->bodies[i];
}
const LabBodyState *lab_simulation_body_at(const LabSimulationInstance *s,size_t i) {
    return s&&i<s->count?&s->bodies[i]:NULL;
}
const LabJointState *lab_simulation_joint_at(const LabSimulationInstance *s,size_t i) {
    return s&&i<s->joint_count?&s->joints[i].state:NULL;
}
const LabContact *lab_simulation_contact_at(const LabSimulationInstance *s,size_t i) {
    return s&&i<s->contact_count?&s->contacts[i]:NULL;
}
const LabSimulationDiagnostics *lab_simulation_diagnostics(const LabSimulationInstance *s) {
    return s?&s->diagnostics:NULL;
}
const LabSimulationSettings *lab_simulation_settings(const LabSimulationInstance *s) {
    return s?&s->settings:NULL;
}
const LabProject *lab_simulation_definition(const LabSimulationInstance *s) {
    return s?&s->definition:NULL;
}
size_t lab_simulation_event_count(const LabSimulationInstance *s) {
    return s?s->event_count:0;
}
const LabRuntimeEvent *lab_simulation_event_at(const LabSimulationInstance *s,size_t i) {
    return s&&i<s->event_count?&s->events[i]:NULL;
}
size_t lab_simulation_collider_count(const LabSimulationInstance *s) {
    return s?s->shape_count:0;
}
bool lab_simulation_collider_view(const LabSimulationInstance *s,size_t i,LabColliderView *out) {
    if(!s||!out||i>=s->shape_count)return false;
    const Shape *sh=&s->shapes[i];
    const LabBodyState *b=&s->bodies[sh->body];
    out->type=sh->type;
    out->body=b->id;
    out->size=sh->size;
    out->center=lab_add(b->position,lab_quat_rotate(b->orientation,sh->center));
    out->rotation=lab_quat_product(b->orientation,sh->initial_rotation);
    out->bounds.minimum=lab_vec(shape_support(sh,b,lab_vec(-1,0,0)).x,shape_support(sh,b,lab_vec(0,-1,0)).y,shape_support(sh,b,lab_vec(0,0,-1)).z);
    out->bounds.maximum=lab_vec(shape_support(sh,b,lab_vec(1,0,0)).x,shape_support(sh,b,lab_vec(0,1,0)).y,shape_support(sh,b,lab_vec(0,0,1)).z);
    return true;
}
bool lab_simulation_joint_geometry(const LabSimulationInstance *s,size_t i,LabVec3 *a,LabVec3 *b,LabVec3 *axis) {
    if(!s||i>=s->joint_count)return false;
    const Joint *j=&s->joints[i];
    const LabBodyState *ba=&s->bodies[j->a],*bb=j->b==SIZE_MAX?NULL:&s->bodies[j->b];
    *a=lab_add(ba->position,lab_quat_rotate(ba->orientation,j->anchor_a));
    *b=bb?lab_add(bb->position,lab_quat_rotate(bb->orientation,j->anchor_b)):j->anchor_b;
    *axis=lab_quat_rotate(ba->orientation,j->axis_a);
    return true;
}
