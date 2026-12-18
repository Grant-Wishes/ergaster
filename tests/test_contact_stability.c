#include "lab/simulation.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#define CHECK(x) do { if(!(x)) { fprintf(stderr,"FAIL contact stability %d: %s\n",__LINE__,#x); exit(1); } } while(0)
static LabId apply(LabEditor *e,LabCommand c) {
    LabResult r=lab_apply(e,&c); CHECK(!r.code); return r.id;
}
static LabId body(LabEditor *e,bool moving,unsigned shape) {
    LabId entity=apply(e,(LabCommand){.kind=LAB_CREATE,.entity_type=LAB_PART,.name="Contact validation",.box={{1,1,1}}});
    LabTransform t=lab_transform_identity(); t.position[2]=moving?.5:0;
    apply(e,(LabCommand){.kind=LAB_SET_TRANSFORM,.id=entity,.transform=t});
    LabId b=apply(e,(LabCommand){.kind=LAB_SET_RIGID_BODY,.body={.entity=entity,.version=1,.motion=moving?LAB_DYNAMIC:LAB_STATIC,.mass_policy=LAB_MASS_MANUAL,.mass=1,.inertia={1./6,1./6,1./6},.velocity={moving?0:10,0,moving?-.01:0},.angular_velocity={0,moving?0:1,0}}});
    apply(e,(LabCommand){.kind=LAB_SET_COLLIDER,.collider={.body=b,.type=shape,.size={shape==LAB_COLLIDER_BOX?1:.5,1,1}}});
    return b;
}
int main(void) {
    for(unsigned box=0;box<2;box++) {
        LabEditor *e=lab_editor_create(); CHECK(e);
        LabSimulationSettings cfg=lab_simulation_preset(1); if(!box)cfg.gravity[2]=0;
        apply(e,(LabCommand){.kind=LAB_CONFIGURE_SIMULATION,.simulation=cfg});
        LabId material=apply(e,(LabCommand){.kind=LAB_SET_MATERIAL,.material={.version=1,.name="Restitution threshold test",.density=1}});
        apply(e,(LabCommand){.kind=LAB_SET_MATERIAL_PAIR,.pair={.a=material,.b=material,.static_friction=.5,.dynamic_friction=.4,.restitution=1}});
        LabId ground=body(e,false,LAB_COLLIDER_PLANE),b=body(e,true,box?LAB_COLLIDER_BOX:LAB_COLLIDER_SPHERE);
        apply(e,(LabCommand){.kind=LAB_ASSIGN_MATERIAL,.material_link={.entity=lab_body(lab_project(e),ground)->entity,.material=material}});
        apply(e,(LabCommand){.kind=LAB_ASSIGN_MATERIAL,.material_link={.entity=lab_body(lab_project(e),b)->entity,.material=material}});
        LabSimulationInstance *s=NULL; CHECK(!lab_simulation_create(lab_project(e),&s).code);
        CHECK(lab_simulation_body(s,ground)->velocity.x==0);
        CHECK(lab_simulation_body(s,ground)->angular_velocity.y==0);
        double lo=INFINITY,hi=-INFINITY,speed=0,penetration=0;
        for(unsigned i=0;i<1000;i++) {
            CHECK(!lab_simulation_step(s).code);
            const LabBodyState *state=lab_simulation_body(s,b);
            if(i>=500) { lo=fmin(lo,state->position.z);hi=fmax(hi,state->position.z);speed=fmax(speed,fabs(state->velocity.z));penetration=fmax(penetration,lab_simulation_diagnostics(s)->maximum_penetration); }
        }
        CHECK(hi-lo<1e-6&&speed<1e-5&&penetration<2e-5);
        CHECK(lab_simulation_contact_at(s,0)->lifetime>100);
        printf("%s: final-half-second jitter %.9g m, peak vertical speed %.9g m/s, penetration %.9g m, energy change %.9g J\n",box?"resting box e=1 below threshold":"low-speed sphere e=1 below threshold",hi-lo,speed,penetration,lab_simulation_diagnostics(s)->energy_change);
        lab_simulation_destroy(s);lab_editor_destroy(e);
    }
    puts("PASS contact stability: low-speed restitution threshold, persistent contacts, resting jitter and energy diagnostics");
    return 0;
}
