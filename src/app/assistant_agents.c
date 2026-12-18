#include "lab/platform.h"
#include "assistant_ui.h"
#include "engineering_fields.h"
#include <ctype.h>
#include <inttypes.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>

/* The activity of agents that work through the Engineering API (UI-3, B1): who they are, what they are doing, what they changed in plain words, and the candidate they want reviewed. An agent's identity is
   what it declared and nothing is verified (R10); its changes are a sentence per change, not a diff of records; the candidate is reviewed with the same decision as a proposal. The states are those of
   24A (docs/AGENT_SESSIONS.md), Rejected and Cancelled included; the capabilities of the former AGENT panel (the list of sessions, the review of a draft with Apply and Reject, the timeline of calls,
   the evidence, Cancel, the provider configuration) are all here or in assistant_settings.c. */
static LabSize px(float v){return LAB_PX(v);}
static void caption(LabTree *t,const char *text,LabRole role){lab_leaf(t,(LabNodeSpec){.text=text,.ts={.size=lab_design()->t_caption,.role=role,.overflow=LAB_TEXT_WRAP}});}
static LabAgentHost *host(LabApp *a){return lab_app_agent_host(a);}
const char *as_provider_label(const char *provider){return !strcmp(provider,"external")?"External agent":!strcmp(provider,"local")?"Local program":!strcmp(provider,"openai")?"OpenAI":!strcmp(provider,"anthropic")?"Anthropic":provider;}
const char *as_session_word(const AgentSession *s){
    static char ended[96];
    switch(s->state){
    case AGENT_READY:return s->notice!=AGENT_NOTICE_NONE?"Needs a look":s->draft?"Draft ready":"Ready";
    case AGENT_RUNNING:return "Working";
    case AGENT_AWAITING_REVIEW:return "Awaiting review";
    case AGENT_APPLIED:return "Applied";
    case AGENT_REJECTED:return "Rejected";
    case AGENT_CANCELLED:return "Cancelled";
    default:lab_field_label(ended,sizeof ended,s->status);for(char *p=ended+1;*p;p++){*p=(char)tolower((unsigned char)*p);}return ended;}
}
static bool session_open(const AgentSession *s){return s->state==AGENT_READY||s->state==AGENT_RUNNING||s->state==AGENT_AWAITING_REVIEW;}
void as_session_who(const AgentSession *s,char *out,size_t cap){
    /* the identity the session declared: the model it named, else the client it named when it took a task over, else its provider; never verified */
    if(s->model[0]){snprintf(out,cap,"%s",s->model);return;}
    for(size_t i=s->audit_count;i-->0;){if(strcmp(s->audit[i].tool,"task.claim"))continue;const char *at=strstr(s->audit[i].arguments,"\"client\":\"");if(!at)continue;at+=10;size_t n=0;while(at[n]&&at[n]!=0x22)n++;   /* 0x22, the double quote: a quote in a character literal made the R7 scan of test_ui_rules read the rest of the line as a string */if(n){snprintf(out,cap,"%.*s",(int)n,at);return;}}
    snprintf(out,cap,"%s",as_provider_label(s->provider));
}
bool as_session_applicable(LabApp *a,size_t index,bool *open_draft,bool *current){
    /* the rule of the Apply button (24A): an open draft, made on the live revision (else it can only be rejected: PROJECT_REVISION_CONFLICT), valid, its experiments finished and its verification met */
    LabAgentHost *h=host(a);if(open_draft)*open_draft=false;if(current)*current=false;if(!h||index>=lab_agent_session_count(h))return false;AgentSession *s=&h->sessions[index];
    bool open=s->draft&&!s->cancelled&&(s->state==AGENT_READY||s->state==AGENT_AWAITING_REVIEW)&&!lab_in_transaction(s->draft);
    bool now=s->base_revision==lab_project_revision(lab_project(a->editor));if(open_draft)*open_draft=open;if(current)*current=now;
    if(!open||!now||!session_open(s))return false;
    bool valid=!lab_validate(lab_project(s->draft)).code;
    for(size_t i=0;i<s->run_count;i++)valid=valid&&lab_experiment_complete(s->runs[i])&&!s->run_result[i].code&&!s->run_pending[i];
    for(size_t i=0;i<s->verification_count;i++)valid=valid&&s->verification_runs[i]->evidence.criterion_met;
    return valid;
}
void as_session_glyph(LabTree *t,const char *id,unsigned idx,const AgentSession *s){
    LabAssistantRow fake={.phase=s->state==AGENT_RUNNING?LAB_TASK_RUNNING:s->state==AGENT_AWAITING_REVIEW?LAB_TASK_PROPOSAL_READY:s->state==AGENT_APPLIED?LAB_TASK_ACCEPTED:s->state==AGENT_REJECTED?LAB_TASK_REJECTED:s->state==AGENT_CANCELLED?LAB_TASK_CANCELLED:s->state==AGENT_ENDED?LAB_TASK_NO_SOLUTION:LAB_TASK_DRAFT,.reason=LAB_TASK_BUDGET_EXHAUSTED};
    as_glyph(t,id,idx,&fake);
}

