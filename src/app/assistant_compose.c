#include "assistant_ui.h"
#include <ctype.h>
#include <inttypes.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>

/* The sentence (wireframe A5, "What you asked"): "Make [what changes] [as light as possible] so that [requirements] stay met", with the range and the step in which it may change, the direction that is
   safer, and the budget. It is the 24C task record in words: one variable (the parameters it drives together), its range [lo, hi] and the minimal significant step, `safer`, the requirements, the
   budget. What the person has not said stays a dashed chip and the button that delegates is disabled with the reason; `safer` is never filled in for them (TASKS.md: it is the person's statement, the
   assumption every summary repeats). What the core refuses it refuses here too, in its own words: the check of the sentence is lab_task_fields_valid and lab_task_check. */
static LabSize px(float v){return LAB_PX(v);}
static AsCompose *cmp(LabApp *a){return &AS(a)->compose;}
static const char *sense_word(unsigned s){static const char *w[]={"as light as possible","as small as possible","as large as possible","by as little as needed"};return w[s<AS_SENSES?s:0];}
static const char *sense_detail(unsigned s){static const char *w[]={"Least mass of the parts that carry it","Least value","Greatest value","Reach the requirements with the least change"};return w[s<AS_SENSES?s:0];}
const char *as_sense_text(const LabTask *t){return t->sense==LAB_TASK_REACH?sense_word(AS_SENSE_REACH):t->sense==LAB_TASK_MINIMIZE?sense_word(t->target==LAB_TASK_OBJECTIVE_MASS?AS_SENSE_LIGHT:AS_SENSE_SMALL):sense_word(AS_SENSE_LARGE);}
void as_compose_reset(LabApp *a){
    AsCompose *c=cmp(a);unsigned engine=c->engine;memset(c,0,sizeof *c);c->engine=engine;c->sense=AS_SENSE_LIGHT;c->evaluations=24;c->seconds=0;c->workers=1;
}

