#include "assistant_ui.h"
#include "engineering_fields.h"
#include <ctype.h>
#include <inttypes.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>

/* The model of the Assistant column and the decisions of the person (UI-3). Everything is derived from the project's tasks, the editor's journal and the host's sessions each time it is asked for. What
   is written here is the words of a LABEL (a state, an engine, who) and the way a recorded attempt is classified for the eye; the summary of an outcome, the reason of an attempt and the words of a no-solution state are the core's (R7) and are only carried: assistant.c draws them as they are. */
bool lab_assistant_init(LabApp *a){a->assistant=calloc(1,sizeof *a->assistant);if(!a->assistant){return false;}a->assistant->compose.engine=LAB_TASK_ENGINE_LOCAL;as_compose_reset(a);return true;}
void lab_assistant_destroy(LabApp *a){free(a->assistant);a->assistant=NULL;}
void lab_assistant_reset(LabApp *a){
    struct LabAssistantUi *u=AS(a);if(!u)return;
    unsigned engine=u->compose.engine;const LabTaskEvaluator *evaluator=u->evaluator;
    memset(u,0,sizeof *u);u->compose.engine=engine;u->evaluator=evaluator;as_compose_reset(a);
}
bool lab_assistant_active(const LabApp *a){return a->assistant&&(lab_readable_active(a)?lab_readable_assistant_tab(a):a->workspace==LAB_WORKSPACE_AGENT);}   /* UI-4: or the assistant tab of the two-pane screen */
LabAssistantView lab_assistant_view(const LabApp *a){return a->assistant?a->assistant->view:LAB_ASSISTANT_NONE;}
LabId lab_assistant_task(const LabApp *a){return a->assistant?a->assistant->task:0;}
size_t lab_assistant_session(const LabApp *a){return a->assistant?a->assistant->session:0;}
void lab_assistant_use_evaluator(LabApp *a,const LabTaskEvaluator *evaluator){if(a->assistant)a->assistant->evaluator=evaluator;}
void as_say(LabApp *a,LabResult r){struct LabAssistantUi *u=AS(a);if(!u){return;}if(r.code)snprintf(u->message,sizeof u->message,"%s",r.message);else u->message[0]=0;}
void lab_assistant_select_task(LabApp *a,LabId task){struct LabAssistantUi *u=AS(a);if(!u){return;}u->view=LAB_ASSISTANT_TASK;u->task=task;u->expanded=0;u->tried_all=false;u->scope_open=false;u->sentence_open=false;u->message[0]=0;}
void lab_assistant_select_session(LabApp *a,size_t index){struct LabAssistantUi *u=AS(a);if(!u){return;}u->view=LAB_ASSISTANT_SESSION;u->session=index;u->message[0]=0;u->calls_open=false;u->evidence_open=false;}
void lab_assistant_new_task(LabApp *a){struct LabAssistantUi *u=AS(a);if(!u){return;}u->view=LAB_ASSISTANT_COMPOSE;u->message[0]=0;as_compose_reset(a);}

/* ---------- words ---------- */
const char *as_engine_label(unsigned engine){return engine==LAB_TASK_ENGINE_EXTERNAL?"An external agent, through the Engineering API":"On this Mac — deterministic engine, no AI";}
LabFormatKind as_variable_kind(const LabProject *p,const LabTaskVariable *v){LabUnitKind k=lab_task_variable_kind(p,v);return k==LAB_LENGTH?LAB_FQ_LENGTH:k==LAB_ANGLE?LAB_FQ_ANGLE:LAB_FQ_FACTOR;}
void as_variable_names(const LabProject *p,const LabTaskVariable *v,char *out,size_t cap){
    size_t n=0;out[0]=0;
    for(unsigned k=0;k<v->count&&n+1<cap;k++){const LabParameter *pa=lab_parameter(p,v->parameter[k]);n+=(size_t)snprintf(out+n,cap-n,"%s%s",k?", ":"",pa?pa->name:"(missing)");}
}
void as_value_text(char *out,size_t cap,const LabProject *p,const LabTaskVariable *v,double si){lab_ui_number(out,cap,as_variable_kind(p,v),si,-1);}
const LabTask *as_task_of(LabApp *a,LabId id,const LabTaskRun **run){
    const LabTaskRun *r=lab_task_run(a->editor,id);if(run)*run=r;
    const LabTask *t=lab_task(lab_project(a->editor),id);return t?t:r?&r->definition:NULL;
}
/* The words of the column. A state of the machine of 24C has its own name; a run that ended without a proposal says why with the NAME of the core's reason, only spelt for a person (R7: nothing is worded here that
   the core did not say; R9: NOT_DETERMINABLE does not read as a no-solution state). */
