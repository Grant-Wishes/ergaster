#include "agent_internal.h"
#include "lab/task_engine.h"
#include "lab/variant.h"
#include "lab/cad.h"
#include "lab/parameters.h"
#include "internal.h"
#include <time.h>
#include <inttypes.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* Phase 24C. Engineering API v2: tasks (docs/TASKS.md, docs/TASK_API.md). A task is a record of the project plus a journal of runs; this file is the tools around them:
     task.set / task.list / task.inspect / task.attempts / task.proposal / task.clone / task.delete   the template, the state and the history of a task (definitions go through the session's draft
                                                                                                         like every other edit; the journal is read from the LIVE editor)
     task.run / task.cancel                                                                             the deterministic engine of the core, stepped by the host tick
     task.claim / task.attempt.record / task.propose / task.finish                                      the bridge for an external agent: the client solves in its own session, the CORE judges
     task.accept / task.reject                                                                          the decision about a proposal
     task.purge                                                                                         gives journal room back: the run of a task whose template was deleted
   A task run is billed to the task's own budget (evaluations, seconds), not to the session's experiment allowance; one local run at a time per host. The identity of a client is what the client
   declared: it is recorded, shown as such, and used to coordinate (a second client cannot write into a claimed task by accident), never to authenticate. Nothing here opens a socket or starts a process. */
static LabResult res(LabCode code,LabId id,const char *message){LabResult r={.code=code,.id=id};snprintf(r.message,sizeof r.message,"%s",message);return r;}
static bool id_arg(const LabJson *j,unsigned a,const char *key,LabId *out){return lab_json_id(j,lab_json_get(j,a,key),out);}
static const char *text_arg(const LabJson *j,unsigned a,const char *key){return lab_json_string(j,lab_json_get(j,a,key));}

/* ---- host state ---- */
static AgentClaim *claim_of(LabAgentHost *h,LabId task){for(size_t i=0;i<LAB_TASK_LIMIT;i++)if(h->claims[i].active&&h->claims[i].task==task)return h->claims+i;return NULL;}
static AgentClaim *claim_slot(LabAgentHost *h){for(size_t i=0;i<LAB_TASK_LIMIT;i++)if(!h->claims[i].active)return h->claims+i;return NULL;}
void lab_agent_tasks_close(LabAgentHost *h){
 if(!h)return;
 if(h->task_runner){lab_task_runner_destroy(h->task_runner);h->task_runner=NULL;}   /* cancels the run it serves: the project is left consistent */
 for(size_t i=0;i<LAB_TASK_LIMIT;i++)if(h->claims[i].active){lab_task_claim_release(&h->claims[i].claim);h->claims[i].active=false;}
}
void lab_agent_tasks_tick(LabAgentHost *h){
 if(!h)return;
 if(h->task_runner){
  if(h->external_runner&&agent_window_ask(h))lab_task_runner_journal_only(h->task_runner);
  LabTaskProgress p=lab_task_runner_step(h->task_runner);
  if(p.done){lab_task_runner_destroy(h->task_runner);h->task_runner=NULL;h->task_runner_task=0;h->external_runner=false;}
 }
 for(size_t i=0;i<LAB_TASK_LIMIT;i++){
  AgentClaim *c=h->claims+i;if(!c->active)continue;
  const LabTaskRun *run=lab_task_run(h->live,c->task);
  if(!run||run->state!=LAB_TASK_RUNNING){lab_task_claim_release(&c->claim);c->active=false;continue;}   /* ended by the user, or by a decision elsewhere */
  if(agent_window_ask(h))c->claim.journal_only=true;
  bool ended=false;(void)lab_task_claim_expire(h->live,c->task,&c->claim,lab_agent_now()-c->started,&ended);
  if(ended)c->active=false;
 }
}