/* ---------- what the parameters are now, and the range that is suggested for them ---------- */
static bool parameter_si(const LabProject *p,LabId id,double *value){LabQuantity q;if(lab_parameter_value(p,id,&q).code){return false;}*value=q.value;return true;}
static const char *unit_of(LabUnitKind k){return k==LAB_LENGTH?"m":k==LAB_ANGLE?"rad":"";}
/* A step of 1, 2 or 5 times a power of ten near one and a half per cent of the value: what a person would round to (the Box: 1.4 mm gives 0.02 mm, a few times the evidence band of its buckling study). */
static double nice_step(double v){double x=fabs(v)*.015;if(!(x>0)){return 1e-3;}double e=pow(10,floor(log10(x))),m=x/e;return (m<1.41?1:m<3.16?2:m<7.07?5:10)*e;}
static uint64_t key_of(const AsCompose *c){uint64_t k=1469598103934665603ull;for(unsigned i=0;i<c->param_count;i++){k=(k^c->param[i])*1099511628211ull;}return k;}
static void suggest(LabApp *a){
    AsCompose *c=cmp(a);const LabProject *p=lab_project(a->editor);uint64_t key=key_of(c);
    if(c->range_set||key==c->defaults_key){return;}c->defaults_key=key;
    double v;if(!c->param_count||!parameter_si(p,c->param[0],&v))return;
    double step=nice_step(v);c->step=step;c->lo=v-20*step;if(c->lo<step){c->lo=step;}c->hi=c->lo+50*step;
}
static void default_name(LabApp *a,char *out,size_t cap){
    AsCompose *c=cmp(a);const LabProject *p=lab_project(a->editor);char names[96]="";size_t n=0;
    for(unsigned i=0;i<c->param_count;i++){const LabParameter *pa=lab_parameter(p,c->param[i]);n+=(size_t)snprintf(names+n,sizeof names-n,"%s%s",i?", ":"",pa?pa->name:"?");}
    const char *lead[]={"Lightest","Smallest","Largest","Reach with"};snprintf(out,cap,"%s %s",lead[c->sense<AS_SENSES?c->sense:0],names);
}
/* The task the sentence says. false and the reason when something is missing (our hint, "Choose ...") or when the core refuses it (its words). */
bool as_compose_ready(LabApp *a,LabTask *out,char *why,size_t cap){
    AsCompose *c=cmp(a);const LabProject *p=lab_project(a->editor);suggest(a);
    LabTask t={.version=LAB_TASK_VERSION,.engine=c->engine,.max_evaluations=(unsigned)(c->evaluations+.5),.max_seconds=c->seconds,.variable_count=1,.requirement_count=c->req_count};
    if(why&&cap)why[0]=0;
    t.id=c->editing;
    switch(c->sense){case AS_SENSE_LIGHT:t.sense=LAB_TASK_MINIMIZE;t.target=LAB_TASK_OBJECTIVE_MASS;break;case AS_SENSE_SMALL:t.sense=LAB_TASK_MINIMIZE;t.target=LAB_TASK_OBJECTIVE_VARIABLE;break;case AS_SENSE_LARGE:t.sense=LAB_TASK_MAXIMIZE;t.target=LAB_TASK_OBJECTIVE_VARIABLE;break;default:t.sense=LAB_TASK_REACH;t.target=LAB_TASK_OBJECTIVE_MASS;break;}
    LabTaskVariable *v=&t.variable[0];v->count=c->param_count;v->safer=c->safer==2?LAB_TASK_SAFER_DOWN:LAB_TASK_SAFER_UP;v->lo=c->lo;v->hi=c->hi;v->step=c->step;
    for(unsigned i=0;i<c->param_count;i++)v->parameter[i]=c->param[i];
    for(unsigned i=0;i<c->req_count;i++)t.requirement[i]=c->req[i];
    if(c->name_set&&c->name[0])snprintf(t.name,sizeof t.name,"%s",c->name);else if(c->param_count)default_name(a,t.name,sizeof t.name);else snprintf(t.name,sizeof t.name,"New task");
    if(out)*out=t;
    #define MISSING(text) do{if(why)snprintf(why,cap,"%s",text);return false;}while(0)
    if(!c->param_count)MISSING("Choose what changes.");
    if(!c->req_count)MISSING("Choose the requirements that must stay met.");
    if(!c->safer)MISSING("Say which direction is safer: it is your statement, the engine never guesses it.");
    char reason[400];if(!lab_task_fields_valid(&t,reason,sizeof reason)){if(why){snprintf(why,cap,"%s",reason);}return false;}
    LabResult r=lab_task_check(p,&t);if(r.code){if(why){snprintf(why,cap,"%s",r.message);}return false;}
    #undef MISSING
    return true;
}
LabResult lab_assistant_compose_check(LabApp *a,LabTask *task){
    char why[400];LabTask t={0};bool ok=as_compose_ready(a,&t,why,sizeof why);if(task)*task=t;
    LabResult r={.code=ok?LAB_OK:LAB_INVALID};snprintf(r.message,sizeof r.message,"%.190s",ok?"the task is complete":why);return r;
}
void lab_assistant_compose_from(LabApp *a,const LabTask *t,bool edit){
    struct LabAssistantUi *u=AS(a);if(!u){return;}as_compose_reset(a);AsCompose *c=cmp(a);u->view=LAB_ASSISTANT_COMPOSE;u->message[0]=0;
    const LabTaskVariable *v=&t->variable[0];c->param_count=v->count;for(unsigned i=0;i<v->count;i++)c->param[i]=v->parameter[i];
    c->sense=t->sense==LAB_TASK_REACH?AS_SENSE_REACH:t->sense==LAB_TASK_MINIMIZE?(t->target==LAB_TASK_OBJECTIVE_MASS?AS_SENSE_LIGHT:AS_SENSE_SMALL):AS_SENSE_LARGE;
    c->safer=v->safer==LAB_TASK_SAFER_DOWN?2:1;c->lo=v->lo;c->hi=v->hi;c->step=v->step;c->range_set=true;c->defaults_key=key_of(c);
    c->req_count=t->requirement_count;for(unsigned i=0;i<t->requirement_count;i++)c->req[i]=t->requirement[i];
    c->evaluations=t->max_evaluations;c->seconds=t->max_seconds;c->engine=t->engine;
    c->editing=edit?t->id:0;if(edit){snprintf(c->name,sizeof c->name,"%s",t->name);c->name_set=true;}
}
static void unique_name(LabApp *a,LabTask *t){
    const LabProject *p=lab_project(a->editor);char base[96];snprintf(base,sizeof base,"%.88s",t->name);
    for(unsigned n=2;n<100;n++){bool taken=false;for(size_t i=0;i<lab_task_count(p);i++){if(lab_task_at(p,i)->id!=t->id&&!strcmp(lab_task_at(p,i)->name,t->name)){taken=true;}}if(!taken){break;}snprintf(t->name,sizeof t->name,"%.80s (%u)",base,n);}
}
LabResult lab_assistant_delegate(LabApp *a){
    LabTask t;char why[400];
    if(!as_compose_ready(a,&t,why,sizeof why)){LabResult r={.code=LAB_INVALID};snprintf(r.message,sizeof r.message,"%.190s",why);as_say(a,r);return r;}
    unique_name(a,&t);LabResult r=lab_task_set(a->editor,&t);if(r.code){as_say(a,r);return r;}
    LabId id=r.id?r.id:t.id;lab_assistant_select_task(a,id);
    if(t.engine==LAB_TASK_ENGINE_LOCAL){LabResult run=lab_assistant_run(a,id);if(run.code){LabResult says=run;snprintf(says.message,sizeof says.message,"The task is saved but did not start: %.150s",run.message);as_say(a,says);return says;}}
    as_compose_reset(a);return (LabResult){.code=LAB_OK,.id=id,.message="task delegated"};
}

