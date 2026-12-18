#include "lab/task_engine.h"
#include "lab/platform.h"
#include "lab/task_search.h"
#include "lab/result_store.h"
#include "lab/verification.h"
#include "internal.h"
#include "task_internal.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

/* Phase 24C. The deterministic engine: the job evaluator (a point in, verdicts out, on the job module of Phase 24B) and the runner (the search policy of task_search.h driven one step at a time on the
   authoritative thread). Contract in task_engine.h; reasoning in docs/TASK_ENGINE.md. The engine decides nothing by itself: the policy chooses the points from the verdicts, the evaluator produces the
   verdicts through lab_requirement_evaluate on results of exactly the point's definition, the journal records what happened. Nothing here reads the clock to choose a point; the clock only ends a
   run whose time budget is spent. */

/* ====================== the job evaluator ====================== */
#define MAX_NEEDS (LAB_TASK_REQUIREMENTS*LAB_REQUIREMENT_CASES)
#define TIME_FAILURE "TIME_EXHAUSTED"
typedef struct {
 const LabTaskContext *context;
 LabProject point;bool point_ready;uint64_t hash;
 LabTaskNeed need[MAX_NEEDS];uint64_t job[MAX_NEEDS];void *result[MAX_NEEDS];size_t count;
 bool cancel_sent;
} Evaluation;
typedef struct {LabTaskJobEvaluatorOptions options;} JobEvaluator;
static void evaluation_free(Evaluation *e){
 if(!e)return;
 for(size_t i=0;i<e->count;i++)if(e->result[i])lab_verification_destroy(e->result[i]);
 if(e->point_ready)lab_project_free(&e->point);
 free(e);
}
static LabResult job_begin(void *user,const LabTaskContext *context,const size_t *k,double seconds_left,void **handle){
 JobEvaluator *je=user;Evaluation *e=calloc(1,sizeof *e);if(!e)return lab_result(LAB_OOM,0,"evaluation allocation");
 e->context=context;
 LabResult r=lab_task_context_materialize(context,k,&e->point);if(r.code){evaluation_free(e);return r;}
 e->point_ready=true;e->hash=lab_definition_hash(&e->point);
 e->count=lab_task_context_needs(context,e->need,MAX_NEEDS);
 for(size_t i=0;i<e->count;i++){
  LabJobRequest request={.kind=e->need[i].kind,.id=e->need[i].id,.backend=je->options.backend,.timeout_seconds=seconds_left>0?seconds_left:0,.memory_budget_bytes=je->options.memory_budget_bytes};
  r=lab_job_start(je->options.jobs,&e->point,&request,&e->job[i]);
  if(r.code){for(size_t j=0;j<i;j++)(void)lab_job_cancel(je->options.jobs,e->job[j]);e->count=i;evaluation_free(e);return r;}
 }
 *handle=e;return lab_result(LAB_OK,0,"evaluation started");
}
static bool found_lookup(void *user,LabId study,LabId evidence,LabRequirementSource *out){
 const Evaluation *e=user;memset(out,0,sizeof *out);
 if(!evidence)return false;
 for(size_t i=0;i<e->count;i++){
  const LabVerificationResult *v=e->result[i];
  if(v&&v->id==evidence&&v->study.target==study&&v->definition_hash==e->hash){out->evidence=v;return true;}   /* only a result of exactly this point's definition */
 }
 return false;
}
static bool job_poll(void *user,void *handle,LabRequirementOutcome outcomes[LAB_TASK_REQUIREMENTS],char *failure,size_t capacity,bool *cancelled){
 JobEvaluator *je=user;Evaluation *e=handle;LabJobs *jobs=je->options.jobs;
 lab_jobs_poll(jobs);
 bool all_ended=true,any_bad=false,any_cancelled=false,deadline=false;char message[160]="";
 for(size_t i=0;i<e->count;i++){
  LabJobStatus st;if(!lab_job_status(jobs,e->job[i],&st)){any_bad=true;snprintf(message,sizeof message,"a job of the evaluation vanished");continue;}
  if(st.state<LAB_JOB_SUCCEEDED){all_ended=false;continue;}
  if(st.state==LAB_JOB_FAILED){any_bad=true;deadline|=st.deadline_exceeded;if(!message[0])snprintf(message,sizeof message,"study %llu: %.120s",(unsigned long long)st.target,st.result.message);}
  if(st.state==LAB_JOB_CANCELLED)any_cancelled=true;
 }
 if((any_bad||any_cancelled||e->cancel_sent)&&!all_ended){   /* an evaluation that cannot complete: stop the rest of its jobs at once */
  for(size_t i=0;i<e->count;i++)(void)lab_job_cancel(jobs,e->job[i]);
  return false;
 }
 if(!all_ended)return false;
 *cancelled=false;failure[0]=0;
 if(any_bad){snprintf(failure,capacity,"%s",deadline?TIME_FAILURE:message);return true;}
 if(any_cancelled||e->cancel_sent){*cancelled=true;return true;}
 for(size_t i=0;i<e->count;i++){
  void *result=NULL;LabResult t=lab_job_take(jobs,e->job[i],&result);
  if(t.code||!result){snprintf(failure,capacity,"the result of a job could not be taken: %.100s",t.message);return true;}
  e->result[i]=result;
 }
 LabResult judged=lab_task_context_judge(e->context,&e->point,found_lookup,e,outcomes);
 if(judged.code)snprintf(failure,capacity,"the verdicts could not be computed: %.100s",judged.message);
 return true;
}
static size_t job_detach(void *user,void *handle,void **out,size_t capacity){
 (void)user;Evaluation *e=handle;size_t n=0;
 for(size_t i=0;i<e->count&&n<capacity;i++)if(e->result[i]){out[n++]=e->result[i];e->result[i]=NULL;}
 return n;
}
static void job_cancel(void *user,void *handle){
 JobEvaluator *je=user;Evaluation *e=handle;e->cancel_sent=true;
 for(size_t i=0;i<e->count;i++)(void)lab_job_cancel(je->options.jobs,e->job[i]);
}
static void job_end(void *user,void *handle){
 JobEvaluator *je=user;Evaluation *e=handle;
 for(size_t i=0;e&&i<e->count;i++)(void)lab_job_cancel(je->options.jobs,e->job[i]);   /* a job that has ended is not touched */
 evaluation_free(e);
}
LabTaskEvaluator lab_task_job_evaluator(const LabTaskJobEvaluatorOptions *options){
 LabTaskEvaluator ev={.begin=job_begin,.poll=job_poll,.cancel=job_cancel,.end=job_end,.detach=job_detach};
 JobEvaluator *je=calloc(1,sizeof *je);if(je&&options)je->options=*options;
 ev.user=je;return ev;
}
void lab_task_job_evaluator_release(LabTaskEvaluator *ev){if(ev){free(ev->user);ev->user=NULL;}}

