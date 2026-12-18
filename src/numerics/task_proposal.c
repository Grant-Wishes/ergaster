#include "lab/task_engine.h"
#include "lab/cad.h"
#include "lab/variant.h"
#include "lab/platform.h"
#include "internal.h"
#include "task_internal.h"
#include <inttypes.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* Phase 24C. What a proposal means for the model and the bridge for external agents (task_engine.h). The proposal of a run is an ordinary project VARIANT (24B), created at the end of the run by one
   undoable command and never applied to the baseline; accepting is the promotion of that variant, one undoable Command Core transaction; rejecting leaves the variant in the project, archived, for
   the person to delete. An external agent works through the same frozen context as the local engine: it supplies results, the core supplies every verdict. */

/* ---- the proposal variant ---- */
static void clip_utf8(char *s,size_t capacity){
 size_t n=strlen(s);if(n>=capacity){n=capacity-1;s[n]=0;}
 while(n>0&&((unsigned char)s[n-1]&0xC0)==0x80)n--;
 if(n>0&&(unsigned char)s[n-1]>=0xC0)n--;
 s[n]=0;
}
static bool name_taken(const LabProject *p,const char *name){for(size_t i=0;i<lab_variant_count(p);i++)if(!strcmp(lab_variant_at(p,i)->name,name))return true;return false;}
LabId lab_task_create_proposal_variant(LabEditor *live,const LabTaskRun *run,unsigned attempt,char *message,size_t capacity){
 const LabProject *p=lab_project(live);const LabTaskAttempt *a=run?lab_task_attempt(live,run->definition.id,attempt):NULL;
 if(message&&capacity)message[0]=0;
 if(!a||!a->admissible){if(message)snprintf(message,capacity,"the attempt is not admissible");return 0;}
 if(lab_in_transaction(live)){if(message)snprintf(message,capacity,"the project is inside a transaction");return 0;}
 size_t k[LAB_TASK_VARIABLES]={0};for(unsigned i=0;i<run->definition.variable_count;i++)k[i]=a->grid[i];
 LabVariant v={.version=LAB_VARIANT_VERSION};
 v.count=(unsigned)lab_task_overrides(p,&run->definition,k,v.parameter,v.expression);
 if(!v.count){if(message)snprintf(message,capacity,"the proposal has no override");return 0;}
 char base[96];snprintf(base,sizeof base,"Proposal: %.80s",run->definition.name);clip_utf8(base,sizeof base-6);
 snprintf(v.name,sizeof v.name,"%s",base);
 for(unsigned n=2;name_taken(p,v.name)&&n<100;n++)snprintf(v.name,sizeof v.name,"%.84s (%u)",base,n);
 snprintf(v.note,sizeof v.note,"Proposed by the task \"%.60s\" (%.40s); the baseline is untouched",run->definition.name,run->client);clip_utf8(v.note,sizeof v.note);
 LabCommand c={.kind=LAB_SET_VARIANT,.variant=v};LabResult r=lab_apply(live,&c);
 if(r.code){if(message)snprintf(message,capacity,"%s",r.message);return 0;}
 return r.id;
}

/* ---- staleness ---- */
bool lab_task_run_stale(const LabEditor *e,const LabTaskRun *run,char *reason,size_t capacity){
 const LabProject *p=lab_project(e);
 if(lab_definition_hash(p)!=run->base_hash){if(reason)snprintf(reason,capacity,"the model changed since the run started: its results describe another definition");return true;}
 LabRequirement requirements[LAB_TASK_REQUIREMENTS];
 for(unsigned i=0;i<run->definition.requirement_count;i++){
  const LabRequirement *r=lab_requirement(p,run->definition.requirement[i]);
  if(!r){if(reason)snprintf(reason,capacity,"a requirement the run was judged against no longer exists");return true;}
  requirements[i]=*r;
 }
 if(lab_requirements_hash(requirements,run->definition.requirement_count)!=run->requirements_hash){if(reason)snprintf(reason,capacity,"a requirement was edited since the run: its verdicts were judged against the former limits");return true;}
 if(reason&&capacity)reason[0]=0;
 return false;
}
bool lab_task_proposal_in_baseline(const LabEditor *e,const LabTaskRun *run){
 if(!run->has_proposal)return false;
 const LabProject *p=lab_project(e);
 for(unsigned i=0;i<run->definition.variable_count;i++){
  const LabTaskVariable *v=run->definition.variable+i;double want=lab_task_value(v,run->proposal_index[i]);
  for(unsigned k=0;k<v->count;k++){LabQuantity q;if(lab_parameter_value(p,v->parameter[k],&q).code||fabs(q.value-want)>1e-9*fmax(fabs(want),1e-30))return false;}
 }
 return true;
}

