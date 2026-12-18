#include "lab/platform.h"
#include "readable_ui.h"
#include <ctype.h>
#include <inttypes.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>

/* The Assistant chapter (UI-3, wireframe A5 of the concept the owner chose): the tasks in a column, "What you asked" as a sentence, the proposal as one card with the decision, "What it tried" below it. The
   column also holds what the agents that work through the Engineering API are doing (assistant_agents.c). Declared with the layout engine like Study and Result, and held to the same rules: every verdict,
   number, summary and reason is the core's, drawn as it came (R1, R5, R7); an attempt that is undetermined never looks like a success (R8); a no-solution state says what the core says, with its precision (R9);
   the identity of an agent is "declared, not verified" (R10). Nothing here decides: the buttons call the functions of assistant_tasks.c, which call the core. */
static LabSize px(float v){return LAB_PX(v);}
static void caption(LabTree *t,const char *text,LabRole role){lab_leaf(t,(LabNodeSpec){.text=text,.ts={.size=lab_design()->t_caption,.role=role,.overflow=LAB_TEXT_WRAP}});}
static void body(LabTree *t,const char *text,LabRole role){lab_leaf(t,(LabNodeSpec){.text=text,.ts={.size=lab_design()->t_body,.role=role,.overflow=LAB_TEXT_WRAP}});}
static void section(LabTree *t,const char *text){lab_kit_section_title(t,text);}
static unsigned bars_of(LabConfidence c){return c==LAB_CONFIDENCE_VERIFIED?3:c==LAB_CONFIDENCE_CONVERGED?2:c==LAB_CONFIDENCE_INDICATIVE?1:0;}
static void button_row(LabTree *t,const char *id){lab_open(t,(LabNodeSpec){.id=id,.axis=LAB_LAY_ROW,.gap=8,.cross=LAB_CROSS_CENTER});}
static void format_time(time_t when,char *out,size_t cap){struct tm tm;localtime_r(&when,&tm);time_t now=time(NULL);struct tm today;localtime_r(&now,&today);
    if(tm.tm_yday==today.tm_yday&&tm.tm_year==today.tm_year)strftime(out,cap,"today %H:%M",&tm);else strftime(out,cap,"%d %b %H:%M",&tm);}

/* a label and a value that wraps (a name, an identity): never an ellipsis in the middle of who did it */
static void fact(LabTree *t,const char *id,const char *label,const char *value,LabRole role){
    lab_open(t,(LabNodeSpec){.id=id,.axis=LAB_LAY_ROW,.gap=12,.cross=LAB_CROSS_START});
    lab_leaf(t,(LabNodeSpec){.id="label",.text=label,.w=px(150),.ts={.size=lab_design()->t_body,.role=LAB_ROLE_MUTED,.min_chars=6}});
    lab_leaf(t,(LabNodeSpec){.id="value",.text=value,.w=LAB_GROW(1),.ts={.size=lab_design()->t_body,.weight=LAB_WEIGHT_MEDIUM,.role=role,.overflow=LAB_TEXT_WRAP}});lab_close(t);
}
/* ---------- what was asked, read back ---------- */
void as_sentence_readonly(LabApp *a,const LabTask *t){
    LabTree *tree=a->tree;const LabProject *p=lab_project(a->editor);char line[900],names[160],lo[40],hi[40],step[40],cnt[24];size_t n=0;
    as_variable_names(p,&t->variable[0],names,sizeof names);
    snprintf(line,sizeof line,"Make %s %s",names,as_sense_text(t));if(t->variable_count>1)n=strlen(line),snprintf(line+n,sizeof line-n," (and %u more variable%s)",t->variable_count-1,t->variable_count==2?"":"s");
    body(tree,line,LAB_ROLE_TEXT);
    n=(size_t)snprintf(line,sizeof line,"so that ");for(unsigned i=0;i<t->requirement_count&&n+4<sizeof line;i++){const LabRequirement *r=lab_requirement(p,t->requirement[i]);n+=(size_t)snprintf(line+n,sizeof line-n,"%s%s",i?"; ":"",r?r->name:"(requirement no longer exists)");}
    n+=(size_t)snprintf(line+n,sizeof line-n," stay met.");body(tree,line,LAB_ROLE_TEXT);
    as_value_text(lo,sizeof lo,p,&t->variable[0],t->variable[0].lo);as_value_text(hi,sizeof hi,p,&t->variable[0],t->variable[0].hi);as_value_text(step,sizeof step,p,&t->variable[0],t->variable[0].step);
    snprintf(line,sizeof line,"Between %s and %s in steps of %s. A %s value is safer: your statement.",lo,hi,step,t->variable[0].safer==LAB_TASK_SAFER_UP?"larger":"smaller");caption(tree,line,LAB_ROLE_MUTED);
    lab_ui_count(cnt,sizeof cnt,t->max_evaluations);if(t->max_seconds>0){char sec[40];lab_ui_number(sec,sizeof sec,LAB_FQ_TIME,t->max_seconds,-1);snprintf(line,sizeof line,"At most %s points and %s.",cnt,sec);}else snprintf(line,sizeof line,"At most %s points, no time limit.",cnt);
    caption(tree,line,LAB_ROLE_MUTED);
}

/* ---------- one requirement of one attempt: the verdict, the numbers, the trust and the core's sentence ---------- */
typedef struct { unsigned verified,not_verified;bool set; } ScopeMemo;
static void scope_lines(LabTree *t,unsigned verified,unsigned not_verified,bool open){
    char line[900];size_t n;
    n=(size_t)snprintf(line,sizeof line,"Verified: ");unsigned c=0;for(unsigned k=0;k<LAB_SCOPE_COUNT;k++){if(verified&(1u<<k)){n+=(size_t)snprintf(line+n,sizeof line-n,"%s%s",c?" · ":"",lab_scope_text((LabScopeCode)k));c++;}}if(!c)snprintf(line+n,sizeof line-n,"nothing");
    lab_leaf(t,(LabNodeSpec){.id="scope-verified",.text=line,.ts={.size=lab_design()->t_caption,.role=LAB_ROLE_TEXT,.overflow=LAB_TEXT_WRAP,.max_lines=open?0u:2u}});
    n=(size_t)snprintf(line,sizeof line,"Not verified: ");c=0;for(unsigned k=0;k<LAB_SCOPE_COUNT;k++){if(not_verified&(1u<<k)){n+=(size_t)snprintf(line+n,sizeof line-n,"%s%s",c?" · ":"",lab_scope_text((LabScopeCode)k));c++;}}if(!c)snprintf(line+n,sizeof line-n,"nothing");
    lab_leaf(t,(LabNodeSpec){.id="scope-not-verified",.text=line,.ts={.size=lab_design()->t_caption,.role=LAB_ROLE_TEXT,.overflow=LAB_TEXT_WRAP,.max_lines=open?0u:2u}});
}
/* R2: the scope stands next to every verdict. Two verdicts of one scope (the two tip-load cases of one buckling question) say it once and "as above" for the second: the words are never dropped. */
static void result_row(LabApp *a,unsigned idx,const LabTaskResult *x,const LabTaskResult *before,bool scope_open,ScopeMemo *memo){
    LabTree *t=a->tree;const LabProject *p=lab_project(a->editor);const LabRequirement *r=lab_requirement(p,x->requirement);LabFormatKind kind=lab_requirement_format_kind(x->quantity);
    char value[64]="",from[64],limit[64]="",line[300],m[48],shown[140]="";
    if(x->has_value){lab_ui_number_against(value,sizeof value,kind,x->value,x->has_band?x->band:-1,x->limit!=0?x->limit:NAN);if(x->limit!=0)lab_ui_number(limit,sizeof limit,kind,x->limit,-1);
        if(before&&before->has_value){lab_ui_number(from,sizeof from,kind,before->value,before->has_band?before->band:-1);snprintf(shown,sizeof shown,"%s → %s",from,value);}else snprintf(shown,sizeof shown,"%s",value);}
    lab_open(t,(LabNodeSpec){.id="result",.idx=idx,.axis=LAB_LAY_COLUMN,.gap=3,.pady=6});
    lab_open(t,(LabNodeSpec){.id="head",.axis=LAB_LAY_ROW,.gap=10,.cross=LAB_CROSS_START});
    lab_kit_verdict(t,"verdict",idx,lab_look_of((LabVerdict)x->verdict),lab_verdict_name((LabVerdict)x->verdict));
    lab_leaf(t,(LabNodeSpec){.text=r?r->name:"(requirement no longer exists)",.w=LAB_GROW(1),.ts={.size=lab_design()->t_body,.weight=LAB_WEIGHT_MEDIUM,.role=LAB_ROLE_TEXT,.overflow=LAB_TEXT_WRAP,.max_lines=2}});
    if(shown[0])lab_leaf(t,(LabNodeSpec){.id="shown",.text=shown,.w=((LabSize){LAB_SZ_FIT,0,0,170}),.ts={.size=lab_design()->t_body,.weight=LAB_WEIGHT_MEDIUM,.role=LAB_ROLE_TEXT,.align=LAB_TEXT_RIGHT,.min_chars=4}});
    lab_close(t);
    line[0]=0;if(limit[0])snprintf(line,sizeof line,"limit %s %s",x->sense==LAB_REQ_AT_MOST?"at most":"at least",limit);
    if(x->margin_ok){lab_ui_number_against(m,sizeof m,x->margin_difference?kind:LAB_FQ_FACTOR,x->margin,-1,x->margin_difference?0:1);size_t n=strlen(line);snprintf(line+n,sizeof line-n,"%smargin %s",n?" · ":"",m);}
    if(line[0])caption(t,line,LAB_ROLE_MUTED);
    lab_open(t,(LabNodeSpec){.id="trust",.axis=LAB_LAY_ROW,.gap=10,.cross=LAB_CROSS_START});
    lab_kit_confidence(t,"confidence",idx,bars_of((LabConfidence)x->confidence),lab_confidence_name((LabConfidence)x->confidence));
    lab_leaf(t,(LabNodeSpec){.id="why",.text=x->why_text,.w=LAB_GROW(1),.ts={.size=lab_design()->t_caption,.role=LAB_ROLE_TEXT,.overflow=LAB_TEXT_WRAP}});
    lab_close(t);
    if(memo&&memo->set&&memo->verified==x->verified_scope&&memo->not_verified==x->not_verified_scope&&x->verdict==LAB_VERDICT_MEETS)caption(t,"Scope: the same as above.",LAB_ROLE_MUTED);
    else{scope_lines(t,x->verified_scope,x->not_verified_scope,scope_open||x->verdict!=LAB_VERDICT_MEETS);if(memo){memo->verified=x->verified_scope;memo->not_verified=x->not_verified_scope;memo->set=true;}}
    lab_close(t);
}

