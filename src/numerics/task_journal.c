#include "lab/task.h"
#include "lab/variant.h"
#include "lab/result_store.h"
#include "internal.h"
#include "task_internal.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

/* Phase 24C. The journal of the tasks: one RUN per task that left DRAFT and one ATTEMPT per evaluated point, held by the EDITOR (internal.h LabTaskJournal). Everything here is the live editor's
   business on the authoritative thread: a write is in place, is one event of the state machine (task_state.c is the only writer of a state), bumps `serial` and nothing else - no history entry,
   no revision, so no draft of any session goes stale because a run is in progress. A run copies the template when it starts and carries the hashes it was judged against; it never looks at the
   template again. docs/TASKS.md, "undo, drafts and the journal". */
void lab_task_journal_free(LabTaskJournal *j){if(!j)return;free(j->runs);free(j->attempts);memset(j,0,sizeof *j);}
size_t lab_task_run_count(const LabEditor *e){return e?e->journal.run_count:0;}
const LabTaskRun *lab_task_run_at(const LabEditor *e,size_t i){return e&&i<e->journal.run_count?e->journal.runs+i:NULL;}
const LabTaskRun *lab_task_run(const LabEditor *e,LabId task){
 if(!e)return NULL;
 for(size_t i=0;i<e->journal.run_count;i++)if(e->journal.runs[i].definition.id==task)return e->journal.runs+i;
 return NULL;
}
LabTaskState lab_task_state(const LabEditor *e,LabId task){const LabTaskRun *r=lab_task_run(e,task);return r?(LabTaskState)r->state:LAB_TASK_DRAFT;}
size_t lab_task_attempt_count(const LabEditor *e,LabId task){const LabTaskRun *r=lab_task_run(e,task);return r?r->attempts:0;}
const LabTaskAttempt *lab_task_attempt(const LabEditor *e,LabId task,size_t index){
 if(!e)return NULL;
 for(size_t i=0;i<e->journal.attempt_count;i++)if(e->journal.attempts[i].task==task&&e->journal.attempts[i].index==index)return e->journal.attempts+i;
 return NULL;
}
uint64_t lab_task_journal_serial(const LabEditor *e){return e?e->journal.serial:0;}
uint64_t lab_editor_content_serial(const LabEditor *e){return e?e->revision+e->journal.serial+lab_results_serial(e):0;}
bool lab_task_journal_room(const LabEditor *e,unsigned attempts){
 return e&&e->journal.run_count<LAB_TASK_RUNS&&e->journal.attempt_count+attempts<=LAB_TASK_JOURNAL_ATTEMPTS;
}
static LabTaskRun *run_of(LabEditor *e,LabId task){return (LabTaskRun*)lab_task_run(e,task);}
/* ---- time (Phase 25A) ---- */
void lab_task_set_clock(LabEditor *e,LabTaskClock clock,void *user){if(e){e->journal.clock=clock;e->journal.clock_user=user;}}
static double system_seconds(void){struct timespec t;return clock_gettime(CLOCK_REALTIME,&t)?(double)time(NULL):(double)t.tv_sec+1e-9*(double)t.tv_nsec;}
double lab_task_run_last_event(const LabEditor *e,LabId task){
 const LabTaskRun *run=lab_task_run(e,task);if(!run)return 0;
 double last=run->started_at;if(run->finished_at>last)last=run->finished_at;if(run->decided_at>last)last=run->decided_at;
 for(size_t i=0;i<e->journal.attempt_count;i++)if(e->journal.attempts[i].task==task&&e->journal.attempts[i].at>last)last=e->journal.attempts[i].at;
 return last;
}
/* The stamp of the next event of a run: the clock, never earlier than the latest stamp the run already has. A clock that is not a finite positive number stamps nothing (0 would read as "not recorded"). */
static double stamp(const LabEditor *e,LabId task){
 double now=e->journal.clock?e->journal.clock(e->journal.clock_user):system_seconds();
 if(!isfinite(now)||now<=0)now=0;
 const double last=lab_task_run_last_event(e,task);return now>last?now:last;
}
/* a task without a run is a DRAFT: the table says what the event means there; a task that does not exist at all is not found */
static LabResult without_run(const LabEditor *e,LabId task,LabTaskEvent event){
 if(!lab_task(lab_project(e),task))return lab_result(LAB_NOT_FOUND,task,"task not found");
 LabResult can=lab_task_can(LAB_TASK_DRAFT,event);return can.code?can:lab_result(LAB_CONFLICT,task,"the task has no run");
}
/* free text lands in a manifest line: no control character, no quote or backslash (they would be escaped and double the length), bounded */
static void text_copy(char *dst,size_t capacity,const char *src){
 size_t n=0;
 if(src)for(;*src&&n+1<capacity;src++){
  unsigned char c=(unsigned char)*src;
  dst[n++]=c<32||c==127?' ':c=='"'?'\'':c=='\\'?'/':(char)c;   /* no escape in a manifest line: a line has a limit, and a name full of quotes would double */
 }
 dst[n]=0;
 /* never end in the middle of a UTF-8 sequence */
 while(n>0&&((unsigned char)dst[n-1]&0xC0)==0x80)n--;
 if(n>0&&(unsigned char)dst[n-1]>=0xC0)n--;
 dst[n]=0;
}

