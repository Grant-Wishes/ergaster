#include "internal.h"
#include "lab/mechanics.h"
#include <math.h>
#include <string.h>
#define ACCESS(n,table,t,k) \
 size_t lab_##n##_count(const LabProject *p){return p?p->table##_count:0;} \
 const t *lab_##n##_at(const LabProject *p,size_t i){return p&&i<p->table##_count?&p->table[i]:NULL;} \
 const t *lab_##n(const LabProject *p,LabId id){const LabIndexEntry *v=lab_index(p,id);return v&&v->kind==k?&p->table[v->index]:NULL;}
ACCESS(material,materials,LabMaterial,LAB_ID_MATERIAL) ACCESS(material_pair,material_pairs,LabMaterialPair,LAB_ID_PAIR) ACCESS(material_link,material_links,LabMaterialLink,LAB_ID_MATERIAL_LINK) ACCESS(body,bodies,LabRigidBodyDefinition,LAB_ID_BODY) ACCESS(collider,colliders,LabColliderDefinition,LAB_ID_COLLIDER) ACCESS(joint,joints,LabJointDefinition,LAB_ID_JOINT) ACCESS(actuator,actuators,LabActuatorDefinition,LAB_ID_ACTUATOR) ACCESS(settings,settings,LabSimulationSettings,LAB_ID_SETTINGS)
#undef ACCESS
LabSimulationSettings lab_simulation_preset(unsigned p)  {
    return (LabSimulationSettings) {
        .version=1,.iterations=p==0?16:p==1?32:64,.dt=p==0?.002:p==1?.001:.0005,.gravity= {
            0,0,-9.80665
        },.slop=1e-5,.bias=.15,.restitution_threshold=.05,.integration=p==3,.substeps=p==3?4:0,.maximum_rotation=p==3?.1:0
    };
}
LabId lab_entity_material(const LabProject *p,LabId entity)  {
    if(p) for(size_t i=0;i<p->material_links_count;i++) if(p->material_links[i].entity==entity)return p->material_links[i].material;
    return 0;
}
LabMaterialPair lab_material_interaction(const LabProject *p,LabId a,LabId b)  {
    if(p) for(size_t i=0;i<p->material_pairs_count;i++)  {
        LabMaterialPair q=p->material_pairs[i];
        if((q.a==a&&q.b==b)||(q.a==b&&q.b==a))return q;
    }
    /* No implicit material constants: a declared neutral fallback for unspecified pairs. */ return (LabMaterialPair) {
        .a=a,.b=b,.static_friction=.5,.dynamic_friction=.4,.restitution=0
    };
}
static bool finite_values(const double *v,size_t n) {
    for(size_t i=0;i<n;i++)if(!isfinite(v[i]))return false;
    return true;
}
LabResult lab_mechanics_validate(const LabProject *p)  {
#define CHECK(v,id,msg) do{if(!(v))return lab_result(LAB_INVALID,id,msg);}while(0)
    for(size_t i=0;i<p->materials_count;i++)  {
        const LabMaterial *v=&p->materials[i];
        if(v->version!=1)return lab_result(LAB_VERSION,v->id,"unsupported material model version");
        CHECK(lab_name_valid(v->name)&&isfinite(v->density)&&v->density>0&&v->density<=1e9,v->id,"invalid material name/density");
        for(int k=0;k<3;k++)CHECK(isfinite(v->color[k])&&v->color[k]>=0&&v->color[k]<=1,v->id,"invalid material color");
    }
    for(size_t i=0;i<p->material_pairs_count;i++) {
        const LabMaterialPair *v=&p->material_pairs[i];
        CHECK(lab_material(p,v->a)&&lab_material(p,v->b),v->id,"missing pair material");
        CHECK(isfinite(v->static_friction)&&isfinite(v->dynamic_friction)&&isfinite(v->restitution)&&v->dynamic_friction>=0&&v->static_friction>=v->dynamic_friction&&v->static_friction<=10&&v->restitution>=0&&v->restitution<=1,v->id,"invalid interaction coefficients");
        for(size_t j=0;j<i;j++)CHECK(!((p->material_pairs[j].a==v->a&&p->material_pairs[j].b==v->b)||(p->material_pairs[j].a==v->b&&p->material_pairs[j].b==v->a)),v->id,"duplicate unordered material pair");
    }
    for(size_t i=0;i<p->material_links_count;i++) {
        const LabMaterialLink *v=&p->material_links[i];
        CHECK(lab_entity(p,v->entity)&&lab_material(p,v->material),v->id,"missing material assignment target");
        for(size_t j=0;j<i;j++)CHECK(p->material_links[j].entity!=v->entity,v->id,"duplicate material assignment");
    }
    for(size_t i=0;i<p->bodies_count;i++) {
        const LabRigidBodyDefinition *v=&p->bodies[i];
        CHECK(lab_entity(p,v->entity)&&v->version==1&&v->motion<=LAB_KINEMATIC&&v->mass_policy<=LAB_MASS_MANUAL,v->id,"invalid rigid body definition");
        CHECK(isfinite(v->mass)&&finite_values(v->center,3)&&finite_values(v->inertia,6)&&finite_values(v->velocity,3)&&finite_values(v->angular_velocity,3)&&isfinite(v->linear_damping)&&isfinite(v->angular_damping)&&v->linear_damping>=0&&v->angular_damping>=0,v->id,"nonfinite body or negative damping");
        if(v->mass_policy==LAB_MASS_MANUAL) {
            double a=v->inertia[0],b=v->inertia[1],c=v->inertia[2],d=v->inertia[3],e=v->inertia[4],f=v->inertia[5];
            CHECK(v->mass>0&&a>0&&a*b-d*d>0&&a*b*c+2*d*e*f-a*f*f-b*e*e-c*d*d>0,v->id,"manual inertia must be positive definite");
        }
        if(v->motion==LAB_DYNAMIC&&v->mass_policy==LAB_MASS_AUTO)CHECK(lab_entity_material(p,v->entity),v->id,"automatic dynamic mass requires material assignment");
        for(size_t j=0;j<i;j++)CHECK(p->bodies[j].entity!=v->entity,v->id,"duplicate entity rigid body");
    }
    for(size_t i=0;i<p->colliders_count;i++) {
        const LabColliderDefinition *v=&p->colliders[i];
        const LabRigidBodyDefinition *b=lab_body(p,v->body);
        CHECK(b&&v->type<=LAB_COLLIDER_CYLINDER&&v->automatic<=1&&finite_values(v->center,3)&&finite_values(v->size,3),v->id,"invalid collider");
        CHECK(v->type!=LAB_COLLIDER_PLANE||b->motion==LAB_STATIC,v->id,"plane collider requires static body");
        if(!v->automatic&&v->type!=LAB_COLLIDER_PLANE) {
            CHECK(v->size[0]>0,v->id,"invalid collider radius/extent");
            if(v->type>=LAB_COLLIDER_BOX)CHECK(v->size[1]>0,v->id,"invalid collider length");
            if(v->type==LAB_COLLIDER_BOX)CHECK(v->size[2]>0,v->id,"invalid box extent");
        }
        for(size_t j=0;j<i;j++)CHECK(p->colliders[j].body!=v->body,v->id,"one collider per body in model v1");
    }
    for(size_t i=0;i<p->joints_count;i++) {
        const LabJointDefinition *v=&p->joints[i];
        CHECK(lab_body(p,v->a)&&(!v->b||lab_body(p,v->b))&&v->a!=v->b&&v->type<=LAB_JOINT_SPHERICAL&&v->limited<=1,v->id,"invalid joint bodies/type");
        CHECK(finite_values(v->anchor_a,3)&&finite_values(v->anchor_b,3)&&finite_values(v->axis,3)&&isfinite(v->lower)&&isfinite(v->upper)&&isfinite(v->distance)&&isfinite(v->damping)&&v->damping>=0&&v->distance>=0&&v->lower<=v->upper,v->id,"invalid joint quantities");
        double n=0;
        for(int k=0;k<3;k++)n+=v->axis[k]*v->axis[k];
        CHECK(n>1e-20&&isfinite(n),v->id,"joint axis is zero/overflow");
        /* Reference existence resolved on simulation creation, so CAD edits can report missing refs without silently retargeting. */
    }
    for(size_t i=0;i<p->actuators_count;i++) {
        const LabActuatorDefinition *v=&p->actuators[i];
        const LabJointDefinition *j=lab_joint(p,v->joint);
        CHECK(j&&(j->type==LAB_JOINT_REVOLUTE||j->type==LAB_JOINT_PRISMATIC)&&v->type<=LAB_ACTUATOR_SERVO&&isfinite(v->target)&&isfinite(v->maximum)&&isfinite(v->gain)&&v->maximum>0&&v->gain>=0,v->id,"invalid actuator");
        CHECK((v->type!=LAB_ACTUATOR_TORQUE||j->type==LAB_JOINT_REVOLUTE)&&(v->type!=LAB_ACTUATOR_FORCE||j->type==LAB_JOINT_PRISMATIC),v->id,"actuator effort incompatible with joint");
    }
    CHECK(p->settings_count<=1,0,"multiple simulation configurations");
    for(size_t i=0;i<p->settings_count;i++) {
        const LabSimulationSettings *v=&p->settings[i];
        CHECK(v->integration<=1&&v->substeps<=128&&isfinite(v->maximum_rotation)&&v->maximum_rotation>=0&&(v->maximum_rotation==0||v->maximum_rotation>=.001)&&v->version==1&&v->iterations>=1&&v->iterations<=256&&isfinite(v->dt)&&v->dt>=1e-6&&v->dt<=.02&&finite_values(v->gravity,3)&&isfinite(v->slop)&&v->slop>=0&&v->slop<=.01&&isfinite(v->bias)&&v->bias>=0&&v->bias<=.5&&isfinite(v->restitution_threshold)&&v->restitution_threshold>=0,v->id,"invalid solver settings");
    }
    return lab_result(LAB_OK,0,"mechanics definitions valid");
#undef CHECK
}
LabResult lab_mechanics_mutate(LabProject *p,const LabCommand *c) {
    LabId id=c->id;
    if(c->kind==LAB_SET_RIGID_BODY&&id){const LabRigidBodyDefinition *old=lab_body(p,id);if(old&&old->entity!=c->body.entity)return lab_result(LAB_CONFLICT,id,"rigid body owner is immutable");}
    if(c->kind==LAB_DELETE_JOINT||c->kind==LAB_DELETE_MECHANICS) {
#define DELETE(table) for(size_t i=0;i<p->table##_count;i++)if(p->table[i].id==id){memmove(&p->table[i],&p->table[i+1],(p->table##_count-i-1)*sizeof *p->table);p->table##_count--;return lab_result(LAB_OK,id,"mechanics record deleted");}
        if(c->kind==LAB_DELETE_JOINT) {
            DELETE(joints)
        }
        else {
            DELETE(materials) DELETE(material_pairs) DELETE(material_links) DELETE(bodies) DELETE(colliders) DELETE(joints) DELETE(actuators) DELETE(settings)
        }
        return lab_result(LAB_NOT_FOUND,id,"mechanics record not found");
#undef DELETE
    }
    if(!id&&p->next_id==UINT64_MAX)return lab_result(LAB_CONFLICT,0,"ID space exhausted");
#define SET(kind,table,field,type) case kind:{type v=c->field;if(id){for(size_t i=0;i<p->table##_count;i++)if(p->table[i].id==id){v.id=id;p->table[i]=v;return lab_result(LAB_OK,id,"mechanics record edited");}return lab_result(LAB_NOT_FOUND,id,"record not found");}v.id=p->next_id++;LabResult r=lab_append_##table(p,&v);r.id=v.id;return r;}
    switch(c->kind) {
        SET(LAB_SET_MATERIAL,materials,material,LabMaterial) SET(LAB_SET_MATERIAL_PAIR,material_pairs,pair,LabMaterialPair) SET(LAB_ASSIGN_MATERIAL,material_links,material_link,LabMaterialLink) SET(LAB_SET_RIGID_BODY,bodies,body,LabRigidBodyDefinition) SET(LAB_SET_COLLIDER,colliders,collider,LabColliderDefinition) SET(LAB_SET_JOINT,joints,joint,LabJointDefinition) SET(LAB_SET_ACTUATOR,actuators,actuator,LabActuatorDefinition) SET(LAB_CONFIGURE_SIMULATION,settings,simulation,LabSimulationSettings) default:return lab_result(LAB_INVALID,id,"unknown mechanics command");
    }
#undef SET
}
