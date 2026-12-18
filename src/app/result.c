#include "app.h"
#include "questions.h"
#include "result_view.h"
#include "nonlinear_curves_view.h"
#include "lab/nonlinear.h"
#include "lab/reduced_structural.h"
#include "lab/variant.h"
#include <ctype.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* The Result chapter (B of the brief, wireframes A4 and B4): the answer first, in the order the person asks it. What was computed, with the scope in brackets, as the core words it (R1); how far the
   value is from the limit, on a bar that carries the band of the evidence (R3 gives the bar its shapes); how far to rely on it, a label and the core's sentence (R4); what is and is not verified,
   next to the verdict (R2); then three or four key numbers and, one click away, the evidence. The model is drawn with the field or the mode that matters. Variants: the selector at the top right,
   two columns side by side in Compare, and a decision bar at the bottom whose promotion is one undo step. Every number is formatted by the core library (R5); a result that is partial, stopped at a
   critical point, cancelled or stale never looks complete (R6): it says so in its own words and in its own colour. */
enum { Q_MAX=64,REQ_MAX=8 };
typedef struct {
    LabId variant;const LabProject *project;uint64_t hash;LabResult state;char name[LAB_NAME_CAP];
    const LabRequirement *requirement;bool judged;LabRequirementOutcome outcome;LabResult outcome_state;
    const LabStructuralResult *result;
    LabDefinitionMass mass;bool mass_ok;
} Subject;
typedef struct { double value,low,high;LabVerdict verdict;bool has_margin,reserve; } BarData;
struct LabResultUi {
    LabId question,variant,framed_question,framed_variant;uint64_t framed_hash;bool compare;
    unsigned scope_state,evidence_open,details_open,req_index;       /* scope_state: 0 default (open unless MEETS), 1 open, 2 closed */
    LabFieldView field;unsigned shown_mode;bool chart;
    LabQuestion list[Q_MAX];size_t count,shown;
    Subject subject[2];BarData bar[2];
    const LabRequirement *reqs[REQ_MAX];unsigned req_count;LabRequirementOutcome req_outcomes[REQ_MAX];
    LabCurveView curves;LabRect viewport,chart_rect;LabLegend legend;
    LabId promoted_variant;uint64_t promoted_revision;char promoted_name[LAB_NAME_CAP],message[200];
};
static LabSize px(float v){return LAB_PX(v);}
bool lab_result_init(LabApp *a){a->result_ui=calloc(1,sizeof *a->result_ui);if(a->result_ui)a->result_ui->field=(LabFieldView){.deformed=true,.overlay=true};return a->result_ui!=NULL;}
void lab_result_destroy(LabApp *a){if(a->result_ui){lab_curve_view_destroy(&a->result_ui->curves);free(a->result_ui);}a->result_ui=NULL;}
bool lab_result_active(const LabApp *a){return a->result_ui&&a->hub&&a->cad_mode&&a->workspace==LAB_WORKSPACE_ANALYZE&&a->structural_panel&&!a->fluid_panel&&!a->thermal_panel;}
LabId lab_result_selected(const LabApp *a){return a->result_ui?a->result_ui->question:0;}
void lab_result_select(LabApp *a,LabId question){
    struct LabResultUi *ru=a->result_ui;if(!ru)return;ru->question=question;ru->req_index=0;ru->chart=false;ru->scope_state=0;ru->evidence_open=ru->details_open=0;ru->message[0]=0;
}
void lab_result_show_chart(LabApp *a,bool chart){if(a->result_ui)a->result_ui->chart=chart;}
LabId lab_result_variant(const LabApp *a){return a->result_ui?a->result_ui->variant:0;}
bool lab_result_compare(const LabApp *a){return a->result_ui&&a->result_ui->compare;}
void lab_result_set_variant(LabApp *a,LabId variant,bool compare){if(!a->result_ui)return;a->result_ui->variant=variant;a->result_ui->compare=compare&&variant;}
const LabCurveView *lab_result_curves(const LabApp *a){return a->result_ui?&a->result_ui->curves:NULL;}

/* ---------- words and looks ---------- */
static LabVerdictLook look_of(LabVerdict v){return v==LAB_VERDICT_MEETS?LAB_LOOK_MEETS:v==LAB_VERDICT_FAILS?LAB_LOOK_FAILS:v==LAB_VERDICT_UNDETERMINED?LAB_LOOK_UNDETERMINED:LAB_LOOK_NOT_EVALUATED;}
static LabVerdictLook look_of_question(const LabQuestion *q){if(q->active)return LAB_LOOK_NONE;if(q->judged&&q->has_result)return look_of(q->verdict);return LAB_LOOK_NOT_EVALUATED;}
static const char *state_word(const LabQuestion *q){
    if(q->active){return "Running";}if(q->judged&&q->has_result)return lab_verdict_name(q->verdict);if(q->stale)return "Out of date";if(q->has_result)return "No limit set";return "Not solved";
}
static void caption(LabTree *t,const char *text,LabRole role){lab_model_caption(t,text,role);}
static LabRole role_of(LabVerdict v){return v==LAB_VERDICT_MEETS?LAB_ROLE_SUCCESS:v==LAB_VERDICT_FAILS?LAB_ROLE_ERROR:v==LAB_VERDICT_UNDETERMINED?LAB_ROLE_WARNING:LAB_ROLE_MUTED;}
static unsigned bars_of(LabConfidence c){return c==LAB_CONFIDENCE_VERIFIED?3:c==LAB_CONFIDENCE_CONVERGED?2:c==LAB_CONFIDENCE_INDICATIVE?1:0;}
static LabFormatKind kind_of(const LabRequirement *r){return lab_requirement_format_kind(r->quantity);}
static void number(char *out,size_t cap,LabFormatKind kind,double value,double band){lab_ui_number(out,cap,kind,value,band);}

/* ---------- the question list and the subjects ---------- */
static const LabQuestion *selected(struct LabResultUi *ru){for(size_t i=0;i<ru->count;i++)if(ru->list[i].study==ru->question)return &ru->list[i];return NULL;}
static void gather(LabApp *a){
    struct LabResultUi *ru=a->result_ui;ru->count=lab_questions(a,ru->list,Q_MAX);
    if(ru->question&&!selected(ru))ru->question=0;
    if(!ru->question&&!ru->framed_question&&lab_study_selected(a)){LabId s=lab_study_selected(a);for(size_t i=0;i<ru->count;i++)if(ru->list[i].study==s)ru->question=s;}
    if(ru->variant&&!lab_variant(lab_project(a->editor),ru->variant)){ru->variant=0;ru->compare=false;}
}
static void fill_subject(LabApp *a,struct LabResultUi *ru,Subject *sv,LabId variant,const LabQuestion *q,const LabRequirement *rq){
    *sv=(Subject){.variant=variant};const LabProject *live=lab_project(a->editor);
    if(variant){const LabVariant *v=lab_variant(live,variant);snprintf(sv->name,sizeof sv->name,"%s",v?v->name:"Variant");}else snprintf(sv->name,sizeof sv->name,"Baseline");
    sv->state=lab_hub_variant_view(a,variant,&sv->project,&sv->hash);(void)ru;
    if(sv->state.code||!q)return;
    sv->requirement=rq;if(rq){sv->outcome_state=lab_hub_evaluate(a,rq,variant,variant!=0,&sv->outcome)   /* the baseline is judged on every result there is (an older one is STALE, in the core's words); a variant only on its own: a cell without a result says so */;sv->judged=!sv->outcome_state.code;}
    sv->result=lab_hub_structural(a,q->study,sv->hash);
    sv->mass_ok=!lab_hub_mass(a,variant,q->part,&sv->mass).code;
}
static void prepare(LabApp *a){
    struct LabResultUi *ru=a->result_ui;const LabQuestion *q=selected(ru);const LabProject *p=lab_project(a->editor);ru->req_count=0;
    if(q)for(size_t i=0;i<lab_requirement_count(p)&&ru->req_count<REQ_MAX;i++){const LabRequirement *r=lab_requirement_at(p,i);for(unsigned k=0;k<r->count;k++)if(r->study[k]==q->study){ru->reqs[ru->req_count++]=r;break;}}
    if(ru->req_index>=ru->req_count)ru->req_index=0;
    for(unsigned i=0;i<ru->req_count;i++)if(lab_hub_evaluate(a,ru->reqs[i],ru->variant,ru->variant!=0,&ru->req_outcomes[i]).code)memset(&ru->req_outcomes[i],0,sizeof ru->req_outcomes[i]);
    const LabRequirement *rq=ru->req_count?ru->reqs[ru->req_index]:NULL;
    fill_subject(a,ru,&ru->subject[0],ru->variant&&!ru->compare?ru->variant:0,q,rq);
    if(ru->compare&&ru->variant)fill_subject(a,ru,&ru->subject[1],ru->variant,q,rq);
}