/* ---------- what it tried ---------- */
static void values_text(LabApp *a,const LabTask *t,const LabTaskAttempt *x,char *out,size_t cap){
    const LabProject *p=lab_project(a->editor);size_t n=0;out[0]=0;
    for(unsigned i=0;i<t->variable_count&&n+1<cap;i++){char v[48];as_value_text(v,sizeof v,p,&t->variable[i],x->value[i]);n+=(size_t)snprintf(out+n,cap-n,"%s%s",i?" / ":"",v);}
}
static void attempts_list(LabApp *a,const LabTask *t,const LabTaskRun *run){
    LabTree *tree=a->tree;struct LabAssistantUi *u=AS(a);unsigned count=run->attempts;if(!count)return;
    unsigned first=(!u->tried_all&&count>10)?count-10:0;char head[96],cnt[24],tot[24];
    lab_ui_count(cnt,sizeof cnt,count-first);lab_ui_count(tot,sizeof tot,count);
    if(first)snprintf(head,sizeof head,"WHAT IT TRIED · THE LATEST %s OF %s",cnt,tot);else snprintf(head,sizeof head,"WHAT IT TRIED · %s",tot);
    section(tree,head);
    lab_open(tree,(LabNodeSpec){.id="tried",.axis=LAB_LAY_COLUMN,.gap=4});
    for(unsigned i=first;i<count;i++){
        const LabTaskAttempt *x=lab_task_attempt(a->editor,t->id,i);if(!x){continue;}bool open=u->expanded==i+1;
        char value[120];values_text(a,t,x,value,sizeof value);
        lab_open(tree,(LabNodeSpec){.id="attempt",.idx=i,.axis=LAB_LAY_COLUMN,.padx=10,.pady=6,.gap=6,.paint=LAB_PAINT_ROW,.flags=LAB_NODE_INTERACTIVE|(open?LAB_NODE_SELECTED:0),.label=value});
        lab_open(tree,(LabNodeSpec){.id="line",.axis=LAB_LAY_ROW,.gap=10,.cross=LAB_CROSS_START});
        lab_kit_verdict(tree,"look",i,as_attempt_look(x),NULL);
        char who[200];if(x->baseline)snprintf(who,sizeof who,"Current design %s",value);else snprintf(who,sizeof who,"%s",value);
        lab_leaf(tree,(LabNodeSpec){.id="value",.text=who,.w=((LabSize){LAB_SZ_FIT,0,0,220}),.ts={.size=lab_design()->t_body,.weight=LAB_WEIGHT_MEDIUM,.role=LAB_ROLE_TEXT,.min_chars=6}});
        lab_leaf(tree,(LabNodeSpec){.id="reason",.text=x->reason,.w=LAB_GROW(1),.ts={.size=lab_design()->t_caption,.role=LAB_ROLE_MUTED,.overflow=LAB_TEXT_WRAP,.max_lines=open?0u:2u}});
        if(run->has_proposal&&run->proposal_attempt==i)lab_kit_pill(tree,"proposed",i,"Proposed",LAB_PILL_INFO);
        lab_leaf(tree,(LabNodeSpec){.icon=open?LAB_ICON_DOWN:LAB_ICON_CHEVRON,.icon_size=12,.ts={.role=LAB_ROLE_MUTED}});
        lab_close(tree);
        if(open){{ScopeMemo memo={0};for(unsigned k=0;k<x->count;k++)result_row(a,k,&x->result[k],NULL,false,&memo);}
            if(x->mass_known){char m[48],line[120];lab_ui_number(m,sizeof m,LAB_FQ_MASS,x->mass,-1);snprintf(line,sizeof line,"Mass %s",m);caption(tree,line,LAB_ROLE_MUTED);}}
        lab_close(tree);
    }
    lab_close(tree);
    if(count>10){button_row(tree,"tried-actions");lab_kit_button(tree,"tried-all",0,first?"Show all attempts":"Show the latest ten",LAB_ICON_NONE,LAB_BUTTON_TERTIARY,LAB_KIT_COMPACT,LAB_FIT);lab_close(tree);}
}

/* ---------- the proposal ---------- */
static void mass_line(LabApp *a,const LabTaskRun *run,const LabTaskAttempt *prop){
    if(!run->base_mass_known||!prop||!prop->mass_known){return;}char from[48],to[48],diff[48],line[200];
    lab_ui_number(from,sizeof from,LAB_FQ_MASS,run->base_mass,-1);lab_ui_number(to,sizeof to,LAB_FQ_MASS,prop->mass,-1);lab_ui_number(diff,sizeof diff,LAB_FQ_MASS,fabs(prop->mass-run->base_mass),-1);
    snprintf(line,sizeof line,"Mass %s → %s · %s %s the current design",from,to,diff,prop->mass>=run->base_mass?"above":"below");caption(a->tree,line,LAB_ROLE_TEXT);
}
static void summary_text(LabApp *a,const LabTaskRun *run,bool fold){
    struct LabAssistantUi *u=AS(a);fold=fold&&!u->summary_open;
    if(run->summary[0]){   /* the core's summary, as it came: three lines of a proposal until the person opens it (its scope, how the search ended, the assumption); never reworded, and never folded where nothing is proposed (R9) */
        lab_leaf(a->tree,(LabNodeSpec){.id="summary",.text=run->summary,.ts={.size=lab_design()->t_caption,.role=LAB_ROLE_TEXT,.overflow=LAB_TEXT_WRAP,.max_lines=fold?3u:0u}});
        if(fold&&strlen(run->summary)>260){button_row(a->tree,"summary-actions");lab_kit_button(a->tree,"summary-toggle",0,"Read the whole summary",LAB_ICON_NONE,LAB_BUTTON_TERTIARY,LAB_KIT_COMPACT,LAB_FIT);lab_close(a->tree);}}
    if(run->note[0])lab_leaf(a->tree,(LabNodeSpec){.id="note",.text=run->note,.ts={.size=lab_design()->t_caption,.role=LAB_ROLE_MUTED,.overflow=LAB_TEXT_WRAP}});
}
static void results_of(LabApp *a,const LabTask *t,const LabTaskRun *run,bool scope_open){
    const LabTaskAttempt *prop=run->has_proposal?lab_task_attempt(a->editor,t->id,run->proposal_attempt):NULL;
    const LabTaskAttempt *base=run->attempts?lab_task_attempt(a->editor,t->id,0):NULL;if(base&&!base->baseline)base=NULL;
    if(!prop)return;
    ScopeMemo memo={0};for(unsigned i=0;i<prop->count;i++)result_row(a,i,&prop->result[i],base&&i<base->count?&base->result[i]:NULL,scope_open,&memo);
}
static void proposal_card(LabApp *a,const LabAssistantRow *row,const LabTask *t,const LabTaskRun *run){
    LabTree *tree=a->tree;struct LabAssistantUi *u=AS(a);char line[320],reason[200];
    bool stale=row->stale;bool variant=run->has_proposal&&lab_variant(lab_project(a->editor),run->proposal_variant);
    lab_open(tree,(LabNodeSpec){.id="proposal",.axis=LAB_LAY_COLUMN,.w=LAB_FILL,.pad=16,.gap=8,.paint=LAB_PAINT_CARD});
    lab_leaf(tree,(LabNodeSpec){.text="PROPOSAL",.ts=lab_kit_text_style(lab_design()->t_caption,true,LAB_ROLE_ACCENT)});
    if(!run->has_proposal)lab_leaf(tree,(LabNodeSpec){.id="headline",.text="Nothing to change",.ts={.size=lab_design()->t_title,.bold=true,.role=LAB_ROLE_TEXT}});   /* 24C: a proposal that changes nothing has no variant */
    else{as_change_line(a,run,line,sizeof line);lab_leaf(tree,(LabNodeSpec){.id="headline",.text=line,.ts={.size=lab_design()->t_title,.bold=true,.role=LAB_ROLE_TEXT,.overflow=LAB_TEXT_WRAP}});}
    if(stale){lab_task_run_stale(a->editor,run,reason,sizeof reason);lab_kit_banner(tree,"stale",LAB_BANNER_WARNING,"This run is out of date",reason);}
    results_of(a,t,run,u->scope_open);
    const LabTaskAttempt *prop=run->has_proposal?lab_task_attempt(a->editor,t->id,run->proposal_attempt):NULL;mass_line(a,run,prop);
    if(prop){lab_open(tree,(LabNodeSpec){.id="scope-toggle",.axis=LAB_LAY_ROW,.h=px(30),.gap=6,.cross=LAB_CROSS_CENTER,.paint=LAB_PAINT_ROW,.flags=LAB_NODE_INTERACTIVE,.label="Scope"});
        lab_leaf(tree,(LabNodeSpec){.icon=u->scope_open?LAB_ICON_DOWN:LAB_ICON_CHEVRON,.icon_size=12,.ts={.role=LAB_ROLE_MUTED}});lab_leaf(tree,(LabNodeSpec){.text="Scope",.ts={.size=lab_design()->t_body,.weight=LAB_WEIGHT_MEDIUM,.role=LAB_ROLE_TEXT}});
        lab_leaf(tree,(LabNodeSpec){.text=u->scope_open?"fold":"show every item",.w=LAB_GROW(1),.ts={.size=lab_design()->t_caption,.role=LAB_ROLE_MUTED,.align=LAB_TEXT_RIGHT,.min_chars=4}});lab_close(tree);}
    button_row(tree,"decision");lab_kit_spacer(tree,1);
    lab_kit_button(tree,"reject",0,"Reject",LAB_ICON_NONE,LAB_BUTTON_SECONDARY,0,LAB_FIT);
    lab_kit_button(tree,"compare",0,"Compare",LAB_ICON_NONE,LAB_BUTTON_SECONDARY,variant?0:LAB_NODE_DISABLED,LAB_FIT);
    lab_kit_button(tree,"accept",0,"Accept",LAB_ICON_NONE,LAB_BUTTON_PRIMARY,stale?LAB_NODE_DISABLED:0,LAB_FIT);
    lab_close(tree);
    summary_text(a,run,true);
    lab_close(tree);
}