/* ---------- the pieces ---------- */
static void chip(LabTree *t,const char *id,unsigned idx,const char *label,unsigned flags,bool chevron,float max){
    LabRole role=(flags&LAB_NODE_DISABLED)?LAB_ROLE_DISABLED:(flags&LAB_NODE_DASHED)?LAB_ROLE_MUTED:LAB_ROLE_TEXT;
    lab_open(t,(LabNodeSpec){.id=id,.idx=idx,.axis=LAB_LAY_ROW,.w=LAB_FIT_MAX(max),.h=px(lab_design()->h_compact),.padx=12,.gap=6,.cross=LAB_CROSS_CENTER,.paint=LAB_PAINT_CHIP,.flags=flags|LAB_NODE_INTERACTIVE,.label=label,.tooltip=label});
    lab_leaf(t,(LabNodeSpec){.text=label,.ts={.size=lab_design()->t_caption,.weight=LAB_WEIGHT_MEDIUM,.role=role,.min_chars=6}});
    if(chevron)lab_leaf(t,(LabNodeSpec){.icon=LAB_ICON_DOWN,.icon_size=12,.ts={.role=LAB_ROLE_MUTED}});
    lab_close(t);
}
static void word(LabTree *t,const char *text){lab_leaf(t,(LabNodeSpec){.text=text,.ts={.size=lab_design()->t_body,.role=LAB_ROLE_TEXT,.min_chars=2}});}
static void field(LabTree *t,unsigned field_id,double value,const char *unit,float w){
    lab_leaf(t,(LabNodeSpec){.id="field",.idx=field_id,.leaf=LAB_LEAF_FIELD,.field_id=field_id,.quantity=lab_tree_alloc_double(t,value),.unit=unit,.w=px(w),.h=px(lab_design()->h_control)});
}
static LabOverflow wrap=LAB_TEXT_WRAP;
static void caption(LabTree *t,const char *text,LabRole role){lab_leaf(t,(LabNodeSpec){.text=text,.ts={.size=lab_design()->t_caption,.role=role,.overflow=wrap}});}
static void line(LabTree *t,const char *id){lab_open(t,(LabNodeSpec){.id=id,.axis=LAB_LAY_ROW,.gap=8,.cross=LAB_CROSS_CENTER});}