/* ---------- the change of a draft, in words ---------- */
static void humanize(const char *key,char *out,size_t cap){lab_field_label(out,cap,key);for(char *p=out+1;*p;p++)*p=(char)tolower((unsigned char)*p);}
static void field_value(const AgentRecord *r,const LabProject *p,LabId id,const char *key,char *text,size_t cap){
    if(!r){return;}const void *data=NULL;for(size_t i=0;i<r->count(p);i++){if(*(const LabId*)r->at(p,i)==id){data=r->at(p,i);break;}}if(!data)return;
    for(size_t i=0;i<r->field_count;i++){const AgentField *f=r->fields+i;if(strcmp(f->name,key)){continue;}if(f->type==AF_DOUBLE&&f->count==1)lab_format_quantity(text,cap,*(const double*)((const char*)data+f->offset),lab_engineering_unit(r,f,data));}
}
static void add_line(AsChanges *c,const char *text){if(c->count<AS_LINES){size_t n=strlen(text);if(n>=sizeof c->line[0]){n=sizeof c->line[0]-1;}memcpy(c->line[c->count],text,n);c->line[c->count][n]=0;c->count++;}}
static void describe(AgentSession *s,const LabJson *j,unsigned n,AsChanges *c){
    const char *op=lab_json_string(j,lab_json_get(j,n,"operation")),*record=lab_json_string(j,lab_json_get(j,n,"record")),*idtext=lab_json_string(j,lab_json_get(j,n,"id"));
    const AgentRecord *definition=record?lab_agent_record(record):NULL;char identity[128]="";char label[96];humanize(record?record:"record",label,sizeof label);
    LabId id=idtext?strtoull(idtext,NULL,10):0;const LabProject *project=lab_project(s->draft);
    if(definition&&id){bool found=false;for(size_t k=0;k<definition->count(project);k++){const void *v=definition->at(project,k);if(*(const LabId*)v==id){lab_record_name(project,definition,v,identity,sizeof identity);found=true;break;}}
        if(!found&&s->base){const LabProject *base=lab_project(s->base);for(size_t k=0;k<definition->count(base);k++){const void *v=definition->at(base,k);if(*(const LabId*)v==id){lab_record_name(base,definition,v,identity,sizeof identity);found=true;break;}}}}
    char line[520];
    if(op&&!strcmp(op,"CREATE")){snprintf(line,sizeof line,"Added %s %s",label,identity);add_line(c,line);return;}
    if(op&&!strcmp(op,"DELETE")){snprintf(line,sizeof line,"Removed %s %s",label,identity);add_line(c,line);return;}
    unsigned old=lab_json_get(j,n,"old"),fresh=lab_json_get(j,n,"new");unsigned lines=0,more=0;
    if(j->nodes[fresh].type!=LJ_OBJECT){snprintf(line,sizeof line,"Changed %s %s",label,identity);add_line(c,line);return;}
    for(unsigned f=j->nodes[fresh].child;f;f=j->nodes[f].next){
        const char *key=j->nodes[f].key;if(!strcmp(key,"id")||strstr(key,"version")){continue;}unsigned previous=lab_json_get(j,old,key);char before[512],after[512];LabJsonWriter bw={before,0,sizeof before,false},nw={after,0,sizeof after,false};lab_json_emit(&bw,j,previous);lab_json_emit(&nw,j,f);
        if(j->nodes[previous].type==LJ_STRING)snprintf(before,sizeof before,"%s",lab_json_string(j,previous));
        if(j->nodes[f].type==LJ_STRING)snprintf(after,sizeof after,"%s",lab_json_string(j,f));
        if(bw.failed||nw.failed||!strcmp(before,after))continue;
        if(definition&&id){field_value(definition,lab_project(s->base),id,key,before,sizeof before);field_value(definition,lab_project(s->draft),id,key,after,sizeof after);}
        if(lines>=3){more++;continue;}lines++;
        char field[96];humanize(key,field,sizeof field);
        if(record&&!strcmp(record,"parameter")&&!strcmp(key,"expression"))snprintf(line,sizeof line,"Parameter %s: %.60s → %.60s",identity,before,after);   /* the usual change, said as a person says it */
        else snprintf(line,sizeof line,"%s %s: %s %.40s → %.40s",label,identity,field,before,after);
        add_line(c,line);
    }
    if(more){snprintf(line,sizeof line,"…and %u more field%s of %s %s",more,more==1?"":"s",label,identity);add_line(c,line);}
}
static void refresh(LabApp *a,size_t index){
    AgentSession *s=&host(a)->sessions[index];AsChanges *c=&AS(a)->changes[index];if(!s->draft)return;
    uint64_t revision=lab_project_revision(lab_project(s->draft));if(c->valid&&c->revision==revision)return;
    c->valid=true;c->revision=revision;c->count=0;c->total=0;
    for(unsigned offset=0;offset<64&&c->count<AS_LINES;offset+=5){
        char *diff=malloc(32768);if(!diff){return;}LabJsonWriter w={diff,0,32768,false};lab_agent_diff_page(&w,s,offset,5);LabJson j;
        if(w.failed||!lab_json_parse(&j,diff)){free(diff);break;}
        double total=0;lab_json_number(&j,lab_json_get(&j,1,"total"),&total);c->total=(unsigned)total;
        unsigned changes=lab_json_get(&j,1,"changes");for(unsigned n=j.nodes[changes].child;n;n=j.nodes[n].next)describe(s,&j,n,c);
        lab_json_free(&j);free(diff);if(offset+5>=c->total)break;
    }
}
void as_agents_tick(LabApp *a){
    struct LabAssistantUi *u=AS(a);LabAgentHost *h=host(a);if(!h){return;}size_t count=lab_agent_session_count(h);
    for(size_t i=0;i<count;i++){
        AgentSession *s=&h->sessions[i];if(s->draft)refresh(a,i);
        if(i>=u->seen_sessions){u->seen_session[i]=s->state;continue;}
        if(u->seen_session[i]==s->state){continue;}AgentState before=u->seen_session[i];u->seen_session[i]=s->state;(void)before;
        char name[96],engine[140];snprintf(name,sizeof name,"Session %zu · %s",i+1,as_provider_label(s->provider));snprintf(engine,sizeof engine,"%s — declared, not verified",as_provider_label(s->provider));
        char what[200]="";AsChanges *c=&u->changes[i];if(c->valid&&c->count)snprintf(what,sizeof what,"%s%s",c->line[0],c->total>1?" …":"");
        if(s->state==AGENT_APPLIED)as_remember(a,LAB_EVENT_SESSION_APPLIED,0,i,name,engine,what);
        else if(s->state==AGENT_REJECTED)as_remember(a,LAB_EVENT_SESSION_REJECTED,0,i,name,engine,what);
    }
    if(count>u->seen_sessions&&u->view==LAB_ASSISTANT_SESSION&&u->session<count&&!session_open(&h->sessions[u->session])&&u->seen_sessions)u->session=count-1;   /* the review follows the newest session when the one on screen is finished */
    u->seen_sessions=count;
}