/* ---------- running ---------- */
static void running_card(LabApp *a,const LabAssistantRow *row,const LabTask *t,const LabTaskRun *run){
    LabTree *tree=a->tree;struct LabAssistantUi *u=AS(a);const LabProject *p=lab_project(a->editor);char line[300],a1[24],b1[24],sec[40];bool here=row->here;
    lab_open(tree,(LabNodeSpec){.id="working",.axis=LAB_LAY_COLUMN,.w=LAB_FILL,.pad=16,.gap=8,.paint=LAB_PAINT_CARD});
    lab_open(tree,(LabNodeSpec){.id="head",.axis=LAB_LAY_ROW,.gap=8,.cross=LAB_CROSS_CENTER});lab_kit_state_glyph(tree,"running",0,LAB_STATE_RUNNING);
    lab_leaf(tree,(LabNodeSpec){.text=here?"Working on this Mac":"An external agent is working",.ts={.size=lab_design()->t_title,.bold=true,.role=LAB_ROLE_TEXT,.min_chars=8}});lab_close(tree);
    lab_ui_count(a1,sizeof a1,run->attempts);lab_ui_count(b1,sizeof b1,t->max_evaluations);lab_ui_number(sec,sizeof sec,LAB_FQ_TIME,here?u->progress.seconds:run->seconds,-1);
    snprintf(line,sizeof line,"%s attempt%s so far · at most %s points · %s",a1,run->attempts==1?"":"s",b1,sec);body(tree,line,LAB_ROLE_TEXT);
    if(here&&u->progress.evaluating){
        if(u->progress.at_baseline)snprintf(line,sizeof line,"Now judging the design as it stands.");
        else{char names[96],v[48];as_variable_names(p,&t->variable[0],names,sizeof names);as_value_text(v,sizeof v,p,&t->variable[0],lab_task_value(&t->variable[0],u->progress.at[0]));snprintf(line,sizeof line,"Now trying %s = %s.",names,v);}
        caption(tree,line,LAB_ROLE_MUTED);}
    lab_open(tree,(LabNodeSpec){.id="budget",.axis=LAB_LAY_ROW,.gap=10,.cross=LAB_CROSS_CENTER});
    lab_kit_progress(tree,"bar",0,t->max_evaluations?(double)run->evaluations/t->max_evaluations:0,LAB_FILL);lab_leaf(tree,(LabNodeSpec){.text="budget used",.ts=lab_kit_caption(LAB_ROLE_MUTED)});lab_close(tree);
    caption(tree,"The search may end well before the budget: the bar is what it may still use, not how far it has got.",LAB_ROLE_MUTED);
    if(!here){char who[200];snprintf(who,sizeof who,"%.80s — declared by the client, not verified",run->client[0]?run->client:"an external agent");caption(tree,who,LAB_ROLE_MUTED);}
    button_row(tree,"actions");lab_kit_button(tree,"cancel",0,here?"Cancel":"Stop it",LAB_ICON_CLOSE,LAB_BUTTON_SECONDARY,0,LAB_FIT);lab_close(tree);
    lab_close(tree);
}

/* ---------- a run that ended without a proposal ---------- */
static void unjudged_rows(LabApp *a,const LabTask *t,const LabTaskRun *run){
    LabTree *tree=a->tree;const LabProject *p=lab_project(a->editor);if(!run->attempts)return;
    const LabTaskAttempt *last=lab_task_attempt(a->editor,t->id,run->attempts-1);if(!last){return;}bool header=false;
    for(unsigned i=0;i<last->count;i++){
        const LabTaskResult *x=&last->result[i];if(x->verdict!=LAB_VERDICT_UNDETERMINED&&x->verdict!=LAB_VERDICT_NOT_EVALUATED)continue;
        if(!header){section(tree,"WHAT THE LAST POINT COULD NOT JUDGE");header=true;}
        const LabRequirement *r=lab_requirement(p,x->requirement);LabId question=0;LabQuestion list[64];size_t n=lab_questions(a,list,64);
        for(unsigned k=0;r&&k<r->count&&!question;k++)for(size_t m=0;m<n;m++)if(list[m].study==r->study[k]){question=r->study[k];break;}
        result_row(a,i,x,NULL,true,NULL);
        button_row(tree,"unjudged");lab_kit_button(tree,"see-result",i,"See its answer",LAB_ICON_NONE,LAB_BUTTON_SECONDARY,LAB_KIT_COMPACT|(question?0:LAB_NODE_DISABLED),LAB_FIT);
        lab_kit_button(tree,"open-question",i,"Open its question",LAB_ICON_NONE,LAB_BUTTON_SECONDARY,LAB_KIT_COMPACT|(question?0:LAB_NODE_DISABLED),LAB_FIT);lab_close(tree);
    }
}
static void no_proposal_card(LabApp *a,const LabAssistantRow *row,const LabTask *t,const LabTaskRun *run){
    LabTree *tree=a->tree;LabVerdictLook look=run->state==LAB_TASK_NO_SOLUTION&&run->reason==LAB_TASK_NOT_DETERMINABLE?LAB_LOOK_UNDETERMINED:LAB_LOOK_NONE;
    lab_open(tree,(LabNodeSpec){.id="outcome",.axis=LAB_LAY_COLUMN,.w=LAB_FILL,.pad=16,.gap=8,.paint=LAB_PAINT_CARD});
    lab_open(tree,(LabNodeSpec){.id="head",.axis=LAB_LAY_ROW,.gap=8,.cross=LAB_CROSS_CENTER});as_glyph(tree,"glyph",0,row);
    lab_leaf(tree,(LabNodeSpec){.id="reason",.text=run->state==LAB_TASK_CANCELLED?lab_task_state_name((LabTaskState)run->state):lab_task_reason_name((LabTaskReason)run->reason),.ts={.size=lab_design()->t_title,.bold=true,.role=look==LAB_LOOK_UNDETERMINED?LAB_ROLE_WARNING:LAB_ROLE_TEXT,.min_chars=8}});lab_close(tree);
    summary_text(a,run,false);
    lab_close(tree);
    (void)t;
}
static void widen_range(LabApp *a,const LabTask *t,const LabTaskRun *run){
    LabTask copy=*t;copy.id=0;LabTaskVariable *v=&copy.variable[0];unsigned points=lab_task_points(v);if(!points){points=2;}double extra=(double)(points/2>1?points/2:1)*v->step;
    double lo=v->lo-extra;if(lo<v->step){lo=v->step;}lo=v->lo-ceil((v->lo-lo)/v->step-1e-9)*v->step;v->lo=lo;v->hi+=extra;
    if(run->reason==LAB_TASK_BUDGET_EXHAUSTED&&copy.max_evaluations<LAB_TASK_MAX_EVALUATIONS)copy.max_evaluations=copy.max_evaluations*2>LAB_TASK_MAX_EVALUATIONS?LAB_TASK_MAX_EVALUATIONS:copy.max_evaluations*2;
    if(run->reason==LAB_TASK_TIME_EXHAUSTED&&copy.max_seconds>0)copy.max_seconds*=2;
    lab_assistant_compose_from(a,&copy,false);
}
static void again(LabApp *a,const LabTask *t){
    if(t->variable_count==1){lab_assistant_compose_from(a,t,false);return;}
    /* more than one variable cannot be said in the sentence: a copy of the record, like task.clone, is made and run */
    LabTask copy=*t;copy.id=0;const LabProject *p=lab_project(a->editor);char base[96];snprintf(base,sizeof base,"%.80s (copy)",t->name);snprintf(copy.name,sizeof copy.name,"%s",base);
    for(unsigned n=2;n<30;n++){bool taken=false;for(size_t i=0;i<lab_task_count(p);i++){taken|=!strcmp(lab_task_at(p,i)->name,copy.name);}if(!taken){break;}snprintf(copy.name,sizeof copy.name,"%.76s (copy %u)",t->name,n);}
    LabResult r=lab_task_set(a->editor,&copy);as_say(a,r);if(!r.code){lab_assistant_select_task(a,r.id);if(copy.engine==LAB_TASK_ENGINE_LOCAL)(void)lab_assistant_run(a,r.id);}
}

