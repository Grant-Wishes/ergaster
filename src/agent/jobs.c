#include "agent_internal.h"
#include "lab/dependency.h"
#include "lab/job.h"
#include "lab/variant.h"
#include "internal.h"
#include <inttypes.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* Phase 24B-E. Engineering API v2: solves that do not block the host. solve.start / solve.status / solve.cancel wrap the job module (include/lab/job.h) in the rules of a session.
   Contract (docs/ASYNC_SOLVES.md, AGENT_SESSIONS.md):
   * Starting a solve is not a lifecycle event: it is not in the 70-pair table of the state machine and changes no status. What the state of the session decides is whether the job may go on.
   * The job owns everything it uses (it receives a frozen copy of the definition, a budget as a number, a deadline as a time) and never sees an AgentSession.
   * A job counts against the experiment budget while it runs (a pending reservation, so that concurrent starts cannot exceed max_experiments); a failed or cancelled job gives the reservation
     back (a synchronous solve that fails consumes nothing either); a successful one becomes a result of the session, in the order in which results are PUBLISHED, which is the order they end.
   * Publication happens on the authoritative thread only, when somebody asks (solve.status) or at the next tick: the result is moved into the session in one step, so a reader sees all of it or none.
   * session.cancel raises the flag of the session's jobs; a CANCELLED or ENDED session publishes nothing and its jobs are dropped; an APPLIED or REJECTED session lets running jobs finish
     (a finished session keeps its solves and its experiments, AGENT_SESSIONS.md).
   * solve.status and solve.cancel are control calls: they answer after the session was cancelled or ended, so a client can always find out what happened to its jobs. */
static LabResult res(LabCode code,LabId id,const char *message){LabResult r={.code=code,.id=id};snprintf(r.message,sizeof r.message,"%s",message);return r;}
static AgentJob *find(AgentSession *s,uint64_t job){for(size_t k=0;k<s->job_count;k++)if(s->jobs[k].job==job)return s->jobs+k;return NULL;}
static bool ended(LabJobState state){return state>=LAB_JOB_SUCCEEDED;}

/* Move a finished job's result into the session (or drop it when the session may not keep it), release its reservation. Authoritative thread. */
static void publish(LabAgentHost *h,AgentSession *s,AgentJob *j){
 LabJobStatus st;if(j->settled||!lab_job_status(h->jobs,j->job,&st)||!ended(st.state))return;
 j->settled=true;
 if(j->kind==LAB_JOB_VERIFICATION)s->pending_levels-=j->levels;else s->pending_jobs--;
 bool keep=st.state==LAB_JOB_SUCCEEDED&&s->state!=AGENT_CANCELLED&&s->state!=AGENT_ENDED;
 void *result=NULL;LabResult taken=st.state==LAB_JOB_SUCCEEDED?lab_job_take(h->jobs,j->job,&result):res(LAB_CONFLICT,j->job,"no result");
 if(taken.code||!result)return;
 if(!keep){
  if(j->kind==LAB_JOB_STRUCTURAL)lab_structural_result_destroy(result);else if(j->kind==LAB_JOB_VERIFICATION)lab_verification_destroy(result);else lab_thermal_fem_destroy(result);
  j->dropped=true;return;
 }
 switch(j->kind){
 case LAB_JOB_STRUCTURAL:s->structural_runs[s->structural_count++]=result;j->result=(unsigned)s->structural_count;break;
 case LAB_JOB_VERIFICATION:{LabVerificationResult *v=result;s->verification_runs[s->verification_count++]=v;s->verification_levels+=j->levels;s->steps+=v->steps;j->result=(unsigned)s->verification_count;break;}
 default:s->thermal_fem_runs[s->thermal_fem_count++]=result;j->result=(unsigned)s->thermal_fem_count;
 }
 j->published=true;
}
void lab_agent_jobs_tick(LabAgentHost *h){
 if(!h||!h->jobs)return;
 for(size_t n=0;n<h->count;n++){
  AgentSession *s=h->sessions+n;
  for(size_t k=0;k<s->job_count;k++){
   AgentJob *j=s->jobs+k;if(j->settled)continue;
   if(s->state==AGENT_CANCELLED||s->state==AGENT_ENDED)(void)lab_job_cancel(h->jobs,j->job);   /* a session that is over does not keep working */
  }
 }
 lab_jobs_poll(h->jobs);
 for(size_t n=0;n<h->count;n++)for(size_t k=0;k<h->sessions[n].job_count;k++)publish(h,h->sessions+n,h->sessions[n].jobs+k);
}
void lab_agent_jobs_cancel(LabAgentHost *h,AgentSession *s){if(h&&h->jobs&&s)for(size_t k=0;k<s->job_count;k++)if(!s->jobs[k].settled)(void)lab_job_cancel(h->jobs,s->jobs[k].job);}