static void word_of(const LabAssistantRow *r,char *out,size_t cap){
    const char *w="";bool external=r->engine==LAB_TASK_ENGINE_EXTERNAL;char spelt[48];
    switch(r->phase){
    case LAB_TASK_DRAFT:w=external?"Waiting for an agent":"Ready to run";break;
    case LAB_TASK_RUNNING:w=external?"An agent is working":"Working";break;
    case LAB_TASK_PROPOSAL_READY:w=r->stale?"Out of date":"Proposal ready";break;
    case LAB_TASK_NO_SOLUTION:{lab_field_label(spelt,sizeof spelt,lab_task_reason_name((LabTaskReason)r->reason));for(char *c=spelt+1;*c;c++){*c=(char)tolower((unsigned char)*c);}w=spelt;break;}
    case LAB_TASK_CANCELLED:if(r->reason==LAB_TASK_INTERRUPTED){lab_field_label(spelt,sizeof spelt,lab_task_reason_name(LAB_TASK_INTERRUPTED));for(char *c=spelt+1;*c;c++){*c=(char)tolower((unsigned char)*c);}w=spelt;}else w="Cancelled";break;
    case LAB_TASK_ACCEPTED:w=r->undone?"Applied, later undone":"Applied";break;
    case LAB_TASK_REJECTED:w="Rejected";break;
    default:w="";break;}
    snprintf(out,cap,"%s",w);
}
/* What depends on the model (is a run out of date? is its proposal in the baseline?) is asked of the core once per revision, not once per frame: each is a hash or an evaluation of the definition. */
static void model_flags(LabApp *a,const LabTaskRun *run,bool *stale,bool *undone){
    struct LabAssistantUi *u=AS(a);uint64_t revision=lab_project_revision(lab_project(a->editor));LabId id=run->definition.id;
    for(size_t i=0;i<u->memo_count;i++)if(u->memo[i].task==id&&u->memo[i].revision==revision&&u->memo[i].state==run->state){*stale=u->memo[i].stale;*undone=u->memo[i].undone;return;}
    char why[160];bool st=run->state==LAB_TASK_PROPOSAL_READY&&lab_task_run_stale(a->editor,run,why,sizeof why);
    bool un=run->state==LAB_TASK_ACCEPTED&&run->has_proposal&&!lab_task_proposal_in_baseline(a->editor,run);
    size_t at=u->memo_count<LAB_TASK_RUNS?u->memo_count++:0;u->memo[at].task=id;u->memo[at].revision=revision;u->memo[at].state=run->state;u->memo[at].stale=st;u->memo[at].undone=un;*stale=st;*undone=un;
}
static void fill_row(LabApp *a,LabAssistantRow *r,const LabTask *t,const LabTaskRun *run,LabId running){
    const LabProject *p=lab_project(a->editor);*r=(LabAssistantRow){.id=t->id,.phase=lab_task_state(a->editor,t->id),.engine=run?run->engine:t->engine,.template_present=lab_task(p,t->id)!=NULL,.has_run=run!=NULL};
    snprintf(r->name,sizeof r->name,"%s",t->name);
    if(run){r->reason=run->reason;r->attempts=run->attempts;r->evaluations=run->evaluations;r->seconds=run->seconds;model_flags(a,run,&r->stale,&r->undone);}
    r->claimed=lab_app_task_claimed(a,t->id);r->here=running==t->id;r->attention=r->phase==LAB_TASK_PROPOSAL_READY&&!r->stale;
    if(r->here&&AS(a)->running_task==t->id){r->seconds=AS(a)->progress.seconds;}
    word_of(r,r->word,sizeof r->word);
    char sec[40],cnt[24];
    if(r->has_run){lab_ui_number(sec,sizeof sec,LAB_FQ_TIME,r->seconds,-1);lab_ui_count(cnt,sizeof cnt,r->attempts);snprintf(r->meta,sizeof r->meta,"%s · %s attempt%s",sec,cnt,r->attempts==1?"":"s");}
    else{snprintf(r->meta,sizeof r->meta,"%s",r->engine==LAB_TASK_ENGINE_EXTERNAL?"For an external agent":"On this Mac");}
}
static unsigned group_of(LabTaskState s){switch(s){case LAB_TASK_PROPOSAL_READY:return 0;case LAB_TASK_RUNNING:return 1;case LAB_TASK_DRAFT:return 2;case LAB_TASK_NO_SOLUTION:return 3;case LAB_TASK_CANCELLED:return 4;case LAB_TASK_ACCEPTED:return 5;default:return 6;}}
static int compare_rows(const void *x,const void *y){const LabAssistantRow *a=x,*b=y;unsigned ga=group_of(a->phase),gb=group_of(b->phase);if(ga!=gb){return (int)ga-(int)gb;}return a->id<b->id?1:a->id>b->id?-1:0;}
size_t lab_assistant_rows(LabApp *a,LabAssistantRow *out,size_t cap){
    const LabProject *p=lab_project(a->editor);size_t n=0;LabId running=lab_app_task_running(a,NULL);
    for(size_t i=0;i<lab_task_count(p)&&n<cap;i++){const LabTask *t=lab_task_at(p,i);fill_row(a,&out[n++],t,lab_task_run(a->editor,t->id),running);}
    for(size_t i=0;i<lab_task_run_count(a->editor)&&n<cap;i++){const LabTaskRun *run=lab_task_run_at(a->editor,i);if(lab_task(p,run->definition.id)){continue;}fill_row(a,&out[n++],&run->definition,run,running);}   /* a run outlives its template */
    qsort(out,n,sizeof *out,compare_rows);return n;
}
const LabAssistantRow *as_row_of(LabApp *a,LabId task){struct LabAssistantUi *u=AS(a);for(size_t i=0;i<u->row_count;i++){if(u->rows[i].id==task){return &u->rows[i];}}return NULL;}