/* ---------- the verdict panel (shared by the single view and the two columns of Compare) ---------- */
static void draw_bar(LabTree *t,const LabLayNode *n,LabCanvas *c,void *user){
    (void)t;const LabDesign *d=lab_design();const BarData *b=user;LabRect r=lab_node_box(n);float cy=r.y+r.h*.5f,h=8;
    double top=2;if(b->has_margin){double high=isfinite(b->high)?b->high:b->value*2;top=fmax(2,1.25*fmax(b->value,high));}
    #define POS(m) (r.x+r.w*(float)fmax(0,fmin(1,(m)/top)))
    float limit=POS(1.0);
    lab_round_rect(c,(LabRect){r.x,cy-h*.5f,r.w,h},h*.5f,d->border);
    lab_round_rect(c,(LabRect){r.x,cy-h*.5f,fmaxf(h,limit-r.x),h},h*.5f,d->error_bg);                                                   /* a shortfall: below the limit */
    if(limit<r.x+r.w-1)lab_rect(c,(LabRect){limit,cy-h*.5f,r.x+r.w-limit,h},b->verdict==LAB_VERDICT_MEETS?d->success_bg:d->neutral_bg);   /* the reserve: green only when the verdict is met */
    lab_rect(c,(LabRect){limit-1,cy-9,2,18},d->text);
    if(b->has_margin){
        float lo=POS(b->low),hi=POS(isfinite(b->high)?b->high:top);lab_rect(c,(LabRect){lo,cy-1.5f,fmaxf(2,hi-lo),3},d->text);                    /* the band of the evidence */
        float x=POS(b->value);
        switch(b->verdict){
        case LAB_VERDICT_MEETS:lab_circle(c,x,cy,7,d->success);lab_circle(c,x,cy,3,d->raised);break;
        case LAB_VERDICT_FAILS:lab_round_rect(c,(LabRect){x-6.5f,cy-6.5f,13,13},2,d->error);lab_round_rect(c,(LabRect){x-2.5f,cy-2.5f,5,5},1,d->raised);break;
        case LAB_VERDICT_UNDETERMINED:lab_line_2d(c,x,cy-8,x+8,cy,2,d->warning);lab_line_2d(c,x+8,cy,x,cy+8,2,d->warning);lab_line_2d(c,x,cy+8,x-8,cy,2,d->warning);lab_line_2d(c,x-8,cy,x,cy-8,2,d->warning);break;
        default:for(unsigned k=0;k<8;k+=2){float a=k*(float)(LAB_PI/4),b2=a+(float)(LAB_PI/4);lab_line_2d(c,x+cosf(a)*6,cy+sinf(a)*6,x+cosf(b2)*6,cy+sinf(b2)*6,1.4f,d->muted);}break;
        }
    }
    #undef POS
}
/* The scope next to the verdict (R2): "Verified: ..." and "Not verified: ..." as the core words them. Closed, each is cut to two lines with an ellipsis and a click shows everything; open, the whole text is wrapped. */
static void scope_lines(LabTree *t,const LabScope *scope,bool open){
    char line[900];
    #define JOIN(label,codes,count) do{size_t n=(size_t)snprintf(line,sizeof line,"%s",label);for(unsigned i=0;i<(count);i++)n+=(size_t)snprintf(line+n,sizeof line-n,"%s%s",i?" · ":"",lab_scope_text((codes)[i]));if(!(count))snprintf(line+n,sizeof line-n,"nothing");}while(0)
    JOIN("Verified: ",scope->verified,scope->verified_count);lab_leaf(t,(LabNodeSpec){.id="scope-verified",.text=line,.ts={.size=lab_design()->t_caption,.role=LAB_ROLE_TEXT,.overflow=LAB_TEXT_WRAP,.max_lines=open?0u:2u}});
    JOIN("Not verified: ",scope->not_verified,scope->not_verified_count);lab_leaf(t,(LabNodeSpec){.id="scope-not-verified",.text=line,.ts={.size=lab_design()->t_caption,.role=LAB_ROLE_TEXT,.overflow=LAB_TEXT_WRAP,.max_lines=open?0u:2u}});
    #undef JOIN
}
static void toggle_row(LabTree *t,const char *id,unsigned idx,const char *title,const char *hint,bool open){
    lab_open(t,(LabNodeSpec){.id=id,.idx=idx,.axis=LAB_LAY_ROW,.h=px(30),.gap=6,.cross=LAB_CROSS_CENTER,.paint=LAB_PAINT_ROW,.flags=LAB_NODE_INTERACTIVE,.label=title});
    lab_leaf(t,(LabNodeSpec){.icon=open?LAB_ICON_DOWN:LAB_ICON_CHEVRON,.icon_size=12,.ts={.role=LAB_ROLE_MUTED}});
    lab_leaf(t,(LabNodeSpec){.text=title,.ts={.size=lab_design()->t_body,.weight=LAB_WEIGHT_MEDIUM,.role=LAB_ROLE_TEXT}});
    lab_leaf(t,(LabNodeSpec){.text=hint,.w=LAB_GROW(1),.ts={.size=lab_design()->t_caption,.role=LAB_ROLE_MUTED,.align=LAB_TEXT_RIGHT,.min_chars=4}});
    lab_close(t);
}
/* The critical load of a buckling answer: the factor times the reference load it multiplies; the band follows the factor's. */
static void tile(LabTree *t,unsigned idx,const char *value,const char *what){lab_kit_metric(t,"tile",idx,value,what);}
static const LabStructuralResult *paired_nonlinear(LabApp *a,const LabQuestion *q,uint64_t hash){
    const LabProject *p=lab_project(a->editor);double base[3];double bm=lab_question_force(p,q->study,base);if(!(bm>0))return NULL;
    for(size_t i=0;i<lab_structural_study_count(p);i++){const LabStructuralStudy *s=lab_structural_study_at(p,i);if(s->type!=2)continue;
        const LabStructuralRegion *r=NULL;for(size_t k=0;k<lab_structural_region_count(p);k++)if(lab_structural_region_at(p,k)->study==s->id){r=lab_structural_region_at(p,k);break;}
        if(!r||r->part!=q->part){continue;}double v[3];double m=lab_question_force(p,s->id,v);if(!(m>0))continue;
        double dot=(v[0]*base[0]+v[1]*base[1]+v[2]*base[2])/(m*bm);if(dot<.999||fabs(m-bm)>1e-6*bm)continue;
        const LabStructuralResult *res=lab_hub_structural(a,s->id,hash);if(res&&res->nonlinear)return res;}
    return NULL;
}
static void tiles(LabApp *a,const LabQuestion *q,const Subject *s){
    LabTree *t=a->tree;char v1[64],v2[64],v3[64];const LabStructuralResult *r=s->result;unsigned shown=0;
    const LabRequirementCheck *c=s->judged&&s->outcome.count?&s->outcome.cases[s->outcome.governing]:NULL;
    lab_open(t,(LabNodeSpec){.id="tiles",.axis=LAB_LAY_ROW,.gap=8});
    if(q->kind==LAB_Q_BUCKLING){
        double reference=r&&r->reduced?r->reduced->reference_load:0;if(!(reference>0)){double v[3];reference=lab_question_force(lab_project(a->editor),q->study,v);}
        if(c&&c->has_value&&reference>0){number(v1,sizeof v1,LAB_FQ_FORCE,c->value*reference,c->has_band?c->band*reference:-1);tile(t,shown++,v1,"Critical load");}
        else if(r&&r->reduced&&r->reduced->buckling&&r->mode_count&&reference>0){number(v1,sizeof v1,LAB_FQ_FORCE,r->reduced->factors[0]*reference,-1);snprintf(v2,sizeof v2,"Critical load · one solve");tile(t,shown++,v1,v2);}
    }else if(q->kind==LAB_Q_STATIC&&r){
        number(v1,sizeof v1,LAB_FQ_DISPLACEMENT,r->diagnostics.maximum_displacement,-1);tile(t,shown++,v1,"Largest deflection · one solve");
        number(v2,sizeof v2,LAB_FQ_STRESS,r->diagnostics.maximum_stress,-1);tile(t,shown++,v2,"Largest stress · one solve");
    }else if(q->kind==LAB_Q_MODAL&&r&&r->mode_count){
        number(v1,sizeof v1,LAB_FQ_FREQUENCY,r->frequencies[0],c&&c->has_band?c->band:-1);tile(t,shown++,v1,"Lowest frequency");
        if(r->mode_count>1){number(v2,sizeof v2,LAB_FQ_FREQUENCY,r->frequencies[1],-1);tile(t,shown++,v2,"Second frequency");}
    }else if(q->kind==LAB_Q_NONLINEAR&&r&&r->nonlinear&&r->nonlinear->increment_count){
        const LabNonlinearResult *n=r->nonlinear;const LabNonlinearIncrement *last=n->increments+n->increment_count-1;
        number(v1,sizeof v1,LAB_FQ_FACTOR,last->load,-1);tile(t,shown++,v1,"Load factor reached");
        number(v2,sizeof v2,LAB_FQ_DISPLACEMENT,last->maximum_displacement,-1);tile(t,shown++,v2,"Largest displacement");
        lab_ui_count(v3,sizeof v3,n->critical_point_count);tile(t,shown++,v3,"Critical points found");
    }
    if(s->mass_ok){number(v3,sizeof v3,LAB_FQ_MASS,s->mass.mass,s->mass.tolerance>0?s->mass.tolerance:-1);tile(t,shown++,v3,"Mass");}
    if(q->kind==LAB_Q_BUCKLING){const LabStructuralResult *path=paired_nonlinear(a,q,s->hash);if(path){const LabNonlinearResult *n=path->nonlinear;
        if(n->critical_point_count){number(v1,sizeof v1,LAB_FQ_FACTOR,n->critical_points[0].lambda_critical,-1);snprintf(v2,sizeof v2,"Nonlinear check · critical factor");}
        else{snprintf(v1,sizeof v1,"%s",lab_nonlinear_termination_name(n->termination));snprintf(v2,sizeof v2,"Nonlinear check · how the path ended");}
        tile(t,shown++,v1,v2);}}
    if(!shown)lab_leaf(t,(LabNodeSpec){.text="No numbers yet: nothing has been solved for this definition.",.ts={.size=lab_design()->t_caption,.role=LAB_ROLE_MUTED,.overflow=LAB_TEXT_WRAP}});
    lab_close(t);
}
static void evidence_block(LabApp *a,const LabQuestion *q,const Subject *s){
    LabTree *t=a->tree;const LabVerificationResult *ev=q->evidence?lab_hub_evidence(a,q->evidence,s->hash):NULL;
    if(!ev){caption(t,"No convergence study has run for this definition: only the value of one solve exists, and the numerical error of one solve is unknown.",LAB_ROLE_MUTED);}
    else{
        const LabNumericalEvidence *e=&ev->evidence;char name[LAB_NAME_CAP];snprintf(name,sizeof name,"%.80s",ev->study.metric);LabFormatKind kind=lab_ui_kind_of_unit(ev->study.unit);
        lab_kit_row_value(t,"ev-metric",0,"Measured",name,LAB_ROLE_TEXT);
        for(size_t i=0;i<ev->study.count;i++){const LabVerificationLevel *lv=ev->study.levels+i;char size[32],value[40],label[72],ix[16];lab_ui_number(size,sizeof size,LAB_FQ_LENGTH,lv->resolution,-1);lab_ui_number(value,sizeof value,kind,lv->value,-1);lab_ui_count(ix,sizeof ix,i+1);snprintf(label,sizeof label,"Level %s · %s",ix,size);
            char row[96];snprintf(row,sizeof row,"%s%s",value,lv->converged?"":" · did not converge");lab_kit_row_value(t,"ev-level",(unsigned)i,label,row,lv->converged?LAB_ROLE_TEXT:LAB_ROLE_WARNING);}
        lab_kit_row_value(t,"ev-trend",0,"Trend",lab_convergence_trend_name(e->trend),LAB_ROLE_TEXT);
        if(e->extrapolation_available){char order[24],extra[40],gci[40];lab_ui_number(order,sizeof order,LAB_FQ_FACTOR,e->observed_order,-1);lab_ui_number(extra,sizeof extra,kind,e->extrapolated_value,-1);lab_ui_number(gci,sizeof gci,kind,e->gci_absolute,-1);
            lab_kit_row_value(t,"ev-order",0,"Observed order",order,LAB_ROLE_TEXT);lab_kit_row_value(t,"ev-extra",0,"Extrapolated value",extra,LAB_ROLE_TEXT);lab_kit_row_value(t,"ev-gci",0,"Error estimate",gci,LAB_ROLE_TEXT);}
        else caption(t,"Order and extrapolation are not justified by these levels.",LAB_ROLE_MUTED);
        for(unsigned bit=1;bit<=32768;bit<<=1)if(e->warnings&bit)caption(t,lab_verification_warning(bit),LAB_ROLE_WARNING);
    }
}
static void details_block(LabApp *a,const LabQuestion *q,const Subject *s){
    LabTree *t=a->tree;const LabStructuralResult *r=s->result;if(!r){caption(t,"No field solve for this definition.",LAB_ROLE_MUTED);return;}
    char v[48],w[48];number(v,sizeof v,LAB_FQ_TIME,r->diagnostics.mesh_seconds+r->diagnostics.assembly_seconds+r->diagnostics.solve_seconds+r->diagnostics.recovery_seconds,-1);lab_kit_row_value(t,"d-time",0,"Solve time",v,LAB_ROLE_TEXT);
    lab_ui_count(v,sizeof v,lab_structural_node_count(r));lab_ui_count(w,sizeof w,lab_structural_element_count(r));char line[128];snprintf(line,sizeof line,"%s nodes · %s elements",v,w);lab_kit_row_value(t,"d-mesh",0,"Mesh",line,LAB_ROLE_TEXT);
    snprintf(line,sizeof line,"%s · %s",lab_compute_backend_name(r->compute.backend),r->nonlinear?(r->nonlinear->solver==LAB_NONLINEAR_SOLVER_DIRECT?"direct":"iterative"):"iterative");lab_kit_row_value(t,"d-solver",0,"Solver",line,LAB_ROLE_TEXT);
    for(unsigned bit=1;bit<=LAB_FEM_SECTION_MISMATCH;bit<<=1)if(r->diagnostics.warnings&bit)caption(t,lab_fem_warning(bit),LAB_ROLE_WARNING);
    (void)q;
}
static void termination_banner(LabTree *t,const LabStructuralResult *r){
    if(!r||!r->nonlinear){return;}const LabNonlinearResult *n=r->nonlinear;char text[240];
    if(n->complete){snprintf(text,sizeof text,"The path ended by a stop that was requested: %s.",lab_nonlinear_termination_name(n->termination));lab_kit_banner(t,"termination",LAB_BANNER_INFO,"Path complete",text);}
    else if(n->termination==LAB_NONLINEAR_TERMINATION_CRITICAL_POINT){snprintf(text,sizeof text,"The path stopped at a critical point (%s): the fields are the last stable equilibrium, not the state at the requested load.",lab_nonlinear_termination_name(n->termination));lab_kit_banner(t,"termination",LAB_BANNER_WARNING,"Stopped at a critical point",text);}
    else{snprintf(text,sizeof text,"Only part of the path was followed (%s): what is shown belongs to that part.",lab_nonlinear_termination_name(n->termination));lab_kit_banner(t,"termination",LAB_BANNER_WARNING,"Partial path",text);}
}
static void verdict_panel(LabApp *a,const LabQuestion *q,unsigned slot,bool compare){
    LabTree *t=a->tree;struct LabResultUi *ru=a->result_ui;Subject *s=&ru->subject[slot];const LabRequirement *rq=s->requirement;char cap[200];
    snprintf(cap,sizeof cap,"%s · %s",q->name,s->name);for(char *c=cap;*c;c++)*c=(char)toupper((unsigned char)*c);
    lab_leaf(t,(LabNodeSpec){.id="subject",.idx=slot,.text=cap,.ts={.size=lab_design()->t_caption,.weight=LAB_WEIGHT_MEDIUM,.role=LAB_ROLE_MUTED,.min_chars=10}});
    if(s->state.code){lab_kit_banner(t,"invalid",LAB_BANNER_ERROR,"This variant cannot be built",s->state.message);return;}
    if(!rq){
        lab_leaf(t,(LabNodeSpec){.text="No limit is set for this question",.ts={.size=lab_design()->t_title,.bold=true,.role=LAB_ROLE_MUTED,.overflow=LAB_TEXT_WRAP}});
        caption(t,q->kind==LAB_Q_NONLINEAR?"The core judges no limit for a nonlinear path: here is how the path ended and what it reached.":"Without a limit there is no verdict and no margin: only the numbers that were computed.",LAB_ROLE_MUTED);
        if(q->kind!=LAB_Q_NONLINEAR)lab_kit_button(t,"set-limit",slot,"Set a limit",LAB_ICON_NONE,LAB_BUTTON_SECONDARY,0,LAB_FIT);
        termination_banner(t,s->result);tiles(a,q,s);return;
    }
    if(!s->judged){lab_kit_banner(t,"unjudged",LAB_BANNER_ERROR,"The requirement cannot be judged",s->outcome_state.message);return;}
    const LabRequirementOutcome *o=&s->outcome;const LabRequirementCheck *c=o->count?&o->cases[o->governing]:NULL;
    lab_open(t,(LabNodeSpec){.id="verdict-row",.axis=LAB_LAY_ROW,.gap=12,.cross=LAB_CROSS_CENTER});
    lab_kit_verdict(t,"verdict",slot,look_of(o->verdict),lab_verdict_name(o->verdict));
    if(c&&c->margin_ok){char m[48],lo[40],hi[40],line[160];LabFormatKind mk=c->margin_difference?kind_of(rq):LAB_FQ_FACTOR;double spread=isfinite(c->margin_high)?(c->margin_high-c->margin_low)/2:-1;
        double even=c->margin_difference?0:1;lab_ui_number_against(m,sizeof m,mk,c->margin,spread,even);lab_ui_number_against(lo,sizeof lo,mk,c->margin_low,spread,even);if(isfinite(c->margin_high))lab_ui_number_against(hi,sizeof hi,mk,c->margin_high,spread,even);else snprintf(hi,sizeof hi,"unbounded");   /* the digits of the three numbers follow the one band, as in the API */
        snprintf(line,sizeof line,"Margin %s · band %s to %s",m,lo,hi);lab_leaf(t,(LabNodeSpec){.id="margin",.idx=slot,.text=line,.ts={.size=lab_design()->t_body,.weight=LAB_WEIGHT_MEDIUM,.role=role_of(o->verdict),.min_chars=8}});}
    lab_close(t);
    lab_leaf(t,(LabNodeSpec){.id="title",.idx=slot,.text=o->title,.ts={.size=compare?lab_design()->t_headline:lab_design()->t_title,.bold=true,.role=LAB_ROLE_TEXT,.overflow=LAB_TEXT_WRAP}});
    if(c&&c->why_text[0])lab_leaf(t,(LabNodeSpec){.id="why",.idx=slot,.text=c->why_text,.ts={.size=lab_design()->t_body,.role=LAB_ROLE_MUTED,.overflow=LAB_TEXT_WRAP}});
    BarData *b=&ru->bar[slot];*b=(BarData){.verdict=o->verdict,.has_margin=c&&c->margin_ok};if(b->has_margin){b->value=c->margin;b->low=c->margin_low;b->high=c->margin_high;}
    lab_leaf(t,(LabNodeSpec){.id="bar",.idx=slot,.w=LAB_FILL,.h=px(24),.draw=draw_bar,.user=b,.flags=LAB_NODE_DECORATION});
    if(c&&c->has_value&&c->limit_ok){char value[48],limit[48],line[160];lab_ui_number_against(value,sizeof value,kind_of(rq),c->value,c->has_band?c->band:-1,c->limit);number(limit,sizeof limit,kind_of(rq),c->limit,-1);
        snprintf(line,sizeof line,"Value %s · limit %s %s",value,rq->sense==LAB_REQ_AT_LEAST?"at least":"at most",limit);caption(t,line,LAB_ROLE_MUTED);}
    if(s->variant){char note[480];if(lab_assistant_proposal_note(a,s->variant,note,sizeof note))caption(t,note,LAB_ROLE_MUTED);}   /* a variant that a task of the Assistant proposed: who judged it, and what the core recorded of it (UI-3) */
    if(o->verdict==LAB_VERDICT_NOT_EVALUATED){
        if(!compare||s->variant)lab_kit_button(t,"run",slot,s->variant?"Solve this variant":"Run",LAB_ICON_PLAY,s->variant?LAB_BUTTON_SECONDARY:LAB_BUTTON_PRIMARY,q->active?LAB_NODE_DISABLED:0,LAB_FIT);   /* in Compare the variant's column offers it too: a proposal of the Assistant has no result of its own until it is solved */
    }
    /* trust: a label from the core and its sentence */
    LabConfidence level=o->confidence;const char *why=c?c->confidence_text:"";
    lab_kit_card_begin(t,"trust",slot,LAB_FILL,false,0);
    lab_open(t,(LabNodeSpec){.id="trust-row",.axis=LAB_LAY_ROW,.gap=8,.cross=LAB_CROSS_CENTER});lab_leaf(t,(LabNodeSpec){.text="Trust",.ts=lab_kit_caption(LAB_ROLE_MUTED)});lab_kit_confidence(t,"confidence",slot,bars_of(level),lab_confidence_name(level));lab_close(t);
    lab_leaf(t,(LabNodeSpec){.id="trust-text",.idx=slot,.text=why,.ts={.size=lab_design()->t_caption,.role=LAB_ROLE_TEXT,.overflow=LAB_TEXT_WRAP}});
    lab_kit_card_end(t);
    /* scope, next to the verdict; open by default unless the verdict is met (what is not verified matters most when it is not) */
    if(c){bool open=ru->scope_state==1||(ru->scope_state==0&&o->verdict!=LAB_VERDICT_MEETS);
        scope_lines(t,&c->scope,open);
        toggle_row(t,"scope-toggle",slot,"Scope",open?"fold":"show every item",open);}
    termination_banner(t,s->result);
    tiles(a,q,s);
    if(!compare){
        toggle_row(t,"evidence-toggle",slot,"Evidence","convergence study",ru->evidence_open);if(ru->evidence_open)evidence_block(a,q,s);
        toggle_row(t,"details-toggle",slot,"Details","solver, mesh, warnings",ru->details_open);if(ru->details_open)details_block(a,q,s);
    }
}

