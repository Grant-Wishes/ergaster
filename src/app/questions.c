#include "questions.h"
#include "lab/nonlinear.h"
#include "lab/reduced_structural.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* Questions: what the Study and Result chapters and the project home talk about (questions.h). A question is read from the project and the archive every time; the functions that change one are thin
   sequences of Command Core commands inside one transaction, so each is a single undo step and nothing is kept here. */
static double comp(LabVec3 v,unsigned axis){return axis==0?v.x:axis==1?v.y:v.z;}
static LabVec3 unit_axis(unsigned axis,double sign){return axis==0?lab_vec(sign,0,0):axis==1?lab_vec(0,sign,0):lab_vec(0,0,sign);}
unsigned lab_question_long_axis(const LabMeasurements *m){LabVec3 s=lab_sub(m->maximum,m->minimum);return s.x>=s.y&&s.x>=s.z?0:s.y>=s.z?1:2;}
LabQuestionKind lab_question_kind_of(const LabStructuralStudy *s){return s->type==1?LAB_Q_MODAL:s->type==2?LAB_Q_NONLINEAR:s->type==3?LAB_Q_BUCKLING:LAB_Q_STATIC;}
const char *lab_question_title(LabQuestionKind k){static const char *t[]={"How far does it deflect under load?","How does it vibrate?","When does it buckle?","What happens along the load path?"};return k<LAB_Q_KINDS?t[k]:"";}
const char *lab_question_kind_name(LabQuestionKind k){static const char *t[]={"Static","Modal","Buckling","Nonlinear path"};return k<LAB_Q_KINDS?t[k]:"";}
static const LabStructuralRegion *region_of(const LabProject *p,LabId study){for(size_t i=0;i<lab_structural_region_count(p);i++)if(lab_structural_region_at(p,i)->study==study)return lab_structural_region_at(p,i);return NULL;}
const LabRequirement *lab_question_requirement(const LabProject *p,LabId study,unsigned *index){
    for(size_t i=0;i<lab_requirement_count(p);i++){const LabRequirement *r=lab_requirement_at(p,i);for(unsigned k=0;k<r->count;k++)if(r->study[k]==study){if(index)*index=(unsigned)i;return r;}}
    return NULL;
}
const char *lab_question_material_name(const LabProject *p,LabId id,char *out,size_t cap){
    const LabStructuralMaterial *sm=lab_structural_material(p,id);const LabMaterial *m=sm?lab_material(p,sm->material):NULL;snprintf(out,cap,"%s",m?m->name:"No material");return out;
}

/* ---------- reading ---------- */
static int severity(LabVerdict v){return v==LAB_VERDICT_FAILS?3:v==LAB_VERDICT_UNDETERMINED?2:v==LAB_VERDICT_NOT_EVALUATED?1:0;}
static void fill(LabApp *a,const LabProject *p,const LabStructuralStudy *s,const LabVerdicts *verdicts,uint64_t hash,LabQuestion *q){
    *q=(LabQuestion){.study=s->id,.kind=lab_question_kind_of(s),.idealized=s->idealization!=0,.step=LAB_STEP_MATERIAL};
    snprintf(q->name,sizeof q->name,"%s",s->name);
    const LabStructuralRegion *region=region_of(p,s->id);
    if(region){q->region=region->id;q->part=region->part;q->material=region->material;const LabEntity *e=lab_entity(p,region->part);snprintf(q->part_name,sizeof q->part_name,"%s",e?e->name:"");}
    for(size_t i=0;i<lab_structural_bc_count(p);i++)if(lab_structural_bc_at(p,i)->study==s->id)q->supports++;
    for(size_t i=0;i<lab_structural_load_count(p);i++)if(lab_structural_load_at(p,i)->study==s->id)q->loads++;
    q->needs_load=q->kind!=LAB_Q_MODAL;
    int worst=-1;
    for(size_t i=0;i<lab_requirement_count(p);i++){const LabRequirement *r=lab_requirement_at(p,i);bool names=false;unsigned at=0;for(unsigned k=0;k<r->count;k++)if(r->study[k]==s->id){names=true;at=k;}
        if(!names)continue;
        q->requirements++;if(!q->requirement){q->requirement=r->id;q->evidence=r->evidence[at];}
        if(i<verdicts->count){const LabRequirementOutcome *o=&verdicts->outcomes[i];if(severity(o->verdict)>worst||(severity(o->verdict)==worst&&o->confidence<q->confidence)){worst=severity(o->verdict);q->verdict=o->verdict;q->confidence=o->confidence;q->judged=true;}}}
    bool material=region&&lab_structural_material(p,region->material);
    q->step=!material?LAB_STEP_MATERIAL:!q->supports?LAB_STEP_SUPPORT:(q->needs_load&&!q->loads)?LAB_STEP_LOAD:LAB_STEP_RUN;
    q->has_result=lab_hub_structural(a,s->id,hash)!=NULL;
    if(!q->has_result&&q->evidence&&lab_hub_evidence(a,q->evidence,hash))q->has_result=true;
    uint64_t other=0;q->stale=!q->has_result&&lab_hub_structural_any(a,s->id,&other)!=NULL;
    q->active=lab_hub_active(a,s->id);
    if(q->step==LAB_STEP_RUN&&q->has_result)q->step=LAB_STEP_DONE;
    q->attention=q->stale||(q->judged&&(q->verdict==LAB_VERDICT_FAILS||q->verdict==LAB_VERDICT_UNDETERMINED));
}
static int group(const LabQuestion *q){return q->attention?0:q->step!=LAB_STEP_DONE?1:2;}
size_t lab_questions(LabApp *a,LabQuestion *out,size_t cap){
    const LabProject *p=lab_project(a->editor);const LabVerdicts *verdicts=lab_hub_verdicts(a);uint64_t hash=lab_hub_live_hash(a);size_t n=0;
    LabQuestion *all=calloc(lab_structural_study_count(p)?lab_structural_study_count(p):1,sizeof *all);if(!all)return 0;
    size_t total=lab_structural_study_count(p);
    for(size_t i=0;i<total;i++)fill(a,p,lab_structural_study_at(p,i),verdicts,hash,&all[i]);
    for(int g=0;g<3;g++)for(size_t i=0;i<total&&n<cap;i++)if(group(&all[i])==g)out[n++]=all[i];
    free(all);return n;
}
bool lab_question(LabApp *a,LabId study,LabQuestion *out){
    const LabProject *p=lab_project(a->editor);const LabStructuralStudy *s=lab_structural_study(p,study);if(!s)return false;
    fill(a,p,s,lab_hub_verdicts(a),lab_hub_live_hash(a),out);return true;
}
double lab_question_force(const LabProject *p,LabId study,double v[3]){
    double sum[3]={0,0,0};
    for(size_t i=0;i<lab_structural_load_count(p);i++){const LabStructuralLoad *l=lab_structural_load_at(p,i);if(l->study!=study||(l->type!=0&&l->type!=6))continue;sum[0]+=l->x;sum[1]+=l->y;sum[2]+=l->z;}
    if(v){memcpy(v,sum,sizeof sum);}return sqrt(sum[0]*sum[0]+sum[1]*sum[1]+sum[2]*sum[2]);
}

