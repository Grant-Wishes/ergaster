#include "app.h"
#include "results.h"
#include "questions.h"
#include "engineering_fields.h"
#include <ctype.h>
#include <inttypes.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* The Model chapter, section Shape: a source list at the left (Shape / Circuit / Code, two levels), the model in the middle with a floating tool palette and anchored dimensions, a short inspector at the
   right (what it is, its few dimensions, what it measures; "Details" holds the expressions, parameters and provenance), and the strip of questions under the model. Declared with the layout engine;
   the editing operations are the ones of the CAD editor (src/app/cad_editor.c), so no capability was lost by the migration. */
enum { STUDY_MAX=24 };
static float lead_px(float size){return roundf(size*lab_design()->lead);}
/* The strip is as tall as its content needs at the current text size: caption, a card (padding, name, state) and the padding around them. */
static float strip_h(void){const LabDesign *d=lab_design();return ceilf(24+lead_px(d->t_caption)+6+24+lead_px(d->t_body)+4+fmaxf(lead_px(d->t_caption),14)+2);}
float lab_model_strip_height(void);
typedef enum { REC_NONE,REC_NEW_PART,REC_SKETCH,REC_EXTRUDE } Recommendation;
/* Element and field identifiers kept from the old editor: the console, the acceptance and the Tab chain know them. */
enum { F_FEATURE_NAME=400,F_EXPR0=401,F_EXPR1=402,F_PART_NAME=410,F_POSITION=411,F_ELEMENT=420,F_CONSTRAINT=460,F_ADD_NAME=800,F_ADD_EXPR=801,F_PARAMETER=2000 };
enum { NOTE_BOUNDS_X=1,NOTE_BOUNDS_Y,NOTE_BOUNDS_Z,NOTE_WIDTH=20,NOTE_HEIGHT,NOTE_MEASURE=30 };
struct LabModelUi {
    LabAnnotations notes;unsigned hovered_note,selected_note;
    bool details;char hint[96];
    LabStudyInfo studies[STUDY_MAX];size_t study_count,shown;
    Recommendation recommended;bool section_primary;LabRect viewport;
};
bool lab_model_init(LabApp *a){a->model=calloc(1,sizeof *a->model);return a->model!=NULL;}
void lab_model_destroy(LabApp *a){free(a->model);a->model=NULL;}
/* The Model chapter is declared with the layout engine in all three of its sections, unless a thermal or fluid network (still hosted) is open. */
bool lab_model_active(const LabApp *a){return a->model&&!a->simple&&a->cad_mode&&(a->workspace==LAB_WORKSPACE_BUILD||a->workspace==LAB_WORKSPACE_WIRE||a->workspace==LAB_WORKSPACE_CODE)&&!a->fluid_panel&&!a->thermal_panel;}

float lab_model_strip_height(void){return strip_h();}
/* ---------- text helpers ---------- */
/* Every number of this chapter is formatted by the core library (R5): the digits of a length come from the kind of quantity and, where there is one, from its band, never from a rounding of ours. */
static void format_length(char *out,size_t cap,double meters){lab_ui_number(out,cap,LAB_FQ_LENGTH,meters,-1);}
static void format_value(char *out,size_t cap,LabUnitKind kind,double value){
    if(kind==LAB_LENGTH)format_length(out,cap,value);else if(kind==LAB_ANGLE)lab_ui_number(out,cap,LAB_FQ_ANGLE,value,-1);
    else if(value==floor(value)&&fabs(value)<1e9){char digits[32];lab_ui_count(digits,sizeof digits,(unsigned long)fabs(value));snprintf(out,cap,"%s%s",value<0?"-":"",digits);}   /* a count is shown as it is */
    else lab_ui_number(out,cap,LAB_FQ_FACTOR,value,-1);
}
static bool literal(const char *e){char *end;strtod(e,&end);if(end==e)return false;while(isspace((unsigned char)*end)||isalpha((unsigned char)*end))end++;return !*end;}
static const char *feature_title(LabFeatureType t){static const char *n[]={"Sketch","Extrude","Revolve","Linear pattern","Radial pattern","Mirror","Plane","Union","Cut","Intersect"};return (unsigned)t<=LAB_FEATURE_LAST?n[t]:"Feature";}
static const char *element_title(unsigned t){static const char *n[]={"Point","Line","Rectangle","Circle","Arc","Polygon"};return t<6?n[t]:"Element";}
static LabIcon feature_icon(LabFeatureType t){return t==LAB_FEATURE_SKETCH?LAB_ICON_SKETCH:t==LAB_FEATURE_REVOLVE?LAB_ICON_REVOLVE:t==LAB_FEATURE_EXTRUDE?LAB_ICON_EXTRUDE:LAB_ICON_PATTERN;}
static LabSize px(float v){return LAB_PX(v);}

/* ---------- small builders ---------- */
void lab_model_caption(LabTree *t,const char *text,LabRole role);
static void caption(LabTree *t,const char *text,LabRole role){lab_leaf(t,(LabNodeSpec){.text=text,.ts={.size=lab_design()->t_caption,.role=role,.overflow=LAB_TEXT_WRAP}});}
static void group_title(LabTree *t,const char *text){lab_leaf(t,(LabNodeSpec){.id="group",.text=text,.ts=lab_kit_text_style(lab_design()->t_caption,true,LAB_ROLE_MUTED),.pad_t=8,.pad_b=2});}
static void list_row(LabTree *t,const char *id,unsigned idx,LabIcon icon,const char *label,const char *trailing,unsigned depth,unsigned flags,LabRole role){
    lab_open(t,(LabNodeSpec){.id=id,.idx=idx,.axis=LAB_LAY_ROW,.h=px(30),.pad_l=8+depth*16,.pad_r=8,.gap=8,.cross=LAB_CROSS_CENTER,.paint=LAB_PAINT_ROW,.flags=LAB_NODE_INTERACTIVE|flags,.label=label});
    if(icon)lab_leaf(t,(LabNodeSpec){.icon=icon,.icon_size=16,.ts={.role=(flags&LAB_NODE_SELECTED)?LAB_ROLE_ACCENT:LAB_ROLE_MUTED}});
    lab_leaf(t,(LabNodeSpec){.text=label,.w=LAB_GROW(1),.ts={.size=lab_design()->t_body,.role=role,.min_chars=5}});
    if(trailing&&*trailing)lab_leaf(t,(LabNodeSpec){.text=trailing,.ts=lab_kit_caption(LAB_ROLE_MUTED)});
    lab_close(t);
}
static unsigned field_row(LabTree *t,unsigned field_id,unsigned idx,const char *label,const char *value,float w){
    lab_open(t,(LabNodeSpec){.id="row",.idx=field_id*8+idx,.axis=LAB_LAY_ROW,.gap=12,.cross=LAB_CROSS_CENTER,.h=px(lab_design()->h_control)});
    lab_leaf(t,(LabNodeSpec){.id="label",.text=label,.w=LAB_GROW(1),.ts={.size=lab_design()->t_body,.role=LAB_ROLE_TEXT,.min_chars=6}});
    lab_leaf(t,(LabNodeSpec){.id="field",.leaf=LAB_LEAF_FIELD,.field_id=field_id,.text=value,.w=px(w),.h=px(lab_design()->h_control)});
    lab_close(t);return field_id;
}
static bool got(const LabApp *a,unsigned field_id,char *out,size_t cap){return lab_field_result(a->tree,field_id,out,cap);}

/* ---------- data ---------- */
static const LabEvaluatedFeature *evaluated(const LabApp *a,LabId id){return lab_cad_feature(a->cad,id);}
static bool has_dependent(const LabProject *p,LabId feature){for(size_t i=0;i<lab_feature_count(p);i++)if(lab_feature_at(p,i)->input==feature)return true;return false;}
static Recommendation recommendation(const LabApp *a){
    const LabProject *p=lab_project(a->editor);
    if(a->sketch_mode)return REC_NONE;
    if(!lab_entity_count(p))return REC_NEW_PART;
    const LabEntity *part=lab_entity(p,a->selected);
    if(part&&part->type==LAB_PART&&!a->selected_feature){bool any=false;for(size_t i=0;i<lab_feature_count(p);i++)if(lab_feature_at(p,i)->part==part->id)any=true;if(!any)return REC_SKETCH;}
    const LabFeature *f=lab_feature(p,a->selected_feature);
    if(f&&f->type==LAB_FEATURE_SKETCH&&!has_dependent(p,f->id)){const LabEvaluatedFeature *v=evaluated(a,f->id);if(v&&!v->status.code&&v->profile.count>0)return REC_EXTRUDE;}
    return REC_NONE;
}
static int study_order(const LabStudyInfo *s){return s->attention?0:s->phase==LAB_STATE_READY?1:2;}
static void gather_studies(LabApp *a){
    struct LabModelUi *m=a->model;LabStudyInfo all[STUDY_MAX];size_t n=lab_app_studies(a,all,STUDY_MAX);m->study_count=0;
    for(int group=0;group<3;group++)for(size_t i=0;i<n;i++)if(study_order(&all[i])==group)m->studies[m->study_count++]=all[i];
}