static const char *kind_name(LabJobKind k){return lab_job_kind_name(k);}
/* Phase 24D-B: a job is current when the study (or the ladder) it solves has the dependency it had when the job started in the definition of the moment; an edit of something else does not stale it. */
static bool job_current(const LabJobStatus *st,const LabProject *definition){
 if(!st->dependency_known)return false;
 LabDependencyContext *c=lab_dependency_context_create(definition);if(!c)return false;
 LabDependency d=st->kind==LAB_JOB_STRUCTURAL?lab_dependency_structural(c,st->target):st->kind==LAB_JOB_VERIFICATION?lab_dependency_verification(c,st->target):lab_dependency_thermal_fem(c,st->target);
 lab_dependency_context_destroy(c);return d.known&&d.hash==st->dependency;
}
static void status_json(LabAgentHost *h,AgentSession *s,const LabProject *current,AgentJob *j,LabJobStatus *st,LabJsonWriter *w){
 /* stale is decided NOW, against the definition the session sees at this moment (or the variant's materialization), never when the job ended */
 bool stale=true;
 if(j->variant){LabEditor *m=NULL;if(!lab_variant_materialize(current,j->variant-1,&m).code){stale=!job_current(st,lab_project(m));lab_editor_destroy(m);}}
 else stale=!job_current(st,current);
 lab_json_write(w,"{\"job\":\"%" PRIu64 "\",\"kind\":\"%s\",\"target\":\"%" PRIu64 "\",\"state\":\"%s\",\"phase\":\"%s\",\"progress\":{\"done\":%.17g,\"total\":%.17g,\"fraction\":%.6f,\"level\":%u,\"levels\":%u},",
  st->id,kind_name(st->kind),st->target,lab_job_state_name(st->state),lab_progress_phase_name(st->phase),st->done,st->total,st->fraction,st->level,st->levels);
 lab_json_write(w,"\"elapsed_s\":%.6f,\"cancel_requested\":%s,\"deadline_exceeded\":%s,\"polls\":%u,\"revision\":\"%" PRIu64 "\",\"definition_hash\":\"%" PRIu64 "\",\"variant\":\"%" PRIu64 "\",\"stale\":%s",
  st->elapsed_seconds,st->cancel_requested?"true":"false",st->deadline_exceeded?"true":"false",st->polls,st->revision,st->definition_hash,j->variant?j->variant-1:0,stale?"true":"false");
 if(j->published)lab_json_write(w,",\"result\":{\"id\":\"%u\",\"kind\":\"%s\",\"read_with\":\"%s\"}",j->result,kind_name(j->kind),j->kind==LAB_JOB_STRUCTURAL?"structural.result.summary":j->kind==LAB_JOB_VERIFICATION?"verification.result.inspect":"thermal_fem.result.summary");
 if(st->state==LAB_JOB_FAILED||st->state==LAB_JOB_CANCELLED){lab_json_write(w,",\"error\":{\"code\":");lab_json_quote(w,lab_code_name(st->result.code));lab_json_write(w,",\"message\":");lab_json_quote(w,st->result.message);lab_json_write(w,"}");}
 if(j->dropped)lab_json_write(w,",\"dropped\":true");
 lab_json_write(w,"}");
 (void)h;(void)s;
}