/* ---------- the look of a state and of an attempt ---------- */
typedef enum { G_DRAFT,G_PROPOSAL,G_APPLIED,G_REJECTED } Glyph;
static void draw_glyph(LabTree *t,const LabLayNode *n,LabCanvas *c,void *user){
    (void)t;const LabDesign *d=lab_design();Glyph g=(Glyph)(uintptr_t)user;LabRect r=lab_node_box(n);
    switch(g){   /* from the icon set, in the accent and the muted tones only: a task that is applied is not a verdict that is met, so nothing here is green */
    case G_DRAFT:lab_icon(c,LAB_ICON_EDIT,r,d->muted);break;                 /* a draft: the pencil */
    case G_PROPOSAL:lab_icon(c,LAB_ICON_READY,r,d->accent);break;            /* a proposal ready: the ring with its dot */
    case G_APPLIED:lab_icon(c,LAB_ICON_MEETS,r,d->accent);break;             /* applied: the check cut out of a disc, in the accent */
    case G_REJECTED:lab_icon(c,LAB_ICON_CLOSE,r,d->muted);break;             /* rejected: the cross */
    }
}
void as_glyph(LabTree *t,const char *id,unsigned idx,const LabAssistantRow *r){
    switch(r->phase){
    case LAB_TASK_RUNNING:lab_kit_state_glyph(t,id,idx,LAB_STATE_RUNNING);return;
    case LAB_TASK_NO_SOLUTION:if(r->reason==LAB_TASK_NOT_DETERMINABLE)lab_kit_verdict(t,id,idx,LAB_LOOK_UNDETERMINED,NULL);else lab_kit_state_glyph(t,id,idx,LAB_STATE_WARNING);return;
    case LAB_TASK_CANCELLED:lab_kit_state_glyph(t,id,idx,LAB_STATE_NOT_SET);return;
    case LAB_TASK_PROPOSAL_READY:if(r->stale){lab_kit_state_glyph(t,id,idx,LAB_STATE_WARNING);return;}lab_leaf(t,(LabNodeSpec){.id=id,.idx=idx,.w=LAB_PX(14),.h=LAB_PX(14),.draw=draw_glyph,.user=(void *)(uintptr_t)G_PROPOSAL,.flags=LAB_NODE_DECORATION});return;
    case LAB_TASK_ACCEPTED:lab_leaf(t,(LabNodeSpec){.id=id,.idx=idx,.w=LAB_PX(14),.h=LAB_PX(14),.draw=draw_glyph,.user=(void *)(uintptr_t)G_APPLIED,.flags=LAB_NODE_DECORATION});return;
    case LAB_TASK_REJECTED:lab_leaf(t,(LabNodeSpec){.id=id,.idx=idx,.w=LAB_PX(14),.h=LAB_PX(14),.draw=draw_glyph,.user=(void *)(uintptr_t)G_REJECTED,.flags=LAB_NODE_DECORATION});return;
    default:lab_leaf(t,(LabNodeSpec){.id=id,.idx=idx,.w=LAB_PX(14),.h=LAB_PX(14),.draw=draw_glyph,.user=(void *)(uintptr_t)G_DRAFT,.flags=LAB_NODE_DECORATION});return;
    }
}
/* R8: only an attempt in which every requirement MEETS has the look of a verdict that is met; an attempt that is UNDETERMINED keeps its own shape, whatever its value; a solve that failed is not judged. */
LabVerdictLook as_attempt_look(const LabTaskAttempt *x){
    if(x->admissible)return LAB_LOOK_MEETS;
    if(x->failed)return LAB_LOOK_NOT_EVALUATED;
    bool fails=false,undetermined=false;
    for(unsigned i=0;i<x->count;i++){if(x->result[i].verdict==LAB_VERDICT_FAILS)fails=true;else if(x->result[i].verdict==LAB_VERDICT_UNDETERMINED)undetermined=true;}
    return fails?LAB_LOOK_FAILS:undetermined?LAB_LOOK_UNDETERMINED:LAB_LOOK_NOT_EVALUATED;
}

