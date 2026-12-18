#include "lab/simulation.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#define CHECK(x) do{if(!(x)){fprintf(stderr,"FAIL motor %d: %s\n",__LINE__,#x);exit(1);}}while(0)
static LabId apply(LabEditor *e,LabCommand c){LabResult r=lab_apply(e,&c);if(r.code)fprintf(stderr,"%s\n",r.message);CHECK(!r.code);return r.id;}
static void success(LabResult r){if(r.code)fprintf(stderr,"%s\n",r.message);CHECK(!r.code);}
typedef struct { LabEditor *editor;LabId body,joint,motor,battery,ground,supply; } Rig;
static void connect(LabEditor *e,LabId device,LabId a,LabId b){for(unsigned k=0;k<2;k++){LabElectricalTerminal t=*lab_device_terminal(lab_project(e),device,k);t.net=k?b:a;apply(e,(LabCommand){.kind=LAB_SET_TERMINAL,.id=t.id,.terminal=t});}}
static Rig rig(bool locked){
    Rig r={.editor=lab_editor_create()};CHECK(r.editor);LabEditor *e=r.editor;
    LabId part=apply(e,(LabCommand){.kind=LAB_CREATE,.entity_type=LAB_PART,.name="Motor rotor",.box={{.1,.1,.1}}});
    r.body=apply(e,(LabCommand){.kind=LAB_SET_RIGID_BODY,.body={.entity=part,.version=1,.motion=locked?LAB_STATIC:LAB_DYNAMIC,.mass_policy=LAB_MASS_MANUAL,.mass=1,.inertia={.01,.01,.01}}});
    r.joint=apply(e,(LabCommand){.kind=LAB_SET_JOINT,.joint={.a=r.body,.type=LAB_JOINT_REVOLUTE,.axis={0,0,1}}});
    LabSimulationSettings mech=lab_simulation_preset(1);mech.gravity[2]=0;apply(e,(LabCommand){.kind=LAB_CONFIGURE_SIMULATION,.simulation=mech});
    LabElectricalSettings cfg=lab_electrical_defaults();cfg.coupling_interval=.0005;cfg.dt_max=.0002;cfg.relative_tolerance=1e-4;apply(e,(LabCommand){.kind=LAB_CONFIGURE_ELECTRICAL,.electrical=cfg});
    r.ground=apply(e,(LabCommand){.kind=LAB_SET_ENET,.enet={.ground=1,.name="ground"}});r.supply=apply(e,(LabCommand){.kind=LAB_SET_ENET,.enet={.name="supply"}});
    LabElectricalDevice d=lab_device_default(LAB_E_BATTERY);d.parameter[5]=0;r.battery=apply(e,(LabCommand){.kind=LAB_SET_DEVICE,.device=d});connect(e,r.battery,r.supply,r.ground);
    d=lab_device_default(LAB_E_MOTOR);d.parameter[1]=.01;d.entity=part;d.joint=r.joint;r.motor=apply(e,(LabCommand){.kind=LAB_SET_DEVICE,.device=d});connect(e,r.motor,r.supply,r.ground);return r;
}
static LabSimulationInstance *instance(Rig r){LabSimulationInstance *s=NULL;success(lab_simulation_create(lab_project(r.editor),&s));return s;}
static void run(LabSimulationInstance *s,unsigned steps,LabId load_body,double load){for(unsigned i=0;i<steps;i++){if(load!=0)success(lab_simulation_event(s,(LabRuntimeEvent){.type=LAB_EVENT_TORQUE,.target=load_body,.value={0,0,-load}}));success(lab_simulation_step(s));}}
static const LabDeviceState *motor(LabSimulationInstance *s,LabId id){return lab_circuit_device(lab_mixed_circuit(lab_simulation_mixed(s)),id);}
static void locked_and_startup(void){
    Rig r=rig(true);LabSimulationInstance *s=instance(r);run(s,200,0,0);double current=motor(s,r.motor)->current;CHECK(fabs(current-6)<1e-6);printf("locked rotor: current %.9g A vs 6 A\n",current);lab_simulation_destroy(s);lab_editor_destroy(r.editor);
    r=rig(false);s=instance(r);run(s,200,0,0);double root=sqrt(40000-400),a=(-200+root)/2,b=(-200-root)/2,time=.1;
    double expected=120*(1+(b*exp(a*time)-a*exp(b*time))/(a-b)),actual=lab_simulation_joint_at(s,0)->velocity;printf("motor startup: expected %.9g actual %.9g rad/s\n",expected,actual);CHECK(fabs(actual-expected)<.01);CHECK(motor(s,r.motor)->current>5);
    const LabDeviceState *v=motor(s,r.motor);double balance=v->electrical_energy-v->heat_energy-v->conversion_energy-v->stored_energy;printf("motor electrical energy residual %.9g J; coupling work residual %.9g J\n",balance,lab_simulation_coupling(s)->energy_residual);CHECK(fabs(balance)<.005);CHECK(fabs(lab_simulation_coupling(s)->energy_residual)<.005);
    double result=actual;success(lab_simulation_reset(s));run(s,200,0,0);CHECK(lab_simulation_joint_at(s,0)->velocity==result);lab_simulation_destroy(s);lab_editor_destroy(r.editor);
}
static void equilibria(void){
    for(unsigned loaded=0;loaded<2;loaded++){
        Rig r=rig(false);LabSimulationInstance *s=instance(r);run(s,40000,r.body,loaded?.2:0);double omega=lab_simulation_joint_at(s,0)->velocity,current=motor(s,r.motor)->current,expected=loaded?80:120;
        printf("motor %s equilibrium: omega %.9g vs %.9g rad/s, I %.9g A\n",loaded?"loaded":"no-load",omega,expected,current);CHECK(fabs(omega-expected)<.03);CHECK(fabs(current-(loaded?2:0))<.002);lab_simulation_destroy(s);lab_editor_destroy(r.editor);
    }
}
static void controlled(void){
    Rig r=rig(false);LabEditor *e=r.editor;LabId output=apply(e,(LabCommand){.kind=LAB_SET_ENET,.enet={.name="driver output"}});connect(e,r.motor,output,r.ground);
    LabId sensor=apply(e,(LabCommand){.kind=LAB_SET_SENSOR,.sensor={.joint=r.joint,.type=LAB_SENSOR_SPEED,.name="Encoder speed",.scale=1}});
    LabId controller=apply(e,(LabCommand){.kind=LAB_SET_CONTROLLER,.controller={.version=1,.period=.001,.name="PI speed",.source="s0 = clamp(s0 + dt*(60-adc_read(0)), -20, 20); pwm_set(1, clamp(0.02*(60-adc_read(0)) + 0.1*s0, -1, 1));"}});
    apply(e,(LabCommand){.kind=LAB_SET_PIN,.pin={.controller=controller,.index=0,.source=sensor,.type=LAB_PIN_ADC,.low=-200,.high=200,.frequency=1000,.bits=20}});
    LabId pwm=apply(e,(LabCommand){.kind=LAB_SET_PIN,.pin={.controller=controller,.index=1,.type=LAB_PIN_PWM,.low=0,.high=1,.frequency=1000,.bits=16}});
    LabElectricalDevice d=lab_device_default(LAB_E_BRIDGE);d.control=pwm;d.parameter[0]=1;LabId bridge=apply(e,(LabCommand){.kind=LAB_SET_DEVICE,.device=d});connect(e,bridge,r.supply,r.ground);
    for(unsigned k=2;k<4;k++){LabElectricalTerminal t=*lab_device_terminal(lab_project(e),bridge,k);t.net=k==2?output:r.ground;apply(e,(LabCommand){.kind=LAB_SET_TERMINAL,.id=t.id,.terminal=t});}
    LabSimulationInstance *s=instance(r);double peak=0;for(unsigned i=0;i<20000;i++){LabResult result=lab_simulation_step(s);if(result.code){const LabCircuitDiagnostics *diag=lab_circuit_diagnostics(lab_mixed_circuit(lab_simulation_mixed(s)));fprintf(stderr,"step %u circuit time %.17g dt %.17g residual %.17g rejected %llu\n",i,diag->time,diag->last_dt,diag->residual,(unsigned long long)diag->rejected);}success(result);peak=fmax(peak,lab_simulation_joint_at(s,0)->velocity);}
    double final=lab_simulation_joint_at(s,0)->velocity;printf("closed-loop switched PWM: target 60, final %.9g peak %.9g rad/s, PWM duty %.9g\n",final,peak,lab_mixed_pin(lab_simulation_mixed(s),pwm)->value);CHECK(fabs(final-60)<.3);CHECK(peak<100);CHECK(lab_mixed_event_count(lab_simulation_mixed(s))>20000);
    lab_simulation_destroy(s);lab_editor_destroy(e);
}
int main(void){setvbuf(stdout,NULL,_IONBF,0);locked_and_startup();equilibria();controlled();puts("PASS motor/coupling: locked rotor, analytic startup, electrical/mechanical energy, deterministic reset, no-load/load equilibria, closed-loop encoder/ADC/PI/switched PWM");return 0;}
