#include "lab/job.h"
#include "lab/dependency.h"
#include "lab/evaluate.h"
#include "lab/nonlinear.h"
#include "lab/platform.h"
#include "lab/stop.h"
#include "lab/structural.h"
#include "lab/thermal_fem.h"
#include "lab/verification.h"
#include "internal.h"
#include <math.h>
#include <pthread.h>
#include <signal.h>
#include <stdatomic.h>
#include <stdlib.h>
#include <string.h>

/* Phase 24B-E. See job.h for the contract and docs/ASYNC_SOLVES.md for the audit behind it. Everything a worker touches is either its own (the snapshot, the CAD cache, the result it is building)
   or an atomic of the job; the only thread-local is the pointer that lets a solver report its stage without a parameter through forty signatures. */
struct LabJob {
 uint64_t id;LabJobKind kind;LabJobRequest request;
 LabEditor *snapshot;                  /* owned by the job until the worker ends, then freed by the worker */
 uint64_t revision,definition_hash,dependency;bool dependency_known;
 pthread_t thread;bool thread_started,joined,reaped;
 pthread_mutex_t mutex;                /* guards `result` and `error` against the taker */
 void *result;LabResult error;bool taken;
 _Atomic int state;                    /* LabJobState; the release store that ends a job is the publication of result and error */
 _Atomic bool cancel,timed_out;
 _Atomic int phase;_Atomic double done,total,fraction,started_at,finished_at;_Atomic unsigned level,levels,polls;
 double deadline_at;                   /* written before the thread exists */
 struct LabJob *next;
 struct LabJobs *owner;
};
struct LabJobs {
 pthread_mutex_t mutex;                /* the list; held for the short moments of a lookup or an insertion */
 struct LabJob *head,*tail;
 uint64_t next_id;unsigned max_running,running;size_t count;
};
static _Thread_local struct LabJob *current_job;
static _Atomic(LabJobHook) hook_function;
static _Atomic(void *) hook_user;
void lab_job_set_hook(LabJobHook hook,void *user){atomic_store(&hook_user,user);atomic_store(&hook_function,hook);}

const char *lab_job_kind_name(LabJobKind k){static const char *n[]={"structural","verification","thermal_fem"};return (unsigned)k<LAB_JOB_KINDS?n[k]:"unknown";}
const char *lab_job_state_name(LabJobState s){static const char *n[]={"QUEUED","RUNNING","SUCCEEDED","FAILED","CANCELLED"};return (unsigned)s<5?n[s]:"UNKNOWN";}
const char *lab_progress_phase_name(LabProgressPhase p){static const char *n[]={"queued","start","mesh","assemble","solve","recover","level","finish"};return (unsigned)p<LAB_PHASE_COUNT?n[p]:"unknown";}

void lab_progress_report(LabProgressPhase phase,double done,double total){
 struct LabJob *job=current_job;if(!job)return;
 atomic_store_explicit(&job->phase,(int)phase,memory_order_relaxed);atomic_store_explicit(&job->done,done,memory_order_relaxed);atomic_store_explicit(&job->total,total,memory_order_relaxed);
 if(phase==LAB_PHASE_LEVEL){atomic_store_explicit(&job->level,(unsigned)fmin(done+1,total),memory_order_relaxed);atomic_store_explicit(&job->levels,(unsigned)total,memory_order_relaxed);}   /* done = levels finished so far; level = the one now starting, 1-based */
 LabJobHook hook=atomic_load(&hook_function);if(hook)hook(atomic_load(&hook_user),job->id,phase);
}

/* the cooperative stop the solvers poll: a request, or the deadline of the job */
static bool should_stop(void *user){
 struct LabJob *job=user;atomic_fetch_add_explicit(&job->polls,1,memory_order_relaxed);
 if(atomic_load_explicit(&job->cancel,memory_order_acquire))return true;
 if(job->deadline_at>0&&lab_monotonic_seconds()>job->deadline_at){atomic_store(&job->timed_out,true);return true;}
 return false;
}
static void on_increment(void *user,const LabNonlinearIncrement *increment){(void)user;lab_progress_report(LAB_PHASE_SOLVE,increment->progress,1.0);}