/* ---- accept and reject ---- */
LabResult lab_task_accept(LabEditor *e,LabId task){
 const LabTaskRun *run=lab_task_run(e,task);
 LabResult can=lab_task_can(run?(LabTaskState)run->state:LAB_TASK_DRAFT,LAB_TASK_EVENT_ACCEPT);if(can.code)return can;
 char reason[200];
 if(lab_task_run_stale(e,run,reason,sizeof reason)){char m[240];snprintf(m,sizeof m,"STALE: %s; run the task again",reason);return lab_result(LAB_CONFLICT,task,m);}
 if(!run->has_proposal)return lab_result(LAB_CONFLICT,task,"the run has no proposal");
 if(lab_task_proposal_in_baseline(e,run))return lab_task_run_decide(e,task,LAB_TASK_EVENT_ACCEPT,0);   /* nothing to change: the baseline already holds the proposal */
 if(lab_in_transaction(e))return lab_result(LAB_CONFLICT,task,"finish the open transaction first: accepting is one undoable step of its own");
 const LabProject *p=lab_project(e);
 size_t k[LAB_TASK_VARIABLES]={0};for(unsigned i=0;i<run->definition.variable_count;i++)k[i]=run->proposal_index[i];
 LabId parameters[LAB_VARIANT_OVERRIDES];char expressions[LAB_VARIANT_OVERRIDES][LAB_EXPR_CAP];
 size_t n=lab_task_overrides(p,&run->definition,k,parameters,expressions);
 LabId variant=run->proposal_variant;const LabVariant *existing=variant?lab_variant(p,variant):NULL;
 if(existing){
  /* the variant must still be what the engine proposed: variants are editable, and promoting an edited one would apply something nobody judged */
  bool same=existing->count==n;
  for(size_t i=0;same&&i<n;i++)same=existing->parameter[i]==parameters[i]&&!strcmp(existing->expression[i],expressions[i]);
  if(!same)return lab_result(LAB_CONFLICT,variant,"the proposal variant was edited since the run: its values are no longer the ones that were judged; reject the proposal and run the task again");
 }
 LabResult begun=lab_begin(e);if(begun.code)return begun;
 LabId recreated=0;
 if(!existing){
  LabVariant v={.version=LAB_VARIANT_VERSION,.count=(unsigned)n};
  for(size_t i=0;i<n;i++){v.parameter[i]=parameters[i];memcpy(v.expression[i],expressions[i],LAB_EXPR_CAP);}
  snprintf(v.name,sizeof v.name,"Proposal: %.80s",run->definition.name);clip_utf8(v.name,sizeof v.name-6);
  for(unsigned c=2;name_taken(lab_project(e),v.name)&&c<100;c++)snprintf(v.name,sizeof v.name,"Proposal: %.70s (%u)",run->definition.name,c);
  snprintf(v.note,sizeof v.note,"Created at acceptance from the recorded proposal");
  LabCommand c={.kind=LAB_SET_VARIANT,.variant=v};LabResult made=lab_apply(e,&c);
  if(made.code){if(lab_in_transaction(e))(void)lab_rollback(e);return made;}
  variant=recreated=made.id;
 }
 LabCommand promote={.kind=LAB_PROMOTE_VARIANT,.id=variant,.other=1};LabResult promoted=lab_apply(e,&promote);
 if(promoted.code){if(lab_in_transaction(e))(void)lab_rollback(e);return promoted;}
 LabResult committed=lab_commit(e);if(committed.code){(void)lab_rollback(e);return committed;}
 return lab_task_run_decide(e,task,LAB_TASK_EVENT_ACCEPT,recreated);
}
LabResult lab_task_reject(LabEditor *e,LabId task){return lab_task_run_decide(e,task,LAB_TASK_EVENT_REJECT,0);}

