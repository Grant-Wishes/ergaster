#include "app.h"
#include "questions.h"
#include "lab/idealization.h"
LabVerdictLook lab_look_of(LabVerdict v);
#include <ctype.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* The Study chapter (A of the brief, wireframe A3): the questions as chips under the toolbar, the part in the middle with what is set drawn on it and what is missing drawn as a ghost, the assumptions
   as a few compact rows in the inspector (Details holds the rest), a path bar whose one primary action is the next step, and the run in the background with its progress and its cancel. Declared with
   the layout engine; the records are the ones of the project, changed only through the functions of questions.c (one undo step each), so the console, the agent and undo stay in agreement.
   Structural studies (static, modal, linear buckling, nonlinear path) are here. Mechanics, thermal and fluid studies are still the hosted editors, reached from "Other analyses". */
enum { Q_MAX=64 };
enum { ROW_NONE,ROW_MATERIAL,ROW_SUPPORT,ROW_LOAD,ROW_LIMIT,ROW_MESH };
enum { F_LIMIT=9301,F_FORCE=9302,F_MESH=9303,F_TOLERANCE=9304,F_ITERATIONS=9305,F_MODES=9306,F_LEVELS=9307,F_FIRST=9308,F_RATIO=9309 };
enum { NOTE_MATERIAL=1,NOTE_SUPPORT,NOTE_LOAD,NOTE_GHOST_LOAD,NOTE_GHOST_SUPPORT };
struct LabStudyUi {
    LabId question,framed,ask_part;unsigned row;bool details,open_ask,away;
    LabQuestion list[Q_MAX];size_t count,shown;
    LabAnnotations notes;unsigned hovered_note,selected_note;LabRect viewport;
    char message[200];
};
static LabSize px(float v){return LAB_PX(v);}
static float chips_h(void){return lab_design()->h_control+16;}
bool lab_study_init(LabApp *a){a->study=calloc(1,sizeof *a->study);return a->study!=NULL;}
void lab_study_destroy(LabApp *a){free(a->study);a->study=NULL;}
/* The Study chapter is the new surface for structural studies; the other physics keep their editors. */
bool lab_study_active(const LabApp *a){return a->study&&a->hub&&a->cad_mode&&a->workspace==LAB_WORKSPACE_SIMULATE&&a->structural_panel&&!a->fluid_panel&&!a->thermal_panel;}
/* The strip of the Model chapter asks for a question: Study opens with the menu of kinds already open. */
void lab_study_ask(LabApp *a){if(a->study)a->study->open_ask=true;}
void lab_study_open_row(LabApp *a,unsigned row){if(a->study)a->study->row=row;}
LabId lab_study_selected(const LabApp *a){return a->study?a->study->question:0;}
void lab_study_select(LabApp *a,LabId question){if(a->study)a->study->question=question;if(a->study){a->study->row=ROW_NONE;a->study->message[0]=0;}}

/* ---------- words ---------- */
static const char *state_word(const LabQuestion *q){
    if(q->active)return "Running";
    if(q->judged&&q->has_result)return lab_verdict_name(q->verdict);
    if(q->stale)return "Out of date";
    if(q->has_result)return "Solved, no limit set";
    switch(q->step){case LAB_STEP_MATERIAL:return "Material missing";case LAB_STEP_SUPPORT:return "Support missing";case LAB_STEP_LOAD:return "Load missing";default:return "Ready to run";}
}
static LabVerdictLook look_of(LabVerdict v){return v==LAB_VERDICT_MEETS?LAB_LOOK_MEETS:v==LAB_VERDICT_FAILS?LAB_LOOK_FAILS:v==LAB_VERDICT_UNDETERMINED?LAB_LOOK_UNDETERMINED:LAB_LOOK_NOT_EVALUATED;}
LabVerdictLook lab_look_of(LabVerdict v){return look_of(v);}
static void glyph_for(LabTree *t,const char *id,unsigned idx,const LabQuestion *q){
    /* the chip speaks in shapes: a verdict of the core when there is one, else the work state; green appears only inside a verdict that is met */
    if(q->active){lab_kit_state_glyph(t,id,idx,LAB_STATE_RUNNING);return;}
    if(q->judged&&q->has_result){lab_kit_verdict(t,id,idx,look_of(q->verdict),NULL);return;}
    if(q->stale){lab_kit_state_glyph(t,id,idx,LAB_STATE_WARNING);return;}
    lab_kit_state_glyph(t,id,idx,q->has_result||q->step==LAB_STEP_RUN?LAB_STATE_READY:LAB_STATE_NOT_SET);
}
static const char *axis_name(unsigned axis,bool negative,char out[4]){out[0]=negative?'-':'+';out[1]=(char)('X'+axis);out[2]=0;return out;}

/* ---------- the question list ---------- */
static const LabQuestion *selected(struct LabStudyUi *st){for(size_t i=0;i<st->count;i++)if(st->list[i].study==st->question)return &st->list[i];return NULL;}
static void gather(LabApp *a){
    struct LabStudyUi *st=a->study;st->count=lab_questions(a,st->list,Q_MAX);
    if(!selected(st)){st->question=st->count?st->list[0].study:0;st->row=ROW_NONE;}
}
static float chip_width(const LabQuestion *q){const LabDesign *d=lab_design();return fminf(240,ceilf(lab_font_width_w(LAB_FONT_UI,q->name,d->t_caption,LAB_WEIGHT_MEDIUM)+12*2+14+6));}
/* How many chips fit before the menu: greedy in the order of the list (attention first), the selected question always among them. */
static size_t fit_chips(struct LabStudyUi *st,float avail,size_t *order){
    size_t n=0;float used=0;const float gap=8;
    for(size_t i=0;i<st->count;i++){float w=chip_width(&st->list[i])+gap;if(used+w>avail&&n>0)break;used+=w;order[n++]=i;}
    if(n<st->count){   /* the selected question must not hide in the menu */
        bool seen=false;for(size_t k=0;k<n;k++)if(st->list[order[k]].study==st->question)seen=true;
        if(!seen){for(size_t i=0;i<st->count;i++)if(st->list[i].study==st->question)order[n?n-1:0]=i;if(!n)n=1;}
    }
    return n;
}
static void question_chip(LabTree *t,unsigned idx,const LabQuestion *q,bool is_selected){
    char tip[160];snprintf(tip,sizeof tip,"%s · %s",q->name,state_word(q));
    lab_open(t,(LabNodeSpec){.id="question",.idx=idx,.axis=LAB_LAY_ROW,.w=LAB_FIT_MAX(240),.h=px(lab_design()->h_compact),.padx=12,.gap=6,.cross=LAB_CROSS_CENTER,.paint=LAB_PAINT_CHIP,.flags=LAB_NODE_INTERACTIVE|(is_selected?LAB_NODE_SELECTED:0),.label=q->name,.tooltip=tip});
    glyph_for(t,"state",idx,q);
    lab_leaf(t,(LabNodeSpec){.text=q->name,.ts={.size=lab_design()->t_caption,.weight=LAB_WEIGHT_MEDIUM,.role=is_selected?LAB_ROLE_ACCENT:LAB_ROLE_TEXT,.min_chars=6}});
    lab_close(t);
}
static void chips_bar(LabApp *a,LabRect window){
    LabTree *t=a->tree;struct LabStudyUi *st=a->study;const LabDesign *d=lab_design();
    float fixed=ceilf(lab_font_width_w(LAB_FONT_UI,"+ Ask a question",d->t_caption,LAB_WEIGHT_MEDIUM)+24)+8+ceilf(lab_font_width_w(LAB_FONT_UI,"Other analyses",d->t_caption,LAB_WEIGHT_MEDIUM)+24+18)+8+ceilf(lab_font_width_w(LAB_FONT_UI,"99 more",d->t_caption,LAB_WEIGHT_MEDIUM)+24+18)+8;
    size_t order[Q_MAX];size_t shown=fit_chips(st,fmaxf(0,window.w-24-fixed),order);st->shown=shown;
    lab_open(t,(LabNodeSpec){.id="chips",.axis=LAB_LAY_ROW,.h=px(chips_h()),.padx=12,.pady=8,.gap=8,.cross=LAB_CROSS_CENTER,.paint=LAB_PAINT_SECONDARY});
    for(size_t k=0;k<shown;k++){size_t i=order[k];question_chip(t,(unsigned)i,&st->list[i],st->list[i].study==st->question);}
    if(shown<st->count){char more[32];snprintf(more,sizeof more,"%zu more",st->count-shown);lab_kit_chip(t,"more",0,more,0,true);}
    lab_kit_chip(t,"ask",0,"+ Ask a question",LAB_NODE_DASHED,false);
    lab_kit_spacer(t,1);
    lab_kit_chip(t,"other",0,"Other analyses",0,true);
    lab_close(t);
    lab_kit_hairline(t,false);
}