/* ---------- parts of the screen ---------- */
static float chips_h(void){return lab_design()->h_control+16;}
static void question_chip(LabTree *t,unsigned idx,const LabQuestion *q,bool is_selected){
    char tip[160];snprintf(tip,sizeof tip,"%s · %s",q->name,state_word(q));
    lab_open(t,(LabNodeSpec){.id="question",.idx=idx,.axis=LAB_LAY_ROW,.w=LAB_FIT_MAX(240),.h=px(lab_design()->h_compact),.padx=12,.gap=6,.cross=LAB_CROSS_CENTER,.paint=LAB_PAINT_CHIP,.flags=LAB_NODE_INTERACTIVE|(is_selected?LAB_NODE_SELECTED:0),.label=q->name,.tooltip=tip});
    if(q->active)lab_kit_state_glyph(t,"state",idx,LAB_STATE_RUNNING);else lab_kit_verdict(t,"state",idx,look_of_question(q),NULL);
    lab_leaf(t,(LabNodeSpec){.text=q->name,.ts={.size=lab_design()->t_caption,.weight=LAB_WEIGHT_MEDIUM,.role=is_selected?LAB_ROLE_ACCENT:LAB_ROLE_TEXT,.min_chars=6}});
    lab_close(t);
}
static float chip_width(const LabQuestion *q){const LabDesign *d=lab_design();return fminf(240,ceilf(lab_font_width_w(LAB_FONT_UI,q->name,d->t_caption,LAB_WEIGHT_MEDIUM)+12*2+14+6));}
static void chips_bar(LabApp *a,LabRect window){
    LabTree *t=a->tree;struct LabResultUi *ru=a->result_ui;const LabDesign *d=lab_design();const LabProject *p=lab_project(a->editor);
    bool variants=lab_variant_count(p)>0;
    float fixed=ceilf(lab_font_width_w(LAB_FONT_UI,"All requirements",d->t_caption,LAB_WEIGHT_MEDIUM)+24+14+6)+8+ceilf(lab_font_width_w(LAB_FONT_UI,"99 more",d->t_caption,LAB_WEIGHT_MEDIUM)+24+18)+8+(variants?330.f:0);
    float avail=fmaxf(0,window.w-24-fixed);size_t order[Q_MAX],n=0;float used=0;
    for(size_t i=0;i<ru->count;i++){float w=chip_width(&ru->list[i])+8;if(used+w>avail&&n>0)break;used+=w;order[n++]=i;}
    if(n<ru->count&&ru->question){bool seen=false;for(size_t k=0;k<n;k++)if(ru->list[order[k]].study==ru->question)seen=true;if(!seen){for(size_t i=0;i<ru->count;i++)if(ru->list[i].study==ru->question)order[n?n-1:0]=i;if(!n)n=1;}}
    ru->shown=n;
    lab_open(t,(LabNodeSpec){.id="chips",.axis=LAB_LAY_ROW,.h=px(chips_h()),.padx=12,.pady=8,.gap=8,.cross=LAB_CROSS_CENTER,.paint=LAB_PAINT_SECONDARY});
    lab_kit_chip(t,"all",0,"All requirements",ru->question==0?LAB_NODE_SELECTED:0,false);
    for(size_t k=0;k<n;k++){size_t i=order[k];question_chip(t,(unsigned)i,&ru->list[i],ru->list[i].study==ru->question);}
    if(n<ru->count){char more[32];snprintf(more,sizeof more,"%zu more",ru->count-n);lab_kit_chip(t,"more",0,more,0,true);}
    lab_kit_spacer(t,1);
    if(variants){
        static char variant_label[LAB_NAME_CAP+16];const LabVariant *v=ru->variant?lab_variant(p,ru->variant):lab_variant_at(p,0);snprintf(variant_label,sizeof variant_label,"%.40s",v?v->name:"Variant");
        const char *labels[]={"Baseline",variant_label,"Compare"};unsigned sel=ru->compare?2:ru->variant?1:0;lab_kit_segmented(t,"subject",labels,3,sel,64,false);
        if(lab_variant_count(p)>1)lab_kit_chip(t,"variants",0,"Variants",0,true);
    }
    lab_close(t);
    lab_kit_hairline(t,false);
}
/* The parameters a variant changes. which: 0 the baseline's value of each, 1 the variant's, 2 both ("1.4 mm → 1.6 mm"). Every length is the core library's. */
static void change_rows(LabApp *a,LabId variant,unsigned which){
    LabTree *t=a->tree;const LabProject *p=lab_project(a->editor);const LabVariant *v=lab_variant(p,variant);if(!v)return;
    LabVariantChange changes[LAB_VARIANT_OVERRIDES];size_t n=lab_variant_changes(p,v,changes,LAB_VARIANT_OVERRIDES);
    lab_kit_section_title(t,"CHANGED PARAMETERS");
    for(size_t i=0;i<n;i++){const LabVariantChange *c=&changes[i];char from[64],to[64],line[160];
        if(c->evaluated&&c->kind!=LAB_SCALAR){LabFormatKind k=c->kind==LAB_ANGLE?LAB_FQ_ANGLE:LAB_FQ_LENGTH;number(from,sizeof from,k,c->baseline_si,-1);number(to,sizeof to,k,c->variant_si,-1);}
        else{snprintf(from,sizeof from,"%.30s",c->baseline);snprintf(to,sizeof to,"%.30s",c->variant);}
        if(which==2)snprintf(line,sizeof line,"%s → %s",from,to);else snprintf(line,sizeof line,"%s",which?to:from);
        lab_kit_row_value(t,"change",(unsigned)i,c->name,line,LAB_ROLE_TEXT);}
    if(!n)caption(t,"This variant changes no parameter.",LAB_ROLE_MUTED);
}
/* Compare: for every requirement of the project, what the variant does against the baseline (counts and the core's own titles). */
static void variant_summary(LabApp *a,LabId variant,unsigned counts[4],char *worst_title,size_t cap){
    const LabProject *p=lab_project(a->editor);memset(counts,0,4*sizeof(unsigned));worst_title[0]=0;int worst=-1;
    for(size_t i=0;i<lab_requirement_count(p);i++){LabRequirementOutcome o;if(lab_hub_evaluate(a,lab_requirement_at(p,i),variant,true,&o).code)continue;counts[o.verdict==LAB_VERDICT_MEETS?0:o.verdict==LAB_VERDICT_FAILS?1:o.verdict==LAB_VERDICT_UNDETERMINED?2:3]++;
        int rank=o.verdict==LAB_VERDICT_FAILS?2:o.verdict==LAB_VERDICT_UNDETERMINED?1:0;if(rank>worst&&rank>0){worst=rank;snprintf(worst_title,cap,"%s",o.title);}}
}
static void decision_bar(LabApp *a,const LabQuestion *q){
    LabTree *t=a->tree;struct LabResultUi *ru=a->result_ui;const LabProject *p=lab_project(a->editor);const LabVariant *v=lab_variant(p,ru->variant);if(!v||!q)return;
    LabDefinitionMass base,var;bool mass=!lab_hub_mass(a,0,0,&base).code&&!lab_hub_mass(a,v->id,0,&var).code;
    unsigned counts[4];char worst[480];variant_summary(a,v->id,counts,worst,sizeof worst);
    lab_open(t,(LabNodeSpec){.id="decision",.axis=LAB_LAY_ROW,.h=px(lab_design()->h_primary+24),.padx=24,.gap=16,.cross=LAB_CROSS_CENTER,.paint=LAB_PAINT_SECONDARY});
    lab_open(t,(LabNodeSpec){.id="decision-text",.axis=LAB_LAY_COLUMN,.w=LAB_GROW(1),.gap=2});
    char line[320],a1[40],b1[40],c1[24],d1[24],e1[24];
    if(mass){number(a1,sizeof a1,LAB_FQ_MASS,var.mass,var.tolerance>0?var.tolerance:-1);number(b1,sizeof b1,LAB_FQ_MASS,var.mass-base.mass,-1);snprintf(line,sizeof line,"%s: mass %s (%s %s the baseline)",v->name,a1,b1[0]=='-'?b1+1:b1,var.mass>=base.mass?"above":"below");}
    else snprintf(line,sizeof line,"%s",v->name);
    lab_leaf(t,(LabNodeSpec){.id="decision-line",.text=line,.ts={.size=lab_design()->t_body,.weight=LAB_WEIGHT_MEDIUM,.role=LAB_ROLE_TEXT,.min_chars=10}});
    lab_ui_count(c1,sizeof c1,counts[0]);lab_ui_count(d1,sizeof d1,counts[1]);lab_ui_count(e1,sizeof e1,counts[2]);lab_ui_count(a1,sizeof a1,counts[3]);(void)b1;
    {char full[800];snprintf(full,sizeof full,"On the variant: %s MEETS · %s FAILS · %s UNDETERMINED · %s NOT_EVALUATED. %s",c1,d1,e1,a1,worst);size_t n=strnlen(full,sizeof line-1);memcpy(line,full,n);line[n]=0;}   /* the same 319 bytes as ever: gcc -O0 -Werror=format-truncation flagged the cut that this line has always made (Phase 24D: the only error of the debug configuration) */
    lab_leaf(t,(LabNodeSpec){.id="decision-sub",.text=line,.ts={.size=lab_design()->t_caption,.role=LAB_ROLE_MUTED,.min_chars=10}});
    lab_close(t);
    char label[LAB_NAME_CAP+24];snprintf(label,sizeof label,"Use variant %.60s",v->name);
    lab_kit_button(t,"keep",0,"Keep the baseline",LAB_ICON_NONE,LAB_BUTTON_SECONDARY,0,LAB_FIT);
    lab_kit_button(t,"promote",0,label,LAB_ICON_NONE,LAB_BUTTON_PRIMARY,0,LAB_FIT);
    (void)e1;lab_close(t);
}
static void promoted_banner(LabApp *a){
    LabTree *t=a->tree;struct LabResultUi *ru=a->result_ui;if(!ru->promoted_revision||ru->promoted_revision!=lab_project_revision(lab_project(a->editor)))return;
    char text[240];snprintf(text,sizeof text,"%s is now the baseline. The former baseline is kept as a variant. Undo returns to the way it was.",ru->promoted_name);
    lab_open(t,(LabNodeSpec){.id="promoted",.axis=LAB_LAY_ROW,.h=px(lab_design()->h_control+16),.padx=24,.gap=12,.cross=LAB_CROSS_CENTER,.paint=LAB_PAINT_BANNER_INFO});
    lab_leaf(t,(LabNodeSpec){.text=text,.w=LAB_GROW(1),.ts={.size=lab_design()->t_body,.role=LAB_ROLE_TEXT,.min_chars=10}});lab_kit_button(t,"undo-promotion",0,"Undo the promotion",LAB_ICON_UNDO,LAB_BUTTON_SECONDARY,0,LAB_FIT);lab_close(t);
}
static void draw_legend(LabTree *t,const LabLayNode *n,LabCanvas *c,void *user){
    (void)t;(void)user;LabRect r=lab_node_box(n);const unsigned steps=48;for(unsigned i=0;i<steps;i++)lab_rect(c,(LabRect){r.x+r.w*i/steps,r.y,r.w/steps+.5f,r.h},lab_result_view_color((double)i/(steps-1)));
}
static void model_panel(LabApp *a,const LabQuestion *q,LabRect view){
    LabTree *t=a->tree;struct LabResultUi *ru=a->result_ui;const Subject *s=&ru->subject[0];const LabStructuralResult *r=s->result;
    lab_open(t,(LabNodeSpec){.id="model",.axis=LAB_LAY_STACK,.w=LAB_GROW(1.1f),.h=LAB_FILL,.paint=LAB_PAINT_NONE});
    lab_leaf(t,(LabNodeSpec){.id="viewport"});
    if(ru->chart){   /* the chart has the panel under the row of tabs that floats at its top: nothing of the chart is covered by them */
        lab_open(t,(LabNodeSpec){.id="chart-slot",.axis=LAB_LAY_COLUMN,.w=LAB_FILL,.h=LAB_FILL,.pad_t=lab_design()->h_control+16});
        lab_leaf(t,(LabNodeSpec){.id="chart",.w=LAB_FILL,.h=LAB_GROW(1),.flags=LAB_NODE_DECORATION});lab_close(t);}
    if(!r){
        lab_open(t,(LabNodeSpec){.id="nofield",.axis=LAB_LAY_COLUMN,.w=LAB_FILL,.h=LAB_FILL,.main=LAB_MAIN_CENTER,.cross=LAB_CROSS_CENTER,.gap=8});
        lab_leaf(t,(LabNodeSpec){.text="No field to draw",.ts={.size=lab_design()->t_title,.bold=true,.role=LAB_ROLE_MUTED}});
        lab_leaf(t,(LabNodeSpec){.text=s->variant?"This variant has not been solved.":"Nothing has been solved for this definition yet.",.ts=lab_kit_body(LAB_ROLE_MUTED)});lab_close(t);
    }
    lab_close(t);
    /* tabs and the legend float over the model */
    if(r){
        lab_layer_begin(t,(LabLayerSpec){.layer=LAB_LAYER_HUD,.place=LAB_PLACE_INSIDE_TOP,.anchor=view,.id="fields",.w=((LabSize){LAB_SZ_FIT,0,0,fmaxf(120,view.w-24)})});
        lab_open(t,(LabNodeSpec){.id="fields",.axis=LAB_LAY_ROW,.pad=4,.gap=6,.paint=LAB_PAINT_HUD,.cross=LAB_CROSS_CENTER});
        const char *names[2];unsigned n=lab_result_view_fields(r,names);const char *tabs[3];unsigned count=0,sel=0;
        for(unsigned i=0;i<n;i++)tabs[count++]=names[i];
        if(r->nonlinear&&r->nonlinear->increment_count){tabs[count++]="Path";if(ru->chart)sel=count-1;else sel=ru->field.field<n?ru->field.field:0;}else sel=ru->field.field<n?ru->field.field:0;
        lab_kit_segmented(t,"field",tabs,count,sel,56,false);
        if(r->mode_count>1&&!ru->chart){char label[32],ix[16];lab_ui_count(ix,sizeof ix,ru->field.mode%r->mode_count+1);snprintf(label,sizeof label,"Mode %s",ix);lab_kit_chip(t,"mode",0,label,0,true);}
        lab_close(t);lab_layer_end(t);
        if(!ru->chart){
            lab_layer_begin(t,(LabLayerSpec){.layer=LAB_LAYER_HUD,.place=LAB_PLACE_INSIDE_BOTTOM,.anchor=view,.id="legend",.w=((LabSize){LAB_SZ_FIT,0,0,fmaxf(120,view.w-24)})});
            lab_open(t,(LabNodeSpec){.id="legend",.axis=LAB_LAY_COLUMN,.pad=8,.gap=4,.paint=LAB_PAINT_HUD});
            char text[160];const LabLegend *lg=&ru->legend;
            if(lg->valid){char lo[40],hi[40];number(lo,sizeof lo,lg->kind,lg->lo,-1);number(hi,sizeof hi,lg->kind,lg->hi,-1);snprintf(text,sizeof text,"%s · %s to %s",lg->quantity,lo,hi);
                lab_leaf(t,(LabNodeSpec){.id="legend-title",.text=text,.ts={.size=lab_design()->t_caption,.weight=LAB_WEIGHT_MEDIUM,.role=LAB_ROLE_TEXT,.min_chars=8}});
                lab_leaf(t,(LabNodeSpec){.id="ramp",.w=LAB_FILL,.h=px(10),.draw=draw_legend,.flags=LAB_NODE_DECORATION});}
            if(lg->arbitrary){const char *what=q->kind==LAB_Q_BUCKLING?"Buckling mode":"Vibration mode";snprintf(text,sizeof text,"%s · shape only; the amplitude is arbitrary",what);}
            else if(ru->field.deformed&&lg->exaggeration>0){char k[32];number(k,sizeof k,LAB_FQ_FACTOR,lg->exaggeration,.1*lg->exaggeration);snprintf(text,sizeof text,"Deformation magnified ×%s so that it can be seen",k);}
            else text[0]=0;
            if(text[0])lab_leaf(t,(LabNodeSpec){.id="legend-note",.text=text,.ts={.size=lab_design()->t_caption,.role=LAB_ROLE_MUTED,.overflow=LAB_TEXT_WRAP}});
            lab_close(t);lab_layer_end(t);
        }
    }
}
static void overview(LabApp *a){
    LabTree *t=a->tree;struct LabResultUi *ru=a->result_ui;const LabProject *p=lab_project(a->editor);
    lab_open(t,(LabNodeSpec){.id="overview",.axis=LAB_LAY_COLUMN,.w=LAB_GROW(1),.pad=24,.gap=8,.flags=LAB_NODE_SCROLL_Y});
    lab_leaf(t,(LabNodeSpec){.text="All requirements",.ts=lab_kit_title()});
    const LabVariant *v=ru->variant?lab_variant(p,ru->variant):NULL;char sub[160];snprintf(sub,sizeof sub,"Judged on the %s, from every result this project has.",v?v->name:"baseline");caption(t,sub,LAB_ROLE_MUTED);
    size_t total=lab_requirement_count(p);unsigned counts[4]={0};
    if(!total)caption(t,"The model has no requirement yet. A question's limit is a requirement: set it in Study.",LAB_ROLE_MUTED);
    for(size_t i=0;i<total;i++){
        const LabRequirement *r=lab_requirement_at(p,i);LabRequirementOutcome o;LabResult res=lab_hub_evaluate(a,r,ru->variant,ru->variant!=0,&o);
        LabVerdict verdict=res.code?LAB_VERDICT_NOT_EVALUATED:o.verdict;counts[verdict==LAB_VERDICT_MEETS?0:verdict==LAB_VERDICT_FAILS?1:verdict==LAB_VERDICT_UNDETERMINED?2:3]++;
        lab_open(t,(LabNodeSpec){.id="req",.idx=(unsigned)i,.axis=LAB_LAY_ROW,.h=px(lab_design()->h_control+8),.padx=10,.gap=12,.cross=LAB_CROSS_CENTER,.paint=LAB_PAINT_ROW,.flags=LAB_NODE_INTERACTIVE,.label=r->name});
        lab_kit_verdict(t,"v",(unsigned)i,look_of(verdict),NULL);
        lab_leaf(t,(LabNodeSpec){.text=r->name,.w=LAB_GROW(1),.ts={.size=lab_design()->t_body,.role=LAB_ROLE_TEXT,.min_chars=8}});
        lab_leaf(t,(LabNodeSpec){.text=lab_verdict_name(verdict),.w=((LabSize){LAB_SZ_FIT,0,96,0}),.ts={.size=lab_design()->t_caption,.weight=LAB_WEIGHT_MEDIUM,.role=role_of(verdict)}});
        if(!res.code&&o.count&&o.cases[o.governing].margin_ok){char m[40],line[64];number(m,sizeof m,LAB_FQ_FACTOR,o.cases[o.governing].margin,-1);snprintf(line,sizeof line,"Margin %s",m);lab_leaf(t,(LabNodeSpec){.text=line,.w=((LabSize){LAB_SZ_FIT,0,90,0}),.ts=lab_kit_caption(LAB_ROLE_MUTED)});}
        else lab_leaf(t,(LabNodeSpec){.text=res.code?"no margin":o.count&&o.cases[o.governing].why==LAB_WHY_STALE?"out of date":"no margin",.w=((LabSize){LAB_SZ_FIT,0,90,0}),.ts=lab_kit_caption(LAB_ROLE_MUTED)});
        lab_leaf(t,(LabNodeSpec){.text=res.code?"":lab_confidence_name(o.confidence),.w=((LabSize){LAB_SZ_FIT,0,100,0}),.ts=lab_kit_caption(LAB_ROLE_MUTED)});
        lab_close(t);
    }
    if(total){char c0[16],c1[16],c2[16],c3[16],line[200];lab_ui_count(c0,sizeof c0,counts[0]);lab_ui_count(c1,sizeof c1,counts[1]);lab_ui_count(c2,sizeof c2,counts[2]);lab_ui_count(c3,sizeof c3,counts[3]);
        snprintf(line,sizeof line,"%s MEETS · %s FAILS · %s UNDETERMINED · %s NOT_EVALUATED",c0,c1,c2,c3);lab_leaf(t,(LabNodeSpec){.id="summary",.text=line,.ts={.size=lab_design()->t_caption,.role=LAB_ROLE_MUTED,.overflow=LAB_TEXT_WRAP},.pad_t=8});
        caption(t,"A requirement that is met says nothing beyond its scope; one that is not evaluated has nothing to judge yet.",LAB_ROLE_MUTED);}
    lab_close(t);
}
static void empty_state(LabApp *a){
    LabTree *t=a->tree;
    lab_open(t,(LabNodeSpec){.id="empty",.axis=LAB_LAY_COLUMN,.w=LAB_FILL,.h=LAB_GROW(1),.main=LAB_MAIN_CENTER,.cross=LAB_CROSS_CENTER,.gap=12});
    lab_leaf(t,(LabNodeSpec){.text="There is no answer to read yet",.ts={.size=lab_design()->t_title,.bold=true,.role=LAB_ROLE_MUTED}});
    lab_leaf(t,(LabNodeSpec){.text="Ask a question of the model in Study, run it, and its result appears here.",.ts=lab_kit_body(LAB_ROLE_MUTED)});
    lab_kit_button(t,"go-study",0,"Go to Study",LAB_ICON_NONE,LAB_BUTTON_PRIMARY,0,LAB_FIT);lab_close(t);
}

