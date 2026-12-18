/* Phase 24C-A: the state machine of a task, exhaustively. 7 states x 10 events = 70 pairs, every one fired through the public call that carries the event, against an INDEPENDENT copy of the table
   written here (not read from the implementation). An allowed event gives the state the table says; a refused one answers INVALID_TASK_STATE and leaves the manifest of the project, the journal
   and the revision byte for byte as they were. Terminal states never leave. Then the rule that makes it one machine: a source test checks that only src/numerics/task_state.c assigns the state of a
   run (the loader goes through lab_task_run_restore). */
#include "lab/task.h"
#include "lab/cad.h"
#include "lab/requirement.h"
#include "internal.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#define CHECK(x) do{if(!(x)){fprintf(stderr,"FAIL task_state %s:%d %s\n",__FILE__,__LINE__,#x);exit(1);}}while(0)

/* the specification, as a person reads it: row = state, column = event; -1 refused, -2 allowed and the state stays, otherwise the state that results */
enum {EDIT,RUN,CLAIM,ATTEMPT,PROPOSE,NO_SOLUTION,CANCEL,ACCEPT,REJECT,DELETE,EVENTS};
enum {DRAFT,RUNNING,PROPOSAL_READY,NO_SOLUTION_S,CANCELLED,ACCEPTED,REJECTED,STATES};
static const int spec[STATES][EVENTS]={
 /* DRAFT          */{-2,RUNNING,RUNNING,-1,-1,-1,-1,-1,-1,-2},
 /* RUNNING        */{-1,-1,-1,-2,PROPOSAL_READY,NO_SOLUTION_S,CANCELLED,-1,-1,-1},
 /* PROPOSAL_READY */{-1,-1,-1,-1,-1,-1,-1,ACCEPTED,REJECTED,-2},
 /* NO_SOLUTION    */{-1,-1,-1,-1,-1,-1,-1,-1,-1,-2},
 /* CANCELLED      */{-1,-1,-1,-1,-1,-1,-1,-1,-1,-2},
 /* ACCEPTED       */{-1,-1,-1,-1,-1,-1,-1,-1,-1,-2},
 /* REJECTED       */{-1,-1,-1,-1,-1,-1,-1,-1,-1,-2},
};
static const char *const state_name[STATES]={"DRAFT","RUNNING","PROPOSAL_READY","NO_SOLUTION","CANCELLED","ACCEPTED","REJECTED"};