/* ---------- the column ---------- */
void as_connect_card(LabApp *a,LabTree *t,bool compact){
    if(compact){   /* ui6: the path and Copy; what to do with it is the tooltip */
        const char *socket=lab_app_agent_socket(a);
        lab_open(t,(LabNodeSpec){.id="copy-row",.axis=LAB_LAY_ROW,.w=LAB_FILL,.gap=8,.cross=LAB_CROSS_CENTER,.tooltip=socket[0]?"Give this path to an agent that speaks the Engineering API (labctl, a script, Claude Code, Codex): it works in drafts and tasks that you review":NULL});
        lab_leaf(t,(LabNodeSpec){.id="socket",.text=socket[0]?socket:"The Engineering API is not listening",.w=LAB_GROW(1),.tooltip=socket[0]?socket:NULL,.ts={.size=lab_design()->t_caption,.face=LAB_FONT_MONO,.role=socket[0]?LAB_ROLE_TEXT:LAB_ROLE_MUTED,.min_chars=6}});
        lab_kit_button(t,"copy-api",0,"Copy the API path",LAB_ICON_NONE,LAB_BUTTON_SECONDARY,LAB_KIT_COMPACT|(socket[0]?0:LAB_NODE_DISABLED),LAB_FIT);lab_close(t);return;}
    caption(t,"Local API socket on this Mac",LAB_ROLE_MUTED);
    lab_leaf(t,(LabNodeSpec){.id="socket",.text=lab_app_agent_socket(a)[0]?lab_app_agent_socket(a):"The Engineering API is not listening in this window.",.ts={.size=lab_design()->t_caption,.face=LAB_FONT_MONO,.role=LAB_ROLE_TEXT,.overflow=LAB_TEXT_WRAP}});
    lab_open(t,(LabNodeSpec){.id="copy-row",.axis=LAB_LAY_ROW,.gap=8});lab_kit_button(t,"copy-api",0,"Copy the API path",LAB_ICON_NONE,LAB_BUTTON_SECONDARY,LAB_KIT_COMPACT,LAB_FIT);lab_close(t);
    caption(t,"Run an agent that speaks the Engineering API (labctl, a script, an assistant such as Claude Code or Codex) and give it this path. It sees the live project and works in drafts and tasks that you review. What it says about itself is shown as declared, not verified.",LAB_ROLE_MUTED);
}
void as_agents_column(LabApp *a){
    LabTree *t=a->tree;struct LabAssistantUi *u=AS(a);LabAgentHost *h=host(a);size_t count=h?lab_agent_session_count(h):0;
    lab_kit_section_title(t,"AGENT ACTIVITY");
    for(size_t i=0;i<count;i++){
        const AgentSession *s=&h->sessions[i];char name[120],tip[200];snprintf(name,sizeof name,"Session %zu · %s",i+1,as_provider_label(s->provider));snprintf(tip,sizeof tip,"%s · %s",name,as_session_word(s));
        bool selected=u->view==LAB_ASSISTANT_SESSION&&u->session==i;
        lab_open(t,(LabNodeSpec){.id="session",.idx=(unsigned)i,.axis=LAB_LAY_COLUMN,.w=LAB_FILL,.pad=12,.gap=4,.paint=LAB_PAINT_CARD,.flags=LAB_NODE_INTERACTIVE|(selected?LAB_NODE_SELECTED:0),.label=name,.tooltip=tip});
        lab_leaf(t,(LabNodeSpec){.id="name",.text=name,.ts={.size=lab_design()->t_body,.weight=LAB_WEIGHT_MEDIUM,.role=selected?LAB_ROLE_ACCENT:LAB_ROLE_TEXT,.min_chars=8}});
        lab_open(t,(LabNodeSpec){.id="state",.axis=LAB_LAY_ROW,.gap=6,.cross=LAB_CROSS_CENTER});as_session_glyph(t,"glyph",(unsigned)i,s);
        lab_leaf(t,(LabNodeSpec){.id="word",.text=as_session_word(s),.ts={.size=lab_design()->t_caption,.weight=LAB_WEIGHT_MEDIUM,.role=s->state==AGENT_AWAITING_REVIEW?LAB_ROLE_ACCENT:LAB_ROLE_TEXT,.min_chars=6}});lab_close(t);
        lab_leaf(t,(LabNodeSpec){.id="who",.text="identity declared, not verified",.ts=lab_kit_caption(LAB_ROLE_MUTED)});
        lab_close(t);
    }
    if(!count)caption(t,"Agents you connect appear here: who they say they are, what they are doing, what they changed.",LAB_ROLE_MUTED);
    lab_kit_chip(t,"connect",0,"Connect an agent",LAB_NODE_DASHED,false);
}
void as_open_runs(LabApp *a,AgentSession *s){   /* its completed runs, opened in the Result chapter as before */
    for(size_t k=0;k<s->run_count&&a->experiment_count<32;k++){bool present=false;for(size_t m=0;m<a->experiment_count;m++){if(a->experiments[m]==s->runs[k]){present=true;}}if(!present){LabExperiment *run=lab_experiment_retain(s->runs[k]);if(run)a->experiments[a->experiment_count++]=run;}}
    if(a->experiment_count){a->experiment_selected=a->experiment_count-1;a->compare_selected=0;a->workspace=LAB_WORKSPACE_ANALYZE;LabExperiment *e=a->experiments[a->experiment_selected];
        for(size_t ch=0;ch<lab_experiment_channels(e);ch++){const LabMeasurementChannel *channel=lab_experiment_channel(e,ch);if(channel->kind==111&&lab_device(lab_project(a->editor),channel->source)&&lab_device(lab_project(a->editor),channel->source)->type==LAB_E_MOTOR){a->plot_channel=ch;}if(channel->kind==30)a->secondary_channel=ch;}a->dual_plot=true;}
    }
