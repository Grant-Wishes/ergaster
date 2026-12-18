#include "lab/thermal.h"
#include "lab/experiment.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include <sys/stat.h>
static long fail_after=-1;static unsigned faults;
void *__real_malloc(size_t);void *__real_calloc(size_t,size_t);void *__real_realloc(void *,size_t);
static bool fail(void){if(fail_after<0)return false;if(fail_after--==0){fail_after=-1;return true;}return false;}
void *__wrap_malloc(size_t n){return fail()?NULL:__real_malloc(n);}void *__wrap_calloc(size_t n,size_t z){return fail()?NULL:__real_calloc(n,z);}void *__wrap_realloc(void *p,size_t n){return fail()?NULL:__real_realloc(p,n);}
#define CHECK(x) do{if(!(x)){fprintf(stderr,"FAIL thermal faults %d: %s\n",__LINE__,#x);exit(1);}}while(0)
static void good(LabResult r){if(r.code)fprintf(stderr,"%s\n",r.message);CHECK(!r.code);}
static LabEditor *fixture(void){LabEditor *e=lab_editor_create();CHECK(e);char out[4096],line[2048];FILE *f=fopen("examples/thermal-motor.labscript","r");CHECK(f);while(fgets(line,sizeof line,f))if(line[0]!='#'&&line[0]!='\n'&&strncmp(line,"save ",5))good(lab_console(e,line,out,sizeof out));fclose(f);return e;}
static void allocations(void){
 LabEditor *e=fixture();bool done=false;
 for(long i=0;i<1000&&!done;i++){LabThermalRuntime *t=NULL;fail_after=i;LabResult r=lab_thermal_create(lab_project(e),&t);fail_after=-1;if(r.code){CHECK(r.code==LAB_OOM&&!t);faults++;}else{done=true;good(lab_thermal_step(t,.01,NULL,0));}lab_thermal_destroy(t);}CHECK(done);
 done=false;for(long i=0;i<1000&&!done;i++){LabSimulationInstance *s=NULL;fail_after=i;LabResult r=lab_simulation_create(lab_project(e),&s);fail_after=-1;if(r.code){CHECK(r.code==LAB_OOM&&!s);faults++;}else{done=true;good(lab_simulation_step(s));}lab_simulation_destroy(s);}CHECK(done);
 done=false;for(long i=0;i<1000&&!done;i++){LabExperiment *x=NULL;fail_after=i;LabResult r=lab_experiment_create(lab_project(e),1,&x);fail_after=-1;if(r.code){CHECK(r.code==LAB_OOM&&!x);faults++;}else{done=true;good(lab_experiment_step(x));}lab_experiment_destroy(x);}CHECK(done);
 LabCommand commands[]={
 {.kind=LAB_SET_THERMAL_NODE,.thermal_node={.version=1,.name="fault node",.capacity=3,.initial_temperature=300,.maximum_temperature=400}},
 {.kind=LAB_SET_THERMAL_CONNECTION,.thermal_connection={.a=48,.b=53,.conductance=1}},
 {.kind=LAB_SET_THERMAL_BOUNDARY,.thermal_boundary={.node=48,.type=LAB_THERMAL_HEAT,.power=2}},
 {.kind=LAB_SET_THERMAL_MATERIAL,.id=47,.thermal_material=*lab_thermal_material(lab_project(e),47)},
 {.kind=LAB_SET_THERMAL_COUPLING,.id=52,.thermal_coupling=*lab_thermal_coupling(lab_project(e),52)}};
 for(unsigned k=0;k<sizeof commands/sizeof *commands;k++){done=false;for(long i=0;i<500&&!done;i++){good(lab_begin(e));good(lab_apply(e,&(LabCommand){.kind=LAB_RENAME,.id=9,.name="temporary"}));fail_after=i;LabResult r=lab_apply(e,&commands[k]);fail_after=-1;if(r.code){CHECK(r.code==LAB_OOM&&!lab_in_transaction(e));CHECK(!strcmp(lab_entity(lab_project(e),9)->name,"Arm"));faults++;}else{done=true;good(lab_rollback(e));}good(lab_validate(lab_project(e)));}CHECK(done);}
 good(lab_save(e,"build/thermal-fault.lab"));uint64_t revision=lab_project_revision(lab_project(e));done=false;
 for(long i=0;i<1000&&!done;i++){fail_after=i;LabResult r=lab_load(e,"build/thermal-fault.lab");fail_after=-1;if(r.code){CHECK(r.code==LAB_OOM&&lab_project_revision(lab_project(e))==revision);faults++;}else done=true;}CHECK(done);
 LabExperiment *x=NULL;good(lab_experiment_create(lab_project(e),1,&x));for(unsigned i=0;i<255;i++)good(lab_experiment_step(x));double time=lab_simulation_diagnostics(lab_experiment_runtime(x))->time;fail_after=0;LabResult r=lab_experiment_step(x);fail_after=-1;CHECK(r.code==LAB_OOM&&lab_simulation_diagnostics(lab_experiment_runtime(x))->time==time);good(lab_experiment_step(x));faults++;good(lab_experiment_finish(x));done=false;
 for(long i=0;i<200&&!done;i++){fail_after=i;r=lab_experiment_store(x,"build/thermal-fault.lab");fail_after=-1;if(r.code){CHECK(r.code==LAB_OOM||r.code==LAB_IO);faults++;}else done=true;CHECK(lab_experiment_complete(x));}CHECK(done);lab_experiment_destroy(x);lab_editor_destroy(e);
}
static void mutations(void){
 LabEditor *e=fixture();good(lab_save(e,"build/thermal-fuzz.lab"));FILE *f=fopen("build/thermal-fuzz.lab/manifest","rb");CHECK(f);char bytes[32768],copy[32768];size_t n=fread(bytes,1,sizeof bytes-1,f);bytes[n]=0;fclose(f);char *start=strstr(bytes,"THERMAL_MATERIAL ");CHECK(start);size_t offset=(size_t)(start-bytes);unsigned rng=89,rejected=0;
 for(unsigned i=0;i<512;i++){memcpy(copy,bytes,n);rng=1664525*rng+1013904223;size_t at=offset+rng%(n-offset);rng=1664525*rng+1013904223;copy[at]=(char)(rng>>24);f=fopen("build/thermal-fuzz.lab/manifest","wb");CHECK(f&&fwrite(copy,1,n,f)==n&&!fclose(f));uint64_t revision=lab_project_revision(lab_project(e));LabResult r=lab_load(e,"build/thermal-fuzz.lab");if(r.code){rejected++;CHECK(lab_project_revision(lab_project(e))==revision);}else good(lab_validate(lab_project(e)));}CHECK(rejected>350);printf("Thermal v5 mutations: 512 / %u rejected cleanly\n",rejected);lab_editor_destroy(e);
}
static void failed_step(void){LabEditor *e=fixture();LabThermalRuntime *t=NULL;good(lab_thermal_create(lab_project(e),&t));LabThermalState before=*lab_thermal_state(t,48);double energy[]={NAN,0,0};CHECK(lab_thermal_step(t,.1,energy,3).code==LAB_INVALID);CHECK(!memcmp(&before,lab_thermal_state(t,48),sizeof before));energy[0]=-1e12;CHECK(lab_thermal_step(t,.1,energy,3).code!=LAB_OK);CHECK(!memcmp(&before,lab_thermal_state(t,48),sizeof before));good(lab_thermal_step(t,.1,NULL,0));lab_thermal_destroy(t);lab_editor_destroy(e);}
static void nonconvergence(void){LabEditor *e=fixture();LabThermalSettings cfg=*lab_thermal_settings_at(lab_project(e),0);cfg.iterations=1;cfg.tolerance=1e-13;good(lab_apply(e,&(LabCommand){.kind=LAB_CONFIGURE_THERMAL,.id=cfg.id,.thermal_settings=cfg}));LabThermalRuntime *t=NULL;good(lab_thermal_create(lab_project(e),&t));LabThermalState before=*lab_thermal_state(t,48);double energy[]={1,0,1};CHECK(lab_thermal_step(t,.1,energy,3).code==LAB_EVALUATION);CHECK(!memcmp(&before,lab_thermal_state(t,48),sizeof before));CHECK(lab_thermal_diagnostics(t)->steps==0);lab_thermal_destroy(t);lab_editor_destroy(e);}
int main(void){nonconvergence();allocations();mutations();failed_step();printf("PASS thermal fault injection: %u failed allocations; commands/rollback/materials/graph/coupling/solver/experiment/v5 loader\n",faults);return 0;}
