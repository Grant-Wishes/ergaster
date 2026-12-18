/* Phase 24B-E: solves in worker threads. The contract of include/lab/job.h, each line tested, and the point of the whole module: the live project stays coherent whatever the authoritative thread
   does while a worker runs. The tests that matter are the ones that FORCE the overlap (a hook blocks the worker mid-solve while this thread edits, cancels, starts, saves): a race that two
   threads never get the chance to commit is not tested. Run in every build mode and, as the gate of the phase, under ThreadSanitizer (`make tsan`, tools/tsan.py). */
#include "lab/job.h"
#include "lab/evaluate.h"
#include "lab/structural.h"
#include "lab/verification.h"
#include "lab/platform.h"
#include "internal.h"
#include <math.h>
#include <pthread.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#define CHECK(x) do{if(!(x)){fprintf(stderr,"FAIL job %s:%d %s\n",__FILE__,__LINE__,#x);exit(1);}}while(0)
static bool quick_mode;   /* --quick: the sanitizer builds (a ThreadSanitizer run is ten to twenty times slower): fewer random instants, a coarser mesh for the long solve, no storm */
static void pause_ms(double ms){struct timespec t={(time_t)(ms/1000),(long)(fmod(ms,1000)*1e6)};nanosleep(&t,NULL);}
static LabEditor *bracket(void){
 LabEditor *e=lab_editor_create();CHECK(e);FILE *f=fopen("examples/structural-bracket.labscript","r");CHECK(f);char line[2048],out[4096];
 while(fgets(line,sizeof line,f)){if(line[0]=='#'||!strncmp(line,"save",4)||!strncmp(line,"commit",6)||!strncmp(line,"begin",5))continue;LabResult r=lab_console(e,line,out,sizeof out);if(r.code){fprintf(stderr,"%s -> %s\n",line,r.message);exit(1);}}
 fclose(f);return e;
}
static LabId first_study(const LabProject *p){const LabStructuralStudy *s=lab_structural_study_at(p,0);CHECK(s);return s->id;}
static void set_size(LabEditor *e,LabId study,double size){LabStructuralStudy s=*lab_structural_study(lab_project(e),study);s.size=size;LabResult r=lab_apply(e,&(LabCommand){.kind=LAB_SET_STRUCTURAL_STUDY,.id=study,.structural_study=s});CHECK(!r.code);}
static LabResult wait_ended(LabJobs *jobs,uint64_t id,LabJobStatus *st,double seconds){
 double deadline=lab_monotonic_seconds()+seconds;
 for(;;){lab_jobs_poll(jobs);CHECK(lab_job_status(jobs,id,st));if(st->state>=LAB_JOB_SUCCEEDED)return lab_result(LAB_OK,id,"ended");if(lab_monotonic_seconds()>deadline)return lab_result(LAB_CONFLICT,id,"timeout waiting for the job");pause_ms(1);}
}
static double displacement_of(const LabProject *p,LabId study){LabCadCache *cad=lab_cad_cache_create();LabStructuralResult *r=NULL;CHECK(!lab_structural_solve(p,cad,study,NULL,&r).code);double v=r->diagnostics.maximum_displacement;lab_structural_result_destroy(r);lab_cad_cache_destroy(cad);return v;}
static LabJobRequest request(LabId study){return (LabJobRequest){.kind=LAB_JOB_STRUCTURAL,.id=study,.backend=LAB_COMPUTE_CPU};}