/* ---------- the sentence in the chapter ---------- */
void as_compose_declare(LabApp *a,float width,bool compact){
    LabTree *t=a->tree;AsCompose *c=cmp(a);const LabProject *p=lab_project(a->editor);struct LabAssistantUi *u=AS(a);suggest(a);(void)width;
    if(!compact)lab_leaf(t,(LabNodeSpec){.id="asked",.text=c->editing?"WHAT YOU ASK · EDITING A TASK THAT HAS NOT RUN":"WHAT YOU ASK",.ts=lab_kit_text_style(lab_design()->t_caption,true,LAB_ROLE_MUTED)});
    lab_open(t,(LabNodeSpec){.id="sentence",.axis=LAB_LAY_COLUMN,.w=LAB_FILL,.pad=compact?12:16,.gap=compact?8:12,.paint=LAB_PAINT_CARD});
    char names[128]="";size_t n=0;LabUnitKind kind=LAB_LENGTH;
    for(unsigned i=0;i<c->param_count;i++){const LabParameter *pa=lab_parameter(p,c->param[i]);if(i==0&&pa){kind=pa->kind;}n+=(size_t)snprintf(names+n,sizeof names-n,"%s%s",i?", ":"",pa?pa->name:"(missing)");}
    line(t,"l-make");word(t,"Make");chip(t,"pick-params",0,c->param_count?names:"what changes",c->param_count?0:LAB_NODE_DASHED,true,300);chip(t,"pick-sense",0,sense_word(c->sense),0,true,260);lab_close(t);
    line(t,"l-reqs");word(t,"so that");
    char label[160];if(c->req_count)snprintf(label,sizeof label,"%u requirement%s",c->req_count,c->req_count==1?"":"s");else snprintf(label,sizeof label,"the requirements");
    if(c->req_count){lab_close(t);lab_open(t,(LabNodeSpec){.id="reqs",.axis=LAB_LAY_COLUMN,.gap=4,.pad_l=0});
        for(unsigned i=0;i<c->req_count;i++){const LabRequirement *r=lab_requirement(p,c->req[i]);LabRequirementOutcome o;LabVerdict v=r&&!lab_hub_evaluate(a,r,0,false,&o).code?o.verdict:LAB_VERDICT_NOT_EVALUATED;
            lab_open(t,(LabNodeSpec){.id="req",.idx=i,.axis=LAB_LAY_ROW,.h=px(lab_design()->h_compact),.padx=8,.gap=8,.cross=LAB_CROSS_CENTER,.paint=LAB_PAINT_ROW});
            lab_kit_verdict(t,"v",i,v==LAB_VERDICT_MEETS?LAB_LOOK_MEETS:v==LAB_VERDICT_FAILS?LAB_LOOK_FAILS:v==LAB_VERDICT_UNDETERMINED?LAB_LOOK_UNDETERMINED:LAB_LOOK_NOT_EVALUATED,NULL);
            lab_leaf(t,(LabNodeSpec){.text=r?r->name:"(requirement no longer exists)",.w=LAB_GROW(1),.ts={.size=lab_design()->t_body,.role=LAB_ROLE_TEXT,.min_chars=8}});
            lab_kit_icon_button(t,"req-remove",i,LAB_ICON_CLOSE,"Remove this requirement",0);lab_close(t);}
        line(t,"l-more");word(t,"stay met.");if(c->req_count<AS_REQUESTS){chip(t,"pick-reqs",0,"+ requirement",0,false,200);}lab_close(t);lab_close(t);
    }else{chip(t,"pick-reqs",0,label,LAB_NODE_DASHED,true,300);word(t,"stay met.");lab_close(t);}
    bool mass=false;for(unsigned i=0;i<c->req_count;i++){const LabRequirement *r=lab_requirement(p,c->req[i]);if(r&&r->quantity==LAB_REQ_MASS)mass=true;}
    if(c->param_count&&(!compact||c->details)){
        bool narrow=width<640;
        line(t,"l-range");word(t,"Between");field(t,AS_FIELD_LO,c->lo,unit_of(kind),narrow?96:112);if(narrow){lab_close(t);line(t,"l-range2");}word(t,"and");field(t,AS_FIELD_HI,c->hi,unit_of(kind),narrow?96:112);
        word(t,"in steps of");field(t,AS_FIELD_STEP,c->step,unit_of(kind),narrow?96:112);lab_close(t);
        if(!compact)caption(t,c->range_set?"The range and the step are yours. Every candidate is on this grid: the step is the precision you ask for.":"Suggested from the current value. Every candidate is on this grid: the step is the precision you ask for, so edit it.",LAB_ROLE_MUTED);
    }
    line(t,"l-safer");word(t,"A");chip(t,"pick-safer",0,c->safer==1?"larger":c->safer==2?"smaller":"larger or smaller?",c->safer?0:LAB_NODE_DASHED,true,220);word(t,"value is safer for these requirements.");lab_close(t);
    if(!compact)caption(t,c->safer?"This is your statement. The search assumes the requirements do not get harder to meet in that direction, and every answer repeats it.":"You state it; it is never guessed. The search relies on it, and every answer repeats it.",LAB_ROLE_MUTED);
    static const char mass_note[]="A mass limit can get harder to meet in the safer direction: the run checks the assumption on the points it evaluates and says so if the evidence contradicts it.";
    if(mass&&!compact)caption(t,mass_note,LAB_ROLE_WARNING);
    else if(mass)lab_leaf(t,(LabNodeSpec){.id="mass-note",.text="A mass limit: the safer direction is checked",.tooltip=mass_note,.ts={.size=lab_design()->t_caption,.role=LAB_ROLE_WARNING,.min_chars=8}});
    if(!compact||c->details){line(t,"l-budget");word(t,"Try at most");field(t,AS_FIELD_EVALUATIONS,c->evaluations,"",76);word(t,"points, for no longer than");field(t,AS_FIELD_SECONDS,c->seconds,"s",104);lab_close(t);}
    if(!compact)caption(t,"A time of 0 means no time limit.",LAB_ROLE_MUTED);
    lab_open(t,(LabNodeSpec){.id="details",.axis=LAB_LAY_ROW,.h=px(32),.gap=6,.cross=LAB_CROSS_CENTER,.paint=LAB_PAINT_ROW,.flags=LAB_NODE_INTERACTIVE,.label="Details",.tooltip=compact?"The range and its step, the budget, the name, the workers":NULL});
    lab_leaf(t,(LabNodeSpec){.icon=c->details?LAB_ICON_DOWN:LAB_ICON_CHEVRON,.icon_size=12,.ts={.role=LAB_ROLE_MUTED}});lab_leaf(t,(LabNodeSpec){.text="Details",.ts={.size=lab_design()->t_body,.role=LAB_ROLE_TEXT}});
    if(!compact)lab_leaf(t,(LabNodeSpec){.text="name, workers",.w=LAB_GROW(1),.ts={.size=lab_design()->t_caption,.role=LAB_ROLE_MUTED,.align=LAB_TEXT_RIGHT,.min_chars=4}});lab_close(t);
    if(c->details){char nm[96];if(c->name_set)snprintf(nm,sizeof nm,"%s",c->name);else default_name(a,nm,sizeof nm);
        lab_model_field_row(t,AS_FIELD_NAME,0,"Name",nm,200);lab_model_quantity_row(t,AS_FIELD_WORKERS,compact?"Workers":"Workers of one point",c->workers,"",132);
        if(!compact)caption(t,"Workers solve the load cases of one point side by side (1 to 4). They never change what is decided, only how fast; each solve already uses every core and its own memory.",LAB_ROLE_MUTED);}
    LabTask task;char why[400];bool ready=as_compose_ready(a,&task,why,sizeof why);
    if(!ready&&c->param_count&&c->req_count&&c->safer&&!compact)lab_kit_banner(t,"refused",LAB_BANNER_WARNING,"The core would not accept this task",why);
    if(u->message[0]&&!compact)lab_kit_banner(t,"message",LAB_BANNER_WARNING,"Not done",u->message);
    lab_close(t);
    lab_open(t,(LabNodeSpec){.id="bar",.axis=LAB_LAY_ROW,.w=LAB_FILL,.gap=12,.cross=LAB_CROSS_CENTER});
    if(compact){const char *said=u->message[0]?u->message:ready?"":why;   /* one line: what is missing, or the core's refusal in its words (in full in the tooltip) */
        lab_leaf(t,(LabNodeSpec){.id="runs-on",.text=said,.tooltip=said[0]?said:NULL,.w=LAB_GROW(1),.ts={.size=lab_design()->t_caption,.role=LAB_ROLE_WARNING,.min_chars=8}});}
    else lab_leaf(t,(LabNodeSpec){.id="runs-on",.text=ready?(c->engine==LAB_TASK_ENGINE_EXTERNAL?"Waits for an agent to take it over.":"Starts at once on this Mac: deterministic engine, no AI."):why,.w=LAB_GROW(1),.ts={.size=lab_design()->t_caption,.role=ready?LAB_ROLE_MUTED:LAB_ROLE_WARNING,.overflow=wrap,.max_lines=3}});
    lab_kit_button(t,"compose-cancel",0,"Cancel",LAB_ICON_NONE,LAB_BUTTON_SECONDARY,0,LAB_FIT);
    lab_kit_button(t,"delegate",0,"Delegate",LAB_ICON_NONE,LAB_BUTTON_PRIMARY,ready?0:LAB_NODE_DISABLED,LAB_FIT);
    lab_close(t);
}
void as_compose_after_run(LabApp *a){
    LabTree *t=a->tree;AsCompose *c=cmp(a);struct LabAssistantUi *u=AS(a);unsigned i;double v;char text[96];
    if(lab_clicked(t,"pick-params"))lab_ui_overlay_open(&a->ui,lab_id("pick-params"),LAB_LAYER_POPOVER,false);
    if(lab_clicked(t,"pick-sense"))lab_ui_overlay_open(&a->ui,lab_id("pick-sense"),LAB_LAYER_POPOVER,false);
    if(lab_clicked(t,"pick-reqs"))lab_ui_overlay_open(&a->ui,lab_id("pick-reqs"),LAB_LAYER_POPOVER,false);
    if(lab_clicked(t,"pick-safer"))lab_ui_overlay_open(&a->ui,lab_id("pick-safer"),LAB_LAYER_POPOVER,false);
    if(lab_clicked_idx(t,"req-remove",&i)&&i<c->req_count){memmove(c->req+i,c->req+i+1,(c->req_count-i-1)*sizeof *c->req);c->req_count--;}
    if(lab_quantity_result(t,AS_FIELD_LO,&v)){c->lo=v;c->range_set=true;}
    if(lab_quantity_result(t,AS_FIELD_HI,&v)){c->hi=v;c->range_set=true;}
    if(lab_quantity_result(t,AS_FIELD_STEP,&v)){c->step=v;c->range_set=true;}
    if(lab_quantity_result(t,AS_FIELD_EVALUATIONS,&v))c->evaluations=floor(v+.5);
    if(lab_quantity_result(t,AS_FIELD_SECONDS,&v))c->seconds=v;
    if(lab_quantity_result(t,AS_FIELD_WORKERS,&v))c->workers=fmax(1,fmin(4,floor(v+.5)));
    if(lab_field_result(t,AS_FIELD_NAME,text,sizeof text)){snprintf(c->name,sizeof c->name,"%s",text);c->name_set=text[0]!=0;}
    if(lab_clicked(t,"details"))c->details=!c->details;
    if(lab_clicked(t,"delegate"))(void)lab_assistant_delegate(a);
    if(lab_clicked(t,"compose-cancel")){u->message[0]=0;as_compose_reset(a);u->view=u->row_count?LAB_ASSISTANT_TASK:LAB_ASSISTANT_NONE;if(u->row_count)u->task=u->rows[0].id;}
}