/* ---------- geometry of the glyphs ---------- */
static bool measure(LabApp *a,LabId study,LabAnchor *out,const LabStructuralRegion **region){
    const LabProject *p=lab_project(a->editor);const LabStructuralRegion *r=region_of(p,study);if(!r)return false;LabMeasurements m;
    if(lab_cad_measure(a->cad,r->part,&m).code||!m.bodies)return false;
    *out=(LabAnchor){.valid=true,.minimum=m.minimum,.maximum=m.maximum,.matrix=lab_entity_matrix(p,r->part)};
    LabVec3 s=lab_sub(m.maximum,m.minimum);out->size[0]=s.x;out->size[1]=s.y;out->size[2]=s.z;out->point=lab_mul(lab_add(m.minimum,m.maximum),.5);out->axis=lab_question_long_axis(&m);
    if(region){*region=r;}return true;
}
static void place(LabAnchor *out,unsigned selector,unsigned axis,double coordinate,double px,double py,double pz){
    out->normal=(LabVec3){0};
    if(selector==1){double mid=.5*(comp(out->minimum,axis)+comp(out->maximum,axis));double *c=axis==0?&out->point.x:axis==1?&out->point.y:&out->point.z;*c=coordinate;out->normal=unit_axis(axis,coordinate>=mid?1:-1);out->axis=axis;}
    else if(selector==3||selector==4){out->point=lab_vec(px,py,pz);unsigned a=out->axis;double mid=.5*(comp(out->minimum,a)+comp(out->maximum,a));out->normal=unit_axis(a,comp(out->point,a)>=mid?1:-1);}
}
bool lab_question_support_anchor(LabApp *a,LabId study,LabAnchor *out){
    const LabProject *p=lab_project(a->editor);const LabStructuralRegion *r;if(!measure(a,study,out,&r))return false;
    for(size_t i=0;i<lab_structural_bc_count(p);i++){const LabStructuralBC *b=lab_structural_bc_at(p,i);if(b->study!=study)continue;place(out,b->selector,b->axis,b->coordinate,b->px,b->py,b->pz);return true;}
    out->valid=false;return false;
}
bool lab_question_load_anchor(LabApp *a,LabId study,LabAnchor *out){
    const LabProject *p=lab_project(a->editor);const LabStructuralRegion *r;if(!measure(a,study,out,&r))return false;
    for(size_t i=0;i<lab_structural_load_count(p);i++){const LabStructuralLoad *l=lab_structural_load_at(p,i);if(l->study!=study)continue;place(out,l->selector,l->axis,l->coordinate,l->px,l->py,l->pz);return true;}
    out->valid=false;return false;
}
bool lab_question_ghost_anchor(LabApp *a,LabId study,LabAnchor *out){
    const LabStructuralRegion *r;if(!measure(a,study,out,&r))return false;
    LabAnchor support;unsigned axis=out->axis;double coordinate=comp(out->maximum,axis);
    if(lab_question_support_anchor(a,study,&support)&&support.valid&&comp(support.normal,axis)>0)coordinate=comp(out->minimum,axis);   /* the free end is the one that is not fixed */
    place(out,1,axis,coordinate,0,0,0);out->valid=true;return true;
}

