#include "lab/experiment.h"
#include "lab/spice.h"
#include "lab/model_card.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include <unistd.h>
#include <sys/stat.h>
static long fail_after=-1;static unsigned faults;
void *__real_malloc(size_t);void *__real_calloc(size_t,size_t);void *__real_realloc(void *,size_t);
static bool fail(void){if(fail_after<0)return false;if(fail_after--==0){fail_after=-1;return true;}return false;}
void *__wrap_malloc(size_t n){return fail()?NULL:__real_malloc(n);}void *__wrap_calloc(size_t n,size_t z){return fail()?NULL:__real_calloc(n,z);}void *__wrap_realloc(void *p,size_t n){return fail()?NULL:__real_realloc(p,n);}
#define CHECK(x) do{if(!(x)){fprintf(stderr,"FAIL electrical faults %d: %s\n",__LINE__,#x);exit(1);}}while(0)
static void good(LabResult r){if(r.code)fprintf(stderr,"%s\n",r.message);CHECK(!r.code);}
static LabEditor *fixture(void){LabEditor *e=lab_editor_create();CHECK(e);char out[4096],line[2048];FILE *f=fopen("examples/controlled-arm.labscript","r");CHECK(f);while(fgets(line,sizeof line,f))if(line[0]!='#'&&line[0]!='\n'&&strncmp(line,"save ",5))good(lab_console(e,line,out,sizeof out));fclose(f);return e;}
static void allocation(void){LabEditor *e=fixture();bool done=false;
 for(long i=0;i<600&&!done;i++){LabSimulationInstance *s=NULL;fail_after=i;LabResult r=lab_simulation_create(lab_project(e),&s);fail_after=-1;if(r.code){faults++;CHECK(r.code==LAB_OOM&&!s);}else{done=true;good(lab_simulation_step(s));}lab_simulation_destroy(s);good(lab_validate(lab_project(e)));}CHECK(done);
 done=false;for(long i=0;i<600&&!done;i++){LabExperiment *x=NULL;fail_after=i;LabResult r=lab_experiment_create(lab_project(e),1,&x);fail_after=-1;if(r.code){faults++;CHECK(r.code==LAB_OOM&&!x);}else{done=true;good(lab_experiment_step(x));}lab_experiment_destroy(x);}CHECK(done);
 LabId ctrl=lab_controller_at(lab_project(e),0)->id;LabCommand commands[]={ {.kind=LAB_SET_ENET,.enet={.name="test"}}, {.kind=LAB_SET_DEVICE,.device=lab_device_default(LAB_E_RESISTOR)}, {.kind=LAB_SET_PIN,.pin={.controller=ctrl,.index=7,.type=LAB_PIN_PWM,.high=1,.frequency=1000,.bits=12}}, {.kind=LAB_SET_CONTROLLER,.controller={.version=1,.period=.001,.name="new",.source="s0 = time;"}} };
 for(unsigned k=0;k<4;k++){done=false;for(long i=0;i<200&&!done;i++){good(lab_begin(e));good(lab_apply(e,&(LabCommand){.kind=LAB_RENAME,.id=9,.name="temporary"}));fail_after=i;LabResult r=lab_apply(e,&commands[k]);fail_after=-1;if(r.code){faults++;CHECK(r.code==LAB_OOM&&!lab_in_transaction(e));CHECK(!strcmp(lab_entity(lab_project(e),9)->name,"Arm"));}else{done=true;good(lab_rollback(e));}good(lab_validate(lab_project(e)));}CHECK(done);}
 /* Force a result buffer growth failure before advancing time. */
 LabExperiment *x=NULL;good(lab_experiment_create(lab_project(e),1,&x));for(unsigned i=0;i<255;i++)good(lab_experiment_step(x));uint64_t steps=lab_simulation_diagnostics(lab_experiment_runtime(x))->steps;fail_after=0;LabResult r=lab_experiment_step(x);fail_after=-1;CHECK(r.code==LAB_OOM);CHECK(lab_simulation_diagnostics(lab_experiment_runtime(x))->steps==steps);good(lab_experiment_step(x));faults++;lab_experiment_destroy(x);
 good(lab_save(e,"build/electrical-fault-load.lab"));done=false;uint64_t revision=lab_project_revision(lab_project(e));for(long i=0;i<300&&!done;i++){fail_after=i;r=lab_load(e,"build/electrical-fault-load.lab");fail_after=-1;if(r.code){faults++;CHECK(r.code==LAB_OOM);CHECK(lab_project_revision(lab_project(e))==revision);}else done=true;}CHECK(done);lab_editor_destroy(e);
}
static void event_failure(void){
    LabEditor *e=lab_editor_create();CHECK(e);good(lab_apply(e,&(LabCommand){.kind=LAB_SET_CONTROLLER,.controller={.version=1,.name="queue",.period=.00001,.source="s0 = time;"}}));
    bool done=false;for(long i=0;i<20&&!done;i++){LabMixedSignal *m=NULL;good(lab_mixed_create(lab_project(e),NULL,NULL,&m));fail_after=i;LabResult r=lab_mixed_advance(m,.01);fail_after=-1;if(r.code){CHECK(r.code==LAB_OOM);faults++;good(lab_validate(lab_project(e)));good(lab_mixed_reset(m));good(lab_mixed_advance(m,.01));}else done=true;lab_mixed_destroy(m);}CHECK(done);lab_editor_destroy(e);
}
static void mutation(void){LabEditor *e=fixture();good(lab_save(e,"build/electrical-fuzz.lab"));FILE *f=fopen("build/electrical-fuzz.lab/manifest","rb");CHECK(f);unsigned char bytes[32000],copy[32000];size_t n=fread(bytes,1,sizeof bytes,f);fclose(f);CHECK(n&&n<sizeof bytes);unsigned state=41004,rejected=0;for(unsigned i=0;i<512;i++){memcpy(copy,bytes,n);state=1664525*state+1013904223;size_t at=state%n;state=1664525*state+1013904223;copy[at]=(unsigned char)(state>>24);f=fopen("build/electrical-fuzz.lab/manifest","wb");CHECK(f&&fwrite(copy,1,n,f)==n&&!fclose(f));uint64_t revision=lab_project_revision(lab_project(e));LabResult r=lab_load(e,"build/electrical-fuzz.lab");if(r.code){rejected++;CHECK(lab_project_revision(lab_project(e))==revision);}else good(lab_validate(lab_project(e)));}printf("v4 manifest mutations: 512, rejected %u\n",rejected);CHECK(rejected>350);lab_editor_destroy(e);}
static void writefile(const char *path,const char *text){FILE *f=fopen(path,"w");CHECK(f&&fputs(text,f)>=0&&!fclose(f));}
static void interop(void){
 /* Model-version validation is current behavior, independent of file compatibility. */
 LabEditor *invalid=lab_editor_create();CHECK(invalid);LabCommand unsupported={.kind=LAB_SET_CONTROLLER,.controller={.version=2,.period=.001,.name="Unsupported"}};CHECK(lab_apply(invalid,&unsupported).code==LAB_VERSION);lab_editor_destroy(invalid);
 const char *netlist="Linear fixture\nV1 in 0 DC 10\nR1 in out 1k\nR2 out 0 1k\nC1 out 0 1u IC=0\n.end\n";writefile("build/spice-import.cir",netlist);LabEditor *e=lab_editor_create();CHECK(e);good(lab_spice_import(e,"build/spice-import.cir"));CHECK(lab_history_entries(e)==1);LabCircuit *c=NULL;good(lab_circuit_create(lab_project(e),&c));good(lab_circuit_dc(c));LabId out=0;for(size_t i=0;i<lab_enet_count(lab_project(e));i++)if(!strcmp(lab_enet_at(lab_project(e),i)->name,"out"))out=lab_enet_at(lab_project(e),i)->id;CHECK(fabs(lab_circuit_voltage(c,out)-5)<1e-9);lab_circuit_destroy(c);
 char path[128];snprintf(path,sizeof path,"build/spice-export-%ld.cir",(long)getpid());good(lab_spice_export(lab_project(e),path));CHECK(lab_spice_export(lab_project(e),path).code==LAB_IO);
 FILE *spice=fopen(path,"r");char title[128];CHECK(spice&&fgets(title,sizeof title,spice)&&!fclose(spice));
 CHECK(!strcmp(title,"Ergaster supported electrical models / SI\n"));
 LabEditor *b=lab_editor_create();CHECK(b);good(lab_spice_import(b,path));CHECK(lab_device_count(lab_project(b))==4);lab_editor_destroy(b);good(lab_undo(e));CHECK(!lab_device_count(lab_project(e)));good(lab_redo(e));CHECK(lab_device_count(lab_project(e))==4);lab_editor_destroy(e);
 const char *bad[]={"x\nR1 a 0 1k\nr1 a 0 2k\n.end\n","x\nV1 a 0 5\nQ1 a 0 0 1\n.end\n","x\nR1 a 0 nan\n.end\n","x\nR1 a 0 1foo\n.end\n","x\nR1 a 0 1k\n","x\n.include /etc/passwd\n.end\n"};
 for(unsigned i=0;i<sizeof bad/sizeof bad[0];i++){writefile("build/spice-bad.cir",bad[i]);e=lab_editor_create();CHECK(e);CHECK(lab_spice_import(e,"build/spice-bad.cir").code!=LAB_OK);CHECK(!lab_device_count(lab_project(e))&&!lab_enet_count(lab_project(e)));lab_editor_destroy(e);}
 unsigned rng=32,rejects=0;for(unsigned i=0;i<256;i++){char copy[256];strcpy(copy,netlist);rng=1664525*rng+1013904223;size_t at=15+rng%(strlen(copy)-15);copy[at]=(char)(33+rng%90);writefile("build/spice-bad.cir",copy);e=lab_editor_create();CHECK(e);LabResult r=lab_spice_import(e,"build/spice-bad.cir");if(r.code){rejects++;CHECK(!lab_device_count(lab_project(e)));}else good(lab_validate(lab_project(e)));lab_editor_destroy(e);}printf("SPICE subset: round trip, exclusive export, undo/redo, unsupported rollback; 256 mutations / %u rejected\n",rejects);
 for(size_t i=0;i<lab_model_card_count();i++){const LabModelCard *m=lab_model_card_at(i);CHECK(m&&m->version>=1&&m->version<=4&&lab_model_card(m->name)==m&&strlen(m->equations)>10);}CHECK(!lab_model_card("unknown"));
}

int main(void){setvbuf(stdout,NULL,_IONBF,0);allocation();event_failure();mutation();interop();printf("PASS electrical failure/interop: %u injected allocation failures; model cards; persistence/SPICE fuzz\n",faults);return 0;}