LabResult lab_agent_jobs(LabAgentHost *h,AgentSession *s,const LabProject *p,const char *name,const LabJson *j,unsigned a,LabJsonWriter *w){
 if(!h->jobs)return res(LAB_OOM,0,"the job manager is unavailable");
 if(!strcmp(name,"solve.start")){
  const char *kind_text=lab_json_string(j,lab_json_get(j,a,"kind"));LabId id;
  if(!kind_text||!lab_json_id(j,lab_json_get(j,a,"id"),&id)||!id)return res(LAB_INVALID,0,"kind (structural, verification, thermal_fem) and the study ID are required");
  LabJobKind kind=!strcmp(kind_text,"structural")?LAB_JOB_STRUCTURAL:!strcmp(kind_text,"verification")?LAB_JOB_VERIFICATION:!strcmp(kind_text,"thermal_fem")?LAB_JOB_THERMAL_FEM:LAB_JOB_KINDS;
  if(kind==LAB_JOB_KINDS)return res(LAB_INVALID,id,"kind must be structural, verification or thermal_fem");
  LabComputeBackend backend;LabResult preference=lab_agent_compute_backend(s,j,a,&backend);if(preference.code)return preference;
  double timeout=0,budget_mb=0;unsigned n=lab_json_get(j,a,"timeout_s");if(n&&(!lab_json_number(j,n,&timeout)||!(timeout>=1)||timeout>86400))return res(LAB_INVALID,id,"timeout_s must be 1..86400");
  n=lab_json_get(j,a,"memory_budget_mb");if(n&&(!lab_json_number(j,n,&budget_mb)||!(budget_mb>=0)||budget_mb>1e9))return res(LAB_INVALID,id,"memory_budget_mb must be a number of megabytes (0: automatic)");
  LabId variant=0;bool has_variant=lab_json_get(j,a,"variant")!=0;if(has_variant&&!lab_json_id(j,lab_json_get(j,a,"variant"),&variant))return res(LAB_INVALID,id,"variant must be an ID string (\"0\" is the baseline)");
  if(s->job_count>=LAB_AGENT_JOBS)return res(LAB_CONFLICT,id,"job table of the session is full");
  unsigned levels=0;
  if(kind==LAB_JOB_VERIFICATION){const LabVerificationDefinition *v=lab_verification_study(p,id);if(!v)return res(LAB_NOT_FOUND,id,"verification study missing");levels=v->levels;}
  /* the budgets, as for the synchronous tools, counting what is already running */
  if(AGENT_EXPERIMENTS(s)+(kind==LAB_JOB_VERIFICATION?levels:1)>s->max_experiments||s->structural_count>=LAB_AGENT_RUNS||s->verification_count>=LAB_AGENT_RUNS||s->thermal_fem_count>=LAB_AGENT_RUNS)return res(LAB_CONFLICT,id,"experiment budget exhausted");
  if(kind==LAB_JOB_VERIFICATION&&s->steps>=s->max_steps)return res(LAB_CONFLICT,id,"verification step budget exhausted");
  {LabResult gate=lab_agent_resource_gate(h,id);if(gate.code)return gate;}
  LabEditor *materialized=NULL;const LabProject *judged=p;
  if(has_variant){LabResult m=lab_variant_materialize(p,variant,&materialized);if(m.code)return m;judged=lab_project(materialized);}
  lab_structural_set_memory_budget_mb(budget_mb);   /* as the synchronous solve: the request states the budget, 0 restores the automatic one; the job reads it once, here, and freezes it */
  LabJobRequest request={.kind=kind,.id=id,.backend=backend,.timeout_seconds=timeout,.step_budget=kind==LAB_JOB_VERIFICATION?s->max_steps-s->steps:0};
  uint64_t job;LabResult started=lab_job_start(h->jobs,judged,&request,&job);
  lab_editor_destroy(materialized);
  if(started.code)return started;
  AgentJob *slot=s->jobs+s->job_count++;*slot=(AgentJob){.job=job,.kind=kind,.target=id,.levels=levels,.variant=has_variant?variant+1:0};
  if(kind==LAB_JOB_VERIFICATION)s->pending_levels+=levels;else s->pending_jobs++;
  LabJobStatus st;lab_job_status(h->jobs,job,&st);
  lab_json_write(w,"{\"job\":\"%" PRIu64 "\",\"kind\":\"%s\",\"target\":\"%" PRIu64 "\",\"state\":\"%s\",\"revision\":\"%" PRIu64 "\",\"definition_hash\":\"%" PRIu64 "\",\"variant\":\"%" PRIu64 "\",\"reserved_experiments\":%u}",
   job,kind_name(kind),id,lab_job_state_name(st.state),st.revision,st.definition_hash,variant,kind==LAB_JOB_VERIFICATION?levels:1u);
  return res(LAB_OK,job,"job started");
 }
 if(!strcmp(name,"solve.status")||!strcmp(name,"solve.cancel")){
  lab_agent_jobs_tick(h);
  bool cancel=!strcmp(name,"solve.cancel");LabId job=0;unsigned n=lab_json_get(j,a,"job");
  if(n&&!lab_json_id(j,n,&job))return res(LAB_INVALID,0,"job must be an ID string");
  if(!job&&cancel)return res(LAB_INVALID,0,"job required");
  if(job){
   AgentJob *mine=find(s,job);if(!mine)return res(LAB_NOT_FOUND,job,"job not found in this session");
   if(cancel){(void)lab_job_cancel(h->jobs,job);lab_jobs_poll(h->jobs);publish(h,s,mine);}
   LabJobStatus st;if(!lab_job_status(h->jobs,job,&st))return res(LAB_NOT_FOUND,job,"job not found");
   status_json(h,s,p,mine,&st,w);return res(LAB_OK,mine->published?mine->result:job,cancel?"cancellation requested":"job status");
  }
  lab_json_write(w,"{\"jobs\":[");
  for(size_t k=0;k<s->job_count;k++){LabJobStatus st;if(!lab_job_status(h->jobs,s->jobs[k].job,&st))continue;if(k)lab_json_write(w,",");status_json(h,s,p,s->jobs+k,&st,w);}
  lab_json_write(w,"],\"running\":%zu,\"pending_experiments\":%u}",lab_jobs_running(h->jobs),s->pending_jobs+s->pending_levels);
  return res(LAB_OK,0,"jobs");
 }
 return res(LAB_NOT_FOUND,0,"unknown job tool");
}