/* ---------- the rows of the assumptions ---------- */
static LabId load_anchor_axis_force(const LabProject *p,LabId study,unsigned *axis,bool *negative){
    double v[3];double m=lab_question_force(p,study,v);if(!(m>0))return 0;
    unsigned best=0;for(unsigned k=1;k<3;k++)if(fabs(v[k])>fabs(v[best]))best=k;*axis=best;*negative=v[best]<0;return 1;
}
static void material_value(const LabProject *p,const LabQuestion *q,char *out,size_t cap){if(q->step==LAB_STEP_MATERIAL){snprintf(out,cap,"Not set");return;}char n[LAB_NAME_CAP];lab_question_material_name(p,q->material,n,sizeof n);snprintf(out,cap,"%.60s",n);}
static void support_value(LabApp *a,const LabQuestion *q,char *out,size_t cap){
    if(!q->supports){snprintf(out,cap,"Not set");return;}
    LabAnchor an;if(lab_question_support_anchor(a,q->study,&an)&&an.valid){double along=0;unsigned axis=an.axis;along=axis==0?an.normal.x:axis==1?an.normal.y:an.normal.z;snprintf(out,cap,"Fixed · %s face",along>0?"end":along<0?"start":"selected");}else snprintf(out,cap,"Fixed");
}
static void load_value(LabApp *a,const LabQuestion *q,char *out,size_t cap){
    const LabProject *p=lab_project(a->editor);if(!q->loads){snprintf(out,cap,"Not set");return;}
    double v[3];double m=lab_question_force(p,q->study,v);if(!(m>0)){snprintf(out,cap,"%u load%s",q->loads,q->loads==1?"":"s");return;}
    char force[32],dir[4];unsigned axis=0;bool neg=false;load_anchor_axis_force(p,q->study,&axis,&neg);lab_ui_number(force,sizeof force,LAB_FQ_FORCE,m,-1);snprintf(out,cap,"%s · %s",force,axis_name(axis,neg,dir));
}
static void limit_value(LabApp *a,const LabQuestion *q,char *out,size_t cap){
    const LabProject *p=lab_project(a->editor);const LabRequirement *r=lab_question_requirement(p,q->study,NULL);if(!r){snprintf(out,cap,q->kind==LAB_Q_NONLINEAR?"None for a path":"Not set");return;}
    double limit;if(lab_requirement_limit(p,r,&limit).code){snprintf(out,cap,"Not available");return;}
    char n[48];lab_ui_number(n,sizeof n,lab_requirement_format_kind(r->quantity),limit,-1);snprintf(out,cap,"%s %s",r->sense==LAB_REQ_AT_LEAST?"≥":"≤",n);
}
static void mesh_value(LabApp *a,const LabQuestion *q,char *out,size_t cap){const LabStructuralStudy *s=lab_structural_study(lab_project(a->editor),q->study);char n[32];lab_ui_number(n,sizeof n,LAB_FQ_LENGTH,s?s->size:0,-1);snprintf(out,cap,"%s elements",n);}
static void details_toggle(LabApp *a){
    LabTree *t=a->tree;
    lab_open(t,(LabNodeSpec){.id="details",.axis=LAB_LAY_ROW,.h=px(32),.gap=6,.cross=LAB_CROSS_CENTER,.paint=LAB_PAINT_ROW,.flags=LAB_NODE_INTERACTIVE,.label="Details"});
    lab_leaf(t,(LabNodeSpec){.icon=a->study->details?LAB_ICON_DOWN:LAB_ICON_CHEVRON,.icon_size=12,.ts={.role=LAB_ROLE_MUTED}});
    lab_leaf(t,(LabNodeSpec){.text="Details",.ts={.size=lab_design()->t_body,.role=LAB_ROLE_TEXT}});
    lab_leaf(t,(LabNodeSpec){.text="solver, tolerances, convergence study",.w=LAB_GROW(1),.ts={.size=lab_design()->t_caption,.role=LAB_ROLE_MUTED,.align=LAB_TEXT_RIGHT,.min_chars=4}});
    lab_close(t);
}
static void caption(LabTree *t,const char *text,LabRole role){lab_model_caption(t,text,role);}
static void material_editor(LabApp *a,const LabQuestion *q){
    LabTree *t=a->tree;const LabProject *p=lab_project(a->editor);
    lab_kit_card_begin(t,"editor",ROW_MATERIAL,LAB_FILL,false,0);
    for(size_t i=0;i<lab_structural_material_count(p)&&i<8;i++){
        const LabStructuralMaterial *sm=lab_structural_material_at(p,i);char name[LAB_NAME_CAP],young[32],poisson[24],detail[72];lab_question_material_name(p,sm->id,name,sizeof name);
        lab_ui_number(young,sizeof young,LAB_FQ_STRESS,sm->young,-1);lab_ui_number(poisson,sizeof poisson,LAB_FQ_FACTOR,sm->poisson,-1);snprintf(detail,sizeof detail,"E %s · ν %s",young,poisson);
        lab_model_list_row(t,"material",(unsigned)i,LAB_ICON_MATERIAL,name,detail,0,sm->id==q->material?LAB_NODE_SELECTED:0,LAB_ROLE_TEXT);
    }
    lab_open(t,(LabNodeSpec){.id="presets",.axis=LAB_LAY_ROW,.gap=6,.pad_t=4});
    lab_kit_button(t,"add-material",0,"Add steel",LAB_ICON_ADD,LAB_BUTTON_SECONDARY,LAB_KIT_COMPACT,LAB_FIT);
    lab_kit_button(t,"add-material",1,"Add aluminium",LAB_ICON_ADD,LAB_BUTTON_SECONDARY,LAB_KIT_COMPACT,LAB_FIT);
    lab_close(t);
    const LabStructuralMaterial *sm=lab_structural_material(p,q->material);if(sm&&*sm->provenance)caption(t,sm->provenance,LAB_ROLE_MUTED);
    lab_kit_card_end(t);
}
static void support_editor(LabApp *a,const LabQuestion *q){
    LabTree *t=a->tree;LabAnchor an;unsigned at=0;if(lab_question_support_anchor(a,q->study,&an)&&an.valid)at=(an.axis==0?an.normal.x:an.axis==1?an.normal.y:an.normal.z)>0?1:0;
    lab_kit_card_begin(t,"editor",ROW_SUPPORT,LAB_FILL,false,0);
    const char *ends[]={"Start face","End face"};lab_kit_segmented(t,"support-end",ends,2,q->supports?at:2,0,true);
    caption(t,"Fixed: the face does not move or turn. The load goes to the other end.",LAB_ROLE_MUTED);
    lab_kit_card_end(t);
}
static void load_editor(LabApp *a,const LabQuestion *q){
    LabTree *t=a->tree;const LabProject *p=lab_project(a->editor);
    lab_kit_card_begin(t,"editor",ROW_LOAD,LAB_FILL,false,0);
    if(!q->loads){caption(t,"No load yet. Click \"Set the load\" or the ghost arrow on the model.",LAB_ROLE_MUTED);}
    else{
        double v[3];double m=lab_question_force(p,q->study,v);
        if(m>0){lab_model_quantity_row(t,F_FORCE,"Force",m,"N",132);
            if(q->loads==1){unsigned axis=0;bool neg=false;load_anchor_axis_force(p,q->study,&axis,&neg);const char *dirs[]={"X","Y","Z"};lab_kit_segmented(t,"load-axis",dirs,3,axis,0,true);
                lab_open(t,(LabNodeSpec){.id="reverse-slot",.axis=LAB_LAY_ROW,.gap=6,.cross=LAB_CROSS_CENTER});lab_kit_chip(t,"load-sign",0,neg?"Pointing to −":"Pointing to +",0,false);lab_leaf(t,(LabNodeSpec){.text="click to reverse",.ts=lab_kit_caption(LAB_ROLE_MUTED)});lab_close(t);}
            else{char text[96];snprintf(text,sizeof text,"%u loads act together; the force scales them all.",q->loads);caption(t,text,LAB_ROLE_MUTED);}
        }else caption(t,"The loads of this question are pressures or tractions, not a force: edit them in the console.",LAB_ROLE_MUTED);
        if(q->kind==LAB_Q_BUCKLING)caption(t,"This is the reference load: the buckling factor multiplies it.",LAB_ROLE_MUTED);
    }
    lab_kit_card_end(t);
}
static void limit_editor(LabApp *a,const LabQuestion *q){
    LabTree *t=a->tree;const LabProject *p=lab_project(a->editor);const LabRequirement *r=lab_question_requirement(p,q->study,NULL);
    lab_kit_card_begin(t,"editor",ROW_LIMIT,LAB_FILL,false,0);
    if(q->kind==LAB_Q_NONLINEAR)caption(t,"The core judges no limit for a nonlinear path: the result shows how the path ended and what it reached.",LAB_ROLE_MUTED);
    else{
        double limit=0;if(r)(void)lab_requirement_limit(p,r,&limit);
        const char *label=q->kind==LAB_Q_STATIC?"At most (deflection)":q->kind==LAB_Q_MODAL?"At least (frequency)":"At least (factor)";const char *unit=q->kind==LAB_Q_STATIC?"m":q->kind==LAB_Q_MODAL?"Hz":"";
        lab_model_quantity_row(t,F_LIMIT,label,limit,unit,132);
        caption(t,q->kind==LAB_Q_STATIC?"The largest displacement of the part. The verdict says whether it is met, and how far the answer can be trusted.":q->kind==LAB_Q_MODAL?"The lowest natural frequency of the part.":"A multiplier of the reference load, from linear (eigenvalue) buckling of the perfect part.",LAB_ROLE_MUTED);
    }
    lab_kit_card_end(t);
}
static void mesh_editor(LabApp *a,const LabQuestion *q){
    LabTree *t=a->tree;const LabStructuralStudy *s=lab_structural_study(lab_project(a->editor),q->study);
    lab_kit_card_begin(t,"editor",ROW_MESH,LAB_FILL,false,0);
    lab_model_quantity_row(t,F_MESH,"Element size",s?s->size:0,"m",132);
    caption(t,"The convergence study refines from its own first size; this is the size of the single solve that draws the result.",LAB_ROLE_MUTED);
    lab_kit_card_end(t);
}
static void details_content(LabApp *a,const LabQuestion *q){
    LabTree *t=a->tree;const LabProject *p=lab_project(a->editor);const LabStructuralStudy *s=lab_structural_study(p,q->study);if(!s)return;
    lab_kit_row_value(t,"model",0,"Model",s->idealization==1?"Beam":s->idealization==2?"Shell":"Solid · tetrahedra",LAB_ROLE_TEXT);
    if(s->idealization){for(size_t i=0;i<lab_structural_idealization_count(p);i++){const LabStructuralIdealization *id=lab_structural_idealization_at(p,i);if(id->region!=q->region)continue;
        const LabStructuralSection *sec=lab_structural_section(p,id->section);if(sec){char w[32],h[32],line[96];lab_ui_number(w,sizeof w,LAB_FQ_LENGTH,sec->width,-1);lab_ui_number(h,sizeof h,LAB_FQ_LENGTH,sec->height,-1);snprintf(line,sizeof line,"%s × %s",w,h);lab_kit_row_value(t,"section",0,"Section",line,LAB_ROLE_TEXT);
            caption(t,sec->width_parameter?"The section follows the part's parameters.":"The section has literal dimensions: a variant that changes the part's parameters does not change it.",LAB_ROLE_MUTED);}break;}}
    lab_kit_section_title(t,"SOLVER");
    lab_model_quantity_row(t,F_TOLERANCE,"Tolerance",s->tolerance,"",132);lab_model_quantity_row(t,F_ITERATIONS,"Iterations",s->iterations,"",132);
    if(q->kind==LAB_Q_MODAL||q->kind==LAB_Q_BUCKLING)lab_model_quantity_row(t,F_MODES,"Modes",s->modes,"",132);
    const LabVerificationDefinition *v=lab_question_ladder(p,q->study);
    if(v){lab_kit_section_title(t,"CONVERGENCE STUDY");lab_model_quantity_row(t,F_LEVELS,"Levels",v->levels,"",132);lab_model_quantity_row(t,F_FIRST,"First element size",v->initial,"m",132);lab_model_quantity_row(t,F_RATIO,"Ratio between levels",v->ratio,"",132);
        char line[96];snprintf(line,sizeof line,"%s",v->name);lab_kit_row_value(t,"ladder-name",0,"Study",line,LAB_ROLE_MUTED);}
    else caption(t,"No convergence study: a single solve can never give a verdict, only a value.",LAB_ROLE_MUTED);
    const LabRequirement *r=lab_question_requirement(p,q->study,NULL);if(r){lab_kit_section_title(t,"LIMIT");lab_kit_row_value(t,"requirement",0,"Requirement",r->name,LAB_ROLE_TEXT);}
}

