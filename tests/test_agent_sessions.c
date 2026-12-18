#include "../src/agent/agent_internal.h"
#include "lab/agent_provider.h"
#include "lab/json.h"
#include <assert.h>
#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

/* Phase 24A. The state machine of the sessions (docs/AGENT_SESSIONS.md): every transition the table allows, every one it refuses, the terminal states that nothing can leave, and
   the same through the public API, the provider runtime, the budget timer and a disk round trip of the recorded outcome. */
static char response[LAB_AGENT_RESPONSE_BYTES],token[33];
static LabJson answer;
static bool call(LabAgentHost *h,const char *tool,const char *args){char request[8192];snprintf(request,sizeof request,"{\"jsonrpc\":\"2.0\",\"id\":1,\"method\":\"tools.call\",\"params\":{\"api_version\":2,\"session\":\"%s\",\"name\":\"%s\",\"arguments\":%s}}",token,tool,args);lab_json_free(&answer);assert(lab_agent_request(h,request,response,sizeof response));assert(lab_json_parse(&answer,response));return !lab_json_get(&answer,1,"error");}
static bool call_with(LabAgentHost *h,const char *tool,const char *extra,const char *args){char request[8192];snprintf(request,sizeof request,"{\"jsonrpc\":\"2.0\",\"id\":1,\"method\":\"tools.call\",\"params\":{\"api_version\":2,\"session\":\"%s\",\"name\":\"%s\",%s\"arguments\":%s}}",token,tool,extra,args);lab_json_free(&answer);assert(lab_agent_request(h,request,response,sizeof response));assert(lab_json_parse(&answer,response));return !lab_json_get(&answer,1,"error");}
static AgentSession *start(LabAgentHost *h,unsigned timeout){char req[512];snprintf(req,sizeof req,"{\"jsonrpc\":\"2.0\",\"id\":1,\"method\":\"session.create\",\"params\":{\"api_version\":2,\"goal\":\"test\",\"permissions\":63,\"timeout\":%u}}",timeout);lab_json_free(&answer);assert(lab_agent_request(h,req,response,sizeof response));assert(lab_json_parse(&answer,response));const char *s=lab_json_string(&answer,lab_json_get(&answer,lab_json_get(&answer,1,"result"),"session"));assert(s);strcpy(token,s);return h->sessions+h->count-1;}
static void select_session(const AgentSession *s){strcpy(token,s->token);}
static bool refused(const char *code){return strstr(response,"\"error\":")&&strstr(response,code);}

