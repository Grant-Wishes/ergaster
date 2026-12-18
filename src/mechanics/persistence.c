#include "text.h"
#include <inttypes.h>
#include <string.h>
#include <limits.h>
/* Explicit v3 fields; never raw-struct serialization. */ void lab_mechanics_write(FILE *f,const LabProject *p) {
    for(size_t i=0;i<p->materials_count;i++) {
        const LabMaterial *v=&p->materials[i];
        fputs("MATERIAL",f);
        fprintf(f," %" PRIu64 "",v->id);
        fprintf(f," %u",v->version);
        fprintf(f," %.17g",v->density);
        fprintf(f," %.17g",v->color[0]);
        fprintf(f," %.17g",v->color[1]);
        fprintf(f," %.17g",v->color[2]);
        fputc(' ',f);
        lab_write_string(f,v->name);
        fputc('\n',f);
    }
    for(size_t i=0;i<p->material_pairs_count;i++) {
        const LabMaterialPair *v=&p->material_pairs[i];
        fputs("PAIR",f);
        fprintf(f," %" PRIu64 "",v->id);
        fprintf(f," %" PRIu64 "",v->a);
        fprintf(f," %" PRIu64 "",v->b);
        fprintf(f," %.17g",v->static_friction);
        fprintf(f," %.17g",v->dynamic_friction);
        fprintf(f," %.17g",v->restitution);
        fputc('\n',f);
    }
    for(size_t i=0;i<p->material_links_count;i++) {
        const LabMaterialLink *v=&p->material_links[i];
        fputs("MATERIAL_LINK",f);
        fprintf(f," %" PRIu64 "",v->id);
        fprintf(f," %" PRIu64 "",v->entity);
        fprintf(f," %" PRIu64 "",v->material);
        fputc('\n',f);
    }
    for(size_t i=0;i<p->bodies_count;i++) {
        const LabRigidBodyDefinition *v=&p->bodies[i];
        fputs("BODY",f);
        fprintf(f," %" PRIu64 "",v->id);
        fprintf(f," %" PRIu64 "",v->entity);
        fprintf(f," %u",v->version);
        fprintf(f," %u",v->motion);
        fprintf(f," %u",v->mass_policy);
        fprintf(f," %.17g",v->mass);
        fprintf(f," %.17g",v->center[0]);
        fprintf(f," %.17g",v->center[1]);
        fprintf(f," %.17g",v->center[2]);
        fprintf(f," %.17g",v->inertia[0]);
        fprintf(f," %.17g",v->inertia[1]);
        fprintf(f," %.17g",v->inertia[2]);
        fprintf(f," %.17g",v->inertia[3]);
        fprintf(f," %.17g",v->inertia[4]);
        fprintf(f," %.17g",v->inertia[5]);
        fprintf(f," %.17g",v->velocity[0]);
        fprintf(f," %.17g",v->velocity[1]);
        fprintf(f," %.17g",v->velocity[2]);
        fprintf(f," %.17g",v->angular_velocity[0]);
        fprintf(f," %.17g",v->angular_velocity[1]);
        fprintf(f," %.17g",v->angular_velocity[2]);
        fprintf(f," %.17g",v->linear_damping);
        fprintf(f," %.17g",v->angular_damping);
        fputc('\n',f);
    }
    for(size_t i=0;i<p->colliders_count;i++) {
        const LabColliderDefinition *v=&p->colliders[i];
        fputs("COLLIDER",f);
        fprintf(f," %" PRIu64 "",v->id);
        fprintf(f," %" PRIu64 "",v->body);
        fprintf(f," %u",v->type);
        fprintf(f," %u",v->automatic);
        fprintf(f," %.17g",v->center[0]);
        fprintf(f," %.17g",v->center[1]);
        fprintf(f," %.17g",v->center[2]);
        fprintf(f," %.17g",v->size[0]);
        fprintf(f," %.17g",v->size[1]);
        fprintf(f," %.17g",v->size[2]);
        fputc('\n',f);
    }
    for(size_t i=0;i<p->joints_count;i++) {
        const LabJointDefinition *v=&p->joints[i];
        fputs("JOINT",f);
        fprintf(f," %" PRIu64 "",v->id);
        fprintf(f," %" PRIu64 "",v->a);
        fprintf(f," %" PRIu64 "",v->b);
        fprintf(f," %" PRIu64 "",v->reference_a);
        fprintf(f," %" PRIu64 "",v->reference_b);
        fprintf(f," %u",v->type);
        fprintf(f," %u",v->limited);
        fprintf(f," %.17g",v->anchor_a[0]);
        fprintf(f," %.17g",v->anchor_a[1]);
        fprintf(f," %.17g",v->anchor_a[2]);
        fprintf(f," %.17g",v->anchor_b[0]);
        fprintf(f," %.17g",v->anchor_b[1]);
        fprintf(f," %.17g",v->anchor_b[2]);
        fprintf(f," %.17g",v->axis[0]);
        fprintf(f," %.17g",v->axis[1]);
        fprintf(f," %.17g",v->axis[2]);
        fprintf(f," %.17g",v->lower);
        fprintf(f," %.17g",v->upper);
        fprintf(f," %.17g",v->distance);
        fprintf(f," %.17g",v->damping);
        fputc('\n',f);
    }
    for(size_t i=0;i<p->actuators_count;i++) {
        const LabActuatorDefinition *v=&p->actuators[i];
        fputs("ACTUATOR",f);
        fprintf(f," %" PRIu64 "",v->id);
        fprintf(f," %" PRIu64 "",v->joint);
        fprintf(f," %u",v->type);
        fprintf(f," %.17g",v->target);
        fprintf(f," %.17g",v->maximum);
        fprintf(f," %.17g",v->gain);
        fputc('\n',f);
    }
    for(size_t i=0;i<p->settings_count;i++) {
        const LabSimulationSettings *v=&p->settings[i];
        fputs("SIMULATION",f);
        fprintf(f," %" PRIu64 "",v->id);
        fprintf(f," %u",v->version);
        fprintf(f," %u",v->iterations);
        fprintf(f," %.17g",v->dt);
        fprintf(f," %.17g",v->gravity[0]);
        fprintf(f," %.17g",v->gravity[1]);
        fprintf(f," %.17g",v->gravity[2]);
        fprintf(f," %.17g",v->slop);
        fprintf(f," %.17g",v->bias);
        fprintf(f," %.17g",v->restitution_threshold);
        fprintf(f," %u %u %.17g",v->integration,v->substeps,v->maximum_rotation);
        fputc('\n',f);
    }
}
LabResult lab_mechanics_read(LabProject *p,const LabTokens *t) {
    if(!strcmp(t->token[0],"MATERIAL")&&t->count==8) {
        LabMaterial v= {
            0
        };
        if(!lab_parse_id(t->token[1],&v.id))goto bad;
        {
            LabId q;
            if(!lab_parse_id(t->token[2],&q)||q>UINT_MAX)goto bad;
            v.version=(unsigned)q;
        }
        if(!lab_parse_double(t->token[3],&v.density))goto bad;
        if(!lab_parse_double(t->token[4],&v.color[0]))goto bad;
        if(!lab_parse_double(t->token[5],&v.color[1]))goto bad;
        if(!lab_parse_double(t->token[6],&v.color[2]))goto bad;
        if(strlen(t->token[7])>=sizeof v.name)goto bad;
        strcpy(v.name,t->token[7]);
        if(p->materials_count&&v.id<=p->materials[p->materials_count-1].id)goto bad;
        return lab_append_materials(p,&v);
    }
    if(!strcmp(t->token[0],"PAIR")&&t->count==7) {
        LabMaterialPair v= {
            0
        };
        if(!lab_parse_id(t->token[1],&v.id))goto bad;
        if(!lab_parse_id(t->token[2],&v.a))goto bad;
        if(!lab_parse_id(t->token[3],&v.b))goto bad;
        if(!lab_parse_double(t->token[4],&v.static_friction))goto bad;
        if(!lab_parse_double(t->token[5],&v.dynamic_friction))goto bad;
        if(!lab_parse_double(t->token[6],&v.restitution))goto bad;
        if(p->material_pairs_count&&v.id<=p->material_pairs[p->material_pairs_count-1].id)goto bad;
        return lab_append_material_pairs(p,&v);
    }
    if(!strcmp(t->token[0],"MATERIAL_LINK")&&t->count==4) {
        LabMaterialLink v= {
            0
        };
        if(!lab_parse_id(t->token[1],&v.id))goto bad;
        if(!lab_parse_id(t->token[2],&v.entity))goto bad;
        if(!lab_parse_id(t->token[3],&v.material))goto bad;
        if(p->material_links_count&&v.id<=p->material_links[p->material_links_count-1].id)goto bad;
        return lab_append_material_links(p,&v);
    }
    if(!strcmp(t->token[0],"BODY")&&t->count==24) {
        LabRigidBodyDefinition v= {
            0
        };
        if(!lab_parse_id(t->token[1],&v.id))goto bad;
        if(!lab_parse_id(t->token[2],&v.entity))goto bad;
        {
            LabId q;
            if(!lab_parse_id(t->token[3],&q)||q>UINT_MAX)goto bad;
            v.version=(unsigned)q;
        }
        {
            LabId q;
            if(!lab_parse_id(t->token[4],&q)||q>UINT_MAX)goto bad;
            v.motion=(unsigned)q;
        }
        {
            LabId q;
            if(!lab_parse_id(t->token[5],&q)||q>UINT_MAX)goto bad;
            v.mass_policy=(unsigned)q;
        }
        if(!lab_parse_double(t->token[6],&v.mass))goto bad;
        if(!lab_parse_double(t->token[7],&v.center[0]))goto bad;
        if(!lab_parse_double(t->token[8],&v.center[1]))goto bad;
        if(!lab_parse_double(t->token[9],&v.center[2]))goto bad;
        if(!lab_parse_double(t->token[10],&v.inertia[0]))goto bad;
        if(!lab_parse_double(t->token[11],&v.inertia[1]))goto bad;
        if(!lab_parse_double(t->token[12],&v.inertia[2]))goto bad;
        if(!lab_parse_double(t->token[13],&v.inertia[3]))goto bad;
        if(!lab_parse_double(t->token[14],&v.inertia[4]))goto bad;
        if(!lab_parse_double(t->token[15],&v.inertia[5]))goto bad;
        if(!lab_parse_double(t->token[16],&v.velocity[0]))goto bad;
        if(!lab_parse_double(t->token[17],&v.velocity[1]))goto bad;
        if(!lab_parse_double(t->token[18],&v.velocity[2]))goto bad;
        if(!lab_parse_double(t->token[19],&v.angular_velocity[0]))goto bad;
        if(!lab_parse_double(t->token[20],&v.angular_velocity[1]))goto bad;
        if(!lab_parse_double(t->token[21],&v.angular_velocity[2]))goto bad;
        if(!lab_parse_double(t->token[22],&v.linear_damping))goto bad;
        if(!lab_parse_double(t->token[23],&v.angular_damping))goto bad;
        if(p->bodies_count&&v.id<=p->bodies[p->bodies_count-1].id)goto bad;
        return lab_append_bodies(p,&v);
    }
    if(!strcmp(t->token[0],"COLLIDER")&&t->count==11) {
        LabColliderDefinition v= {
            0
        };
        if(!lab_parse_id(t->token[1],&v.id))goto bad;
        if(!lab_parse_id(t->token[2],&v.body))goto bad;
        {
            LabId q;
            if(!lab_parse_id(t->token[3],&q)||q>UINT_MAX)goto bad;
            v.type=(unsigned)q;
        }
        {
            LabId q;
            if(!lab_parse_id(t->token[4],&q)||q>UINT_MAX)goto bad;
            v.automatic=(unsigned)q;
        }
        if(!lab_parse_double(t->token[5],&v.center[0]))goto bad;
        if(!lab_parse_double(t->token[6],&v.center[1]))goto bad;
        if(!lab_parse_double(t->token[7],&v.center[2]))goto bad;
        if(!lab_parse_double(t->token[8],&v.size[0]))goto bad;
        if(!lab_parse_double(t->token[9],&v.size[1]))goto bad;
        if(!lab_parse_double(t->token[10],&v.size[2]))goto bad;
        if(p->colliders_count&&v.id<=p->colliders[p->colliders_count-1].id)goto bad;
        return lab_append_colliders(p,&v);
    }
    if(!strcmp(t->token[0],"JOINT")&&t->count==21) {
        LabJointDefinition v= {
            0
        };
        if(!lab_parse_id(t->token[1],&v.id))goto bad;
        if(!lab_parse_id(t->token[2],&v.a))goto bad;
        if(!lab_parse_id(t->token[3],&v.b))goto bad;
        if(!lab_parse_id(t->token[4],&v.reference_a))goto bad;
        if(!lab_parse_id(t->token[5],&v.reference_b))goto bad;
        {
            LabId q;
            if(!lab_parse_id(t->token[6],&q)||q>UINT_MAX)goto bad;
            v.type=(unsigned)q;
        }
        {
            LabId q;
            if(!lab_parse_id(t->token[7],&q)||q>UINT_MAX)goto bad;
            v.limited=(unsigned)q;
        }
        if(!lab_parse_double(t->token[8],&v.anchor_a[0]))goto bad;
        if(!lab_parse_double(t->token[9],&v.anchor_a[1]))goto bad;
        if(!lab_parse_double(t->token[10],&v.anchor_a[2]))goto bad;
        if(!lab_parse_double(t->token[11],&v.anchor_b[0]))goto bad;
        if(!lab_parse_double(t->token[12],&v.anchor_b[1]))goto bad;
        if(!lab_parse_double(t->token[13],&v.anchor_b[2]))goto bad;
        if(!lab_parse_double(t->token[14],&v.axis[0]))goto bad;
        if(!lab_parse_double(t->token[15],&v.axis[1]))goto bad;
        if(!lab_parse_double(t->token[16],&v.axis[2]))goto bad;
        if(!lab_parse_double(t->token[17],&v.lower))goto bad;
        if(!lab_parse_double(t->token[18],&v.upper))goto bad;
        if(!lab_parse_double(t->token[19],&v.distance))goto bad;
        if(!lab_parse_double(t->token[20],&v.damping))goto bad;
        if(p->joints_count&&v.id<=p->joints[p->joints_count-1].id)goto bad;
        return lab_append_joints(p,&v);
    }
    if(!strcmp(t->token[0],"ACTUATOR")&&t->count==7) {
        LabActuatorDefinition v= {
            0
        };
        if(!lab_parse_id(t->token[1],&v.id))goto bad;
        if(!lab_parse_id(t->token[2],&v.joint))goto bad;
        {
            LabId q;
            if(!lab_parse_id(t->token[3],&q)||q>UINT_MAX)goto bad;
            v.type=(unsigned)q;
        }
        if(!lab_parse_double(t->token[4],&v.target))goto bad;
        if(!lab_parse_double(t->token[5],&v.maximum))goto bad;
        if(!lab_parse_double(t->token[6],&v.gain))goto bad;
        if(p->actuators_count&&v.id<=p->actuators[p->actuators_count-1].id)goto bad;
        return lab_append_actuators(p,&v);
    }
    if(!strcmp(t->token[0],"SIMULATION")&&t->count==14) {
        LabSimulationSettings v= {
            0
        };
        if(!lab_parse_id(t->token[1],&v.id))goto bad;
        {
            LabId q;
            if(!lab_parse_id(t->token[2],&q)||q>UINT_MAX)goto bad;
            v.version=(unsigned)q;
        }
        {
            LabId q;
            if(!lab_parse_id(t->token[3],&q)||q>UINT_MAX)goto bad;
            v.iterations=(unsigned)q;
        }
        if(!lab_parse_double(t->token[4],&v.dt))goto bad;
        if(!lab_parse_double(t->token[5],&v.gravity[0]))goto bad;
        if(!lab_parse_double(t->token[6],&v.gravity[1]))goto bad;
        if(!lab_parse_double(t->token[7],&v.gravity[2]))goto bad;
        if(!lab_parse_double(t->token[8],&v.slop))goto bad;
        if(!lab_parse_double(t->token[9],&v.bias))goto bad;
        if(!lab_parse_double(t->token[10],&v.restitution_threshold))goto bad;
        {LabId a,b;if(!lab_parse_id(t->token[11],&a)||a>UINT_MAX||!lab_parse_id(t->token[12],&b)||b>UINT_MAX||!lab_parse_double(t->token[13],&v.maximum_rotation))goto bad;v.integration=(unsigned)a;v.substeps=(unsigned)b;}
        if(p->settings_count&&v.id<=p->settings[p->settings_count-1].id)goto bad;
        return lab_append_settings(p,&v);
    }
    bad:return lab_result(LAB_MALFORMED,0,"invalid mechanics record");
}