/* ---------- the run: progress and what happened ---------- */
static const char *job_word(LabJobKind kind){return kind==LAB_JOB_VERIFICATION?"Convergence study":kind==LAB_JOB_STRUCTURAL?"Field solve":"Solve";}
static void progress_card(LabApp *a,const LabQuestion *q){
    LabTree *t=a->tree;LabSolveInfo jobs[LAB_SOLVE_TABLE];size_t n=lab_hub_solves(a,jobs,LAB_SOLVE_TABLE);
    lab_kit_card_begin(t,"progress",0,LAB_FILL,false,0);
    lab_leaf(t,(LabNodeSpec){.text="Running in the background",.ts=lab_kit_text_style(lab_design()->t_body,true,LAB_ROLE_TEXT)});
    for(size_t i=0;i<n;i++){const LabSolveInfo *s=&jobs[i];if(s->question!=q->study||s->settled)continue;
        char line[128],a1[24],b1[24],time[32];lab_ui_number(time,sizeof time,LAB_FQ_TIME,s->elapsed,-1);
        if(s->state==LAB_JOB_QUEUED)snprintf(line,sizeof line,"%s · waiting",job_word(s->kind));
        else if(s->levels){lab_ui_count(a1,sizeof a1,s->level);lab_ui_count(b1,sizeof b1,s->levels);snprintf(line,sizeof line,"%s · level %s of %s · %s",job_word(s->kind),a1,b1,lab_progress_phase_name(s->phase));}
        else snprintf(line,sizeof line,"%s · %s",job_word(s->kind),lab_progress_phase_name(s->phase));
        lab_leaf(t,(LabNodeSpec){.id="job",.idx=(unsigned)i,.text=line,.ts={.size=lab_design()->t_caption,.role=LAB_ROLE_TEXT,.min_chars=8}});
        lab_kit_progress(t,"bar",(unsigned)i,s->fraction,LAB_FILL);
        lab_leaf(t,(LabNodeSpec){.id="elapsed",.idx=(unsigned)i,.text=time,.ts=lab_kit_caption(LAB_ROLE_MUTED)});
        if(s->stale)lab_kit_banner(t,"stale-job",LAB_BANNER_WARNING,"The model changed","This run began on an earlier version: its result will not apply to the model as it is now.");
    }
    lab_kit_button(t,"cancel",0,"Cancel",LAB_ICON_CLOSE,LAB_BUTTON_SECONDARY,0,LAB_FILL);
    lab_kit_card_end(t);
}