void as_agents_after_run(LabApp *a){
    LabTree *t=a->tree;struct LabAssistantUi *u=AS(a);LabAgentHost *h=host(a);unsigned i;
    if(lab_clicked_idx(t,"session",&i)&&h&&i<lab_agent_session_count(h))lab_assistant_select_session(a,i);
    if(lab_clicked(t,"connect"))lab_ui_overlay_open(&a->ui,lab_id("connect"),LAB_LAYER_POPOVER,false);
    if(lab_clicked(t,"copy-api"))snprintf(a->clipboard_request,sizeof a->clipboard_request,"%s",lab_app_agent_socket(a));
    if(u->view!=LAB_ASSISTANT_SESSION||!h||u->session>=lab_agent_session_count(h))return;
    AgentSession *s=&h->sessions[u->session];
    if(lab_clicked(t,"apply")){char who[64],tip[220];as_session_who(s,who,sizeof who);LabResult r=lab_app_agent_call(a,u->session,"draft.commit","{}");as_say(a,r);
        if(!r.code){a->simulation_running=false;lab_app_status(a,(LabResult){.code=LAB_OK,.message="Agent candidate applied as one undoable change"});snprintf(tip,sizeof tip,"%s — declared by the client, not verified · its draft, accepted by you in the Assistant",who);lab_readable_attribute(a,who,tip);}}
    if(lab_clicked(t,"discard")){LabResult r=lab_app_agent_call(a,u->session,"draft.discard","{}");as_say(a,r);if(!r.code)lab_app_status(a,(LabResult){.code=LAB_OK,.message="Agent candidate discarded"});}
    if(lab_clicked(t,"stop")){LabResult r=lab_app_agent_call(a,u->session,"session.cancel","{}");as_say(a,r);}
    if(lab_clicked(t,"calls-toggle"))u->calls_open=!u->calls_open;
    if(lab_clicked(t,"evidence-toggle"))u->evidence_open=!u->evidence_open;
    if(lab_clicked(t,"open-runs"))as_open_runs(a,s);
}