/* The specification, written out independently of the table in session_state.c: the result state per (state, event); "=" allowed without a change, "-" refused. */
static const char *const expected[AGENT_STATE_COUNT][AGENT_EVENT_COUNT]={
 /*                   CREATE EDIT  START      FINAL             COMMIT     DISCARD     CANCEL      END      SIM_FAILED DISCONNECT */
 [AGENT_READY]=          {"=","=","RUNNING","-",               "APPLIED","REJECTED","CANCELLED","ENDED","=","="},
 [AGENT_RUNNING]=        {"=","=","-",      "AWAITING_REVIEW", "APPLIED","REJECTED","CANCELLED","ENDED","=","="},
 [AGENT_AWAITING_REVIEW]={"=","=","-",      "-",               "APPLIED","REJECTED","CANCELLED","ENDED","-","-"},
 [AGENT_APPLIED]=        {"-","-","-","-","-","-","-","-","-","-"},
 [AGENT_REJECTED]=       {"-","-","-","-","-","-","-","-","-","-"},
 [AGENT_CANCELLED]=      {"-","-","-","-","-","-","-","-","-","-"},
 [AGENT_ENDED]=          {"-","-","-","-","-","-","-","-","-","-"},
};
static const char *const wire[AGENT_STATE_COUNT]={"READY","RUNNING","AWAITING_REVIEW","APPLIED","REJECTED","CANCELLED","PROVIDER_TIMEOUT"};
static void reach(AgentSession *s,AgentState target){
 memset(s,0,sizeof *s);agent_session_init(s);
 switch(target){
  case AGENT_READY:break;
  case AGENT_RUNNING:assert(!agent_session_move(s,AGENT_EVENT_START,NULL).code);break;
  case AGENT_AWAITING_REVIEW:assert(!agent_session_move(s,AGENT_EVENT_START,NULL).code);assert(!agent_session_move(s,AGENT_EVENT_FINAL,NULL).code);break;
  case AGENT_APPLIED:assert(!agent_session_move(s,AGENT_EVENT_COMMIT,NULL).code);break;
  case AGENT_REJECTED:assert(!agent_session_move(s,AGENT_EVENT_DISCARD,NULL).code);break;
  case AGENT_CANCELLED:assert(!agent_session_move(s,AGENT_EVENT_CANCEL,NULL).code);break;
  case AGENT_ENDED:assert(!agent_session_move(s,AGENT_EVENT_END,"PROVIDER_TIMEOUT").code);break;
  default:assert(false);
 }
 assert(s->state==target&&!strcmp(s->status,wire[target]));assert(s->cancelled==(target==AGENT_CANCELLED));
}
static void table(void){
 static AgentSession from,copy;unsigned allowed=0,refused_count=0;
 for(unsigned st=0;st<AGENT_STATE_COUNT;st++)for(unsigned ev=0;ev<AGENT_EVENT_COUNT;ev++){
  reach(&from,(AgentState)st);memcpy(&copy,&from,sizeof copy);
  LabResult can=agent_session_can(&copy,(AgentEvent)ev),r=agent_session_move(&copy,(AgentEvent)ev,"PROVIDER_ERROR: X");
  const char *want=expected[st][ev];
  assert(can.code==r.code);
  if(!strcmp(want,"-")){
   /* explicit error, and not one bit of the session changed */
   assert(r.code==LAB_CONFLICT&&!strncmp(r.message,"INVALID_SESSION_STATE: ",23));assert(!memcmp(&copy,&from,sizeof copy));refused_count++;
  }else{
   assert(!r.code);allowed++;
   if(!strcmp(want,"=")){assert(copy.state==from.state);}
   else assert(!strcmp(agent_state_name(copy.state),want));
   if(ev==AGENT_EVENT_END)assert(!strcmp(copy.status,"PROVIDER_ERROR: X"));
  }
 }
 assert(allowed==24&&refused_count==46);   /* 70 pairs: the open states allow 9 + 9 + 6 and refuse 1 + 1 + 4, the four terminal states refuse all 40 */
 /* terminal states are immutable: every event, in sequence, leaves the whole session as it was */
 for(AgentState t=AGENT_APPLIED;t<AGENT_STATE_COUNT;t++){reach(&from,t);memcpy(&copy,&from,sizeof copy);for(unsigned ev=0;ev<AGENT_EVENT_COUNT;ev++)assert(agent_session_move(&copy,(AgentEvent)ev,"CANCELLED").code==LAB_CONFLICT);assert(!memcmp(&copy,&from,sizeof copy));assert(agent_state_terminal(t));}
 for(AgentState t=AGENT_READY;t<AGENT_APPLIED;t++)assert(!agent_state_terminal(t));
 /* notices: advisory text of an open READY/RUNNING session, never a state, dropped by the next transition */
 reach(&from,AGENT_READY);assert(!agent_session_move(&from,AGENT_EVENT_SIMULATION_FAILED,NULL).code&&from.state==AGENT_READY&&!strcmp(from.status,"SIMULATION_FAILED"));
 assert(!agent_session_move(&from,AGENT_EVENT_DISCONNECTED,NULL).code&&!strcmp(from.status,"DISCONNECTED_TRANSACTION_ROLLED_BACK"));
 assert(!agent_session_move(&from,AGENT_EVENT_START,NULL).code&&!strcmp(from.status,"RUNNING"));
 assert(!agent_session_move(&from,AGENT_EVENT_SIMULATION_FAILED,NULL).code&&!strcmp(from.status,"SIMULATION_FAILED"));assert(!agent_session_move(&from,AGENT_EVENT_FINAL,NULL).code&&!strcmp(from.status,"AWAITING_REVIEW"));
 assert(agent_session_move(&from,AGENT_EVENT_SIMULATION_FAILED,NULL).code&&!strcmp(from.status,"AWAITING_REVIEW"));
 /* an unknown state or event is refused, never indexed */
 reach(&from,AGENT_READY);from.state=(AgentState)99;assert(agent_session_can(&from,AGENT_EVENT_COMMIT).code==LAB_INVARIANT);from.state=AGENT_READY;assert(agent_session_can(&from,(AgentEvent)99).code==LAB_INVARIANT);
}