/* ====================== the runner ====================== */
typedef enum {FIN_NONE,FIN_SEARCH,FIN_BASELINE,FIN_BUDGET,FIN_TIME,FIN_CANCEL} Finishing;
/* Phase 25A. The verification results of an evaluation that are worth keeping, until the run ends: those of the baseline (they are the baseline's results) and of every admissible point (one of them is the
   proposal; its results are the results of the proposed variant). Bounded: past KEPT_SETS admissible points the most expensive (the least likely to be proposed) is dropped. */
#define KEPT_SETS 8
typedef struct {bool used,baseline;unsigned attempt;double cost;size_t count;LabVerificationResult *result[LAB_TASK_REQUIREMENTS*LAB_REQUIREMENT_CASES];} Kept;
static void kept_free(Kept *k){for(size_t i=0;i<k->count;i++)lab_verification_destroy(k->result[i]);memset(k,0,sizeof *k);}
#define MEMO 4096
typedef struct {size_t k[LAB_TASK_VARIABLES];double cost;bool used;} Memo;
struct LabTaskRunner {
 bool journal_only;
 LabEditor *live;LabId task;LabTaskContext *context;
 LabTaskEvaluator evaluator;bool own_evaluator;LabJobs *jobs;
 LabSearchSpec spec;unsigned variables;
 LabSearchEntry history[LAB_TASK_ATTEMPTS];unsigned index_of[LAB_TASK_ATTEMPTS];size_t history_count;
 Memo *memo;Kept kept[KEPT_SETS+1];   /* [0] the baseline, [1..] admissible points */
 bool baseline_done,in_flight,in_flight_baseline,cancel_requested,cancel_sent,done;
 void *handle;size_t flight_k[LAB_TASK_VARIABLES];
 Finishing finishing;LabSearchStep final_step;
 double started,seconds;LabTaskState state;
};
static double now(void){return lab_monotonic_seconds();}
static void sleep_ms(long ms){struct timespec t={0,ms*1000000L};nanosleep(&t,NULL);}