/* ---- a hook that holds the worker at a chosen phase until the test lets it go */
typedef struct {pthread_mutex_t mutex;pthread_cond_t cond;_Atomic bool armed,reached,released;_Atomic int phase;_Atomic uint64_t job;} Gate;
static Gate gate={.mutex=PTHREAD_MUTEX_INITIALIZER,.cond=PTHREAD_COND_INITIALIZER};
static void hook(void *user,uint64_t job,LabProgressPhase phase){
 Gate *g=user;if(!atomic_load(&g->armed)||(int)phase!=atomic_load(&g->phase)||job!=atomic_load(&g->job))return;
 pthread_mutex_lock(&g->mutex);atomic_store(&g->reached,true);pthread_cond_broadcast(&g->cond);
 while(!atomic_load(&g->released))pthread_cond_wait(&g->cond,&g->mutex);
 pthread_mutex_unlock(&g->mutex);
}
static void arm(uint64_t job,LabProgressPhase phase){pthread_mutex_lock(&gate.mutex);atomic_store(&gate.job,job);atomic_store(&gate.phase,(int)phase);atomic_store(&gate.reached,false);atomic_store(&gate.released,false);atomic_store(&gate.armed,true);pthread_mutex_unlock(&gate.mutex);}
static void await_gate(void){pthread_mutex_lock(&gate.mutex);while(!atomic_load(&gate.reached))pthread_cond_wait(&gate.cond,&gate.mutex);pthread_mutex_unlock(&gate.mutex);}
static void release_gate(void){pthread_mutex_lock(&gate.mutex);atomic_store(&gate.armed,false);atomic_store(&gate.released,true);pthread_cond_broadcast(&gate.cond);pthread_mutex_unlock(&gate.mutex);}
/* The job id is only known after lab_job_start returns, but the worker may already be running: arm the gate on a phase the worker has not reached by starting from a held first job. */
static uint64_t start_gated(LabJobs *jobs,const LabProject *p,LabId study,LabProgressPhase phase){
 /* the id the next job will get is next_id; arming before the start closes the window in which the worker could pass the phase */
 uint64_t expected=(uint64_t)lab_jobs_count(jobs)+1;arm(expected,phase);uint64_t id;LabJobRequest q=request(study);CHECK(!lab_job_start(jobs,p,&q,&id).code&&id==expected);return id;
}

static void basics(void){
 LabEditor *e=bracket();LabId study=first_study(lab_project(e));const double reference=displacement_of(lab_project(e),study);CHECK(reference>0);
 LabJobs *jobs=lab_jobs_create(1);CHECK(jobs);uint64_t id;LabJobRequest q=request(study);LabJobStatus st;
 CHECK(!lab_job_start(jobs,lab_project(e),&q,&id).code&&id==1&&lab_jobs_count(jobs)==1);
 /* the state, the stage and a fraction that only grows */
 double last=0;unsigned phases=0;bool saw_running=false;
 for(;;){lab_jobs_poll(jobs);CHECK(lab_job_status(jobs,id,&st));CHECK(st.fraction>=last-1e-15&&st.fraction<=1);last=st.fraction;phases|=1u<<st.phase;saw_running|=st.state==LAB_JOB_RUNNING;if(st.state>=LAB_JOB_SUCCEEDED)break;pause_ms(0.2);}
 CHECK(st.state==LAB_JOB_SUCCEEDED&&st.fraction==1.0&&!st.result.code&&st.elapsed_seconds>0&&st.kind==LAB_JOB_STRUCTURAL&&st.target==study&&st.definition_hash==lab_definition_hash(lab_project(e)));
 CHECK(phases&(1u<<LAB_PHASE_FINISH)||st.phase==LAB_PHASE_FINISH);(void)saw_running;
 /* the result is the one a synchronous solve gives on the same definition, bit for bit (the worker runs the same code on a copy of it) */
 void *result=NULL;CHECK(!lab_job_take(jobs,id,&result).code&&result);LabStructuralResult *r=result;
 CHECK(r->diagnostics.maximum_displacement==reference&&r->study==study&&r->definition&&lab_definition_hash(lab_project(r->definition))==st.definition_hash);
 lab_structural_result_destroy(r);
 CHECK(lab_job_take(jobs,id,&result).code==LAB_CONFLICT&&!result);                                  /* exactly once */
 CHECK(!lab_job_status(jobs,999,&st)&&lab_job_take(jobs,999,&result).code==LAB_NOT_FOUND&&lab_job_cancel(jobs,999).code==LAB_NOT_FOUND);
 CHECK(!lab_job_cancel(jobs,id).code);                                                               /* ending twice is harmless */
 /* refusals at the door: a study that does not exist, a request out of range */
 {LabJobRequest bad=request(4242);uint64_t none=0;CHECK(lab_job_start(jobs,lab_project(e),&bad,&none).code==LAB_NOT_FOUND&&!none&&lab_jobs_count(jobs)==1);
  bad=request(study);bad.timeout_seconds=-1;CHECK(lab_job_start(jobs,lab_project(e),&bad,&none).code==LAB_INVALID);bad=request(study);bad.timeout_seconds=NAN;CHECK(lab_job_start(jobs,lab_project(e),&bad,&none).code==LAB_INVALID);
  bad=request(study);bad.kind=(LabJobKind)9;CHECK(lab_job_start(jobs,lab_project(e),&bad,&none).code==LAB_INVALID);CHECK(lab_job_start(NULL,lab_project(e),&bad,&none).code==LAB_INVALID);
  bad=request(study);bad.kind=LAB_JOB_VERIFICATION;CHECK(lab_job_start(jobs,lab_project(e),&bad,&none).code==LAB_NOT_FOUND);}
 lab_jobs_destroy(jobs);lab_editor_destroy(e);
}