/* ---------- source list ---------- */
static void source_list(LabApp *a,float width){
    LabTree *t=a->tree;const LabProject *p=lab_project(a->editor);
    lab_open(t,(LabNodeSpec){.id="source",.axis=LAB_LAY_COLUMN,.w=px(width),.paint=LAB_PAINT_SURFACE});
    lab_open(t,(LabNodeSpec){.id="list",.axis=LAB_LAY_COLUMN,.h=LAB_GROW(1),.pad=8,.gap=2,.flags=LAB_NODE_SCROLL_Y});
    group_title(t,"SHAPE");
    if(!lab_entity_count(p))caption(t,"None yet",LAB_ROLE_MUTED);
    for(size_t i=0;i<lab_entity_count(p);i++){
        const LabEntity *e=lab_entity_at(p,i);bool shape=lab_app_section(a)==LAB_SECTION_SHAPE,active=shape&&e->id==a->selected,expanded=active&&!a->part_collapsed;unsigned features=0;
        for(size_t j=0;j<lab_feature_count(p);j++)if(lab_feature_at(p,j)->part==e->id)features++;
        char trailing[32]="";if(!expanded&&features)snprintf(trailing,sizeof trailing,"%u feature%s",features,features==1?"":"s");
        unsigned depth=0;for(LabId par=e->parent;par&&depth<4;){const LabEntity *pe=lab_entity(p,par);if(!pe)break;par=pe->parent;depth++;}
        list_row(t,"part",(unsigned)i,e->type==LAB_ASSEMBLY?LAB_ICON_ASSEMBLY:expanded?LAB_ICON_DOWN:LAB_ICON_CHEVRON,e->name,trailing,depth,active&&!a->selected_feature?LAB_NODE_SELECTED:0,LAB_ROLE_TEXT);
        if(!expanded)continue;
        for(size_t j=0;j<lab_feature_count(p);j++){const LabFeature *f=lab_feature_at(p,j);if(f->part!=e->id)continue;const LabEvaluatedFeature *v=evaluated(a,f->id);
            list_row(t,"feature",(unsigned)j,feature_icon(f->type),f->name,v&&v->status.code?"Needs a look":"",depth+1,f->id==a->selected_feature?LAB_NODE_SELECTED:0,v&&v->status.code?LAB_ROLE_WARNING:LAB_ROLE_TEXT);}
    }
    LabSection section=lab_app_section(a);
    group_title(t,"CIRCUIT");
    if(!lab_device_count(p)&&!lab_enet_count(p))caption(t,"None yet",LAB_ROLE_MUTED);
    for(size_t i=0;i<lab_device_count(p)&&i<40;i++){const LabElectricalDevice *d=lab_device_at(p,i);list_row(t,"device",(unsigned)i,LAB_ICON_WIRE,d->name,"",0,section==LAB_SECTION_CIRCUIT&&d->id==a->electrical_selected?LAB_NODE_SELECTED:0,LAB_ROLE_TEXT);}
    for(size_t i=0;i<lab_enet_count(p)&&i<40;i++){const LabElectricalNet *n=lab_enet_at(p,i);list_row(t,"net",(unsigned)i,LAB_ICON_JOINT,n->name,n->ground?"ground":"net",0,section==LAB_SECTION_CIRCUIT&&n->id==a->net_selected?LAB_NODE_SELECTED:0,LAB_ROLE_TEXT);}
    group_title(t,"CODE");
    if(!lab_controller_count(p)&&!lab_sensor_count(p))caption(t,"None yet",LAB_ROLE_MUTED);
    for(size_t i=0;i<lab_controller_count(p)&&i<40;i++){const LabControllerDefinition *c=lab_controller_at(p,i);bool active=section==LAB_SECTION_CODE&&c->id==a->controller_selected;
        list_row(t,"controller",(unsigned)i,LAB_ICON_CODE,c->name,"",0,active&&!a->pin_selected&&!lab_sensor(p,a->electrical_selected)?LAB_NODE_SELECTED:0,LAB_ROLE_TEXT);
        if(!active)continue;
        for(size_t j=0;j<lab_pin_count(p);j++){const LabControllerPin *pin=lab_pin_at(p,j);if(pin->controller!=c->id)continue;static const char *types[]={"GPIO in","GPIO out","ADC","PWM","DAC"};char label[48];snprintf(label,sizeof label,"%s %u",types[pin->type<5?pin->type:0],pin->index);
            list_row(t,"pin",(unsigned)j,LAB_ICON_WIRE,label,"",1,pin->id==a->pin_selected?LAB_NODE_SELECTED:0,LAB_ROLE_TEXT);}}
    for(size_t i=0;i<lab_sensor_count(p)&&i<40;i++){const LabSensorDefinition *sn=lab_sensor_at(p,i);list_row(t,"sensor",(unsigned)i,LAB_ICON_JOINT,sn->name,"sensor",0,section==LAB_SECTION_CODE&&sn->id==a->electrical_selected?LAB_NODE_SELECTED:0,LAB_ROLE_TEXT);}
    group_title(t,"SYSTEMS");
    list_row(t,"thermal",0,LAB_ICON_MATERIAL,"Thermal network","",0,0,LAB_ROLE_TEXT);
    list_row(t,"fluids",0,LAB_ICON_JOINT,"Fluid network","",0,0,LAB_ROLE_TEXT);
    lab_close(t);
    lab_open(t,(LabNodeSpec){.id="footer",.axis=LAB_LAY_COLUMN,.pad=8});
    lab_kit_button(t,"add",0,"Add to the model",LAB_ICON_ADD,LAB_BUTTON_SECONDARY,0,LAB_FILL);
    lab_close(t);
    lab_close(t);
    lab_leaf(t,(LabNodeSpec){.id="rule",.w=px(1),.paint=LAB_PAINT_HAIRLINE,.flags=LAB_NODE_DECORATION});
}

