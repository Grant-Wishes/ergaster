#include "lab/thermal.h"
#include "lab/cad.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#define CHECK(x) do{if(!(x)){fprintf(stderr,"thermal:%d %s\n",__LINE__,#x);exit(1);}}while(0)
static LabId apply(LabEditor *e,LabCommand c){LabResult r=lab_apply(e,&c);if(r.code)fprintf(stderr,"%s\n",r.message);CHECK(!r.code);return r.id;}
static LabId node(LabEditor *e,double capacity,double temperature){return apply(e,(LabCommand){.kind=LAB_SET_THERMAL_NODE,.thermal_node={.version=1,.name="Lump μ",.capacity=capacity,.initial_temperature=temperature,.maximum_temperature=400}});}
static void source(LabEditor *e,LabId n,double watts){apply(e,(LabCommand){.kind=LAB_SET_THERMAL_BOUNDARY,.thermal_boundary={.node=n,.type=LAB_THERMAL_HEAT,.power=watts}});}
static void ambient(LabEditor *e,LabId n,double conductance,double temperature){apply(e,(LabCommand){.kind=LAB_SET_THERMAL_BOUNDARY,.thermal_boundary={.node=n,.type=LAB_THERMAL_CONVECTION,.temperature=temperature,.coefficient=conductance,.area=1}});}
static LabThermalRuntime *create(LabEditor *e){LabThermalRuntime *t=NULL;LabResult r=lab_thermal_create(lab_project(e),&t);if(r.code)fprintf(stderr,"%s\n",r.message);CHECK(!r.code&&t);return t;}
static void steps(LabThermalRuntime *t,unsigned n,double dt){for(unsigned i=0;i<n;i++)CHECK(!lab_thermal_step(t,dt,NULL,0).code);}
static void analytic(void){
 LabEditor *e=lab_editor_create();CHECK(e);LabId a=node(e,10,300);source(e,a,5);LabThermalRuntime *t=create(e);steps(t,1000,.01);double error=fabs(lab_thermal_state(t,a)->temperature-305);CHECK(error<1e-8);CHECK(fabs(lab_thermal_diagnostics(t)->energy_residual)<1e-7);printf("constant heat ramp error %.9g K\n",error);
 double saved=lab_thermal_state(t,a)->temperature;CHECK(lab_thermal_step(t,NAN,NULL,0).code);CHECK(lab_thermal_state(t,a)->temperature==saved);CHECK(lab_thermal_steady(t,NULL,0).code==LAB_EVALUATION);CHECK(lab_thermal_state(t,a)->temperature==saved);CHECK(!lab_thermal_reset(t).code);steps(t,1000,.01);CHECK(lab_thermal_state(t,a)->temperature==saved);lab_thermal_destroy(t);lab_editor_destroy(e);
 e=lab_editor_create();a=node(e,10,350);ambient(e,a,2,300);t=create(e);steps(t,1000,.001);double exact=300+50*exp(-.2);error=fabs(lab_thermal_state(t,a)->temperature-exact);CHECK(error<.001);CHECK(fabs(lab_thermal_diagnostics(t)->energy_residual)<1e-7);printf("ambient exponential error %.9g K\n",error);lab_thermal_destroy(t);lab_editor_destroy(e);
 e=lab_editor_create();a=node(e,10,350);LabId b=node(e,20,300);LabId link=apply(e,(LabCommand){.kind=LAB_SET_THERMAL_CONNECTION,.thermal_connection={.a=a,.b=b,.conductance=2}});t=create(e);steps(t,1000,.001);double mean=(10*350+20*300)/30.0;exact=mean+(350-mean)*exp(-.3);error=fabs(lab_thermal_state(t,a)->temperature-exact);CHECK(error<.0012);CHECK(fabs(lab_thermal_diagnostics(t)->stored_energy)<1e-7);CHECK(lab_thermal_connection_flow(t,link)>0);printf("two-node conduction error %.9g K\n",error);lab_thermal_destroy(t);lab_editor_destroy(e);
 e=lab_editor_create();a=node(e,10,300);source(e,a,20);ambient(e,a,2,300);t=create(e);CHECK(!lab_thermal_steady(t,NULL,0).code);error=fabs(lab_thermal_state(t,a)->temperature-310);CHECK(error<1e-10);printf("steady thermal error %.9g K\n",error);lab_thermal_destroy(t);lab_editor_destroy(e);
}
static void contact_and_boundaries(void){
 LabEditor *e=lab_editor_create();LabId a=node(e,10,300),b=node(e,20,330);apply(e,(LabCommand){.kind=LAB_SET_THERMAL_CONNECTION,.thermal_connection={.a=a,.b=b,.type=LAB_THERMAL_IDEAL}});source(e,a,30);LabThermalRuntime *t=create(e);CHECK(lab_thermal_state(t,a)->temperature==320&&lab_thermal_state(t,b)->temperature==320);steps(t,100,.1);CHECK(fabs(lab_thermal_state(t,a)->temperature-330)<1e-9);CHECK(lab_thermal_state(t,b)->temperature==lab_thermal_state(t,a)->temperature);lab_thermal_destroy(t);
 apply(e,(LabCommand){.kind=LAB_SET_THERMAL_BOUNDARY,.thermal_boundary={.node=a,.type=LAB_THERMAL_FIXED,.temperature=305}});t=create(e);steps(t,10,.1);CHECK(lab_thermal_state(t,b)->temperature==305);CHECK(fabs(lab_thermal_diagnostics(t)->environment_energy-30)<1e-10);CHECK(fabs(lab_thermal_diagnostics(t)->energy_residual)<1e-10);lab_thermal_destroy(t);
 apply(e,(LabCommand){.kind=LAB_SET_THERMAL_BOUNDARY,.thermal_boundary={.node=b,.type=LAB_THERMAL_FIXED,.temperature=310}});CHECK(lab_thermal_create(lab_project(e),&t).code==LAB_CONFLICT&&!t);lab_editor_destroy(e);
 e=lab_editor_create();a=node(e,1,300);b=node(e,1,350);apply(e,(LabCommand){.kind=LAB_SET_THERMAL_CONNECTION,.thermal_connection={.a=a,.b=b,.type=LAB_THERMAL_INSULATED}});t=create(e);steps(t,10,1);CHECK(lab_thermal_state(t,a)->temperature==300);CHECK(lab_thermal_steady(t,NULL,0).code);lab_thermal_destroy(t);lab_editor_destroy(e);
}
static void history_persistence(void){
 LabEditor *e=lab_editor_create();CHECK(!lab_begin(e).code);LabId a=node(e,2,300),b=node(e,3,300);LabId link=apply(e,(LabCommand){.kind=LAB_SET_THERMAL_CONNECTION,.thermal_connection={.a=a,.b=b,.conductance=1}});CHECK(!lab_commit(e).code);CHECK(!lab_undo(e).code&&lab_thermal_node_count(lab_project(e))==0);CHECK(!lab_redo(e).code&&lab_thermal_connection(lab_project(e),link));
 CHECK(!lab_begin(e).code);source(e,a,3);CHECK(lab_apply(e,&(LabCommand){.kind=LAB_DELETE_THERMAL,.id=a}).code);CHECK(!lab_in_transaction(e)&&lab_thermal_boundary_count(lab_project(e))==0);
 CHECK(!lab_save(e,"build/thermal-roundtrip.lab").code);LabEditor *loaded=lab_editor_create();CHECK(!lab_load(loaded,"build/thermal-roundtrip.lab").code);CHECK(lab_thermal_node(lab_project(loaded),a)->capacity==2);CHECK(!strcmp(lab_thermal_node(lab_project(loaded),a)->name,"Lump μ"));CHECK(!lab_save(loaded,"build/thermal-roundtrip2.lab").code);
 FILE *x=fopen("build/thermal-roundtrip.lab/manifest","rb"),*y=fopen("build/thermal-roundtrip2.lab/manifest","rb");CHECK(x&&y);int c;do{c=fgetc(x);CHECK(c==fgetc(y));}while(c!=EOF);fclose(x);fclose(y);
 CHECK(lab_apply(e,&(LabCommand){.kind=LAB_SET_THERMAL_NODE,.thermal_node={.version=2,.name="Bad",.capacity=1,.initial_temperature=300,.maximum_temperature=400}}).code==LAB_VERSION);
 LabThermalRuntime *t=create(e);double bad[]={NAN,1};CHECK(lab_thermal_step(t,.1,bad,2).code);CHECK(lab_thermal_state(t,a)->temperature==300);lab_thermal_destroy(t);lab_editor_destroy(loaded);lab_editor_destroy(e);
}
static void derived(void){
 LabEditor *e=lab_editor_create();LabId entity=apply(e,(LabCommand){.kind=LAB_CREATE,.name="Thermal block",.entity_type=LAB_PART,.box={{.1,.2,.3}}});LabId material=apply(e,(LabCommand){.kind=LAB_SET_MATERIAL,.material={.version=1,.density=1000,.name="Generic validation material"}});apply(e,(LabCommand){.kind=LAB_ASSIGN_MATERIAL,.material_link={.entity=entity,.material=material}});
 LabId a=apply(e,(LabCommand){.kind=LAB_SET_THERMAL_NODE,.thermal_node={.entity=entity,.policy=LAB_THERMAL_DERIVED,.version=1,.name="Auto",.initial_temperature=300,.maximum_temperature=350}});LabThermalRuntime *t=NULL;CHECK(lab_thermal_create(lab_project(e),&t).code==LAB_REFERENCE_MISSING&&!t);
 apply(e,(LabCommand){.kind=LAB_SET_THERMAL_MATERIAL,.thermal_material={.material=material,.version=1,.specific_heat=500,.conductivity=1,.emissivity=.5,.minimum_temperature=290,.maximum_temperature=310,.provenance="Synthetic analytic test, not a material preset"}});t=create(e);CHECK(fabs(lab_thermal_state(t,a)->capacity-3000)<1e-9);CHECK(lab_thermal_state(t,a)->analytic&&lab_thermal_state(t,a)->derived);lab_thermal_destroy(t);
 source(e,a,300000);t=create(e);steps(t,1,1);CHECK(lab_thermal_state(t,a)->warnings==(LAB_THERMAL_WARNING_LIMIT|LAB_THERMAL_WARNING_VALIDITY));CHECK(lab_thermal_state(t,a)->threshold_time==1);lab_thermal_destroy(t);
 apply(e,(LabCommand){.kind=LAB_SET_BOX,.id=entity,.box={{.2,.2,.3}}});t=create(e);CHECK(fabs(lab_thermal_state(t,a)->capacity-6000)<1e-9);lab_thermal_destroy(t);lab_editor_destroy(e);
}
int main(void){analytic();contact_and_boundaries();history_persistence();derived();puts("PASS thermal: ramp, ambient, two-node, steady, ideal/fixed/insulated contact, singularity, deterministic reset, history, v5 roundtrip, invalid input/version, derived capacity and warnings");return 0;}