LabResult lab_task_run_start(LabEditor *e,LabId task,const LabTaskStart *start){
 if(!e||!start||(start->event!=LAB_TASK_EVENT_RUN&&start->event!=LAB_TASK_EVENT_CLAIM))return lab_result(LAB_INVALID,task,"a run starts with the event run or claim");
 const LabTask *t=lab_task(lab_project(e),task);if(!t)return lab_result(LAB_NOT_FOUND,task,"task not found");
 if(lab_task_run(e,task))return lab_task_can(lab_task_state(e,task),start->event);   /* it has run: the table says what it is */
 LabResult can=lab_task_can(LAB_TASK_DRAFT,start->event);if(can.code)return can;
 if(start->event==LAB_TASK_EVENT_RUN?t->engine!=LAB_TASK_ENGINE_LOCAL:t->engine!=LAB_TASK_ENGINE_EXTERNAL)
  return lab_result(LAB_CONFLICT,task,start->event==LAB_TASK_EVENT_RUN?"this task is for an external agent: it is claimed, not run by the local engine":"this task is for the local engine: it cannot be claimed");
 if(lab_in_transaction(e))return lab_result(LAB_CONFLICT,task,"finish the open transaction before a run starts: its result would enter the gesture of the person");
 if(!lab_task_journal_room(e,t->max_evaluations+1))return lab_result(LAB_CONFLICT,task,"the task journal is full (64 runs, 2048 attempts): purge the runs of tasks that were deleted (task.purge)");
 LabTaskRun *grown=realloc(e->journal.runs,(e->journal.run_count+1)*sizeof *grown);if(!grown)return lab_result(LAB_OOM,task,"journal allocation");
 e->journal.runs=grown;LabTaskRun *run=grown+e->journal.run_count;memset(run,0,sizeof *run);
 run->definition=*t;run->base_hash=start->base_hash;run->requirements_hash=start->requirements_hash;run->engine=t->engine;
 run->started_at=stamp(e,0);   /* the run is not in the journal yet: no earlier stamp */
 run->base_mass_known=start->base_mass_known;run->base_mass=start->base_mass;memcpy(run->points,start->points,sizeof run->points);
 text_copy(run->client,sizeof run->client,start->event==LAB_TASK_EVENT_RUN?"local-deterministic-v1":start->client&&start->client[0]?start->client:"unnamed external client");
 text_copy(run->session_provider,sizeof run->session_provider,start->provider);text_copy(run->session_model,sizeof run->session_model,start->model);
 LabResult moved=lab_task_run_move(run,start->event,LAB_TASK_REASON_NONE);if(moved.code)return moved;
 e->journal.run_count++;e->journal.serial++;return lab_result(LAB_OK,task,"run started");
}
LabResult lab_task_attempt_add(LabEditor *e,LabId task,const LabTaskAttempt *attempt){
 LabTaskRun *run=run_of(e,task);
 if(!run)return without_run(e,task,LAB_TASK_EVENT_ATTEMPT);
 if(!attempt)return lab_result(LAB_INVALID,task,"no attempt");
 LabResult can=lab_task_can((LabTaskState)run->state,LAB_TASK_EVENT_ATTEMPT);if(can.code)return can;
 if(!attempt->baseline&&run->evaluations>=run->definition.max_evaluations)return lab_result(LAB_CONFLICT,task,"BUDGET_EXHAUSTED: the evaluation budget of the task is used up");
 if(run->attempts>=LAB_TASK_ATTEMPTS||e->journal.attempt_count>=LAB_TASK_JOURNAL_ATTEMPTS)return lab_result(LAB_CONFLICT,task,"the task journal is full");
 if(attempt->count>LAB_TASK_REQUIREMENTS)return lab_result(LAB_INVALID,task,"too many results in an attempt");
 const double at=stamp(e,task);   /* before the journal grows: the run's latest stamp is the one before this row (and the old array is still valid) */
 LabTaskAttempt *grown=realloc(e->journal.attempts,(e->journal.attempt_count+1)*sizeof *grown);if(!grown)return lab_result(LAB_OOM,task,"journal allocation");
 e->journal.attempts=grown;LabTaskAttempt *row=grown+e->journal.attempt_count;*row=*attempt;
 row->task=task;row->index=run->attempts;row->at=at;text_copy(row->reason,sizeof row->reason,attempt->reason);
 for(unsigned i=0;i<row->count;i++)text_copy(row->result[i].why_text,sizeof row->result[i].why_text,attempt->result[i].why_text);
 e->journal.attempt_count++;run->attempts++;if(!attempt->baseline)run->evaluations++;e->journal.serial++;
 return lab_result(LAB_OK,task,"attempt recorded");
}
LabResult lab_task_run_finish(LabEditor *e,LabId task,const LabTaskFinish *f){
 LabTaskRun *run=run_of(e,task);
 if(!f||(f->event!=LAB_TASK_EVENT_PROPOSE&&f->event!=LAB_TASK_EVENT_NO_SOLUTION&&f->event!=LAB_TASK_EVENT_CANCEL))return lab_result(LAB_INVALID,task,"a run ends with propose, no solution or cancel");
 if(!run)return without_run(e,task,f->event);
 LabResult can=lab_task_can((LabTaskState)run->state,f->event);if(can.code)return can;
 if(f->event==LAB_TASK_EVENT_PROPOSE){
  /* a proposal is a point that was recorded and judged admissible: the core never takes the client's word for it */
  if(!f->has_proposal)return lab_result(LAB_INVALID,task,"a proposal names the attempt it comes from");
  const LabTaskAttempt *a=lab_task_attempt(e,task,f->proposal_attempt);
  if(!a||!a->admissible)return lab_result(LAB_CONFLICT,task,"the proposal is not backed by a recorded admissible attempt: every requirement must have MET in it");
  if(f->proposal_variant!=0&&!lab_variant(lab_project(e),f->proposal_variant))return lab_result(LAB_NOT_FOUND,f->proposal_variant,"the proposal variant does not exist");
 }else if(f->has_proposal)return lab_result(LAB_INVALID,task,"only a proposal carries a proposal");
 LabResult moved=lab_task_run_move(run,f->event,f->reason);if(moved.code)return moved;
 run->end=(unsigned)f->end;run->monotone_violated=f->monotone_violated;run->seconds=f->seconds;run->finished_at=stamp(e,task);
 run->has_proposal=f->has_proposal;run->proposal_variant=f->proposal_variant;run->proposal_attempt=f->proposal_attempt;memcpy(run->proposal_index,f->proposal_index,sizeof run->proposal_index);
 text_copy(run->summary,sizeof run->summary,f->summary);text_copy(run->note,sizeof run->note,f->note);
 e->journal.serial++;return lab_result(LAB_OK,task,"run ended");
}
LabResult lab_task_run_decide(LabEditor *e,LabId task,LabTaskEvent event,LabId variant){
 LabTaskRun *run=run_of(e,task);
 if(event!=LAB_TASK_EVENT_ACCEPT&&event!=LAB_TASK_EVENT_REJECT)return lab_result(LAB_INVALID,task,"a proposal is accepted or rejected");
 if(!run)return without_run(e,task,event);
 LabResult moved=lab_task_run_move(run,event,(LabTaskReason)run->reason);if(moved.code)return moved;
 if(variant)run->proposal_variant=variant;
 run->decided_at=stamp(e,task);
 e->journal.serial++;return lab_result(LAB_OK,task,event==LAB_TASK_EVENT_ACCEPT?"proposal accepted":"proposal rejected");
}
LabResult lab_task_run_purge(LabEditor *e,LabId task){
 LabTaskRun *run=run_of(e,task);
 if(!run)return lab_result(LAB_NOT_FOUND,task,"the journal has no run of this task");
 if(lab_task(lab_project(e),task))return lab_result(LAB_CONFLICT,task,"the task still exists: delete it first; its run is purged only when its template is gone");
 LabResult can=lab_task_can((LabTaskState)run->state,LAB_TASK_EVENT_DELETE);if(can.code)return can;
 size_t kept=0;
 for(size_t i=0;i<e->journal.attempt_count;i++)if(e->journal.attempts[i].task!=task)e->journal.attempts[kept++]=e->journal.attempts[i];
 e->journal.attempt_count=kept;
 size_t at=(size_t)(run-e->journal.runs);
 memmove(e->journal.runs+at,e->journal.runs+at+1,(e->journal.run_count-at-1)*sizeof *e->journal.runs);e->journal.run_count--;
 e->journal.serial++;return lab_result(LAB_OK,task,"run purged");
}
size_t lab_task_journal_recover(LabEditor *e){
 size_t n=0;
 if(!e)return 0;
 for(size_t i=0;i<e->journal.run_count;i++){
  LabTaskRun *run=e->journal.runs+i;if(run->state!=LAB_TASK_RUNNING)continue;
  if(lab_task_run_move(run,LAB_TASK_EVENT_CANCEL,LAB_TASK_INTERRUPTED).code)continue;
  run->finished_at=stamp(e,run->definition.id);   /* the moment the project was reopened: the real end of the run is not known */
  text_copy(run->note,sizeof run->note,"interrupted: the project was reopened while the run was in progress; the attempts recorded before are kept");
  text_copy(run->summary,sizeof run->summary,"The run was interrupted: the project was closed or crashed before it finished. The attempts recorded so far are listed; no proposal was made.");
  n++;
 }
 e->journal.serial+=n;
 return n;
}
