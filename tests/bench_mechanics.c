#include "lab/simulation.h"
#include <stdio.h>
#include <stdlib.h>
#include <time.h>
#include <sys/resource.h>
static double now(void){struct timespec t;clock_gettime(CLOCK_MONOTONIC,&t);return t.tv_sec+t.tv_nsec*1e-9;}
static LabId apply(LabEditor *e,LabCommand c){LabResult r=lab_apply(e,&c);if(r.code){fprintf(stderr,"%s\n",r.message);exit(1);}return r.id;}
static void run(unsigned count,bool stack){LabEditor *e=lab_editor_create();if(!e)exit(1);lab_history_limits(e,0,0);lab_begin(e);LabSimulationSettings cfg=lab_simulation_preset(0);cfg.dt=.001;apply(e,(LabCommand){.kind=LAB_CONFIGURE_SIMULATION,.simulation=cfg});for(unsigned i=0;i<=count;i++){LabId part=apply(e,(LabCommand){.kind=LAB_CREATE,.name="Benchmark",.entity_type=LAB_PART,.box={{1,1,1}}});LabTransform t=lab_transform_identity();if(i){unsigned k=i-1;t.position[0]=(k%10)*1.2;t.position[1]=((k/10)%10)*1.2;t.position[2]=stack?.5+(k/100)*1.001:2+(k/100)*1.2;}apply(e,(LabCommand){.kind=LAB_SET_TRANSFORM,.id=part,.transform=t});LabId body=apply(e,(LabCommand){.kind=LAB_SET_RIGID_BODY,.body={.entity=part,.version=1,.motion=i?LAB_DYNAMIC:LAB_STATIC,.mass_policy=LAB_MASS_MANUAL,.mass=1,.inertia={1./6,1./6,1./6}}});apply(e,(LabCommand){.kind=LAB_SET_COLLIDER,.collider={.body=body,.type=i?LAB_COLLIDER_BOX:LAB_COLLIDER_PLANE,.size={1,1,1}}});}lab_commit(e);LabSimulationInstance *s=NULL;LabResult r=lab_simulation_create(lab_project(e),&s);if(r.code){fprintf(stderr,"%s\n",r.message);exit(1);}double start=now(),broad=0,narrow=0,solver=0;unsigned steps=300;for(unsigned i=0;i<steps;i++){r=lab_simulation_step(s);if(r.code){fprintf(stderr,"%s\n",r.message);exit(1);}const LabSimulationDiagnostics *d=lab_simulation_diagnostics(s);broad+=d->broad_seconds;narrow+=d->narrow_seconds;solver+=d->solver_seconds;}double elapsed=now()-start;const LabSimulationDiagnostics *d=lab_simulation_diagnostics(s);struct rusage usage;getrusage(RUSAGE_SELF,&usage);printf("bodies=%u case=%s steps=%u steps/s=%.3f broad_ms=%.4f narrow_ms=%.4f solver_ms=%.4f contacts=%zu instance_bytes=%zu peak_RSS_host_units=%ld (Linux KiB; macOS bytes)\n",count,stack?"stacked":"separated",steps,steps/elapsed,1000*broad/steps,1000*narrow/steps,1000*solver/steps,d->contacts,d->memory_bytes,usage.ru_maxrss);lab_simulation_destroy(s);lab_editor_destroy(e);}
static void jointed(void) {
    LabEditor *e=lab_editor_create();
    if(!e) exit(1);
    FILE *f=fopen("examples/two-wheel-assembly.labscript","r");
    if(!f) exit(1);
    char line[2048],out[4096];
    while(fgets(line,sizeof line,f)) {
        if(line[0]=='#'||line[0]=='\n') continue;
        LabResult r=lab_console(e,line,out,sizeof out);
        if(r.code) { fprintf(stderr,"%s\n",out); exit(1); }
    }
    fclose(f);
    LabSimulationInstance *s=NULL;
    if(lab_simulation_create(lab_project(e),&s).code) exit(1);
    const unsigned steps=2000;
    double start=now(),broad=0,narrow=0,solver=0;
    for(unsigned i=0;i<steps;i++) {
        LabResult r=lab_simulation_step(s);
        if(r.code) { fprintf(stderr,"%s\n",r.message); exit(1); }
        const LabSimulationDiagnostics *d=lab_simulation_diagnostics(s);
        broad+=d->broad_seconds; narrow+=d->narrow_seconds; solver+=d->solver_seconds;
    }
    double elapsed=now()-start;
    const LabSimulationDiagnostics *d=lab_simulation_diagnostics(s);
    struct rusage usage; getrusage(RUSAGE_SELF,&usage);
    printf("bodies=3 case=jointed-wheels steps=%u steps/s=%.3f broad_ms=%.4f narrow_ms=%.4f solver_ms=%.4f contacts=%zu instance_bytes=%zu peak_RSS_host_units=%ld (Linux KiB; macOS bytes)\n",steps,steps/elapsed,1000*broad/steps,1000*narrow/steps,1000*solver/steps,d->contacts,d->memory_bytes,usage.ru_maxrss);
    lab_simulation_destroy(s); lab_editor_destroy(e);
}
int main(void){run(100,false);run(500,false);run(100,true);run(500,true);jointed();return 0;}