/* ---------- declaration ---------- */
void lab_result_declare(LabApp *a,LabRect window,LabRect reserved){
    LabTree *t=a->tree;struct LabResultUi *ru=a->result_ui;const LabDesign *d=lab_design();gather(a);prepare(a);const LabQuestion *q=selected(ru);
    bool bar=q&&ru->variant,promoted=ru->promoted_revision&&ru->promoted_revision==lab_project_revision(lab_project(a->editor));
    float bottom=(bar?d->h_primary+24+1:0)+(promoted?d->h_control+16:0);
    float body_h=reserved.y-d->toolbar_h-chips_h()-1-bottom;
    float column=fmaxf(360,fminf(560,window.w*.46f));
    LabRect view={column,d->toolbar_h+chips_h()+1,window.w-column,body_h};ru->viewport=view;
    bool single=q&&!ru->compare;a->viewport=single?view:(LabRect){0,0,0,0};
    lab_open(t,(LabNodeSpec){.id="body",.axis=LAB_LAY_COLUMN,.h=LAB_GROW(1)});
    chips_bar(a,window);
    if(!ru->count&&!ru->question&&!lab_requirement_count(lab_project(a->editor)))empty_state(a);
    else if(!q)overview(a);
    else if(ru->compare){
        lab_open(t,(LabNodeSpec){.id="compare",.axis=LAB_LAY_ROW,.h=LAB_GROW(1),.pad=24,.gap=24,.cross=LAB_CROSS_STRETCH});
        for(unsigned slot=0;slot<2;slot++){
            lab_open(t,(LabNodeSpec){.id="column",.idx=slot,.axis=LAB_LAY_COLUMN,.w=LAB_GROW(1),.pad=16,.gap=8,.paint=slot?LAB_PAINT_RAISED:LAB_PAINT_CARD,.flags=LAB_NODE_SCROLL_Y});
            verdict_panel(a,q,slot,true);
            if(ru->variant)change_rows(a,ru->variant,slot?1:0);
            lab_close(t);
        }
        lab_close(t);
    }else{
        lab_open(t,(LabNodeSpec){.id="work",.axis=LAB_LAY_ROW,.h=LAB_GROW(1)});
        lab_open(t,(LabNodeSpec){.id="answer",.axis=LAB_LAY_COLUMN,.w=px(column),.pad=24,.gap=10,.flags=LAB_NODE_SCROLL_Y});
        verdict_panel(a,q,0,false);
        if(ru->req_count>1){lab_kit_section_title(t,"LIMITS OF THIS QUESTION");lab_open(t,(LabNodeSpec){.id="limits",.axis=LAB_LAY_COLUMN,.gap=4});
            for(unsigned i=0;i<ru->req_count;i++){lab_open(t,(LabNodeSpec){.id="limit",.idx=i,.axis=LAB_LAY_ROW,.h=px(32),.padx=8,.gap=8,.cross=LAB_CROSS_CENTER,.paint=LAB_PAINT_ROW,.flags=LAB_NODE_INTERACTIVE|(i==ru->req_index?LAB_NODE_SELECTED:0),.label=ru->reqs[i]->name});
                lab_kit_verdict(t,"g",i,look_of(ru->req_outcomes[i].verdict),NULL);lab_leaf(t,(LabNodeSpec){.text=ru->reqs[i]->name,.w=LAB_GROW(1),.ts={.size=d->t_body,.role=LAB_ROLE_TEXT,.min_chars=8}});lab_close(t);}
            lab_close(t);}
        if(ru->variant)change_rows(a,ru->variant,2);
        lab_close(t);
        model_panel(a,q,view);
        lab_close(t);
    }
    promoted_banner(a);
    if(bar)decision_bar(a,q);
    lab_close(t);
}