/* ---------- the inspector ---------- */
static void inspector(LabApp *a,float width){
    LabTree *t=a->tree;struct LabStudyUi *st=a->study;const LabProject *p=lab_project(a->editor);const LabQuestion *q=selected(st);
    lab_leaf(t,(LabNodeSpec){.id="rule",.w=px(1),.paint=LAB_PAINT_HAIRLINE,.flags=LAB_NODE_DECORATION});
    lab_open(t,(LabNodeSpec){.id="inspector",.axis=LAB_LAY_COLUMN,.w=px(width-1),.pad=16,.gap=8,.paint=LAB_PAINT_SURFACE,.flags=LAB_NODE_SCROLL_Y});
    if(!q){
        lab_leaf(t,(LabNodeSpec){.text="No question yet",.ts=lab_kit_headline()});
        caption(t,lab_question_default_part(a)?"A question is one analysis of a part: how it deflects, how it vibrates, when it buckles. Ask the first one.":"Add a part to the model, then ask your first question.",LAB_ROLE_MUTED);
        lab_close(t);return;
    }
    lab_leaf(t,(LabNodeSpec){.id="title",.text=q->name,.ts={.size=lab_design()->t_title,.bold=true,.role=LAB_ROLE_TEXT,.overflow=LAB_TEXT_WRAP,.max_lines=2}});   /* a question's name is long: two lines, not an ellipsis */
    lab_leaf(t,(LabNodeSpec){.id="subtitle",.text=lab_question_title(q->kind),.ts={.size=lab_design()->t_caption,.role=LAB_ROLE_MUTED,.min_chars=8}});
    if(st->message[0])lab_kit_banner(t,"message",LAB_BANNER_WARNING,"Not done",st->message);
    LabSolveInfo failure;if(!q->active&&lab_hub_last_failure(a,q->study,&failure)){
        if(failure.state==LAB_JOB_CANCELLED)lab_kit_banner(t,"cancelled",LAB_BANNER_WARNING,"Cancelled","Nothing was published: the question has no new result.");
        else lab_kit_banner(t,"failed",LAB_BANNER_ERROR,"The solve stopped",failure.result.message[0]?failure.result.message:"The solver could not finish.");
    }
    if(q->stale&&!q->active)lab_kit_banner(t,"stale",LAB_BANNER_INFO,"The model has changed","The last result was computed on an earlier version. Run again to judge the model as it is now.");
    if(q->active)progress_card(a,q);
    lab_kit_section_title(t,"ASSUMPTIONS");
    unsigned mismatch=lab_beam_section_warning(p,a->cad,q->study);
    if(mismatch)caption(t,lab_fem_warning(mismatch),LAB_ROLE_WARNING);
    char value[128];
    material_value(p,q,value,sizeof value);lab_model_choice_row(t,"arow",ROW_MATERIAL,"Material",value,true);
    if(st->row==ROW_MATERIAL)material_editor(a,q);
    support_value(a,q,value,sizeof value);lab_model_choice_row(t,"arow",ROW_SUPPORT,"Support",value,true);
    if(st->row==ROW_SUPPORT)support_editor(a,q);
    if(q->needs_load){load_value(a,q,value,sizeof value);lab_model_choice_row(t,"arow",ROW_LOAD,"Load",value,true);if(st->row==ROW_LOAD)load_editor(a,q);}
    limit_value(a,q,value,sizeof value);lab_model_choice_row(t,"arow",ROW_LIMIT,"Limit",value,true);
    if(st->row==ROW_LIMIT)limit_editor(a,q);
    mesh_value(a,q,value,sizeof value);lab_model_choice_row(t,"arow",ROW_MESH,"Mesh",value,true);
    if(st->row==ROW_MESH)mesh_editor(a,q);
    lab_kit_hairline(t,false);details_toggle(a);
    if(st->details)details_content(a,q);
    lab_close(t);
}