/* ---------- inspector ---------- */
static void details_toggle(LabApp *a){
    LabTree *t=a->tree;
    lab_open(t,(LabNodeSpec){.id="details",.axis=LAB_LAY_ROW,.h=px(32),.gap=6,.cross=LAB_CROSS_CENTER,.paint=LAB_PAINT_ROW,.flags=LAB_NODE_INTERACTIVE,.label="Details",.pad_t=0});
    lab_leaf(t,(LabNodeSpec){.icon=a->model->details?LAB_ICON_DOWN:LAB_ICON_CHEVRON,.icon_size=12,.ts={.role=LAB_ROLE_MUTED}});
    lab_leaf(t,(LabNodeSpec){.text="Details",.ts={.size=lab_design()->t_body,.role=LAB_ROLE_TEXT}});
    lab_leaf(t,(LabNodeSpec){.text="expressions, parameters, provenance",.w=LAB_GROW(1),.ts={.size=lab_design()->t_caption,.role=LAB_ROLE_MUTED,.align=LAB_TEXT_RIGHT,.min_chars=4}});
    lab_close(t);
}
static void header(LabApp *a,const char *title,const char *subtitle,bool deletable){
    LabTree *t=a->tree;
    lab_open(t,(LabNodeSpec){.id="header",.axis=LAB_LAY_ROW,.gap=8,.cross=LAB_CROSS_START});
    lab_open(t,(LabNodeSpec){.id="titles",.axis=LAB_LAY_COLUMN,.w=LAB_GROW(1),.gap=2});
    lab_leaf(t,(LabNodeSpec){.id="title",.text=title,.ts={.size=lab_design()->t_title,.bold=true,.role=LAB_ROLE_TEXT,.min_chars=8}});
    if(subtitle&&*subtitle)lab_leaf(t,(LabNodeSpec){.id="subtitle",.text=subtitle,.ts={.size=lab_design()->t_caption,.role=LAB_ROLE_MUTED,.min_chars=8}});
    lab_close(t);
    if(deletable)lab_kit_icon_button(t,"delete",0,LAB_ICON_DELETE,"Delete",0);
    lab_close(t);
}
/* ---------- builders shared with the Circuit and Code sections ---------- */
void lab_model_caption(LabTree *t,const char *text,LabRole role){caption(t,text,role);}
void lab_model_group_title(LabTree *t,const char *text){group_title(t,text);}
void lab_model_list_row(LabTree *t,const char *id,unsigned idx,LabIcon icon,const char *label,const char *trailing,unsigned depth,unsigned flags,LabRole role){list_row(t,id,idx,icon,label,trailing,depth,flags,role);}
void lab_model_field_row(LabTree *t,unsigned field_id,unsigned idx,const char *label,const char *value,float w){field_row(t,field_id,idx,label,value,w);}
void lab_model_quantity_row(LabTree *t,unsigned field_id,const char *label,double value,const char *unit,float w){
    lab_open(t,(LabNodeSpec){.id="row",.idx=field_id*8,.axis=LAB_LAY_ROW,.gap=12,.cross=LAB_CROSS_CENTER,.h=px(lab_design()->h_control)});
    lab_leaf(t,(LabNodeSpec){.id="label",.text=label,.w=LAB_GROW(1),.ts={.size=lab_design()->t_body,.role=LAB_ROLE_TEXT,.min_chars=6}});
    lab_leaf(t,(LabNodeSpec){.id="field",.leaf=LAB_LEAF_FIELD,.field_id=field_id,.quantity=lab_tree_alloc_double(t,value),.unit=unit,.w=px(w),.h=px(lab_design()->h_control)});
    lab_close(t);
}
/* A label and, to its right, a chip naming what it refers to or its current choice; a click steps to the next one (the caller reads lab_clicked_idx(tree,id,&i)). */
void lab_model_choice_row(LabTree *t,const char *id,unsigned idx,const char *label,const char *value,bool enabled){
    lab_open(t,(LabNodeSpec){.id="choice",.idx=idx,.axis=LAB_LAY_ROW,.gap=12,.cross=LAB_CROSS_CENTER,.h=px(lab_design()->h_control)});
    lab_leaf(t,(LabNodeSpec){.id="label",.text=label,.w=LAB_GROW(1),.ts={.size=lab_design()->t_body,.role=LAB_ROLE_TEXT,.min_chars=6}});
    lab_open(t,(LabNodeSpec){.id="slot",.axis=LAB_LAY_ROW,.w=((LabSize){LAB_SZ_FIT,0,0,200}),.main=LAB_MAIN_END});lab_kit_chip(t,id,idx,value,enabled?0:LAB_NODE_DISABLED,true);lab_close(t);
    lab_close(t);
}
void lab_model_header(LabApp *a,const char *title,const char *subtitle,bool deletable){header(a,title,subtitle,deletable);}
void lab_model_details_toggle(LabApp *a){details_toggle(a);}
bool lab_model_details_open(const LabApp *a){return a->model&&a->model->details;}
void lab_model_show_details(LabApp *a,bool open){if(a->model)a->model->details=open;}
static void parameters_group(LabApp *a,bool editable_expressions){
    LabTree *t=a->tree;const LabProject *p=lab_project(a->editor);bool any=false;
    for(size_t i=0;i<lab_parameter_count(p);i++){const LabParameter *pa=lab_parameter_at(p,i);if(pa->part!=a->selected)continue;
        if(!any&&editable_expressions)lab_kit_section_title(t,"PARAMETERS");
        any=true;
        LabExpressionResult r=lab_project_expression(p,a->selected,pa->expression,pa->kind);
        char value[64]="";if(r.ok)format_value(value,sizeof value,pa->kind,r.quantity.value);
        field_row(t,F_PARAMETER+(unsigned)i,0,pa->name,pa->expression,150);
        if(editable_expressions&&r.ok&&!literal(pa->expression)){char line[96];snprintf(line,sizeof line,"= %s",value);caption(t,line,LAB_ROLE_MUTED);}
        else if(!r.ok){caption(t,"The expression is not valid",LAB_ROLE_ERROR);}
    }
}
static void part_view(LabApp *a){
    LabTree *t=a->tree;const LabProject *p=lab_project(a->editor);const LabEntity *e=lab_entity(p,a->selected);if(!e)return;
    header(a,e->name,e->type==LAB_ASSEMBLY?"Assembly":"Part",true);
    /* SIZE: the dimensions named in the part, with their values; the expressions are in Details */
    bool dims=false;for(size_t i=0;i<lab_parameter_count(p);i++)if(lab_parameter_at(p,i)->part==e->id)dims=true;
    if(dims){lab_kit_section_title(t,"SIZE");
        for(size_t i=0;i<lab_parameter_count(p);i++){const LabParameter *pa=lab_parameter_at(p,i);if(pa->part!=e->id)continue;
            LabExpressionResult r=lab_project_expression(p,e->id,pa->expression,pa->kind);char value[64]="not valid";
            if(r.ok)format_value(value,sizeof value,pa->kind,r.quantity.value);
            lab_kit_row_value(t,"dimension",(unsigned)i,pa->name,value,r.ok?LAB_ROLE_TEXT:LAB_ROLE_ERROR);}}
    /* MATERIAL and what the geometry measures */
    LabId material=lab_entity_material(p,e->id);const LabMaterial *mat=material?lab_material(p,material):NULL;
    lab_kit_section_title(t,"MATERIAL");
    { char label[128],rho[32];if(mat){lab_ui_number(rho,sizeof rho,LAB_FQ_FACTOR,mat->density,-1);snprintf(label,sizeof label,"%.50s · %s kg/m³",mat->name,rho);}else snprintf(label,sizeof label,"No material set");
      lab_open(t,(LabNodeSpec){.id="material",.axis=LAB_LAY_ROW});lab_kit_chip(t,"material",0,label,mat?0:LAB_NODE_DASHED,false);lab_close(t);}
    LabMeasurements m;if(!lab_cad_measure(a->cad,e->id,&m).code&&m.bodies){
        lab_kit_section_title(t,"MEASURED");
        char mass[64];
        lab_open(t,(LabNodeSpec){.id="tiles",.axis=LAB_LAY_ROW,.gap=8});
        if(mat&&mat->density>0){lab_ui_number(mass,sizeof mass,LAB_FQ_MASS,m.volume*mat->density,-1);lab_kit_metric(t,"mass",0,mass,"Mass");}
        else lab_leaf(t,(LabNodeSpec){.text="No material density: the mass is not known.",.ts={.size=lab_design()->t_caption,.role=LAB_ROLE_MUTED,.overflow=LAB_TEXT_WRAP}});
        lab_close(t);
    }
    const LabComponent *tc=lab_component(p,e->id,LAB_TRANSFORM);
    if(tc){char place[120],x[32],y[32],z[32];format_length(x,sizeof x,tc->value.transform.position[0]);format_length(y,sizeof y,tc->value.transform.position[1]);format_length(z,sizeof z,tc->value.transform.position[2]);snprintf(place,sizeof place,"%s, %s, %s",x,y,z);lab_kit_row_value(t,"position",0,"Position",place,LAB_ROLE_TEXT);}
    lab_kit_hairline(t,false);details_toggle(a);
    if(a->model->details){
        field_row(t,F_PART_NAME,0,"Name",e->name,150);
        if(tc)for(unsigned k=0;k<3;k++){char value[48],label[24];format_length(value,sizeof value,tc->value.transform.position[k]);snprintf(label,sizeof label,"Position %c",'X'+k);field_row(t,F_POSITION+k,0,label,value,132);}
        parameters_group(a,true);
        lab_kit_section_title(t,"ADD A NAMED DIMENSION");
        field_row(t,F_ADD_NAME,0,"Name",a->parameter_name,150);field_row(t,F_ADD_EXPR,0,"Expression",a->parameter_expression,150);
        lab_kit_button(t,"add-parameter",0,"Add parameter",LAB_ICON_ADD,LAB_BUTTON_SECONDARY,0,LAB_FILL);
        const LabComponent *dc=lab_component(p,e->id,LAB_DISPLAY);
        if(dc){lab_kit_section_title(t,"APPEARANCE");lab_open(t,(LabNodeSpec){.id="appearance",.axis=LAB_LAY_ROW,.gap=6});const char *names[]={"Neutral","Graphite","Blue"};
            for(unsigned i=0;i<3;i++){lab_open(t,(LabNodeSpec){.id="color",.idx=i,.axis=LAB_LAY_ROW,.w=LAB_GROW(1)});lab_kit_chip(t,"color",i,names[i],0,false);lab_close(t);}lab_close(t);}
        lab_kit_section_title(t,"FEATURES (in order)");
        for(size_t i=0;i<lab_feature_count(p);i++){const LabFeature *f=lab_feature_at(p,i);if(f->part!=e->id)continue;const LabFeature *in=f->input?lab_feature(p,f->input):NULL;char detail[96];snprintf(detail,sizeof detail,"%s%s%.40s",feature_title(f->type),in?" ← ":"",in?in->name:"");lab_kit_row_value(t,"provenance",(unsigned)i,f->name,detail,LAB_ROLE_MUTED);}
    }
}
static const char *sketch_words(const LabEvaluatedFeature *v,char *out,size_t cap,LabState *state){
    if(!v){snprintf(out,cap,"Not evaluated");*state=LAB_STATE_NOT_SET;return out;}
    const LabSolveDiagnostics *d=&v->sketch.diagnostics;
    if(d->state>=LAB_SOLVE_CONFLICT){snprintf(out,cap,d->state==LAB_SOLVE_CONFLICT?"Conflicting constraints":"The solver could not place it");*state=LAB_STATE_FAILED;}
    else if(d->dof){snprintf(out,cap,"Underconstrained · %u free",d->dof);*state=LAB_STATE_WARNING;}
    else{snprintf(out,cap,"Fully constrained");*state=LAB_STATE_DONE;}
    return out;
}
static void feature_view(LabApp *a,const LabFeature *f){
    LabTree *t=a->tree;const LabProject *p=lab_project(a->editor);const LabEntity *part=lab_entity(p,f->part);const LabEvaluatedFeature *v=evaluated(a,f->id);
    char subtitle[160];snprintf(subtitle,sizeof subtitle,"%s · part %s",feature_title(f->type),part?part->name:"?");
    header(a,f->name,subtitle,true);
    if(v&&v->status.code){lab_kit_banner(t,"status",LAB_BANNER_WARNING,"This feature needs a look",v->status.message);}
    if(f->type==LAB_FEATURE_SKETCH){
        char words[96];LabState st;sketch_words(v,words,sizeof words,&st);lab_kit_status(t,"solver",0,st,words);
        if(!a->sketch_mode)lab_kit_button(t,"edit-sketch",0,"Edit sketch",LAB_ICON_SKETCH,LAB_BUTTON_SECONDARY,0,LAB_FILL);
        lab_kit_section_title(t,"ELEMENTS");
        unsigned n=0;for(size_t i=0;i<lab_element_count(p);i++){const LabSketchElement *el=lab_element_at(p,i);if(el->sketch!=f->id)continue;char label[96];snprintf(label,sizeof label,"%s %u",element_title(el->type),++n);list_row(t,"element",(unsigned)i,LAB_ICON_SKETCH,label,"",0,0,LAB_ROLE_TEXT);}
        if(!n)caption(t,"The sketch is empty.",LAB_ROLE_MUTED);
    }else{
        const char *labels[2]={f->type==LAB_FEATURE_EXTRUDE?"Distance":f->type==LAB_FEATURE_REVOLVE?"Angle":f->type==LAB_FEATURE_MIRROR||f->type==LAB_FEATURE_PLANE?"Offset":"Count",f->type==LAB_FEATURE_RADIAL?"Angular step":"Spacing"};
        unsigned count=f->type==LAB_FEATURE_LINEAR||f->type==LAB_FEATURE_RADIAL?2:1;
        for(unsigned i=0;i<count;i++){field_row(t,F_EXPR0+i,0,labels[i],f->expression[i],132);
            if(!literal(f->expression[i])){LabExpressionResult r=lab_project_expression(p,f->part,f->expression[i],i==0&&f->type==LAB_FEATURE_REVOLVE?LAB_ANGLE:LAB_LENGTH);
                if(r.ok&&f->type!=LAB_FEATURE_LINEAR){char line[96],value[48];format_length(value,sizeof value,r.quantity.value);snprintf(line,sizeof line,"= %s",value);caption(t,line,LAB_ROLE_MUTED);}}}
        if(f->type==LAB_FEATURE_EXTRUDE){const char *dir[]={"One direction","Symmetric"};lab_kit_segmented(t,"symmetric",dir,2,f->symmetric?1:0,0,true);}
        if(f->type==LAB_FEATURE_LINEAR||f->type==LAB_FEATURE_RADIAL||f->type==LAB_FEATURE_REVOLVE){const char *axis[]={"X","Y","Z"};lab_kit_section_title(t,"AXIS");lab_kit_segmented(t,"axis",axis,3,f->axis,0,true);}
    }
    lab_kit_hairline(t,false);details_toggle(a);
    if(a->model->details){
        field_row(t,F_FEATURE_NAME,0,"Name",f->name,150);
        lab_kit_section_title(t,"EXPRESSIONS");
        for(unsigned i=0;i<(f->type==LAB_FEATURE_SKETCH?0u:(f->type==LAB_FEATURE_LINEAR||f->type==LAB_FEATURE_RADIAL?2u:1u));i++)lab_kit_row_value(t,"expression",i,"Value",f->expression[i],LAB_ROLE_TEXT);
        parameters_group(a,false);
        lab_kit_section_title(t,"HOW IT WAS MADE");
        const LabFeature *in=f->input?lab_feature(p,f->input):NULL;char line[128];
        snprintf(line,sizeof line,"%s",in?in->name:"Starts from the part");lab_kit_row_value(t,"input",0,"Built on",line,LAB_ROLE_TEXT);
        if(f->type==LAB_FEATURE_SKETCH){snprintf(line,sizeof line,"%s plane",f->plane==LAB_XY?"XY":f->plane==LAB_XZ?"XZ":"YZ");lab_kit_row_value(t,"plane",0,"Drawn on",line,LAB_ROLE_TEXT);if(v){snprintf(line,sizeof line,"%zu closed profile%s",v->profile.count,v->profile.count==1?"":"s");lab_kit_row_value(t,"profiles",0,"Closed profiles",line,LAB_ROLE_TEXT);}}
    }
}
static void element_view(LabApp *a){
    LabTree *t=a->tree;const LabProject *p=lab_project(a->editor);const LabSketchElement *el=lab_element(p,a->selected_element);if(!el)return;
    const LabFeature *f=lab_feature(p,el->sketch);char subtitle[128];snprintf(subtitle,sizeof subtitle,"In %s",f?f->name:"the sketch");
    header(a,element_title(el->type),subtitle,true);
    const char *names[6]={"X","Y","X2","Y2","Sweep","Value"};if(el->type==LAB_SKETCH_RECTANGLE){names[2]="Width";names[3]="Height";}
    if(el->type==LAB_SKETCH_CIRCLE||el->type==LAB_SKETCH_ARC){names[2]="Radius";names[3]="Start angle";names[4]="Sweep angle";}
    for(unsigned i=0;i<lab_element_value_count(el->type);i++)field_row(t,F_ELEMENT+i,0,names[i],el->expression[i],132);
    lab_open(t,(LabNodeSpec){.id="flags",.axis=LAB_LAY_ROW,.gap=6});lab_kit_chip(t,"construction",0,"Construction geometry",el->construction?LAB_NODE_SELECTED:0,false);lab_close(t);
    if(el->type==LAB_SKETCH_LINE||el->type==LAB_SKETCH_CIRCLE||el->type==LAB_SKETCH_ARC){
        lab_kit_section_title(t,"CONSTRAIN");lab_open(t,(LabNodeSpec){.id="constrain",.axis=LAB_LAY_ROW,.gap=6});
        if(el->type==LAB_SKETCH_LINE){const char *c[]={"Horizontal","Vertical","Distance","Angle"};for(unsigned i=0;i<4;i++)lab_kit_chip(t,"constraint-type",i,c[i],0,false);}
        else lab_kit_chip(t,"constraint-type",4,"Diameter",0,false);
        lab_close(t);
    }
    unsigned n=0;for(size_t i=0;i<lab_constraint_count(p);i++){const LabSketchConstraint *c=lab_constraint_at(p,i);if(c->a!=el->id&&c->b!=el->id)continue;
        if(!n++)lab_kit_section_title(t,"CONSTRAINTS");
        char kind[96],label[160];lab_engineering_enum_name("constraint","type",c->type,kind,sizeof kind);snprintf(label,sizeof label,"%s",kind);list_row(t,"constraint",(unsigned)i,0,label,c->expression,0,0,LAB_ROLE_TEXT);}
    lab_kit_hairline(t,false);details_toggle(a);
    if(a->model->details){lab_kit_section_title(t,"SOLVER");const char *s[]={"Values drive the sketch","The solver may move this"};lab_kit_segmented(t,"free",s,2,el->fixed_mask?0:1,0,true);}
}
static void constraint_view(LabApp *a){
    LabTree *t=a->tree;const LabProject *p=lab_project(a->editor);const LabSketchConstraint *c=lab_constraint(p,a->selected_constraint);if(!c)return;
    char kind[96];lab_engineering_enum_name("constraint","type",c->type,kind,sizeof kind);header(a,kind,"Constraint",true);
    field_row(t,F_CONSTRAINT,0,"Driving value",c->expression,132);
    lab_kit_button(t,"back-to-element",0,"Back to element",LAB_ICON_NONE,LAB_BUTTON_TERTIARY,0,LAB_FIT);
}
/* The home of the project (C of the brief): what needs attention is the core's own summary of the requirements (worst first), each one leading to its answer; the verdict, its title and its confidence are the core's words. */
static void attention_view(LabApp *a){
    LabTree *t=a->tree;struct LabModelUi *m=a->model;const LabVerdicts *v=lab_hub_verdicts(a);const LabProject *p=lab_project(a->editor);
    lab_leaf(t,(LabNodeSpec){.text="Needs attention",.ts=lab_kit_headline()});
    if(v->count){char f[16],u[16],n[16],ok[16],line[160];lab_ui_count(f,sizeof f,v->attention.failing);lab_ui_count(u,sizeof u,v->attention.undetermined);lab_ui_count(n,sizeof n,v->attention.not_evaluated);lab_ui_count(ok,sizeof ok,v->attention.meeting);
        snprintf(line,sizeof line,"FAILS %s · UNDETERMINED %s · NOT_EVALUATED %s · MEETS %s",f,u,n,ok);caption(t,line,LAB_ROLE_MUTED);}
    for(size_t k=0;k<v->attention.attention;k++){
        size_t index=v->attention.order[k];const LabRequirement *r=lab_requirement_at(p,index);const LabRequirementOutcome *o=&v->outcomes[index];
        lab_kit_card_begin(t,"attention",(unsigned)index,LAB_FILL,false,0);
        lab_leaf(t,(LabNodeSpec){.text=r->name,.ts={.size=lab_design()->t_body,.bold=true,.role=LAB_ROLE_TEXT,.min_chars=8}});
        lab_open(t,(LabNodeSpec){.id="verdict-row",.idx=(unsigned)index,.axis=LAB_LAY_ROW,.gap=8,.cross=LAB_CROSS_CENTER});
        lab_kit_verdict(t,"verdict",(unsigned)index,lab_look_of(o->verdict),lab_verdict_name(o->verdict));
        lab_leaf(t,(LabNodeSpec){.text=lab_confidence_name(o->confidence),.w=LAB_GROW(1),.ts={.size=lab_design()->t_caption,.role=LAB_ROLE_MUTED,.align=LAB_TEXT_RIGHT,.min_chars=4}});lab_close(t);
        lab_leaf(t,(LabNodeSpec){.id="title",.idx=(unsigned)index,.text=o->title,.ts={.size=lab_design()->t_caption,.role=LAB_ROLE_TEXT,.overflow=LAB_TEXT_WRAP,.max_lines=4}});
        lab_kit_button(t,"open-requirement",(unsigned)index,"Open the answer",LAB_ICON_NONE,LAB_BUTTON_SECONDARY,LAB_KIT_COMPACT,LAB_FIT);
        lab_kit_card_end(t);}
    unsigned stale=0;for(size_t i=0;i<m->study_count;i++)if(m->studies[i].attention&&m->studies[i].look==LAB_LOOK_NONE)stale++;
    for(size_t i=0;i<m->study_count;i++){const LabStudyInfo *s=&m->studies[i];if(!s->attention||s->look!=LAB_LOOK_NONE)continue;
        lab_kit_card_begin(t,"attention-study",(unsigned)i,LAB_FILL,false,0);
        lab_leaf(t,(LabNodeSpec){.text=s->name,.ts={.size=lab_design()->t_body,.bold=true,.role=LAB_ROLE_TEXT,.min_chars=8}});
        lab_study_info_status(t,"state",(unsigned)i,s);caption(t,s->detail,LAB_ROLE_MUTED);
        lab_kit_button(t,"open-result",(unsigned)i,"Open",LAB_ICON_NONE,LAB_BUTTON_SECONDARY,LAB_KIT_COMPACT,LAB_FIT);
        lab_kit_card_end(t);}
    if(!m->study_count&&!v->count)caption(t,lab_entity_count(p)?"No question has been asked of this model yet.":"Add a part to begin.",LAB_ROLE_MUTED);
    else if(!v->attention.attention&&!stale){
        caption(t,v->count?"No requirement fails or is undetermined.":"Nothing needs attention.",LAB_ROLE_MUTED);
        if(v->attention.not_evaluated){char n[16],line[160];lab_ui_count(n,sizeof n,v->attention.not_evaluated);snprintf(line,sizeof line,"%s requirement%s nothing to judge yet: run the question in Study.",n,v->attention.not_evaluated==1?" has":"s have");caption(t,line,LAB_ROLE_MUTED);}
    }
    if(m->study_count){lab_leaf(t,(LabNodeSpec){.text="Everything else",.ts=lab_kit_headline(),.pad_t=8});
        unsigned shown=0,others=0;for(size_t i=0;i<m->study_count;i++)if(!m->studies[i].attention)others++;
        for(size_t i=0;i<m->study_count&&shown<6;i++){const LabStudyInfo *s=&m->studies[i];if(s->attention)continue;shown++;
            lab_open(t,(LabNodeSpec){.id="other",.idx=(unsigned)i,.axis=LAB_LAY_ROW,.h=px(30),.gap=8,.cross=LAB_CROSS_CENTER,.paint=LAB_PAINT_ROW,.flags=LAB_NODE_INTERACTIVE,.label=s->name,.padx=4});
            lab_leaf(t,(LabNodeSpec){.text=s->name,.w=LAB_GROW(1),.ts={.size=lab_design()->t_body,.role=LAB_ROLE_TEXT,.min_chars=6}});
            lab_leaf(t,(LabNodeSpec){.text=s->word,.ts=lab_kit_caption(s->look==LAB_LOOK_MEETS?LAB_ROLE_SUCCESS:LAB_ROLE_MUTED)});lab_close(t);}
        if(others>shown){char more[64];snprintf(more,sizeof more,"and %u more in the strip below",others-shown);caption(t,more,LAB_ROLE_MUTED);}}
}
static void inspector(LabApp *a,float width){
    LabTree *t=a->tree;
    lab_leaf(t,(LabNodeSpec){.id="rule",.w=px(1),.paint=LAB_PAINT_HAIRLINE,.flags=LAB_NODE_DECORATION});
    lab_open(t,(LabNodeSpec){.id="inspector",.axis=LAB_LAY_COLUMN,.w=px(width-1),.pad=16,.gap=8,.paint=LAB_PAINT_SURFACE,.flags=LAB_NODE_SCROLL_Y});
    const LabProject *p=lab_project(a->editor);LabSection section=lab_app_section(a);
    if(section==LAB_SECTION_CIRCUIT)lab_circuit_inspector(a);
    else if(section==LAB_SECTION_CODE)lab_code_inspector(a);
    else if(a->selected_constraint&&lab_constraint(p,a->selected_constraint))constraint_view(a);
    else if(a->selected_element&&lab_element(p,a->selected_element))element_view(a);
    else if(a->selected_feature&&lab_feature(p,a->selected_feature))feature_view(a,lab_feature(p,a->selected_feature));
    else if(a->selected&&lab_entity(p,a->selected))part_view(a);
    else attention_view(a);
    lab_close(t);
}