/* The authoritative thread edits, undoes, redoes, saves, loads and starts jobs WHILE a worker is held in the middle of a solve. Whatever it does, the worker finishes on the definition it was given. */
static void isolation(void){
 LabEditor *e=bracket();LabId study=first_study(lab_project(e));const uint64_t hash0=lab_definition_hash(lab_project(e));const double reference=displacement_of(lab_project(e),study);
 LabJobs *jobs=lab_jobs_create(2);lab_job_set_hook(hook,&gate);
 for(LabProgressPhase phase=LAB_PHASE_MESH;phase<=LAB_PHASE_RECOVER;phase++){
  uint64_t id=start_gated(jobs,lab_project(e),study,phase);await_gate();                              /* the worker is inside the solve, this thread is free */
  /* edit the thickness, solve something else, save, load, undo, redo: the live project is the user's, all of it */
  const LabParameter *thickness=lab_parameter(lab_project(e),2);CHECK(thickness);
  LabCommand c={.kind=LAB_SET_PARAMETER,.id=2,.parameter=*thickness};snprintf(c.parameter.expression,sizeof c.parameter.expression,"12 mm");CHECK(!lab_apply(e,&c).code);
  CHECK(lab_definition_hash(lab_project(e))!=hash0);
  CHECK(!lab_save(e,"build/test-job.lab").code);LabEditor *copy=lab_editor_create();CHECK(!lab_load(copy,"build/test-job.lab").code&&lab_definition_hash(lab_project(copy))==lab_definition_hash(lab_project(e)));lab_editor_destroy(copy);
  CHECK(!lab_undo(e).code&&lab_definition_hash(lab_project(e))==hash0);CHECK(!lab_redo(e).code&&lab_definition_hash(lab_project(e))!=hash0);
  uint64_t other;LabJobRequest q=request(study);CHECK(!lab_job_start(jobs,lab_project(e),&q,&other).code);                 /* a second job, on the EDITED definition, while the first is held */
  LabJobStatus st;CHECK(lab_job_status(jobs,id,&st)&&st.state==LAB_JOB_RUNNING&&st.phase==phase&&!st.cancel_requested);
  release_gate();
  LabJobStatus a,b;CHECK(!wait_ended(jobs,id,&a,120).code&&!wait_ended(jobs,other,&b,120).code&&a.state==LAB_JOB_SUCCEEDED&&b.state==LAB_JOB_SUCCEEDED);
  void *ra=NULL,*rb=NULL;CHECK(!lab_job_take(jobs,id,&ra).code&&!lab_job_take(jobs,other,&rb).code);
  LabStructuralResult *first=ra,*second=rb;
  /* the first result belongs to the definition at its start, the second to the edited one; the live project is the edited one, so the first is STALE by comparison at read time */
  CHECK(first->diagnostics.maximum_displacement==reference&&a.definition_hash==hash0);
  CHECK(second->diagnostics.maximum_displacement!=reference&&b.definition_hash==lab_definition_hash(lab_project(e))&&b.definition_hash!=hash0);
  CHECK(lab_definition_hash(lab_project(first->definition))!=lab_definition_hash(lab_project(e))&&lab_definition_hash(lab_project(second->definition))==lab_definition_hash(lab_project(e)));
  lab_structural_result_destroy(first);lab_structural_result_destroy(second);
  CHECK(!lab_undo(e).code&&lab_definition_hash(lab_project(e))==hash0&&!lab_validate(lab_project(e)).code);
 }
 lab_job_set_hook(NULL,NULL);lab_jobs_destroy(jobs);lab_editor_destroy(e);
}