/* ---------- the path bar ---------- */
static void draw_step(LabTree *t,const LabLayNode *n,LabCanvas *c,void *user){
    (void)t;const LabDesign *d=lab_design();unsigned state=(unsigned)(uintptr_t)user;LabRect r=lab_node_box(n);float cx=r.x+r.w*.5f,cy=r.y+r.h*.5f,rad=fminf(r.w,r.h)*.5f-1;
    /* state 0 pending (dashed ring), 1 current (accent ring and dot), 2 done (accent disc with a check): never green, the path is not a verdict */
    if(state==2){lab_circle(c,cx,cy,rad,d->accent);lab_line_2d(c,cx-rad*.45f,cy,cx-rad*.1f,cy+rad*.4f,1.8f,d->raised);lab_line_2d(c,cx-rad*.1f,cy+rad*.4f,cx+rad*.5f,cy-rad*.35f,1.8f,d->raised);}
    else if(state==1){lab_circle(c,cx,cy,rad,d->accent);lab_circle(c,cx,cy,rad-1.8f,d->raised);lab_circle(c,cx,cy,rad*.38f,d->accent);}
    else for(unsigned k=0;k<8;k+=2){float a=k*(float)(LAB_PI/4),b=a+(float)(LAB_PI/4);lab_line_2d(c,cx+cosf(a)*rad,cy+sinf(a)*rad,cx+cosf(b)*rad,cy+sinf(b)*rad,1.4f,d->muted);}
}
static void draw_connector(LabTree *t,const LabLayNode *n,LabCanvas *c,void *user){
    (void)t;const LabDesign *d=lab_design();bool done=user!=NULL;LabRect r=lab_node_box(n);float y=r.y+r.h*.5f;
    if(done)lab_line_2d(c,r.x,y,r.x+r.w,y,2,d->accent);else for(float x=r.x;x<r.x+r.w-3;x+=6)lab_line_2d(c,x,y,x+3,y,1.4f,d->muted);
}
static const char *next_label(const LabQuestion *q){
    switch(q->step){case LAB_STEP_MATERIAL:return "Set the material";case LAB_STEP_SUPPORT:return "Set the support";case LAB_STEP_LOAD:return "Set the load";case LAB_STEP_RUN:return "Run";default:return "See the result";}
}
static void path_bar(LabApp *a,LabRect view,const LabQuestion *q){
    LabTree *t=a->tree;const LabDesign *d=lab_design();
    lab_layer_begin(t,(LabLayerSpec){.layer=LAB_LAYER_HUD,.place=LAB_PLACE_INSIDE_BOTTOM,.anchor=view,.id="path",.w=((LabSize){LAB_SZ_FIT,0,0,fmaxf(160,view.w-24)})});
    lab_open(t,(LabNodeSpec){.id="path",.axis=LAB_LAY_ROW,.pad=8,.padx=14,.gap=14,.paint=LAB_PAINT_HUD,.cross=LAB_CROSS_CENTER});
    if(q->active){
        LabSolveInfo jobs[LAB_SOLVE_TABLE];size_t n=lab_hub_solves(a,jobs,LAB_SOLVE_TABLE);const LabSolveInfo *current=NULL;for(size_t i=0;i<n;i++)if(jobs[i].question==q->study&&!jobs[i].settled&&(!current||jobs[i].state==LAB_JOB_RUNNING))current=&jobs[i];
        char line[128]="Running";if(current){if(current->levels){char a1[24],b1[24];lab_ui_count(a1,sizeof a1,current->level);lab_ui_count(b1,sizeof b1,current->levels);snprintf(line,sizeof line,"%s · level %s of %s",job_word(current->kind),a1,b1);}else snprintf(line,sizeof line,"%s · %s",job_word(current->kind),lab_progress_phase_name(current->phase));}
        lab_kit_state_glyph(t,"running",0,LAB_STATE_RUNNING);
        lab_leaf(t,(LabNodeSpec){.text=line,.w=((LabSize){LAB_SZ_FIT,0,0,300}),.ts={.size=d->t_body,.weight=LAB_WEIGHT_MEDIUM,.role=LAB_ROLE_TEXT,.min_chars=8}});
        lab_kit_progress(t,"bar",0,current?current->fraction:0,((LabSize){LAB_SZ_FIXED,120,0,0}));
        lab_kit_button(t,"cancel-hud",0,"Cancel",LAB_ICON_CLOSE,LAB_BUTTON_SECONDARY,0,LAB_FIT);
    }else{
        static const char *names[]={"Material","Support","Load","Run"};unsigned order[4],count=0;
        order[count++]=LAB_STEP_MATERIAL;order[count++]=LAB_STEP_SUPPORT;if(q->needs_load)order[count++]=LAB_STEP_LOAD;order[count++]=LAB_STEP_RUN;
        bool compact=view.w<760;
        lab_open(t,(LabNodeSpec){.id="steps",.axis=LAB_LAY_ROW,.gap=6,.cross=LAB_CROSS_CENTER});
        for(unsigned k=0;k<count;k++){
            unsigned step=order[k];unsigned state=step<q->step||q->step==LAB_STEP_DONE?2u:step==q->step?1u:0u;
            if(k)lab_leaf(t,(LabNodeSpec){.id="link",.idx=k,.w=px(compact?10:22),.h=px(16),.draw=draw_connector,.user=state>=1&&order[k-1]<q->step?(void *)1:NULL,.flags=LAB_NODE_DECORATION});
            lab_leaf(t,(LabNodeSpec){.id="step",.idx=k,.w=px(18),.h=px(18),.draw=draw_step,.user=(void *)(uintptr_t)state,.flags=LAB_NODE_DECORATION});
            if(!compact||state==1)lab_leaf(t,(LabNodeSpec){.id="step-name",.idx=k,.text=names[step==LAB_STEP_RUN?3:step],.ts={.size=d->t_caption,.weight=LAB_WEIGHT_MEDIUM,.role=state==0?LAB_ROLE_MUTED:LAB_ROLE_TEXT,.min_chars=3}});
        }
        lab_close(t);
        lab_kit_button(t,"next",0,next_label(q),q->step==LAB_STEP_RUN?LAB_ICON_PLAY:LAB_ICON_NONE,LAB_BUTTON_PRIMARY,0,LAB_FIT);
        if(q->step==LAB_STEP_DONE)lab_kit_button(t,"run-again",0,"Run again",LAB_ICON_RESET,LAB_BUTTON_SECONDARY,0,LAB_FIT);
    }
    lab_close(t);lab_layer_end(t);
}