/* ---------- strip of questions ---------- */
static void strip(LabApp *a,LabRect window){
    LabTree *t=a->tree;struct LabModelUi *m=a->model;const float card_min=250,gap=8,ask=168;
    float avail=window.w-24-ask-gap;unsigned fit=(unsigned)fmaxf(1,floorf((avail+gap)/(card_min+gap)));
    unsigned shown=m->study_count<=fit?(unsigned)m->study_count:fit-1;m->shown=shown;
    lab_open(t,(LabNodeSpec){.id="strip",.axis=LAB_LAY_COLUMN,.h=px(strip_h()),.pad=12,.gap=6,.paint=LAB_PAINT_SECONDARY});
    lab_leaf(t,(LabNodeSpec){.text="QUESTIONS ABOUT THIS MODEL",.ts=lab_kit_text_style(lab_design()->t_caption,true,LAB_ROLE_MUTED)});
    lab_open(t,(LabNodeSpec){.id="cards",.axis=LAB_LAY_ROW,.h=LAB_GROW(1),.gap=gap,.cross=LAB_CROSS_STRETCH});
    if(!m->study_count)lab_leaf(t,(LabNodeSpec){.text=lab_entity_count(lab_project(a->editor))?"None yet. Ask a question to find out whether the model holds.":"Add a part, then ask your first question.",.w=LAB_GROW(1),.ts={.size=lab_design()->t_body,.role=LAB_ROLE_MUTED,.min_chars=8}});
    for(unsigned i=0;i<shown;i++){const LabStudyInfo *s=&m->studies[i];
        lab_kit_card_begin(t,"question",i,((LabSize){LAB_SZ_GROW,1,card_min,300}),true,s->attention?LAB_NODE_SELECTED:0);
        lab_leaf(t,(LabNodeSpec){.text=s->name,.ts={.size=lab_design()->t_body,.bold=true,.role=LAB_ROLE_TEXT,.min_chars=8}});
        lab_open(t,(LabNodeSpec){.id="state-row",.idx=i,.axis=LAB_LAY_ROW,.gap=8,.cross=LAB_CROSS_CENTER});
        lab_study_info_status(t,"state",i,s);
        if(s->confidence[0])lab_leaf(t,(LabNodeSpec){.id="confidence",.idx=i,.text=s->confidence,.w=LAB_GROW(1),.ts={.size=lab_design()->t_caption,.role=LAB_ROLE_MUTED,.align=LAB_TEXT_RIGHT,.min_chars=4}});
        lab_close(t);lab_kit_card_end(t);}
    if(shown<m->study_count){char label[48];snprintf(label,sizeof label,"%zu more",m->study_count-shown);
        lab_open(t,(LabNodeSpec){.id="more-slot",.axis=LAB_LAY_COLUMN,.main=LAB_MAIN_CENTER});lab_kit_chip(t,"more",0,label,0,true);lab_close(t);}
    /* the one primary action of this surface goes to the question unless the palette is already recommending the next modelling step */
    lab_open(t,(LabNodeSpec){.id="ask-slot",.axis=LAB_LAY_COLUMN,.main=LAB_MAIN_CENTER});
    lab_kit_button(t,"ask",0,"Ask a question",LAB_ICON_ADD,m->recommended==REC_NONE&&!m->section_primary&&(lab_entity_count(lab_project(a->editor))||lab_device_count(lab_project(a->editor))||lab_controller_count(lab_project(a->editor)))?LAB_BUTTON_PRIMARY:LAB_BUTTON_SECONDARY,0,LAB_FIT);lab_close(t);
    lab_close(t);
    lab_close(t);
}