/* ---- the bridge ---- */
LabResult lab_task_claim_start(LabEditor *live,LabId task,const char *client,const char *provider,const char *model,LabTaskClaim *claim){
 if(!live||!claim)return lab_result(LAB_INVALID,task,"invalid claim request");
 memset(claim,0,sizeof *claim);
 const LabTask *t=lab_task(lab_project(live),task);if(!t)return lab_result(LAB_NOT_FOUND,task,"task not found");
 if(t->engine!=LAB_TASK_ENGINE_EXTERNAL)return lab_result(LAB_CONFLICT,task,"this task is for the local engine: it cannot be claimed");
 LabResult can=lab_task_can(lab_task_state(live,task),LAB_TASK_EVENT_CLAIM);if(can.code)return can;
 LabTaskContext *context=NULL;LabResult r=lab_task_context_create(live,task,&context);if(r.code)return r;
 LabTaskStart start={.event=LAB_TASK_EVENT_CLAIM,.client=client,.provider=provider,.model=model,.base_hash=lab_task_context_base_hash(context),.requirements_hash=lab_task_context_requirements_hash(context)};
 start.base_mass_known=lab_task_context_base_mass(context,&start.base_mass);lab_task_context_points(context,start.points);
 r=lab_task_run_start(live,task,&start);if(r.code){lab_task_context_destroy(context);return r;}
 claim->context=context;return lab_result(LAB_OK,task,"task claimed");
}
void lab_task_claim_release(LabTaskClaim *claim){if(claim){lab_task_context_destroy(claim->context);claim->context=NULL;}}
LabResult lab_task_claim_attempt(LabEditor *live,LabId task,LabTaskClaim *claim,const size_t *k,LabRequirementLookup lookup,void *user,LabTaskAttempt *recorded){
 if(!live||!claim||!claim->context)return lab_result(LAB_INVALID,task,"the task is not claimed by this client");
 const LabTaskRun *run=lab_task_run(live,task);
 LabResult can=lab_task_can(run?(LabTaskState)run->state:LAB_TASK_DRAFT,LAB_TASK_EVENT_ATTEMPT);if(can.code)return can;
 const LabTask *t=lab_task_context_task(claim->context);
 if(k){
  if(run->evaluations>=t->max_evaluations)return lab_result(LAB_CONFLICT,task,"BUDGET_EXHAUSTED: the evaluation budget of the task is used up");
  for(unsigned i=0;i<run->attempts;i++){
   const LabTaskAttempt *a=lab_task_attempt(live,task,i);if(!a||a->baseline)continue;
   bool same=true;for(unsigned v=0;v<t->variable_count;v++)same&=a->grid[v]==k[v];
   if(same){char m[160];snprintf(m,sizeof m,"this point was already recorded as attempt %u",i);return lab_result(LAB_CONFLICT,task,m);}
  }
 }
 LabProject point;LabResult m=lab_task_context_materialize(claim->context,k,&point);if(m.code)return m;
 LabRequirementOutcome outcomes[LAB_TASK_REQUIREMENTS];
 LabResult judged=lab_task_context_judge(claim->context,&point,lookup,user,outcomes);
 if(judged.code){lab_project_free(&point);return judged;}
 /* a mass is judged from the definition alone: it does not say that the client solved anything. What must be judged is a requirement that needs a result, when the task has one */
 bool any=false,needs_result=false;
 for(unsigned i=0;i<t->requirement_count;i++){
  const LabRequirement *requirement=lab_requirement(lab_task_context_base(claim->context),t->requirement[i]);
  if(requirement&&requirement->quantity==LAB_REQ_MASS)continue;
  needs_result=true;any|=outcomes[i].verdict!=LAB_VERDICT_NOT_EVALUATED;
 }
 if(needs_result&&!any){
  char message[200];snprintf(message,sizeof message,"nothing could be judged: the session holds no result for the definition of this point (model hash %" PRIu64 "); solve the verification studies on it first",lab_definition_hash(&point));
  lab_project_free(&point);return lab_result(LAB_CONFLICT,task,message);
 }
 LabTaskAttempt a;lab_task_context_attempt(claim->context,k,&point,outcomes,NULL,&a);lab_project_free(&point);
 LabResult added=lab_task_attempt_add(live,task,&a);if(added.code)return added;
 if(recorded)*recorded=*lab_task_attempt(live,task,lab_task_run(live,task)->attempts-1);
 return lab_result(LAB_OK,task,"attempt recorded");
}
/* the best admissible attempt of a run by its objective (REACH: the least change from the baseline attempt); false when there is none */
static bool best_attempt(const LabEditor *e,const LabTaskRun *run,unsigned *index){
 const LabTask *t=&run->definition;const LabTaskAttempt *base=lab_task_attempt(e,t->id,0);if(base&&!base->baseline)base=NULL;
 bool found=false;double best=0;
 for(unsigned i=0;i<run->attempts;i++){
  const LabTaskAttempt *a=lab_task_attempt(e,t->id,i);if(!a||!a->admissible)continue;
  double cost=0;
  if(t->sense==LAB_TASK_REACH){for(unsigned v=0;v<t->variable_count;v++)cost+=base?fabs(a->value[v]-base->value[v])/t->variable[v].step:0;}
  else if(a->has_objective)cost=t->sense==LAB_TASK_MAXIMIZE?-a->objective:a->objective;
  if(!found||cost<best){found=true;best=cost;*index=i;}
 }
 return found;
}
LabResult lab_task_claim_finish(LabEditor *live,LabId task,LabTaskClaim *claim,bool propose,unsigned attempt,LabId variant,LabTaskReason reason,const char *note){
 const LabTaskRun *run=lab_task_run(live,task);if(!run)return lab_result(LAB_NOT_FOUND,task,"the task has no run");
 LabTaskFinish f={.reason=reason,.note=note,.seconds=0};
 if(propose){
  const LabTaskAttempt *a=lab_task_attempt(live,task,attempt);
  if(!a||!a->admissible)return lab_result(LAB_CONFLICT,task,"the proposal is not backed by a recorded admissible attempt: every requirement must have MET in it");
  f.event=LAB_TASK_EVENT_PROPOSE;f.has_proposal=true;f.proposal_attempt=attempt;if(f.reason==LAB_TASK_REASON_NONE)f.reason=LAB_TASK_SEARCH_COMPLETE;
  for(unsigned i=0;i<run->definition.variable_count;i++)f.proposal_index[i]=a->grid[i];
  const LabTaskAttempt *base=lab_task_attempt(live,task,0);bool no_change=base&&base->baseline;
  for(unsigned i=0;no_change&&i<run->definition.variable_count;i++)if(fabs(a->value[i]-base->value[i])>1e-9*fmax(fabs(a->value[i]),1e-30))no_change=false;
  if(variant)f.proposal_variant=variant;                                          /* a variant the client saved with draft.save_as_variant and committed: validated by the caller against the attempt */
  else if(!no_change&&!claim->journal_only){
   if(lab_in_transaction(live))return lab_result(LAB_CONFLICT,task,"finish the open transaction first: the proposal variant would enter the gesture of the person");
   char message[160];f.proposal_variant=lab_task_create_proposal_variant(live,run,attempt,message,sizeof message);
  }
 }else f.event=reason==LAB_TASK_CLIENT_CLOSED?LAB_TASK_EVENT_CANCEL:LAB_TASK_EVENT_NO_SOLUTION;
 if(!propose&&f.reason==LAB_TASK_REASON_NONE)f.reason=f.event==LAB_TASK_EVENT_CANCEL?LAB_TASK_CLIENT_CLOSED:LAB_TASK_NO_ADMISSIBLE_POINT;
 char summary[LAB_TASK_SUMMARY];lab_task_summary(live,task,&f,summary,sizeof summary);f.summary=summary;
 LabResult r=lab_task_run_finish(live,task,&f);
 if(!r.code)lab_task_claim_release(claim);
 return r;
}
/* An external run that the client has stopped serving ends by itself when its budget is spent: the best admissible attempt is proposed, or there is no solution. `elapsed` is the seconds since the claim. */
LabResult lab_task_claim_expire(LabEditor *live,LabId task,LabTaskClaim *claim,double elapsed,bool *ended){
 if(ended)*ended=false;
 const LabTaskRun *run=lab_task_run(live,task);if(!run||run->state!=LAB_TASK_RUNNING)return lab_result(LAB_OK,task,"not running");
 const LabTask *t=&run->definition;
 bool budget=run->evaluations>=t->max_evaluations,time=t->max_seconds>0&&elapsed>=t->max_seconds;
 if(!budget&&!time)return lab_result(LAB_OK,task,"within budget");
 unsigned best=0;bool any=best_attempt(live,run,&best);
 if(any&&lab_in_transaction(live))return lab_result(LAB_OK,task,"waiting for the open transaction");
 LabResult r=lab_task_claim_finish(live,task,claim,any,best,0,time?LAB_TASK_TIME_EXHAUSTED:LAB_TASK_BUDGET_EXHAUSTED,time?"the time budget ended the run":"the evaluation budget ended the run");
 if(!r.code&&ended)*ended=true;
 return r;
}