/* The outcome a client can read back: written to disk and compared byte for byte before and after every refused operation. */
static void record(FILE *f,const AgentSession *s){fprintf(f,"%s|%s|%s|%s|%d|%d|%" PRIu64 "|%d|%s|%s|%s\n",s->token,agent_state_name(s->state),s->status,s->reason,s->cancelled,s->draft!=NULL,s->base_revision,(int)s->notice,s->final,s->goal,s->provider);}
static char *slurp(const char *path,long *size){FILE *f=fopen(path,"rb");assert(f);fseek(f,0,SEEK_END);*size=ftell(f);rewind(f);char *data=malloc((size_t)*size+1);assert(data&&fread(data,1,(size_t)*size,f)==(size_t)*size);data[*size]=0;fclose(f);return data;}
static void save_record(const AgentSession *const *list,size_t n,const char *path){FILE *f=fopen(path,"wb");assert(f);for(size_t i=0;i<n;i++)record(f,list[i]);assert(!fclose(f));}
static void same_on_disk(const AgentSession *const *list,size_t n,const char *before_path,const char *after_path){save_record(list,n,after_path);long a,b;char *x=slurp(before_path,&a),*y=slurp(after_path,&b);if(a!=b||memcmp(x,y,(size_t)a))printf("BEFORE\n%s\nAFTER\n%s\n",x,y);assert(a==b&&!memcmp(x,y,(size_t)a));free(x);free(y);}

static void hammer(LabAgentHost *h,AgentSession *s){
 /* every lifecycle tool, on a finished session: an explicit refusal, nothing changes */
 const char *tools[][2]={{"draft.create","{}"},{"draft.commit","{}"},{"draft.discard","{}"},{"session.cancel","{}"},{"part.create","{\"name\":\"late\"}"},{"transaction.begin","{}"},{"transaction.commit","{}"},{"transaction.rollback","{}"},{"session.permissions","{\"permissions\":1}"}};
 select_session(s);
 for(unsigned i=0;i<sizeof tools/sizeof *tools;i++){bool ok=call(h,tools[i][0],tools[i][1]);if(ok)printf("ACCEPTED %s: %s\n",tools[i][0],response);assert(!ok);if(!refused("INVALID_SESSION_STATE"))printf("%s -> %s\n",tools[i][0],response);assert(refused("INVALID_SESSION_STATE"));}
}

static void fresh(LabEditor **e,LabAgentHost **h){lab_agent_destroy(*h);lab_editor_destroy(*e);*e=lab_editor_create();assert(*e);*h=lab_agent_create(*e,LAB_AGENT_ALL,"");assert(*h);}
static void pump(LabAgentHost *h,LabAgentRuntime *r){for(unsigned i=0;i<20000&&!lab_agent_runtime_done(r);i++){lab_agent_tick(h,32);lab_agent_runtime_tick(r);struct timespec t={0,1000000};nanosleep(&t,NULL);}assert(lab_agent_runtime_done(r));}