/* the cost the policy minimizes: the objective (negated to maximize), memoized because a mass costs a CAD rebuild */
static double runner_cost(void *user,const size_t k[LAB_SEARCH_VARIABLES]){
 LabTaskRunner *r=user;const LabTask *t=lab_task_context_task(r->context);double sign=t->sense==LAB_TASK_MAXIMIZE?-1:1;
 if(t->target==LAB_TASK_OBJECTIVE_VARIABLE)return sign*lab_task_value(t->variable+t->objective_variable,k[t->objective_variable]);
 size_t slot=0;for(unsigned i=0;i<r->variables;i++)slot=slot*1000003u+k[i]+1;
 slot%=MEMO;
 for(size_t probe=0;probe<MEMO;probe++){
  Memo *m=r->memo+(slot+probe)%MEMO;
  if(!m->used){double mass=0;if(!lab_task_context_mass(r->context,k,&mass))mass=INFINITY;m->used=true;memcpy(m->k,k,sizeof m->k);m->cost=mass;return sign*mass;}
  bool same=true;for(unsigned i=0;i<r->variables;i++)same&=m->k[i]==k[i];
  if(same)return sign*m->cost;
 }
 double mass=0;return lab_task_context_mass(r->context,k,&mass)?sign*mass:INFINITY;
}
LabResult lab_task_runner_start(LabEditor *live,LabId task,const LabTaskRunnerOptions *options,LabTaskRunner **out){
 if(!live||!out)return lab_result(LAB_INVALID,task,"invalid runner request");
 *out=NULL;LabTaskContext *context=NULL;LabResult r=lab_task_context_create(live,task,&context);if(r.code)return r;
 const LabTask *t=lab_task_context_task(context);
 LabTaskStart start={.event=LAB_TASK_EVENT_RUN,.base_hash=lab_task_context_base_hash(context),.requirements_hash=lab_task_context_requirements_hash(context)};
 start.base_mass_known=lab_task_context_base_mass(context,&start.base_mass);lab_task_context_points(context,start.points);
 r=lab_task_run_start(live,task,&start);if(r.code){lab_task_context_destroy(context);return r;}
 LabTaskRunner *runner=calloc(1,sizeof *runner);
 if(!runner){lab_task_context_destroy(context);return lab_result(LAB_OOM,task,"runner allocation");}
 runner->memo=calloc(MEMO,sizeof *runner->memo);
 runner->live=live;runner->task=task;runner->context=context;runner->variables=t->variable_count;runner->started=now();runner->state=LAB_TASK_RUNNING;
 LabTaskRunnerOptions defaults={.parallel=1,.backend=LAB_COMPUTE_CPU};if(options)defaults=*options;
 if(defaults.parallel<1)defaults.parallel=1;
 if(defaults.parallel>4)defaults.parallel=4;
 if(defaults.evaluator){runner->evaluator=*defaults.evaluator;}
 else{
  runner->jobs=lab_jobs_create(defaults.parallel);
  LabTaskJobEvaluatorOptions je={.jobs=runner->jobs,.backend=defaults.backend,.memory_budget_bytes=defaults.memory_budget_bytes};
  runner->evaluator=lab_task_job_evaluator(&je);runner->own_evaluator=true;
  if(!runner->jobs||!runner->evaluator.user){
   LabTaskFinish f={.event=LAB_TASK_EVENT_CANCEL,.reason=LAB_TASK_CANCELLED_BY_USER,.note="the engine could not start its workers"};
   (void)lab_task_run_finish(live,task,&f);lab_task_runner_destroy(runner);return lab_result(LAB_OOM,task,"the job manager could not be created");
  }
 }
 runner->spec.n=t->variable_count;runner->spec.reach=t->sense==LAB_TASK_REACH;runner->spec.cost=runner_cost;runner->spec.user=runner;
 for(unsigned i=0;i<t->variable_count;i++){runner->spec.points[i]=lab_task_points(t->variable+i);runner->spec.direction[i]=t->variable[i].safer==LAB_TASK_SAFER_UP?1:-1;}
 double coordinates[LAB_TASK_VARIABLES];bool on_grid;lab_task_context_base_coordinates(context,coordinates,NULL,&on_grid);
 for(unsigned i=0;i<t->variable_count;i++)runner->spec.base[i]=coordinates[i];
 *out=runner;return lab_result(LAB_OK,task,"run started");
}
void lab_task_runner_journal_only(LabTaskRunner *r){if(r)r->journal_only=true;}
bool lab_task_runner_done(const LabTaskRunner *r){return !r||r->done;}
void lab_task_runner_cancel(LabTaskRunner *r){
 if(!r||r->done)return;
 r->cancel_requested=true;
 if(r->in_flight&&!r->cancel_sent){r->evaluator.cancel(r->evaluator.user,r->handle);r->cancel_sent=true;}
}
static LabTaskProgress progress(const LabTaskRunner *r){
 const LabTaskRun *run=lab_task_run(r->live,r->task);
 LabTaskProgress p={.done=r->done,.state=run?(LabTaskState)run->state:LAB_TASK_DRAFT,.evaluations=run?run->evaluations:0,.attempts=run?run->attempts:0,.evaluating=r->in_flight,.at_baseline=r->in_flight_baseline,.seconds=r->done?r->seconds:now()-r->started};
 memcpy(p.at,r->flight_k,sizeof p.at);return p;
}
static LabSearchClass classify(const LabTaskAttempt *a){
 if(a->admissible)return LAB_SEARCH_ADMISSIBLE;
 if(!a->failed)for(unsigned i=0;i<a->count;i++)if(a->result[i].verdict==LAB_VERDICT_FAILS)return LAB_SEARCH_FAILS;
 return LAB_SEARCH_UNDETERMINED;
}
/* record the attempt of the point that has just been judged (or that could not be started) and put it in the history of the policy */
static void record_attempt(LabTaskRunner *r,const size_t *k,const LabRequirementOutcome *outcomes,const char *failure){
 LabProject point;bool have=false;
 if(lab_task_context_materialize(r->context,k,&point).code==LAB_OK)have=true;
 LabTaskAttempt a;lab_task_context_attempt(r->context,k,have?&point:NULL,outcomes,failure,&a);
 if(have)lab_project_free(&point);
 if(lab_task_attempt_add(r->live,r->task,&a).code){r->finishing=FIN_CANCEL;return;}   /* the journal cannot take it: end the run rather than ask for the same point again */
 const LabTaskRun *run=lab_task_run(r->live,r->task);unsigned index=run->attempts-1;
 bool on_grid=true;size_t grid[LAB_SEARCH_VARIABLES]={0};
 if(k){memcpy(grid,k,r->variables*sizeof *k);}
 else{double c[LAB_TASK_VARIABLES];lab_task_context_base_coordinates(r->context,c,grid,&on_grid);}
 if(on_grid&&r->history_count<LAB_TASK_ATTEMPTS){
  LabSearchEntry e={.cls=classify(&a)};memcpy(e.k,grid,r->variables*sizeof *grid);
  r->history[r->history_count]=e;r->index_of[r->history_count]=index;r->history_count++;
 }
}
/* Phase 25A. The results of the evaluation that has just been recorded: kept when they are the baseline's or an admissible point's, destroyed otherwise. */
static void keep_attempt(LabTaskRunner *r,void **held,size_t count,bool baseline,const size_t *k){
 LabVerificationResult **results=(LabVerificationResult**)held;const LabTaskRun *run=lab_task_run(r->live,r->task);
 const LabTaskAttempt *a=run&&run->attempts?lab_task_attempt(r->live,r->task,run->attempts-1):NULL;
 Kept *slot=NULL;const double cost=baseline||!k?0:runner_cost(r,k);
 if(count&&a&&(baseline||a->admissible)){
  if(baseline)slot=r->kept;
  else{
   double worst=-INFINITY;Kept *worst_slot=NULL;
   for(unsigned i=1;i<=KEPT_SETS&&!slot;i++){if(!r->kept[i].used)slot=r->kept+i;else if(r->kept[i].cost>worst){worst=r->kept[i].cost;worst_slot=r->kept+i;}}
   if(!slot&&worst_slot&&worst>cost)slot=worst_slot;
  }
 }
 if(!slot){for(size_t i=0;i<count;i++)lab_verification_destroy(results[i]);return;}
 kept_free(slot);slot->used=true;slot->baseline=baseline;slot->attempt=a->index;slot->cost=cost;slot->count=count;
 for(size_t i=0;i<count;i++)slot->result[i]=results[i];
}
/* Gives the project the results of the baseline and of the proposal (when there is a proposal): `lab_results_keep_verification` copies them, checks that they are a function of the definition and current for the
   baseline or for the variant that now exists, and refuses what is not. Returns how many were stored. Frees every kept set. */