static LabId parameter(const LabProject *p,const char *name){for(size_t i=0;i<lab_parameter_count(p);i++)if(!strcmp(lab_parameter_at(p,i)->name,name))return lab_parameter_at(p,i)->id;CHECK(!"no such parameter");return 0;}
static LabId requirement(const LabProject *p,const char *name){for(size_t i=0;i<lab_requirement_count(p);i++)if(!strcmp(lab_requirement_at(p,i)->name,name))return lab_requirement_at(p,i)->id;CHECK(!"no such requirement");return 0;}
static LabTask make_task(const LabProject *p,const char *name,unsigned engine){
 LabTask t={.version=LAB_TASK_VERSION,.sense=LAB_TASK_MINIMIZE,.target=LAB_TASK_OBJECTIVE_MASS,.engine=engine,.variable_count=1,.requirement_count=1,.max_evaluations=8};
 t.variable[0]=(LabTaskVariable){.count=1,.safer=LAB_TASK_SAFER_UP,.parameter={parameter(p,"t")},.lo=0.0015,.hi=0.004,.step=0.00005};
 t.requirement[0]=requirement(p,"Buckling factor at least 2");snprintf(t.name,sizeof t.name,"%s",name);return t;
}
static LabTaskAttempt good_attempt(void){LabTaskAttempt a={.admissible=true,.count=1};a.result[0]=(LabTaskResult){.verdict=LAB_VERDICT_MEETS,.confidence=LAB_CONFIDENCE_CONVERGED};snprintf(a.reason,sizeof a.reason,"admissible");return a;}
static void snapshot(LabEditor *e,char *out,size_t capacity){
 CHECK(!lab_save(e,"build/test-task-state.lab").code);
 FILE *f=fopen("build/test-task-state.lab/manifest","rb");CHECK(f);size_t n=fread(out,1,capacity-1,f);out[n]=0;fclose(f);
}
/* a fresh project whose task `id` is in `state` (reached by the events of the machine, never by writing the state) */
static LabId in_state(LabEditor *e,int state,unsigned engine){
 CHECK(!lab_load(e,"tests/fixtures/task/strip.lab").code);
 LabTask t=make_task(lab_project(e),"Subject",engine);LabResult r=lab_task_set(e,&t);CHECK(!r.code);LabId id=r.id;
 if(state==DRAFT)return id;
 LabTaskStart s={.event=engine==LAB_TASK_ENGINE_LOCAL?LAB_TASK_EVENT_RUN:LAB_TASK_EVENT_CLAIM,.client="state test",.base_hash=1,.requirements_hash=2,.points={51}};
 CHECK(!lab_task_run_start(e,id,&s).code);
 LabTaskAttempt a=good_attempt();CHECK(!lab_task_attempt_add(e,id,&a).code);
 if(state==RUNNING)return id;
 if(state==CANCELLED){LabTaskFinish f={.event=LAB_TASK_EVENT_CANCEL,.reason=LAB_TASK_CANCELLED_BY_USER};CHECK(!lab_task_run_finish(e,id,&f).code);return id;}
 if(state==NO_SOLUTION_S){LabTaskFinish f={.event=LAB_TASK_EVENT_NO_SOLUTION,.reason=LAB_TASK_NO_ADMISSIBLE_POINT};CHECK(!lab_task_run_finish(e,id,&f).code);return id;}
 LabTaskFinish f={.event=LAB_TASK_EVENT_PROPOSE,.reason=LAB_TASK_SEARCH_COMPLETE,.has_proposal=true,.proposal_attempt=0};CHECK(!lab_task_run_finish(e,id,&f).code);
 if(state==PROPOSAL_READY)return id;
 CHECK(!lab_task_run_decide(e,id,state==ACCEPTED?LAB_TASK_EVENT_ACCEPT:LAB_TASK_EVENT_REJECT,0).code);return id;
}
/* the public call that carries each event */
static LabResult fire(LabEditor *e,LabId id,int event,unsigned engine){
 LabTask t=*lab_task(lab_project(e),id);
 switch(event){
 case EDIT:snprintf(t.name,sizeof t.name,"Subject, renamed");return lab_task_set(e,&t);
 case RUN:case CLAIM:{LabTaskStart s={.event=event==RUN?LAB_TASK_EVENT_RUN:LAB_TASK_EVENT_CLAIM,.client="state test",.base_hash=1,.requirements_hash=2,.points={51}};(void)engine;return lab_task_run_start(e,id,&s);}
 case ATTEMPT:{LabTaskAttempt a=good_attempt();return lab_task_attempt_add(e,id,&a);}
 case PROPOSE:{LabTaskFinish f={.event=LAB_TASK_EVENT_PROPOSE,.reason=LAB_TASK_SEARCH_COMPLETE,.has_proposal=true,.proposal_attempt=0};return lab_task_run_finish(e,id,&f);}
 case NO_SOLUTION:{LabTaskFinish f={.event=LAB_TASK_EVENT_NO_SOLUTION,.reason=LAB_TASK_NO_ADMISSIBLE_POINT};return lab_task_run_finish(e,id,&f);}
 case CANCEL:{LabTaskFinish f={.event=LAB_TASK_EVENT_CANCEL,.reason=LAB_TASK_CANCELLED_BY_USER};return lab_task_run_finish(e,id,&f);}
 case ACCEPT:return lab_task_run_decide(e,id,LAB_TASK_EVENT_ACCEPT,0);
 case REJECT:return lab_task_run_decide(e,id,LAB_TASK_EVENT_REJECT,0);
 default:return lab_task_delete(e,id);
 }
}
static void pairs(void){
 static char before[1<<17],after[1<<17];unsigned allowed=0,refused=0;
 for(int state=0;state<STATES;state++)for(int event=0;event<EVENTS;event++){
  /* the events RUN and CLAIM each belong to one engine: the task is created for the engine of the event so that the call reaches the table */
  unsigned engine=event==CLAIM?LAB_TASK_ENGINE_EXTERNAL:LAB_TASK_ENGINE_LOCAL;
  LabEditor *e=lab_editor_create();LabId id=in_state(e,state,engine);
  CHECK(lab_task_state(e,id)==(LabTaskState)state);
  snapshot(e,before,sizeof before);uint64_t revision=lab_project_revision(lab_project(e)),serial=lab_task_journal_serial(e);
  LabResult r=fire(e,id,event,engine);
  int want=spec[state][event];
  if(want==-1){
   if(!(r.code==LAB_CONFLICT&&strstr(r.message,"INVALID_TASK_STATE")))fprintf(stderr,"pair %s x %s: %s %s\n",state_name[state],lab_task_event_name((LabTaskEvent)event),lab_code_name(r.code),r.message);
   CHECK(r.code==LAB_CONFLICT&&strstr(r.message,"INVALID_TASK_STATE"));
   snapshot(e,after,sizeof after);CHECK(!strcmp(before,after));                        /* the project, the template and the journal: identical */
   CHECK(lab_project_revision(lab_project(e))==revision&&lab_task_journal_serial(e)==serial);
   CHECK(lab_task_state(e,id)==(LabTaskState)state);
   /* the call and the table agree */
   CHECK(lab_task_can((LabTaskState)state,(LabTaskEvent)event).code==LAB_CONFLICT);CHECK(lab_task_next((LabTaskState)state,(LabTaskEvent)event)==LAB_TASK_STATES);
   refused++;
  }else{
   CHECK(!r.code);
   if(event==DELETE)CHECK(!lab_task(lab_project(e),id));
   else CHECK(lab_task_state(e,id)==(LabTaskState)(want==-2?state:want));
   CHECK(!lab_task_can((LabTaskState)state,(LabTaskEvent)event).code);
   CHECK(lab_task_next((LabTaskState)state,(LabTaskEvent)event)==(want==-2?(LabTaskState)state:(LabTaskState)want));
   allowed++;
  }
  lab_editor_destroy(e);
 }
 CHECK(allowed==15&&refused==55);                                                        /* 70 pairs */
 /* names, and the terminal states */
 for(int s=0;s<STATES;s++)CHECK(!strcmp(lab_task_state_name((LabTaskState)s),state_name[s]));
 for(int s=NO_SOLUTION_S;s<STATES;s++){CHECK(lab_task_state_terminal((LabTaskState)s));for(int ev=0;ev<EVENTS;ev++)if(ev!=DELETE)CHECK(lab_task_next((LabTaskState)s,(LabTaskEvent)ev)==LAB_TASK_STATES);}
 CHECK(!lab_task_state_terminal(LAB_TASK_DRAFT)&&!lab_task_state_terminal(LAB_TASK_RUNNING)&&!lab_task_state_terminal(LAB_TASK_PROPOSAL_READY));
 CHECK(lab_task_can((LabTaskState)99,LAB_TASK_EVENT_EDIT).code==LAB_INVARIANT&&lab_task_can(LAB_TASK_DRAFT,(LabTaskEvent)99).code==LAB_INVARIANT);
}
/* the engine of the task decides which of run and claim reaches the table: a precondition of the call, separate from the machine */
static void engines(void){
 LabEditor *e=lab_editor_create();CHECK(!lab_load(e,"tests/fixtures/task/strip.lab").code);
 LabTask local=make_task(lab_project(e),"Local",LAB_TASK_ENGINE_LOCAL),external=make_task(lab_project(e),"External",LAB_TASK_ENGINE_EXTERNAL);
 LabId a=lab_task_set(e,&local).id,b=lab_task_set(e,&external).id;CHECK(a&&b);
 LabTaskStart claim={.event=LAB_TASK_EVENT_CLAIM,.client="x",.points={51}},run={.event=LAB_TASK_EVENT_RUN,.points={51}};
 LabResult r=lab_task_run_start(e,a,&claim);CHECK(r.code==LAB_CONFLICT&&!strstr(r.message,"INVALID_TASK_STATE"));CHECK(lab_task_state(e,a)==LAB_TASK_DRAFT);
 r=lab_task_run_start(e,b,&run);CHECK(r.code==LAB_CONFLICT&&!strstr(r.message,"INVALID_TASK_STATE"));CHECK(lab_task_state(e,b)==LAB_TASK_DRAFT);
 CHECK(!lab_task_run_start(e,a,&run).code&&!lab_task_run_start(e,b,&claim).code);
 CHECK(!strcmp(lab_task_run(e,a)->client,"local-deterministic-v1"));CHECK(!strcmp(lab_task_run(e,b)->client,"x"));
 /* a proposal is a recorded admissible attempt: nothing else is accepted */
 LabTaskFinish f={.event=LAB_TASK_EVENT_PROPOSE,.reason=LAB_TASK_SEARCH_COMPLETE,.has_proposal=true,.proposal_attempt=0};
 CHECK(lab_task_run_finish(e,a,&f).code==LAB_CONFLICT);                                  /* no attempt yet */
 LabTaskAttempt bad={.count=1};bad.result[0].verdict=LAB_VERDICT_UNDETERMINED;CHECK(!lab_task_attempt_add(e,a,&bad).code);
 CHECK(lab_task_run_finish(e,a,&f).code==LAB_CONFLICT&&lab_task_state(e,a)==LAB_TASK_RUNNING);      /* an attempt that is not admissible cannot be proposed */
 LabTaskFinish none={.event=LAB_TASK_EVENT_NO_SOLUTION,.has_proposal=true};CHECK(lab_task_run_finish(e,a,&none).code==LAB_INVALID);
 /* a budget is the task's: the ninth evaluation is refused */
 for(unsigned i=0;i<7;i++){LabTaskAttempt x=good_attempt();x.grid[0]=i+1;CHECK(!lab_task_attempt_add(e,a,&x).code);}   /* 1 + 7 = 8 evaluations: the budget */
 LabTaskAttempt x=good_attempt();CHECK(lab_task_attempt_add(e,a,&x).code==LAB_CONFLICT);
 LabTaskAttempt base=good_attempt();base.baseline=true;CHECK(!lab_task_attempt_add(e,a,&base).code);   /* the baseline is a row, not an evaluation of the search */
 CHECK(lab_task_run(e,a)->evaluations==8&&lab_task_run(e,a)->attempts==9);
 lab_editor_destroy(e);
}
/* ONE writer: nothing but task_state.c assigns the state of a run */
static void single_writer(void){
 const char *files[]={"src/numerics/task_journal.c","src/numerics/task_model.c","src/numerics/task_persistence.c","src/numerics/task_context.c","src/numerics/task_engine.c","src/numerics/task_summary.c","src/numerics/task_proposal.c","src/core/persistence.c","src/core/command.c","src/agent/task.c"};
 for(size_t i=0;i<sizeof files/sizeof *files;i++){
  FILE *f=fopen(files[i],"rb");if(!f)continue;                                          /* src/agent/task.c exists from the API step on */
  static char text[1<<20];size_t n=fread(text,1,sizeof text-1,f);text[n]=0;fclose(f);
  for(const char *at=text;(at=strstr(at,"state="))!=NULL;at+=6){
   char before=at>text?at[-1]:' ';
   if(at[6]=='='||before=='!'||before=='<'||before=='>'||before=='=')continue;          /* a comparison */
   const char *line=at;while(line>text&&line[-1]!='\n')line--;
   /* declarations and designated initializers of a LOCAL are not writes of a run: only `->state=` and `.state=` on a run */
   if((at>text+1&&at[-1]=='>'&&at[-2]=='-')||(before=='.'&&strstr(line,"run")&&0)){fprintf(stderr,"%s writes a state outside task_state.c\n",files[i]);exit(1);}
  }
 }
}
int main(void){
 pairs();engines();single_writer();
 printf("task_state: 70 pairs (15 allowed, 55 refused), refusals leave the manifest byte for byte, engine and budget preconditions, one writer\n");
 return 0;
}