/* ---------- one session ---------- */
static const char *operation_name(const char *tool){if(strstr(tool,"inspect")||strstr(tool,"list")||strstr(tool,"summary")){return "Looked at the project";}if(strstr(tool,"experiment.run")){return "Ran an experiment";}if(strstr(tool,"experiment")){return "Looked at the evidence of an experiment";}if(strstr(tool,"compare")){return "Compared a candidate";}if(strstr(tool,"commit")){return "Applied the reviewed changes";}if(strstr(tool,"discard")){return "Discarded the candidate";}if(strstr(tool,"draft.create")){return "Opened an isolated draft";}if(strstr(tool,"task.")){return "Worked on a task";}if(strstr(tool,"command")||strstr(tool,".set")){return "Changed a definition in its draft";}return tool;}
const AsChanges *as_session_changes(LabApp *a,size_t index){LabAgentHost *h=host(a);if(!h||index>=lab_agent_session_count(h))return NULL;if(h->sessions[index].draft)refresh(a,index);return &AS(a)->changes[index];}
static void changes_card(LabApp *a,size_t index,const char *title,bool applied_kind){
    LabTree *t=a->tree;const AsChanges *c=&AS(a)->changes[index];(void)applied_kind;
    lab_leaf(t,(LabNodeSpec){.text=title,.ts=lab_kit_text_style(lab_design()->t_caption,true,LAB_ROLE_ACCENT)});
    if(!c->valid||!c->count){caption(t,"The window did not see a draft of this session, so it has no list of changes.",LAB_ROLE_MUTED);return;}
    for(unsigned i=0;i<c->count;i++)lab_leaf(t,(LabNodeSpec){.id="change",.idx=i,.text=c->line[i],.ts={.size=lab_design()->t_body,.role=LAB_ROLE_TEXT,.overflow=LAB_TEXT_WRAP}});
    if(c->total>c->count&&c->count>=AS_LINES){char line[80],n[24];lab_ui_count(n,sizeof n,c->total);snprintf(line,sizeof line,"%s changes in all; the first ones are listed.",n);caption(t,line,LAB_ROLE_MUTED);}
}
void as_agents_detail(LabApp *a){
    LabTree *t=a->tree;struct LabAssistantUi *u=AS(a);LabAgentHost *h=host(a);
    if(!h||u->session>=lab_agent_session_count(h)){lab_leaf(t,(LabNodeSpec){.text="No such session",.ts=lab_kit_title()});return;}
    AgentSession *s=&h->sessions[u->session];char title[140],line[320];
    snprintf(title,sizeof title,"Session %zu · %s",u->session+1,as_provider_label(s->provider));
    lab_leaf(t,(LabNodeSpec){.id="title",.text=title,.ts={.size=lab_design()->t_title,.bold=true,.role=LAB_ROLE_TEXT,.overflow=LAB_TEXT_WRAP,.max_lines=2}});
    snprintf(line,sizeof line,"%s%s%s — declared by the client, not verified",as_provider_label(s->provider),s->model[0]?" · ":"",s->model);caption(t,line,LAB_ROLE_MUTED);
    if(u->message[0])lab_kit_banner(t,"message",LAB_BANNER_WARNING,"Not done",u->message);
    lab_open(t,(LabNodeSpec){.id="session-card",.axis=LAB_LAY_COLUMN,.w=LAB_FILL,.pad=16,.gap=8,.paint=LAB_PAINT_CARD});
    lab_open(t,(LabNodeSpec){.id="head",.axis=LAB_LAY_ROW,.gap=8,.cross=LAB_CROSS_CENTER});as_session_glyph(t,"glyph",0,s);
    lab_leaf(t,(LabNodeSpec){.id="word",.text=as_session_word(s),.ts={.size=lab_design()->t_headline,.bold=true,.role=LAB_ROLE_TEXT,.min_chars=6}});lab_close(t);
    if(s->goal[0]){lab_leaf(t,(LabNodeSpec){.text="Goal it was given, as it declared it",.ts=lab_kit_caption(LAB_ROLE_MUTED)});lab_leaf(t,(LabNodeSpec){.id="goal",.text=s->goal,.ts={.size=lab_design()->t_body,.role=LAB_ROLE_TEXT,.overflow=LAB_TEXT_WRAP,.max_lines=3}});}
    if(s->notice!=AGENT_NOTICE_NONE&&session_open(s))lab_kit_banner(t,"notice",LAB_BANNER_WARNING,"Needs a look",s->status);
    snprintf(line,sizeof line,"%u of %u calls · %u of %u steps",s->calls,s->max_calls,s->steps,s->max_steps);caption(t,line,LAB_ROLE_MUTED);
    lab_close(t);
    /* the candidate: what it would change, and the decision */
    bool open_draft,current;bool valid=as_session_applicable(a,u->session,&open_draft,&current);   /* a draft made on an older model can be rejected, never applied (24A: PROJECT_REVISION_CONFLICT) */
    if(s->draft&&session_open(s)){
        lab_open(t,(LabNodeSpec){.id="candidate",.axis=LAB_LAY_COLUMN,.w=LAB_FILL,.pad=16,.gap=8,.paint=LAB_PAINT_CARD});
        changes_card(a,u->session,"WHAT IT WOULD CHANGE",false);
        snprintf(line,sizeof line,"The live project is unchanged by this draft. Draft base %" PRIu64 " · live %" PRIu64 ".",s->base_revision,lab_project_revision(lab_project(a->editor)));caption(t,line,LAB_ROLE_MUTED);
        if(open_draft&&!current)caption(t,"The model changed after this draft was made: it can no longer be applied, only rejected.",LAB_ROLE_WARNING);
        else if(!valid)caption(t,"Apply needs a valid, complete current draft: its experiments finished, its verification met, the model as it was when the draft was made.",LAB_ROLE_WARNING);
        lab_open(t,(LabNodeSpec){.id="decision",.axis=LAB_LAY_ROW,.gap=8,.cross=LAB_CROSS_CENTER});lab_kit_spacer(t,1);
        lab_kit_button(t,"discard",0,"Reject",LAB_ICON_NONE,LAB_BUTTON_SECONDARY,open_draft?0:LAB_NODE_DISABLED,LAB_FIT);
        lab_kit_button(t,"apply",0,"Apply",LAB_ICON_NONE,LAB_BUTTON_PRIMARY,valid?0:LAB_NODE_DISABLED,LAB_FIT);lab_close(t);
        lab_close(t);
    }else if(s->state==AGENT_APPLIED||s->state==AGENT_REJECTED){
        lab_open(t,(LabNodeSpec){.id="candidate",.axis=LAB_LAY_COLUMN,.w=LAB_FILL,.pad=16,.gap=8,.paint=LAB_PAINT_CARD});
        changes_card(a,u->session,s->state==AGENT_APPLIED?"WHAT WAS APPLIED":"WHAT WAS REJECTED",true);
        LabAssistantEvent ev[AS_EVENTS];size_t n=lab_assistant_events(a,ev,AS_EVENTS);char when[48]="";
        for(size_t i=0;i<n;i++)if(ev[i].task==0&&ev[i].session==u->session&&ev[i].kind>=LAB_EVENT_SESSION_APPLIED){struct tm tm;localtime_r(&ev[i].when,&tm);strftime(when,sizeof when,"%d %b %H:%M",&tm);break;}
        lab_kit_row_value(t,"when",0,s->state==AGENT_APPLIED?"Applied":"Rejected",when[0]?when:"in an earlier session: the time was not recorded",LAB_ROLE_TEXT);
        lab_close(t);
    }
    /* what it did */
    lab_kit_section_title(t,"WHAT IT DID");
    unsigned reads=0,studies=0,edits=0,other=0;
    for(size_t i=0;i<s->audit_count;i++){const char *tool=s->audit[i].tool;if(strstr(tool,"inspect")||strstr(tool,"list")||strstr(tool,"summary")||strstr(tool,"audit"))reads++;else if(strstr(tool,"experiment")||strstr(tool,"solve")||strstr(tool,"verification")||strstr(tool,"simulation"))studies++;else if(strstr(tool,"command")||strstr(tool,".set")||strstr(tool,"draft.")||strstr(tool,"transaction"))edits++;else other++;}
    char a1[24];
    lab_ui_count(a1,sizeof a1,reads);snprintf(line,sizeof line,"%s time%s",a1,reads==1?"":"s");lab_kit_row_value(t,"d-read",0,"Looked at the project",line,LAB_ROLE_TEXT);
    lab_ui_count(a1,sizeof a1,studies);snprintf(line,sizeof line,"%s time%s",a1,studies==1?"":"s");lab_kit_row_value(t,"d-study",0,"Ran or read a study",line,LAB_ROLE_TEXT);
    lab_ui_count(a1,sizeof a1,edits);snprintf(line,sizeof line,"%s time%s",a1,edits==1?"":"s");lab_kit_row_value(t,"d-edit",0,"Worked in a draft",line,LAB_ROLE_TEXT);
    if(other){lab_ui_count(a1,sizeof a1,other);snprintf(line,sizeof line,"%s time%s",a1,other==1?"":"s");lab_kit_row_value(t,"d-other",0,"Other calls",line,LAB_ROLE_TEXT);}
    lab_open(t,(LabNodeSpec){.id="calls-toggle",.axis=LAB_LAY_ROW,.h=px(30),.gap=6,.cross=LAB_CROSS_CENTER,.paint=LAB_PAINT_ROW,.flags=LAB_NODE_INTERACTIVE,.label="The calls, one by one"});
    lab_leaf(t,(LabNodeSpec){.icon=u->calls_open?LAB_ICON_DOWN:LAB_ICON_CHEVRON,.icon_size=12,.ts={.role=LAB_ROLE_MUTED}});lab_leaf(t,(LabNodeSpec){.text="The calls, one by one",.ts={.size=lab_design()->t_body,.role=LAB_ROLE_TEXT}});lab_close(t);
    if(u->calls_open){unsigned shown=0;
        for(size_t i=0;i<s->audit_count&&shown<40;){AgentAudit *v=s->audit+i;size_t end=i+1;while(end<s->audit_count&&!strcmp(s->audit[end].tool,v->tool)&&s->audit[end].failed==v->failed)end++;
            char n1[24];lab_ui_count(n1,sizeof n1,end-i);snprintf(line,sizeof line,"%s%s%s",operation_name(v->tool),end-i>1?" · ":"",end-i>1?n1:"");
            char detail[200];snprintf(detail,sizeof detail,"%s · %s · revision %" PRIu64 " → %" PRIu64,v->tool,v->failed?"error":"complete",v->before,s->audit[end-1].after);
            lab_open(t,(LabNodeSpec){.id="call",.idx=(unsigned)i,.axis=LAB_LAY_COLUMN,.padx=8,.pady=3,.gap=1});lab_leaf(t,(LabNodeSpec){.text=line,.ts={.size=lab_design()->t_body,.role=v->failed?LAB_ROLE_WARNING:LAB_ROLE_TEXT,.overflow=LAB_TEXT_WRAP,.max_lines=2}});
            lab_leaf(t,(LabNodeSpec){.text=detail,.ts={.size=lab_design()->t_caption,.role=LAB_ROLE_MUTED,.overflow=LAB_TEXT_WRAP,.max_lines=2}});lab_close(t);i=end;shown++;}}
    /* what it measured */
    lab_kit_section_title(t,"EVIDENCE IT GATHERED");
    if(!s->run_count&&!s->structural_count&&!s->verification_count)caption(t,"No numerical evidence yet. Run a study before making numerical claims.",LAB_ROLE_MUTED);
    for(size_t i=0;i<s->run_count&&i<3;i++){snprintf(line,sizeof line,"Run %zu · %.90s · warnings %u",i+1,s->run_result[i].code?s->run_result[i].message:lab_experiment_complete(s->runs[i])?"complete":"running",lab_simulation_coupling(lab_experiment_simulation(s->runs[i]))?lab_simulation_coupling(lab_experiment_simulation(s->runs[i]))->warnings:0);caption(t,line,LAB_ROLE_TEXT);
        for(size_t ch=0;ch<lab_experiment_channels(s->runs[i]);ch++){const LabMeasurementChannel *channel=lab_experiment_channel(s->runs[i],ch);if(channel->kind==111&&lab_device(lab_simulation_definition(lab_experiment_simulation(s->runs[i])),channel->source)&&lab_device(lab_simulation_definition(lab_experiment_simulation(s->runs[i])),channel->source)->type==LAB_E_MOTOR&&lab_experiment_complete(s->runs[i])){LabChannelStatistics stats;if(!lab_experiment_statistics(s->runs[i],ch,&stats).code){char peak[48];lab_format_quantity(peak,sizeof peak,stats.peak,"A");snprintf(line,sizeof line,"Motor peak %s",peak);caption(t,line,LAB_ROLE_MUTED);}break;}}}
    if(s->structural_count){char first[64],last[64];lab_format_quantity(first,sizeof first,s->structural_runs[0]->diagnostics.maximum_displacement,"m");lab_format_quantity(last,sizeof last,s->structural_runs[s->structural_count-1]->diagnostics.maximum_displacement,"m");snprintf(line,sizeof line,"Largest displacement %s → %s",first,last);caption(t,line,LAB_ROLE_TEXT);}
    if(s->verification_count){snprintf(line,sizeof line,"Convergence study · criterion of the study: %s",s->verification_runs[s->verification_count-1]->evidence.criterion_met?"yes":"no");caption(t,line,LAB_ROLE_MUTED);}
    if(s->run_count){lab_open(t,(LabNodeSpec){.id="runs-row",.axis=LAB_LAY_ROW,.gap=8});lab_kit_button(t,"open-runs",0,"Open its completed runs",LAB_ICON_NONE,LAB_BUTTON_SECONDARY,LAB_KIT_COMPACT,LAB_FIT);lab_close(t);}
    if(s->final[0]){lab_kit_section_title(t,"REPORTED BY THE AGENT");lab_leaf(t,(LabNodeSpec){.id="final",.text=s->final,.ts={.size=lab_design()->t_caption,.role=LAB_ROLE_TEXT,.overflow=LAB_TEXT_WRAP}});caption(t,"Written by the agent: " LAB_PRODUCT_NAME " has not checked it. The verdicts are the core's.",LAB_ROLE_MUTED);}
    if(session_open(s)){lab_open(t,(LabNodeSpec){.id="stop-row",.axis=LAB_LAY_ROW,.gap=8});lab_kit_button(t,"stop",0,"Stop this session",LAB_ICON_CLOSE,LAB_BUTTON_SECONDARY,0,LAB_FIT);lab_close(t);}
}