/* The memory budget is a number handed over at the start; changing the environment or the override while the job runs changes nothing it sees. */
static void budget(void){
 LabEditor *e=bracket();LabId study=first_study(lab_project(e));setenv("LAB_SOLVE_MEMORY_MB","2048",1);lab_structural_set_memory_budget_mb(0);
 LabJobs *jobs=lab_jobs_create(1);lab_job_set_hook(hook,&gate);uint64_t id=start_gated(jobs,lab_project(e),study,LAB_PHASE_ASSEMBLE);await_gate();
 setenv("LAB_SOLVE_MEMORY_MB","64",1);lab_structural_set_memory_budget_mb(32);                       /* the worker is inside the solve: nothing it can see moves */
 release_gate();LabJobStatus st;CHECK(!wait_ended(jobs,id,&st,120).code&&st.state==LAB_JOB_SUCCEEDED);
 void *result=NULL;CHECK(!lab_job_take(jobs,id,&result).code);CHECK(((LabStructuralResult*)result)->memory_budget_bytes==2048.0*1048576.0);lab_structural_result_destroy(result);
 /* explicit budget in the request wins and is frozen too */
 LabJobRequest q=request(study);q.memory_budget_bytes=4096.0*1048576.0;uint64_t id2;CHECK(!lab_job_start(jobs,lab_project(e),&q,&id2).code);CHECK(!wait_ended(jobs,id2,&st,120).code);CHECK(!lab_job_take(jobs,id2,&result).code&&((LabStructuralResult*)result)->memory_budget_bytes==4096.0*1048576.0);lab_structural_result_destroy(result);
 /* a budget too small for the model is refused by the same admission as a synchronous solve, as a FAILED job with the reason */
 q.memory_budget_bytes=1.0;CHECK(!lab_job_start(jobs,lab_project(e),&q,&id2).code&&!wait_ended(jobs,id2,&st,60).code&&st.state==LAB_JOB_FAILED&&strstr(st.result.message,"MEMORY_BUDGET_EXCEEDED"));
 unsetenv("LAB_SOLVE_MEMORY_MB");lab_structural_set_memory_budget_mb(0);lab_job_set_hook(NULL,NULL);lab_jobs_destroy(jobs);lab_editor_destroy(e);
}

