#include "text.h"
#include "lab/requirement.h"
#include "lab/task.h"
#include "task_internal.h"
#include <inttypes.h>
#include <limits.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>

/* Phase 24C. TASK, TASK_RUN_DEFINITION, TASK_RUN, TASK_RUN_TEXT, TASK_ATTEMPT and TASK_RESULT records of the LAB 18 manifest. Written by hand like the requirement records. TASK is the template and
   is a record of the project; the others are the journal of the EDITOR and are written after the project records, in the order a reader needs them: the frozen definition of a run, the run, its
   free text (a line of its own: a summary and a note could not share a line with the identity of the client within LAB_LINE_CAP), then its attempts, each followed by its result lines. None of
   them is part of the model hash (persistence.c writes them outside the identity text). The reader checks every enumeration, every count and the consistency of runs and attempts. */
static double finite_or_zero(double v){return isfinite(v)?v:0;}
static void write_definition(FILE *f,const char *tag,const LabTask *t){
 fprintf(f,"%s %" PRIu64 " %u %u %u %u %u %u %u %u %.17g",tag,t->id,t->version,t->sense,t->target,t->objective_variable,t->engine,t->variable_count,t->requirement_count,t->max_evaluations,t->max_seconds);
 for(unsigned i=0;i<LAB_TASK_VARIABLES;i++){
  const LabTaskVariable *v=t->variable+i;fprintf(f," %u %u",v->count,v->safer);
  for(unsigned k=0;k<LAB_TASK_VARIABLE_PARAMETERS;k++)fprintf(f," %" PRIu64,v->parameter[k]);
  fprintf(f," %.17g %.17g %.17g",v->lo,v->hi,v->step);
 }
 for(unsigned i=0;i<LAB_TASK_REQUIREMENTS;i++)fprintf(f," %" PRIu64,t->requirement[i]);
 fputc(' ',f);lab_write_string(f,t->name);fputc('\n',f);
}
void lab_task_write(FILE *f,const LabProject *p){for(size_t i=0;i<p->tasks_count;i++)write_definition(f,"TASK",p->tasks+i);}
void lab_task_journal_write(FILE *f,const LabTaskJournal *j){
 for(size_t i=0;i<j->run_count;i++){
  const LabTaskRun *r=j->runs+i;LabId task=r->definition.id;
  write_definition(f,"TASK_RUN_DEFINITION",&r->definition);
  fprintf(f,"TASK_RUN %" PRIu64 " %u %u %u %u %u %u %u %u %u %" PRIu64 " %" PRIu64 " %u %.17g %u %.17g %u %" PRIu64 " %u %u %u %u %.17g %.17g %.17g ",
          task,r->state,r->reason,r->end,r->engine,r->evaluations,r->attempts,r->points[0],r->points[1],r->points[2],r->base_hash,r->requirements_hash,r->monotone_violated?1u:0u,finite_or_zero(r->seconds),
          r->base_mass_known?1u:0u,finite_or_zero(r->base_mass),r->has_proposal?1u:0u,r->proposal_variant,r->proposal_attempt,r->proposal_index[0],r->proposal_index[1],r->proposal_index[2],
          finite_or_zero(r->started_at),finite_or_zero(r->finished_at),finite_or_zero(r->decided_at));
  lab_write_string(f,r->client);fputc(' ',f);lab_write_string(f,r->session_provider);fputc(' ',f);lab_write_string(f,r->session_model);fputc('\n',f);
  fprintf(f,"TASK_RUN_TEXT %" PRIu64 " ",task);lab_write_string(f,r->summary);fputc(' ',f);lab_write_string(f,r->note);fputc('\n',f);
  for(unsigned index=0;index<r->attempts;index++){
   const LabTaskAttempt *a=NULL;for(size_t k=0;k<j->attempt_count;k++)if(j->attempts[k].task==task&&j->attempts[k].index==index){a=j->attempts+k;break;}
   if(!a)continue;
   fprintf(f,"TASK_ATTEMPT %" PRIu64 " %u %u %u %u %u %.17g %.17g %.17g %u %.17g %u %.17g %.17g %u ",task,index,(a->baseline?1u:0u)|(a->admissible?2u:0u)|(a->failed?4u:0u),a->grid[0],a->grid[1],a->grid[2],
           a->value[0],a->value[1],a->value[2],a->has_objective?1u:0u,finite_or_zero(a->objective),a->mass_known?1u:0u,finite_or_zero(a->mass),finite_or_zero(a->at),a->count);
   lab_write_string(f,a->reason);fputc('\n',f);
   for(unsigned s=0;s<a->count;s++){
    const LabTaskResult *x=a->result+s;
    fprintf(f,"TASK_RESULT %" PRIu64 " %u %u %" PRIu64 " %u %u %u %u %u %u %.17g %.17g %.17g %.17g %.17g %u %u ",task,index,s,x->requirement,x->quantity,x->sense,x->verdict,x->why,x->confidence,
            (x->has_value?1u:0u)|(x->has_band?2u:0u)|(x->margin_ok?4u:0u)|(x->margin_difference?8u:0u),finite_or_zero(x->value),finite_or_zero(x->band),finite_or_zero(x->limit),finite_or_zero(x->margin),finite_or_zero(x->margin_low),x->verified_scope,x->not_verified_scope);
    lab_write_string(f,x->why_text);fputc('\n',f);
   }
  }
 }
}

