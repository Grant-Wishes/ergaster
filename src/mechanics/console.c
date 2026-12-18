#include "text.h"
#include "lab/experiment.h"
#include <inttypes.h>
#include <string.h>
#include <math.h>
#include <dirent.h>
#include <stdarg.h>
static bool append(char *out,size_t cap,const char *fmt,...) {
    size_t used=strlen(out);
    if(used>=cap)return false;
    va_list ap;
    va_start(ap,fmt);
    int n=vsnprintf(out+used,cap-used,fmt,ap);
    va_end(ap);
    return n>=0&&(size_t)n<cap-used;
}
LabResult lab_mechanics_console(LabEditor *e,const LabTokens *t,char *out,size_t cap) {
    const LabProject *p=lab_project(e);
    LabCommand c= {
        0
    };
    LabId id=0;
    double v[12]= {
        0
    };
#define MATCH(s,n) (!strcmp(t->token[0],s)&&t->count==n)
#define ID(k,dst) do{if(!lab_parse_id(t->token[k],&(dst)))goto bad;}while(0)
#define NUM(k,dst) do{if(!lab_parse_double(t->token[k],&(dst)))goto bad;}while(0)
    if(MATCH("mech.help",1)) {
        snprintf(out,cap,"material.create NAME DENSITY | material.edit ID DENSITY | material.assign ENTITY MATERIAL\nmaterial.pair A B STATIC DYNAMIC RESTITUTION\nbody.add ENTITY static|dynamic|kinematic | body.manual BODY MASS IXX IYY IZZ\nbody.velocity BODY VX VY VZ WX WY WZ\ncollider.set BODY plane|sphere|box|capsule|cylinder auto|manual [X Y Z]\njoint.add fixed|revolute|prismatic|distance|spherical BODY_A BODY_B AX AY AZ\njoint.anchor ID AX AY AZ BX BY BZ | joint.reference ID REF_A REF_B\njoint.limits ID LOWER UPPER | joint.distance ID LENGTH | joint.delete ID\nactuator.add JOINT torque|force|velocity|servo TARGET MAX GAIN | actuator.target ID VALUE\nsim.preset interactive|accurate|validation|fidelity | sim.configure DT ITERATIONS GX GY GZ\nmech.inspect | mech.mass BODY | mech.delete ID\nexperiment.run DIRECTORY SECONDS [SAMPLE_STRIDE] | experiment.list DIRECTORY\nexperiment.status RUN | experiment.compare RUN_A RUN_B CHANNEL | experiment.csv RUN FILE\n");
        return lab_result(LAB_OK,0,"mechanics protocol v1");
    }
    if(MATCH("material.create",3)) {
        c.kind=LAB_SET_MATERIAL;
        c.material.version=1;
        if(strlen(t->token[1])>=sizeof c.material.name)goto bad;
        strcpy(c.material.name,t->token[1]);
        NUM(2,c.material.density);
        for(int k=0;k<3;k++)c.material.color[k]=.6;
        return lab_apply(e,&c);
    }
    if(MATCH("material.edit",3)) {
        ID(1,c.id);
        const LabMaterial *m=lab_material(p,c.id);
        if(!m)goto missing;
        c.kind=LAB_SET_MATERIAL;
        c.material=*m;
        NUM(2,c.material.density);
        return lab_apply(e,&c);
    }
    if(MATCH("material.assign",3)) {
        c.kind=LAB_ASSIGN_MATERIAL;
        ID(1,c.material_link.entity);
        ID(2,c.material_link.material);
        for(size_t i=0;i<lab_material_link_count(p);i++) {
            const LabMaterialLink *l=lab_material_link_at(p,i);
            if(l->entity==c.material_link.entity)c.id=l->id;
        }
        return lab_apply(e,&c);
    }
    if(MATCH("material.pair",6)) {
        c.kind=LAB_SET_MATERIAL_PAIR;
        ID(1,c.pair.a);
        ID(2,c.pair.b);
        NUM(3,c.pair.static_friction);
        NUM(4,c.pair.dynamic_friction);
        NUM(5,c.pair.restitution);
        LabMaterialPair old=lab_material_interaction(p,c.pair.a,c.pair.b);
        c.id=old.id;
        return lab_apply(e,&c);
    }
    if(MATCH("body.add",3)) {
        c.kind=LAB_SET_RIGID_BODY;
        c.body.version=1;
        ID(1,c.body.entity);
        if(!strcmp(t->token[2],"dynamic"))c.body.motion=LAB_DYNAMIC;
        else if(!strcmp(t->token[2],"kinematic"))c.body.motion=LAB_KINEMATIC;
        else if(strcmp(t->token[2],"static"))goto bad;
        for(size_t i=0;i<lab_body_count(p);i++)if(lab_body_at(p,i)->entity==c.body.entity) {
            c.id=lab_body_at(p,i)->id;
            break;
        }
        return lab_apply(e,&c);
    }
    if(MATCH("body.manual",6)||MATCH("body.velocity",8)) {
        ID(1,c.id);
        const LabRigidBodyDefinition *b=lab_body(p,c.id);
        if(!b)goto missing;
        c.kind=LAB_SET_RIGID_BODY;
        c.body=*b;
        if(t->count==6) {
            c.body.mass_policy=LAB_MASS_MANUAL;
            NUM(2,c.body.mass);
            for(int k=0;k<3;k++)NUM(3+k,c.body.inertia[k]);
        }
        else for(int k=0;k<3;k++) {
            NUM(2+k,c.body.velocity[k]);
            NUM(5+k,c.body.angular_velocity[k]);
        }
        return lab_apply(e,&c);
    }
    if(!strcmp(t->token[0],"collider.set")&&(t->count==4||t->count==7)) {
        c.kind=LAB_SET_COLLIDER;
        ID(1,c.collider.body);
        const char *names[]= {
            "plane","sphere","box","capsule","cylinder"
        };
        unsigned type=0;
        while(type<5&&strcmp(t->token[2],names[type]))type++;
        if(type==5)goto bad;
        c.collider.type=type;
        c.collider.automatic=!strcmp(t->token[3],"auto");
        if(!c.collider.automatic&&strcmp(t->token[3],"manual"))goto bad;
        if(t->count==7)for(int k=0;k<3;k++)NUM(4+k,c.collider.size[k]);
        else if(!c.collider.automatic&&type!=LAB_COLLIDER_PLANE)goto bad;
        for(size_t i=0;i<lab_collider_count(p);i++)if(lab_collider_at(p,i)->body==c.collider.body)c.id=lab_collider_at(p,i)->id;
        return lab_apply(e,&c);
    }
    if(MATCH("joint.add",7)) {
        c.kind=LAB_SET_JOINT;
        const char *names[]= {
            "fixed","revolute","prismatic","distance","spherical"
        };
        unsigned type=0;
        while(type<5&&strcmp(names[type],t->token[1]))type++;
        if(type==5)goto bad;
        c.joint.type=type;
        ID(2,c.joint.a);
        ID(3,c.joint.b);
        for(int k=0;k<3;k++)NUM(4+k,c.joint.axis[k]);
        return lab_apply(e,&c);
    }
    if(MATCH("joint.anchor",8)||MATCH("joint.limits",4)||MATCH("joint.distance",3)||MATCH("joint.reference",4)) {
        ID(1,c.id);
        const LabJointDefinition *j=lab_joint(p,c.id);
        if(!j)goto missing;
        c.kind=LAB_SET_JOINT;
        c.joint=*j;
        if(!strcmp(t->token[0],"joint.anchor"))for(int k=0;k<3;k++) {
            NUM(2+k,c.joint.anchor_a[k]);
            NUM(5+k,c.joint.anchor_b[k]);
        }
        else if(!strcmp(t->token[0],"joint.limits")) {
            c.joint.limited=1;
            NUM(2,c.joint.lower);
            NUM(3,c.joint.upper);
        }
        else if(!strcmp(t->token[0],"joint.reference")) {
            ID(2,c.joint.reference_a);
            ID(3,c.joint.reference_b);
        }
        else NUM(2,c.joint.distance);
        return lab_apply(e,&c);
    }
    if(MATCH("joint.delete",2)||MATCH("mech.delete",2)) {
        ID(1,c.id);
        c.kind=LAB_DELETE_MECHANICS;
        return lab_apply(e,&c);
    }
    if(MATCH("actuator.add",6)) {
        c.kind=LAB_SET_ACTUATOR;
        ID(1,c.actuator.joint);
        const char *names[]= {
            "torque","force","velocity","servo"
        };
        unsigned type=0;
        while(type<4&&strcmp(names[type],t->token[2]))type++;
        if(type==4)goto bad;
        c.actuator.type=type;
        NUM(3,c.actuator.target);
        NUM(4,c.actuator.maximum);
        NUM(5,c.actuator.gain);
        return lab_apply(e,&c);
    }
    if(MATCH("actuator.target",3)) {
        ID(1,c.id);
        const LabActuatorDefinition *a=lab_actuator(p,c.id);
        if(!a)goto missing;
        c.kind=LAB_SET_ACTUATOR;
        c.actuator=*a;
        NUM(2,c.actuator.target);
        return lab_apply(e,&c);
    }
    if(MATCH("sim.preset",2)||MATCH("sim.configure",6)) {
        c.kind=LAB_CONFIGURE_SIMULATION;
        if(lab_settings_count(p))c.id=lab_settings_at(p,0)->id;
        c.simulation=lab_simulation_preset(1);
        if(t->count==2) {
            unsigned preset=!strcmp(t->token[1],"interactive")?0:!strcmp(t->token[1],"accurate")?1:!strcmp(t->token[1],"validation")?2:!strcmp(t->token[1],"fidelity")?3:4;
            if(preset==4)goto bad;
            c.simulation=lab_simulation_preset(preset);
        }
        else {
            NUM(1,c.simulation.dt);
            ID(2,id);
            if(id>256)goto bad;
            c.simulation.iterations=(unsigned)id;
            for(int k=0;k<3;k++)NUM(3+k,c.simulation.gravity[k]);
        }
        return lab_apply(e,&c);
    }
    if(MATCH("mech.mass",2)) {
        ID(1,id);
        const LabRigidBodyDefinition *b=lab_body(p,id);
        if(!b)goto missing;
        LabCadCache *cache=lab_cad_cache_create();
        if(!cache)return lab_result(LAB_OOM,0,"cache allocation failed");
        LabMassProperties m;
        LabResult r=lab_mass_properties(p,cache,b,&m);
        lab_cad_cache_destroy(cache);
        if(!r.code)snprintf(out,cap,"body=%" PRIu64 " volume=%.17g m3 mass=%.17g kg COM=%.17g %.17g %.17g m\ninertia=%.17g %.17g %.17g %.17g %.17g %.17g kg*m2\nmethod=%s tolerance=%.3g",id,m.volume,m.mass,m.center.x,m.center.y,m.center.z,m.inertia[0],m.inertia[4],m.inertia[8],m.inertia[1],m.inertia[2],m.inertia[5],m.analytic?"analytic":"profile quadrature",m.tolerance);
        return r;
    }
    if(MATCH("mech.inspect",1)) {
        for(size_t i=0;i<lab_material_count(p);i++) {
            const LabMaterial *m=lab_material_at(p,i);
            if(!append(out,cap,"Material %" PRIu64 " %s density=%.9g kg/m3\n",m->id,m->name,m->density))goto full;
        }
        for(size_t i=0;i<lab_body_count(p);i++) {
            const LabRigidBodyDefinition *b=lab_body_at(p,i);
            if(!append(out,cap,"Body %" PRIu64 " entity=%" PRIu64 " motion=%u mass_policy=%u\n",b->id,b->entity,b->motion,b->mass_policy))goto full;
        }
        for(size_t i=0;i<lab_joint_count(p);i++) {
            const LabJointDefinition *j=lab_joint_at(p,i);
            if(!append(out,cap,"Joint %" PRIu64 " type=%u bodies=%" PRIu64 ",%" PRIu64 "\n",j->id,j->type,j->a,j->b))goto full;
        }
        return lab_result(LAB_OK,0,"mechanics inspected");
    }
    if(!strcmp(t->token[0],"experiment.run")&&(t->count==3||t->count==4)) {
        if(lab_in_transaction(e))return lab_result(LAB_CONFLICT,0,"commit edits before experiment");
        NUM(2,v[0]);
        if(v[0]<=0||v[0]>3600)goto bad;
        id=10;
        if(t->count==4)ID(3,id);
        if(!id||id>100000)goto bad;
        LabExperiment *run=NULL;
        LabResult r=lab_experiment_create(p,(unsigned)id,&run);
        if(r.code)return r;
        double dt=lab_simulation_settings(lab_experiment_runtime(run))->dt;
        uint64_t count=(uint64_t)ceil(v[0]/dt);
        for(uint64_t i=0;i<count;i++) {
            r=lab_experiment_step(run);
            if(r.code)break;
        }
        if(!r.code)r=lab_experiment_finish(run);
        if(!r.code)r=lab_experiment_store(run,t->token[1]);
        if(!r.code)snprintf(out,cap,"Experiment %" PRIu64 " steps=%" PRIu64 " samples=%zu channels=%zu immutable\n",lab_experiment_id(run),count,lab_experiment_samples(run),lab_experiment_channels(run));
        lab_experiment_destroy(run);
        return r;
    }
    if(MATCH("experiment.list",2)) {
        char path[1024];
        if(snprintf(path,sizeof path,"%s/runs",t->token[1])>=(int)sizeof path)goto bad;
        DIR *dir=opendir(path);
        if(!dir)return lab_result(LAB_IO,0,"cannot open experiment catalog");
        struct dirent *ent;
        while((ent=readdir(dir)))if(ent->d_name[0]!='.') {
            if(!append(out,cap,"%s/%s\n",path,ent->d_name)) {
                closedir(dir);
                goto full;
            }
        }
        closedir(dir);
        return lab_result(LAB_OK,0,"experiment catalog listed");
    }
    if(MATCH("experiment.status",2)||MATCH("experiment.csv",3)||MATCH("experiment.compare",4)) {
        LabExperiment *a=NULL,*b=NULL;
        LabResult r=lab_experiment_load(t->token[1],&a);
        if(r.code)return r;
        if(t->count==2) {
            for(size_t i=0;i<lab_experiment_channels(a);i++) {
                LabChannelStatistics stats;
                lab_experiment_statistics(a,i,&stats);
                const LabMeasurementChannel *ch=lab_experiment_channel(a,i);
                if(!append(out,cap,"%zu %" PRIu64 " %s [%s] min=%.9g max=%.9g final=%.9g rms=%.9g\n",i,ch->source,ch->name,ch->unit,stats.minimum,stats.maximum,stats.final,stats.rms)) {
                    r=lab_result(LAB_CONFLICT,0,"response buffer full");
                    break;
                }
            }
        }
        else if(t->count==3)r=lab_experiment_csv(a,t->token[2]);
        else {
            if(!lab_parse_id(t->token[3],&id)) {
                lab_experiment_destroy(a);
                goto bad;
            }
            r=lab_experiment_load(t->token[2],&b);
            if(!r.code) {
                LabExperimentComparison comparison;
                r=lab_experiment_compare(a,b,(size_t)id,(size_t)id,&comparison);
                if(!r.code)snprintf(out,cap,"final A=%.9g B=%.9g difference=%.9g percent=%s%.9g RMS difference=%.9g",comparison.a.final,comparison.b.final,comparison.final_difference,comparison.percent_defined?"":"undefined ",comparison.final_percent,comparison.rms_difference);
            }
        }
        lab_experiment_destroy(a);
        lab_experiment_destroy(b);
        return r;
    }
    bad:return lab_result(LAB_INVALID,0,"invalid mechanics command; use mech.help");
    missing:return lab_result(LAB_NOT_FOUND,c.id?c.id:id,"mechanics reference not found");
    full:return lab_result(LAB_CONFLICT,0,"response buffer too small");
#undef MATCH
#undef ID
#undef NUM
}