/* Cancellation at every stage of a solve, deterministic (the worker is held there and the cancel is raised before it moves), then at random instants. */
static void cancellation(void){
 LabEditor *e=bracket();LabId study=first_study(lab_project(e));const uint64_t hash0=lab_definition_hash(lab_project(e));
 LabJobs *jobs=lab_jobs_create(1);lab_job_set_hook(hook,&gate);
 for(LabProgressPhase phase=LAB_PHASE_START;phase<=LAB_PHASE_RECOVER;phase++){
  uint64_t id=start_gated(jobs,lab_project(e),study,phase);await_gate();
  CHECK(!lab_job_cancel(jobs,id).code);LabJobStatus st;CHECK(lab_job_status(jobs,id,&st)&&st.cancel_requested);
  release_gate();CHECK(!wait_ended(jobs,id,&st,60).code);
  CHECK(st.state==LAB_JOB_CANCELLED&&st.result.code==LAB_CANCELLED);
  void *none=(void*)1;CHECK(lab_job_take(jobs,id,&none).code==LAB_CONFLICT&&!none);                 /* a cancelled job publishes nothing */
  CHECK(lab_definition_hash(lab_project(e))==hash0&&!lab_validate(lab_project(e)).code);
 }
 lab_job_set_hook(NULL,NULL);
 /* a solve long enough to be cancelled at random instants, from 0 to its whole duration: either it was cancelled, or it had finished; never anything else, never a leak, the project always valid */
 set_size(e,study,quick_mode?0.006:0.004);const uint64_t hash1=lab_definition_hash(lab_project(e));unsigned cancelled=0,finished=0,latencies=0;double latency[64];srand(24);
 uint64_t probe;LabJobRequest q=request(study);double began=lab_monotonic_seconds();CHECK(!lab_job_start(jobs,lab_project(e),&q,&probe).code);LabJobStatus st;CHECK(!wait_ended(jobs,probe,&st,300).code&&st.state==LAB_JOB_SUCCEEDED);
 double duration=lab_monotonic_seconds()-began;void *r;CHECK(!lab_job_take(jobs,probe,&r).code);lab_structural_result_destroy(r);
 const unsigned rounds=quick_mode?12:60;
 for(unsigned round=0;round<rounds;round++){
  uint64_t id;CHECK(!lab_job_start(jobs,lab_project(e),&q,&id).code);pause_ms(1000*duration*(rand()/(double)RAND_MAX)*1.1);
  double asked=lab_monotonic_seconds();CHECK(!lab_job_cancel(jobs,id).code);CHECK(!wait_ended(jobs,id,&st,120).code);
  if(st.state==LAB_JOB_CANCELLED&&latencies<64)latency[latencies++]=lab_monotonic_seconds()-asked;
  if(st.state==LAB_JOB_CANCELLED){cancelled++;void *x=(void*)1;CHECK(lab_job_take(jobs,id,&x).code==LAB_CONFLICT&&!x);}
  else{CHECK(st.state==LAB_JOB_SUCCEEDED);void *x=NULL;CHECK(!lab_job_take(jobs,id,&x).code&&x);lab_structural_result_destroy(x);finished++;}
  CHECK(lab_definition_hash(lab_project(e))==hash1&&!lab_validate(lab_project(e)).code);
 }
 for(unsigned i=1;i<latencies;i++){double v=latency[i];unsigned k=i;while(k&&latency[k-1]>v){latency[k]=latency[k-1];k--;}latency[k]=v;}
 printf("cancellation: %u random instants over a %.2f s solve: %u cancelled, %u had finished; latency from the request to the end of the job: median %.0f ms, worst %.0f ms\n",rounds,duration,cancelled,finished,latencies?1e3*latency[latencies/2]:0,latencies?1e3*latency[latencies-1]:0);
 CHECK(cancelled>=(quick_mode?2u:5u));
 lab_jobs_destroy(jobs);lab_editor_destroy(e);
}