/* ---------- a task, whole ---------- */
static void decided_card(LabApp *a,const LabAssistantRow *row,const LabTask *t,const LabTaskRun *run){
    LabTree *tree=a->tree;struct LabAssistantUi *u=AS(a);char line[320],when[48]="";bool applied=run->state==LAB_TASK_ACCEPTED;
    lab_open(tree,(LabNodeSpec){.id="decided",.axis=LAB_LAY_COLUMN,.w=LAB_FILL,.pad=16,.gap=8,.paint=LAB_PAINT_CARD});
    lab_open(tree,(LabNodeSpec){.id="head",.axis=LAB_LAY_ROW,.gap=8,.cross=LAB_CROSS_CENTER});as_glyph(tree,"glyph",0,row);
    lab_leaf(tree,(LabNodeSpec){.text=applied?"APPLIED":"REJECTED",.ts=lab_kit_text_style(lab_design()->t_caption,true,LAB_ROLE_ACCENT)});lab_close(tree);
    as_change_line(a,run,line,sizeof line);if(line[0])lab_leaf(tree,(LabNodeSpec){.id="headline",.text=line,.ts={.size=lab_design()->t_title,.bold=true,.role=LAB_ROLE_TEXT,.overflow=LAB_TEXT_WRAP}});
    char engine[200];if(run->engine==LAB_TASK_ENGINE_EXTERNAL)snprintf(engine,sizeof engine,"%.80s — declared by the client, not verified",run->client[0]?run->client:"an external agent");else snprintf(engine,sizeof engine,"%s",as_engine_label(LAB_TASK_ENGINE_LOCAL));
    fact(tree,"by","Proposed by",engine,LAB_ROLE_TEXT);
    LabAssistantEvent ev[AS_EVENTS];size_t n=lab_assistant_events(a,ev,AS_EVENTS);bool found=false;
    for(size_t i=0;i<n;i++)if(ev[i].task==t->id&&(ev[i].kind==LAB_EVENT_TASK_ACCEPTED||ev[i].kind==LAB_EVENT_TASK_REJECTED)){format_time(ev[i].when,when,sizeof when);found=true;break;}
    fact(tree,"when",applied?"Applied":"Rejected",found?when:"in an earlier session: the project does not record the time",LAB_ROLE_TEXT);
    if(applied){bool in=lab_task_proposal_in_baseline(a->editor,run);fact(tree,"now","In the model now",in?"Yes":"No: the change was undone. The task keeps saying it was applied.",in?LAB_ROLE_TEXT:LAB_ROLE_WARNING);}
    else{const LabVariant *v=run->has_proposal?lab_variant(lab_project(a->editor),run->proposal_variant):NULL;
        fact(tree,"kept","The variant",v?"Kept in the project, archived":run->proposal_variant?"Deleted":"There was none",LAB_ROLE_TEXT);
        if(v){button_row(tree,"variant-actions");lab_kit_button(tree,"delete-variant",0,"Delete the variant",LAB_ICON_DELETE,LAB_BUTTON_SECONDARY,LAB_KIT_COMPACT,LAB_FIT);lab_close(tree);}}
    results_of(a,t,run,u->scope_open);
    summary_text(a,run,true);
    lab_close(tree);
}
static void draft_card(LabApp *a,const LabAssistantRow *row,const LabTask *t){
    LabTree *tree=a->tree;bool external=t->engine==LAB_TASK_ENGINE_EXTERNAL;
    lab_open(tree,(LabNodeSpec){.id="draft",.axis=LAB_LAY_COLUMN,.w=LAB_FILL,.pad=16,.gap=8,.paint=LAB_PAINT_CARD});
    lab_open(tree,(LabNodeSpec){.id="head",.axis=LAB_LAY_ROW,.gap=8,.cross=LAB_CROSS_CENTER});as_glyph(tree,"glyph",0,row);
    lab_leaf(tree,(LabNodeSpec){.text=external?"Waiting for an agent to take it over":"Ready to run on this Mac",.ts={.size=lab_design()->t_title,.bold=true,.role=LAB_ROLE_TEXT,.min_chars=8}});lab_close(tree);
    if(external){caption(tree,"An agent you run yourself claims it through the Engineering API (task.claim). It reports its attempts; the core judges each one and writes the summary.",LAB_ROLE_MUTED);as_connect_card(a,tree,false);}
    else caption(tree,"The deterministic engine of the core runs it: no model, no network. It tries points of your grid and judges each one with the verification studies of your requirements.",LAB_ROLE_MUTED);
    button_row(tree,"actions");
    if(!external)lab_kit_button(tree,"run",0,"Run",LAB_ICON_PLAY,LAB_BUTTON_PRIMARY,0,LAB_FIT);
    else lab_kit_button(tree,"run-here",0,"Run it on this Mac instead",LAB_ICON_NONE,LAB_BUTTON_SECONDARY,0,LAB_FIT);
    lab_kit_button(tree,"edit",0,"Edit",LAB_ICON_NONE,LAB_BUTTON_SECONDARY,0,LAB_FIT);lab_close(tree);
    lab_close(tree);
}
static void task_view(LabApp *a){
    LabTree *tree=a->tree;struct LabAssistantUi *u=AS(a);const LabAssistantRow *row=as_row_of(a,u->task);const LabTaskRun *run;const LabTask *t=as_task_of(a,u->task,&run);
    if(!row||!t){lab_leaf(tree,(LabNodeSpec){.text="Select a task, or delegate a new one.",.ts=lab_kit_title()});return;}
    lab_leaf(tree,(LabNodeSpec){.id="title",.text=t->name,.ts={.size=lab_design()->t_title,.bold=true,.role=LAB_ROLE_TEXT,.overflow=LAB_TEXT_WRAP,.max_lines=2}});
    char who[260];if(row->engine==LAB_TASK_ENGINE_EXTERNAL){snprintf(who,sizeof who,"%.80s — declared by the client, not verified",run&&run->client[0]?run->client:"an external agent");
        if(run&&run->session_provider[0]){size_t n=strlen(who);snprintf(who+n,sizeof who-n," · session: %.30s %.60s",run->session_provider,run->session_model);}}
    else snprintf(who,sizeof who,"%s",as_engine_label(LAB_TASK_ENGINE_LOCAL));
    lab_leaf(tree,(LabNodeSpec){.id="who",.text=who,.ts={.size=lab_design()->t_caption,.role=LAB_ROLE_MUTED,.overflow=LAB_TEXT_WRAP}});
    if(u->message[0])lab_kit_banner(tree,"message",LAB_BANNER_WARNING,"Not done",u->message);
    if(u->applied_task==t->id&&u->applied_revision&&u->applied_revision==lab_project_revision(lab_project(a->editor))){
        lab_open(tree,(LabNodeSpec){.id="applied",.axis=LAB_LAY_ROW,.w=LAB_FILL,.padx=14,.pady=10,.gap=12,.cross=LAB_CROSS_CENTER,.paint=LAB_PAINT_BANNER_INFO});
        lab_leaf(tree,(LabNodeSpec){.text="Applied to the model. The former baseline is kept as a variant. Undo returns to the way it was.",.w=LAB_GROW(1),.ts={.size=lab_design()->t_body,.role=LAB_ROLE_TEXT,.overflow=LAB_TEXT_WRAP}});
        lab_kit_button(tree,"undo-applied",0,"Undo",LAB_ICON_UNDO,LAB_BUTTON_SECONDARY,0,LAB_FIT);lab_close(tree);}
    switch(row->phase){
    case LAB_TASK_DRAFT:draft_card(a,row,t);break;
    case LAB_TASK_RUNNING:if(run){running_card(a,row,t,run);}break;
    case LAB_TASK_PROPOSAL_READY:if(run){proposal_card(a,row,t,run);}break;
    case LAB_TASK_ACCEPTED:case LAB_TASK_REJECTED:if(run){decided_card(a,row,t,run);}break;
    default:if(run){no_proposal_card(a,row,t,run);unjudged_rows(a,t,run);
        section(tree,"WHAT YOU CAN DO");button_row(tree,"next");
        lab_kit_button(tree,"widen",0,"Widen the range",LAB_ICON_NONE,LAB_BUTTON_SECONDARY,t->variable_count==1?0:LAB_NODE_DISABLED,LAB_FIT);
        lab_kit_button(tree,"again",0,"Run again as a copy",LAB_ICON_RESET,LAB_BUTTON_SECONDARY,0,LAB_FIT);lab_close(tree);}break;
    }
    section(tree,"WHAT YOU ASKED");
    lab_open(tree,(LabNodeSpec){.id="asked",.axis=LAB_LAY_COLUMN,.w=LAB_FILL,.pad=14,.gap=4,.paint=LAB_PAINT_CARD});as_sentence_readonly(a,t);lab_close(tree);
    if(run)attempts_list(a,t,run);
    button_row(tree,"footer");
    if(row->phase!=LAB_TASK_RUNNING&&row->phase!=LAB_TASK_DRAFT&&run)lab_kit_button(tree,"again-footer",0,"Run again as a copy",LAB_ICON_RESET,LAB_BUTTON_TERTIARY,0,LAB_FIT);
    if(row->phase!=LAB_TASK_RUNNING)lab_kit_button(tree,"delete",0,"Delete this task",LAB_ICON_DELETE,LAB_BUTTON_TERTIARY,0,LAB_FIT);
    lab_close(tree);
}

/* ---------- the column ---------- */
static void task_card(LabApp *a,unsigned idx,const LabAssistantRow *r,bool selected){
    LabTree *t=a->tree;char tip[200];snprintf(tip,sizeof tip,"%s · %s",r->name,r->word);
    lab_open(t,(LabNodeSpec){.id="task",.idx=idx,.axis=LAB_LAY_COLUMN,.w=LAB_FILL,.pad=12,.gap=4,.paint=LAB_PAINT_CARD,.flags=LAB_NODE_INTERACTIVE|(selected?LAB_NODE_SELECTED:0),.label=r->name,.tooltip=tip});
    lab_open(t,(LabNodeSpec){.id="top",.axis=LAB_LAY_ROW,.gap=8,.cross=LAB_CROSS_START});
    lab_leaf(t,(LabNodeSpec){.id="name",.text=r->name,.w=LAB_GROW(1),.ts={.size=lab_design()->t_body,.weight=LAB_WEIGHT_MEDIUM,.role=selected?LAB_ROLE_ACCENT:LAB_ROLE_TEXT,.overflow=LAB_TEXT_WRAP,.max_lines=2}});
    lab_close(t);
    lab_open(t,(LabNodeSpec){.id="state",.axis=LAB_LAY_ROW,.gap=6,.cross=LAB_CROSS_CENTER});as_glyph(t,"glyph",idx,r);
    lab_leaf(t,(LabNodeSpec){.id="word",.text=r->word,.ts={.size=lab_design()->t_caption,.weight=LAB_WEIGHT_MEDIUM,.role=r->phase==LAB_TASK_PROPOSAL_READY&&!r->stale?LAB_ROLE_ACCENT:(r->phase==LAB_TASK_NO_SOLUTION||r->stale)?LAB_ROLE_WARNING:LAB_ROLE_TEXT,.min_chars=6}});lab_close(t);
    lab_leaf(t,(LabNodeSpec){.id="meta",.text=r->meta,.ts={.size=lab_design()->t_caption,.role=LAB_ROLE_MUTED,.min_chars=6}});
    lab_close(t);
}
static void column_content(LabApp *a,bool spacer){
    LabTree *t=a->tree;struct LabAssistantUi *u=AS(a);
    section(t,"TASKS");
    for(size_t i=0;i<u->row_count;i++)task_card(a,(unsigned)i,&u->rows[i],u->view==LAB_ASSISTANT_TASK&&u->rows[i].id==u->task);
    lab_kit_chip(t,"new-task",0,"+ New task",LAB_NODE_DASHED|(u->view==LAB_ASSISTANT_COMPOSE?LAB_NODE_SELECTED:0),false);
    as_agents_column(a);
    LabAssistantEvent ev[AS_EVENTS];size_t n=lab_assistant_events(a,ev,AS_EVENTS);
    if(n){section(t,"HISTORY");
        for(size_t i=0;i<n&&i<5;i++){char when[48],line[260];format_time(ev[i].when,when,sizeof when);
            const char *kind=ev[i].kind==LAB_EVENT_TASK_ACCEPTED?"Applied":ev[i].kind==LAB_EVENT_TASK_REJECTED?"Rejected":ev[i].kind==LAB_EVENT_TASK_CANCELLED?"Cancelled":ev[i].kind==LAB_EVENT_SESSION_APPLIED?"Applied":"Rejected";
            snprintf(line,sizeof line,"%s · %s",kind,ev[i].name);
            lab_open(t,(LabNodeSpec){.id="event",.idx=(unsigned)i,.axis=LAB_LAY_COLUMN,.padx=8,.pady=4,.gap=1,.paint=LAB_PAINT_ROW,.flags=LAB_NODE_INTERACTIVE,.label=line});
            lab_leaf(t,(LabNodeSpec){.text=line,.ts={.size=lab_design()->t_caption,.weight=LAB_WEIGHT_MEDIUM,.role=LAB_ROLE_TEXT,.overflow=LAB_TEXT_WRAP,.max_lines=2}});
            lab_leaf(t,(LabNodeSpec){.text=when,.ts=lab_kit_caption(LAB_ROLE_MUTED)});lab_close(t);}}
    if(spacer)lab_kit_spacer(t,1);
    section(t,"RUNS ON");
    lab_kit_chip(t,"pick-engine",0,u->compose.engine==LAB_TASK_ENGINE_EXTERNAL?"An external agent":"This Mac · no AI",0,true);
    caption(t,u->compose.engine==LAB_TASK_ENGINE_EXTERNAL?"For the next task: an agent you connect takes it over through the Engineering API.":"For the next task: the deterministic engine of the core, on this Mac. No model, no network.",LAB_ROLE_MUTED);
    lab_kit_button(t,"assistant-settings",0,"Assistant settings",LAB_ICON_SETTINGS,LAB_BUTTON_TERTIARY,LAB_KIT_COMPACT,LAB_FILL);
}
static void column(LabApp *a,float width){
    LabTree *t=a->tree;
    lab_open(t,(LabNodeSpec){.id="column",.axis=LAB_LAY_COLUMN,.w=px(width),.pad=12,.gap=8,.paint=LAB_PAINT_SURFACE,.flags=LAB_NODE_SCROLL_Y});
    column_content(a,true);
    lab_close(t);
}
static LabAssistantView shown_view(LabApp *a){
    struct LabAssistantUi *u=AS(a);LabAssistantView view=u->view;
    if(view==LAB_ASSISTANT_NONE&&!u->row_count&&!lab_agent_session_count(lab_app_agent_host(a)))view=LAB_ASSISTANT_COMPOSE;
    return view;
}
static void main_content(LabApp *a,float width){
    LabTree *t=a->tree;LabAssistantView view=shown_view(a);
    if(view==LAB_ASSISTANT_COMPOSE)as_compose_declare(a,width,false);
    else if(view==LAB_ASSISTANT_TASK)task_view(a);
    else if(view==LAB_ASSISTANT_SESSION)as_agents_detail(a);
    else{lab_leaf(t,(LabNodeSpec){.text="Delegate a task, or review what an agent did",.ts=lab_kit_title()});caption(t,"Pick a task, or press \"+ New task\".",LAB_ROLE_MUTED);}
}