/* ---------- writing ---------- */
typedef struct { LabApp *a;bool ok;LabResult error; } Txn;
static LabId push(Txn *t,LabCommand c){
    if(!t->ok){return 0;}LabResult r=lab_apply(t->a->editor,&c);
    if(r.code){t->ok=false;t->error=r;return 0;}
    return r.id;
}
static bool open_txn(Txn *t,LabApp *a){*t=(Txn){.a=a,.ok=true};t->error=lab_begin(a->editor);if(t->error.code){t->ok=false;return false;}return true;}
static LabResult close_txn(Txn *t,const char *message){
    if(!t->ok){if(lab_in_transaction(t->a->editor))(void)lab_rollback(t->a->editor);lab_app_status(t->a,t->error);return t->error;}
    LabResult r=lab_commit(t->a->editor);if(!r.code)r.message[0]=0,snprintf(r.message,sizeof r.message,"%s",message);lab_app_status(t->a,r);return r;
}
LabId lab_question_default_part(LabApp *a){
    const LabProject *p=lab_project(a->editor);const LabEntity *e=lab_entity(p,a->selected);LabMeasurements m;
    if(e&&e->type==LAB_PART&&!lab_cad_measure(a->cad,e->id,&m).code&&m.bodies)return e->id;
    for(size_t i=0;i<lab_entity_count(p);i++){e=lab_entity_at(p,i);if(e->type==LAB_PART&&!lab_cad_measure(a->cad,e->id,&m).code&&m.bodies)return e->id;}
    return 0;
}
static const char *quantity_phrase[]={"Stress","Deflection","Buckling factor","Frequency","Temperature","Mass"};
static void limit_name(char *out,size_t cap,unsigned quantity,unsigned sense,double limit,const char *suffix){
    char number[48];lab_ui_number(number,sizeof number,lab_requirement_format_kind(quantity),limit,-1);
    char full[160];snprintf(full,sizeof full,"%s at %s %s%s%s",quantity_phrase[quantity],sense==LAB_REQ_AT_LEAST?"least":"most",number,suffix&&*suffix?", ":"",suffix&&*suffix?suffix:"");
    if(strlen(full)>=cap){full[cap-1]=0;}snprintf(out,cap,"%s",full);
}
typedef struct { const char *name;double density,young,poisson,expansion;const char *provenance; } MaterialPreset;
static const MaterialPreset presets[]={
    {"Steel (generic, unverified)",7850,200e9,.3,12e-6,"Generic handbook values; replace with sourced values"},
    {"Aluminium (generic, unverified)",2700,69e9,.33,23.6e-6,"Generic handbook values; replace with sourced values"}};