/* ---------- the model in the middle: floating palette, view pill, title, anchored dimensions ---------- */
void lab_model_tool(LabTree *t,const char *id,unsigned idx,const char *label,unsigned flags,bool primary,bool chevron);
#define tool lab_model_tool
void lab_model_tool(LabTree *t,const char *id,unsigned idx,const char *label,unsigned flags,bool primary,bool chevron){
    unsigned f=flags|LAB_NODE_INTERACTIVE;
    lab_open(t,(LabNodeSpec){.id=id,.idx=idx,.axis=LAB_LAY_ROW,.h=px(lab_design()->h_compact+4),.padx=10,.gap=4,.main=LAB_MAIN_CENTER,.cross=LAB_CROSS_CENTER,.paint=primary?LAB_PAINT_BUTTON_PRIMARY:LAB_PAINT_SEGMENT,.flags=f,.label=label});
    lab_leaf(t,(LabNodeSpec){.text=label,.ts={.size=lab_design()->t_body,.role=(flags&LAB_NODE_DISABLED)?LAB_ROLE_DISABLED:primary?LAB_ROLE_ON_PRIMARY:(flags&LAB_NODE_SELECTED)?LAB_ROLE_ACCENT:LAB_ROLE_TEXT,.min_chars=4}});
    if(chevron)lab_leaf(t,(LabNodeSpec){.icon=LAB_ICON_DOWN,.icon_size=12,.ts={.role=primary?LAB_ROLE_ON_PRIMARY:LAB_ROLE_MUTED}});
    lab_close(t);
}
static void palette(LabApp *a,LabRect view){
    LabTree *t=a->tree;struct LabModelUi *m=a->model;
    lab_layer_begin(t,(LabLayerSpec){.layer=LAB_LAYER_HUD,.place=LAB_PLACE_INSIDE_BOTTOM,.anchor=view,.id="palette",.w=((LabSize){LAB_SZ_FIT,0,0,fmaxf(120,view.w-24)})});
    lab_open(t,(LabNodeSpec){.id="palette",.axis=LAB_LAY_COLUMN,.pad=6,.gap=4,.paint=LAB_PAINT_HUD,.cross=LAB_CROSS_CENTER});
    if(a->sketch_mode){
        const char *tools[]={"Select","Point","Line","Rectangle","Circle","Arc","Polygon"};
        lab_open(t,(LabNodeSpec){.id="tools",.axis=LAB_LAY_ROW,.gap=2});
        for(unsigned i=0;i<7;i++)tool(t,"sketch-tool",i,tools[i],a->sketch_tool==i?LAB_NODE_SELECTED:0,false,false);
        lab_close(t);
        lab_open(t,(LabNodeSpec){.id="actions",.axis=LAB_LAY_ROW,.gap=6,.cross=LAB_CROSS_CENTER});
        if(a->sketch_tool==6)tool(t,"close-loop",0,"Close loop",a->polygon_count>=3?0:LAB_NODE_DISABLED,false,false);
        tool(t,"sketch-delete",0,"Delete",0,false,false);tool(t,"sketch-cancel",0,"Cancel",0,false,false);tool(t,"sketch-finish",0,"Finish",0,true,false);
        lab_close(t);
        if(*m->hint)lab_leaf(t,(LabNodeSpec){.id="hint",.text=m->hint,.ts={.size=lab_design()->t_caption,.role=LAB_ROLE_MUTED,.align=LAB_TEXT_CENTERED,.min_chars=8}});
    }else{
        const char *planes[]={"XY","XZ","YZ"};
        lab_open(t,(LabNodeSpec){.id="tools",.axis=LAB_LAY_ROW,.gap=2,.cross=LAB_CROSS_CENTER});
        tool(t,"tool",0,"Sketch",0,m->recommended==REC_SKETCH,false);
        lab_open(t,(LabNodeSpec){.id="plane-slot",.axis=LAB_LAY_COLUMN,.main=LAB_MAIN_CENTER,.padx=2});lab_kit_chip(t,"plane",0,planes[a->new_plane],0,false);lab_close(t);
        tool(t,"tool",1,"Extrude",0,m->recommended==REC_EXTRUDE,false);
        tool(t,"tool",2,"Revolve",0,false,false);
        tool(t,"tool",3,"Pattern",0,false,true);
        tool(t,"tool",4,"Measure",a->measure_mode?LAB_NODE_SELECTED:0,false,false);
        lab_close(t);
    }
    lab_close(t);lab_layer_end(t);
}
static void view_pill(LabApp *a,LabRect view){
    LabTree *t=a->tree;
    lab_layer_begin(t,(LabLayerSpec){.layer=LAB_LAYER_HUD,.place=LAB_PLACE_INSIDE_TOP_RIGHT,.anchor=view,.id="views",.w=((LabSize){LAB_SZ_FIT,0,0,fmaxf(80,view.w*.55f)})});
    lab_open(t,(LabNodeSpec){.id="views",.axis=LAB_LAY_ROW,.pad=4,.gap=2,.paint=LAB_PAINT_HUD,.cross=LAB_CROSS_CENTER});
    const char *views[]={"Iso","Front","Top","Fit","All"};
    for(unsigned i=0;i<5;i++)tool(t,"view",i,views[i],0,false,false);
    lab_close(t);lab_layer_end(t);
}
static void draw_overlay(LabTree *t,const LabLayNode *n,LabCanvas *c,void *user){
    (void)t;LabApp *a=user;struct LabModelUi *m=a->model;const LabDesign *d=lab_design();LabRect r=lab_node_box(n);
    if(!a->sketch_mode)for(unsigned k=0;k<3;k++){LabVec3 o,end;double x,y;
        if(lab_cad_gizmo_point(a,k,&o,&end)&&lab_camera_project(&a->camera,a->viewport,end,&x,&y)&&lab_contains(r,(float)x,(float)y)){char axis[2]={(char)('X'+k),0};lab_text_size(c,(float)x+5,(float)y-6,axis,d->axis[k],13,LAB_FONT_UI);}}
    if(a->picked_surface.feature&&!a->sketch_mode){char label[160];const LabFeature *source=lab_feature(lab_project(a->editor),a->picked_surface.generator);
        snprintf(label,sizeof label,"%s face of %s",a->picked_surface.role==0?"Start":a->picked_surface.role==1?"End":"Side",source?source->name:"the selected feature");
        lab_text_fit(c,(LabRect){r.x+12,r.y+r.h-24,fmaxf(0,r.w-24),18},label,d->muted,13,LAB_FONT_UI);}
    lab_annot_draw(&m->notes,c,m->hovered_note,m->selected_note);
}
static void viewport_title(LabApp *a){
    LabTree *t=a->tree;const LabProject *p=lab_project(a->editor);const LabEntity *e=lab_entity(p,a->selected);if(!e||a->sketch_mode)return;
    char sub[240]="";LabMeasurements ms;
    if(!lab_cad_measure(a->cad,e->id,&ms).code&&ms.bodies){char x[24],y[24],z[24];format_length(x,sizeof x,ms.maximum.x-ms.minimum.x);format_length(y,sizeof y,ms.maximum.y-ms.minimum.y);format_length(z,sizeof z,ms.maximum.z-ms.minimum.z);
        LabId mid=lab_entity_material(p,e->id);const LabMaterial *mat=mid?lab_material(p,mid):NULL;
        if(mat&&mat->density>0){char mass[40];lab_ui_number(mass,sizeof mass,LAB_FQ_MASS,ms.volume*mat->density,-1);snprintf(sub,sizeof sub,"%.40s · %s × %s × %s · %s",mat->name,x,y,z,mass);}else snprintf(sub,sizeof sub,"%s × %s × %s",x,y,z);}
    lab_open(t,(LabNodeSpec){.id="titles",.axis=LAB_LAY_COLUMN,.w=LAB_FILL,.h=LAB_FILL,.pad=12,.gap=2,.cross=LAB_CROSS_START,.main=LAB_MAIN_START});
    lab_leaf(t,(LabNodeSpec){.id="name",.text=e->name,.w=((LabSize){LAB_SZ_FIT,0,0,420}),.ts={.size=lab_design()->t_headline,.role=LAB_ROLE_TEXT,.min_chars=6}});
    if(*sub)lab_leaf(t,(LabNodeSpec){.id="sub",.text=sub,.w=((LabSize){LAB_SZ_FIT,0,0,420}),.ts={.size=lab_design()->t_caption,.role=LAB_ROLE_MUTED,.min_chars=6}});
    lab_close(t);
}
static void empty_state(LabApp *a){
    LabTree *t=a->tree;if(lab_entity_count(lab_project(a->editor)))return;
    lab_open(t,(LabNodeSpec){.id="empty",.axis=LAB_LAY_COLUMN,.w=LAB_FILL,.h=LAB_FILL,.main=LAB_MAIN_CENTER,.cross=LAB_CROSS_CENTER,.gap=12});
    lab_leaf(t,(LabNodeSpec){.text="The model is empty",.ts={.size=lab_design()->t_title,.bold=true,.role=LAB_ROLE_MUTED}});
    lab_kit_button(t,"new-part",0,"New part",LAB_ICON_ADD,LAB_BUTTON_PRIMARY,0,LAB_FIT);
    lab_close(t);
}
static LabVec3 world_point(const LabApp *a,LabVec3 local){return lab_matrix_point(lab_entity_matrix(lab_project(a->editor),a->selected),local);}
static void note(struct LabModelUi *m,unsigned id,LabAnnotKind kind,LabVec3 p,LabVec3 q,const char *text,int priority){LabAnnotation n={.id=id,.kind=kind,.a=p,.b=q,.priority=priority};snprintf(n.text,sizeof n.text,"%.63s",text);lab_annot_add(&m->notes,&n);}
static void build_notes(LabApp *a,LabRect view){
    struct LabModelUi *m=a->model;const LabProject *p=lab_project(a->editor);lab_annot_begin(&m->notes,view,13);
    lab_annot_avoid(&m->notes,(LabRect){view.x,view.y+view.h-92,view.w,92});lab_annot_avoid(&m->notes,(LabRect){view.x+view.w-300,view.y,300,56});lab_annot_avoid(&m->notes,(LabRect){view.x,view.y,300,56});
    if(a->sketch_mode){
        const LabSketchElement *el=lab_element(p,a->selected_element);const LabEvaluatedFeature *v=evaluated(a,a->selected_feature);
        if(el&&v&&el->type==LAB_SKETCH_RECTANGLE){for(size_t i=0;i<v->sketch.count;i++)if(v->sketch.elements[i].definition.id==el->id){const double *e=v->sketch.elements[i].value;char w[32],h[32];
            LabVec3 c0=lab_plane_point(v->sketch.plane,v->sketch.offset,e[0],e[1],0),c1=lab_plane_point(v->sketch.plane,v->sketch.offset,e[0]+e[2],e[1],0),c2=lab_plane_point(v->sketch.plane,v->sketch.offset,e[0]+e[2],e[1]+e[3],0);
            format_length(w,sizeof w,e[2]);format_length(h,sizeof h,e[3]);note(m,NOTE_WIDTH,LAB_ANNOT_DIMENSION,c0,c1,w,60);note(m,NOTE_HEIGHT,LAB_ANNOT_DIMENSION,c1,c2,h,60);}}
        else if(el&&v&&(el->type==LAB_SKETCH_CIRCLE||el->type==LAB_SKETCH_ARC)){for(size_t i=0;i<v->sketch.count;i++)if(v->sketch.elements[i].definition.id==el->id){const double *e=v->sketch.elements[i].value;char r[40];char text[48];format_length(r,sizeof r,e[2]);snprintf(text,sizeof text,"R %s",r);
            note(m,NOTE_WIDTH,LAB_ANNOT_CALLOUT,lab_plane_point(v->sketch.plane,v->sketch.offset,e[0]+e[2],e[1],0),(LabVec3){0},text,60);}}
    }else if(a->selected&&lab_entity(p,a->selected)){
        LabMeasurements ms;if(!lab_cad_measure(a->cad,a->selected,&ms).code&&ms.bodies){
            LabVec3 lo=ms.minimum,hi=ms.maximum;double ex=hi.x-lo.x,ey=hi.y-lo.y,ez=hi.z-lo.z;char text[40];
            LabVec3 c0=world_point(a,lo),cx=world_point(a,lab_vec(hi.x,lo.y,lo.z)),cy=world_point(a,lab_vec(hi.x,hi.y,lo.z)),cz=world_point(a,lab_vec(lo.x,lo.y,hi.z));
            double big=fmax(ex,fmax(ey,ez));
            if(ex>1e-6){format_length(text,sizeof text,ex);note(m,NOTE_BOUNDS_X,LAB_ANNOT_DIMENSION,c0,cx,text,ex==big?50:30);}
            if(ey>1e-6){format_length(text,sizeof text,ey);note(m,NOTE_BOUNDS_Y,LAB_ANNOT_DIMENSION,cx,cy,text,ey==big?50:30);}
            if(ez>1e-6){format_length(text,sizeof text,ez);note(m,NOTE_BOUNDS_Z,LAB_ANNOT_DIMENSION,c0,cz,text,ez==big?50:30);}
        }
    }
    if(a->measure_mode&&a->measure_count){
        char text[96];if(a->measure_count==2){LabMeasuredDistance md;   /* the core: snapped ends, rounded to the kernel tolerance, the stated value of a parameter when the length is one, and what the pointer could not resolve as the band */
            if(!lab_cad_measure_distance(p,a->cad,a->measured[0],a->measured[1],lab_app_pixel_radius(a,a->measured[0],8),&md).code)lab_ui_number(text,sizeof text,LAB_FQ_LENGTH,md.value,md.uncertainty>0?md.uncertainty:-1);
            else{LabVec3 dv=lab_sub(a->measured[1],a->measured[0]);format_length(text,sizeof text,sqrt(lab_dot(dv,dv)));}
            note(m,NOTE_MEASURE,LAB_ANNOT_DIMENSION,a->measured[0],a->measured[1],text,LAB_ANNOT_PINNED);}
        else{char x[24],y[24],z[24];LabVec3 pt=a->measured[0];format_length(x,sizeof x,pt.x);format_length(y,sizeof y,pt.y);format_length(z,sizeof z,pt.z);snprintf(text,sizeof text,"%s, %s, %s",x,y,z);note(m,NOTE_MEASURE,LAB_ANNOT_LABEL,pt,(LabVec3){0},text,LAB_ANNOT_PINNED);}
    }
    lab_annot_place(&m->notes,&a->camera);
}
static void sketch_hint(LabApp *a){
    struct LabModelUi *m=a->model;const char *h="";
    if(a->sketch_mode){switch(a->sketch_tool){case 0:h="Click an element to select it";break;case 1:h="Click to place a point";break;case 2:h=a->draw_stage?"Click the end of the line":"Click the start of the line";break;
        case 3:h=a->draw_stage?"Click the opposite corner":"Click the first corner";break;case 4:h=a->draw_stage?"Click a point on the circle":"Click the centre";break;
        case 5:h=a->draw_stage==2?"Click to set the sweep":a->draw_stage==1?"Click the start of the arc":"Click the centre";break;default:h="Click the corners, then Close loop";break;}}
    snprintf(m->hint,sizeof m->hint,"%s",h);
}