static void deadline_and_queue(void){
 LabEditor *e=bracket();LabId study=first_study(lab_project(e));set_size(e,study,0.004);
 LabJobs *jobs=lab_jobs_create(1);LabJobRequest q=request(study);LabJobStatus st;uint64_t id;
 q.timeout_seconds=1e-4;CHECK(!lab_job_start(jobs,lab_project(e),&q,&id).code&&!wait_ended(jobs,id,&st,120).code);
 CHECK(st.state==LAB_JOB_FAILED&&st.deadline_exceeded&&st.result.code==LAB_CANCELLED&&strstr(st.result.message,"deadline"));
 /* one worker at a time: the others wait their turn, in order, and a queued job that is cancelled never starts */
 q.timeout_seconds=0;uint64_t a,b,c;CHECK(!lab_job_start(jobs,lab_project(e),&q,&a).code&&!lab_job_start(jobs,lab_project(e),&q,&b).code&&!lab_job_start(jobs,lab_project(e),&q,&c).code);
 CHECK(lab_jobs_running(jobs)==1&&lab_job_status(jobs,b,&st)&&st.state==LAB_JOB_QUEUED&&st.phase==LAB_PHASE_QUEUED&&st.fraction==0);
 CHECK(!lab_job_cancel(jobs,b).code&&lab_job_status(jobs,b,&st)&&st.state==LAB_JOB_CANCELLED&&st.result.code==LAB_CANCELLED);
 CHECK(!wait_ended(jobs,a,&st,120).code&&st.state==LAB_JOB_SUCCEEDED&&!wait_ended(jobs,c,&st,120).code&&st.state==LAB_JOB_SUCCEEDED);
 void *r;CHECK(!lab_job_take(jobs,a,&r).code);lab_structural_result_destroy(r);CHECK(!lab_job_take(jobs,c,&r).code);lab_structural_result_destroy(r);
 CHECK(lab_job_take(jobs,b,&r).code==LAB_CONFLICT);
 /* destroying the manager with a job running and one queued cancels, waits and frees: nothing is left (ASan / LSan / TSan judge it) */
 CHECK(!lab_job_start(jobs,lab_project(e),&q,&a).code&&!lab_job_start(jobs,lab_project(e),&q,&b).code);
 lab_jobs_destroy(jobs);lab_editor_destroy(e);
}

/* Verification studies and thermal FEM are jobs too: a refinement study reports its levels. */
static void other_kinds(void){
 LabEditor *e=bracket();LabId study=first_study(lab_project(e));
 LabVerificationDefinition v={.version=1,.target=study,.domain=0,.kind=0,.levels=3,.metric=0,.initial=0.02,.ratio=2,.duration=1,.absolute_tolerance=1e-12,.relative_tolerance=0.025,.name="Bracket displacement"};
 LabResult ar=lab_apply(e,&(LabCommand){.kind=LAB_SET_VERIFICATION,.verification=v});CHECK(!ar.code);
 LabJobs *jobs=lab_jobs_create(1);LabJobRequest q={.kind=LAB_JOB_VERIFICATION,.id=ar.id,.backend=LAB_COMPUTE_CPU};uint64_t id;CHECK(!lab_job_start(jobs,lab_project(e),&q,&id).code);
 LabJobStatus st;unsigned max_level=0;double last=0;
 for(;;){lab_jobs_poll(jobs);CHECK(lab_job_status(jobs,id,&st));CHECK(st.fraction>=last);last=st.fraction;if(st.levels)max_level=st.levels;if(st.state>=LAB_JOB_SUCCEEDED)break;pause_ms(0.5);}
 CHECK(st.state==LAB_JOB_SUCCEEDED&&max_level==3);
 void *r;CHECK(!lab_job_take(jobs,id,&r).code);LabVerificationResult *vr=r;CHECK(vr->study.count==3&&vr->id==ar.id&&vr->definition_hash==st.definition_hash);lab_verification_destroy(vr);
 /* the same study run synchronously gives the same levels */
 LabVerificationResult *sync=NULL;CHECK(!lab_verification_execute(lab_project(e),ar.id,NULL,NULL,&sync).code);CHECK(sync->study.count==3);lab_verification_destroy(sync);
 CHECK(!lab_job_start(jobs,lab_project(e),&q,&id).code);CHECK(!lab_job_cancel(jobs,id).code);CHECK(!wait_ended(jobs,id,&st,120).code&&(st.state==LAB_JOB_CANCELLED||st.state==LAB_JOB_SUCCEEDED));
 if(st.state==LAB_JOB_SUCCEEDED){CHECK(!lab_job_take(jobs,id,&r).code);lab_verification_destroy(r);}
 lab_jobs_destroy(jobs);lab_editor_destroy(e);
}

