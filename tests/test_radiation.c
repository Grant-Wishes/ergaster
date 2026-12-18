#include "lab/thermal.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#define CHECK(x) do{if(!(x)){fprintf(stderr,"radiation:%d %s\n",__LINE__,#x);exit(1);}}while(0)
static LabId apply(LabEditor *e,LabCommand c){LabResult r=lab_apply(e,&c);if(r.code)fprintf(stderr,"%s\n",r.message);CHECK(!r.code);return r.id;}
static LabEditor *setup(double initial,double power,double convection){
 LabEditor *e=lab_editor_create();CHECK(e);
 apply(e,(LabCommand){.kind=LAB_SET_THERMAL_NODE,.thermal_node={.version=1,.name="Radiating component",.capacity=100,.initial_temperature=initial,.maximum_temperature=2000}});
 apply(e,(LabCommand){.kind=LAB_SET_THERMAL_BOUNDARY,.thermal_boundary={.node=1,.type=LAB_THERMAL_RADIATION,.temperature=300,.coefficient=.8,.area=.1}});
 if(power)apply(e,(LabCommand){.kind=LAB_SET_THERMAL_BOUNDARY,.thermal_boundary={.node=1,.type=LAB_THERMAL_HEAT,.power=power}});
 if(convection)apply(e,(LabCommand){.kind=LAB_SET_THERMAL_BOUNDARY,.thermal_boundary={.node=1,.type=LAB_THERMAL_CONVECTION,.temperature=300,.coefficient=convection,.area=.1}});
 return e;
}
static double rhs(double t){return -.8*.1*5.670374419e-8*(pow(t,4)-pow(300,4))/100;}
static void transient(void){
 double reference=800,dt=.001;for(unsigned i=0;i<100000;i++){double a=rhs(reference),b=rhs(reference+.5*dt*a),c=rhs(reference+.5*dt*b),d=rhs(reference+dt*c);reference+=dt*(a+2*b+2*c+d)/6;}
 double prior=INFINITY;
 for(unsigned level=0;level<3;level++){
  LabEditor *e=setup(800,0,0);LabThermalRuntime *r=NULL;CHECK(!lab_thermal_create(lab_project(e),&r).code);dt=.2/pow(2,level);
  for(unsigned i=0;i<(unsigned)lround(100/dt);i++)CHECK(!lab_thermal_step(r,dt,NULL,0).code);
  double error=fabs(lab_thermal_state(r,1)->temperature-reference);CHECK(error<prior*.6&&error<.4);prior=error;
  CHECK(fabs(lab_thermal_diagnostics(r)->energy_residual)<1e-4);
  printf("radiation transient dt %.6g: RK4 reference %.9g K, BE error %.9g K, balance %.9g J\n",dt,reference,error,lab_thermal_diagnostics(r)->energy_residual);
  lab_thermal_destroy(r);lab_editor_destroy(e);
 }
}
int main(void){
 for(unsigned mixed=0;mixed<2;mixed++){
  double factor=.8*.1*5.670374419e-8,target=600,watts=factor*(pow(target,4)-pow(300,4))+mixed*2*(target-300);
  LabEditor *e=setup(300,watts,mixed?20:0);LabThermalRuntime *r=NULL;CHECK(!lab_thermal_create(lab_project(e),&r).code);CHECK(!lab_thermal_steady(r,NULL,0).code);
  double error=fabs(lab_thermal_state(r,1)->temperature-target);CHECK(error<1e-6);printf("radiation mixed=%u steady error %.9g K\n",mixed,error);
  CHECK(fabs(lab_thermal_state(r,1)->environment-watts)<1e-5);lab_thermal_destroy(r);
  LabResult bad=lab_apply(e,&(LabCommand){.kind=LAB_SET_THERMAL_BOUNDARY,.thermal_boundary={.node=1,.type=LAB_THERMAL_RADIATION,.temperature=300,.coefficient=1.1,.area=1}});CHECK(bad.code);lab_editor_destroy(e);
 }
 transient();puts("ambient radiation: PASS");
}