/* ---------- the model in the middle ---------- */
static void note(struct LabStudyUi *st,unsigned id,LabAnnotKind kind,LabVec3 p,const char *text,int priority){LabAnnotation n={.id=id,.kind=kind,.a=p,.priority=priority};snprintf(n.text,sizeof n.text,"%.63s",text);lab_annot_add(&st->notes,&n);}
static LabVec3 world(const LabAnchor *an,LabVec3 local){return lab_matrix_point(an->matrix,local);}
/* The end face opposite another one (the ghost load sits at the free end, the ghost support at the other). */
static LabAnchor opposite_face(const LabAnchor *face){
    LabAnchor out=*face;unsigned ax=face->axis;double lo=ax==0?face->minimum.x:ax==1?face->minimum.y:face->minimum.z,hi=ax==0?face->maximum.x:ax==1?face->maximum.y:face->maximum.z,at=ax==0?face->point.x:ax==1?face->point.y:face->point.z;
    double target=fabs(at-hi)<fabs(at-lo)?lo:hi;double *c=ax==0?&out.point.x:ax==1?&out.point.y:&out.point.z;*c=target;
    double sign=target==hi?1:-1;out.normal=ax==0?lab_vec(sign,0,0):ax==1?lab_vec(0,sign,0):lab_vec(0,0,sign);return out;
}
static void build_notes(LabApp *a,LabRect view,const LabQuestion *q){
    struct LabStudyUi *st=a->study;lab_annot_begin(&st->notes,view,lab_design()->t_caption);
    lab_annot_avoid(&st->notes,(LabRect){view.x,view.y+view.h-84,view.w,84});
    if(!q){return;}const LabProject *p=lab_project(a->editor);LabAnchor an,free_end;char text[96];
    if(!lab_question_ghost_anchor(a,q->study,&free_end)){lab_annot_place(&st->notes,&a->camera);return;}
    if(q->step!=LAB_STEP_MATERIAL){material_value(p,q,text,sizeof text);note(st,NOTE_MATERIAL,LAB_ANNOT_LABEL,world(&free_end,lab_vec((free_end.minimum.x+free_end.maximum.x)/2,(free_end.minimum.y+free_end.maximum.y)/2,free_end.maximum.z)),text,20);}
    if(q->supports&&lab_question_support_anchor(a,q->study,&an)&&an.valid)note(st,NOTE_SUPPORT,LAB_ANNOT_LABEL,world(&an,an.point),"Fixed",50);
    else if(!q->supports&&q->step!=LAB_STEP_MATERIAL){LabAnchor g=opposite_face(&free_end);note(st,NOTE_GHOST_SUPPORT,LAB_ANNOT_CALLOUT,world(&g,g.point),"Support — click here",LAB_ANNOT_PINNED);}
    if(q->needs_load){
        if(q->loads&&lab_question_load_anchor(a,q->study,&an)&&an.valid){double v[3];double m=lab_question_force(p,q->study,v);char force[32];lab_ui_number(force,sizeof force,LAB_FQ_FORCE,m,-1);snprintf(text,sizeof text,"Load %s",force);note(st,NOTE_LOAD,LAB_ANNOT_LABEL,world(&an,an.point),m>0?text:"Load",50);}
        else if(!q->loads&&q->step!=LAB_STEP_MATERIAL&&q->step!=LAB_STEP_SUPPORT)note(st,NOTE_GHOST_LOAD,LAB_ANNOT_CALLOUT,world(&free_end,free_end.point),"Load — click here",LAB_ANNOT_PINNED);
    }
    lab_annot_place(&st->notes,&a->camera);
}
static void dashed(LabApp *a,LabRect view,LabVec3 p,LabVec3 q,LabColor color,float width){
    const unsigned n=12;for(unsigned i=0;i<n;i+=2){LabVec3 s=lab_add(p,lab_mul(lab_sub(q,p),(double)i/n)),e=lab_add(p,lab_mul(lab_sub(q,p),(double)(i+1)/n));lab_render_line(&a->canvas,&a->camera,view,s,e,color,width);}
}
static void line(LabApp *a,LabRect view,LabVec3 p,LabVec3 q,LabColor color,float width,bool ghost){if(ghost)dashed(a,view,p,q,color,width);else lab_render_line(&a->canvas,&a->camera,view,p,q,color,width);}
static void arrow(LabApp *a,LabRect view,const LabAnchor *an,LabVec3 head,LabVec3 direction,double length,LabColor color,bool ghost){
    double n=sqrt(lab_dot(direction,direction));if(!(n>0))return;LabVec3 dir=lab_mul(direction,1/n),tail=lab_sub(head,lab_mul(dir,length));
    LabVec3 helper=fabs(dir.z)<.9?lab_vec(0,0,1):lab_vec(1,0,0),u=lab_normalize(lab_cross(dir,helper)),w=lab_cross(dir,u);double barb=length*.22;
    line(a,view,world(an,tail),world(an,head),color,2.2f,ghost);
    for(int k=0;k<2;k++){LabVec3 side=k?w:u;for(int sgn=-1;sgn<=1;sgn+=2){LabVec3 back=lab_add(lab_sub(head,lab_mul(dir,barb)),lab_mul(side,sgn*barb*.55));lab_render_line(&a->canvas,&a->camera,view,world(an,head),world(an,back),color,2.2f);}}
}
/* A fixed face: the outline of the face the support sits on and short ticks standing off it, the usual drawing of a clamp. */
static void fixed_face(LabApp *a,LabRect view,const LabAnchor *an,LabColor color){
    unsigned ax=an->axis;unsigned u=(ax+1)%3,v=(ax+2)%3;const double *lo[3]={&an->minimum.x,&an->minimum.y,&an->minimum.z},*hi[3]={&an->maximum.x,&an->maximum.y,&an->maximum.z};
    double c[3]={an->point.x,an->point.y,an->point.z};LabVec3 corners[4];
    for(unsigned k=0;k<4;k++){double pt[3]={c[0],c[1],c[2]};pt[u]=(k&1)?*hi[u]:*lo[u];pt[v]=(k&2)?*hi[v]:*lo[v];corners[k]=lab_vec(pt[0],pt[1],pt[2]);}
    static const unsigned edge[4][2]={{0,1},{1,3},{3,2},{2,0}};for(unsigned k=0;k<4;k++)lab_render_line(&a->canvas,&a->camera,view,world(an,corners[edge[k][0]]),world(an,corners[edge[k][1]]),color,2.4f);
    double length=fmax(an->size[0],fmax(an->size[1],an->size[2]));LabVec3 out=lab_mul(an->normal,length*.06);
    for(unsigned i=0;i<=2;i++)for(unsigned j=0;j<=2;j++){double pt[3]={c[0],c[1],c[2]};pt[u]=*lo[u]+(*hi[u]-*lo[u])*i/2;pt[v]=*lo[v]+(*hi[v]-*lo[v])*j/2;LabVec3 p=lab_vec(pt[0],pt[1],pt[2]);lab_render_line(&a->canvas,&a->camera,view,world(an,p),world(an,lab_add(p,out)),color,1.6f);}
}
void lab_study_render(LabApp *a){
    if(!lab_study_active(a)){return;}struct LabStudyUi *st=a->study;const LabQuestion *q=selected(st);
    lab_render_scene(&a->canvas,lab_project(a->editor),0,&a->camera,a->viewport);
    if(!q){a->canvas.world_count=a->canvas.count;return;}const LabDesign *d=lab_design();const LabProject *p=lab_project(a->editor);LabAnchor an;
    lab_cad_render_part(a,q->part,false);
    if(q->supports&&lab_question_support_anchor(a,q->study,&an)&&an.valid)fixed_face(a,a->viewport,&an,d->accent);
    double length=0;LabAnchor box;if(lab_question_ghost_anchor(a,q->study,&box))length=fmax(box.size[0],fmax(box.size[1],box.size[2]));
    if(q->needs_load){
        if(q->loads&&lab_question_load_anchor(a,q->study,&an)&&an.valid){double v[3];if(lab_question_force(p,q->study,v)>0)arrow(a,a->viewport,&an,an.point,lab_vec(v[0],v[1],v[2]),length*.28,d->accent,false);}
        else if(!q->loads&&q->step!=LAB_STEP_MATERIAL&&q->step!=LAB_STEP_SUPPORT&&lab_question_ghost_anchor(a,q->study,&an)){
            unsigned across=an.axis==0?(an.size[1]<an.size[2]?1:2):an.axis==1?(an.size[0]<an.size[2]?0:2):(an.size[0]<an.size[1]?0:1);
            const LabStructuralStudy *s=lab_structural_study(p,q->study);bool along=s&&(s->type==3||s->type==2);LabVec3 dir=along?(an.axis==0?lab_vec(an.normal.x>0?-1:1,0,0):an.axis==1?lab_vec(0,an.normal.y>0?-1:1,0):lab_vec(0,0,an.normal.z>0?-1:1)):(across==0?lab_vec(-1,0,0):across==1?lab_vec(0,-1,0):lab_vec(0,0,-1));
            arrow(a,a->viewport,&an,an.point,dir,length*.28,d->info,true);
        }
    }
    if(!q->supports&&q->step!=LAB_STEP_MATERIAL&&lab_question_ghost_anchor(a,q->study,&box)){LabAnchor start=opposite_face(&box);fixed_face(a,a->viewport,&start,d->info);}   /* the face a support would most likely take: the end that is not the free one */
    a->canvas.world_count=a->canvas.count;   /* everything above is drawn in the 3D pass, inside the viewport */
}

static void draw_overlay(LabTree *t,const LabLayNode *n,LabCanvas *c,void *user){(void)t;(void)n;LabApp *a=user;lab_annot_draw(&a->study->notes,c,a->study->hovered_note,a->study->selected_note);}
static void empty_centre(LabApp *a){
    LabTree *t=a->tree;LabId part=lab_question_default_part(a);
    lab_open(t,(LabNodeSpec){.id="empty",.axis=LAB_LAY_COLUMN,.w=LAB_FILL,.h=LAB_FILL,.main=LAB_MAIN_CENTER,.cross=LAB_CROSS_CENTER,.gap=12});
    lab_leaf(t,(LabNodeSpec){.text=part?"No question has been asked of this model yet":"The model has no part to analyse",.ts={.size=lab_design()->t_title,.bold=true,.role=LAB_ROLE_MUTED}});
    if(part)lab_kit_button(t,"ask-first",0,"Ask a question",LAB_ICON_ADD,LAB_BUTTON_PRIMARY,0,LAB_FIT);
    lab_close(t);
}

/* ---------- declaration ---------- */
void lab_study_declare(LabApp *a,LabRect window,LabRect reserved,float right){
    LabTree *t=a->tree;struct LabStudyUi *st=a->study;const LabDesign *d=lab_design();gather(a);const LabQuestion *q=selected(st);
    float body_h=reserved.y-d->toolbar_h-chips_h()-1;
    LabRect view={0,d->toolbar_h+chips_h()+1,window.w-right,body_h};st->viewport=view;a->viewport=view;
    if(q&&st->framed!=q->study){   /* a different question: the camera goes to its part, seen from a corner */
        st->framed=q->study;a->selected=q->part;lab_app_frame_selection(a,false);a->camera.distance*=1.15;a->camera.orthographic=false;a->camera.yaw=-LAB_PI/3;a->camera.pitch=.55;
    }
    build_notes(a,view,q);
    lab_open(t,(LabNodeSpec){.id="body",.axis=LAB_LAY_COLUMN,.h=LAB_GROW(1)});
    chips_bar(a,window);
    lab_open(t,(LabNodeSpec){.id="work",.axis=LAB_LAY_ROW,.h=LAB_GROW(1)});
    lab_open(t,(LabNodeSpec){.id="centre",.axis=LAB_LAY_STACK,.w=LAB_GROW(1)});
    lab_leaf(t,(LabNodeSpec){.id="viewport"});
    if(q)lab_leaf(t,(LabNodeSpec){.id="overlay",.w=LAB_FILL,.h=LAB_FILL,.draw=draw_overlay,.user=a,.flags=LAB_NODE_DECORATION});else empty_centre(a);
    lab_close(t);
    inspector(a,right);
    lab_close(t);
    lab_close(t);
    if(q)path_bar(a,view,q);
}