/* ---------- what a run changes ---------- */
void as_change_line(LabApp *a,const LabTaskRun *run,char *out,size_t cap){
    const LabTask *t=&run->definition;const LabProject *p=lab_project(a->editor);size_t n=0;out[0]=0;
    if(!run->has_proposal)return;
    const LabTaskAttempt *base=run->attempts?lab_task_attempt(a->editor,t->id,0):NULL;if(base&&!base->baseline)base=NULL;
    for(unsigned i=0;i<t->variable_count&&n+1<cap;i++){
        char names[96],from[48],to[48];as_variable_names(p,&t->variable[i],names,sizeof names);as_value_text(to,sizeof to,p,&t->variable[i],lab_task_value(&t->variable[i],run->proposal_index[i]));
        LabQuantity now;bool live=!base&&run->state==LAB_TASK_PROPOSAL_READY&&t->variable[i].count&&!lab_parameter_value(p,t->variable[i].parameter[0],&now).code;   /* an agent records no baseline attempt: until it is decided, "before" is the design as it stands */
        if(base||live){as_value_text(from,sizeof from,p,&t->variable[i],base?base->value[i]:now.value);n+=(size_t)snprintf(out+n,cap-n,"%s%s %s → %s",i?"; ":"",names,from,to);}
        else n+=(size_t)snprintf(out+n,cap-n,"%s%s → %s",i?"; ":"",names,to);
    }
}

/* ---------- what the window saw happen ---------- */
void as_remember(LabApp *a,LabAssistantEventKind kind,LabId task,size_t session,const char *name,const char *engine,const char *what){
    struct LabAssistantUi *u=AS(a);if(u->event_count==AS_EVENTS){memmove(u->events,u->events+1,(AS_EVENTS-1)*sizeof *u->events);u->event_count--;}
    LabAssistantEvent *e=&u->events[u->event_count++];*e=(LabAssistantEvent){.kind=kind,.when=time(NULL),.task=task,.session=session,.revision=lab_project_revision(lab_project(a->editor))};
    snprintf(e->name,sizeof e->name,"%s",name?name:"");snprintf(e->engine,sizeof e->engine,"%s",engine?engine:"");snprintf(e->what,sizeof e->what,"%s",what?what:"");
}
size_t lab_assistant_events(const LabApp *a,LabAssistantEvent *out,size_t cap){const struct LabAssistantUi *u=a->assistant;size_t n=0;if(!u){return 0;}for(size_t i=u->event_count;i-->0&&n<cap;){out[n++]=u->events[i];}return n;}   /* newest first */
static void who(const LabTaskRun *run,char *out,size_t cap){if(run->engine==LAB_TASK_ENGINE_EXTERNAL)snprintf(out,cap,"%.60s — declared by the client, not verified",run->client[0]?run->client:"an external agent");else snprintf(out,cap,"%s",as_engine_label(LAB_TASK_ENGINE_LOCAL));}
static void observe_runs(LabApp *a){
    struct LabAssistantUi *u=AS(a);
    for(size_t i=0;i<lab_task_run_count(a->editor);i++){
        const LabTaskRun *run=lab_task_run_at(a->editor,i);LabId id=run->definition.id;size_t k=0;while(k<u->seen_count&&u->seen_task[k]!=id)k++;
        if(k==u->seen_count){if(k<LAB_TASK_RUNS){u->seen_task[k]=id;u->seen_phase[k]=(LabTaskState)run->state;u->seen_count++;}continue;}
        LabTaskState before=u->seen_phase[k],now=(LabTaskState)run->state;if(before==now){continue;}u->seen_phase[k]=now;
        if(!u->seen_ready)continue;
        char engine[140],line[200];who(run,engine,sizeof engine);line[0]=0;
        if(now==LAB_TASK_ACCEPTED){as_change_line(a,run,line,sizeof line);as_remember(a,LAB_EVENT_TASK_ACCEPTED,id,0,run->definition.name,engine,line);}
        else if(now==LAB_TASK_REJECTED){as_change_line(a,run,line,sizeof line);as_remember(a,LAB_EVENT_TASK_REJECTED,id,0,run->definition.name,engine,line);}
        else if(now==LAB_TASK_CANCELLED)as_remember(a,LAB_EVENT_TASK_CANCELLED,id,0,run->definition.name,engine,run->note);
    }
    u->seen_ready=true;
}
void lab_assistant_tick(LabApp *a){
    struct LabAssistantUi *u=AS(a);if(!u)return;
    u->running_task=lab_app_task_running(a,&u->progress);
    observe_runs(a);
    as_agents_tick(a);
    u->row_count=lab_assistant_rows(a,u->rows,AS_ROWS);
    if(u->view==LAB_ASSISTANT_NONE||(u->view==LAB_ASSISTANT_TASK&&!as_row_of(a,u->task))){
        /* nothing selected, or the task is gone: the proposal that waits first, else what is running, else the newest */
        if(u->row_count)lab_assistant_select_task(a,u->rows[0].id);else if(u->view==LAB_ASSISTANT_TASK)u->view=LAB_ASSISTANT_NONE;
    }
}