static unsigned store_kept(LabTaskRunner *r,bool proposal,unsigned proposal_attempt){
 unsigned stored=0;
 for(unsigned i=0;i<=KEPT_SETS;i++){
  Kept *k=r->kept+i;if(!k->used)continue;
  if(k->baseline||(proposal&&k->attempt==proposal_attempt))for(size_t j=0;j<k->count;j++){uint64_t id;if(!lab_results_keep_verification(r->live,k->result[j],&id).code)stored++;}
  kept_free(k);
 }
 return stored;
}
static bool is_no_change(LabTaskRunner *r,unsigned attempt_index){
 const LabTaskAttempt *a=lab_task_attempt(r->live,r->task,attempt_index);
 const LabTaskAttempt *base=lab_task_attempt(r->live,r->task,0);if(!a||!base||!base->baseline)return false;
 const LabTask *t=lab_task_context_task(r->context);
 for(unsigned i=0;i<t->variable_count;i++)if(fabs(a->value[i]-base->value[i])>1e-9*fmax(1e-30,fabs(a->value[i])))return false;
 return true;
}
/* Ends the run: PROPOSE the best admissible point (creating the proposal variant), NO_SOLUTION, or CANCEL. Returns false while the live project is inside a transaction (the variant would enter the
   gesture of the person): the caller retries at the next step. */