/* ---------- declaration ---------- */
void lab_model_declare(LabApp *a,LabRect window,LabRect reserved,float left,float right){
    LabTree *t=a->tree;struct LabModelUi *m=a->model;
    if(a->sketch_mode&&!lab_in_transaction(a->editor)){a->sketch_mode=false;a->camera=a->saved_camera;a->draw_stage=0;}
    LabSection section=lab_app_section(a);
    gather_studies(a);m->recommended=section==LAB_SECTION_SHAPE?recommendation(a):REC_NONE;sketch_hint(a);
    m->section_primary=section==LAB_SECTION_CIRCUIT?lab_circuit_wants_primary(a):section==LAB_SECTION_CODE?lab_code_wants_primary(a):false;
    float body_h=reserved.y-lab_design()->toolbar_h-strip_h();
    LabRect view={left,lab_design()->toolbar_h,window.w-left-right,body_h};m->viewport=view;a->viewport=view;
    if(section==LAB_SECTION_SHAPE)build_notes(a,view);
    lab_open(t,(LabNodeSpec){.id="body",.axis=LAB_LAY_ROW,.h=LAB_GROW(1)});
    source_list(a,left-1);
    if(section==LAB_SECTION_CODE)lab_code_centre(a,view);
    else{
        lab_open(t,(LabNodeSpec){.id="centre",.axis=LAB_LAY_STACK,.w=LAB_GROW(1)});
        lab_leaf(t,(LabNodeSpec){.id="viewport"});
        if(section==LAB_SECTION_SHAPE){
            viewport_title(a);empty_state(a);
            lab_leaf(t,(LabNodeSpec){.id="overlay",.w=LAB_FILL,.h=LAB_FILL,.draw=draw_overlay,.user=a,.flags=LAB_NODE_DECORATION});
        }else lab_circuit_centre(a,view);
        lab_close(t);
    }
    inspector(a,right);
    lab_close(t);
    strip(a,window);
    if(section==LAB_SECTION_SHAPE){palette(a,view);if(!a->sketch_mode)view_pill(a,view);}
    else if(section==LAB_SECTION_CIRCUIT)lab_circuit_hud(a,view);
}