static bool window_session(LabAgentHost *h){
 assert(lab_agent_request(h,"{\"jsonrpc\":\"2.0\",\"id\":1,\"method\":\"session.create\",\"params\":{\"api_version\":2,\"goal\":\"window\"}}",response,sizeof response));
 return !strstr(response,"\"error\"");
}
static void window_limits(void){
 LabEditor *e=lab_editor_create();LabAgentHost *h=lab_agent_create(e,LAB_AGENT_ALL,"");assert(h);
 bool automatic=false;h->window_auto_apply=&automatic;
 assert(!lab_agent_set_limits(h,&(LabAgentLimits){.max_sessions=3,.max_experiments=8}).code);
 assert(window_session(h));AgentSession *active=&h->sessions[0];select_session(active);
 assert(call(h,"draft.create","{}"));active->started-=3601;active->last_activity-=3500;
 assert(call(h,"session.inspect","{}")&&lab_agent_now()-active->last_activity<1);
 lab_agent_tick(h,1);assert(active->state==AGENT_READY);
 assert(window_session(h));AgentSession *idle=&h->sessions[1];select_session(idle);
 idle->started-=3601;idle->last_activity-=3601; /* expire the untouched slot */
 AgentSession *fixed=start(h,1);fixed->started-=2;
 lab_agent_tick(h,1);assert(idle->state==AGENT_ENDED&&fixed->state==AGENT_ENDED);
 select_session(idle);assert(window_session(h));assert(h->count==3&&idle->state==AGENT_READY&&strcmp(idle->token,token));
 assert(!call(h,"session.inspect","{}")); /* stale token must never see the next owner */
 select_session(active);assert(call(h,"session.cancel","{}"));
 assert(window_session(h));assert(active->state==AGENT_CANCELLED&&active->draft&&active->audit_count);
 assert(!agent_free_slots(h)&&!window_session(h)&&refused("session limit"));
 lab_agent_destroy(h);lab_editor_destroy(e);
}
int main(void){
 window_limits();
 setvbuf(stdout,NULL,_IONBF,0);
 (void)mkdir(".local",0700);(void)mkdir(".local/agent",0700);
 table();

 LabEditor *e=lab_editor_create();assert(e);LabAgentHost *h=lab_agent_create(e,LAB_AGENT_ALL,"");assert(h);
 char before[96],after[96];snprintf(before,sizeof before,".local/agent/sessions-before-%ld.txt",(long)getpid());snprintf(after,sizeof after,".local/agent/sessions-after-%ld.txt",(long)getpid());
 char expect[96];

 /* APPLIED: committed once, finished for good */
 AgentSession *applied=start(h,600);assert(applied->state==AGENT_READY);
 assert(!call(h,"draft.discard","{}")&&strstr(response,"no draft"));assert(applied->state==AGENT_READY);   /* nothing to discard: that is not a rejection */
 assert(!call(h,"draft.commit","{}")&&strstr(response,"no draft"));assert(applied->state==AGENT_READY);
 assert(call(h,"draft.create","{}"));assert(!call(h,"draft.create","{}")&&strstr(response,"draft already exists"));assert(applied->state==AGENT_READY);
 assert(call(h,"part.create","{\"name\":\"plate\"}"));assert(call(h,"transaction.begin","{}"));assert(call(h,"entity.rename","{\"id\":\"1\",\"name\":\"open\"}"));
 assert(!call(h,"draft.commit","{}"));   /* the Command Core refuses a commit inside a transaction and the failure rolls it back: the session stays open with its draft */
 assert(applied->state==AGENT_READY&&applied->draft&&!lab_in_transaction(applied->draft));
 assert(call(h,"draft.commit","{}"));assert(applied->state==AGENT_APPLIED&&!strcmp(applied->status,"APPLIED")&&!applied->draft&&!applied->cancelled);
 assert(lab_entity_count(lab_project(e))==1);uint64_t live=lab_project_revision(lab_project(e));
 const AgentSession *record_applied[]={applied};save_record(record_applied,1,before);
 hammer(h,applied);
 assert(!call(h,"draft.commit","{}")&&refused("INVALID_SESSION_STATE"));   /* applying twice */
 same_on_disk(record_applied,1,before,after);assert(lab_project_revision(lab_project(e))==live&&lab_entity_count(lab_project(e))==1&&lab_history_entries(e)==1);
 /* reads, solves, save and history are not lifecycle events: they still work on a finished session and change nothing in it */
 assert(call(h,"project.inspect","{}"));assert(call(h,"session.audit","{}"));assert(call(h,"session.inspect","{}")&&strstr(response,"\"status\":\"APPLIED\""));
 /* undo / redo are live-history operations: the session that made the change keeps saying APPLIED, and a candidate based on the old revision is stale, not finished */
 AgentSession *other=start(h,600);assert(call(h,"draft.create","{}"));assert(call(h,"part.create","{\"name\":\"rival\"}"));
 select_session(applied);snprintf(expect,sizeof expect,"\"expected_revision\":\"%" PRIu64 "\",",lab_project_revision(lab_project(e)));
 assert(call_with(h,"project.undo",expect,"{}"));assert(applied->state==AGENT_APPLIED&&lab_entity_count(lab_project(e))==0);
 select_session(other);assert(!call(h,"draft.commit","{}")&&refused("PROJECT_REVISION_CONFLICT"));assert(other->state==AGENT_READY&&other->draft);
 select_session(applied);snprintf(expect,sizeof expect,"\"expected_revision\":\"%" PRIu64 "\",",lab_project_revision(lab_project(e)));assert(call_with(h,"project.redo",expect,"{}"));
 assert(applied->state==AGENT_APPLIED&&lab_entity_count(lab_project(e))==1);same_on_disk(record_applied,1,before,after);   /* byte-identical outcome across undo and redo */
 select_session(other);assert(!call(h,"draft.commit","{}")&&refused("PROJECT_REVISION_CONFLICT"));   /* still stale after the redo: the revision only moves forward */
 assert(call(h,"draft.discard","{}")&&other->state==AGENT_REJECTED&&!strcmp(other->status,"REJECTED"));
 hammer(h,other);   /* REJECTED is final as well */
 assert(!call(h,"draft.create","{}")&&refused("INVALID_SESSION_STATE"));

 /* two candidates from one base revision: the first commit wins, the second is refused with its draft intact and can still be rejected */
 AgentSession *a=start(h,600);assert(call(h,"draft.create","{}"));AgentSession *b=start(h,600);assert(call(h,"draft.create","{}"));
 select_session(a);assert(call(h,"part.create","{\"name\":\"A\"}"));select_session(b);assert(call(h,"part.create","{\"name\":\"B\"}"));
 select_session(a);assert(call(h,"draft.commit","{}")&&a->state==AGENT_APPLIED);
 select_session(b);assert(!call(h,"draft.commit","{}")&&refused("PROJECT_REVISION_CONFLICT")&&b->state==AGENT_READY&&b->draft);
 assert(call(h,"draft.discard","{}")&&b->state==AGENT_REJECTED);assert(lab_entity_count(lab_project(e))==2);   /* plate and A */

 /* CANCELLED: the draft is retained frozen for inspection, never committed or discarded, and the cancel is final */
 AgentSession *c=start(h,600);assert(call(h,"draft.create","{}"));assert(call(h,"part.create","{\"name\":\"never\"}"));assert(call(h,"transaction.begin","{}"));assert(call(h,"entity.rename","{\"id\":\"1\",\"name\":\"open\"}"));
 assert(call(h,"session.cancel","{}"));assert(c->state==AGENT_CANCELLED&&c->cancelled&&!strcmp(c->status,"CANCELLED")&&c->draft&&!lab_in_transaction(c->draft));
 const AgentSession *record_cancelled[]={c};save_record(record_cancelled,1,before);
 assert(!call(h,"draft.commit","{}")&&refused("CANCELLED"));
 assert(!call(h,"draft.discard","{}")&&refused("INVALID_SESSION_STATE")&&c->state==AGENT_CANCELLED);   /* discarding a cancelled session used to rewrite it to REJECTED */
 assert(!call(h,"session.cancel","{}")&&refused("INVALID_SESSION_STATE"));assert(!call(h,"draft.create","{}"));assert(!call(h,"part.create","{\"name\":\"never\"}"));
 assert(call(h,"draft.diff","{}")&&strstr(response,"never"));assert(call(h,"draft.inspect","{}"));   /* the frozen draft is still reviewable as data */
 same_on_disk(record_cancelled,1,before,after);assert(lab_entity_count(lab_project(e))==2);

 /* the budget timer: a finished session never becomes BUDGET_EXHAUSTED; an open one does, and is then final */
 fresh(&e,&h);
 AgentSession *timed_applied=start(h,2);assert(call(h,"draft.create","{}"));assert(call(h,"part.create","{\"name\":\"T\"}"));assert(call(h,"draft.commit","{}"));
 AgentSession *timed_rejected=start(h,2);assert(call(h,"draft.create","{}"));assert(call(h,"draft.discard","{}"));
 AgentSession *timed_cancelled=start(h,2);assert(call(h,"session.cancel","{}"));
 AgentSession *timed_open=start(h,2);assert(call(h,"draft.create","{}"));
 const AgentSession *finished[]={timed_applied,timed_rejected,timed_cancelled};save_record(finished,3,before);
 {struct timespec wait={2,500000000};nanosleep(&wait,NULL);}   /* two-second budgets, a margin of half a second for a loaded host */
 for(unsigned i=0;i<3;i++)lab_agent_tick(h,8);
 same_on_disk(finished,3,before,after);   /* three finished sessions: byte-identical after the timeout fired */
 assert(timed_open->state==AGENT_ENDED&&!strcmp(timed_open->status,"BUDGET_EXHAUSTED"));
 select_session(timed_open);assert(!call(h,"session.cancel","{}")&&refused("INVALID_SESSION_STATE"));assert(!call(h,"draft.discard","{}")&&refused("INVALID_SESSION_STATE"));assert(!strcmp(timed_open->status,"BUDGET_EXHAUSTED")&&timed_open->draft);

 /* audit capacity: the action after the last one ends an open session and never rewrites a finished one */
 fresh(&e,&h);
 AgentSession *full=start(h,600);assert(call(h,"draft.create","{}"));for(unsigned i=0;i<LAB_AGENT_CALLS-1;i++)assert(call(h,"draft.inspect","{}"));
 assert(!call(h,"part.create","{\"name\":\"unlogged\"}")&&refused("BUDGET_EXHAUSTED")&&full->state==AGENT_ENDED&&!strcmp(full->status,"AUDIT_LIMIT"));
 assert(!call(h,"session.cancel","{}")&&refused("INVALID_SESSION_STATE")&&!strcmp(full->status,"AUDIT_LIMIT"));assert(!call(h,"draft.discard","{}")&&refused("INVALID_SESSION_STATE"));

 /* a dropped connection rolls the transaction back, shows as a notice on an open session, and is silent on a finished one */
 fresh(&e,&h);
 AgentSession *dropped=start(h,600);assert(call(h,"draft.create","{}"));assert(call(h,"transaction.begin","{}"));assert(call(h,"part.create","{\"name\":\"half\"}"));
 lab_agent_disconnect(h,dropped->token);assert(dropped->state==AGENT_READY&&!strcmp(dropped->status,"DISCONNECTED_TRANSACTION_ROLLED_BACK")&&dropped->draft&&!lab_in_transaction(dropped->draft));
 assert(call(h,"draft.commit","{}")&&dropped->state==AGENT_APPLIED&&!strcmp(dropped->status,"APPLIED"));   /* the notice never stood in the way of the review, and the outcome replaces it */
 lab_agent_disconnect(h,dropped->token);assert(!strcmp(dropped->status,"APPLIED"));

 /* provider runtime: the outcome of a finished run goes through the same machine */
 LabProviderConfig config={.mode=LAB_PROVIDER_LOCAL,.executable="./tests/fixtures/agent/provider.py",.timeout=2,.max_iterations=16,.max_calls=100,.max_steps=1000,.permissions=31};
 LabAgentRuntime *r=lab_agent_runtime_create(h,&config,"success");assert(r);pump(h,r);
 assert(!strcmp(lab_agent_runtime_status(r),"AWAITING_REVIEW"));
 AgentSession *run=h->sessions+h->count-1;assert(!strcmp(run->token,lab_agent_runtime_session(r))&&run->state==AGENT_AWAITING_REVIEW&&run->draft);
 select_session(run);assert(call(h,"draft.commit","{}")&&run->state==AGENT_APPLIED);
 lab_agent_runtime_cancel(r);assert(run->state==AGENT_APPLIED&&!strcmp(run->status,"APPLIED")&&!run->cancelled);   /* the Cancel button after Apply used to erase the outcome */
 assert(!strcmp(lab_agent_runtime_status(r),"AWAITING_REVIEW"));   /* and a finished run keeps its own outcome */
 lab_agent_runtime_destroy(r);
 config.timeout=.1;r=lab_agent_runtime_create(h,&config,"timeout");assert(r);run=h->sessions+h->count-1;assert(run->state==AGENT_RUNNING&&!strcmp(run->status,"RUNNING"));
 lab_agent_runtime_cancel(r);assert(run->state==AGENT_CANCELLED&&!strcmp(lab_agent_runtime_status(r),"CANCELLED"));select_session(run);assert(!call(h,"draft.commit","{}"));assert(run->state==AGENT_CANCELLED);lab_agent_runtime_destroy(r);
 r=lab_agent_runtime_create(h,&config,"malformed");assert(r);pump(h,r);
 run=h->sessions+h->count-1;assert(run->state==AGENT_ENDED&&!strcmp(run->status,"MALFORMED_PROVIDER_OUTPUT"));select_session(run);assert(!call(h,"session.cancel","{}")&&refused("INVALID_SESSION_STATE")&&!strcmp(run->status,"MALFORMED_PROVIDER_OUTPUT"));lab_agent_runtime_destroy(r);

 remove(before);remove(after);lab_json_free(&answer);lab_agent_destroy(h);lab_editor_destroy(e);
 puts("Agent sessions: 70 (state, event) pairs of the table (24 allowed, 46 refused with the session byte-identical), terminal states immutable, notices, cancel / discard / apply twice / draft.create / edit on finished sessions, two-candidate and undo/redo boundaries, budget timer, audit limit, disconnect, provider runtime, outcome identical on disk PASS");
 return 0;
}