static bool finish_run(LabTaskRunner *r){
 const LabTask *t=lab_task_context_task(r->context);
 LabSearchStep step=r->final_step;
 if(r->finishing!=FIN_SEARCH&&r->finishing!=FIN_CANCEL){memset(&step,0,sizeof step);step.found=lab_search_best(&r->spec,r->history,r->history_count,step.best);LabSearchStep probe;if(lab_search_step(&r->spec,r->history,r->history_count,&probe))step.monotone_violated=probe.monotone_violated;}
 LabTaskFinish f={.monotone_violated=step.monotone_violated,.seconds=now()-r->started};
 unsigned attempt=0;bool propose=false;
 if(r->finishing==FIN_BASELINE){propose=true;attempt=0;f.reason=LAB_TASK_BASELINE_ADMISSIBLE;f.end=LAB_TASK_END_OPTIMUM;}
 else if(r->finishing==FIN_CANCEL){f.event=LAB_TASK_EVENT_CANCEL;f.reason=LAB_TASK_CANCELLED_BY_USER;}
 else if(step.found){
  propose=true;
  for(size_t i=0;i<r->history_count;i++){bool same=true;for(unsigned v=0;v<r->variables;v++)same&=r->history[i].k[v]==step.best[v];if(same&&r->history[i].cls==LAB_SEARCH_ADMISSIBLE){attempt=r->index_of[i];break;}}
  f.reason=r->finishing==FIN_BUDGET?LAB_TASK_BUDGET_EXHAUSTED:r->finishing==FIN_TIME?LAB_TASK_TIME_EXHAUSTED:LAB_TASK_SEARCH_COMPLETE;
  f.end=r->finishing!=FIN_SEARCH?LAB_TASK_END_NONE:step.status==LAB_SEARCH_OPTIMUM?LAB_TASK_END_OPTIMUM:step.status==LAB_SEARCH_BRACKETED?LAB_TASK_END_BRACKETED:step.status==LAB_SEARCH_FRONTIER?LAB_TASK_END_FRONTIER:LAB_TASK_END_LOCAL;
 }else{
  f.event=LAB_TASK_EVENT_NO_SOLUTION;
  f.reason=r->finishing==FIN_BUDGET?LAB_TASK_BUDGET_EXHAUSTED:r->finishing==FIN_TIME?LAB_TASK_TIME_EXHAUSTED:step.status==LAB_SEARCH_NOT_DETERMINABLE?LAB_TASK_NOT_DETERMINABLE:LAB_TASK_NO_ADMISSIBLE_POINT;
 }
 if(propose){
  f.event=LAB_TASK_EVENT_PROPOSE;f.has_proposal=true;f.proposal_attempt=attempt;
  const LabTaskAttempt *a=lab_task_attempt(r->live,r->task,attempt);
  for(unsigned i=0;a&&i<t->variable_count;i++)f.proposal_index[i]=a->grid[i];
  if(!r->journal_only&&!is_no_change(r,attempt)&&f.reason!=LAB_TASK_BASELINE_ADMISSIBLE){
   if(lab_in_transaction(r->live))return false;
   char message[160];   f.proposal_variant=lab_task_create_proposal_variant(r->live,lab_task_run(r->live,r->task),attempt,message,sizeof message);
   (void)message;
  }
 }
 /* Phase 25A: the results of the baseline and of the proposed point become the project's, the proposal's as the results of its variant */
 const unsigned stored=r->journal_only?0:store_kept(r,propose&&f.proposal_variant!=0,attempt);
 char summary[LAB_TASK_SUMMARY];lab_task_summary(r->live,r->task,&f,summary,sizeof summary);f.summary=summary;
 char note[200];
 snprintf(note,sizeof note,"%.150s",f.event==LAB_TASK_EVENT_CANCEL?"cancelled: an evaluation in progress was dropped and not recorded":f.event==LAB_TASK_EVENT_PROPOSE?(f.proposal_variant?"proposal saved as a project variant":"proposal recorded in the task journal without a new variant"):"no admissible point");
 if(stored){size_t n=strlen(note);snprintf(note+n,sizeof note-n,"; %u results stored in the project, the proposal's for its variant",stored);}
 f.note=note;
 LabResult ended=lab_task_run_finish(r->live,r->task,&f);
 if(ended.code){
  /* the journal refused the end that the engine chose (a proposal that is not backed, an allocation): the run must still end, honestly, never stay RUNNING with nobody serving it */
  LabTaskFinish fallback={.event=LAB_TASK_EVENT_CANCEL,.reason=LAB_TASK_CANCELLED_BY_USER,.seconds=f.seconds};
  char text[LAB_TASK_SUMMARY];snprintf(text,sizeof text,"The engine could not record the end of the run (%.200s): the attempts recorded so far are kept and no proposal was made.",ended.message);fallback.summary=text;fallback.note="the engine could not record its result";
  if(lab_task_run_finish(r->live,r->task,&fallback).code)(void)0;
  f=fallback;
 }
 r->seconds=f.seconds;r->done=true;r->state=f.event==LAB_TASK_EVENT_PROPOSE?LAB_TASK_PROPOSAL_READY:f.event==LAB_TASK_EVENT_CANCEL?LAB_TASK_CANCELLED:LAB_TASK_NO_SOLUTION;
 return true;
}
static void start_evaluation(LabTaskRunner *r,const size_t *k){
 const LabTask *t=lab_task_context_task(r->context);
 double left=t->max_seconds>0?t->max_seconds-(now()-r->started):0;
 void *handle=NULL;LabResult b=r->evaluator.begin(r->evaluator.user,r->context,k,left,&handle);
 r->in_flight_baseline=k==NULL;memset(r->flight_k,0,sizeof r->flight_k);if(k)memcpy(r->flight_k,k,r->variables*sizeof *k);
 if(b.code){                                          /* the definition does not evaluate at this point: an attempt that failed, not a crash */
  char failure[200];snprintf(failure,sizeof failure,"the definition does not evaluate here: %.150s",b.message);
  record_attempt(r,k,NULL,failure);r->in_flight=false;return;
 }
 r->handle=handle;r->in_flight=true;r->cancel_sent=false;
 if(r->cancel_requested){r->evaluator.cancel(r->evaluator.user,r->handle);r->cancel_sent=true;}
}
LabTaskProgress lab_task_runner_step(LabTaskRunner *r){
 if(!r||r->done)return r?progress(r):(LabTaskProgress){.done=true};
 const LabTask *t=lab_task_context_task(r->context);
 if(r->in_flight){
  LabRequirementOutcome outcomes[LAB_TASK_REQUIREMENTS];char failure[200]="";bool cancelled=false;
  if(r->cancel_requested&&!r->cancel_sent){r->evaluator.cancel(r->evaluator.user,r->handle);r->cancel_sent=true;}
  if(!r->evaluator.poll(r->evaluator.user,r->handle,outcomes,failure,sizeof failure,&cancelled))return progress(r);
  void *held[MAX_NEEDS];size_t held_count=0;
  if(!cancelled&&!r->cancel_requested&&!failure[0]&&r->evaluator.detach)held_count=r->evaluator.detach(r->evaluator.user,r->handle,held,MAX_NEEDS);
  r->evaluator.end(r->evaluator.user,r->handle);r->handle=NULL;r->in_flight=false;
  if(cancelled||r->cancel_requested){r->finishing=FIN_CANCEL;for(size_t i=0;i<held_count;i++)lab_verification_destroy(held[i]);}   /* the evaluation is dropped: no attempt */
  else if(!strcmp(failure,TIME_FAILURE)){r->finishing=FIN_TIME;for(size_t i=0;i<held_count;i++)lab_verification_destroy(held[i]);}   /* the deadline of the evaluation was the time budget: dropped too */
  else{
   const size_t *k=r->in_flight_baseline?NULL:r->flight_k;
   record_attempt(r,k,outcomes,failure);keep_attempt(r,held,held_count,r->in_flight_baseline,k);
   if(r->in_flight_baseline){
    r->baseline_done=true;
    const LabTaskAttempt *a=lab_task_attempt(r->live,r->task,0);
    if(t->sense==LAB_TASK_REACH&&a&&a->admissible)r->finishing=FIN_BASELINE;
   }
  }
 }
 if(r->cancel_requested&&!r->finishing)r->finishing=FIN_CANCEL;
 if(r->finishing){finish_run(r);return progress(r);}
 if(t->max_seconds>0&&now()-r->started>=t->max_seconds){r->finishing=FIN_TIME;finish_run(r);return progress(r);}
 if(!r->baseline_done){start_evaluation(r,NULL);if(!r->in_flight)r->baseline_done=true;return progress(r);}
 LabSearchStep step;
 if(!lab_search_step(&r->spec,r->history,r->history_count,&step)){r->finishing=FIN_BUDGET;finish_run(r);return progress(r);}
 if(step.status==LAB_SEARCH_NEXT){
  const LabTaskRun *run=lab_task_run(r->live,r->task);
  if(run->evaluations>=t->max_evaluations){r->finishing=FIN_BUDGET;finish_run(r);return progress(r);}
  start_evaluation(r,step.next);return progress(r);
 }
 r->final_step=step;r->finishing=FIN_SEARCH;finish_run(r);return progress(r);
}
LabTaskProgress lab_task_runner_run(LabTaskRunner *r){
 LabTaskProgress p=lab_task_runner_step(r);
 while(!p.done){sleep_ms(1);p=lab_task_runner_step(r);}
 return p;
}
void lab_task_runner_destroy(LabTaskRunner *r){
 if(!r)return;
 for(unsigned i=0;i<=KEPT_SETS;i++)kept_free(r->kept+i);
 if(!r->done){
  lab_task_runner_cancel(r);
  double give_up=now()+120;
  while(!r->done&&now()<give_up){lab_task_runner_step(r);if(!r->done)sleep_ms(1);}
  if(!r->done){LabTaskFinish f={.event=LAB_TASK_EVENT_CANCEL,.reason=LAB_TASK_CANCELLED_BY_USER,.note="the engine was closed"};(void)lab_task_run_finish(r->live,r->task,&f);}
 }
 if(r->in_flight&&r->handle)r->evaluator.end(r->evaluator.user,r->handle);
 if(r->own_evaluator)lab_task_job_evaluator_release(&r->evaluator);
 if(r->jobs)lab_jobs_destroy(r->jobs);
 lab_task_context_destroy(r->context);free(r->memo);free(r);
}
