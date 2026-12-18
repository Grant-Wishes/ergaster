#include "lab/mechanics.h"
#include <stdio.h>
#include <stdlib.h>
#include <math.h>
#include <string.h>
#define CHECK(x) do{if(!(x)){fprintf(stderr,"FAIL materials %d: %s\n",__LINE__,#x);exit(1);}}while(0)
static LabId apply(LabEditor *e,LabCommand c){LabResult r=lab_apply(e,&c);if(r.code){fprintf(stderr,"%s\n",r.message);exit(1);}return r.id;}
static double maximum_relative_error;
static void near(double a,double b){maximum_relative_error=fmax(maximum_relative_error,fabs(a-b)/fmax(1e-12,fabs(b)));CHECK(fabs(a-b)<=1e-10*fmax(1e-12,fabs(b)));}
int main(void){
 LabEditor *e=lab_editor_create(),*loaded=lab_editor_create();LabCadCache *cache=lab_cad_cache_create();CHECK(e&&loaded&&cache);
 LabId mat=apply(e,(LabCommand){.kind=LAB_SET_MATERIAL,.material={.name="Generic test solid",.version=1,.density=1000,.color={.5,.5,.5}}});
 LabId box=apply(e,(LabCommand){.kind=LAB_CREATE,.entity_type=LAB_PART,.name="Mass box",.box={{.2,.3,.4}}});
 apply(e,(LabCommand){.kind=LAB_ASSIGN_MATERIAL,.material_link={.entity=box,.material=mat}});
 LabId body=apply(e,(LabCommand){.kind=LAB_SET_RIGID_BODY,.body={.entity=box,.version=1,.motion=LAB_DYNAMIC}});
 LabMassProperties m;CHECK(!lab_mass_properties(lab_project(e),cache,lab_body(lab_project(e),body),&m).code);
 near(m.volume,.024);near(m.mass,24);near(m.inertia[0],24*(.09+.16)/12);near(m.inertia[4],24*(.04+.16)/12);near(m.inertia[8],24*(.04+.09)/12);CHECK(m.analytic);
 LabTransform t=lab_transform_identity();t.position[0]=1e6;t.scale[0]=2;apply(e,(LabCommand){.kind=LAB_SET_TRANSFORM,.id=box,.transform=t});
 CHECK(!lab_mass_properties(lab_project(e),cache,lab_body(lab_project(e),body),&m).code);near(m.mass,48);near(m.center.x,1e6);near(m.inertia[4],48*(.16+.16)/12);
 LabId part=apply(e,(LabCommand){.kind=LAB_CREATE_PART,.name="Cylinder"});
 LabId sketch=apply(e,(LabCommand){.kind=LAB_CREATE_FEATURE,.feature={.part=part,.type=LAB_FEATURE_SKETCH,.version=1,.name="Circle"}});
 apply(e,(LabCommand){.kind=LAB_ADD_ELEMENT,.element={.sketch=sketch,.type=LAB_SKETCH_CIRCLE,.fixed_mask=7,.expression={"0","0","20 mm"}}});
 LabId ext=apply(e,(LabCommand){.kind=LAB_CREATE_FEATURE,.feature={.part=part,.input=sketch,.type=LAB_FEATURE_EXTRUDE,.version=1,.name="Extrude",.expression={"100 mm"}}});
 apply(e,(LabCommand){.kind=LAB_ASSIGN_MATERIAL,.material_link={.entity=part,.material=mat}});
 LabId cb=apply(e,(LabCommand){.kind=LAB_SET_RIGID_BODY,.body={.entity=part,.version=1,.motion=LAB_DYNAMIC}});
 CHECK(!lab_mass_properties(lab_project(e),cache,lab_body(lab_project(e),cb),&m).code);near(m.mass,1000*LAB_PI*.02*.02*.1);near(m.inertia[8],m.mass*.02*.02/2);near(m.inertia[0],m.mass*(3*.02*.02+.1*.1)/12);near(m.center.z,.05);CHECK(!m.analytic&&m.tolerance==1e-10);
 LabMassProperties before=m;for(unsigned q=0;q<3;q++){const LabCadMesh *mesh;CHECK(!lab_cad_mesh(cache,ext,q,&mesh).code);CHECK(!lab_mass_properties(lab_project(e),cache,lab_body(lab_project(e),cb),&m).code);CHECK(!memcmp(&before,&m,sizeof m));}
 LabId shaft=apply(e,(LabCommand){.kind=LAB_CREATE_PART,.name="Revolved cylinder"});
 LabId ss=apply(e,(LabCommand){.kind=LAB_CREATE_FEATURE,.feature={.part=shaft,.type=LAB_FEATURE_SKETCH,.plane=LAB_XZ,.version=1,.name="Section"}});
 apply(e,(LabCommand){.kind=LAB_ADD_ELEMENT,.element={.sketch=ss,.type=LAB_SKETCH_RECTANGLE,.fixed_mask=15,.expression={"0","0","20 mm","100 mm"}}});
 apply(e,(LabCommand){.kind=LAB_CREATE_FEATURE,.feature={.part=shaft,.input=ss,.type=LAB_FEATURE_REVOLVE,.axis=LAB_AXIS_Z,.version=1,.name="Revolve",.expression={"360 deg"}}});
 apply(e,(LabCommand){.kind=LAB_ASSIGN_MATERIAL,.material_link={.entity=shaft,.material=mat}});LabId rb=apply(e,(LabCommand){.kind=LAB_SET_RIGID_BODY,.body={.entity=shaft,.version=1,.motion=LAB_DYNAMIC}});
 CHECK(!lab_mass_properties(lab_project(e),cache,lab_body(lab_project(e),rb),&m).code);near(m.mass,before.mass);near(m.inertia[0],before.inertia[0]);near(m.inertia[8],before.inertia[8]);CHECK(m.analytic);
 LabId sphere=apply(e,(LabCommand){.kind=LAB_CREATE_PART,.name="Revolved sphere"});
 LabId sp=apply(e,(LabCommand){.kind=LAB_CREATE_FEATURE,.feature={.part=sphere,.type=LAB_FEATURE_SKETCH,.plane=LAB_XZ,.version=1,.name="Semicircle"}});
 apply(e,(LabCommand){.kind=LAB_ADD_ELEMENT,.element={.sketch=sp,.type=LAB_SKETCH_ARC,.fixed_mask=31,.expression={"0","0","20 mm","-90 deg","180 deg"}}});
 apply(e,(LabCommand){.kind=LAB_ADD_ELEMENT,.element={.sketch=sp,.type=LAB_SKETCH_LINE,.fixed_mask=15,.expression={"0","20 mm","0","-20 mm"}}});
 apply(e,(LabCommand){.kind=LAB_CREATE_FEATURE,.feature={.part=sphere,.input=sp,.type=LAB_FEATURE_REVOLVE,.axis=LAB_AXIS_Z,.version=1,.name="Sphere sweep",.expression={"360 deg"}}});
 apply(e,(LabCommand){.kind=LAB_ASSIGN_MATERIAL,.material_link={.entity=sphere,.material=mat}});LabId sb=apply(e,(LabCommand){.kind=LAB_SET_RIGID_BODY,.body={.entity=sphere,.version=1,.motion=LAB_DYNAMIC}});
 CHECK(!lab_mass_properties(lab_project(e),cache,lab_body(lab_project(e),sb),&m).code);near(m.mass,1000*4*LAB_PI*.02*.02*.02/3);near(m.inertia[0],.4*m.mass*.02*.02);near(m.inertia[4],m.inertia[0]);near(m.inertia[8],m.inertia[0]);CHECK(!m.analytic);
 LabId pair=apply(e,(LabCommand){.kind=LAB_SET_MATERIAL_PAIR,.pair={.a=mat,.b=mat,.static_friction=.7,.dynamic_friction=.6,.restitution=.8}});near(lab_material_interaction(lab_project(e),mat,mat).dynamic_friction,.6);
 LabId col=apply(e,(LabCommand){.kind=LAB_SET_COLLIDER,.collider={.body=body,.type=LAB_COLLIDER_BOX,.automatic=1}});
 LabId joint=apply(e,(LabCommand){.kind=LAB_SET_JOINT,.joint={.a=body,.type=LAB_JOINT_REVOLUTE,.axis={0,1,0},.limited=1,.lower=-1,.upper=1}});
 apply(e,(LabCommand){.kind=LAB_SET_ACTUATOR,.actuator={.joint=joint,.type=LAB_ACTUATOR_TORQUE,.target=1,.maximum=2}});
 apply(e,(LabCommand){.kind=LAB_CONFIGURE_SIMULATION,.simulation=lab_simulation_preset(2)});
 CHECK(!lab_save(e,"build/materials.lab").code);CHECK(!lab_load(loaded,"build/materials.lab").code);CHECK(lab_material(lab_project(loaded),mat));CHECK(lab_collider(lab_project(loaded),col));CHECK(lab_material_pair(lab_project(loaded),pair));CHECK(lab_joint(lab_project(loaded),joint)->lower==-1);
 CHECK(lab_apply(e,&(LabCommand){.kind=LAB_DELETE_JOINT,.id=joint}).code!=LAB_OK);CHECK(lab_joint(lab_project(e),joint));
 CHECK(!lab_begin(e).code);LabMaterial changed=*lab_material(lab_project(e),mat);changed.density=2000;apply(e,(LabCommand){.kind=LAB_SET_MATERIAL,.id=mat,.material=changed});
 CHECK(lab_apply(e,&(LabCommand){.kind=LAB_SET_MATERIAL_PAIR,.id=pair,.pair={.a=mat,.b=mat,.static_friction=.1,.dynamic_friction=.2}}).code==LAB_INVALID);near(lab_material(lab_project(e),mat)->density,1000);CHECK(!lab_in_transaction(e));
 CHECK(lab_apply(e,&(LabCommand){.kind=LAB_DELETE,.id=box}).code!=LAB_OK);CHECK(lab_entity(lab_project(e),box));
 lab_cad_cache_destroy(cache);lab_editor_destroy(e);lab_editor_destroy(loaded);
 printf("mass/inertia validation maximum relative error %.9g\n",maximum_relative_error);
 puts("PASS materials: analytic box/scaled box/revolved cylinder, curved profile inertia, tessellation independence, material pairs, mechanics references, v3 round trip, transactional failure rollback");
}