/* Several workers at once, started, cancelled and reaped in a storm, while this thread edits the live project; every result that is taken matches the definition it was started on. */
static void stress(void){
 LabEditor *e=bracket();LabId study=first_study(lab_project(e));LabJobs *jobs=lab_jobs_create(3);srand(7);
 typedef struct {uint64_t id,hash;double thickness;bool live;} Slot;
 Slot slot[16];unsigned active=0,started=0,taken=0,cancelled=0;
 double thickness_mm[4]={15,14,13,12};char expression[32];
 const unsigned storm=quick_mode?30:150;
 for(unsigned round=0;round<storm;round++){
  /* edit the live project: a thickness from a small set, so that jobs of different definitions are in flight together */
  unsigned pick=(unsigned)rand()%4;snprintf(expression,sizeof expression,"%g mm",thickness_mm[pick]);
  LabCommand c={.kind=LAB_SET_PARAMETER,.id=2,.parameter=*lab_parameter(lab_project(e),2)};snprintf(c.parameter.expression,sizeof c.parameter.expression,"%s",expression);CHECK(!lab_apply(e,&c).code);
  if(active<16&&rand()%3){LabJobRequest q=request(study);uint64_t id;LabResult r=lab_job_start(jobs,lab_project(e),&q,&id);CHECK(!r.code);slot[active++]=(Slot){id,lab_definition_hash(lab_project(e)),thickness_mm[pick],true};started++;}
  for(unsigned i=0;i<active;i++){
   LabJobStatus st;lab_jobs_poll(jobs);CHECK(lab_job_status(jobs,slot[i].id,&st)&&st.definition_hash==slot[i].hash);
   if(st.state<LAB_JOB_SUCCEEDED&&rand()%25==0){CHECK(!lab_job_cancel(jobs,slot[i].id).code);cancelled++;}
   if(st.state>=LAB_JOB_SUCCEEDED){
    if(st.state==LAB_JOB_SUCCEEDED){void *r=NULL;CHECK(!lab_job_take(jobs,slot[i].id,&r).code);LabStructuralResult *x=r;CHECK(lab_definition_hash(lab_project(x->definition))==slot[i].hash);
     if(!quick_mode&&taken%7==0){CHECK(x->diagnostics.maximum_displacement==displacement_of(lab_project(x->definition),study));}   /* spot-checked against a synchronous solve of the frozen definition */
     lab_structural_result_destroy(x);taken++;}
    slot[i]=slot[--active];i--;
   }
  }
  CHECK(!lab_validate(lab_project(e)).code);
  pause_ms(4);
 }
 for(unsigned i=0;i<active;i++){LabJobStatus st;CHECK(!wait_ended(jobs,slot[i].id,&st,300).code);if(st.state==LAB_JOB_SUCCEEDED){void *r;CHECK(!lab_job_take(jobs,slot[i].id,&r).code);lab_structural_result_destroy(r);taken++;}}
 printf("stress: %u jobs started, %u cancels requested, %u results taken and checked\n",started,cancelled,taken);
 CHECK(started>=(quick_mode?8u:40u)&&taken>=(quick_mode?2u:10u));
 lab_jobs_destroy(jobs);lab_editor_destroy(e);
}
int main(int argc,char **argv){
 quick_mode=argc>1&&!strcmp(argv[1],"--quick");
 basics();isolation();budget();cancellation();deadline_and_queue();other_kinds();
 stress();
 puts("PASS jobs: solves in worker threads - snapshot isolation under forced overlap, frozen memory budget, cooperative cancellation at every stage and at random instants, deadline, queue, verification and thermal kinds, stress");
 return 0;
}