/* ---------- results of the frame ---------- */
static bool name_fits(const char *s,size_t cap){return strlen(s)<cap;}
void lab_model_after_run(LabApp *a){
    if(!lab_model_active(a))return;
    LabTree *t=a->tree;struct LabModelUi *m=a->model;const LabProject *p=lab_project(a->editor);unsigned i;char out[512];
    /* the strip, the list, the palette */
    LabSection section=lab_app_section(a);
    if(section!=LAB_SECTION_SHAPE&&(lab_clicked_idx(t,"part",&i)||lab_clicked_idx(t,"feature",&i))){lab_app_open_section(a,LAB_SECTION_SHAPE);section=LAB_SECTION_SHAPE;}
    if(lab_clicked_idx(t,"part",&i)&&i<lab_entity_count(p)){const LabEntity *e=lab_entity_at(p,i);bool again=e->id==a->selected&&!a->selected_feature;a->part_collapsed=again?!a->part_collapsed:false;a->selected=e->id;lab_cad_select_feature(a,0);a->inspector_scroll=0;}
    if(lab_clicked_idx(t,"feature",&i)&&i<lab_feature_count(p))lab_cad_select_feature(a,lab_feature_at(p,i)->id);
    if(lab_clicked_idx(t,"device",&i)&&i<lab_device_count(p)){const LabElectricalDevice *d=lab_device_at(p,i);lab_app_open_section(a,LAB_SECTION_CIRCUIT);a->electrical_selected=d->id;a->net_selected=0;a->selected=d->entity;}
    if(lab_clicked_idx(t,"net",&i)&&i<lab_enet_count(p)){lab_app_open_section(a,LAB_SECTION_CIRCUIT);a->net_selected=lab_enet_at(p,i)->id;a->electrical_selected=0;}
    if(lab_clicked_idx(t,"controller",&i)&&i<lab_controller_count(p)){lab_app_open_section(a,LAB_SECTION_CODE);a->controller_selected=lab_controller_at(p,i)->id;a->pin_selected=0;a->electrical_selected=0;a->inspector_scroll=0;}
    if(lab_clicked_idx(t,"pin",&i)&&i<lab_pin_count(p)){a->pin_selected=lab_pin_at(p,i)->id;a->electrical_selected=0;a->inspector_scroll=0;}
    if(lab_clicked_idx(t,"sensor",&i)&&i<lab_sensor_count(p)){lab_app_open_section(a,LAB_SECTION_CODE);a->electrical_selected=lab_sensor_at(p,i)->id;a->pin_selected=0;a->inspector_scroll=0;}
    if(lab_clicked(t,"thermal")){a->thermal_panel=true;a->fluid_panel=false;}
    if(lab_clicked(t,"fluids")){a->fluid_panel=true;a->thermal_panel=false;}
    if(lab_clicked(t,"add"))lab_ui_overlay_open(&a->ui,lab_id("add"),LAB_LAYER_POPOVER,false);
    if(lab_clicked(t,"new-part"))lab_cad_new_part(a);
    if(lab_clicked(t,"ask")){lab_study_ask(a);lab_app_open_chapter(a,LAB_CHAPTER_STUDY);}
    if(lab_clicked(t,"more"))lab_ui_overlay_open(&a->ui,lab_id("more"),LAB_LAYER_POPOVER,false);
    if(lab_clicked_idx(t,"question",&i)&&i<m->study_count)lab_app_open_study(a,&m->studies[i],m->studies[i].phase==LAB_STATE_DONE||m->studies[i].phase==LAB_STATE_WARNING);
    if(lab_clicked_idx(t,"open-result",&i)&&i<m->study_count)lab_app_open_study(a,&m->studies[i],true);
    if(lab_clicked_idx(t,"open-requirement",&i)&&i<lab_requirement_count(p)){const LabRequirement *r=lab_requirement_at(p,i);const LabVerdicts *v=lab_hub_verdicts(a);LabId study=r->count?r->study[i<v->count&&v->outcomes[i].governing<r->count?v->outcomes[i].governing:0]:0;
        if(study){a->hosted_heat=false;a->structural_panel=true;a->mechanics_domain=false;a->fluid_panel=a->thermal_panel=false;lab_study_select(a,study);lab_result_select(a,study);lab_app_open_chapter(a,LAB_CHAPTER_RESULT);}}
    if(lab_clicked_idx(t,"other",&i)&&i<m->study_count)lab_app_open_study(a,&m->studies[i],m->studies[i].phase==LAB_STATE_DONE||m->studies[i].phase==LAB_STATE_WARNING);
    if(a->sketch_mode){
        if(lab_clicked_idx(t,"sketch-tool",&i)){a->sketch_tool=i;a->draw_stage=0;}
        if(lab_clicked(t,"close-loop")&&a->polygon_count>=3){LabCommand c={.kind=LAB_ADD_ELEMENT,.element={.sketch=a->selected_feature,.type=LAB_SKETCH_POLYGON,.point_count=a->polygon_count}};memcpy(c.element.points,a->polygon_points,a->polygon_count*sizeof(LabId));LabResult r=lab_cad_apply(a,c);if(!r.code)a->selected_element=r.id;a->polygon_count=0;}
        if(lab_clicked(t,"sketch-delete"))lab_cad_delete_selected(a);
        if(lab_clicked(t,"sketch-cancel"))lab_cad_finish_sketch(a,false);
        if(lab_clicked(t,"sketch-finish"))lab_cad_finish_sketch(a,true);
    }else{
        if(lab_clicked_idx(t,"tool",&i)){
            if(i==0)lab_cad_new_sketch(a);else if(i==1)lab_cad_create_feature(a,LAB_FEATURE_EXTRUDE);else if(i==2)lab_cad_create_feature(a,LAB_FEATURE_REVOLVE);
            else if(i==3){LabRect anchor;if(lab_node_rect_named(t,"tool",3,&anchor))lab_ui_overlay_open(&a->ui,lab_id("pattern"),LAB_LAYER_POPOVER,false);}
            else if(i==4){a->measure_mode=!a->measure_mode;a->measure_count=0;}
        }
        if(lab_clicked(t,"plane"))a->new_plane=(LabPlane)((a->new_plane+1)%3);
    }
    if(lab_clicked_idx(t,"view",&i)){if(i==0)lab_app_standard_view(a,6);else if(i==1)lab_app_standard_view(a,0);else if(i==2)lab_app_standard_view(a,4);else lab_app_frame_selection(a,i==4);}
    /* the inspector */
    if(section==LAB_SECTION_SHAPE&&lab_clicked(t,"delete"))lab_cad_delete_selected(a);
    if(lab_clicked(t,"details"))m->details=!m->details;
    if(lab_clicked(t,"edit-sketch"))lab_cad_edit_sketch(a,a->selected_feature,false);
    if(lab_clicked_idx(t,"element",&i)&&i<lab_element_count(p)){a->selected_element=lab_element_at(p,i)->id;a->selected_constraint=0;lab_ui_clear_focus(&a->ui);}
    if(lab_clicked_idx(t,"constraint",&i)&&i<lab_constraint_count(p))a->selected_constraint=lab_constraint_at(p,i)->id;
    if(lab_clicked(t,"back-to-element"))a->selected_constraint=0;
    if(lab_clicked_idx(t,"constraint-type",&i)){a->constraint_tool=i<4?i:0;lab_cad_add_constraint(a);}
    if(lab_clicked(t,"add-parameter")){LabCommand c={.kind=LAB_SET_PARAMETER,.parameter={.part=a->selected,.kind=LAB_LENGTH}};strcpy(c.parameter.name,a->parameter_name);strcpy(c.parameter.expression,a->parameter_expression);lab_cad_apply(a,c);}
    if(lab_clicked_idx(t,"color",&i)&&i<3){const LabComponent *dc=lab_component(p,a->selected,LAB_DISPLAY);const double colors[3][3]={{.72,.75,.8},{.4,.45,.52},{.38,.58,.74}};
        if(dc){LabDisplay value=dc->value.display;memcpy(value.color,colors[i],sizeof value.color);lab_cad_apply(a,(LabCommand){.kind=LAB_SET_DISPLAY,.id=a->selected,.display=value});}}
    const LabFeature *f=lab_feature(p,a->selected_feature);
    if(f){LabFeature copy=*f;bool edit=false;
        if(lab_clicked_idx(t,"symmetric",&i)){copy.symmetric=i==1;edit=true;}
        if(lab_clicked_idx(t,"axis",&i)){copy.axis=(LabAxis)i;edit=true;}
        for(unsigned k=0;k<2;k++)if(got(a,F_EXPR0+k,out,sizeof out)&&name_fits(out,LAB_EXPR_CAP)){strcpy(copy.expression[k],out);edit=true;}
        if(got(a,F_FEATURE_NAME,out,sizeof out)&&name_fits(out,LAB_NAME_CAP)){strcpy(copy.name,out);edit=true;}
        if(edit&&!a->selected_element)lab_cad_apply(a,(LabCommand){.kind=LAB_EDIT_FEATURE,.id=copy.id,.feature=copy});
    }
    const LabSketchElement *el=lab_element(p,a->selected_element);
    if(el&&!a->selected_constraint){LabSketchElement copy=*el;bool edit=false;
        if(lab_clicked(t,"construction")){copy.construction=!copy.construction;edit=true;}
        if(lab_clicked_idx(t,"free",&i)){copy.fixed_mask=i==0?(1u<<lab_element_value_count(copy.type))-1:0;edit=true;}
        for(unsigned k=0;k<lab_element_value_count(copy.type);k++)if(got(a,F_ELEMENT+k,out,sizeof out)&&name_fits(out,LAB_EXPR_CAP)){strcpy(copy.expression[k],out);edit=true;}
        if(edit)lab_cad_apply(a,(LabCommand){.kind=LAB_EDIT_ELEMENT,.id=copy.id,.element=copy});
    }
    const LabSketchConstraint *co=lab_constraint(p,a->selected_constraint);
    if(co&&got(a,F_CONSTRAINT,out,sizeof out)&&name_fits(out,LAB_EXPR_CAP)){LabSketchConstraint copy=*co;strcpy(copy.expression,out);lab_cad_apply(a,(LabCommand){.kind=LAB_EDIT_CONSTRAINT,.id=copy.id,.constraint=copy});}
    const LabEntity *part=lab_entity(p,a->selected);
    if(part&&!a->selected_feature&&!a->selected_element){
        if(got(a,F_PART_NAME,out,sizeof out)&&name_fits(out,LAB_NAME_CAP)){LabCommand c={.kind=LAB_RENAME,.id=a->selected};strcpy(c.name,out);lab_cad_apply(a,c);}
        for(unsigned k=0;k<3;k++)if(got(a,F_POSITION+k,out,sizeof out)){const LabComponent *tc=lab_component(p,a->selected,LAB_TRANSFORM);if(!tc)break;LabTransform tr=tc->value.transform;
            LabExpressionResult r=lab_project_expression(p,a->selected,out,LAB_LENGTH);if(r.ok){tr.position[k]=r.quantity.value;lab_cad_apply(a,(LabCommand){.kind=LAB_SET_TRANSFORM,.id=a->selected,.transform=tr});}else lab_app_status(a,(LabResult){.code=LAB_INVALID,.message="Invalid position units/expression"});}
        for(size_t k=0;k<lab_parameter_count(p);k++)if(got(a,F_PARAMETER+(unsigned)k,out,sizeof out)&&name_fits(out,LAB_EXPR_CAP)){LabParameter copy=*lab_parameter_at(p,k);if(copy.part==a->selected){strcpy(copy.expression,out);lab_cad_apply(a,(LabCommand){.kind=LAB_SET_PARAMETER,.id=copy.id,.parameter=copy});p=lab_project(a->editor);}}
        if(got(a,F_ADD_NAME,out,sizeof out)&&strlen(out)<sizeof a->parameter_name)strcpy(a->parameter_name,out);
        if(got(a,F_ADD_EXPR,out,sizeof out)&&strlen(out)<sizeof a->parameter_expression)strcpy(a->parameter_expression,out);
    }
    /* anchored dimensions: a click on the width of a rectangle goes to its field */
    (void)m;
    if(section==LAB_SECTION_CIRCUIT)lab_circuit_after_run(a);else if(section==LAB_SECTION_CODE)lab_code_after_run(a);
}