/* ---------- the decisions ---------- */
LabResult lab_assistant_run(LabApp *a,LabId task){
    struct LabAssistantUi *u=AS(a);const LabTask *t=lab_task(lab_project(a->editor),task);
    if(!t)return (LabResult){.code=LAB_NOT_FOUND,.id=task,.message="the task no longer exists"};
    if(t->engine==LAB_TASK_ENGINE_EXTERNAL)return (LabResult){.code=LAB_CONFLICT,.id=task,.message="this task is for an external agent: it takes it over through the Engineering API"};
    LabResult r=lab_app_task_run(a,task,(unsigned)(u->compose.workers>=1?u->compose.workers:1),u->evaluator);
    as_say(a,r);if(!r.code){lab_assistant_select_task(a,task);}return r;
}
LabResult lab_assistant_cancel(LabApp *a,LabId task){LabResult r=lab_app_task_cancel(a,task);as_say(a,r);return r;}
LabResult lab_assistant_accept(LabApp *a,LabId task){
    struct LabAssistantUi *u=AS(a);LabResult r=lab_task_accept(a->editor,task);as_say(a,r);
    if(!r.code){const LabTask *tk=lab_task(lab_project(a->editor),task);char tip[220];snprintf(tip,sizeof tip,"Applied by the Assistant: the proposal of the task \"%.120s\", accepted by you",tk?tk->name:"");lab_readable_attribute(a,"Assistant",tip);}
    if(!r.code){u->applied_task=task;u->applied_revision=lab_project_revision(lab_project(a->editor));}
    return r;
}
LabResult lab_assistant_reject(LabApp *a,LabId task){LabResult r=lab_task_reject(a->editor,task);as_say(a,r);return r;}
void lab_assistant_compare(LabApp *a,LabId task){
    const LabTaskRun *run=lab_task_run(a->editor,task);const LabProject *p=lab_project(a->editor);
    if(!run||!run->has_proposal||!lab_variant(p,run->proposal_variant)){as_say(a,(LabResult){.code=LAB_NOT_FOUND,.message="Compare requires a project variant. Review the proposed values on the task card."});return;}
    LabId question=0;LabQuestion list[64];size_t n=lab_questions(a,list,64);
    for(unsigned i=0;i<run->definition.requirement_count&&!question;i++){const LabRequirement *r=lab_requirement(p,run->definition.requirement[i]);if(!r)continue;
        for(unsigned k=0;k<r->count&&!question;k++)for(size_t m=0;m<n;m++)if(list[m].study==r->study[k]){question=r->study[k];break;}}
    lab_result_select(a,question);lab_result_set_variant(a,run->proposal_variant,question!=0);lab_app_open_chapter(a,LAB_CHAPTER_RESULT);
}
bool lab_assistant_proposal_note(LabApp *a,LabId variant,char *out,size_t cap){
    for(size_t i=0;i<lab_task_run_count(a->editor);i++){
        const LabTaskRun *run=lab_task_run_at(a->editor,i);if(!run->has_proposal||run->proposal_variant!=variant)continue;
        const LabTaskAttempt *x=lab_task_attempt(a->editor,run->definition.id,run->proposal_attempt);char engine[140];who(run,engine,sizeof engine);
        snprintf(out,cap,"Proposed by the task “%.60s” (%s). The run recorded: %s",run->definition.name,engine,x?x->reason:"");return true;
    }
    return false;
}