static void *worker(void *argument){
 struct LabJob *job=argument;current_job=job;lab_stop_install(should_stop,job);
 atomic_store(&job->started_at,lab_monotonic_seconds());
 if(job->request.timeout_seconds>0)job->deadline_at=lab_monotonic_seconds()+job->request.timeout_seconds;
 lab_structural_set_thread_budget(job->request.memory_budget_bytes);
 const LabProject *p=lab_project(job->snapshot);void *result=NULL;LabResult status=lab_result(LAB_OK,job->request.id,"job complete");
 lab_progress_report(LAB_PHASE_START,0,1);
 if(atomic_load(&job->cancel))status=lab_result(LAB_CANCELLED,job->request.id,"cancelled before it started");
 else switch(job->kind){
 case LAB_JOB_STRUCTURAL:{
  LabCadCache *cad=lab_cad_cache_create();
  status=cad?lab_structural_solve_job(p,cad,job->request.id,job->request.backend,should_stop,job,on_increment,job,(LabStructuralResult**)&result):lab_result(LAB_OOM,job->request.id,"CAD cache");
  lab_cad_cache_destroy(cad);break;}
 case LAB_JOB_VERIFICATION:
  status=lab_verification_execute_compute(p,job->request.id,should_stop,job,job->request.step_budget?job->request.step_budget:1000000,job->request.backend,(LabVerificationResult**)&result);break;
 case LAB_JOB_THERMAL_FEM:{
  LabCadCache *cad=lab_cad_cache_create();
  status=cad?lab_thermal_fem_solve_controlled(p,cad,job->request.id,job->request.backend,should_stop,job,(LabThermalFemResult**)&result):lab_result(LAB_OOM,job->request.id,"CAD cache");
  lab_cad_cache_destroy(cad);break;}
 default:status=lab_result(LAB_INVALID,job->request.id,"unknown job kind");
 }
 /* a stop that arrived after the last poll still wins: a cancelled job publishes nothing */
 LabJobState final=LAB_JOB_SUCCEEDED;
 if(status.code){final=atomic_load(&job->timed_out)?LAB_JOB_FAILED:(status.code==LAB_CANCELLED||atomic_load(&job->cancel))?LAB_JOB_CANCELLED:LAB_JOB_FAILED;if(atomic_load(&job->timed_out))snprintf(status.message,sizeof status.message,"deadline of %.6g s exceeded",job->request.timeout_seconds);}
 else if(atomic_load_explicit(&job->cancel,memory_order_acquire)&&!result)final=LAB_JOB_CANCELLED;
 if(final!=LAB_JOB_SUCCEEDED&&result){
  if(job->kind==LAB_JOB_STRUCTURAL)lab_structural_result_destroy(result);
  else if(job->kind==LAB_JOB_VERIFICATION)lab_verification_destroy(result);
  else lab_thermal_fem_destroy(result);
  result=NULL;
 }
 lab_editor_destroy(job->snapshot);job->snapshot=NULL;lab_structural_set_thread_budget(0);
 lab_progress_report(LAB_PHASE_FINISH,1,1);
 current_job=NULL;lab_stop_install(NULL,NULL);
 pthread_mutex_lock(&job->mutex);job->result=result;job->error=status;pthread_mutex_unlock(&job->mutex);
 atomic_store(&job->finished_at,lab_monotonic_seconds());
 atomic_store_explicit(&job->state,(int)final,memory_order_release);   /* publication: the last write of the worker */
 return NULL;
}