/* ---------- the model and the chart, drawn after the tree ---------- */
void lab_result_render(LabApp *a){
    if(!lab_result_active(a)){return;}struct LabResultUi *ru=a->result_ui;const LabQuestion *q=selected(ru);if(!q||ru->compare)return;
    const Subject *s=&ru->subject[0];const LabStructuralResult *r=s->result;ru->legend=(LabLegend){0};
    if(!r||ru->chart)return;
    LabVec3 lo,hi;uint64_t key=s->hash^((uint64_t)q->study<<1);
    if(ru->framed_question!=q->study||ru->framed_variant!=ru->variant||ru->framed_hash!=key){   /* a different answer: the camera goes to it */
        ru->framed_question=q->study;ru->framed_variant=ru->variant;ru->framed_hash=key;
        if(lab_result_view_bounds(r,&lo,&hi)){a->camera.target=lab_mul(lab_add(lo,hi),.5);LabVec3 d=lab_sub(hi,lo);a->camera.distance=fmax(.01,2.0*sqrt(lab_dot(d,d)));a->camera.orthographic=false;a->camera.yaw=-LAB_PI/3;a->camera.pitch=.55;}
    }
    lab_render_scene(&a->canvas,lab_project(a->editor),0,&a->camera,a->viewport);
    lab_result_view_draw(a,r,a->viewport,&ru->field,&ru->legend);
}
void lab_result_chart(LabApp *a){
    if(!lab_result_active(a)){return;}struct LabResultUi *ru=a->result_ui;if(!ru->chart||ru->compare)return;
    const Subject *s=&ru->subject[0];if(!s->result||!s->result->nonlinear||!s->result->nonlinear->increment_count)return;
    LabRect area;if(!lab_node_rect_named(a->tree,"chart",0,&area))return;
    LabRect old=a->canvas.clip;a->canvas.clip=area;lab_curve_view_draw(a,&ru->curves,s->result->nonlinear,area);a->canvas.clip=old;
    if(ru->curves.leave)ru->chart=false;
}

