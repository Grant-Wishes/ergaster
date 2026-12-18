#include "lab/experiment.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#define CHECK(x) do{if(!(x)){fprintf(stderr,"FAIL multiphysics %d: %s\n",__LINE__,#x);exit(1);}}while(0)
static void good(LabResult r){if(r.code)fprintf(stderr,"%s\n",r.message);CHECK(!r.code);}
static void command(LabEditor *e,const char *s){char out[8192];good(lab_console(e,s,out,sizeof out));}
static LabEditor *example(const char *path){LabEditor *e=lab_editor_create();CHECK(e);FILE *f=fopen(path,"r");CHECK(f);char line[2048];while(fgets(line,sizeof line,f))if(line[0]!='#'&&line[0]!='\n'&&strncmp(line,"save ",5))command(e,line);CHECK(!ferror(f));fclose(f);return e;}
static LabExperiment *run(LabEditor *e,unsigned steps){LabExperiment *r=NULL;good(lab_experiment_create(lab_project(e),10,&r));size_t history=lab_history_entries(e);for(unsigned i=0;i<steps;i++)good(lab_experiment_step(r));CHECK(lab_history_entries(e)==history);good(lab_experiment_finish(r));return r;}
static size_t channel(LabExperiment *e,LabId id,unsigned kind){for(size_t i=0;i<lab_experiment_channels(e);i++){const LabMeasurementChannel *c=lab_experiment_channel(e,i);if(c->source==id&&c->kind==kind)return i;}CHECK(false);return 0;}
static double final(LabExperiment *e,size_t c){return lab_experiment_value(e,lab_experiment_samples(e)-1,c);}
static void arm(void){
    LabEditor *e=example("examples/controlled-arm.labscript");LabId motor=0,battery=0;for(size_t i=0;i<lab_device_count(lab_project(e));i++){const LabElectricalDevice *d=lab_device_at(lab_project(e),i);if(d->type==LAB_E_MOTOR)motor=d->id;if(d->type==LAB_E_BATTERY)battery=d->id;}
    LabExperiment *a=run(e,6000);const LabSimulationInstance *s=lab_experiment_simulation(a);const LabJointState *joint=lab_simulation_joint_at(s,0);double mass=lab_simulation_body(s,15)->mass.mass,inertia=lab_simulation_body(s,15)->mass.inertia[4];
    size_t current=channel(a,motor,111),speed=channel(a,motor,115);double old_current=final(a,current);uint64_t rev=lab_experiment_revision(a);
    printf("controlled arm: angle %.9g rad / speed %.9g / mass %.9g / I %.9g A\n",joint->position,joint->velocity,mass,old_current);CHECK(isfinite(joint->position));CHECK(fabs(joint->position-.3)<.12);
    CHECK(lab_experiment_step(a).code!=LAB_OK);
    command(e,"param.set 9 arm_length length \"400 mm\"");LabExperiment *b=run(e,1000);CHECK(lab_experiment_revision(b)!=rev);CHECK(lab_simulation_body(lab_experiment_simulation(b),15)->mass.mass>mass*1.3);CHECK(lab_simulation_body(lab_experiment_simulation(b),15)->mass.inertia[4]>inertia);CHECK(final(a,current)==old_current);CHECK(fabs(final(b,current)-old_current)>1e-4);
    LabExperimentComparison comparison;good(lab_experiment_compare(a,b,current,channel(b,motor,111),&comparison));printf("CAD arm edit: mass %.9g -> %.9g kg, current final difference %.9g A\n",mass,lab_simulation_body(lab_experiment_simulation(b),15)->mass.mass,comparison.final_difference);
    char cmd[128];snprintf(cmd,sizeof cmd,"e.param %llu resistance 1",(unsigned long long)battery);command(e,cmd);snprintf(cmd,sizeof cmd,"e.param %llu voltage 9",(unsigned long long)battery);command(e,cmd);LabExperiment *c=run(e,1000);LabChannelStatistics vb,vc;good(lab_experiment_statistics(b,channel(b,battery,110),&vb));good(lab_experiment_statistics(c,channel(c,battery,110),&vc));printf("battery voltage/resistance edit: RMS bus %.9g -> %.9g V\n",vb.rms,vc.rms);CHECK(fabs(vc.rms-vb.rms)>.01);CHECK(final(a,current)==old_current);
    char directory[128],path[200];snprintf(directory,sizeof directory,"build/multiphysics-%ld.lab",(long)getpid());good(lab_save(e,directory));good(lab_experiment_store(a,directory));
    snprintf(path,sizeof path,"%s/runs/%06llu",directory,(unsigned long long)lab_experiment_id(a));
    LabExperiment *stored=NULL;good(lab_experiment_load(path,&stored));CHECK(final(stored,current)==old_current);CHECK(lab_experiment_revision(stored)==rev);lab_experiment_destroy(stored);
    LabEditor *loaded=lab_editor_create();CHECK(loaded);good(lab_load(loaded,directory));CHECK(lab_device(lab_project(loaded),motor));CHECK(lab_controller_count(lab_project(loaded))==1);CHECK(lab_sensor_count(lab_project(loaded))==2);
    CHECK(isfinite(final(a,speed)));lab_editor_destroy(loaded);lab_experiment_destroy(a);lab_experiment_destroy(b);lab_experiment_destroy(c);lab_editor_destroy(e);
}
static void rover(void){LabEditor *e=example("examples/two-wheel-rover.labscript");LabExperiment *a=run(e,2000);const LabSimulationInstance *s=lab_experiment_simulation(a);const LabBodyState *chassis=lab_simulation_body(s,7);const LabSimulationDiagnostics *d=lab_simulation_diagnostics(s);printf("rover: chassis (%.6g %.6g %.6g), speeds %.6g %.6g rad/s, penetration %.6g, joint error %.6g\n",chassis->position.x,chassis->position.y,chassis->position.z,lab_simulation_joint_at(s,0)->velocity,lab_simulation_joint_at(s,1)->velocity,d->maximum_penetration,d->maximum_joint_error);CHECK(hypot(chassis->position.x,chassis->position.y)>.01);CHECK(d->maximum_joint_error<.03);CHECK(d->maximum_penetration<.03);CHECK(lab_mixed_event_count(lab_simulation_mixed(s))>4000);lab_experiment_destroy(a);lab_editor_destroy(e);}
int main(void){setvbuf(stdout,NULL,_IONBF,0);arm();rover();puts("PASS multiphysics acceptance: controlled arm, CAD mass/inertia rerun, battery sag rerun, immutable cross-domain experiments, v4, driven rover ground contacts");return 0;}