/* ---------- declaration ---------- */
void lab_assistant_declare(LabApp *a,LabRect window,LabRect reserved){
    LabTree *t=a->tree;(void)reserved;
    float col=fmaxf(248,fminf(300,window.w*.22f));
    a->viewport=(LabRect){0,0,0,0};
    lab_open(t,(LabNodeSpec){.id="body",.axis=LAB_LAY_ROW,.h=LAB_GROW(1)});
    column(a,col);
    lab_leaf(t,(LabNodeSpec){.id="rule",.w=px(1),.paint=LAB_PAINT_HAIRLINE,.flags=LAB_NODE_DECORATION});
    lab_open(t,(LabNodeSpec){.id="main",.axis=LAB_LAY_COLUMN,.w=LAB_GROW(1),.pad=24,.gap=14,.flags=LAB_NODE_SCROLL_Y});
    main_content(a,window.w-col-48);
    lab_close(t);lab_close(t);
}
enum { PM_COMPARE,PM_EDIT,PM_AGAIN,PM_DELETE_VARIANT,PM_DELETE,PM_STOP,PM_RUNS,PM_CHAPTER };   /* ⋯ of the assistant tab */
/* ---------- ui6: the assistant tab of the two-pane screen (the owner's review: as simple as the model and notes tabs) ----------
   A list of one-line rows (the tasks, then the agents, each with its state word), and one task, session or new task at a time: its title, its state, one card with what decides
   (the change, the verdicts in one line each, Reject and Accept) and Details for the rest. The rarer actions are under ⋯, and "In the Assistant chapter" shows everything at once.
   No paragraph is written here: what a state means is the tooltip of its row; every verdict, value and reason is still the core's (the functions of the chapter draw them in Details). */
static void p_section(LabTree *t,unsigned idx,const char *text){
    const LabSimpleStyle *k=lab_simple_style();lab_leaf(t,(LabNodeSpec){.id="p-section",.idx=idx,.text=text,.pad_t=6,.ts={.size=fmaxf(11,lab_design()->t_caption-1),.weight=LAB_WEIGHT_MEDIUM,.color=k->muted,.min_chars=4}});
}
static LabColor p_hover(void){const LabSimpleStyle *k=lab_simple_style();return lab_simple_mix(k->pane,k->info,lab_design()->dark?.14f:.06f);}
/* A row of the list: the glyph of its state, its name in one line, its state word, a chevron. */
static void p_row_begin(LabTree *t,const char *id,unsigned idx,const char *label,const char *tooltip){
    lab_open(t,(LabNodeSpec){.id=id,.idx=idx,.axis=LAB_LAY_ROW,.w=LAB_FILL,.h=px(34),.padx=8,.gap=10,.cross=LAB_CROSS_CENTER,.fill_hover=p_hover(),.radius=6,.flags=LAB_NODE_INTERACTIVE,.label=label,.tooltip=tooltip});
}
static void p_row_end(LabTree *t,const char *name,const char *word,LabColor word_color){
    const LabSimpleStyle *k=lab_simple_style();const LabDesign *d=lab_design();
    lab_leaf(t,(LabNodeSpec){.id="name",.text=name,.w=LAB_GROW(1),.ts={.size=d->t_body,.weight=LAB_WEIGHT_MEDIUM,.color=k->hint_strong,.min_chars=6}});
    if(word&&*word)lab_leaf(t,(LabNodeSpec){.id="word",.text=word,.w=LAB_FIT_MAX(160),.ts={.size=d->t_caption,.color=word_color,.align=LAB_TEXT_RIGHT,.min_chars=5}});
    lab_leaf(t,(LabNodeSpec){.icon=LAB_ICON_CHEVRON,.icon_size=10,.ts={.color=k->muted}});
    lab_close(t);
}
/* "+ New task", "+ Connect an agent", "Assistant settings": a quiet action row */
static void p_action(LabTree *t,const char *id,const char *label,LabIcon icon,const char *tooltip){
    const LabSimpleStyle *k=lab_simple_style();const LabDesign *d=lab_design();
    lab_open(t,(LabNodeSpec){.id=id,.axis=LAB_LAY_ROW,.w=LAB_FILL,.h=px(32),.padx=8,.gap=10,.cross=LAB_CROSS_CENTER,.fill_hover=p_hover(),.radius=6,.flags=LAB_NODE_INTERACTIVE,.label=label,.tooltip=tooltip});
    if(icon)lab_leaf(t,(LabNodeSpec){.icon=icon,.icon_size=14,.w=px(14),.ts={.color=k->info}});
    else{lab_leaf(t,(LabNodeSpec){.text="+",.w=px(14),.ts={.size=d->t_body,.weight=LAB_WEIGHT_SEMIBOLD,.color=k->info,.align=LAB_TEXT_CENTERED,.min_chars=1}});}
    lab_leaf(t,(LabNodeSpec){.text=label,.w=LAB_GROW(1),.ts={.size=d->t_body,.color=k->info,.min_chars=6}});
    lab_close(t);
}
static LabColor word_color(LabTaskState phase,bool stale){
    const LabSimpleStyle *k=lab_simple_style();
    return phase==LAB_TASK_PROPOSAL_READY&&!stale?k->info:(phase==LAB_TASK_NO_SOLUTION||stale)?k->warn:k->hint;
}
static void pane_list(LabApp *a){
    LabTree *t=a->tree;struct LabAssistantUi *u=AS(a);LabAgentHost *h=lab_app_agent_host(a);size_t sessions=h?lab_agent_session_count(h):0;
    p_section(t,0,"TASKS");
    for(size_t i=0;i<u->row_count;i++){const LabAssistantRow *r=&u->rows[i];char tip[260];snprintf(tip,sizeof tip,"%s · %s · %s",r->name,r->word,r->meta);
        p_row_begin(t,"task",(unsigned)i,r->name,tip);as_glyph(t,"glyph",(unsigned)i,r);p_row_end(t,r->name,r->word,word_color(r->phase,r->stale));}
    p_action(t,"new-task","New task",LAB_ICON_NONE,"Make a part lighter, smaller or larger while the requirements stay met");
    p_section(t,1,"AGENTS");
    for(size_t i=0;i<sessions;i++){const AgentSession *x=&h->sessions[i];char who[64],tip[200];as_session_who(x,who,sizeof who);snprintf(tip,sizeof tip,"%s — declared by the client, not verified · %s",who,as_session_word(x));
        p_row_begin(t,"session",(unsigned)i,who,tip);as_session_glyph(t,"glyph",(unsigned)i,x);p_row_end(t,who,as_session_word(x),x->state==AGENT_AWAITING_REVIEW||(x->draft&&x->state==AGENT_READY)?lab_simple_style()->info:lab_simple_style()->hint);}
    p_action(t,"connect","Connect an agent",LAB_ICON_NONE,"The path of the local Engineering API, for an agent you run yourself");
    LabAssistantEvent ev[AS_EVENTS];size_t n=lab_assistant_events(a,ev,AS_EVENTS);
    if(n){const LabSimpleStyle *k=lab_simple_style();const LabDesign *d=lab_design();char count[24];snprintf(count,sizeof count,"%zu",n<5?n:5);
        lab_open(t,(LabNodeSpec){.id="pane-history",.axis=LAB_LAY_ROW,.w=LAB_FILL,.h=px(30),.padx=8,.gap=8,.cross=LAB_CROSS_CENTER,.fill_hover=p_hover(),.radius=6,.flags=LAB_NODE_INTERACTIVE,.label="History"});
        lab_leaf(t,(LabNodeSpec){.icon=u->pane_history?LAB_ICON_DOWN:LAB_ICON_CHEVRON,.icon_size=10,.ts={.color=k->muted}});
        lab_leaf(t,(LabNodeSpec){.text="History",.w=LAB_GROW(1),.ts={.size=fmaxf(11,d->t_caption-1),.weight=LAB_WEIGHT_MEDIUM,.color=k->muted,.min_chars=4}});
        lab_leaf(t,(LabNodeSpec){.text=count,.ts={.size=d->t_caption,.color=k->muted,.min_chars=1}});lab_close(t);
        if(u->pane_history)for(size_t i=0;i<n&&i<5;i++){char when[48],line[260];format_time(ev[i].when,when,sizeof when);
            const char *kind=ev[i].kind==LAB_EVENT_TASK_ACCEPTED||ev[i].kind==LAB_EVENT_SESSION_APPLIED?"Applied":ev[i].kind==LAB_EVENT_TASK_CANCELLED?"Cancelled":"Rejected";
            snprintf(line,sizeof line,"%s · %s",kind,ev[i].name);char tip[400];snprintf(tip,sizeof tip,"%s · %s%s%s",line,ev[i].engine,ev[i].what[0]?" · ":"",ev[i].what);
            lab_open(t,(LabNodeSpec){.id="event",.idx=(unsigned)i,.axis=LAB_LAY_ROW,.w=LAB_FILL,.h=px(28),.padx=8,.gap=8,.cross=LAB_CROSS_CENTER,.fill_hover=p_hover(),.radius=6,.flags=LAB_NODE_INTERACTIVE,.label=line,.tooltip=tip});
            lab_leaf(t,(LabNodeSpec){.text=line,.w=LAB_GROW(1),.ts={.size=d->t_caption,.color=k->hint_strong,.min_chars=6}});
            lab_leaf(t,(LabNodeSpec){.text=when,.w=LAB_FIT_MAX(110),.ts={.size=d->t_caption,.color=k->muted,.align=LAB_TEXT_RIGHT,.min_chars=4}});lab_close(t);}}
    lab_kit_hairline(t,false);
    p_action(t,"assistant-settings","Assistant settings",LAB_ICON_SETTINGS,"The agent, how its changes go in, the API path, a provider session");
}
static void draw_dots(LabTree *t,const LabLayNode *n,LabCanvas *c,void *user){(void)t;(void)user;lab_icon(c,LAB_ICON_MORE,lab_node_box(n),lab_simple_style()->hint);}   /* ⋯, the icon of the set (the font has no such glyph) */
/* The head of a detail: back to the list, and ⋯ with the rarer actions. */
static void pane_head(LabApp *a,bool more){
    LabTree *t=a->tree;const LabSimpleStyle *k=lab_simple_style();const LabDesign *d=lab_design();
    lab_open(t,(LabNodeSpec){.id="pane-head",.axis=LAB_LAY_ROW,.w=LAB_FILL,.h=px(28),.gap=8,.cross=LAB_CROSS_CENTER});
    lab_open(t,(LabNodeSpec){.id="pane-back",.axis=LAB_LAY_ROW,.h=px(28),.padx=6,.gap=4,.cross=LAB_CROSS_CENTER,.fill_hover=p_hover(),.radius=6,.flags=LAB_NODE_INTERACTIVE,.label="‹ Assistant"});
    lab_leaf(t,(LabNodeSpec){.text="‹ Assistant",.ts={.size=d->t_caption,.weight=LAB_WEIGHT_MEDIUM,.color=k->info,.min_chars=6}});lab_close(t);
    lab_kit_spacer(t,1);
    if(more){bool open=lab_ui_overlay_is_open(&a->ui,lab_id("pane-more"));
        lab_open(t,(LabNodeSpec){.id="pane-more",.axis=LAB_LAY_ROW,.w=px(34),.h=px(24),.main=LAB_MAIN_CENTER,.cross=LAB_CROSS_CENTER,.fill=open?p_hover():(LabColor){0},.fill_hover=p_hover(),.radius=12,.flags=LAB_NODE_INTERACTIVE|(open?LAB_NODE_SELECTED:0),.label="More actions",.tooltip="More actions"});
        lab_leaf(t,(LabNodeSpec){.id="dots",.w=px(20),.h=px(20),.draw=draw_dots,.flags=LAB_NODE_DECORATION});lab_close(t);}
    lab_close(t);
}
static void pane_title(LabTree *t,const char *text,const char *tooltip){
    const LabSimpleStyle *k=lab_simple_style();lab_leaf(t,(LabNodeSpec){.id="pane-title",.text=text,.tooltip=tooltip,.ts={.size=lab_design()->t_headline,.weight=LAB_WEIGHT_SEMIBOLD,.color=k->hint_strong,.overflow=LAB_TEXT_WRAP,.max_lines=2}});
}
static void pane_state_begin(LabTree *t){lab_open(t,(LabNodeSpec){.id="pane-state",.axis=LAB_LAY_ROW,.w=LAB_FILL,.gap=8,.cross=LAB_CROSS_CENTER});}
static void pane_state_end(LabTree *t,const char *word,LabColor color,const char *who,const char *tooltip){
    const LabSimpleStyle *k=lab_simple_style();const LabDesign *d=lab_design();
    lab_leaf(t,(LabNodeSpec){.id="state-word",.text=word,.ts={.size=d->t_caption,.weight=LAB_WEIGHT_MEDIUM,.color=color,.min_chars=5}});
    if(who&&*who)lab_leaf(t,(LabNodeSpec){.id="state-who",.text=who,.w=LAB_GROW(1),.tooltip=tooltip,.ts={.size=d->t_caption,.color=k->muted,.min_chars=6}});
    lab_close(t);
}
static void p_card_begin(LabTree *t,const char *id){const LabSimpleStyle *k=lab_simple_style();lab_open(t,(LabNodeSpec){.id=id,.axis=LAB_LAY_COLUMN,.w=LAB_FILL,.pad=12,.gap=6,.fill=k->card,.stroke=k->card_border,.radius=8});}
static void p_line(LabTree *t,const char *id,unsigned idx,const char *text,LabColor color,bool strong,const char *tooltip){
    lab_leaf(t,(LabNodeSpec){.id=id,.idx=idx,.text=text,.tooltip=tooltip,.ts={.size=strong?lab_design()->t_body:lab_design()->t_caption,.weight=strong?LAB_WEIGHT_SEMIBOLD:LAB_WEIGHT_REGULAR,.color=color,.min_chars=6}});
}
static void p_buttons_begin(LabTree *t){lab_open(t,(LabNodeSpec){.id="decision",.axis=LAB_LAY_ROW,.w=LAB_FILL,.gap=8,.pad_t=2,.cross=LAB_CROSS_CENTER});lab_kit_spacer(t,1);}
/* One requirement of the proposal in one line: the core's verdict (its shape and word), its name, the value before → after; what the core said of it is the tooltip,
   and a verdict that is not met says why on a second line, in the core's words (R2, R8). */
