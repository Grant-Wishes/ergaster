#include "lab/circuit.h"
#include "lab/linear.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#define CHECK(x) do{if(!(x)){fprintf(stderr,"FAIL electrical %d: %s\n",__LINE__,#x);exit(1);}}while(0)
static LabId apply(LabEditor *e,LabCommand c){LabResult r=lab_apply(e,&c);if(r.code)fprintf(stderr,"%s\n",r.message);CHECK(!r.code);return r.id;}
static LabId net(LabEditor *e,const char *name,bool ground){LabCommand c={.kind=LAB_SET_ENET,.enet={.ground=ground}};snprintf(c.enet.name,sizeof c.enet.name,"%s",name);return apply(e,c);}
static void connect(LabEditor *e,LabId device,unsigned ordinal,LabId n){const LabElectricalTerminal *view=lab_device_terminal(lab_project(e),device,ordinal);CHECK(view);LabElectricalTerminal t=*view;t.net=n;apply(e,(LabCommand){.kind=LAB_SET_TERMINAL,.id=t.id,.terminal=t});}
static LabId device(LabEditor *e,unsigned type,LabId a,LabId b,double value){LabElectricalDevice d=lab_device_default(type);d.parameter[0]=value;LabId id=apply(e,(LabCommand){.kind=LAB_SET_DEVICE,.device=d});connect(e,id,0,a);connect(e,id,1,b);return id;}
static LabCircuit *circuit(LabEditor *e){LabCircuit *c=NULL;LabResult r=lab_circuit_create(lab_project(e),&c);if(r.code)fprintf(stderr,"%s\n",r.message);CHECK(!r.code&&c);return c;}
static void success(LabResult r){if(r.code)fprintf(stderr,"%s\n",r.message);CHECK(!r.code);}
static void linear(void){LabLinearSolver *s=NULL;success(lab_linear_create(2,&s));double a[]={0,2,1,3},b[]={4,7},x[2];success(lab_linear_solve(s,a,b,x));CHECK(fabs(x[0]-1)<1e-14&&fabs(x[1]-2)<1e-14);double singular[]={1,2,2,4};x[0]=123;CHECK(lab_linear_solve(s,singular,b,x).code==LAB_EVALUATION&&x[0]==123);lab_linear_destroy(s);}
static void dc_and_graph(void){
    LabEditor *e=lab_editor_create();CHECK(e);LabId g=net(e,"ground",true),a=net(e,"supply",false),b=net(e,"divider",false);
    LabId v=device(e,LAB_E_VOLTAGE,a,g,10),r1=device(e,LAB_E_RESISTOR,a,b,1000),r2=device(e,LAB_E_RESISTOR,b,g,1000);
    size_t count=lab_terminal_count(lab_project(e));CHECK(count==6);LabCircuit *c=circuit(e);success(lab_circuit_dc(c));CHECK(fabs(lab_circuit_voltage(c,b)-5)<1e-12);CHECK(fabs(lab_circuit_device(c,r1)->current-.005)<1e-12);CHECK(fabs(lab_circuit_device(c,v)->current+.005)<1e-12);
    double power=0;for(size_t i=0;i<3;i++)power+=lab_circuit_device_at(c,i)->power;CHECK(fabs(power)<1e-12);lab_circuit_destroy(c);
    LabId symbol=apply(e,(LabCommand){.kind=LAB_SET_SYMBOL,.symbol={.device=r2,.x=10,.y=30}});LabSchematicSymbol s=*lab_symbol(lab_project(e),symbol);s.x=100;apply(e,(LabCommand){.kind=LAB_SET_SYMBOL,.id=symbol,.symbol=s});c=circuit(e);success(lab_circuit_dc(c));CHECK(lab_circuit_voltage(c,b)==5);lab_circuit_destroy(c);
    char dir[128];snprintf(dir,sizeof dir,"build/electrical-model-%ld.lab",(long)getpid());success(lab_save(e,dir));LabEditor *loaded=lab_editor_create();success(lab_load(loaded,dir));CHECK(lab_device(lab_project(loaded),r1)&&lab_terminal_count(lab_project(loaded))==count);c=circuit(loaded);success(lab_circuit_dc(c));CHECK(lab_circuit_voltage(c,b)==5);lab_circuit_destroy(c);lab_editor_destroy(loaded);
    LabId next=lab_next_id(lab_project(e));success(lab_begin(e));device(e,LAB_E_RESISTOR,b,g,1000);LabResult bad=lab_apply(e,&(LabCommand){.kind=LAB_SET_ENET,.enet={.ground=1,.name="duplicate ground"}});CHECK(bad.code==LAB_INVALID);CHECK(lab_next_id(lab_project(e))>=next);CHECK(lab_device_count(lab_project(e))==3);
    apply(e,(LabCommand){.kind=LAB_DELETE_ELECTRICAL,.id=r2});CHECK(!lab_device(lab_project(e),r2)&&!lab_symbol(lab_project(e),symbol));success(lab_undo(e));CHECK(lab_device(lab_project(e),r2)&&lab_symbol(lab_project(e),symbol));success(lab_redo(e));CHECK(!lab_device(lab_project(e),r2));
    lab_editor_destroy(e);
}
static void current_and_parallel(void){
    LabEditor *e=lab_editor_create();LabId g=net(e,"g",1),n=net(e,"n",0);device(e,LAB_E_CURRENT,g,n,.003);device(e,LAB_E_RESISTOR,n,g,1000);device(e,LAB_E_RESISTOR,n,g,2000);
    LabCircuit *c=circuit(e);success(lab_circuit_dc(c));CHECK(fabs(lab_circuit_voltage(c,n)-2)<1e-12);lab_circuit_destroy(c);lab_editor_destroy(e);
}
static void transient(unsigned method,unsigned kind){
    LabEditor *e=lab_editor_create();LabId g=net(e,"g",1),a=net(e,"supply",0),b=net(e,"load",0);
    LabElectricalSettings settings=lab_electrical_defaults();settings.method=method;settings.relative_tolerance=1e-5;settings.dt_max=.001;apply(e,(LabCommand){.kind=LAB_CONFIGURE_ELECTRICAL,.electrical=settings});
    device(e,LAB_E_VOLTAGE,a,g,1);LabId reactive=0;double stop=.005,expected=0;
    if(kind==0){device(e,LAB_E_RESISTOR,a,b,1000);reactive=device(e,LAB_E_CAPACITOR,b,g,1e-6);expected=1-exp(-5);}
    if(kind==1){device(e,LAB_E_RESISTOR,a,b,10);reactive=device(e,LAB_E_INDUCTOR,b,g,.01);expected=(1-exp(-5))/10;}
    if(kind==2){LabId mid=net(e,"mid",0);device(e,LAB_E_RESISTOR,a,mid,100);device(e,LAB_E_INDUCTOR,mid,b,.1);reactive=device(e,LAB_E_CAPACITOR,b,g,1e-5);stop=.008;double w=sqrt(1e6-250000);expected=1-exp(-500*stop)*(cos(w*stop)+500/w*sin(w*stop));}
    LabCircuit *c=circuit(e);success(lab_circuit_advance(c,stop));double actual=kind==1?lab_circuit_device(c,reactive)->current:lab_circuit_voltage(c,b),error=fabs(actual-expected);printf("method %u %s: error %.9g, steps %llu rejected %llu\n",method,kind==0?"RC":kind==1?"RL":"RLC",error,(unsigned long long)lab_circuit_diagnostics(c)->accepted,(unsigned long long)lab_circuit_diagnostics(c)->rejected);CHECK(error<(method==0?.002:.0002));CHECK(lab_circuit_diagnostics(c)->rejected>0);CHECK(lab_circuit_diagnostics(c)->time==stop);double first=actual;success(lab_circuit_reset(c));success(lab_circuit_advance(c,stop));actual=kind==1?lab_circuit_device(c,reactive)->current:lab_circuit_voltage(c,b);CHECK(actual==first);lab_circuit_destroy(c);lab_editor_destroy(e);
}
static void diode_and_singular(void){
    for(unsigned high=0;high<2;high++){
        LabEditor *e=lab_editor_create();LabId g=net(e,"g",1),a=net(e,"source",0),b=net(e,"diode",0);double supply=high?100:1;device(e,LAB_E_VOLTAGE,a,g,supply);device(e,LAB_E_RESISTOR,a,b,1000);LabId d=device(e,LAB_E_DIODE,b,g,1e-12);
        LabCircuit *c=circuit(e);success(lab_circuit_dc(c));double v=lab_circuit_voltage(c,b),i=lab_circuit_device(c,d)->current;CHECK(fabs(i-(supply-v)/1000)<1e-9);CHECK(fabs(i-1e-12*expm1(v/.02585))<1e-10);printf("diode supply %.0f V: junction %.9g V current %.9g A, Newton %llu\n",supply,v,i,(unsigned long long)lab_circuit_diagnostics(c)->newton_iterations);lab_circuit_destroy(c);lab_editor_destroy(e);
    }
    LabEditor *e=lab_editor_create();net(e,"ground",true);LabId a=net(e,"floating-a",0),b=net(e,"floating-b",0);device(e,LAB_E_RESISTOR,a,b,1000);LabCircuit *c=circuit(e);CHECK(lab_circuit_dc(c).code==LAB_EVALUATION&&lab_circuit_diagnostics(c)->singular);lab_circuit_destroy(c);lab_editor_destroy(e);
}
static void source_and_switch(void){
    LabElectricalDevice d=lab_device_default(LAB_E_VOLTAGE);d.waveform=LAB_WAVE_PULSE;double wave[]={0,5,.001,.002,.005,.0001};memcpy(d.wave,wave,sizeof wave);CHECK(lab_source_value(&d,0)==0&&lab_source_value(&d,.0015)==5);CHECK(fabs(lab_source_value(&d,.00105)-2.5)<1e-12);CHECK(lab_source_breakpoint(&d,0)==.001);CHECK(lab_source_breakpoint(&d,.001)==.0011);
    LabEditor *e=lab_editor_create();LabId g=net(e,"g",1),a=net(e,"a",0),b=net(e,"b",0);device(e,LAB_E_VOLTAGE,a,g,3);LabId sw=device(e,LAB_E_SWITCH,a,b,0);device(e,LAB_E_RESISTOR,b,g,1000);LabCircuit *c=circuit(e);success(lab_circuit_dc(c));CHECK(lab_circuit_voltage(c,b)==3);success(lab_circuit_reset(c));success(lab_circuit_set_control(c,sw,0));success(lab_circuit_dc(c));CHECK(lab_circuit_voltage(c,b)<1e-5);lab_circuit_destroy(c);lab_editor_destroy(e);
}
static void battery_and_failure(void){
    for(unsigned model=0;model<3;model++){
        LabEditor *e=lab_editor_create();LabId g=net(e,"g",1),n=net(e,"bus",0);LabId battery=device(e,LAB_E_BATTERY,n,g,12);device(e,LAB_E_RESISTOR,n,g,5);
        LabElectricalDevice d=*lab_device(lab_project(e),battery);d.parameter[1]=1;d.parameter[2]=2;d.parameter[5]=model;apply(e,(LabCommand){.kind=LAB_SET_DEVICE,.id=battery,.device=d});
        LabCircuit *c=circuit(e);success(lab_circuit_dc(c));CHECK(fabs(lab_circuit_voltage(c,n)-(model?10:12))<1e-10);
        if(model==2){success(lab_circuit_reset(c));success(lab_circuit_advance(c,.1));const LabDeviceState *state=lab_circuit_device(c,battery);CHECK(state->soc<.91&&state->soc>.89);CHECK(fabs(state->soc-(1+state->current_integral/2))<.001);CHECK(state->voltage<10);printf("battery SOC: %.9g / loaded voltage %.9g V\n",state->soc,state->voltage);}
        lab_circuit_destroy(c);lab_editor_destroy(e);
    }
    LabEditor *e=lab_editor_create();LabId g=net(e,"g",1),a=net(e,"a",0),b=net(e,"b",0);device(e,LAB_E_VOLTAGE,a,g,1);device(e,LAB_E_RESISTOR,a,b,1000);device(e,LAB_E_CAPACITOR,b,g,1e-6);
    LabElectricalSettings cfg=lab_electrical_defaults();cfg.dt_min=cfg.dt_max=.01;cfg.relative_tolerance=1e-9;apply(e,(LabCommand){.kind=LAB_CONFIGURE_ELECTRICAL,.electrical=cfg});LabCircuit *c=circuit(e);CHECK(lab_circuit_advance(c,.01).code==LAB_EVALUATION);CHECK(lab_circuit_diagnostics(c)->time==0&&lab_circuit_diagnostics(c)->failed);lab_circuit_destroy(c);lab_editor_destroy(e);
}
static void bridge_power(void){
    LabEditor *e=lab_editor_create();LabId g=net(e,"g",1),a=net(e,"supply",0),b=net(e,"output",0);device(e,LAB_E_VOLTAGE,a,g,12);device(e,LAB_E_RESISTOR,b,g,3);
    LabElectricalDevice d=lab_device_default(LAB_E_BRIDGE);d.parameter[1]=.5;LabId bridge=apply(e,(LabCommand){.kind=LAB_SET_DEVICE,.device=d});connect(e,bridge,0,a);connect(e,bridge,1,g);connect(e,bridge,2,b);connect(e,bridge,3,g);
    LabCircuit *c=circuit(e);success(lab_circuit_dc(c));CHECK(fabs(lab_circuit_voltage(c,b)-6)<1e-12);double power=0;for(size_t i=0;i<3;i++)power+=lab_circuit_device_at(c,i)->power;CHECK(fabs(power)<1e-12);CHECK(lab_circuit_device(c,bridge)->power==0);lab_circuit_destroy(c);lab_editor_destroy(e);
}
int main(void){setvbuf(stdout,NULL,_IONBF,0);linear();dc_and_graph();current_and_parallel();for(unsigned m=0;m<3;m++)for(unsigned k=0;k<3;k++)transient(m,k);diode_and_singular();source_and_switch();battery_and_failure();bridge_power();puts("PASS electrical: MNA/DC, pivoted LU, graph/history, v4, RC/RL/RLC all methods, adaptive rejection/reset, diode line search, singular circuit, sources/switch");return 0;}