static bool spawn(struct LabJob *job){
 /* every signal blocked while the thread is created, so that the new thread inherits a mask that leaves SIGTERM / SIGINT to the thread that polls the socket */
 sigset_t all,old;sigfillset(&all);pthread_sigmask(SIG_SETMASK,&all,&old);
 int rc=pthread_create(&job->thread,NULL,worker,job);
 pthread_sigmask(SIG_SETMASK,&old,NULL);
 if(rc)return false;
 job->thread_started=true;atomic_store(&job->state,LAB_JOB_RUNNING);job->owner->running++;
 return true;
}
LabJobs *lab_jobs_create(unsigned max_running){
 LabJobs *jobs=calloc(1,sizeof *jobs);if(!jobs)return NULL;
 if(pthread_mutex_init(&jobs->mutex,NULL)){free(jobs);return NULL;}
 jobs->max_running=max_running?max_running:1;jobs->next_id=1;return jobs;
}
static struct LabJob *find(LabJobs *jobs,uint64_t id){
 pthread_mutex_lock(&jobs->mutex);struct LabJob *job=jobs->head;while(job&&job->id!=id)job=job->next;pthread_mutex_unlock(&jobs->mutex);return job;
}
unsigned lab_jobs_poll(LabJobs *jobs){
 if(!jobs)return 0;
 unsigned ended=0;
 for(struct LabJob *job=jobs->head;job;job=job->next){
  LabJobState state=(LabJobState)atomic_load_explicit(&job->state,memory_order_acquire);
  if(job->thread_started&&!job->joined&&state>=LAB_JOB_SUCCEEDED){pthread_join(job->thread,NULL);job->joined=true;jobs->running--;}
  if(job->joined&&!job->reaped){job->reaped=true;ended++;}
 }
 for(struct LabJob *job=jobs->head;job&&jobs->running<jobs->max_running;job=job->next){
  if(job->thread_started||atomic_load(&job->state)!=LAB_JOB_QUEUED)continue;
  if(!spawn(job)){atomic_store(&job->state,LAB_JOB_FAILED);job->error=lab_result(LAB_OOM,job->request.id,"a worker thread could not be created");lab_editor_destroy(job->snapshot);job->snapshot=NULL;job->joined=job->reaped=true;ended++;}
 }
 return ended;
}
LabResult lab_job_start(LabJobs *jobs,const LabProject *project,const LabJobRequest *request,uint64_t *id){
 if(!jobs||!project||!request||!id||(unsigned)request->kind>=LAB_JOB_KINDS||!request->id||(unsigned)request->backend>LAB_COMPUTE_AUTO)return lab_result(LAB_INVALID,0,"invalid job request");
 if(!(request->timeout_seconds>=0)||!isfinite(request->timeout_seconds)||!(request->memory_budget_bytes>=0))return lab_result(LAB_INVALID,request->id,"invalid job deadline or memory budget");
 switch(request->kind){
 case LAB_JOB_STRUCTURAL:if(!lab_structural_study(project,request->id))return lab_result(LAB_NOT_FOUND,request->id,"structural study not found");break;
 case LAB_JOB_VERIFICATION:if(!lab_verification_study(project,request->id))return lab_result(LAB_NOT_FOUND,request->id,"verification study not found");break;
 default:if(!lab_thermal_fem_study(project,request->id))return lab_result(LAB_NOT_FOUND,request->id,"thermal FEM study not found");
 }
 lab_jobs_poll(jobs);                 /* a slot freed by a worker that has ended is reusable now */
 struct LabJob *job=calloc(1,sizeof *job);if(!job)return lab_result(LAB_OOM,request->id,"job allocation");
 job->snapshot=lab_editor_create();
 if(!job->snapshot||!lab_project_clone(&job->snapshot->project,project)){lab_editor_destroy(job->snapshot);free(job);return lab_result(LAB_OOM,request->id,"definition snapshot");}
 if(pthread_mutex_init(&job->mutex,NULL)){lab_editor_destroy(job->snapshot);free(job);return lab_result(LAB_OOM,request->id,"job mutex");}
 job->kind=request->kind;job->request=*request;job->owner=jobs;job->revision=lab_project_revision(project);job->definition_hash=lab_definition_hash(project);
 {LabDependencyContext *dc=lab_dependency_context_create(project);LabDependency d={0};   /* what the job's own result will depend on (the calling thread: the CAD cache of the context is not shared) */
  if(dc){d=request->kind==LAB_JOB_STRUCTURAL?lab_dependency_structural(dc,request->id):request->kind==LAB_JOB_VERIFICATION?lab_dependency_verification(dc,request->id):lab_dependency_thermal_fem(dc,request->id);lab_dependency_context_destroy(dc);}
  job->dependency=d.hash;job->dependency_known=d.known;}
 /* the budget in force NOW, read on this thread: the worker never reads the environment or the override */
 if(!(job->request.memory_budget_bytes>0))job->request.memory_budget_bytes=lab_structural_memory_budget(NULL);
 atomic_init(&job->state,LAB_JOB_QUEUED);atomic_init(&job->cancel,false);atomic_init(&job->timed_out,false);atomic_init(&job->phase,LAB_PHASE_QUEUED);
 atomic_init(&job->done,0.0);atomic_init(&job->total,0.0);atomic_init(&job->fraction,0.0);atomic_init(&job->started_at,0.0);atomic_init(&job->finished_at,0.0);
 atomic_init(&job->level,0);atomic_init(&job->levels,0);atomic_init(&job->polls,0);
 job->id=jobs->next_id++;
 pthread_mutex_lock(&jobs->mutex);if(jobs->tail)jobs->tail->next=job;else jobs->head=job;jobs->tail=job;jobs->count++;pthread_mutex_unlock(&jobs->mutex);
 if(jobs->running<jobs->max_running&&!spawn(job)){
  /* no thread: the job never existed for the caller; take it back out of the list and free what it holds */
  pthread_mutex_lock(&jobs->mutex);struct LabJob **link=&jobs->head;struct LabJob *before=NULL;
  while(*link&&*link!=job){before=*link;link=&(*link)->next;}
  if(*link){*link=job->next;if(jobs->tail==job)jobs->tail=before;jobs->count--;}
  pthread_mutex_unlock(&jobs->mutex);
  lab_editor_destroy(job->snapshot);pthread_mutex_destroy(&job->mutex);free(job);return lab_result(LAB_OOM,request->id,"a worker thread could not be created");
 }
 *id=job->id;return lab_result(LAB_OK,*id,job->thread_started?"job running":"job queued");
}
bool lab_job_status(LabJobs *jobs,uint64_t id,LabJobStatus *out){
 if(!jobs||!out)return false;
 struct LabJob *job=find(jobs,id);
 if(!job)return false;
 memset(out,0,sizeof *out);out->id=job->id;out->kind=job->kind;out->target=job->request.id;out->revision=job->revision;out->definition_hash=job->definition_hash;out->dependency=job->dependency;out->dependency_known=job->dependency_known;
 LabJobState state=(LabJobState)atomic_load_explicit(&job->state,memory_order_acquire);out->state=state;
 out->phase=(LabProgressPhase)atomic_load_explicit(&job->phase,memory_order_relaxed);out->done=atomic_load_explicit(&job->done,memory_order_relaxed);out->total=atomic_load_explicit(&job->total,memory_order_relaxed);
 out->level=atomic_load_explicit(&job->level,memory_order_relaxed);out->levels=atomic_load_explicit(&job->levels,memory_order_relaxed);out->polls=atomic_load_explicit(&job->polls,memory_order_relaxed);
 out->cancel_requested=atomic_load(&job->cancel);out->deadline_exceeded=atomic_load(&job->timed_out);
 double start=atomic_load(&job->started_at),end=atomic_load(&job->finished_at);
 out->elapsed_seconds=state==LAB_JOB_QUEUED||start==0?0:(state>=LAB_JOB_SUCCEEDED&&end>0?end:lab_monotonic_seconds())-start;
 /* The weights of the stages of one solve (mesh, assemble, solve, recover are what a solver reports). A refinement study is (levels finished + the stage of the current level) / levels: the
    levels are not equal in cost (each finer one takes several times longer than the last), so inside the finest level the bar moves slowly - the honest picture, with the level k of n and the
    liveness counter next to it. Monotone: the largest value ever reported. `level` is the 1-based number of the level in progress. */
 static const double base[LAB_PHASE_COUNT]={0,0.01,0.02,0.15,0.35,0.9,0,0.99},span[LAB_PHASE_COUNT]={0,0.01,0.13,0.2,0.55,0.09,0,0.01};
 double fraction;
 if(state>=LAB_JOB_SUCCEEDED)fraction=state==LAB_JOB_SUCCEEDED?1.0:atomic_load(&job->fraction);
 else{
  double inner=out->phase==LAB_PHASE_LEVEL?0:base[out->phase]+span[out->phase]*(out->total>0?fmin(1,fmax(0,out->done/out->total)):0);
  fraction=out->levels?fmin(1,((double)(out->level>0?out->level-1:0)+inner)/(double)out->levels):inner;
  if(fraction>0.99)fraction=0.99;                  /* 1 is reserved for a job that has ended */
 }
 double seen=atomic_load(&job->fraction);while(fraction>seen&&!atomic_compare_exchange_weak(&job->fraction,&seen,fraction)){}
 out->fraction=fmax(fraction,atomic_load(&job->fraction));
 if(state>=LAB_JOB_SUCCEEDED){pthread_mutex_lock(&job->mutex);out->result=job->error;pthread_mutex_unlock(&job->mutex);}
 else out->result=lab_result(LAB_OK,id,"in progress");
 return true;
}
LabResult lab_job_cancel(LabJobs *jobs,uint64_t id){
 struct LabJob *job=jobs?find(jobs,id):NULL;if(!job)return lab_result(LAB_NOT_FOUND,id,"job not found");
 if((LabJobState)atomic_load(&job->state)>=LAB_JOB_SUCCEEDED)return lab_result(LAB_OK,id,"the job has already ended");
 atomic_store_explicit(&job->cancel,true,memory_order_release);
 /* a queued job never starts */
 LabJobState queued=LAB_JOB_QUEUED;
 if(!job->thread_started&&atomic_compare_exchange_strong(&job->state,(int*)&queued,LAB_JOB_CANCELLED)){
  pthread_mutex_lock(&job->mutex);job->error=lab_result(LAB_CANCELLED,id,"cancelled while queued");pthread_mutex_unlock(&job->mutex);
  lab_editor_destroy(job->snapshot);job->snapshot=NULL;job->joined=job->reaped=true;
 }
 return lab_result(LAB_OK,id,"cancellation requested");
}
LabResult lab_job_take(LabJobs *jobs,uint64_t id,void **result){
 struct LabJob *job=jobs&&result?find(jobs,id):NULL;if(!job)return lab_result(job?LAB_INVALID:LAB_NOT_FOUND,id,job?"missing output":"job not found");
 *result=NULL;LabJobState state=(LabJobState)atomic_load_explicit(&job->state,memory_order_acquire);
 if(state!=LAB_JOB_SUCCEEDED)return lab_result(LAB_CONFLICT,id,state<LAB_JOB_SUCCEEDED?"the job has not ended":"the job ended without a result");
 pthread_mutex_lock(&job->mutex);*result=job->result;job->result=NULL;bool again=job->taken;job->taken=true;pthread_mutex_unlock(&job->mutex);
 if(again||!*result)return lab_result(LAB_CONFLICT,id,"the result was already taken");
 return lab_result(LAB_OK,id,"result taken");
}
size_t lab_jobs_count(const LabJobs *jobs){return jobs?jobs->count:0;}
size_t lab_jobs_running(const LabJobs *jobs){return jobs?jobs->running:0;}
void lab_jobs_destroy(LabJobs *jobs){
 if(!jobs)return;
 for(struct LabJob *job=jobs->head;job;job=job->next)atomic_store_explicit(&job->cancel,true,memory_order_release);
 struct LabJob *job=jobs->head;
 while(job){
  struct LabJob *next=job->next;
  if(job->thread_started&&!job->joined)pthread_join(job->thread,NULL);
  if(job->result){if(job->kind==LAB_JOB_STRUCTURAL)lab_structural_result_destroy(job->result);else if(job->kind==LAB_JOB_VERIFICATION)lab_verification_destroy(job->result);else lab_thermal_fem_destroy(job->result);}
  lab_editor_destroy(job->snapshot);pthread_mutex_destroy(&job->mutex);free(job);job=next;
 }
 pthread_mutex_destroy(&jobs->mutex);free(jobs);
}