static void p_result(LabApp *a,unsigned idx,const LabTaskResult *x,const LabTaskResult *before){
    LabTree *t=a->tree;const LabProject *p=lab_project(a->editor);const LabRequirement *r=lab_requirement(p,x->requirement);LabFormatKind kind=lab_requirement_format_kind(x->quantity);
    const LabSimpleStyle *k=lab_simple_style();const LabDesign *d=lab_design();char value[64]="",from[64],shown[140]="",tip[600];
    if(x->has_value){lab_ui_number(value,sizeof value,kind,x->value,x->has_band?x->band:-1);
        if(before&&before->has_value){lab_ui_number(from,sizeof from,kind,before->value,before->has_band?before->band:-1);snprintf(shown,sizeof shown,"%s → %s",from,value);}else snprintf(shown,sizeof shown,"%s",value);}
    snprintf(tip,sizeof tip,"%s · %s · %s",r?r->name:"(requirement no longer exists)",lab_confidence_name((LabConfidence)x->confidence),x->why_text);
    lab_open(t,(LabNodeSpec){.id="p-result",.idx=idx,.axis=LAB_LAY_ROW,.w=LAB_FILL,.gap=8,.cross=LAB_CROSS_CENTER,.tooltip=tip});
    lab_kit_verdict(t,"verdict",idx,lab_look_of((LabVerdict)x->verdict),lab_verdict_name((LabVerdict)x->verdict));
    lab_leaf(t,(LabNodeSpec){.text=r?r->name:"(requirement no longer exists)",.w=LAB_GROW(1),.ts={.size=d->t_caption,.color=k->hint_strong,.min_chars=6}});
    if(shown[0])lab_leaf(t,(LabNodeSpec){.id="shown",.text=shown,.w=LAB_FIT_MAX(150),.ts={.size=d->t_caption,.weight=LAB_WEIGHT_MEDIUM,.color=k->hint_strong,.align=LAB_TEXT_RIGHT,.min_chars=4}});
    lab_close(t);
    if(x->verdict!=LAB_VERDICT_MEETS&&x->why_text[0])lab_leaf(t,(LabNodeSpec){.id="p-why",.idx=idx,.text=x->why_text,.ts={.size=d->t_caption,.color=k->muted,.overflow=LAB_TEXT_WRAP,.max_lines=2}});
}
static void p_details_toggle(LabApp *a){
    LabTree *t=a->tree;struct LabAssistantUi *u=AS(a);const LabSimpleStyle *k=lab_simple_style();const LabDesign *d=lab_design();
    lab_open(t,(LabNodeSpec){.id="pane-details",.axis=LAB_LAY_ROW,.w=LAB_FILL,.h=px(30),.padx=6,.gap=6,.cross=LAB_CROSS_CENTER,.fill_hover=p_hover(),.radius=6,.flags=LAB_NODE_INTERACTIVE,.label="Details"});
    lab_leaf(t,(LabNodeSpec){.icon=u->pane_details?LAB_ICON_DOWN:LAB_ICON_CHEVRON,.icon_size=10,.ts={.color=k->muted}});
    lab_leaf(t,(LabNodeSpec){.text="Details",.w=LAB_GROW(1),.ts={.size=d->t_caption,.weight=LAB_WEIGHT_MEDIUM,.color=k->hint,.min_chars=4}});lab_close(t);
}
static void pane_task(LabApp *a){
    LabTree *tree=a->tree;struct LabAssistantUi *u=AS(a);const LabAssistantRow *row=as_row_of(a,u->task);const LabTaskRun *run;const LabTask *t=as_task_of(a,u->task,&run);
    const LabSimpleStyle *k=lab_simple_style();
    pane_head(a,row&&t);
    if(!row||!t){pane_title(tree,"No such task",NULL);return;}
    pane_title(tree,t->name,NULL);
    char who[200],tip[260];bool external=row->engine==LAB_TASK_ENGINE_EXTERNAL;
    if(external){snprintf(who,sizeof who,"%.80s",run&&run->client[0]?run->client:"an external agent");snprintf(tip,sizeof tip,"%s — declared by the client, not verified",who);}
    else{snprintf(who,sizeof who,"on this Mac");snprintf(tip,sizeof tip,"%s",as_engine_label(LAB_TASK_ENGINE_LOCAL));}
    pane_state_begin(tree);as_glyph(tree,"glyph",0,row);pane_state_end(tree,row->word,word_color(row->phase,row->stale),who,tip);
    if(u->message[0])p_line(tree,"p-message",0,u->message,k->warn,false,u->message);
    char line[320],reason[200];
    switch(row->phase){
    case LAB_TASK_PROPOSAL_READY:if(run){
        p_card_begin(tree,"proposal");
        if(!run->has_proposal)p_line(tree,"headline",0,"Nothing to change",k->hint_strong,true,NULL);else{as_change_line(a,run,line,sizeof line);p_line(tree,"headline",0,line,k->hint_strong,true,line);}
        if(row->stale){lab_task_run_stale(a->editor,run,reason,sizeof reason);p_line(tree,"stale",0,"Out of date",k->warn,false,reason);}
        const LabTaskAttempt *prop=run->has_proposal?lab_task_attempt(a->editor,t->id,run->proposal_attempt):NULL;const LabTaskAttempt *base=run->attempts?lab_task_attempt(a->editor,t->id,0):NULL;if(base&&!base->baseline)base=NULL;
        for(unsigned i=0;prop&&i<prop->count;i++)p_result(a,i,&prop->result[i],base&&i<base->count?&base->result[i]:NULL);
        if(run->base_mass_known&&prop&&prop->mass_known){char m0[48],m1[48];lab_ui_number(m0,sizeof m0,LAB_FQ_MASS,run->base_mass,-1);lab_ui_number(m1,sizeof m1,LAB_FQ_MASS,prop->mass,-1);snprintf(line,sizeof line,"Mass %s → %s",m0,m1);p_line(tree,"mass",0,line,k->hint,false,NULL);}
        p_buttons_begin(tree);lab_kit_button(tree,"reject",0,"Reject",LAB_ICON_NONE,LAB_BUTTON_SECONDARY,LAB_KIT_COMPACT,LAB_FIT);lab_kit_button(tree,"accept",0,"Accept",LAB_ICON_NONE,LAB_BUTTON_PRIMARY,LAB_KIT_COMPACT|(row->stale?LAB_NODE_DISABLED:0),LAB_FIT);lab_close(tree);
        lab_close(tree);}break;
    case LAB_TASK_RUNNING:if(run){
        p_card_begin(tree,"working");char a1[24],b1[24],sec[40];lab_ui_count(a1,sizeof a1,run->attempts);lab_ui_count(b1,sizeof b1,t->max_evaluations);lab_ui_number(sec,sizeof sec,LAB_FQ_TIME,row->here?u->progress.seconds:run->seconds,-1);
        snprintf(line,sizeof line,"%s attempt%s · at most %s · %s",a1,run->attempts==1?"":"s",b1,sec);p_line(tree,"progress-words",0,line,k->hint_strong,false,NULL);
        lab_kit_progress(tree,"bar",0,t->max_evaluations?(double)run->evaluations/t->max_evaluations:0,LAB_FILL);
        p_buttons_begin(tree);lab_kit_button(tree,"cancel",0,row->here?"Cancel":"Stop it",LAB_ICON_NONE,LAB_BUTTON_SECONDARY,LAB_KIT_COMPACT,LAB_FIT);lab_close(tree);
        lab_close(tree);}break;
    case LAB_TASK_DRAFT:
        p_card_begin(tree,"draft");
        if(external){as_connect_card(a,tree,true);p_buttons_begin(tree);lab_kit_button(tree,"run-here",0,"Run it here",LAB_ICON_NONE,LAB_BUTTON_SECONDARY,LAB_KIT_COMPACT,LAB_FIT);}
        else{p_buttons_begin(tree);lab_kit_button(tree,"edit",0,"Edit",LAB_ICON_NONE,LAB_BUTTON_SECONDARY,LAB_KIT_COMPACT,LAB_FIT);lab_kit_button(tree,"run",0,"Run",LAB_ICON_PLAY,LAB_BUTTON_PRIMARY,LAB_KIT_COMPACT,LAB_FIT);}
        lab_close(tree);lab_close(tree);break;
    case LAB_TASK_ACCEPTED:case LAB_TASK_REJECTED:if(run){
        p_card_begin(tree,"decided");as_change_line(a,run,line,sizeof line);if(line[0])p_line(tree,"headline",0,line,k->hint_strong,true,line);
        if(row->phase==LAB_TASK_ACCEPTED){bool in=lab_task_proposal_in_baseline(a->editor,run);p_line(tree,"now",0,in?"In the model now":"Undone: not in the model now",in?k->hint:k->warn,false,NULL);
            if(u->applied_task==t->id&&u->applied_revision&&u->applied_revision==lab_project_revision(lab_project(a->editor))){p_buttons_begin(tree);lab_kit_button(tree,"undo-applied",0,"Undo",LAB_ICON_UNDO,LAB_BUTTON_SECONDARY,LAB_KIT_COMPACT,LAB_FIT);lab_close(tree);}}
        else{const LabVariant *v=run->has_proposal?lab_variant(lab_project(a->editor),run->proposal_variant):NULL;p_line(tree,"kept",0,v?"The variant is kept":run->proposal_variant?"The variant was deleted":"There was no variant",k->hint,false,NULL);}
        lab_close(tree);}break;
    default:if(run){   /* no proposal: the core's reason and its summary, as it came (R7, R9) */
        p_card_begin(tree,"outcome");
        p_line(tree,"reason",0,run->state==LAB_TASK_CANCELLED?lab_task_state_name((LabTaskState)run->state):lab_task_reason_name((LabTaskReason)run->reason),row->reason==LAB_TASK_NOT_DETERMINABLE?k->warn:k->hint_strong,true,NULL);
        if(run->summary[0])lab_leaf(tree,(LabNodeSpec){.id="summary",.text=run->summary,.ts={.size=lab_design()->t_caption,.color=k->hint,.overflow=LAB_TEXT_WRAP,.max_lines=3}});
        p_buttons_begin(tree);lab_kit_button(tree,"widen",0,"Widen the range",LAB_ICON_NONE,LAB_BUTTON_SECONDARY,LAB_KIT_COMPACT|(t->variable_count==1?0:LAB_NODE_DISABLED),LAB_FIT);
        lab_kit_button(tree,"again",0,"Run again",LAB_ICON_NONE,LAB_BUTTON_SECONDARY,LAB_KIT_COMPACT,LAB_FIT);lab_close(tree);
        lab_close(tree);}break;
    }
    p_details_toggle(a);
    if(u->pane_details){   /* everything the chapter shows of it, in the chapter's own words */
        lab_open(tree,(LabNodeSpec){.id="pane-asked",.axis=LAB_LAY_COLUMN,.w=LAB_FILL,.gap=4});as_sentence_readonly(a,t);lab_close(tree);
        if(run&&row->phase==LAB_TASK_PROPOSAL_READY){results_of(a,t,run,true);summary_text(a,run,true);}
        else if(run&&(row->phase==LAB_TASK_ACCEPTED||row->phase==LAB_TASK_REJECTED)){results_of(a,t,run,u->scope_open);summary_text(a,run,true);}
        else if(run&&row->phase!=LAB_TASK_RUNNING&&row->phase!=LAB_TASK_DRAFT){if(run->note[0])caption(tree,run->note,LAB_ROLE_MUTED);unjudged_rows(a,t,run);}
        if(run)attempts_list(a,t,run);}
}
static void pane_session(LabApp *a){
    LabTree *t=a->tree;struct LabAssistantUi *u=AS(a);LabAgentHost *h=lab_app_agent_host(a);const LabSimpleStyle *k=lab_simple_style();
    pane_head(a,h&&u->session<lab_agent_session_count(h));
    if(!h||u->session>=lab_agent_session_count(h)){pane_title(t,"No such session",NULL);return;}
    AgentSession *s=&h->sessions[u->session];char who[64],tip[200],line[320];as_session_who(s,who,sizeof who);snprintf(tip,sizeof tip,"%s — declared by the client, not verified",who);
    pane_title(t,who,tip);
    pane_state_begin(t);as_session_glyph(t,"glyph",0,s);char prov[96];bool named=s->model[0]&&strcmp(s->model,who);snprintf(prov,sizeof prov,"%s%s%s",as_provider_label(s->provider),named?" · ":"",named?s->model:"");pane_state_end(t,as_session_word(s),k->hint,prov,tip);
    if(u->message[0])p_line(t,"p-message",0,u->message,k->warn,false,u->message);
    const AsChanges *c=as_session_changes(a,u->session);bool open_draft,current;bool valid=as_session_applicable(a,u->session,&open_draft,&current);
    bool live=s->state==AGENT_READY||s->state==AGENT_RUNNING||s->state==AGENT_AWAITING_REVIEW;
    if((s->draft&&live)||s->state==AGENT_APPLIED||s->state==AGENT_REJECTED){
        p_card_begin(t,"candidate");
        if(!c||!c->valid||!c->count)p_line(t,"change",0,"No change seen",k->muted,false,"The window did not see a draft of this session, so it has no list of changes");
        else{for(unsigned i=0;i<c->count&&i<6;i++)p_line(t,"change",i,c->line[i],k->hint_strong,false,c->line[i]);
            if(c->total>6||c->count>6){char more[64];lab_ui_count(more,sizeof more,(c->total>c->count?c->total:c->count)-6);snprintf(line,sizeof line,"and %s more",more);p_line(t,"change-more",0,line,k->muted,false,NULL);}}
        if(s->draft&&live){
            if(open_draft&&!current)p_line(t,"why",0,"Made on an older model",k->warn,false,"The model changed after this draft was made: it can no longer be applied, only rejected");
            else if(!valid)p_line(t,"why",0,"Not ready yet",k->warn,false,"Apply needs a valid, complete current draft: its experiments finished, its verification met, the model as it was when the draft was made");
            p_buttons_begin(t);lab_kit_button(t,"discard",0,"Reject",LAB_ICON_NONE,LAB_BUTTON_SECONDARY,LAB_KIT_COMPACT|(open_draft?0:LAB_NODE_DISABLED),LAB_FIT);
            lab_kit_button(t,"apply",0,"Apply",LAB_ICON_NONE,LAB_BUTTON_PRIMARY,LAB_KIT_COMPACT|(valid?0:LAB_NODE_DISABLED),LAB_FIT);lab_close(t);}
        lab_close(t);}
    p_details_toggle(a);
    if(u->pane_details){const LabDesign *d=lab_design();
        if(s->goal[0])lab_kit_row_value(t,"p-goal",0,"Goal",s->goal,LAB_ROLE_TEXT);
        snprintf(line,sizeof line,"%u of %u calls · %u of %u steps",s->calls,s->max_calls,s->steps,s->max_steps);lab_kit_row_value(t,"p-calls",0,"Calls",line,LAB_ROLE_TEXT);
        if(s->notice!=AGENT_NOTICE_NONE&&live)lab_kit_row_value(t,"p-notice",0,"Needs a look",s->status,LAB_ROLE_WARNING);
        if(s->final[0])lab_leaf(t,(LabNodeSpec){.id="final",.text=s->final,.tooltip="Written by the agent: " LAB_PRODUCT_NAME " has not checked it. The verdicts are the core's.",.ts={.size=d->t_caption,.color=k->hint,.overflow=LAB_TEXT_WRAP}});
        if(s->run_count||s->structural_count||s->verification_count){snprintf(line,sizeof line,"%zu run%s · %zu solve%s · %zu convergence stud%s",s->run_count,s->run_count==1?"":"s",s->structural_count,s->structural_count==1?"":"s",s->verification_count,s->verification_count==1?"y":"ies");lab_kit_row_value(t,"p-evidence",0,"Evidence",line,LAB_ROLE_TEXT);}}
}
static void pane_compose(LabApp *a,float width){
    LabTree *t=a->tree;struct LabAssistantUi *u=AS(a);
    pane_head(a,false);pane_title(t,u->compose.editing?"Edit the task":"New task",NULL);
    as_compose_declare(a,width,true);
}
void lab_assistant_declare_pane(LabApp *a,float width){
    LabTree *t=a->tree;struct LabAssistantUi *u=AS(a);
    lab_open(t,(LabNodeSpec){.id="main",.axis=LAB_LAY_COLUMN,.w=LAB_FILL,.h=LAB_GROW(1),.pad=16,.gap=8,.flags=LAB_NODE_SCROLL_Y});
    LabAgentHost *h=lab_app_agent_host(a);
    bool detail=u->pane_open&&(u->view==LAB_ASSISTANT_COMPOSE||(u->view==LAB_ASSISTANT_TASK&&as_row_of(a,u->task))||(u->view==LAB_ASSISTANT_SESSION&&h&&u->session<lab_agent_session_count(h)));
    if(!detail)pane_list(a);
    else if(u->view==LAB_ASSISTANT_COMPOSE)pane_compose(a,fmaxf(120,width-32));
    else if(u->view==LAB_ASSISTANT_TASK)pane_task(a);
    else pane_session(a);
    lab_close(t);
}
bool lab_assistant_pane_detail(const LabApp *a){return a->assistant&&a->assistant->pane_open;}
void lab_assistant_pane_open(LabApp *a,bool open){if(a->assistant){a->assistant->pane_open=open;if(!open)a->assistant->pane_details=false;}}