static LabId ensure_structural_material(Txn *t,LabId part,unsigned preset_if_none,LabId *base_out){
    const LabProject *p=lab_project(t->a->editor);LabId base=lab_entity_material(p,part);
    if(base)for(size_t i=0;i<lab_structural_material_count(p);i++)if(lab_structural_material_at(p,i)->material==base){if(base_out)*base_out=base;return lab_structural_material_at(p,i)->id;}
    if(lab_structural_material_count(p)){if(base_out)*base_out=lab_structural_material_at(p,0)->material;return lab_structural_material_at(p,0)->id;}
    const MaterialPreset *pr=&presets[preset_if_none%2];
    LabCommand m={.kind=LAB_SET_MATERIAL,.material={.version=1,.density=pr->density}};snprintf(m.material.name,sizeof m.material.name,"%s",pr->name);
    LabId base_id=push(t,m);if(!base_id)return 0;
    LabCommand s={.kind=LAB_SET_STRUCTURAL_MATERIAL,.structural_material={.version=1,.material=base_id,.young=pr->young,.poisson=pr->poisson,.expansion=pr->expansion,.reference_temperature=293.15}};
    snprintf(s.structural_material.provenance,sizeof s.structural_material.provenance,"%s",pr->provenance);
    if(base_out){*base_out=base_id;}return push(t,s);
}
static void unique_name(const LabProject *p,char *name,size_t cap){
    char base[LAB_NAME_CAP];snprintf(base,sizeof base,"%s",name);
    for(unsigned n=2;n<100;n++){bool taken=false;for(size_t i=0;i<lab_structural_study_count(p);i++)if(!strcmp(lab_structural_study_at(p,i)->name,name))taken=true;if(!taken)return;snprintf(name,cap,"%.88s %u",base,n);}
}
static void load_record(LabApp *a,LabCommand *c,LabId study,LabId region,bool idealized,unsigned axis,LabVec3 at_min_max,double coordinate,LabVec3 force){
    (void)a;(void)at_min_max;
    *c=(LabCommand){.kind=LAB_SET_STRUCTURAL_LOAD,.structural_load={.study=study,.region=region,.selector=1,.axis=axis,.coordinate=coordinate,.tolerance=1e-8,.type=idealized?6u:0u,.x=force.x,.y=force.y,.z=force.z}};
}
LabResult lab_question_create(LabApp *a,LabQuestionKind kind,LabId part,LabId *out_study){
    const LabProject *p=lab_project(a->editor);const LabEntity *e=lab_entity(p,part);LabMeasurements m;
    if(!e||lab_cad_measure(a->cad,part,&m).code||!m.bodies){LabResult r={.code=LAB_INVALID,.message="Select a part with a shape first"};lab_app_status(a,r);return r;}
    LabVec3 size=lab_sub(m.maximum,m.minimum);unsigned axis=lab_question_long_axis(&m);double length=comp(size,axis);
    if(!(length>0)){LabResult r={.code=LAB_INVALID,.message="The part has no length to analyse"};lab_app_status(a,r);return r;}
    if(kind==LAB_Q_NONLINEAR){LabResult r={.code=LAB_CONFLICT,.message="A nonlinear path follows a buckling question: ask that first"};lab_app_status(a,r);return r;}
    char part_name[LAB_NAME_CAP];snprintf(part_name,sizeof part_name,"%s",e->name);
    Txn t;if(!open_txn(&t,a))return close_txn(&t,"");
    LabId base=0,material=ensure_structural_material(&t,part,0,&base);
    double cross=fmax(comp(size,(axis+1)%3),comp(size,(axis+2)%3));
    /* a member much longer than it is thick is a beam for every kind of question: a solid mesh fine enough for a 2 mm strip of a metre is not what a first answer needs (and the coarse one does not converge) */
    bool beam=kind==LAB_Q_BUCKLING||length>8*cross;LabStructuralStudy s=lab_structural_defaults();
    s.type=kind==LAB_Q_MODAL?1:kind==LAB_Q_BUCKLING?3:0;s.idealization=beam?1:0;s.modes=kind==LAB_Q_STATIC?1:6;
    s.size=beam?length/16:length/8;s.element_order=beam?0:2;
    snprintf(s.name,sizeof s.name,"%.60s · %s",part_name,lab_question_kind_name(kind));unique_name(lab_project(a->editor),s.name,sizeof s.name);   /* the project of before the edits is gone: both come from the live one, the name from a copy */
    LabId study=push(&t,(LabCommand){.kind=LAB_SET_STRUCTURAL_STUDY,.structural_study=s});
    LabId region=study?push(&t,(LabCommand){.kind=LAB_SET_STRUCTURAL_REGION,.structural_region={.study=study,.part=part,.material=material,.temperature=293.15}}):0;
    if(region&&beam){
        /* the member axis and the orientation of the section from the part's long axis; the section is the bounding rectangle, said so in the assumptions */
        LabVec3 ax=unit_axis(axis,1),yv=axis==0?lab_vec(0,1,0):axis==1?lab_vec(0,0,1):lab_vec(1,0,0),zv=lab_cross(ax,yv);
        double width=fabs(comp(size,axis==0?1:axis==1?2:0)),height=fabs(comp(size,axis==0?2:axis==1?0:1));(void)zv;
        LabId section=push(&t,(LabCommand){.kind=LAB_SET_STRUCTURAL_SECTION,.structural_section={.family=0,.width=width,.height=height,.web=.1*fmin(width,height),.flange=.1*fmin(width,height),.name="Rectangle from the part's bounding box"}});
        if(section){LabVec3 origin=lab_mul(lab_add(m.minimum,m.maximum),.5);const double *o[3]={&origin.x,&origin.y,&origin.z};
            push(&t,(LabCommand){.kind=LAB_SET_STRUCTURAL_IDEALIZATION,.structural_idealization={.region=region,.section=section,.length=length,.ox=axis==0?m.minimum.x:*o[0],.oy=axis==1?m.minimum.y:*o[1],.oz=axis==2?m.minimum.z:*o[2],.ax=ax.x,.ay=ax.y,.az=ax.z,.yx=yv.x,.yy=yv.y,.yz=yv.z}});}
    }
    if(region){
        LabCommand bc={.kind=LAB_SET_STRUCTURAL_BC,.structural_bc={.study=study,.region=region,.selector=1,.axis=axis,.coordinate=comp(m.minimum,axis),.tolerance=1e-8,.mask=beam?63u:7u}};push(&t,bc);
        if(kind!=LAB_Q_MODAL){
            /* across the weaker section direction for a deflection, along the member (compression) for a buckling factor: 1 kN is the reference load that a factor multiplies */
            unsigned across=axis==0?(size.y<size.z?1:2):axis==1?(size.x<size.z?0:2):(size.x<size.y?0:1);
            LabVec3 force=kind==LAB_Q_BUCKLING?unit_axis(axis,-1000):unit_axis(across,-1000);
            LabCommand ld;load_record(a,&ld,study,region,beam,axis,(LabVec3){0},comp(m.maximum,axis),force);push(&t,ld);
        }
        /* the convergence study that carries the evidence of the answer: a refinement of the mesh of this study, its metric the quantity the requirement judges */
        unsigned metric=kind==LAB_Q_BUCKLING?6u:kind==LAB_Q_MODAL?2u:0u;
        LabVerificationDefinition v={.version=1,.target=study,.domain=0,.kind=0,.levels=kind==LAB_Q_BUCKLING?4u:3u,.metric=metric,.initial=beam?length/8:length/6,.ratio=2,.duration=1,.absolute_tolerance=1e-9,.relative_tolerance=.03};
        snprintf(v.name,sizeof v.name,"%.60s: mesh study",s.name);
        LabId evidence=push(&t,(LabCommand){.kind=LAB_SET_VERIFICATION,.verification=v});
        if(evidence&&kind!=LAB_Q_MODAL){
            LabRequirement r={.version=LAB_REQUIREMENT_VERSION,.quantity=kind==LAB_Q_BUCKLING?(unsigned)LAB_REQ_BUCKLING_FACTOR:(unsigned)LAB_REQ_DISPLACEMENT,.sense=kind==LAB_Q_BUCKLING?(unsigned)LAB_REQ_AT_LEAST:(unsigned)LAB_REQ_AT_MOST,
                .limit=kind==LAB_Q_BUCKLING?3.:length/200,.count=1,.target=part};
            r.study[0]=study;r.evidence[0]=evidence;snprintf(r.unit,sizeof r.unit,"%s",kind==LAB_Q_BUCKLING?"":"mm");limit_name(r.name,sizeof r.name,r.quantity,r.sense,r.limit,"");
            push(&t,(LabCommand){.kind=LAB_SET_REQUIREMENT,.requirement=r});
        }
    }
    (void)base;
    double box=size.x*size.y*size.z;
    bool approximate=beam&&(m.bodies!=1||!(box>0)||fabs(box-m.volume)>1e-8*box);
    LabResult done=close_txn(&t,approximate?"Full rectangular beam assumed. Check the actual section before judging this part.":"Question added");if(!done.code&&out_study)*out_study=study;return done;
}
static LabResult edit_study(LabApp *a,LabId id,void (*change)(LabStructuralStudy *,double),double value,const char *message){
    const LabStructuralStudy *s=lab_structural_study(lab_project(a->editor),id);if(!s)return (LabResult){.code=LAB_NOT_FOUND,.id=id,.message="the study does not exist"};
    LabStructuralStudy copy=*s;change(&copy,value);LabResult r=lab_apply(a->editor,&(LabCommand){.kind=LAB_SET_STRUCTURAL_STUDY,.id=id,.structural_study=copy});if(!r.code)snprintf(r.message,sizeof r.message,"%s",message);lab_app_status(a,r);return r;
}
static void set_size(LabStructuralStudy *s,double v){s->size=v;}
LabResult lab_question_set_mesh(LabApp *a,LabId study,double size){
    if(!(size>0)||!isfinite(size)){LabResult r={.code=LAB_INVALID,.message="The mesh size must be a positive length"};lab_app_status(a,r);return r;}
    return edit_study(a,study,set_size,size,"Mesh size changed");
}
LabResult lab_question_set_material(LabApp *a,LabId study,LabId material){
    const LabProject *p=lab_project(a->editor);const LabStructuralRegion *r=region_of(p,study);
    if(!r||!lab_structural_material(p,material)){LabResult e={.code=LAB_REFERENCE_MISSING,.message="That material is not in the model"};lab_app_status(a,e);return e;}
    LabStructuralRegion copy=*r;copy.material=material;LabResult res=lab_apply(a->editor,&(LabCommand){.kind=LAB_SET_STRUCTURAL_REGION,.id=r->id,.structural_region=copy});
    if(!res.code){snprintf(res.message,sizeof res.message,"Material changed");}lab_app_status(a,res);return res;
}
LabResult lab_question_add_material(LabApp *a,LabId study,unsigned preset){
    const LabProject *p=lab_project(a->editor);const LabStructuralRegion *r=region_of(p,study);if(!r){LabResult e={.code=LAB_NOT_FOUND,.message="The question has no region"};lab_app_status(a,e);return e;}
    const MaterialPreset *pr=&presets[preset%2];Txn t;if(!open_txn(&t,a))return close_txn(&t,"");
    LabCommand m={.kind=LAB_SET_MATERIAL,.material={.version=1,.density=pr->density}};snprintf(m.material.name,sizeof m.material.name,"%s",pr->name);LabId base=push(&t,m);
    LabCommand s={.kind=LAB_SET_STRUCTURAL_MATERIAL,.structural_material={.version=1,.material=base,.young=pr->young,.poisson=pr->poisson,.expansion=pr->expansion,.reference_temperature=293.15}};
    snprintf(s.structural_material.provenance,sizeof s.structural_material.provenance,"%s",pr->provenance);LabId sm=base?push(&t,s):0;
    if(sm){LabStructuralRegion copy=*r;copy.material=sm;push(&t,(LabCommand){.kind=LAB_SET_STRUCTURAL_REGION,.id=r->id,.structural_region=copy});}
    return close_txn(&t,"Material added and selected");
}
LabResult lab_question_set_support(LabApp *a,LabId study,bool at_end){
    const LabProject *p=lab_project(a->editor);LabAnchor an;const LabStructuralRegion *region;if(!measure(a,study,&an,&region)){LabResult e={.code=LAB_INVALID,.message="The part has no shape yet"};lab_app_status(a,e);return e;}
    const LabStructuralBC *existing=NULL;for(size_t i=0;i<lab_structural_bc_count(p);i++)if(lab_structural_bc_at(p,i)->study==study){existing=lab_structural_bc_at(p,i);break;}
    unsigned axis=an.axis;double coordinate=at_end?comp(an.maximum,axis):comp(an.minimum,axis);
    LabStructuralBC bc=existing?*existing:(LabStructuralBC){.study=study,.region=region->id,.tolerance=1e-8,.mask=lab_structural_study(p,study)->idealization?63u:7u};
    bc.selector=1;bc.axis=axis;bc.coordinate=coordinate;
    LabResult r=lab_apply(a->editor,&(LabCommand){.kind=LAB_SET_STRUCTURAL_BC,.id=existing?existing->id:0,.structural_bc=bc});if(!r.code)snprintf(r.message,sizeof r.message,"Support set");lab_app_status(a,r);return r;
}
LabResult lab_question_default_load(LabApp *a,LabId study){
    const LabProject *p=lab_project(a->editor);LabAnchor an,ghost;const LabStructuralRegion *region;const LabStructuralStudy *s=lab_structural_study(p,study);
    if(!s||!measure(a,study,&an,&region)||!lab_question_ghost_anchor(a,study,&ghost)){LabResult e={.code=LAB_INVALID,.message="The part has no shape yet"};lab_app_status(a,e);return e;}
    LabVec3 size=lab_sub(an.maximum,an.minimum);unsigned axis=an.axis;
    unsigned across=axis==0?(size.y<size.z?1:2):axis==1?(size.x<size.z?0:2):(size.x<size.y?0:1);
    bool compression=s->type==3||s->type==2;LabVec3 force=compression?unit_axis(axis,comp(ghost.normal,axis)>0?-1000:1000):unit_axis(across,-1000);
    LabCommand ld;load_record(a,&ld,study,region->id,s->idealization!=0,axis,(LabVec3){0},comp(ghost.point,axis),force);
    LabResult r=lab_apply(a->editor,&ld);if(!r.code)snprintf(r.message,sizeof r.message,"Load set");lab_app_status(a,r);return r;
}
LabResult lab_question_set_force(LabApp *a,LabId study,double newtons){
    const LabProject *p=lab_project(a->editor);double v[3];double magnitude=lab_question_force(p,study,v);
    if(!(newtons>0)||!isfinite(newtons)||!(magnitude>0)){LabResult e={.code=LAB_INVALID};snprintf(e.message,sizeof e.message,"%s",magnitude>0?"The force must be a positive number of newtons":"Set a load first");lab_app_status(a,e);return e;}
    double k=newtons/magnitude;LabStructuralLoad loads[16];size_t n=0;   /* copied before the transaction opens: a pointer into the project does not survive an edit */
    for(size_t i=0;i<lab_structural_load_count(p)&&n<16;i++){const LabStructuralLoad *l=lab_structural_load_at(p,i);if(l->study==study&&(l->type==0||l->type==6))loads[n++]=*l;}
    Txn t;if(!open_txn(&t,a))return close_txn(&t,"");
    for(size_t i=0;i<n&&t.ok;i++){LabStructuralLoad l=loads[i];l.x*=k;l.y*=k;l.z*=k;push(&t,(LabCommand){.kind=LAB_SET_STRUCTURAL_LOAD,.id=l.id,.structural_load=l});}
    return close_txn(&t,"Force changed");
}
LabResult lab_question_set_direction(LabApp *a,LabId study,unsigned axis,bool negative){
    const LabProject *p=lab_project(a->editor);const LabStructuralLoad *only=NULL;unsigned n=0;
    for(size_t i=0;i<lab_structural_load_count(p);i++)if(lab_structural_load_at(p,i)->study==study){only=lab_structural_load_at(p,i);n++;}
    if(n!=1||axis>2){LabResult e={.code=LAB_CONFLICT,.message="The direction of several loads is not set from here"};lab_app_status(a,e);return e;}
    double v[3];double magnitude=lab_question_force(p,study,v);if(!(magnitude>0))magnitude=1000;
    LabStructuralLoad l=*only;l.x=l.y=l.z=0;(axis==0?&l.x:axis==1?&l.y:&l.z)[0]=negative?-magnitude:magnitude;
    LabResult r=lab_apply(a->editor,&(LabCommand){.kind=LAB_SET_STRUCTURAL_LOAD,.id=only->id,.structural_load=l});if(!r.code)snprintf(r.message,sizeof r.message,"Direction changed");lab_app_status(a,r);return r;
}
LabResult lab_question_set_limit(LabApp *a,LabId study,double value){
    const LabProject *p=lab_project(a->editor);const LabStructuralStudy *s=lab_structural_study(p,study);
    if(!s||s->type==2){LabResult e={.code=LAB_INVALID,.message="The core judges no limit for a nonlinear path"};lab_app_status(a,e);return e;}
    if(!(value>0)||!isfinite(value)){LabResult e={.code=LAB_INVALID,.message="The limit must be a positive number"};lab_app_status(a,e);return e;}
    LabQuestionKind kind=lab_question_kind_of(s);
    unsigned quantity=kind==LAB_Q_BUCKLING?(unsigned)LAB_REQ_BUCKLING_FACTOR:kind==LAB_Q_MODAL?(unsigned)LAB_REQ_FREQUENCY:(unsigned)LAB_REQ_DISPLACEMENT;
    unsigned sense=kind==LAB_Q_STATIC?(unsigned)LAB_REQ_AT_MOST:(unsigned)LAB_REQ_AT_LEAST;unsigned metric=kind==LAB_Q_BUCKLING?6u:kind==LAB_Q_MODAL?2u:0u;
    const LabRequirement *existing=lab_question_requirement(p,study,NULL);const LabStructuralRegion *region=region_of(p,study);
    Txn t;if(!open_txn(&t,a))return close_txn(&t,"");
    LabRequirement r=existing?*existing:(LabRequirement){.version=LAB_REQUIREMENT_VERSION,.quantity=quantity,.sense=sense,.count=1,.target=region?region->part:0};
    if(!existing){
        r.study[0]=study;LabId evidence=0;
        for(size_t i=0;i<lab_verification_study_count(p);i++){const LabVerificationDefinition *v=lab_verification_study_at(p,i);if(v->target==study&&v->metric==metric&&v->kind==0&&v->domain==0){evidence=v->id;break;}}
        if(!evidence){LabVerificationDefinition v={.version=1,.target=study,.levels=kind==LAB_Q_BUCKLING?4u:3u,.metric=metric,.initial=s->size*(kind==LAB_Q_BUCKLING?2:1)*4,.ratio=2,.duration=1,.absolute_tolerance=1e-9,.relative_tolerance=.03};snprintf(v.name,sizeof v.name,"%.60s: mesh study",s->name);evidence=push(&t,(LabCommand){.kind=LAB_SET_VERIFICATION,.verification=v});}
        r.evidence[0]=evidence;
    }
    r.limit=value;snprintf(r.unit,sizeof r.unit,"%s",quantity==LAB_REQ_DISPLACEMENT?"mm":quantity==LAB_REQ_FREQUENCY?"Hz":"");
    const char *suffix=existing?"":"";(void)suffix;limit_name(r.name,sizeof r.name,r.quantity,r.sense,value,"");
    push(&t,(LabCommand){.kind=LAB_SET_REQUIREMENT,.id=existing?existing->id:0,.requirement=r});
    return close_txn(&t,"Limit set");
}
const LabVerificationDefinition *lab_question_ladder(const LabProject *p,LabId study){
    const LabRequirement *r=lab_question_requirement(p,study,NULL);
    if(r)for(unsigned k=0;k<r->count;k++)if(r->study[k]==study&&r->evidence[k]){const LabVerificationDefinition *v=lab_verification_study(p,r->evidence[k]);if(v)return v;}
    for(size_t i=0;i<lab_verification_study_count(p);i++){const LabVerificationDefinition *v=lab_verification_study_at(p,i);if(v->target==study&&v->domain==0&&v->kind==0)return v;}
    return NULL;
}
LabResult lab_question_set_number(LabApp *a,LabId study,LabQuestionNumber which,double value){
    const LabProject *p=lab_project(a->editor);const LabStructuralStudy *s=lab_structural_study(p,study);LabResult bad={.code=LAB_INVALID};
    if(!s||!isfinite(value)){snprintf(bad.message,sizeof bad.message,"Enter a number");lab_app_status(a,bad);return bad;}
    bool integer=which==LAB_NUM_ITERATIONS||which==LAB_NUM_MODES||which==LAB_NUM_LEVELS;
    if(integer)value=floor(value+.5);
    const char *why=NULL;
    switch(which){
    case LAB_NUM_TOLERANCE:if(!(value>0&&value<1))why="The tolerance is a number between 0 and 1";break;
    case LAB_NUM_ITERATIONS:if(value<10||value>1e6)why="Iterations: from 10 to 1 000 000";break;
    case LAB_NUM_MODES:if(value<1||value>12)why="Modes: from 1 to 12";break;
    case LAB_NUM_LEVELS:if(value<2||value>(double)LAB_VERIFICATION_LEVELS)why="Levels: from 2 to 16";break;
    case LAB_NUM_FIRST_SIZE:if(!(value>0))why="The first size is a positive length";break;
    case LAB_NUM_RATIO:if(!(value>1&&value<=8))why="The ratio between levels is above 1 and at most 8";break;
    }
    if(why){snprintf(bad.message,sizeof bad.message,"%s",why);lab_app_status(a,bad);return bad;}
    LabResult r;
    if(which<=LAB_NUM_MODES){LabStructuralStudy copy=*s;if(which==LAB_NUM_TOLERANCE)copy.tolerance=value;else if(which==LAB_NUM_ITERATIONS)copy.iterations=(unsigned)value;else copy.modes=(unsigned)value;
        r=lab_apply(a->editor,&(LabCommand){.kind=LAB_SET_STRUCTURAL_STUDY,.id=study,.structural_study=copy});}
    else{const LabVerificationDefinition *v=lab_question_ladder(p,study);if(!v){snprintf(bad.message,sizeof bad.message,"This question has no convergence study");lab_app_status(a,bad);return bad;}
        LabVerificationDefinition copy=*v;if(which==LAB_NUM_LEVELS)copy.levels=(unsigned)value;else if(which==LAB_NUM_FIRST_SIZE)copy.initial=value;else copy.ratio=value;
        r=lab_apply(a->editor,&(LabCommand){.kind=LAB_SET_VERIFICATION,.id=v->id,.verification=copy});}
    if(!r.code){snprintf(r.message,sizeof r.message,"Changed");}lab_app_status(a,r);return r;
}
LabResult lab_question_follow_buckling(LabApp *a,LabId buckling,LabId *out){
    const LabProject *p=lab_project(a->editor);const LabStructuralStudy *b=lab_structural_study(p,buckling);LabResult refuse={.code=LAB_CONFLICT};
    if(!b||b->type!=3){snprintf(refuse.message,sizeof refuse.message,"A nonlinear path follows a buckling question: select one first");lab_app_status(a,refuse);return refuse;}
    const LabStructuralResult *r=lab_hub_structural(a,buckling,lab_hub_live_hash(a));
    if(!r||!r->reduced||!r->reduced->buckling||!r->mode_count||!(r->reduced->factors[0]>0)){snprintf(refuse.message,sizeof refuse.message,"Run the buckling question first: the path aims at 1.5 times its factor");lab_app_status(a,refuse);return refuse;}
    double target=floor(1.5*r->reduced->factors[0]*1000+.5)/1000;const LabStructuralRegion *region=region_of(p,buckling);LabEntity const *part=region?lab_entity(p,region->part):NULL;
    if(!region||!part){snprintf(refuse.message,sizeof refuse.message,"The buckling question has no part");lab_app_status(a,refuse);return refuse;}
    /* everything that is copied is copied before the transaction opens: a pointer into the project does not survive an edit */
    LabStructuralStudy s=*b;LabStructuralRegion nr=*region;LabId old_region=region->id;char part_name[LAB_NAME_CAP];snprintf(part_name,sizeof part_name,"%s",part->name);
    LabStructuralIdealization ideal[4];size_t ideals=0;LabStructuralBC bcs[8];size_t bc_count=0;LabStructuralLoad loads[8];size_t load_count=0;
    for(size_t i=0;i<lab_structural_idealization_count(p)&&ideals<4;i++){const LabStructuralIdealization *id=lab_structural_idealization_at(p,i);if(id->region==old_region)ideal[ideals++]=*id;}
    for(size_t i=0;i<lab_structural_bc_count(p)&&bc_count<8;i++){const LabStructuralBC *bc=lab_structural_bc_at(p,i);if(bc->study==buckling)bcs[bc_count++]=*bc;}
    for(size_t i=0;i<lab_structural_load_count(p)&&load_count<8;i++){const LabStructuralLoad *l=lab_structural_load_at(p,i);if(l->study==buckling)loads[load_count++]=*l;}
    s.id=0;s.type=2;s.idealization=2;s.modes=1;snprintf(s.name,sizeof s.name,"%.60s · Nonlinear path",part_name);unique_name(p,s.name,sizeof s.name);
    Txn t;if(!open_txn(&t,a))return close_txn(&t,"");
    LabId study=push(&t,(LabCommand){.kind=LAB_SET_STRUCTURAL_STUDY,.structural_study=s});
    nr.id=0;nr.study=study;LabId rid=study?push(&t,(LabCommand){.kind=LAB_SET_STRUCTURAL_REGION,.structural_region=nr}):0;
    for(size_t i=0;i<ideals&&rid;i++){LabStructuralIdealization c=ideal[i];c.id=0;c.region=rid;push(&t,(LabCommand){.kind=LAB_SET_STRUCTURAL_IDEALIZATION,.structural_idealization=c});}
    for(size_t i=0;i<bc_count&&rid;i++){LabStructuralBC c=bcs[i];c.id=0;c.study=study;c.region=rid;c.mask=63;push(&t,(LabCommand){.kind=LAB_SET_STRUCTURAL_BC,.structural_bc=c});}
    for(size_t i=0;i<load_count&&rid;i++){LabStructuralLoad c=loads[i];c.id=0;c.study=study;c.region=rid;c.type=6;push(&t,(LabCommand){.kind=LAB_SET_STRUCTURAL_LOAD,.structural_load=c});}
    if(rid){LabStructuralNonlinear n=lab_structural_nonlinear_defaults(study);n.geometric=1;n.control=LAB_NONLINEAR_CONTROL_ARC_LENGTH;n.arc_initial=.005;n.arc_maximum=.1;n.arc_lambda_target=target;push(&t,(LabCommand){.kind=LAB_SET_STRUCTURAL_NONLINEAR,.structural_nonlinear=n});}
    LabResult done=close_txn(&t,"Nonlinear path added");if(!done.code&&out)*out=study;return done;
}
