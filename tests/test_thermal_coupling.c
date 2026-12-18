#include "lab/experiment.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#define CHECK(x) do{if(!(x)){fprintf(stderr,"thermal coupling:%d %s\n",__LINE__,#x);exit(1);}}while(0)
static void good(LabResult r){if(r.code)fprintf(stderr,"%s\n",r.message);CHECK(!r.code);}
static LabId apply(LabEditor *e,LabCommand c){LabResult r=lab_apply(e,&c);good(r);return r.id;}
static void connect(LabEditor *e,LabId id,LabId a,LabId b){for(unsigned k=0;k<2;k++){LabElectricalTerminal t=*lab_device_terminal(lab_project(e),id,k);t.net=k?b:a;apply(e,(LabCommand){.kind=LAB_SET_TERMINAL,.id=t.id,.terminal=t});}}
static LabId node(LabEditor *e,const char *name,double C){LabThermalNode n={.version=1,.capacity=C,.initial_temperature=300,.maximum_temperature=400};snprintf(n.name,sizeof n.name,"%s",name);return apply(e,(LabCommand){.kind=LAB_SET_THERMAL_NODE,.thermal_node=n});}
static void cooling(LabEditor *e,LabId id,double G){apply(e,(LabCommand){.kind=LAB_SET_THERMAL_BOUNDARY,.thermal_boundary={.node=id,.type=LAB_THERMAL_CONVECTION,.temperature=300,.area=1,.coefficient=G}});}
static void heat_link(LabEditor *e,LabId n,LabId d,double alpha){apply(e,(LabCommand){.kind=LAB_SET_THERMAL_COUPLING,.thermal_coupling={.node=n,.device=d,.version=1,.alpha=alpha,.reference_temperature=300,.minimum_temperature=290,.maximum_temperature=450}});}
static size_t channel(const LabExperiment *e,LabId id,unsigned kind){for(size_t i=0;i<lab_experiment_channels(e);i++){const LabMeasurementChannel *c=lab_experiment_channel(e,i);if(c->source==id&&c->kind==kind)return i;}CHECK(false);return 0;}
static double last(const LabExperiment *e,size_t c){return lab_experiment_value(e,lab_experiment_samples(e)-1,c);}
static LabExperiment *run(LabEditor *e,unsigned steps){LabExperiment *x=NULL;good(lab_experiment_create(lab_project(e),20,&x));uint64_t rev=lab_project_revision(lab_project(e));size_t history=lab_history_entries(e);for(unsigned i=0;i<steps;i++)good(lab_experiment_step(x));good(lab_experiment_finish(x));CHECK(rev==lab_project_revision(lab_project(e))&&history==lab_history_entries(e));return x;}
static void resistor(void){
 LabEditor *e=lab_editor_create();LabId ground=apply(e,(LabCommand){.kind=LAB_SET_ENET,.enet={.name="GND",.ground=1}}),supply=apply(e,(LabCommand){.kind=LAB_SET_ENET,.enet={.name="Supply"}});
 LabElectricalDevice d=lab_device_default(LAB_E_VOLTAGE);d.parameter[0]=10;LabId source=apply(e,(LabCommand){.kind=LAB_SET_DEVICE,.device=d});connect(e,source,supply,ground);
 d=lab_device_default(LAB_E_RESISTOR);d.parameter[0]=10;LabId device=apply(e,(LabCommand){.kind=LAB_SET_DEVICE,.device=d});connect(e,device,supply,ground);
 LabSimulationSettings mech=lab_simulation_preset(0);mech.dt=.01;apply(e,(LabCommand){.kind=LAB_CONFIGURE_SIMULATION,.simulation=mech});LabElectricalSettings cfg=lab_electrical_defaults();cfg.dt_max=.002;cfg.coupling_interval=.01;apply(e,(LabCommand){.kind=LAB_CONFIGURE_ELECTRICAL,.electrical=cfg});
 LabId n=node(e,"Heated resistor",2);cooling(e,n,1);heat_link(e,n,device,.004);
 LabExperiment *a=run(e,2503);const LabSimulationInstance *s=lab_experiment_simulation(a);const LabThermalDiagnostics *td=lab_thermal_diagnostics(lab_simulation_thermal(s));double T=last(a,channel(a,n,210)),expected=300+(-1+sqrt(1+4*.004*10))/(2*.004);
 printf("resistor feedback: T %.9g K expected %.9g, error %.9g K; energy residual %.9g J, ticks %llu / steps %llu\n",T,expected,fabs(T-expected),td->energy_residual,(unsigned long long)td->steps,(unsigned long long)lab_simulation_diagnostics(s)->steps);
 CHECK(fabs(T-expected)<.001);CHECK(fabs(td->energy_residual)<1e-6);CHECK(td->steps==501);CHECK(fabs(td->time-25.03)<1e-10);CHECK(lab_simulation_thermal_pending(s)==0);CHECK(last(a,channel(a,device,111))<1);
 double old=T;LabThermalBoundary boundary=*lab_thermal_boundary_at(lab_project(e),0);boundary.coefficient=2;apply(e,(LabCommand){.kind=LAB_SET_THERMAL_BOUNDARY,.id=boundary.id,.thermal_boundary=boundary});LabExperiment *b=run(e,2503);LabExperimentComparison cmp;good(lab_experiment_compare(a,b,channel(a,n,210),channel(b,n,210),&cmp));CHECK(cmp.final_difference< -4);CHECK(last(a,channel(a,n,210))==old);CHECK(lab_experiment_revision(a)!=lab_experiment_revision(b));
 char directory[160],path[256];snprintf(directory,sizeof directory,"build/thermal-run-%ld.lab",(long)getpid());good(lab_save(e,directory));good(lab_experiment_store(a,directory));snprintf(path,sizeof path,"%s/runs/%06llu",directory,(unsigned long long)lab_experiment_id(a));LabExperiment *loaded=NULL;good(lab_experiment_load(path,&loaded));CHECK(last(loaded,channel(loaded,n,210))==old);CHECK(lab_experiment_step(a).code==LAB_CONFLICT);lab_experiment_destroy(loaded);lab_experiment_destroy(a);lab_experiment_destroy(b);lab_editor_destroy(e);
}
static void motor(void){
 double temperatures[2];
 for(unsigned locked=0;locked<2;locked++){
  LabEditor *e=lab_editor_create();LabId part=apply(e,(LabCommand){.kind=LAB_CREATE,.entity_type=LAB_PART,.name="Rotor",.box={{.1,.1,.1}}});LabId body=apply(e,(LabCommand){.kind=LAB_SET_RIGID_BODY,.body={.entity=part,.version=1,.motion=locked?LAB_STATIC:LAB_DYNAMIC,.mass_policy=LAB_MASS_MANUAL,.mass=1,.inertia={.001,.001,.001}}});LabId joint=apply(e,(LabCommand){.kind=LAB_SET_JOINT,.joint={.a=body,.type=LAB_JOINT_REVOLUTE,.axis={0,0,1}}});
  LabId g=apply(e,(LabCommand){.kind=LAB_SET_ENET,.enet={.ground=1,.name="Ground"}}),v=apply(e,(LabCommand){.kind=LAB_SET_ENET,.enet={.name="Bus"}});LabElectricalDevice d=lab_device_default(LAB_E_BATTERY);d.parameter[0]=6;d.parameter[4]=4;d.parameter[5]=1;d.parameter[1]=.2;LabId battery=apply(e,(LabCommand){.kind=LAB_SET_DEVICE,.device=d});connect(e,battery,v,g);
  d=lab_device_default(LAB_E_MOTOR);d.entity=part;d.joint=joint;d.parameter[1]=.01;LabId motor=apply(e,(LabCommand){.kind=LAB_SET_DEVICE,.device=d});connect(e,motor,v,g);
  LabSimulationSettings ms=lab_simulation_preset(1);ms.gravity[2]=0;apply(e,(LabCommand){.kind=LAB_CONFIGURE_SIMULATION,.simulation=ms});LabElectricalSettings es=lab_electrical_defaults();es.dt_max=.0005;es.coupling_interval=.001;apply(e,(LabCommand){.kind=LAB_CONFIGURE_ELECTRICAL,.electrical=es});
  LabId n=node(e,"Winding",1),bn=node(e,"Battery",10);heat_link(e,n,motor,.004);heat_link(e,bn,battery,0);
  LabExperiment *a=run(e,2000);const LabSimulationInstance *s=lab_experiment_simulation(a);const LabCircuit *c=lab_mixed_circuit(lab_simulation_mixed(s));const LabThermalRuntime *t=lab_simulation_thermal(s);const LabDeviceState *m=lab_circuit_device(c,motor);
  temperatures[locked]=lab_thermal_state(t,n)->temperature;CHECK(fabs(lab_thermal_state(t,n)->stored_energy-m->heat_energy)<1e-7);CHECK(fabs(lab_thermal_state(t,bn)->stored_energy-lab_circuit_device(c,battery)->heat_energy)<1e-7);
  if(locked){double expected=6/(.2+2*(1+.004*(temperatures[locked]-300)));CHECK(fabs(m->current-expected)<.01);CHECK(m->current<6/2.2);}
  printf("motor %s: winding %.9g K current %.9g A speed %.9g rad/s battery heat %.9g J\n",locked?"locked":"free",temperatures[locked],m->current,lab_simulation_joint_at(s,0)->velocity,lab_thermal_state(t,bn)->stored_energy);
  LabSimulationInstance *reset=NULL;good(lab_simulation_create(lab_project(e),&reset));for(unsigned i=0;i<51;i++)good(lab_simulation_step(reset));double before=lab_thermal_state(lab_simulation_thermal(reset),n)->temperature;good(lab_simulation_reset(reset));for(unsigned i=0;i<51;i++)good(lab_simulation_step(reset));CHECK(lab_thermal_state(lab_simulation_thermal(reset),n)->temperature==before);lab_simulation_destroy(reset);lab_experiment_destroy(a);lab_editor_destroy(e);
 }
 CHECK(temperatures[1]>temperatures[0]+20);
}
static void final_failure(void){
 LabEditor *e=lab_editor_create();LabId n=node(e,"Failed cooling",1);
 apply(e,(LabCommand){.kind=LAB_SET_THERMAL_BOUNDARY,.thermal_boundary={.node=n,.type=LAB_THERMAL_HEAT,.power=-1e9}});
 LabExperiment *x=NULL;good(lab_experiment_create(lab_project(e),10,&x));good(lab_experiment_step(x));
 CHECK(lab_experiment_finish(x).code==LAB_EVALUATION);CHECK(lab_experiment_complete(x));CHECK(!lab_experiment_runtime(x));CHECK(lab_experiment_step(x).code==LAB_CONFLICT);
 good(lab_experiment_store(x,"build/thermal-failed-run.lab"));lab_experiment_destroy(x);lab_editor_destroy(e);
}
int main(void){final_failure();setvbuf(stdout,NULL,_IONBF,0);resistor();motor();puts("PASS electro-thermal: analytic resistor equilibrium, multirate cadence/tail flush, immutable A/B cooling comparison, result v3, locked/free motor heating, battery loss, resistance feedback, deterministic reset");return 0;}