/* ---- JSON ---- */
/* `limit` finite: the display keeps the number on its side of that limit (lab_format_against): a verdict's value, a margin against 1 or 0 */
static void number_against(LabJsonWriter *w,LabFormatKind kind,double value,double band,double limit){
 if(!isfinite(value)){lab_json_write(w,"{\"value\":null,\"display\":\"n/a\"}");return;}
 LabFormatted f;lab_format_against(kind,value,band,limit,&f,NULL);
 lab_json_write(w,"{\"value\":%.17g,\"display\":",value);lab_json_quote(w,f.text);lab_json_write(w,",\"number\":");lab_json_quote(w,f.number);lab_json_write(w,",\"unit\":");lab_json_quote(w,f.unit);lab_json_write(w,",\"significant\":%u}",f.significant);
}
static void number(LabJsonWriter *w,LabFormatKind kind,double value,double band){number_against(w,kind,value,band,NAN);}
static LabFormatKind variable_kind(const LabProject *p,const LabTaskVariable *v){LabUnitKind k=lab_task_variable_kind(p,v);return k==LAB_LENGTH?LAB_FQ_LENGTH:k==LAB_ANGLE?LAB_FQ_ANGLE:LAB_FQ_FACTOR;}
static const char *unit_name(LabUnitKind k){return k==LAB_LENGTH?"length":k==LAB_ANGLE?"angle":"scalar";}
static void scope_mask_json(LabJsonWriter *w,unsigned mask){
 lab_json_write(w,"[");bool first=true;
 for(unsigned c=0;c<LAB_SCOPE_COUNT;c++)if(mask&(1u<<c)){lab_json_write(w,"%s{\"code\":",first?"":",");lab_json_quote(w,lab_scope_name((LabScopeCode)c));lab_json_write(w,",\"text\":");lab_json_quote(w,lab_scope_text((LabScopeCode)c));lab_json_write(w,"}");first=false;}
 lab_json_write(w,"]");
}
static void variables_json(LabJsonWriter *w,const LabProject *p,const LabTask *t,const unsigned *points){
 lab_json_write(w,"[");
 for(unsigned i=0;i<t->variable_count;i++){
  const LabTaskVariable *v=t->variable+i;LabFormatKind kind=variable_kind(p,v);
  lab_json_write(w,"%s{\"index\":%u,\"kind\":",i?",":"",i);lab_json_quote(w,unit_name(lab_task_variable_kind(p,v)));
  lab_json_write(w,",\"parameters\":[");
  for(unsigned k=0;k<v->count;k++){const LabParameter *parameter=lab_parameter(p,v->parameter[k]);lab_json_write(w,"%s{\"id\":\"%" PRIu64 "\",\"name\":",k?",":"",v->parameter[k]);lab_json_quote(w,parameter?parameter->name:"(missing)");lab_json_write(w,"}");}
  lab_json_write(w,"],\"lo\":");number(w,kind,v->lo,-1);lab_json_write(w,",\"hi\":");number(w,kind,v->hi,-1);lab_json_write(w,",\"step\":");number(w,kind,v->step,-1);
  lab_json_write(w,",\"points\":%u,\"safer\":\"%s\"}",points?points[i]:(unsigned)lab_task_points(v),v->safer==LAB_TASK_SAFER_UP?"up":"down");
 }
 lab_json_write(w,"]");
}
static void definition_json(LabJsonWriter *w,const LabProject *p,const LabTask *t,const unsigned *points){
 lab_json_write(w,"{\"id\":\"%" PRIu64 "\",\"name\":",t->id);lab_json_quote(w,t->name);
 lab_json_write(w,",\"sense\":\"%s\",\"objective\":",lab_task_sense_name(t->sense));
 if(t->sense==LAB_TASK_REACH)lab_json_write(w,"\"least change\"");
 else if(t->target==LAB_TASK_OBJECTIVE_MASS)lab_json_write(w,"\"mass\"");
 else lab_json_write(w,"{\"variable\":%u}",t->objective_variable);
 lab_json_write(w,",\"engine\":\"%s\",\"variables\":",lab_task_engine_name(t->engine));variables_json(w,p,t,points);
 lab_json_write(w,",\"requirements\":[");
 for(unsigned i=0;i<t->requirement_count;i++){const LabRequirement *r=lab_requirement(p,t->requirement[i]);lab_json_write(w,"%s{\"id\":\"%" PRIu64 "\",\"name\":",i?",":"",t->requirement[i]);lab_json_quote(w,r?r->name:"(missing)");lab_json_write(w,"}");}
 lab_json_write(w,"],\"budget\":{\"max_evaluations\":%u,\"max_seconds\":%.17g}}",t->max_evaluations,t->max_seconds);
}
void lab_agent_task_write(LabJsonWriter *w,const LabProject *p,const LabTask *t){definition_json(w,p,t,NULL);}
static void assumption_json(LabJsonWriter *w,const LabProject *p,const LabTask *t){
 char text[400];size_t n=0;n+=(size_t)snprintf(text+n,sizeof text-n,"The requirements are assumed not to get harder to meet as");
 for(unsigned i=0;i<t->variable_count&&n+1<sizeof text;i++){
  char names[96];names[0]=0;size_t m=0;
  for(unsigned k=0;k<t->variable[i].count;k++){const LabParameter *parameter=lab_parameter(p,t->variable[i].parameter[k]);m+=(size_t)snprintf(names+m,sizeof names-m,"%s%s",k?", ":"",parameter?parameter->name:"?");}
  n+=(size_t)snprintf(text+n,sizeof text-n,"%s %s %s",i?";":"",names,t->variable[i].safer==LAB_TASK_SAFER_UP?"increases":"decreases");
 }
 lab_json_quote(w,text);
}
static void time_json(LabJsonWriter *w,double seconds);
static void attempt_json(LabJsonWriter *w,const LabProject *p,const LabTask *t,const LabTaskAttempt *a){
 lab_json_write(w,"{\"index\":%u,\"baseline\":%s,\"admissible\":%s,\"failed\":%s,\"at\":",a->index,a->baseline?"true":"false",a->admissible?"true":"false",a->failed?"true":"false");time_json(w,a->at);lab_json_write(w,",\"values\":[");
 for(unsigned i=0;i<t->variable_count;i++){if(i)lab_json_write(w,",");number(w,variable_kind(p,t->variable+i),a->value[i],-1);}
 lab_json_write(w,"],\"grid\":[");for(unsigned i=0;i<t->variable_count;i++)lab_json_write(w,"%s%u",i?",":"",a->grid[i]);
 lab_json_write(w,"],\"objective\":");if(a->has_objective)number(w,t->target==LAB_TASK_OBJECTIVE_MASS?LAB_FQ_MASS:variable_kind(p,t->variable+t->objective_variable),a->objective,-1);else lab_json_write(w,"null");
 lab_json_write(w,",\"mass\":");if(a->mass_known)number(w,LAB_FQ_MASS,a->mass,-1);else lab_json_write(w,"null");
 lab_json_write(w,",\"reason\":");lab_json_quote(w,a->reason);lab_json_write(w,",\"results\":[");
 for(unsigned i=0;i<a->count;i++){
  const LabTaskResult *x=a->result+i;const LabRequirement *r=lab_requirement(p,x->requirement);LabFormatKind kind=lab_requirement_format_kind(x->quantity);
  lab_json_write(w,"%s{\"requirement\":\"%" PRIu64 "\",\"name\":",i?",":"",x->requirement);lab_json_quote(w,r?r->name:"(requirement no longer exists)");
  lab_json_write(w,",\"quantity\":");lab_json_quote(w,lab_requirement_quantity_name(x->quantity));lab_json_write(w,",\"sense\":\"%s\",\"verdict\":",x->sense==LAB_REQ_AT_MOST?"at_most":"at_least");lab_json_quote(w,lab_verdict_name((LabVerdict)x->verdict));
  lab_json_write(w,",\"why\":");lab_json_quote(w,lab_why_name((LabVerdictWhy)x->why));lab_json_write(w,",\"why_text\":");lab_json_quote(w,x->why_text);
  lab_json_write(w,",\"confidence\":");lab_json_quote(w,lab_confidence_name((LabConfidence)x->confidence));
  lab_json_write(w,",\"value\":");if(x->has_value)number_against(w,kind,x->value,x->has_band?x->band:-1,x->limit!=0?x->limit:NAN);else lab_json_write(w,"null");
  lab_json_write(w,",\"limit\":");if(x->limit!=0)number(w,kind,x->limit,-1);else lab_json_write(w,"null");
  lab_json_write(w,",\"margin\":");
  if(x->margin_ok){lab_json_write(w,"{\"kind\":\"%s\",\"value\":",x->margin_difference?"difference":"ratio");number_against(w,x->margin_difference?kind:LAB_FQ_FACTOR,x->margin,-1,x->margin_difference?0:1);lab_json_write(w,",\"low\":");number_against(w,x->margin_difference?kind:LAB_FQ_FACTOR,x->margin_low,-1,x->margin_difference?0:1);lab_json_write(w,"}");}
  else lab_json_write(w,"null");
  lab_json_write(w,",\"scope\":{\"verified\":");scope_mask_json(w,x->verified_scope);lab_json_write(w,",\"not_verified\":");scope_mask_json(w,x->not_verified_scope);lab_json_write(w,"}}");
 }
 lab_json_write(w,"]}");
}
static void proposal_json(LabJsonWriter *w,LabAgentHost *h,const LabProject *p,const LabTaskRun *run){
 if(!run->has_proposal){lab_json_write(w,"null");return;}
 /* In Ask the last point evaluated in the working draft may be exactly
    the proposal. Compare against what the person would actually replace. */
 if(agent_window_ask(h))p=lab_project(h->live);
 const LabTask *t=&run->definition;char reason[200];bool stale=lab_task_run_stale(h->live,run,reason,sizeof reason);
 lab_json_write(w,"{\"attempt\":%u,\"variant\":",run->proposal_attempt);
 if(run->proposal_variant)lab_json_write(w,"{\"id\":\"%" PRIu64 "\",\"exists\":%s}",run->proposal_variant,lab_variant(p,run->proposal_variant)?"true":"false");else lab_json_write(w,"null");
 lab_json_write(w,",\"values\":[");
 for(unsigned i=0;i<t->variable_count;i++){if(i)lab_json_write(w,",");number(w,variable_kind(p,t->variable+i),lab_task_value(t->variable+i,run->proposal_index[i]),-1);}
 lab_json_write(w,"],\"in_baseline\":%s,\"stale\":%s,\"stale_reason\":",lab_task_proposal_in_baseline(h->live,run)?"true":"false",stale?"true":"false");lab_json_quote(w,stale?reason:"");
 const LabTaskAttempt *a=lab_task_attempt(h->live,t->id,run->proposal_attempt);
 lab_json_write(w,",\"can_accept\":%s,\"changes\":[",run->state==LAB_TASK_PROPOSAL_READY&&!stale?"true":"false");
 for(unsigned i=0;i<t->variable_count;i++){
  const LabTaskVariable *v=t->variable+i;
  for(unsigned k=0;k<v->count;k++){
   const LabParameter *parameter=lab_parameter(p,v->parameter[k]);LabQuantity now;bool ok=parameter&&!lab_parameter_value(p,v->parameter[k],&now).code;char expression[LAB_EXPR_CAP];
   lab_task_expression(lab_task_variable_kind(p,v),lab_task_value(v,run->proposal_index[i]),expression);
   lab_json_write(w,"%s{\"parameter\":\"%" PRIu64 "\",\"name\":",(i||k)?",":"",v->parameter[k]);lab_json_quote(w,parameter?parameter->name:"(missing)");lab_json_write(w,",\"current\":");
   if(ok)number(w,variable_kind(p,v),now.value,-1);else lab_json_write(w,"null");lab_json_write(w,",\"proposed\":");number(w,variable_kind(p,v),lab_task_value(v,run->proposal_index[i]),-1);lab_json_write(w,",\"expression\":");lab_json_quote(w,expression);lab_json_write(w,"}");
  }
 }
 lab_json_write(w,"],\"evidence\":");if(a)attempt_json(w,p,t,a);else lab_json_write(w,"null");lab_json_write(w,"}");
}
/* Phase 25A: a time of the journal: null when it was not recorded (0), else the seconds since the epoch and the same moment as ISO 8601 UTC to the millisecond */
static void time_json(LabJsonWriter *w,double seconds){
 if(!(seconds>0)){lab_json_write(w,"null");return;}
 time_t whole=(time_t)floor(seconds);struct tm utc;char text[40]="";
 if(gmtime_r(&whole,&utc)){size_t n=strftime(text,sizeof text,"%Y-%m-%dT%H:%M:%S",&utc);snprintf(text+n,sizeof text-n,".%03dZ",(int)floor((seconds-(double)whole)*1000));}
 lab_json_write(w,"{\"epoch_s\":%.6f,\"utc\":\"%s\"}",seconds,text);
}
static void run_json(LabJsonWriter *w,LabAgentHost *h,const LabProject *p,const LabTaskRun *run){
 char reason[200];bool stale=lab_task_run_stale(h->live,run,reason,sizeof reason);
 lab_json_write(w,"{\"state\":\"%s\",\"engine\":\"%s\",\"client\":",lab_task_state_name((LabTaskState)run->state),lab_task_engine_name(run->engine));lab_json_quote(w,run->client);
 lab_json_write(w,",\"client_declared\":%s,\"session_provider\":",run->engine==LAB_TASK_ENGINE_EXTERNAL?"true":"false");lab_json_quote(w,run->session_provider);lab_json_write(w,",\"session_model\":");lab_json_quote(w,run->session_model);
 lab_json_write(w,",\"identity_note\":");lab_json_quote(w,run->engine==LAB_TASK_ENGINE_EXTERNAL?"declared by the client and not verified; every verdict was computed by the core":"the deterministic engine of the core: no model, no network");
 lab_json_write(w,",\"evaluations\":%u,\"attempts\":%u,\"seconds\":%.6f,\"times\":{\"started\":",run->evaluations,run->attempts,run->seconds);time_json(w,run->started_at);
 lab_json_write(w,",\"finished\":");time_json(w,run->finished_at);lab_json_write(w,",\"decided\":");time_json(w,run->decided_at);
 lab_json_write(w,",\"note\":\"stamped by the core when the event was written to the journal, never decreasing along the run; null: not recorded\"},\"reason\":");lab_json_quote(w,lab_task_reason_name((LabTaskReason)run->reason));
 lab_json_write(w,",\"search_end\":");lab_json_quote(w,lab_task_end_name((LabTaskEnd)run->end));
 lab_json_write(w,",\"monotone_violated\":%s,\"stale\":%s,\"stale_reason\":",run->monotone_violated?"true":"false",stale?"true":"false");lab_json_quote(w,stale?reason:"");
 lab_json_write(w,",\"base_hash\":\"%" PRIu64 "\",\"assumption\":",run->base_hash);assumption_json(w,p,&run->definition);
 lab_json_write(w,",\"summary\":");lab_json_quote(w,run->summary);lab_json_write(w,",\"note\":");lab_json_quote(w,run->note);
 lab_json_write(w,",\"proposal\":");proposal_json(w,h,p,run);
 lab_json_write(w,",\"definition\":");definition_json(w,p,&run->definition,run->points);lab_json_write(w,"}");
}
static void progress_json(LabJsonWriter *w,LabAgentHost *h,LabId task){
 if(!h->task_runner||h->task_runner_task!=task){lab_json_write(w,"null");return;}
 LabTaskProgress p=lab_task_runner_step(h->task_runner);
 lab_json_write(w,"{\"evaluating\":%s,\"at_baseline\":%s,\"evaluations\":%u,\"attempts\":%u,\"seconds\":%.3f}",p.evaluating?"true":"false",p.at_baseline?"true":"false",p.evaluations,p.attempts,p.seconds);
}
static void task_json(LabJsonWriter *w,LabAgentHost *h,const LabProject *p,const LabTask *t,bool full){
 LabTaskState state=lab_task_state(h->live,t->id);const LabTaskRun *run=lab_task_run(h->live,t->id);
 lab_json_write(w,"{\"id\":\"%" PRIu64 "\",\"name\":",t->id);lab_json_quote(w,t->name);lab_json_write(w,",\"state\":\"%s\",\"engine\":\"%s\",\"template_present\":true",lab_task_state_name(state),lab_task_engine_name(t->engine));
 if(run)lab_json_write(w,",\"attempts\":%u,\"evaluations\":%u",run->attempts,run->evaluations);
 if(full){
  lab_json_write(w,",\"definition\":");definition_json(w,p,t,NULL);
  lab_json_write(w,",\"run\":");if(run)run_json(w,h,p,run);else lab_json_write(w,"null");
  lab_json_write(w,",\"progress\":");progress_json(w,h,t->id);
  lab_json_write(w,",\"journal_serial\":\"%" PRIu64 "\"",lab_task_journal_serial(h->live));
 }
 lab_json_write(w,"}");
}