#define UINT(index,field) do{LabId n;if(!lab_parse_id(t->token[index],&n)||n>UINT_MAX)goto bad;field=(unsigned)n;}while(0)
#define ID(index,field) do{if(!lab_parse_id(t->token[index],&field))goto bad;}while(0)
#define REAL(index,field) do{if(!lab_parse_double(t->token[index],&field))goto bad;}while(0)
#define FLAG(index,field) do{LabId n;if(!lab_parse_id(t->token[index],&n)||n>1)goto bad;field=n==1;}while(0)
static bool read_definition(const LabTokens *t,LabTask *out){
 if(t->count!=47)return false;
 LabTask d={0};
 ID(1,d.id);UINT(2,d.version);UINT(3,d.sense);UINT(4,d.target);UINT(5,d.objective_variable);UINT(6,d.engine);UINT(7,d.variable_count);UINT(8,d.requirement_count);UINT(9,d.max_evaluations);REAL(10,d.max_seconds);
 for(unsigned i=0;i<LAB_TASK_VARIABLES;i++){
  LabTaskVariable *v=d.variable+i;size_t at=11+9*i;
  UINT(at,v->count);UINT(at+1,v->safer);
  for(unsigned k=0;k<LAB_TASK_VARIABLE_PARAMETERS;k++)ID(at+2+k,v->parameter[k]);
  REAL(at+6,v->lo);REAL(at+7,v->hi);REAL(at+8,v->step);
 }
 for(unsigned i=0;i<LAB_TASK_REQUIREMENTS;i++)ID(38+i,d.requirement[i]);
 if(strlen(t->token[46])>=sizeof d.name)return false;
 strcpy(d.name,t->token[46]);
 char why[192];if(!lab_task_fields_valid(&d,why,sizeof why))return false;
 *out=d;return true;
bad:return false;
}
static LabResult read_run(LabTaskJournal *j,const LabTokens *t){
 if(!j->has_pending||t->count!=29)goto bad;
 LabTaskRun run={0};LabId task;ID(1,task);
 if(task!=j->pending.id||j->run_count>=LAB_TASK_RUNS)goto bad;
 for(size_t i=0;i<j->run_count;i++)if(j->runs[i].definition.id==task)goto bad;
 run.definition=j->pending;j->has_pending=false;
 unsigned state;UINT(2,state);UINT(3,run.reason);UINT(4,run.end);UINT(5,run.engine);UINT(6,run.evaluations);UINT(7,run.attempts);UINT(8,run.points[0]);UINT(9,run.points[1]);UINT(10,run.points[2]);
 ID(11,run.base_hash);ID(12,run.requirements_hash);FLAG(13,run.monotone_violated);REAL(14,run.seconds);FLAG(15,run.base_mass_known);REAL(16,run.base_mass);FLAG(17,run.has_proposal);
 ID(18,run.proposal_variant);UINT(19,run.proposal_attempt);UINT(20,run.proposal_index[0]);UINT(21,run.proposal_index[1]);UINT(22,run.proposal_index[2]);
 REAL(23,run.started_at);REAL(24,run.finished_at);REAL(25,run.decided_at);
 /* the stamps are times: finite, not negative, and the run's own never go backwards (a decision is after the end, the end after the start) */
 if(!isfinite(run.started_at)||!isfinite(run.finished_at)||!isfinite(run.decided_at)||run.started_at<0||run.finished_at<0||run.decided_at<0||(run.finished_at&&run.finished_at<run.started_at)||(run.decided_at&&run.decided_at<run.finished_at))goto bad;
 if(!lab_task_run_restore(&run,state)||run.reason>=LAB_TASK_REASONS||run.end>=LAB_TASK_ENDS||run.engine>LAB_TASK_ENGINE_EXTERNAL||run.engine!=run.definition.engine)goto bad;
 if(run.attempts>LAB_TASK_ATTEMPTS||run.evaluations>run.attempts||run.seconds<0)goto bad;
 if(strlen(t->token[26])>=sizeof run.client||strlen(t->token[27])>=sizeof run.session_provider||strlen(t->token[28])>=sizeof run.session_model)goto bad;
 strcpy(run.client,t->token[26]);strcpy(run.session_provider,t->token[27]);strcpy(run.session_model,t->token[28]);
 LabTaskRun *grown=realloc(j->runs,(j->run_count+1)*sizeof *grown);if(!grown)return lab_result(LAB_OOM,0,"journal allocation");
 j->runs=grown;j->runs[j->run_count++]=run;return lab_result(LAB_OK,task,"run read");
bad:return lab_result(LAB_MALFORMED,0,"invalid task run record");
}
static LabTaskRun *last_run(LabTaskJournal *j,LabId task){return j->run_count&&j->runs[j->run_count-1].definition.id==task?j->runs+j->run_count-1:NULL;}
static LabResult read_attempt(LabTaskJournal *j,const LabTokens *t){
 if(t->count!=17)goto bad;
 LabTaskAttempt a={0};LabId task;unsigned flags;ID(1,task);UINT(2,a.index);UINT(3,flags);
 LabTaskRun *run=last_run(j,task);if(!run||flags>7)goto bad;
 unsigned seen=0;for(size_t i=0;i<j->attempt_count;i++)seen+=j->attempts[i].task==task;
 if(a.index!=seen||a.index>=run->attempts||j->attempt_count>=LAB_TASK_JOURNAL_ATTEMPTS)goto bad;
 if(j->attempt_count&&j->result_read!=j->attempts[j->attempt_count-1].count)goto bad;       /* the attempt before this one has all of its results */
 a.task=task;a.baseline=flags&1u;a.admissible=(flags&2u)!=0;a.failed=(flags&4u)!=0;
 UINT(4,a.grid[0]);UINT(5,a.grid[1]);UINT(6,a.grid[2]);REAL(7,a.value[0]);REAL(8,a.value[1]);REAL(9,a.value[2]);FLAG(10,a.has_objective);REAL(11,a.objective);FLAG(12,a.mass_known);REAL(13,a.mass);REAL(14,a.at);UINT(15,a.count);
 if(!isfinite(a.at)||a.at<0||(run->started_at&&a.at&&a.at<run->started_at)||(run->finished_at&&a.at>run->finished_at))goto bad;
 if(j->attempt_count){const LabTaskAttempt *before=&j->attempts[j->attempt_count-1];if(before->task==task&&a.at<before->at)goto bad;}   /* the stamps of a run never go backwards, an unrecorded one cannot follow a recorded one */
 if(a.count>LAB_TASK_REQUIREMENTS||strlen(t->token[16])>=sizeof a.reason)goto bad;
 strcpy(a.reason,t->token[16]);
 {LabTaskAttempt *grown=realloc(j->attempts,(j->attempt_count+1)*sizeof *grown);if(!grown)return lab_result(LAB_OOM,0,"journal allocation");j->attempts=grown;j->attempts[j->attempt_count++]=a;j->result_read=0;}
 return lab_result(LAB_OK,task,"attempt read");
bad:return lab_result(LAB_MALFORMED,0,"invalid task attempt record");
}
static LabResult read_result(LabTaskJournal *j,const LabTokens *t){
 if(t->count!=19||!j->attempt_count)goto bad;
 LabTaskResult x={0};LabId task,requirement;unsigned index,slot,flags;ID(1,task);UINT(2,index);UINT(3,slot);ID(4,requirement);
 LabTaskAttempt *a=j->attempts+j->attempt_count-1;
 if(a->task!=task||a->index!=index||slot!=j->result_read||slot>=a->count)goto bad;
 x.requirement=requirement;UINT(5,x.quantity);UINT(6,x.sense);UINT(7,x.verdict);UINT(8,x.why);UINT(9,x.confidence);UINT(10,flags);
 REAL(11,x.value);REAL(12,x.band);REAL(13,x.limit);REAL(14,x.margin);REAL(15,x.margin_low);UINT(16,x.verified_scope);UINT(17,x.not_verified_scope);
 if(x.quantity>=LAB_REQ_QUANTITIES||x.sense>LAB_REQ_AT_LEAST||x.verdict>LAB_VERDICT_UNDETERMINED||x.why>=LAB_WHY_COUNT||x.confidence>LAB_CONFIDENCE_VERIFIED||flags>15)goto bad;
 if(((uint64_t)x.verified_scope>>LAB_SCOPE_COUNT)||((uint64_t)x.not_verified_scope>>LAB_SCOPE_COUNT)||strlen(t->token[18])>=sizeof x.why_text)goto bad;
 x.has_value=flags&1u;x.has_band=(flags&2u)!=0;x.margin_ok=(flags&4u)!=0;x.margin_difference=(flags&8u)!=0;strcpy(x.why_text,t->token[18]);
 a->result[slot]=x;j->result_read++;return lab_result(LAB_OK,task,"result read");
bad:return lab_result(LAB_MALFORMED,0,"invalid task result record");
}
LabResult lab_task_read(LabProject *p,LabTaskJournal *j,const LabTokens *t){
 if(!strcmp(t->token[0],"TASK")){
  LabTask d;if(!read_definition(t,&d)||(p->tasks_count&&d.id<=p->tasks[p->tasks_count-1].id)||p->tasks_count>=LAB_TASK_LIMIT)return lab_result(LAB_MALFORMED,0,"invalid task record");
  return lab_append_tasks(p,&d);
 }
 if(!j)return lab_result(LAB_MALFORMED,0,"task journal record outside a project load");
 if(!strcmp(t->token[0],"TASK_RUN_DEFINITION")){
  if(j->has_pending||!read_definition(t,&j->pending))return lab_result(LAB_MALFORMED,0,"invalid task run definition");
  j->has_pending=true;return lab_result(LAB_OK,j->pending.id,"run definition read");
 }
 if(!strcmp(t->token[0],"TASK_RUN"))return read_run(j,t);
 if(!strcmp(t->token[0],"TASK_RUN_TEXT")){
  LabId task;if(t->count!=4||!lab_parse_id(t->token[1],&task))goto bad;
  LabTaskRun *run=last_run(j,task);if(!run||strlen(t->token[2])>=sizeof run->summary||strlen(t->token[3])>=sizeof run->note)goto bad;
  strcpy(run->summary,t->token[2]);strcpy(run->note,t->token[3]);return lab_result(LAB_OK,task,"run text read");
 }
 if(!strcmp(t->token[0],"TASK_ATTEMPT"))return read_attempt(j,t);
 if(!strcmp(t->token[0],"TASK_RESULT"))return read_result(j,t);
bad:return lab_result(LAB_MALFORMED,0,"invalid task record");
}
/* After the last line: every run has all of its attempts, every attempt all of its results, and nothing is left half read. */
LabResult lab_task_journal_check(const LabTaskJournal *j){
 if(j->has_pending)return lab_result(LAB_MALFORMED,0,"a task run definition without its run");
 for(size_t i=0;i<j->run_count;i++){
  unsigned seen=0;for(size_t k=0;k<j->attempt_count;k++)seen+=j->attempts[k].task==j->runs[i].definition.id;
  if(seen!=j->runs[i].attempts)return lab_result(LAB_MALFORMED,j->runs[i].definition.id,"a task run lacks attempts");
 }
 if(j->attempt_count&&j->result_read!=j->attempts[j->attempt_count-1].count)return lab_result(LAB_MALFORMED,j->attempts[j->attempt_count-1].task,"a task attempt lacks results");
 return lab_result(LAB_OK,0,"journal consistent");
}