/* ---------- what was clicked ---------- */
static void say(struct LabStudyUi *st,LabResult r){if(r.code)snprintf(st->message,sizeof st->message,"%s",r.message);else st->message[0]=0;}
static void do_next(LabApp *a,const LabQuestion *q){
    struct LabStudyUi *st=a->study;
    switch(q->step){
    case LAB_STEP_MATERIAL:st->row=st->row==ROW_MATERIAL?ROW_NONE:ROW_MATERIAL;break;
    case LAB_STEP_SUPPORT:say(st,lab_question_set_support(a,q->study,false));st->row=ROW_SUPPORT;break;
    case LAB_STEP_LOAD:say(st,lab_question_default_load(a,q->study));st->row=ROW_LOAD;break;
    case LAB_STEP_RUN:st->message[0]=0;say(st,lab_hub_solve_question(a,q->study,0));break;
    case LAB_STEP_DONE:lab_result_select(a,q->study);lab_app_open_chapter(a,LAB_CHAPTER_RESULT);break;
    }
}
void lab_study_after_run(LabApp *a){
    if(!lab_study_active(a)){if(a->study)a->study->away=true;return;}
    if(a->study->away){a->study->away=false;lab_hub_take_finished(a);}   /* the passage to the Result is for the person who is watching the run: a run that ended while they were elsewhere does not pull them back on their return */
    LabTree *t=a->tree;struct LabStudyUi *st=a->study;unsigned i;char out[128];const LabQuestion *q=selected(st);
    if(lab_clicked_idx(t,"question",&i)&&i<st->count){st->question=st->list[i].study;st->row=ROW_NONE;st->message[0]=0;q=selected(st);}
    if(st->open_ask){st->open_ask=false;st->ask_part=lab_question_default_part(a);lab_ui_overlay_open(&a->ui,lab_id("ask"),LAB_LAYER_POPOVER,false);}
    if(lab_clicked(t,"ask")||lab_clicked(t,"ask-first")){st->ask_part=lab_question_default_part(a);lab_ui_overlay_open(&a->ui,lab_id("ask"),LAB_LAYER_POPOVER,false);}
    if(lab_clicked(t,"more"))lab_ui_overlay_open(&a->ui,lab_id("more-questions"),LAB_LAYER_POPOVER,false);
    if(lab_clicked(t,"other"))lab_ui_overlay_open(&a->ui,lab_id("other"),LAB_LAYER_POPOVER,false);
    if(lab_clicked(t,"details"))st->details=!st->details;
    if(!q)return;
    if(lab_clicked_idx(t,"arow",&i)){st->row=st->row==i?ROW_NONE:i;}
    if(lab_clicked(t,"next"))do_next(a,q);
    if(lab_clicked(t,"run-again")){st->message[0]=0;say(st,lab_hub_solve_question(a,q->study,0));}
    if(lab_clicked(t,"cancel")||lab_clicked(t,"cancel-hud"))lab_hub_cancel_question(a,q->study);
    const LabProject *p=lab_project(a->editor);
    if(lab_clicked_idx(t,"material",&i)&&i<lab_structural_material_count(p))say(st,lab_question_set_material(a,q->study,lab_structural_material_at(p,i)->id));
    if(lab_clicked_idx(t,"add-material",&i))say(st,lab_question_add_material(a,q->study,i));
    if(lab_clicked_idx(t,"support-end",&i))say(st,lab_question_set_support(a,q->study,i==1));
    if(lab_clicked_idx(t,"load-axis",&i)){double v[3];lab_question_force(p,q->study,v);unsigned axis=0;bool neg=false;load_anchor_axis_force(p,q->study,&axis,&neg);say(st,lab_question_set_direction(a,q->study,i,neg));}
    if(lab_clicked(t,"load-sign")){unsigned axis=0;bool neg=false;load_anchor_axis_force(p,q->study,&axis,&neg);say(st,lab_question_set_direction(a,q->study,axis,!neg));}
    double v;
    if(lab_quantity_result(t,F_LIMIT,&v))say(st,lab_question_set_limit(a,q->study,v));
    if(lab_quantity_result(t,F_FORCE,&v))say(st,lab_question_set_force(a,q->study,v));
    if(lab_quantity_result(t,F_MESH,&v))say(st,lab_question_set_mesh(a,q->study,v));
    if(lab_quantity_result(t,F_TOLERANCE,&v))say(st,lab_question_set_number(a,q->study,LAB_NUM_TOLERANCE,v));
    if(lab_quantity_result(t,F_ITERATIONS,&v))say(st,lab_question_set_number(a,q->study,LAB_NUM_ITERATIONS,v));
    if(lab_quantity_result(t,F_MODES,&v))say(st,lab_question_set_number(a,q->study,LAB_NUM_MODES,v));
    if(lab_quantity_result(t,F_LEVELS,&v))say(st,lab_question_set_number(a,q->study,LAB_NUM_LEVELS,v));
    if(lab_quantity_result(t,F_FIRST,&v))say(st,lab_question_set_number(a,q->study,LAB_NUM_FIRST_SIZE,v));
    if(lab_quantity_result(t,F_RATIO,&v))say(st,lab_question_set_number(a,q->study,LAB_NUM_RATIO,v));
    (void)out;
    /* the run ended and the person is still here: the answer follows (cancelled and failed runs never open a result) */
    LabId finished=lab_hub_take_finished(a);if(finished&&finished==st->question){lab_result_select(a,finished);lab_app_open_chapter(a,LAB_CHAPTER_RESULT);}
}