/* ---------- what was clicked ---------- */
void lab_result_after_run(LabApp *a){
    if(!lab_result_active(a))return;
    LabTree *t=a->tree;struct LabResultUi *ru=a->result_ui;unsigned i;const LabProject *p=lab_project(a->editor);const LabQuestion *q=selected(ru);
    if(lab_clicked(t,"all")){ru->question=0;}
    if(lab_clicked_idx(t,"question",&i)&&i<ru->count){lab_result_select(a,ru->list[i].study);q=selected(ru);}
    if(lab_clicked(t,"more"))lab_ui_overlay_open(&a->ui,lab_id("more-results"),LAB_LAYER_POPOVER,false);
    if(lab_clicked(t,"variants"))lab_ui_overlay_open(&a->ui,lab_id("variant-list"),LAB_LAYER_POPOVER,false);
    if(lab_clicked_idx(t,"subject",&i)){if(i==0){ru->variant=0;ru->compare=false;}else{if(!ru->variant)ru->variant=lab_variant_at(p,0)->id;ru->compare=i==2;}}
    if(lab_clicked_idx(t,"req",&i)&&i<lab_requirement_count(p)){const LabRequirement *r=lab_requirement_at(p,i);if(r->count){lab_result_select(a,r->study[0]);}}
    if(lab_clicked(t,"go-study"))lab_app_open_chapter(a,LAB_CHAPTER_STUDY);
    if(!q)return;
    if(lab_clicked_idx(t,"limit",&i))ru->req_index=i;
    if(lab_clicked_idx(t,"scope-toggle",&i)){bool open=ru->scope_state==1||(ru->scope_state==0&&ru->subject[i<2?i:0].judged&&ru->subject[i<2?i:0].outcome.verdict!=LAB_VERDICT_MEETS);ru->scope_state=open?2:1;}
    if(lab_clicked(t,"evidence-toggle"))ru->evidence_open=!ru->evidence_open;
    if(lab_clicked(t,"details-toggle"))ru->details_open=!ru->details_open;
    if(lab_clicked_idx(t,"set-limit",&i)){lab_study_select(a,q->study);lab_study_open_row(a,4);lab_app_open_chapter(a,LAB_CHAPTER_STUDY);}
    if(lab_clicked_idx(t,"run",&i)){LabResult r=lab_hub_solve_question(a,q->study,ru->variant);if(r.code)snprintf(ru->message,sizeof ru->message,"%s",r.message);}
    const Subject *s=&ru->subject[0];
    if(lab_clicked_idx(t,"field",&i)){const char *names[2];unsigned n=s->result?lab_result_view_fields(s->result,names):2;
        if(i<n){ru->chart=false;ru->field.field=i;}else ru->chart=true;}
    if(lab_clicked(t,"mode")&&s->result&&s->result->mode_count)ru->field.mode=(ru->field.mode+1)%s->result->mode_count;
    if(lab_clicked(t,"keep")){ru->variant=0;ru->compare=false;}
    if(lab_clicked(t,"promote")&&ru->variant){
        const LabVariant *v=lab_variant(p,ru->variant);char name[LAB_NAME_CAP];snprintf(name,sizeof name,"%s",v?v->name:"The variant");
        LabResult r=lab_apply(a->editor,&(LabCommand){.kind=LAB_PROMOTE_VARIANT,.id=ru->variant,.other=1});lab_app_status(a,r);
        if(!r.code){snprintf(ru->promoted_name,sizeof ru->promoted_name,"%s",name);ru->promoted_revision=lab_project_revision(lab_project(a->editor));ru->variant=0;ru->compare=false;}else snprintf(ru->message,sizeof ru->message,"%s",r.message);
    }
    if(lab_clicked(t,"undo-promotion")){lab_app_status(a,lab_undo(a->editor));ru->promoted_revision=0;lab_readable_attribute(a,"undo","Undo of a promoted variant");}
}
void lab_result_overlays(LabApp *a){
    if(!lab_result_active(a))return;
    LabTree *t=a->overlay_tree;struct LabResultUi *ru=a->result_ui;LabRect anchor;const LabProject *p=lab_project(a->editor);
    if(lab_node_rect_named(a->tree,"more",0,&anchor)&&lab_kit_popover_begin(t,&a->ui,"more-results",anchor,LAB_PLACE_BELOW,420)){
        lab_open(t,(LabNodeSpec){.id="all",.axis=LAB_LAY_COLUMN,.h=((LabSize){LAB_SZ_FIT,0,0,360}),.gap=2,.flags=LAB_NODE_SCROLL_Y});
        for(size_t i=0;i<ru->count;i++){lab_open(t,(LabNodeSpec){.id="listed",.idx=(unsigned)i,.axis=LAB_LAY_ROW,.h=px(32),.padx=8,.gap=8,.cross=LAB_CROSS_CENTER,.paint=LAB_PAINT_ROW,.flags=LAB_NODE_INTERACTIVE,.label=ru->list[i].name});
            lab_kit_verdict(t,"g",(unsigned)i,look_of_question(&ru->list[i]),NULL);lab_leaf(t,(LabNodeSpec){.text=ru->list[i].name,.w=LAB_GROW(1),.ts={.size=lab_design()->t_body,.role=LAB_ROLE_TEXT,.min_chars=8}});lab_leaf(t,(LabNodeSpec){.text=state_word(&ru->list[i]),.ts=lab_kit_caption(LAB_ROLE_MUTED)});lab_close(t);}
        lab_close(t);lab_kit_popover_end(t);
    }
    if(lab_node_rect_named(a->tree,"variants",0,&anchor)&&lab_kit_popover_begin(t,&a->ui,"variant-list",anchor,LAB_PLACE_BELOW,340)){
        lab_kit_section_title(t,"VARIANTS");
        for(size_t i=0;i<lab_variant_count(p);i++){const LabVariant *v=lab_variant_at(p,i);lab_model_menu_item(t,"variant",(unsigned)i,v->name,v->note,LAB_ICON_ASSEMBLY);}
        lab_kit_popover_end(t);
    }
}
void lab_result_overlays_after(LabApp *a){
    if(!lab_result_active(a))return;
    LabTree *t=a->overlay_tree;struct LabResultUi *ru=a->result_ui;unsigned i;const LabProject *p=lab_project(a->editor);
    if(lab_clicked_idx(t,"listed",&i)&&i<ru->count){lab_ui_overlay_close(&a->ui,lab_id("more-results"));lab_result_select(a,ru->list[i].study);}
    if(lab_clicked_idx(t,"variant",&i)&&i<lab_variant_count(p)){lab_ui_overlay_close(&a->ui,lab_id("variant-list"));ru->variant=lab_variant_at(p,i)->id;}
}
bool lab_result_event(LabApp *a,const LabEvent *e){(void)a;(void)e;return false;}