/* ---- parsing a definition ---- */
static bool si_value(const LabJson *j,unsigned node,LabUnitKind kind,double *out){
 if(j->nodes[node].type==LJ_NUMBER)return lab_json_number(j,node,out);
 const char *text=lab_json_string(j,node);if(!text)return false;
 LabExpressionResult r=lab_expression_as(text,kind,NULL,NULL);if(!r.ok)return false;*out=r.quantity.value;return true;
}
static LabResult parse_task(const LabProject *p,const LabJson *j,unsigned a,LabTask *t){
 const char *text;double d;
 if((text=text_arg(j,a,"name")))snprintf(t->name,sizeof t->name,"%s",text);
 if((text=text_arg(j,a,"sense"))){if(!strcmp(text,"reach"))t->sense=LAB_TASK_REACH;else if(!strcmp(text,"minimize"))t->sense=LAB_TASK_MINIMIZE;else if(!strcmp(text,"maximize"))t->sense=LAB_TASK_MAXIMIZE;else return res(LAB_INVALID,0,"sense is reach, minimize or maximize");}
 if((text=text_arg(j,a,"objective"))){if(!strcmp(text,"mass"))t->target=LAB_TASK_OBJECTIVE_MASS;else if(!strcmp(text,"variable"))t->target=LAB_TASK_OBJECTIVE_VARIABLE;else return res(LAB_INVALID,0,"objective is mass or variable");}
 if(lab_json_get(j,a,"objective_variable")){if(!lab_json_number(j,lab_json_get(j,a,"objective_variable"),&d)||d<0||d>2||floor(d)!=d)return res(LAB_INVALID,0,"objective_variable is the index 0..2 of the variable");t->objective_variable=(unsigned)d;}
 if(t->sense==LAB_TASK_REACH){t->target=LAB_TASK_OBJECTIVE_MASS;t->objective_variable=0;}
 else if(t->target==LAB_TASK_OBJECTIVE_MASS)t->objective_variable=0;
 if((text=text_arg(j,a,"engine"))){if(!strcmp(text,"local"))t->engine=LAB_TASK_ENGINE_LOCAL;else if(!strcmp(text,"external"))t->engine=LAB_TASK_ENGINE_EXTERNAL;else return res(LAB_INVALID,0,"engine is local or external");}
 if(lab_json_get(j,a,"max_evaluations")){if(!lab_json_number(j,lab_json_get(j,a,"max_evaluations"),&d)||d<1||d>LAB_TASK_MAX_EVALUATIONS||floor(d)!=d)return res(LAB_INVALID,0,"max_evaluations is 1..256");t->max_evaluations=(unsigned)d;}
 if(lab_json_get(j,a,"max_seconds")){if(!lab_json_number(j,lab_json_get(j,a,"max_seconds"),&d)||d<0||d>86400)return res(LAB_INVALID,0,"max_seconds is 0 (none) to 86400");t->max_seconds=d;}
 unsigned list=lab_json_get(j,a,"requirements");
 if(list){
  if(j->nodes[list].type!=LJ_ARRAY)return res(LAB_INVALID,0,"requirements is an array of requirement ID strings");
  unsigned n=0;memset(t->requirement,0,sizeof t->requirement);
  for(unsigned v=j->nodes[list].child;v;v=j->nodes[v].next){if(n>=LAB_TASK_REQUIREMENTS||!lab_json_id(j,v,t->requirement+n))return res(LAB_INVALID,0,"one to eight requirement ID strings");n++;}
  t->requirement_count=n;
 }
 list=lab_json_get(j,a,"variables");
 if(list){
  if(j->nodes[list].type!=LJ_ARRAY)return res(LAB_INVALID,0,"variables is an array of objects {parameters, lo, hi, step, safer}");
  unsigned n=0;memset(t->variable,0,sizeof t->variable);
  for(unsigned v=j->nodes[list].child;v;v=j->nodes[v].next){
   if(n>=LAB_TASK_VARIABLES||j->nodes[v].type!=LJ_OBJECT)return res(LAB_INVALID,0,"one to three variable objects");
   LabTaskVariable *x=t->variable+n;unsigned ps=lab_json_get(j,v,"parameters");
   if(!ps||j->nodes[ps].type!=LJ_ARRAY)return res(LAB_INVALID,0,"a variable lists the parameter IDs it drives");
   for(unsigned q=j->nodes[ps].child;q;q=j->nodes[q].next){if(x->count>=LAB_TASK_VARIABLE_PARAMETERS||!lab_json_id(j,q,x->parameter+x->count))return res(LAB_INVALID,0,"one to four parameter ID strings per variable");x->count++;}
   const LabParameter *first=x->count?lab_parameter(p,x->parameter[0]):NULL;if(!first)return res(LAB_REFERENCE_MISSING,x->count?x->parameter[0]:0,"a variable drives a parameter that does not exist");
   const char *keys[3]={"lo","hi","step"};double *dst[3]={&x->lo,&x->hi,&x->step};
   for(unsigned k=0;k<3;k++){unsigned node=lab_json_get(j,v,keys[k]);if(!node||!si_value(j,node,first->kind,dst[k]))return res(LAB_INVALID,first->id,"lo, hi and step are numbers in SI or strings with a unit that fits the parameter (\"1.2 mm\")");}
   const char *safer=text_arg(j,v,"safer");if(!safer||(strcmp(safer,"up")&&strcmp(safer,"down")))return res(LAB_INVALID,first->id,"safer is up or down: the direction in which the requirements are easier to meet, stated by the person");
   x->safer=!strcmp(safer,"up")?LAB_TASK_SAFER_UP:LAB_TASK_SAFER_DOWN;n++;
  }
  t->variable_count=n;
 }
 return res(LAB_OK,0,"parsed");
}