/* ---------- what was clicked ---------- */
static LabId question_of_requirement(LabApp *a,LabId requirement){
    const LabProject *p=lab_project(a->editor);const LabRequirement *r=lab_requirement(p,requirement);LabQuestion list[64];size_t n=lab_questions(a,list,64);if(!r)return 0;
    for(unsigned k=0;k<r->count;k++)for(size_t m=0;m<n;m++)if(list[m].study==r->study[k])return r->study[k];
    return 0;
}
void lab_assistant_after_run(LabApp *a){
    if(!lab_assistant_active(a))return;
    LabTree *t=a->tree;struct LabAssistantUi *u=AS(a);unsigned i;
    if(lab_clicked_idx(t,"task",&i)&&i<u->row_count){lab_assistant_select_task(a,u->rows[i].id);u->pane_open=true;u->pane_details=false;}
    if(lab_clicked(t,"new-task")){lab_assistant_new_task(a);u->pane_open=true;}
    if(lab_clicked_idx(t,"session",&i)){u->pane_open=true;u->pane_details=false;}   /* the selection itself: as_agents_after_run */
    if(lab_clicked(t,"pane-back")){u->pane_open=false;u->pane_details=false;u->message[0]=0;}
    if(lab_clicked(t,"pane-details"))u->pane_details=!u->pane_details;
    if(lab_clicked(t,"pane-history"))u->pane_history=!u->pane_history;
    if(lab_clicked(t,"pane-more"))lab_ui_overlay_open(&a->ui,lab_id("pane-more"),LAB_LAYER_POPOVER,false);
    if(lab_clicked(t,"pick-engine"))lab_ui_overlay_open(&a->ui,lab_id("pick-engine"),LAB_LAYER_POPOVER,false);
    if(lab_clicked(t,"assistant-settings"))lab_assistant_settings_open(a);
    if(lab_clicked_idx(t,"event",&i)){LabAssistantEvent ev[AS_EVENTS];size_t n=lab_assistant_events(a,ev,AS_EVENTS);if(i<n){if(ev[i].kind>=LAB_EVENT_SESSION_APPLIED)lab_assistant_select_session(a,ev[i].session);else lab_assistant_select_task(a,ev[i].task);u->pane_open=true;}}
    as_agents_after_run(a);
    LabAssistantView view=u->view;if(view==LAB_ASSISTANT_NONE&&!u->row_count&&!lab_agent_session_count(lab_app_agent_host(a)))view=LAB_ASSISTANT_COMPOSE;
    if(view==LAB_ASSISTANT_COMPOSE){as_compose_after_run(a);if(lab_clicked(t,"compose-cancel"))u->pane_open=false;return;}
    if(view!=LAB_ASSISTANT_TASK)return;
    LabId id=u->task;const LabTaskRun *run;const LabTask *task=as_task_of(a,id,&run);if(!task)return;
    if(lab_clicked_idx(t,"attempt",&i))u->expanded=u->expanded==i+1?0:i+1;
    if(lab_clicked(t,"tried-all"))u->tried_all=!u->tried_all;
    if(lab_clicked(t,"scope-toggle"))u->scope_open=!u->scope_open;
    if(lab_clicked(t,"summary-toggle"))u->summary_open=!u->summary_open;
    if(lab_clicked(t,"run")||lab_clicked(t,"run-here")){if(lab_task(lab_project(a->editor),id)&&task->engine==LAB_TASK_ENGINE_EXTERNAL){LabTask copy=*task;copy.engine=LAB_TASK_ENGINE_LOCAL;LabResult r=lab_task_set(a->editor,&copy);as_say(a,r);if(r.code)return;}(void)lab_assistant_run(a,id);}
    if(lab_clicked(t,"cancel"))(void)lab_assistant_cancel(a,id);
    if(lab_clicked(t,"accept"))(void)lab_assistant_accept(a,id);
    if(lab_clicked(t,"reject"))(void)lab_assistant_reject(a,id);
    if(lab_clicked(t,"compare"))lab_assistant_compare(a,id);
    if(lab_clicked(t,"undo-applied")){lab_app_status(a,lab_undo(a->editor));u->applied_revision=0;lab_readable_attribute(a,"undo","Undo of what the Assistant applied");}
    if(lab_clicked(t,"edit")){lab_assistant_compose_from(a,task,true);}
    if(lab_clicked(t,"again")||lab_clicked(t,"again-footer"))again(a,task);
    if(lab_clicked(t,"widen")&&run)widen_range(a,task,run);
    if(lab_clicked(t,"delete-variant")&&run&&run->has_proposal){LabResult r=lab_apply(a->editor,&(LabCommand){.kind=LAB_DELETE_VARIANT,.id=run->proposal_variant});as_say(a,r);lab_app_status(a,r);}
    if(lab_clicked(t,"delete")){LabResult r=lab_task(lab_project(a->editor),id)?lab_task_delete(a->editor,id):lab_task_run_purge(a->editor,id);as_say(a,r);if(!r.code){u->view=LAB_ASSISTANT_NONE;u->task=0;}}
    if(run&&run->attempts){const LabTaskAttempt *last=lab_task_attempt(a->editor,id,run->attempts-1);
        if(last&&lab_clicked_idx(t,"see-result",&i)&&i<last->count){LabId q=question_of_requirement(a,last->result[i].requirement);if(q){lab_result_select(a,q);lab_result_set_variant(a,0,false);lab_app_open_chapter(a,LAB_CHAPTER_RESULT);}}
        if(last&&lab_clicked_idx(t,"open-question",&i)&&i<last->count){LabId q=question_of_requirement(a,last->result[i].requirement);if(q){lab_study_select(a,q);lab_app_open_chapter(a,LAB_CHAPTER_STUDY);}}}
}
void lab_assistant_overlays(LabApp *a){
    if(!lab_assistant_active(a))return;
    LabTree *t=a->overlay_tree;struct LabAssistantUi *u=AS(a);LabRect anchor;
    as_compose_overlays(a);
    if(lab_node_rect_named(a->tree,"pick-engine",0,&anchor)&&lab_kit_popover_begin(t,&a->ui,"pick-engine",anchor,LAB_PLACE_ABOVE,340)){
        section(t,"A TASK IS RUN BY");
        lab_model_menu_item(t,"engine",LAB_TASK_ENGINE_LOCAL,as_engine_label(LAB_TASK_ENGINE_LOCAL),"",u->compose.engine==LAB_TASK_ENGINE_LOCAL?LAB_ICON_CHECK:LAB_ICON_NONE);
        lab_model_menu_item(t,"engine",LAB_TASK_ENGINE_EXTERNAL,as_engine_label(LAB_TASK_ENGINE_EXTERNAL),"",u->compose.engine==LAB_TASK_ENGINE_EXTERNAL?LAB_ICON_CHECK:LAB_ICON_NONE);
        caption(t,"No language model is built in. An external agent is one you run yourself: it works through the local Engineering API and the core judges everything it reports.",LAB_ROLE_MUTED);
        lab_kit_popover_end(t);}
    if(lab_node_rect_named(a->tree,"connect",0,&anchor)&&lab_kit_popover_begin(t,&a->ui,"connect",anchor,LAB_PLACE_BELOW,380)){section(t,"CONNECT AN AGENT");as_connect_card(a,t,true);lab_kit_popover_end(t);}
    /* ui6: ⋯ of a task or a session in the assistant tab, the actions that are not in its card */
    if(lab_readable_active(a)&&lab_node_rect_named(a->tree,"pane-more",0,&anchor)&&lab_readable_pop_begin(a,"pane-more",anchor,LAB_PLACE_BELOW,230)){
        unsigned shown=0;
        if(u->view==LAB_ASSISTANT_TASK){const LabAssistantRow *row=as_row_of(a,u->task);const LabTaskRun *run;const LabTask *task=as_task_of(a,u->task,&run);
            if(row&&task){bool variant=run&&run->has_proposal&&lab_variant(lab_project(a->editor),run->proposal_variant);
                if(row->phase==LAB_TASK_PROPOSAL_READY){lab_readable_menu_row(t,"pm",PM_COMPARE,"Compare",NULL,LAB_ICON_CHART,variant);shown++;}
                if(row->phase==LAB_TASK_DRAFT){lab_readable_menu_row(t,"pm",PM_EDIT,"Edit",NULL,LAB_ICON_SKETCH,true);shown++;}
                if(run&&row->phase!=LAB_TASK_RUNNING&&row->phase!=LAB_TASK_DRAFT){lab_readable_menu_row(t,"pm",PM_AGAIN,"Run again as a copy",NULL,LAB_ICON_RESET,true);shown++;}
                if(row->phase==LAB_TASK_REJECTED&&variant){lab_readable_menu_row(t,"pm",PM_DELETE_VARIANT,"Delete the variant",NULL,LAB_ICON_DELETE,true);shown++;}
                if(row->phase!=LAB_TASK_RUNNING){lab_readable_menu_row(t,"pm",PM_DELETE,"Delete this task",NULL,LAB_ICON_DELETE,true);shown++;}}}
        else if(u->view==LAB_ASSISTANT_SESSION){LabAgentHost *h=lab_app_agent_host(a);if(h&&u->session<lab_agent_session_count(h)){AgentSession *x=&h->sessions[u->session];
            bool live=x->state==AGENT_READY||x->state==AGENT_RUNNING||x->state==AGENT_AWAITING_REVIEW;
            if(live){lab_readable_menu_row(t,"pm",PM_STOP,"Stop this session",NULL,LAB_ICON_CLOSE,true);shown++;}
            if(x->run_count){lab_readable_menu_row(t,"pm",PM_RUNS,"Open its completed runs",NULL,LAB_ICON_CHART,true);shown++;}}}
        if(shown)lab_kit_hairline(t,false);
        lab_readable_menu_row(t,"pm",PM_CHAPTER,"In the Assistant chapter",NULL,LAB_ICON_AGENT,true);
        lab_readable_pop_end(a);}
}
void lab_assistant_overlays_after(LabApp *a){
    if(!lab_assistant_active(a))return;
    LabTree *t=a->overlay_tree;struct LabAssistantUi *u=AS(a);unsigned i;
    as_compose_overlays_after(a);
    if(lab_clicked_idx(t,"engine",&i)&&i<=LAB_TASK_ENGINE_EXTERNAL){u->compose.engine=i;lab_ui_overlay_close(&a->ui,lab_id("pick-engine"));}
    if(lab_clicked(t,"copy-api")){snprintf(a->clipboard_request,sizeof a->clipboard_request,"%s",lab_app_agent_socket(a));}
    if(lab_clicked_idx(t,"pm",&i)){lab_ui_overlay_close(&a->ui,lab_id("pane-more"));LabId id=u->task;const LabTaskRun *run;const LabTask *task=as_task_of(a,id,&run);LabAgentHost *h=lab_app_agent_host(a);
        switch(i){
        case PM_COMPARE:if(task)lab_assistant_compare(a,id);break;
        case PM_EDIT:if(task)lab_assistant_compose_from(a,task,true);break;
        case PM_AGAIN:if(task)again(a,task);break;
        case PM_DELETE_VARIANT:if(run&&run->has_proposal){LabResult r=lab_apply(a->editor,&(LabCommand){.kind=LAB_DELETE_VARIANT,.id=run->proposal_variant});as_say(a,r);lab_app_status(a,r);}break;
        case PM_DELETE:if(task){LabResult r=lab_task(lab_project(a->editor),id)?lab_task_delete(a->editor,id):lab_task_run_purge(a->editor,id);as_say(a,r);if(!r.code){u->view=LAB_ASSISTANT_NONE;u->task=0;u->pane_open=false;}}break;
        case PM_STOP:if(h&&u->session<lab_agent_session_count(h)){LabResult r=lab_app_agent_call(a,u->session,"session.cancel","{}");as_say(a,r);}break;
        case PM_RUNS:if(h&&u->session<lab_agent_session_count(h))as_open_runs(a,&h->sessions[u->session]);break;
        case PM_CHAPTER:lab_readable_apply_now(a);lab_app_open_chapter(a,LAB_CHAPTER_ASSISTANT);break;
        default:break;}}
}
bool lab_assistant_event(LabApp *a,const LabEvent *e){(void)a;(void)e;return false;}