/* ---------- popovers ---------- */
void lab_model_menu_item(LabTree *t,const char *id,unsigned idx,const char *label,const char *detail,LabIcon icon);
#define menu_item lab_model_menu_item
void lab_model_menu_item(LabTree *t,const char *id,unsigned idx,const char *label,const char *detail,LabIcon icon){
    lab_open(t,(LabNodeSpec){.id=id,.idx=idx,.axis=LAB_LAY_ROW,.h=px(32),.padx=10,.gap=10,.cross=LAB_CROSS_CENTER,.paint=LAB_PAINT_ROW,.flags=LAB_NODE_INTERACTIVE,.label=label});
    if(icon)lab_leaf(t,(LabNodeSpec){.icon=icon,.icon_size=16,.ts={.role=LAB_ROLE_MUTED}});
    lab_leaf(t,(LabNodeSpec){.text=label,.w=LAB_GROW(1),.ts={.size=lab_design()->t_body,.role=LAB_ROLE_TEXT,.min_chars=6}});
    if(detail&&*detail)lab_leaf(t,(LabNodeSpec){.text=detail,.ts=lab_kit_caption(LAB_ROLE_MUTED)});
    lab_close(t);
}
void lab_model_overlays(LabApp *a,LabRect window){
    if(!lab_model_active(a))return;
    (void)window;LabTree *t=a->overlay_tree;struct LabModelUi *m=a->model;LabRect anchor;
    if(lab_node_rect_named(a->tree,"add",0,&anchor)&&lab_kit_popover_begin(t,&a->ui,"add",anchor,LAB_PLACE_ABOVE,280)){
        menu_item(t,"add-part",0,"Part","A new empty part",LAB_ICON_PART);
        menu_item(t,"add-circuit",0,"Circuit","Devices, nets and wires",LAB_ICON_WIRE);
        menu_item(t,"add-code",0,"Code","A controller and its I/O",LAB_ICON_CODE);
        lab_kit_popover_end(t);
    }
    if(lab_node_rect_named(a->tree,"tool",3,&anchor)&&lab_kit_popover_begin(t,&a->ui,"pattern",anchor,LAB_PLACE_ABOVE,200)){
        menu_item(t,"pattern",0,"Linear","Copies along an axis",LAB_ICON_PATTERN);menu_item(t,"pattern",1,"Radial","Copies around an axis",LAB_ICON_PATTERN);menu_item(t,"pattern",2,"Mirror","Mirrors across a plane",LAB_ICON_PATTERN);
        lab_kit_popover_end(t);
    }
    if(lab_node_rect_named(a->tree,"more",0,&anchor)&&lab_kit_popover_begin(t,&a->ui,"more",anchor,LAB_PLACE_ABOVE,420)){
        static const char *titles[]={"NEEDS ATTENTION","NOT SOLVED","SOLVED"};
        lab_open(t,(LabNodeSpec){.id="all",.axis=LAB_LAY_COLUMN,.h=((LabSize){LAB_SZ_FIT,0,0,360}),.gap=2,.flags=LAB_NODE_SCROLL_Y});
        for(int group=0;group<3;group++){bool any=false;
            for(size_t k=0;k<m->study_count;k++){const LabStudyInfo *s=&m->studies[k];if(study_order(s)!=group)continue;
                if(!any){lab_kit_section_title(t,titles[group]);any=true;}
                lab_open(t,(LabNodeSpec){.id="study",.idx=(unsigned)k,.axis=LAB_LAY_ROW,.h=px(32),.padx=8,.gap=8,.cross=LAB_CROSS_CENTER,.paint=LAB_PAINT_ROW,.flags=LAB_NODE_INTERACTIVE,.label=s->name});
                lab_leaf(t,(LabNodeSpec){.text=s->name,.w=LAB_GROW(1),.ts={.size=lab_design()->t_body,.role=LAB_ROLE_TEXT,.min_chars=8}});
                lab_leaf(t,(LabNodeSpec){.text=s->word,.ts=lab_kit_caption(s->attention?LAB_ROLE_WARNING:LAB_ROLE_MUTED)});lab_close(t);}}
        lab_close(t);lab_kit_popover_end(t);
    }
    if(lab_app_section(a)==LAB_SECTION_CIRCUIT)lab_circuit_overlays(a);else if(lab_app_section(a)==LAB_SECTION_CODE)lab_code_overlays(a);
}
void lab_model_overlays_after(LabApp *a){
    if(!lab_model_active(a))return;
    LabTree *t=a->overlay_tree;struct LabModelUi *m=a->model;unsigned i;
    if(lab_clicked(t,"add-part")){lab_ui_overlay_close(&a->ui,lab_id("add"));lab_cad_new_part(a);}
    if(lab_clicked(t,"add-circuit")){lab_ui_overlay_close(&a->ui,lab_id("add"));lab_app_open_section(a,LAB_SECTION_CIRCUIT);}
    if(lab_clicked(t,"add-code")){lab_ui_overlay_close(&a->ui,lab_id("add"));lab_app_open_section(a,LAB_SECTION_CODE);}
    if(lab_clicked_idx(t,"pattern",&i)){lab_ui_overlay_close(&a->ui,lab_id("pattern"));lab_cad_create_feature(a,i==0?LAB_FEATURE_LINEAR:i==1?LAB_FEATURE_RADIAL:LAB_FEATURE_MIRROR);}
    if(lab_clicked_idx(t,"study",&i)&&i<m->study_count){lab_ui_overlay_close(&a->ui,lab_id("more"));lab_app_open_study(a,&m->studies[i],m->studies[i].phase==LAB_STATE_DONE||m->studies[i].phase==LAB_STATE_WARNING);}
    if(lab_app_section(a)==LAB_SECTION_CIRCUIT)lab_circuit_overlays_after(a);else if(lab_app_section(a)==LAB_SECTION_CODE)lab_code_overlays_after(a);
}

/* ---------- pointer: anchored dimensions ---------- */
bool lab_model_event(LabApp *a,const LabEvent *e){
    if(!lab_model_active(a))return false;
    struct LabModelUi *m=a->model;
    if(e->kind==LAB_EVENT_MOVE){m->hovered_note=lab_annot_hit(&m->notes,e->x,e->y);return false;}
    if(e->kind==LAB_EVENT_DOWN&&e->button==0&&!a->measure_mode&&lab_contains(a->viewport,e->x,e->y)){   /* with the Measure tool active a click measures, even under a dimension label */
        unsigned id=lab_annot_hit(&m->notes,e->x,e->y);if(!id)return false;
        m->selected_note=id;
        if(id==NOTE_WIDTH)a->ui.next_focus=F_ELEMENT+2;else if(id==NOTE_HEIGHT)a->ui.next_focus=F_ELEMENT+3;
        return true;
    }
    return false;
}