/* ---------- the menus of the sentence ---------- */
/* ui6: a row of a menu says its choice; a value it shows (a parameter's part and size) is data, what a choice means is its tooltip */
static void item(LabTree *t,const char *id,unsigned idx,const char *label,const char *detail,const char *tooltip,bool on){
    lab_open(t,(LabNodeSpec){.id=id,.idx=idx,.axis=LAB_LAY_ROW,.h=px(32),.padx=10,.gap=10,.cross=LAB_CROSS_CENTER,.paint=LAB_PAINT_ROW,.flags=LAB_NODE_INTERACTIVE|(on?LAB_NODE_SELECTED:0),.label=label,.tooltip=tooltip});
    if(on)lab_leaf(t,(LabNodeSpec){.icon=LAB_ICON_CHECK,.icon_size=14,.ts={.role=LAB_ROLE_ACCENT}});else lab_leaf(t,(LabNodeSpec){.w=px(14),.h=px(14),.flags=LAB_NODE_DECORATION});
    lab_leaf(t,(LabNodeSpec){.text=label,.w=LAB_GROW(1),.ts={.size=lab_design()->t_body,.role=LAB_ROLE_TEXT,.min_chars=6}});
    if(detail&&*detail)lab_leaf(t,(LabNodeSpec){.text=detail,.w=LAB_FIT_MAX(180),.ts={.size=lab_design()->t_caption,.role=LAB_ROLE_MUTED,.min_chars=4,.align=LAB_TEXT_RIGHT}});
    lab_close(t);
}
void as_compose_overlays(LabApp *a){
    LabTree *t=a->overlay_tree;LabRect anchor;const LabProject *p=lab_project(a->editor);AsCompose *c=cmp(a);
    if(lab_node_rect_named(a->tree,"pick-params",0,&anchor)&&lab_kit_popover_begin(t,&a->ui,"pick-params",anchor,LAB_PLACE_BELOW,400)){
        lab_kit_section_title(t,"WHAT CHANGES, TOGETHER");
        lab_open(t,(LabNodeSpec){.id="all",.axis=LAB_LAY_COLUMN,.h=((LabSize){LAB_SZ_FIT,0,0,320}),.gap=2,.flags=LAB_NODE_SCROLL_Y});
        LabUnitKind first=LAB_LENGTH;if(c->param_count){const LabParameter *f=lab_parameter(p,c->param[0]);if(f)first=f->kind;}
        unsigned shown=0;
        for(size_t i=0;i<lab_parameter_count(p)&&shown<AS_PARAMETERS;i++){
            const LabParameter *pa=lab_parameter_at(p,i);if(c->param_count&&pa->kind!=first)continue;
            bool on=false;for(unsigned k=0;k<c->param_count;k++)on|=c->param[k]==pa->id;
            double v;char detail[96]="",val[40];const LabEntity *part=lab_entity(p,pa->part);
            if(parameter_si(p,pa->id,&v)){lab_ui_number(val,sizeof val,pa->kind==LAB_LENGTH?LAB_FQ_LENGTH:pa->kind==LAB_ANGLE?LAB_FQ_ANGLE:LAB_FQ_FACTOR,v,-1);snprintf(detail,sizeof detail,"%.40s · %s",part?part->name:"",val);}
            item(t,"param",(unsigned)i,pa->name,detail,"What you choose takes one value together (the wall: tw and tf); up to four parameters of one kind",on);shown++;
        }
        if(!shown)lab_leaf(t,(LabNodeSpec){.text="No parameters yet",.tooltip="A dimension is a parameter: add one in the text or in Model",.ts={.size=lab_design()->t_body,.role=LAB_ROLE_MUTED,.min_chars=6}});
        lab_close(t);
        lab_kit_popover_end(t);
    }
    if(lab_node_rect_named(a->tree,"pick-sense",0,&anchor)&&lab_kit_popover_begin(t,&a->ui,"pick-sense",anchor,LAB_PLACE_BELOW,360)){
        lab_kit_section_title(t,"MAKE IT");
        for(unsigned s=0;s<AS_SENSES;s++)item(t,"sense",s,sense_word(s),"",sense_detail(s),s==c->sense);
        lab_kit_popover_end(t);
    }
    if(lab_node_rect_named(a->tree,"pick-reqs",0,&anchor)&&lab_kit_popover_begin(t,&a->ui,"pick-reqs",anchor,LAB_PLACE_BELOW,440)){
        lab_kit_section_title(t,"REQUIREMENTS THAT MUST STAY MET");
        lab_open(t,(LabNodeSpec){.id="all",.axis=LAB_LAY_COLUMN,.h=((LabSize){LAB_SZ_FIT,0,0,320}),.gap=2,.flags=LAB_NODE_SCROLL_Y});
        for(size_t i=0;i<lab_requirement_count(p);i++){
            const LabRequirement *r=lab_requirement_at(p,i);bool on=false;for(unsigned k=0;k<c->req_count;k++)on|=c->req[k]==r->id;
            LabRequirementOutcome o;LabVerdict v=!lab_hub_evaluate(a,r,0,false,&o).code?o.verdict:LAB_VERDICT_NOT_EVALUATED;
            lab_open(t,(LabNodeSpec){.id="req",.idx=(unsigned)i,.axis=LAB_LAY_ROW,.h=px(32),.padx=10,.gap=10,.cross=LAB_CROSS_CENTER,.paint=LAB_PAINT_ROW,.flags=LAB_NODE_INTERACTIVE|(on?LAB_NODE_SELECTED:0),.label=r->name,
                .tooltip="Every requirement that is not a mass links the study that carries its evidence: one solve is never a verdict"});
            if(on)lab_leaf(t,(LabNodeSpec){.icon=LAB_ICON_CHECK,.icon_size=14,.ts={.role=LAB_ROLE_ACCENT}});else lab_leaf(t,(LabNodeSpec){.w=px(14),.h=px(14),.flags=LAB_NODE_DECORATION});
            lab_kit_verdict(t,"v",(unsigned)i,v==LAB_VERDICT_MEETS?LAB_LOOK_MEETS:v==LAB_VERDICT_FAILS?LAB_LOOK_FAILS:v==LAB_VERDICT_UNDETERMINED?LAB_LOOK_UNDETERMINED:LAB_LOOK_NOT_EVALUATED,NULL);
            lab_leaf(t,(LabNodeSpec){.text=r->name,.w=LAB_GROW(1),.ts={.size=lab_design()->t_body,.role=LAB_ROLE_TEXT,.min_chars=8}});lab_close(t);
        }
        if(!lab_requirement_count(p))lab_leaf(t,(LabNodeSpec){.text="No requirements yet",.tooltip="A question's limit is a requirement: an ask line of the text, or Study",.ts={.size=lab_design()->t_body,.role=LAB_ROLE_MUTED,.min_chars=6}});
        lab_close(t);
        lab_kit_popover_end(t);
    }
    if(lab_node_rect_named(a->tree,"pick-safer",0,&anchor)&&lab_kit_popover_begin(t,&a->ui,"pick-safer",anchor,LAB_PLACE_BELOW,360)){
        lab_kit_section_title(t,"SAFER WHEN THE VALUE IS");
        item(t,"safer",1,"larger","",  "A thicker wall, a larger section. It is your statement: it cannot be read from the objective",c->safer==1);
        item(t,"safer",2,"smaller","","A shorter member, a lighter load path. It is your statement: it cannot be read from the objective",c->safer==2);
        lab_kit_popover_end(t);
    }
}
void as_compose_overlays_after(LabApp *a){
    LabTree *t=a->overlay_tree;AsCompose *c=cmp(a);const LabProject *p=lab_project(a->editor);unsigned i;
    if(lab_clicked_idx(t,"param",&i)&&i<lab_parameter_count(p)){
        const LabParameter *pa=lab_parameter_at(p,i);unsigned at=c->param_count;for(unsigned k=0;k<c->param_count;k++)if(c->param[k]==pa->id)at=k;
        LabId was_first=c->param_count?c->param[0]:0;
        if(at<c->param_count){memmove(c->param+at,c->param+at+1,(c->param_count-at-1)*sizeof *c->param);c->param_count--;}
        else if(c->param_count<LAB_TASK_VARIABLE_PARAMETERS)c->param[c->param_count++]=pa->id;
        if((c->param_count?c->param[0]:0)!=was_first)c->range_set=false;
    }
    if(lab_clicked_idx(t,"sense",&i)&&i<AS_SENSES){c->sense=i;lab_ui_overlay_close(&a->ui,lab_id("pick-sense"));}
    if(lab_clicked_idx(t,"req",&i)&&i<lab_requirement_count(p)){
        LabId id=lab_requirement_at(p,i)->id;unsigned at=c->req_count;for(unsigned k=0;k<c->req_count;k++)if(c->req[k]==id)at=k;
        if(at<c->req_count){memmove(c->req+at,c->req+at+1,(c->req_count-at-1)*sizeof *c->req);c->req_count--;}else if(c->req_count<AS_REQUESTS)c->req[c->req_count++]=id;
    }
    if(lab_clicked_idx(t,"safer",&i)&&(i==1||i==2)){c->safer=i;lab_ui_overlay_close(&a->ui,lab_id("pick-safer"));}
}