/* ---------- popovers ---------- */
void lab_study_overlays(LabApp *a){
    if(!lab_study_active(a))return;
    LabTree *t=a->overlay_tree;struct LabStudyUi *st=a->study;LabRect anchor;const LabProject *p=lab_project(a->editor);
    if(lab_node_rect_named(a->tree,"ask",0,&anchor)||lab_node_rect_named(a->tree,"ask-first",0,&anchor)){
        if(lab_kit_popover_begin(t,&a->ui,"ask",anchor,LAB_PLACE_BELOW,360)){
            const LabEntity *part=lab_entity(p,st->ask_part);
            lab_kit_section_title(t,"ASK A QUESTION ABOUT");
            if(part){lab_open(t,(LabNodeSpec){.id="part-slot",.axis=LAB_LAY_ROW});lab_kit_chip(t,"ask-part",0,part->name,0,true);lab_close(t);
                for(unsigned k=0;k<LAB_Q_KINDS;k++){bool nonlinear=k==LAB_Q_NONLINEAR;lab_model_menu_item(t,"ask-kind",k,lab_question_title((LabQuestionKind)k),lab_question_kind_name((LabQuestionKind)k),nonlinear?LAB_ICON_CHART:k==LAB_Q_MODAL?LAB_ICON_PLAY:k==LAB_Q_BUCKLING?LAB_ICON_EXTRUDE:LAB_ICON_PART);}
                lab_leaf(t,(LabNodeSpec){.text="Material, support and load start from sensible values; every one is a row you can change. A nonlinear path follows a buckling question.",.ts={.size=lab_design()->t_caption,.role=LAB_ROLE_MUTED,.overflow=LAB_TEXT_WRAP}});
                if(lab_hub_result_count(a))lab_leaf(t,(LabNodeSpec){.id="ask-warning",.text="A new question changes the model: the answers computed so far are out of date until they run again.",.ts={.size=lab_design()->t_caption,.role=LAB_ROLE_WARNING,.overflow=LAB_TEXT_WRAP}});}
            else lab_leaf(t,(LabNodeSpec){.text="The model has no part with a shape yet: add one in Model.",.ts={.size=lab_design()->t_body,.role=LAB_ROLE_MUTED,.overflow=LAB_TEXT_WRAP}});
            lab_kit_popover_end(t);
        }
    }
    if(lab_node_rect_named(a->tree,"more",0,&anchor)&&lab_kit_popover_begin(t,&a->ui,"more-questions",anchor,LAB_PLACE_BELOW,420)){
        lab_open(t,(LabNodeSpec){.id="all",.axis=LAB_LAY_COLUMN,.h=((LabSize){LAB_SZ_FIT,0,0,360}),.gap=2,.flags=LAB_NODE_SCROLL_Y});
        bool any=false;for(size_t i=0;i<st->count;i++)if(st->list[i].attention){if(!any)lab_kit_section_title(t,"NEEDS ATTENTION");any=true;
            lab_open(t,(LabNodeSpec){.id="listed",.idx=(unsigned)i,.axis=LAB_LAY_ROW,.h=px(32),.padx=8,.gap=8,.cross=LAB_CROSS_CENTER,.paint=LAB_PAINT_ROW,.flags=LAB_NODE_INTERACTIVE,.label=st->list[i].name});
            glyph_for(t,"g",(unsigned)i,&st->list[i]);lab_leaf(t,(LabNodeSpec){.text=st->list[i].name,.w=LAB_GROW(1),.ts={.size=lab_design()->t_body,.role=LAB_ROLE_TEXT,.min_chars=8}});lab_leaf(t,(LabNodeSpec){.text=state_word(&st->list[i]),.ts=lab_kit_caption(LAB_ROLE_MUTED)});lab_close(t);}
        LabId parts[Q_MAX];size_t part_count=0;
        for(size_t i=0;i<st->count;i++){if(st->list[i].attention)continue;bool seen=false;for(size_t k=0;k<part_count;k++)seen|=parts[k]==st->list[i].part;if(!seen&&part_count<Q_MAX)parts[part_count++]=st->list[i].part;}
        for(size_t k=0;k<part_count;k++){char title[LAB_NAME_CAP+8];const LabEntity *e=lab_entity(p,parts[k]);snprintf(title,sizeof title,"%s",e?e->name:"Other");for(char *c=title;*c;c++)*c=(char)toupper((unsigned char)*c);lab_kit_section_title(t,title);
            for(size_t i=0;i<st->count;i++){if(st->list[i].attention||st->list[i].part!=parts[k])continue;
                lab_open(t,(LabNodeSpec){.id="listed",.idx=(unsigned)i,.axis=LAB_LAY_ROW,.h=px(32),.padx=8,.gap=8,.cross=LAB_CROSS_CENTER,.paint=LAB_PAINT_ROW,.flags=LAB_NODE_INTERACTIVE,.label=st->list[i].name});
                glyph_for(t,"g",(unsigned)i,&st->list[i]);lab_leaf(t,(LabNodeSpec){.text=st->list[i].name,.w=LAB_GROW(1),.ts={.size=lab_design()->t_body,.role=LAB_ROLE_TEXT,.min_chars=8}});lab_leaf(t,(LabNodeSpec){.text=state_word(&st->list[i]),.ts=lab_kit_caption(LAB_ROLE_MUTED)});lab_close(t);}}
        lab_close(t);lab_kit_popover_end(t);
    }
    if(lab_node_rect_named(a->tree,"other",0,&anchor)&&lab_kit_popover_begin(t,&a->ui,"other",anchor,LAB_PLACE_BELOW,300)){
        lab_kit_section_title(t,"OTHER ANALYSES");
        lab_model_menu_item(t,"other-domain",0,"Mechanics","Rigid bodies in motion",LAB_ICON_PLAY);lab_model_menu_item(t,"other-domain",1,"Thermal","Heat and temperature",LAB_ICON_MATERIAL);lab_model_menu_item(t,"other-domain",2,"Fluids","Networks and flow",LAB_ICON_JOINT);
        lab_leaf(t,(LabNodeSpec){.text="These still use their own editors; the questions of the structure are here.",.ts={.size=lab_design()->t_caption,.role=LAB_ROLE_MUTED,.overflow=LAB_TEXT_WRAP}});
        lab_kit_popover_end(t);
    }
}
void lab_study_overlays_after(LabApp *a){
    if(!lab_study_active(a))return;
    LabTree *t=a->overlay_tree;struct LabStudyUi *st=a->study;unsigned i;const LabProject *p=lab_project(a->editor);
    if(lab_clicked(t,"ask-part")){LabId next=0;bool take=false;for(size_t k=0;k<lab_entity_count(p)*2;k++){const LabEntity *e=lab_entity_at(p,k%lab_entity_count(p));LabMeasurements m;if(e->type!=LAB_PART||lab_cad_measure(a->cad,e->id,&m).code||!m.bodies)continue;if(take){next=e->id;break;}if(e->id==st->ask_part)take=true;}if(next)st->ask_part=next;}
    if(lab_clicked_idx(t,"ask-kind",&i)){
        LabId created=0;LabResult r;
        if(i==LAB_Q_NONLINEAR){const LabQuestion *q=selected(st);r=lab_question_follow_buckling(a,q&&q->kind==LAB_Q_BUCKLING?q->study:0,&created);}
        else r=lab_question_create(a,(LabQuestionKind)i,st->ask_part,&created);
        lab_ui_overlay_close(&a->ui,lab_id("ask"));say(st,r);if(!r.code&&created){st->question=created;st->row=ROW_NONE;gather(a);}
    }
    if(lab_clicked_idx(t,"listed",&i)&&i<st->count){lab_ui_overlay_close(&a->ui,lab_id("more-questions"));st->question=st->list[i].study;st->row=ROW_NONE;st->message[0]=0;}
    if(lab_clicked_idx(t,"other-domain",&i)){lab_ui_overlay_close(&a->ui,lab_id("other"));a->structural_panel=false;a->fluid_panel=i==2;a->thermal_panel=i==1;a->mechanics_domain=i==0;a->inspector_scroll=0;lab_ui_clear_focus(&a->ui);}
}

/* ---------- the model: a click on a label or on a ghost ---------- */
/* Where a note of the model is drawn (tests click it): the ids are NOTE_*; false when it is not placed. */
bool lab_study_note_rect(const LabApp *a,unsigned id,LabRect *rect){
    if(!a->study){return false;}
    const LabAnnotations *n=&a->study->notes;for(unsigned i=0;i<n->count;i++)if(n->items[i].id==id&&n->items[i].visible){*rect=n->items[i].rect;return true;}return false;
}
bool lab_study_event(LabApp *a,const LabEvent *e){
    if(!lab_study_active(a))return false;
    struct LabStudyUi *st=a->study;
    if(e->kind==LAB_EVENT_MOVE){st->hovered_note=lab_annot_hit(&st->notes,e->x,e->y);return false;}
    if(e->kind==LAB_EVENT_DOWN&&e->button==0&&lab_contains(st->viewport,e->x,e->y)){
        unsigned id=lab_annot_hit(&st->notes,e->x,e->y);if(!id)return false;const LabQuestion *q=selected(st);if(!q)return true;st->selected_note=id;
        if(id==NOTE_GHOST_LOAD){say(st,lab_question_default_load(a,q->study));st->row=ROW_LOAD;}
        else if(id==NOTE_GHOST_SUPPORT){say(st,lab_question_set_support(a,q->study,false));st->row=ROW_SUPPORT;}
        else if(id==NOTE_MATERIAL)st->row=ROW_MATERIAL;else if(id==NOTE_SUPPORT)st->row=ROW_SUPPORT;else if(id==NOTE_LOAD)st->row=ROW_LOAD;
        return true;
    }
    return false;
}