/* ---- the tools ---- */
static LabResult set_tool(LabAgentHost *h,AgentSession *s,const LabProject *p,const LabJson *j,unsigned a,LabJsonWriter *w){
 LabEditor *e=s&&s->draft?s->draft:h->live;LabId id=0;if(lab_json_get(j,a,"id")&&!id_arg(j,a,"id",&id))return res(LAB_INVALID,0,"id must be an ID string");
 LabTask t={.version=LAB_TASK_VERSION,.engine=LAB_TASK_ENGINE_LOCAL,.max_evaluations=32,.sense=LAB_TASK_MINIMIZE,.target=LAB_TASK_OBJECTIVE_MASS};
 if(id){const LabTask *old=lab_task(p,id);if(!old)return res(LAB_NOT_FOUND,id,"task not found");t=*old;LabResult can=lab_task_can(lab_task_state(h->live,id),LAB_TASK_EVENT_EDIT);if(can.code)return can;}   /* the journal is the live editor's */
 LabResult parsed=parse_task(p,j,a,&t);if(parsed.code)return parsed;
 t.id=id;LabCommand c={.kind=LAB_SET_TASK,.id=id,.task=t};LabResult r=lab_apply(e,&c);if(r.code)return r;
 const LabTask *stored=lab_task(lab_project(e),r.id);lab_json_write(w,"{\"task\":");if(stored)definition_json(w,lab_project(e),stored,NULL);else lab_json_write(w,"null");lab_json_write(w,"}");
 return r;
}
static void orphan_json(LabJsonWriter *w,const LabTaskRun *run){
 lab_json_write(w,"{\"id\":\"%" PRIu64 "\",\"name\":",run->definition.id);lab_json_quote(w,run->definition.name);
 lab_json_write(w,",\"state\":\"%s\",\"engine\":\"%s\",\"template_present\":false,\"attempts\":%u,\"evaluations\":%u}",lab_task_state_name((LabTaskState)run->state),lab_task_engine_name(run->engine),run->attempts,run->evaluations);
}
/* the templates of the project, then the runs whose template was deleted (they are still runs: self-describing, listed so that they can be seen, decided on and purged) */
static LabResult list_tool(LabAgentHost *h,const LabProject *p,const LabJson *j,unsigned a,LabJsonWriter *w){
 double offset=0,limit=16;unsigned n=lab_json_get(j,a,"offset");if(n&&(!lab_json_number(j,n,&offset)||offset<0))return res(LAB_INVALID,0,"invalid offset");
 n=lab_json_get(j,a,"limit");if(n&&(!lab_json_number(j,n,&limit)||limit<1||limit>32))return res(LAB_INVALID,0,"limit 1..32");
 size_t templates=lab_task_count(p),orphans=0;
 for(size_t i=0;i<lab_task_run_count(h->live);i++)if(!lab_task(p,lab_task_run_at(h->live,i)->definition.id))orphans++;
 size_t total=templates+orphans,emitted=0,at=(size_t)offset;lab_json_write(w,"{\"items\":[");
 for(;at<total&&emitted<(size_t)limit;at++,emitted++){
  if(emitted)lab_json_write(w,",");
  if(at<templates){task_json(w,h,p,lab_task_at(p,at),false);continue;}
  size_t want=at-templates,seen=0;const LabTaskRun *found=NULL;
  for(size_t i=0;i<lab_task_run_count(h->live)&&!found;i++){const LabTaskRun *run=lab_task_run_at(h->live,i);if(!lab_task(p,run->definition.id)){if(seen++==want)found=run;}}
  if(found)orphan_json(w,found);else lab_json_write(w,"null");
 }
 lab_json_write(w,"],\"total\":%zu,\"next_offset\":%zu,\"journal_serial\":\"%" PRIu64 "\"}",total,at<total?at:0,lab_task_journal_serial(h->live));
 return res(LAB_OK,0,"tasks");
}
static LabResult purge_tool(LabAgentHost *h,const LabJson *j,unsigned a,LabJsonWriter *w){
 LabId id;if(!id_arg(j,a,"id",&id))return res(LAB_INVALID,0,"task ID required");
 LabResult r=lab_task_run_purge(h->live,id);if(r.code)return r;
 lab_json_write(w,"{\"purged\":\"%" PRIu64 "\",\"journal_serial\":\"%" PRIu64 "\"}",id,lab_task_journal_serial(h->live));return r;
}
static LabResult inspect_tool(LabAgentHost *h,const LabProject *p,const LabJson *j,unsigned a,LabJsonWriter *w){
 LabId id;if(!id_arg(j,a,"id",&id))return res(LAB_INVALID,0,"task ID required");
 const LabTask *t=lab_task(p,id);
 if(!t){
  /* a run of a task whose template was deleted or undone is still a run: self-describing */
  const LabTaskRun *run=lab_task_run(h->live,id);if(!run)return res(LAB_NOT_FOUND,id,"task not found");
  lab_json_write(w,"{\"id\":\"%" PRIu64 "\",\"name\":",id);lab_json_quote(w,run->definition.name);lab_json_write(w,",\"state\":\"%s\",\"template_present\":false,\"run\":",lab_task_state_name((LabTaskState)run->state));run_json(w,h,p,run);lab_json_write(w,"}");
  return res(LAB_OK,id,"task run (template removed)");
 }
 task_json(w,h,p,t,true);return res(LAB_OK,id,"task");
}
static LabResult attempts_tool(LabAgentHost *h,const LabProject *p,const LabJson *j,unsigned a,LabJsonWriter *w){
 LabId id;if(!id_arg(j,a,"id",&id))return res(LAB_INVALID,0,"task ID required");
 double offset=0,limit=8;unsigned n=lab_json_get(j,a,"offset");if(n&&(!lab_json_number(j,n,&offset)||offset<0))return res(LAB_INVALID,0,"invalid offset");
 n=lab_json_get(j,a,"limit");if(n&&(!lab_json_number(j,n,&limit)||limit<1||limit>16))return res(LAB_INVALID,0,"limit 1..16");
 const LabTaskRun *run=lab_task_run(h->live,id);if(!run){if(!lab_task(p,id))return res(LAB_NOT_FOUND,id,"task not found");lab_json_write(w,"{\"items\":[],\"total\":0,\"next_offset\":0}");return res(LAB_OK,id,"no attempts yet");}
 size_t emitted=0;lab_json_write(w,"{\"items\":[");
 for(size_t i=(size_t)offset;i<run->attempts&&emitted<(size_t)limit;i++,emitted++){const LabTaskAttempt *x=lab_task_attempt(h->live,id,(unsigned)i);if(emitted)lab_json_write(w,",");if(x)attempt_json(w,p,&run->definition,x);else lab_json_write(w,"null");}
 lab_json_write(w,"],\"total\":%u,\"next_offset\":%zu,\"state\":\"%s\"}",run->attempts,(size_t)offset+emitted<run->attempts?(size_t)offset+emitted:0,lab_task_state_name((LabTaskState)run->state));
 return res(LAB_OK,id,"attempts");
}
static LabResult proposal_tool(LabAgentHost *h,const LabProject *p,const LabJson *j,unsigned a,LabJsonWriter *w){
 LabId id;if(!id_arg(j,a,"id",&id))return res(LAB_INVALID,0,"task ID required");
 const LabTaskRun *run=lab_task_run(h->live,id);if(!run){if(!lab_task(p,id))return res(LAB_NOT_FOUND,id,"task not found");lab_json_write(w,"{\"state\":\"DRAFT\",\"proposal\":null}");return res(LAB_OK,id,"no run yet");}
 lab_json_write(w,"{\"state\":\"%s\",\"summary\":",lab_task_state_name((LabTaskState)run->state));lab_json_quote(w,run->summary);lab_json_write(w,",\"proposal\":");proposal_json(w,h,p,run);lab_json_write(w,"}");
 return res(LAB_OK,id,"proposal");
}
static LabResult run_tool(LabAgentHost *h,const LabJson *j,unsigned a,LabJsonWriter *w){
 LabId id;if(!id_arg(j,a,"id",&id))return res(LAB_INVALID,0,"task ID required");
 double parallel=1;unsigned n=lab_json_get(j,a,"parallel");if(n&&(!lab_json_number(j,n,&parallel)||parallel<1||parallel>4||floor(parallel)!=parallel))return res(LAB_INVALID,id,"parallel is 1..4");
 if(h->task_runner)return res(LAB_CONFLICT,h->task_runner_task,"another task is running on this host: one local run at a time");
 const LabTask *t=lab_task(lab_project(h->live),id);if(!t)return res(LAB_NOT_FOUND,id,"task missing from the live project. A task created in a draft must be published before it can run.");
 LabTaskRunnerOptions options={.parallel=(unsigned)parallel,.backend=LAB_COMPUTE_CPU};LabTaskRunner *runner=NULL;
 LabResult r=lab_task_runner_start(h->live,id,&options,&runner);if(r.code)return r;
 h->task_runner=runner;h->task_runner_task=id;h->external_runner=true;
 if(agent_window_ask(h))lab_task_runner_journal_only(runner);
 lab_json_write(w,"{\"task\":\"%" PRIu64 "\",\"state\":\"RUNNING\",\"engine\":\"local-deterministic-v1\",\"parallel\":%u,\"max_evaluations\":%u,\"note\":\"billed to the task budget, not to the session; poll task.inspect\"}",id,(unsigned)parallel,t->max_evaluations);
 return res(LAB_OK,id,"task started");
}
static LabResult cancel_tool(LabAgentHost *h,const LabJson *j,unsigned a,LabJsonWriter *w){
 LabId id;if(!id_arg(j,a,"id",&id))return res(LAB_INVALID,0,"task ID required");
 const LabTaskRun *run=lab_task_run(h->live,id);if(!run)return lab_task_can(LAB_TASK_DRAFT,LAB_TASK_EVENT_CANCEL);
 LabResult can=lab_task_can((LabTaskState)run->state,LAB_TASK_EVENT_CANCEL);if(can.code)return can;
 if(h->task_runner&&h->task_runner_task==id){lab_task_runner_cancel(h->task_runner);lab_json_write(w,"{\"task\":\"%" PRIu64 "\",\"state\":\"RUNNING\",\"cancel_requested\":true,\"note\":\"the evaluation in progress is dropped; the attempts recorded so far are kept\"}",id);return res(LAB_OK,id,"cancellation requested");}
 AgentClaim *c=claim_of(h,id);
 LabTaskFinish f={.event=LAB_TASK_EVENT_CANCEL,.reason=LAB_TASK_CANCELLED_BY_USER,.note="cancelled by the user while an external client was working"};
 char summary[LAB_TASK_SUMMARY];lab_task_summary(h->live,id,&f,summary,sizeof summary);f.summary=summary;
 LabResult r=lab_task_run_finish(h->live,id,&f);if(r.code)return r;
 if(c){lab_task_claim_release(&c->claim);c->active=false;}
 lab_json_write(w,"{\"task\":\"%" PRIu64 "\",\"state\":\"CANCELLED\"}",id);return res(LAB_OK,id,"task cancelled");
}
/* the client of a claimed run is the one that declared it */
static LabResult claimed(LabAgentHost *h,const LabJson *j,unsigned a,LabId id,AgentClaim **out){
 const LabTaskRun *run=lab_task_run(h->live,id);if(!run)return lab_task_can(LAB_TASK_DRAFT,LAB_TASK_EVENT_ATTEMPT);
 if(run->engine!=LAB_TASK_ENGINE_EXTERNAL)return res(LAB_CONFLICT,id,"this task is run by the local engine");
 LabResult can=lab_task_can((LabTaskState)run->state,LAB_TASK_EVENT_ATTEMPT);if(can.code)return can;
 AgentClaim *c=claim_of(h,id);if(!c)return res(LAB_CONFLICT,id,"the claim of this run is not held by this host (it was claimed before the host started: the run was interrupted)");
 const char *client=text_arg(j,a,"client");
 if(!client||strcmp(client,c->client))return res(LAB_CONFLICT,id,"the task is claimed by another client: repeat the identity declared at task.claim");
 *out=c;return res(LAB_OK,id,"claimed");
}
/* the expressions of a grid point and the hash the results of a session must carry to be used for it */
static LabResult point_tool(LabAgentHost *h,const LabProject *p,const LabJson *j,unsigned a,LabJsonWriter *w){
 LabId id;if(!id_arg(j,a,"id",&id))return res(LAB_INVALID,0,"task ID required");
 const LabTaskRun *run=lab_task_run(h->live,id);const LabTask *t=run?&run->definition:lab_task(p,id);if(!t)return res(LAB_NOT_FOUND,id,"task not found");
 unsigned list=lab_json_get(j,a,"index");if(!list||j->nodes[list].type!=LJ_ARRAY)return res(LAB_INVALID,id,"index is an array of grid indices, one per variable");
 size_t k[LAB_TASK_VARIABLES]={0};unsigned n=0;
 for(unsigned v=j->nodes[list].child;v;v=j->nodes[v].next){
  double d;if(n>=t->variable_count||!lab_json_number(j,v,&d)||d<0||floor(d)!=d)return res(LAB_INVALID,id,"one grid index per variable");
  if((size_t)d>=lab_task_points(t->variable+n))return res(LAB_INVALID,id,"a grid index is outside the range of its variable");
  k[n++]=(size_t)d;
 }
 if(n!=t->variable_count)return res(LAB_INVALID,id,"one grid index per variable");
 const LabProject *live=lab_project(h->live);LabId parameters[LAB_TASK_VARIABLES*LAB_TASK_VARIABLE_PARAMETERS];char expressions[LAB_TASK_VARIABLES*LAB_TASK_VARIABLE_PARAMETERS][LAB_EXPR_CAP];
 size_t count=lab_task_overrides(live,t,k,parameters,expressions);
 LabProject point;uint64_t hash=0;LabResult m=lab_project_with_overrides(live,parameters,(const char (*)[LAB_EXPR_CAP])expressions,count,&point);
 if(!m.code){hash=lab_definition_hash(&point);lab_project_free(&point);}
 lab_json_write(w,"{\"index\":[");for(unsigned i=0;i<n;i++)lab_json_write(w,"%s%zu",i?",":"",k[i]);
 lab_json_write(w,"],\"values\":[");for(unsigned i=0;i<n;i++){if(i)lab_json_write(w,",");number(w,variable_kind(live,t->variable+i),lab_task_value(t->variable+i,k[i]),-1);}
 lab_json_write(w,"],\"overrides\":[");
 for(size_t i=0;i<count;i++){const LabParameter *parameter=lab_parameter(live,parameters[i]);lab_json_write(w,"%s{\"parameter\":\"%" PRIu64 "\",\"name\":",i?",":"",parameters[i]);lab_json_quote(w,parameter?parameter->name:"(missing)");lab_json_write(w,",\"expression\":");lab_json_quote(w,expressions[i]);lab_json_write(w,"}");}
 lab_json_write(w,"],\"definition_hash\":\"%" PRIu64 "\",\"note\":\"set exactly these expressions (parameter.set in a draft, or a variant): the results of a session count for this point only when its definition is byte for byte this one\"}",hash);
 return m.code?m:res(LAB_OK,id,"point");
}
static LabResult claim_tool(LabAgentHost *h,AgentSession *s,const LabJson *j,unsigned a,LabJsonWriter *w){
 LabId id;if(!id_arg(j,a,"id",&id))return res(LAB_INVALID,0,"task ID required");
 const char *client=text_arg(j,a,"client"),*version=text_arg(j,a,"version");
 if(!client||!client[0]||strlen(client)>60||(version&&strlen(version)>30))return res(LAB_INVALID,id,"client (the name of the agent, at most 60 bytes) is required; version is optional");
 char identity[LAB_TASK_CLIENT];snprintf(identity,sizeof identity,"%s%s%s",client,version?" ":"",version?version:"");
 AgentClaim *slot=claim_slot(h);if(!slot)return res(LAB_CONFLICT,id,"too many claims on this host");
 LabResult r=lab_task_claim_start(h->live,id,identity,s->provider,s->model,&slot->claim);if(r.code)return r;
 slot->claim.journal_only=agent_window_ask(h);
 slot->active=true;slot->task=id;slot->started=lab_agent_now();snprintf(slot->client,sizeof slot->client,"%s",identity);
 const LabTask *t=lab_task(lab_project(h->live),id);
 lab_json_write(w,"{\"task\":\"%" PRIu64 "\",\"state\":\"RUNNING\",\"client\":",id);lab_json_quote(w,identity);
 lab_json_write(w,",\"how\":\"Solve each point in your session and record it with task.attempt.record {id, client, index}. The core judges the frozen requirements. Use task.propose for an admissible attempt or task.finish to end without a proposal.%s\",\"variables\":",
                slot->claim.journal_only?" In Ask, leave the decision to the person on the task card.":"");
 variables_json(w,lab_project(h->live),t,NULL);lab_json_write(w,",\"max_evaluations\":%u,\"max_seconds\":%.17g,\"identity_note\":\"declared by the client; it coordinates, it does not authenticate\"}",t->max_evaluations,t->max_seconds);
 return res(LAB_OK,id,"task claimed");
}
/* the results of the client's own session for exactly one definition */
typedef struct {AgentSession *session;uint64_t hash;} SessionResults;
static bool session_results(void *user,LabId study,LabId evidence,LabRequirementSource *out){
 SessionResults *r=user;memset(out,0,sizeof *out);if(!evidence)return false;
 for(size_t k=r->session->verification_count;k-->0;){
  LabVerificationResult *v=r->session->verification_runs[k];
  if(v&&v->id==evidence&&v->study.target==study&&v->definition_hash==r->hash){out->evidence=v;return true;}
 }
 return false;
}
static LabResult attempt_tool(LabAgentHost *h,AgentSession *s,const LabProject *p,const LabJson *j,unsigned a,LabJsonWriter *w){
 LabId id;if(!id_arg(j,a,"id",&id))return res(LAB_INVALID,0,"task ID required");
 AgentClaim *c;LabResult ok=claimed(h,j,a,id,&c);if(ok.code)return ok;
 const LabTask *t=lab_task_context_task(c->claim.context);size_t k[LAB_TASK_VARIABLES]={0};const size_t *point=NULL;
 unsigned list=lab_json_get(j,a,"index");bool baseline=false;unsigned flag=lab_json_get(j,a,"baseline");
 if(flag){if(j->nodes[flag].type!=LJ_BOOL)return res(LAB_INVALID,id,"baseline must be boolean");baseline=!strcmp(j->nodes[flag].text,"true");}
 if(baseline==(list!=0))return res(LAB_INVALID,id,"give either index (the grid indices of the point, one per variable) or baseline:true (the current design)");
 if(list){
  if(j->nodes[list].type!=LJ_ARRAY)return res(LAB_INVALID,id,"index is an array of grid indices");
  unsigned n=0;
  for(unsigned v=j->nodes[list].child;v;v=j->nodes[v].next){
   double d;if(n>=t->variable_count||!lab_json_number(j,v,&d)||d<0||floor(d)!=d||d>=LAB_TASK_POINTS)return res(LAB_INVALID,id,"one grid index per variable");
   k[n++]=(size_t)d;
  }
  if(n!=t->variable_count)return res(LAB_INVALID,id,"one grid index per variable");
  point=k;
 }
 SessionResults results={s,0};
 LabResult hashed=lab_task_context_point_hash(c->claim.context,point,&results.hash);if(hashed.code)return hashed;
 LabTaskAttempt recorded;LabResult r=lab_task_claim_attempt(h->live,id,&c->claim,point,session_results,&results,&recorded);if(r.code)return r;
 lab_json_write(w,"{\"attempt\":");attempt_json(w,p,&lab_task_run(h->live,id)->definition,&recorded);
 lab_json_write(w,",\"definition_hash\":\"%" PRIu64 "\",\"note\":\"judged by the core against the requirements frozen at the claim, on the results of your session for exactly this definition\"}",results.hash);
 return res(LAB_OK,id,"attempt recorded");
}
static LabResult propose_tool(LabAgentHost *h,const LabProject *p,const LabJson *j,unsigned a,LabJsonWriter *w){
 LabId id;if(!id_arg(j,a,"id",&id))return res(LAB_INVALID,0,"task ID required");
 AgentClaim *c;LabResult ok=claimed(h,j,a,id,&c);if(ok.code)return ok;
 const LabTaskRun *run=lab_task_run(h->live,id);const LabTask *t=&run->definition;
 bool by_attempt=lab_json_get(j,a,"attempt")!=0,by_variant=lab_json_get(j,a,"variant")!=0;
 if(by_attempt==by_variant)return res(LAB_INVALID,id,"give the index of a recorded attempt or the ID of an existing project variant");
 unsigned attempt=0;LabId variant=0;
 if(by_attempt){double d;if(!lab_json_number(j,lab_json_get(j,a,"attempt"),&d)||d<0||floor(d)!=d||d>=run->attempts)return res(LAB_INVALID,id,"attempt is the index of a recorded attempt");attempt=(unsigned)d;}
 else{
  if(!id_arg(j,a,"variant",&variant)||!lab_variant(p,variant))return res(LAB_NOT_FOUND,variant,"variant not found in the live project. Propose a recorded admissible attempt by index instead.");
  /* the variant must say exactly one recorded admissible attempt: the parameters of the variables, each at a grid value */
  const LabVariant *v=lab_variant(p,variant);LabVariantChange changes[LAB_VARIANT_OVERRIDES];size_t n=lab_variant_changes(p,v,changes,LAB_VARIANT_OVERRIDES);
  bool found=false;
  for(unsigned i=0;i<run->attempts&&!found;i++){
   const LabTaskAttempt *x=lab_task_attempt(h->live,id,i);if(!x||!x->admissible)continue;
   size_t expected=0;for(unsigned q=0;q<t->variable_count;q++)expected+=t->variable[q].count;
   if(n!=expected||v->count!=expected)continue;
   bool match=true;
   for(unsigned q=0;q<t->variable_count&&match;q++)for(unsigned m=0;m<t->variable[q].count&&match;m++){
    bool seen=false;
    for(size_t o=0;o<n;o++)if(changes[o].parameter==t->variable[q].parameter[m]){seen=true;match=changes[o].evaluated&&fabs(changes[o].variant_si-x->value[q])<=1e-9*fmax(fabs(x->value[q]),1e-30);}
    match=match&&seen;
   }
   if(match){found=true;attempt=i;}
  }
  if(!found)return res(LAB_CONFLICT,variant,"the variant is not backed by a recorded admissible attempt: its overrides must be exactly the parameters of the task's variables at the values of one attempt in which every requirement MET");
 }
 LabResult r=lab_task_claim_finish(h->live,id,&c->claim,true,attempt,variant,LAB_TASK_REASON_NONE,text_arg(j,a,"note"));if(r.code)return r;
 c->active=false;
 const LabTaskRun *done=lab_task_run(h->live,id);lab_json_write(w,"{\"state\":\"PROPOSAL_READY\",\"summary\":");lab_json_quote(w,done->summary);lab_json_write(w,",\"proposal\":");proposal_json(w,h,lab_project(h->live),done);lab_json_write(w,"}");
 return res(LAB_OK,id,"proposal made");
}
static LabResult finish_tool(LabAgentHost *h,const LabJson *j,unsigned a,LabJsonWriter *w){
 LabId id;if(!id_arg(j,a,"id",&id))return res(LAB_INVALID,0,"task ID required");
 AgentClaim *c;LabResult ok=claimed(h,j,a,id,&c);if(ok.code)return ok;
 const char *outcome=text_arg(j,a,"outcome");if(!outcome||(strcmp(outcome,"no_solution")&&strcmp(outcome,"closed")))return res(LAB_INVALID,id,"outcome is no_solution or closed (a proposal is made with task.propose)");
 LabResult r=lab_task_claim_finish(h->live,id,&c->claim,false,0,0,!strcmp(outcome,"closed")?LAB_TASK_CLIENT_CLOSED:LAB_TASK_NO_ADMISSIBLE_POINT,text_arg(j,a,"note"));if(r.code)return r;
 c->active=false;lab_json_write(w,"{\"state\":\"%s\"}",lab_task_state_name(lab_task_state(h->live,id)));return res(LAB_OK,id,"task finished");
}
static LabResult decide_tool(LabAgentHost *h,const LabJson *j,unsigned a,LabJsonWriter *w,bool accept){
 LabId id;if(!id_arg(j,a,"id",&id))return res(LAB_INVALID,0,"task ID required");
 LabResult r=accept?lab_task_accept(h->live,id):lab_task_reject(h->live,id);if(r.code)return r;
 const LabTaskRun *run=lab_task_run(h->live,id);
 bool kept=!accept&&run&&run->proposal_variant&&lab_variant(lab_project(h->live),run->proposal_variant);
 lab_json_write(w,"{\"state\":\"%s\",\"proposal_variant_kept\":%s,\"note\":",lab_task_state_name(lab_task_state(h->live,id)),kept?"true":"false");
 lab_json_quote(w,accept?"the proposal was promoted to the baseline in one undoable step (project.undo reverts the model; the task keeps saying ACCEPTED); the former baseline stays as a variant":kept?"the proposal variant stays in the project, archived; delete it with variant.delete if you do not want it":"proposal rejected without a project variant");
 lab_json_write(w,"}");return res(LAB_OK,id,accept?"proposal accepted":"proposal rejected");
}
static LabResult clone_tool(LabAgentHost *h,AgentSession *s,const LabProject *p,const LabJson *j,unsigned a,LabJsonWriter *w){
 LabId id;if(!id_arg(j,a,"id",&id))return res(LAB_INVALID,0,"task ID required");
 const LabTask *t=lab_task(p,id);const LabTaskRun *run=lab_task_run(h->live,id);if(!t&&run)t=&run->definition;if(!t)return res(LAB_NOT_FOUND,id,"task not found");
 LabEditor *e=s&&s->draft?s->draft:h->live;LabTask copy=*t;copy.id=0;const char *name=text_arg(j,a,"name");
 if(name)snprintf(copy.name,sizeof copy.name,"%s",name);else snprintf(copy.name,sizeof copy.name,"%.80s (copy)",t->name);
 for(unsigned n=2;;n++){bool taken=false;for(size_t i=0;i<lab_task_count(lab_project(e));i++)taken|=!strcmp(lab_task_at(lab_project(e),i)->name,copy.name);if(!taken||name||n>20)break;snprintf(copy.name,sizeof copy.name,"%.76s (copy %u)",t->name,n);}
 LabCommand c={.kind=LAB_SET_TASK,.task=copy};LabResult r=lab_apply(e,&c);if(r.code)return r;
 lab_json_write(w,"{\"task\":");definition_json(w,lab_project(e),lab_task(lab_project(e),r.id),NULL);lab_json_write(w,"}");return r;
}
static LabResult delete_tool(LabAgentHost *h,AgentSession *s,const LabJson *j,unsigned a){
 LabId id;if(!id_arg(j,a,"id",&id))return res(LAB_INVALID,0,"task ID required");
 LabResult can=lab_task_can(lab_task_state(h->live,id),LAB_TASK_EVENT_DELETE);if(can.code)return can;
 LabEditor *e=s&&s->draft?s->draft:h->live;LabCommand c={.kind=LAB_DELETE_TASK,.id=id};return lab_apply(e,&c);
}
LabResult lab_agent_task(LabAgentHost *h,AgentSession *s,const LabProject *p,const char *name,const LabJson *j,unsigned a,LabJsonWriter *w){
 lab_agent_tasks_tick(h);
 if(!strcmp(name,"task.set"))return set_tool(h,s,p,j,a,w);
 if(!strcmp(name,"task.list"))return list_tool(h,p,j,a,w);
 if(!strcmp(name,"task.inspect"))return inspect_tool(h,p,j,a,w);
 if(!strcmp(name,"task.attempts"))return attempts_tool(h,p,j,a,w);
 if(!strcmp(name,"task.proposal"))return proposal_tool(h,p,j,a,w);
 if(!strcmp(name,"task.point"))return point_tool(h,p,j,a,w);
 if(!strcmp(name,"task.run"))return run_tool(h,j,a,w);
 if(!strcmp(name,"task.cancel"))return cancel_tool(h,j,a,w);
 if(!strcmp(name,"task.claim"))return claim_tool(h,s,j,a,w);
 if(!strcmp(name,"task.attempt.record"))return attempt_tool(h,s,p,j,a,w);
 if(!strcmp(name,"task.propose"))return propose_tool(h,agent_window_ask(h)?lab_project(h->live):p,j,a,w);
 if(!strcmp(name,"task.finish"))return finish_tool(h,j,a,w);
 if(!strcmp(name,"task.accept"))return decide_tool(h,j,a,w,true);
 if(!strcmp(name,"task.reject"))return decide_tool(h,j,a,w,false);
 if(!strcmp(name,"task.clone"))return clone_tool(h,s,p,j,a,w);
 if(!strcmp(name,"task.delete"))return delete_tool(h,s,j,a);
 if(!strcmp(name,"task.purge"))return purge_tool(h,j,a,w);
 return res(LAB_NOT_FOUND,0,"unknown task tool");
}
