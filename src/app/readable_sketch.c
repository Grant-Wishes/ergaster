#include "readable_ui.h"
#include "sketch_tools.h"
#include "lab/platform.h"
#include <ctype.h>
#include <inttypes.h>
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* UI-4 step 4e: the sketch mode of the scene (docs/READABLE_MODEL.md, "Step 4e"). + → Shapes → Profile (sketch), "edit sketch" at the end of a sketch's line or on the card of a
   part: the plane first (XY, XZ, YZ, a plane of the part, or a flat face parallel to one of them, which gets an offset plane), the camera turns to look straight at it and the
   rest of the model dims; a bar of round buttons in the look of ▶ + ⋯: line (a polyline: closed on its first point it is one polygon), rectangle, circle, arc through three
   points, fillet and chamfer (a corner, then its size: the corner constraints of docs/GEOMETRY.md), dimension (a line, a side or a circle, then its value; parameters allowed),
   construction, Done. Points snap to the grid, the points of the sketch, line ends and middles, centres and corners, and to the vertical and horizontal of other points; while
   a line, a rectangle or a circle is drawn its size can be typed (Tab for the next field, Enter). The bottom of the scene says whether the profile is closed, in the words of
   lab_profile_extract.

   THE RECORDS PATH. The session is a list of finished actions replayed on a fork of the live model (the draft), with the commands the text's apply uses (one per record). One
   action is one step of the session's own undo (Cmd-Z rebuilds the draft without it). The draft is rebuilt on the newest model when the model moves (an agent, the text), so
   Done never meets an older model: it publishes the draft as one undo step of the model, the text shows the sketch in its phrases, and a prompt offers to make it a solid
   (Extrude, Revolve, or Cut through the part the sketch was drawn on: the v0.1 Boolean). Esc ends what is being drawn, then (twice) the session: nothing reaches the model.
   Limits said where they bite: 128 elements per sketch, 32 points per polygon, planes parallel to XY, XZ or YZ. */
static struct LabReadableUi *R(const LabApp *a){return a->readable;}
static LabSketchSession *S(const LabApp *a){return &a->readable->sketch;}
static LabSize px(float v){return LAB_PX(v);}
#define EASE 0.45
#define SNAP_PX 9.0
#define MAX_ELEMENTS 128
bool lab_readable_sketching(const LabApp *a){return a->readable&&a->readable->sketch.stage!=SKETCH_OFF;}

/* ---------- numbers as the CAD expressions read them ---------- */
/* The shortest decimal whose CAD expression ("<d> mm": strtod(d) times 0.001) is exactly v: what is written is what the solver gets back. */
static void expr_of(double v,double scale,const char *unit,char *out,size_t cap){
    if(v==0||!isfinite(v)){snprintf(out,cap,"0");return;}
    double shown=v/scale;char b[48];bool neg=shown<0;double m=fabs(shown),target=fabs(v);
    for(int p=0;p<=12;p++){snprintf(b,sizeof b,"%.*f",p,m);if(strtod(b,NULL)*scale==target){snprintf(out,cap,"%s%s %s",neg?"-":"",b,unit);return;}}
    snprintf(out,cap,"%s%.17g %s",neg?"-":"",m,unit);
}
static void length_expr(double v,char *out,size_t cap){expr_of(v,0.001,"mm",out,cap);}
static void angle_expr(double v,char *out,size_t cap){expr_of(v,LAB_PI/180,"deg",out,cap);}
static void length_words(double v,char *out,size_t cap){lab_readable_display_quantity(v,LAB_RU_LENGTH,out,cap);}   /* the labels of the scene: the display formatter (readable_scene.c) */
static double nice_size(double v){if(!(v>0))return 1e-3;double e=pow(10,floor(log10(v))),f=v/e;return (f<2?1:f<5?2:5)*e;}

/* ---------- names ---------- */
static bool feature_named(const LabProject *p,const char *n){for(size_t i=0;i<lab_feature_count(p);i++)if(!strcmp(lab_feature_at(p,i)->name,n))return true;return false;}
static bool entity_named(const LabProject *p,const char *n){for(size_t i=0;i<lab_entity_count(p);i++)if(!strcmp(lab_entity_at(p,i)->name,n))return true;return false;}
static void unique(const LabProject *p,const char *stem,bool entity,char *out,size_t cap){
    for(unsigned k=1;k<10000;k++){if(k==1&&strchr(stem,' '))snprintf(out,cap,"%s",stem);else snprintf(out,cap,"%s %u",stem,k);if(!(entity?entity_named(p,out):feature_named(p,out)))return;}
}
static const LabEntity *part_at(const LabProject *p,unsigned k){unsigned n=0;for(size_t i=0;i<lab_entity_count(p);i++){const LabEntity *e=lab_entity_at(p,i);if(e->type==LAB_PART&&++n==k)return e;}return NULL;}

/* ---------- the plane in the world ---------- */
static LabVec3 world(const LabSketchSession *s,LabVec2 q){return lab_add(s->o,lab_add(lab_mul(s->u,q.x),lab_mul(s->v,q.y)));}
static bool screen(LabApp *a,LabVec2 q,float *x,float *y){double sx,sy;if(!lab_camera_project(&a->camera,a->viewport,world(S(a),q),&sx,&sy))return false;*x=(float)sx;*y=(float)sy;return true;}
static bool on_plane(LabApp *a,float x,float y,LabVec2 *out){
    const LabSketchSession *s=S(a);LabVec3 o,d;lab_camera_ray(&a->camera,a->viewport,x,y,&o,&d);double den=lab_dot(d,s->n);if(fabs(den)<1e-9)return false;
    double t=lab_dot(lab_sub(s->o,o),s->n)/den;LabVec3 w=lab_sub(lab_add(o,lab_mul(d,t)),s->o);*out=(LabVec2){lab_dot(w,s->u),lab_dot(w,s->v)};return true;
}
static double pixel(LabApp *a){return lab_app_pixel_radius(a,S(a)->o,1);}   /* one screen point in metres on the plane */
static void frame_plane(LabApp *a,LabPlane plane,double offset,LabId part){
    LabSketchSession *s=S(a);const LabProject *p=lab_project(a->editor);LabMatrix m=part&&lab_entity(p,part)?lab_entity_matrix(p,part):lab_identity();
    LabVec3 o=lab_matrix_point(m,lab_plane_point(plane,offset,0,0,0));s->o=o;
    s->u=lab_normalize(lab_sub(lab_matrix_point(m,lab_plane_point(plane,offset,1,0,0)),o));s->v=lab_normalize(lab_sub(lab_matrix_point(m,lab_plane_point(plane,offset,0,1,0)),o));s->n=lab_normalize(lab_sub(lab_matrix_point(m,lab_plane_point(plane,offset,0,0,1)),o));
}
/* The camera eases to look straight at the plane (its normal towards the eye, sketch x to the right, y up), framing `lo`..`hi` of the plane. */
static void ease_to(LabApp *a,LabCamera to){LabSketchSession *s=S(a);s->from=a->camera;s->to=to;s->ease_at=lab_monotonic_seconds();s->easing=true;a->camera.orthographic=to.orthographic;a->camera.free_ortho=to.free_ortho;}
static void look_at_plane(LabApp *a,LabVec2 lo,LabVec2 hi){
    LabSketchSession *s=S(a);LabCamera c=a->camera;LabVec3 n=s->n;
    c.pitch=asin(fmax(-1,fmin(1,n.z)));c.yaw=fabs(n.z)>.999?-LAB_PI/2:atan2(n.y,n.x);if(c.pitch>LAB_PI/2-1e-5)c.pitch=LAB_PI/2-1e-5;if(c.pitch<-LAB_PI/2+1e-5)c.pitch=-LAB_PI/2+1e-5;
    double aspect=a->viewport.w/fmax(1,a->viewport.h),w=fmax(hi.x-lo.x,1e-3),h=fmax(hi.y-lo.y,1e-3),half=fmax(h*.5,w*.5/fmax(.2,aspect))*1.45;
    c.target=world(s,(LabVec2){(lo.x+hi.x)*.5,(lo.y+hi.y)*.5});c.distance=fmax(.005,half/tan(.45));c.orthographic=true;c.free_ortho=true;ease_to(a,c);
}

/* ---------- the draft: the setup, then every action ---------- */
static void free_solution(LabSketchSession *s){lab_profile_free(&s->profile);lab_solved_sketch_free(&s->solved);s->solved_ok=s->profile_ok=false;}
static LabId made_id(const LabSketchSession *s,LabSketchRef r){return r.made?(r.index<s->made_count?s->made[r.index]:0):r.id;}
static LabSketchRef ref_of(const LabSketchSession *s,LabId id){for(unsigned i=0;i<s->made_count;i++)if(s->made[i]==id)return (LabSketchRef){true,i,0};return (LabSketchRef){false,0,id};}
static unsigned element_count(const LabSketchSession *s){unsigned n=0;const LabProject *p=lab_project(s->draft);for(size_t i=0;i<lab_element_count(p);i++)n+=lab_element_at(p,i)->sketch==s->d_sketch;return n;}
static LabResult add_element(LabSketchSession *s,LabElementType type,const double *v,bool construction,const LabId *points,unsigned count){
    if(s->made_count>=LAB_SKETCH_MADE)return (LabResult){.code=LAB_CONFLICT,.message="too many elements in one sketch session"};
    LabCommand c={.kind=LAB_ADD_ELEMENT,.element={.sketch=s->d_sketch,.type=type,.construction=construction}};unsigned n=lab_element_value_count(type);c.element.fixed_mask=(1u<<n)-1;
    for(unsigned k=0;k<n;k++){if(lab_element_value_kind(type,k)==LAB_ANGLE)angle_expr(v[k],c.element.expression[k],LAB_EXPR_CAP);else length_expr(v[k],c.element.expression[k],LAB_EXPR_CAP);}
    if(points){c.element.point_count=count;memcpy(c.element.points,points,count*sizeof *points);}
    LabResult r=lab_apply(s->draft,&c);if(!r.code)s->made[s->made_count++]=r.id;return r;
}
static LabResult apply_act(LabSketchSession *s,const LabSketchAct *x){
    LabResult r={.code=LAB_OK};const LabProject *p=lab_project(s->draft);
    switch(x->kind){
    case ACT_POLYGON:{LabId pts[LAB_POLYGON_POINTS];for(unsigned k=0;k<x->count&&!r.code;k++){double v[2]={x->p[k].x,x->p[k].y};r=add_element(s,LAB_SKETCH_POINT,v,x->construction,NULL,0);if(!r.code)pts[k]=r.id;}
        if(!r.code)r=add_element(s,LAB_SKETCH_POLYGON,NULL,x->construction,pts,x->count);break;}
    case ACT_LINES:for(unsigned k=0;k+1<x->count&&!r.code;k++){double v[4]={x->p[k].x,x->p[k].y,x->p[k+1].x,x->p[k+1].y};r=add_element(s,LAB_SKETCH_LINE,v,x->construction,NULL,0);}break;
    case ACT_RECT:{double v[4]={x->p[0].x,x->p[0].y,x->p[1].x,x->p[1].y};r=add_element(s,LAB_SKETCH_RECTANGLE,v,x->construction,NULL,0);break;}   /* p[0] its corner (x, y), p[1] its size */
    case ACT_CIRCLE:{double v[3]={x->p[0].x,x->p[0].y,x->r};r=add_element(s,LAB_SKETCH_CIRCLE,v,x->construction,NULL,0);break;}
    case ACT_ARC:{double v[5]={x->p[0].x,x->p[0].y,x->r,x->start,x->sweep};r=add_element(s,LAB_SKETCH_ARC,v,x->construction,NULL,0);break;}
    case ACT_CORNER:{LabCommand c={.kind=LAB_ADD_CONSTRAINT,.constraint={.sketch=s->d_sketch,.type=x->what?LAB_CHAMFER:LAB_FILLET,.a=made_id(s,x->a),.a_point=x->a_point,.b=x->b.made||x->b.id?made_id(s,x->b):0,.b_point=x->b_point}};
        snprintf(c.constraint.expression,LAB_EXPR_CAP,"%s",x->expression);if(!c.constraint.a)return (LabResult){.code=LAB_NOT_FOUND,.message="the corner's element is gone"};r=lab_apply(s->draft,&c);break;}
    case ACT_DIMENSION:{LabId a=made_id(s,x->a),b=x->what==4?made_id(s,x->b):0;const LabSketchElement *e=lab_element(p,a);if(!e||(x->what==4&&!lab_element(p,b)))return (LabResult){.code=LAB_NOT_FOUND,.message="the dimensioned element is gone"};
        if(x->what==1||x->what==2||x->what==3){LabCommand c={.kind=LAB_EDIT_ELEMENT,.id=a,.element=*e};unsigned slot=x->what==1?2:x->what==2?3:2;snprintf(c.element.expression[slot],LAB_EXPR_CAP,"%s",x->expression);c.element.fixed_mask|=1u<<slot;r=lab_apply(s->draft,&c);break;}
        /* a length: the far end becomes free and a distance constraint drives it (the solver moves it along the line: the least change) */
        LabId moved=x->what==4?b:a;const LabSketchElement *m=lab_element(p,moved);LabCommand free_end={.kind=LAB_EDIT_ELEMENT,.id=moved,.element=*m};free_end.element.fixed_mask&=x->what==4?~3u:~12u;
        const LabSketchConstraint *old=NULL;for(size_t i=0;i<lab_constraint_count(p);i++){const LabSketchConstraint *k=lab_constraint_at(p,i);if(k->sketch==s->d_sketch&&k->type==LAB_DISTANCE&&k->a==a&&k->b==b)old=k;}
        r=lab_apply(s->draft,&free_end);if(r.code)break;
        if(old){LabCommand c={.kind=LAB_EDIT_CONSTRAINT,.id=old->id,.constraint=*old};snprintf(c.constraint.expression,LAB_EXPR_CAP,"%s",x->expression);r=lab_apply(s->draft,&c);}
        else{LabCommand c={.kind=LAB_ADD_CONSTRAINT,.constraint={.sketch=s->d_sketch,.type=LAB_DISTANCE,.a=a,.b=b,.a_point=0,.b_point=0}};snprintf(c.constraint.expression,LAB_EXPR_CAP,"%s",x->expression);r=lab_apply(s->draft,&c);}
        break;}
    }
    return r;
}
static void validity(LabApp *a){
    LabSketchSession *s=S(a);free_solution(s);s->note_bad=false;if(!s->draft||!s->d_sketch){s->note[0]=0;return;}
    LabResult r=lab_solve_sketch(lab_project(s->draft),s->d_sketch,&s->solved);s->solved_ok=!r.code||s->solved.diagnostics.state<LAB_SOLVE_CONFLICT;
    size_t profile_elements=0;for(size_t i=0;i<s->solved.count;i++)profile_elements+=!s->solved.elements[i].definition.construction&&s->solved.elements[i].definition.type!=LAB_SKETCH_POINT;
    if(!s->solved_ok){snprintf(s->note,sizeof s->note,"The sketch does not solve: %s",r.message);s->note_bad=true;return;}
    if(!profile_elements){snprintf(s->note,sizeof s->note,"Draw a closed shape: a line back to its start, a rectangle, a circle");return;}
    LabResult pr=lab_profile_extract(&s->solved,&s->profile);s->profile_ok=!pr.code;
    if(pr.code){snprintf(s->note,sizeof s->note,"Not a closed profile yet: %s",pr.message);s->note_bad=true;return;}
    char area[48];double mm2=s->profile.area*1e6;if(mm2>=.01&&mm2<1e9)snprintf(area,sizeof area,"%.5g mm²",mm2);else snprintf(area,sizeof area,"%.4g m²",s->profile.area);
    size_t regions=0;for(size_t i=0;i<s->profile.count;i++)regions+=s->profile.loops[i].depth%2==0;
    snprintf(s->note,sizeof s->note,"✓ Closed profile · %zu region%s · %s",regions,regions==1?"":"s",area);
}
/* The draft from scratch: a fork of the live model, the setup (a new part, a plane for a face, the sketch), then the actions in order. */
static LabResult rebuild(LabApp *a){
    LabSketchSession *s=S(a);lab_editor_destroy(s->draft);s->draft=lab_editor_fork(a->editor);s->made_count=0;s->d_part=s->d_sketch=0;
    if(!s->draft)return (LabResult){.code=LAB_OOM,.message="the sketch could not be prepared (memory)"};
    s->built_on=lab_project_revision(lab_project(a->editor));LabResult r={.code=LAB_OK};LabId plane_feature=s->plane_feature;
    if(s->part)s->d_part=s->part;else{LabCommand c={.kind=LAB_CREATE_PART};snprintf(c.name,sizeof c.name,"%s",s->part_name);r=lab_apply(s->draft,&c);if(r.code)return r;s->d_part=r.id;}
    if(s->new_plane){LabCommand c={.kind=LAB_CREATE_FEATURE,.feature={.part=s->d_part,.type=LAB_FEATURE_PLANE,.version=1,.plane=s->plane}};snprintf(c.feature.name,sizeof c.feature.name,"%s",s->plane_name);snprintf(c.feature.expression[0],LAB_EXPR_CAP,"%s",s->offset);
        r=lab_apply(s->draft,&c);if(r.code)return r;plane_feature=r.id;}
    if(s->sketch)s->d_sketch=s->sketch;
    else{LabCommand c={.kind=LAB_CREATE_FEATURE,.feature={.part=s->d_part,.type=LAB_FEATURE_SKETCH,.version=1,.plane=s->plane,.reference=plane_feature}};snprintf(c.feature.name,sizeof c.feature.name,"%s",s->sketch_name);r=lab_apply(s->draft,&c);if(r.code)return r;s->d_sketch=r.id;}
    for(unsigned i=0;i<s->acts;i++){r=apply_act(s,&s->act[i]);if(r.code){s->acts=i;s->redo=0;validity(a);return r;}}   /* an element the model no longer has: the actions stop there */
    validity(a);return (LabResult){.code=LAB_OK};
}
/* A finished action: one step of the session's undo; refused (and taken back) when it would break what was valid. */
static LabResult push_act(LabApp *a,const LabSketchAct *x){
    LabSketchSession *s=S(a);if(s->acts>=LAB_SKETCH_ACTS)return (LabResult){.code=LAB_CONFLICT,.message="This sketch session is full: press Done, then edit the sketch again"};
    bool element=x->kind<=ACT_ARC;unsigned adds=x->kind==ACT_POLYGON?x->count+1:x->kind==ACT_LINES?x->count-1:element?1:0;
    if(element&&element_count(s)+adds>MAX_ELEMENTS)return (LabResult){.code=LAB_CONFLICT,.message="A sketch holds at most 128 elements: this one is full"};
    if(lab_project_revision(lab_project(a->editor))!=s->built_on){LabResult rb=rebuild(a);if(rb.code)return rb;}
    bool was_ok=s->profile_ok,solved=s->solved_ok;
    LabResult r=apply_act(s,x);if(r.code){(void)rebuild(a);return r;}
    s->act[s->acts++]=*x;s->redo=0;validity(a);
    if((x->kind==ACT_CORNER&&was_ok&&!s->profile_ok)||(x->kind==ACT_DIMENSION&&solved&&!s->solved_ok)){   /* the corner or the dimension broke it: not kept, the reason is said where it was asked */
        LabResult bad={.code=LAB_EVALUATION};const char *why=strchr(s->note,':');snprintf(bad.message,sizeof bad.message,"%s",why?why+2:s->note);s->acts--;(void)rebuild(a);return bad;}
    return (LabResult){.code=LAB_OK};
}
static void undo(LabApp *a,bool redo){
    LabSketchSession *s=S(a);if(!redo&&s->clicks){s->clicks--;s->typing=false;return;}
    if(redo?!s->redo:!s->acts){lab_readable_say(a,redo?"Nothing to redo in this sketch":"Nothing to undo in this sketch",false);return;}
    if(redo){s->acts++;s->redo--;}else{s->acts--;s->redo++;}(void)rebuild(a);
}

/* ---------- life ---------- */
static void reset(LabApp *a){LabSketchSession *s=S(a);lab_editor_destroy(s->draft);free_solution(s);free(s->act);LabCamera before=s->before;*s=(LabSketchSession){0};s->before=before;}
static void end(LabApp *a,bool camera_back){
    LabSketchSession *s=S(a);struct LabReadableUi *r=R(a);LabCamera before=s->before;reset(a);lab_ui_overlay_close(&a->ui,lab_id("sketch-pop"));if(a->ui.focus&&(a->ui.focus<7400||a->ui.focus>7402))lab_ui_clear_focus(&a->ui);   /* a field of the prompt or the popover; never the text */
    if(!camera_back)return;
    /* back to the view the person had, framing what is there now (a first part: the iso view of the mockup) */
    (void)lab_cad_update(a->cad,lab_project(a->editor));   /* what Done or the prompt just made is measured and framed now, not at the next frame */
    LabCamera keep=a->camera;size_t parts=0;for(size_t i=0;i<lab_entity_count(lab_project(a->editor));i++){LabMeasurements m;if(!lab_cad_measure(a->cad,lab_entity_at(lab_project(a->editor),i)->id,&m).code&&m.bodies)parts++;}
    a->camera=before;if(!parts||!r->framed_parts){lab_app_standard_view(a,6);}lab_app_frame_selection(a,true);LabCamera to=a->camera;a->camera=keep;
    s->from=keep;s->to=to;s->ease_at=lab_monotonic_seconds();s->easing=true;a->camera.orthographic=to.orthographic;a->camera.free_ortho=to.free_ortho;
    r->framed_parts=parts;   /* the first part is framed here, not a second time by the scene */
}
void lab_readable_sketch_destroy(LabApp *a){if(a->readable){reset(a);a->readable->sketch.stage=SKETCH_OFF;}}
void lab_readable_sketch_begin(LabApp *a,LabId sketch){
    struct LabReadableUi *r=R(a);if(!r)return;LabSketchSession *s=S(a);if(s->stage!=SKETCH_OFF)end(a,false);
    lab_readable_apply_now(a);if(r->failed){lab_readable_say(a,"The text has a problem: fix it first, then draw",true);return;}
    const LabProject *p=lab_project(a->editor);*s=(LabSketchSession){0};s->before=a->camera;s->act=calloc(LAB_SKETCH_ACTS,sizeof *s->act);if(!s->act){lab_readable_say(a,"The sketch could not be started (memory)",true);return;}
    r->picking=false;lab_ui_overlay_close(&a->ui,lab_id("scene-object"));lab_ui_clear_focus(&a->ui);r->show_result=false;
    s->hover_plane=s->hover_chip=-1;
    if(!sketch){s->stage=SKETCH_PLANE;const LabEntity *sel=lab_entity(p,a->selected);s->target=0;if(sel&&sel->type==LAB_PART)for(unsigned k=1;part_at(p,k);k++)if(part_at(p,k)->id==sel->id)s->target=k;
        bool bodies=false;for(size_t i=0;i<lab_entity_count(p);i++){LabMeasurements m;if(!lab_cad_measure(a->cad,lab_entity_at(p,i)->id,&m).code&&m.bodies)bodies=true;}
        if(!bodies){LabCamera c=a->camera;c.yaw=-LAB_PI/3;c.pitch=.62;c.target=lab_vec(0,0,0);c.distance=.075/tan(.45);c.orthographic=true;c.free_ortho=true;ease_to(a,c);}   /* an empty model: the three planes, framed */
        return;}
    const LabFeature *f=lab_feature(p,sketch);if(!f||f->type!=LAB_FEATURE_SKETCH){free(s->act);s->act=NULL;lab_readable_say(a,"That is not a sketch",true);return;}
    s->editing=true;s->sketch=sketch;s->part=f->part;s->plane=f->plane;s->plane_feature=f->reference;
    LabResult rb=rebuild(a);if(rb.code){lab_readable_say(a,rb.message,true);reset(a);return;}
    s->stage=SKETCH_DRAW;s->tool=TOOL_LINE;frame_plane(a,s->solved.plane,s->solved.offset,s->part);
    LabVec2 lo={0,0},hi={.08,.05};if(s->profile_ok){lo=s->profile.minimum;hi=s->profile.maximum;}look_at_plane(a,lo,hi);
}
/* The plane chosen: the draft is built, the camera turns to it. `lo`..`hi`: what to frame on the plane. */
static LabResult start_drawing(LabApp *a,LabVec2 lo,LabVec2 hi){
    LabSketchSession *s=S(a);const LabProject *p=lab_project(a->editor);
    if(!s->part)unique(p,"Part",true,s->part_name,sizeof s->part_name);
    unique(p,"Sketch",false,s->sketch_name,sizeof s->sketch_name);
    LabResult r=rebuild(a);if(r.code){lab_readable_say(a,r.message,true);return r;}
    s->stage=SKETCH_DRAW;s->tool=TOOL_LINE;frame_plane(a,s->solved.plane,s->solved.offset,s->part);look_at_plane(a,lo,hi);
    return r;
}
LabResult lab_readable_sketch_plane(LabApp *a,LabPlane plane){
    LabSketchSession *s=S(a);if(s->stage!=SKETCH_PLANE)return (LabResult){.code=LAB_CONFLICT,.message="not choosing a plane"};
    const LabEntity *e=s->target?part_at(lab_project(a->editor),s->target):NULL;s->part=e?e->id:0;s->plane=plane;s->plane_feature=0;s->new_plane=false;s->under=0;s->outward=1;
    return start_drawing(a,(LabVec2){-.01,-.01},(LabVec2){.09,.06});
}
static LabResult use_plane_feature(LabApp *a,LabId id){
    LabSketchSession *s=S(a);const LabFeature *f=lab_feature(lab_project(a->editor),id);if(!f||f->type!=LAB_FEATURE_PLANE)return (LabResult){.code=LAB_NOT_FOUND,.message="no such plane"};
    s->part=f->part;s->plane=f->plane;s->plane_feature=id;s->new_plane=false;s->under=0;s->outward=1;return start_drawing(a,(LabVec2){-.01,-.01},(LabVec2){.09,.06});
}
/* A face of a part, flat and parallel to XY, XZ or YZ in the part's frame: its plane, its offset, its extent on the plane, the outward side, and the solid it belongs to. */
typedef struct { LabPlane plane;double offset,outward;LabVec2 lo,hi;LabId solid;bool ok;char why[160]; } FacePlane;
static FacePlane face_plane(LabApp *a,const LabReference *ref){
    FacePlane f={.lo={INFINITY,INFINITY},.hi={-INFINITY,-INFINITY}};LabVec3 nsum={0};double w=NAN;bool same=true;size_t tris=0;
    for(size_t i=0;i<lab_cad_cache_count(a->cad);i++){const LabEvaluatedFeature *e=lab_cad_cache_at(a->cad,i);if(e->part!=ref->part||!e->terminal||!e->body_count||e->status.code)continue;
        const LabCadMesh *mesh;if(lab_cad_mesh(a->cad,e->id,a->quality,&mesh).code)continue;bool mine=false;
        for(size_t j=0;j<mesh->count;j++){const LabTriangle *t=mesh->triangles+j;const LabReference *q=&t->reference;
            if(q->generator!=ref->generator||q->role!=ref->role||(ref->role==LAB_SURFACE_SIDE&&(q->element!=ref->element||q->side!=ref->side)))continue;
            LabVec3 n=lab_cross(lab_sub(t->b,t->a),lab_sub(t->c,t->a));double l=sqrt(lab_dot(n,n));if(!(l>0))continue;n=lab_mul(n,1/l);nsum=lab_add(nsum,n);mine=true;tris++;
            unsigned axis=fabs(n.x)>.999999?0:fabs(n.y)>.999999?1:fabs(n.z)>.999999?2:3;if(axis==3){same=false;continue;}
            for(unsigned k=0;k<3;k++){const LabVec3 *v=k==0?&t->a:k==1?&t->b:&t->c;double c=axis==0?v->x:axis==1?v->y:v->z;if(isnan(w))w=c;else if(fabs(c-w)>1e-9)same=false;}}
        if(mine&&!f.solid)f.solid=e->id;}
    if(!tris||!f.solid){snprintf(f.why,sizeof f.why,"No face there");return f;}
    double l=sqrt(lab_dot(nsum,nsum));LabVec3 n=l>0?lab_mul(nsum,1/l):lab_vec(0,0,0);
    if(!same||!(fabs(n.x)>.999999||fabs(n.y)>.999999||fabs(n.z)>.999999)){snprintf(f.why,sizeof f.why,"Only flat faces parallel to XY, XZ or YZ can hold a sketch");return f;}
    /* the plane bases: XY (x, y, +z), XZ (x, z, -y), YZ (y, z, +x) */
    if(fabs(n.z)>.5){f.plane=LAB_XY;f.offset=w;f.outward=n.z>0?1:-1;}else if(fabs(n.y)>.5){f.plane=LAB_XZ;f.offset=-w;f.outward=n.y<0?1:-1;}else{f.plane=LAB_YZ;f.offset=w;f.outward=n.x>0?1:-1;}
    for(size_t i=0;i<lab_cad_cache_count(a->cad);i++){const LabEvaluatedFeature *e=lab_cad_cache_at(a->cad,i);if(e->id!=f.solid)continue;const LabCadMesh *mesh;if(lab_cad_mesh(a->cad,e->id,a->quality,&mesh).code)continue;
        for(size_t j=0;j<mesh->count;j++){const LabTriangle *t=mesh->triangles+j;const LabReference *q=&t->reference;if(q->generator!=ref->generator||q->role!=ref->role||(ref->role==LAB_SURFACE_SIDE&&(q->element!=ref->element||q->side!=ref->side)))continue;
            for(unsigned k=0;k<3;k++){const LabVec3 *v=k==0?&t->a:k==1?&t->b:&t->c;LabVec2 q2=f.plane==LAB_XY?(LabVec2){v->x,v->y}:f.plane==LAB_XZ?(LabVec2){v->x,v->z}:(LabVec2){v->y,v->z};
                f.lo.x=fmin(f.lo.x,q2.x);f.lo.y=fmin(f.lo.y,q2.y);f.hi.x=fmax(f.hi.x,q2.x);f.hi.y=fmax(f.hi.y,q2.y);}}}
    f.ok=true;return f;
}
LabResult lab_readable_sketch_on_face(LabApp *a,float x,float y){
    LabSketchSession *s=S(a);if(s->stage!=SKETCH_PLANE)return (LabResult){.code=LAB_CONFLICT,.message="not choosing a plane"};
    LabReference ref;if(!lab_readable_pick_face(a,x,y,&ref)){LabResult r={.code=LAB_NOT_FOUND};snprintf(r.message,sizeof r.message,"No face there: pick XY, XZ or YZ above, or click a flat face");lab_readable_say(a,r.message,false);return r;}
    FacePlane f=face_plane(a,&ref);if(!f.ok){LabResult r={.code=LAB_INVALID};snprintf(r.message,sizeof r.message,"%s",f.why);lab_readable_warn(a,r.message);return r;}
    const LabProject *p=lab_project(a->editor);const LabFeature *solid=lab_feature(p,f.solid);
    s->part=ref.part;s->plane=f.plane;s->plane_feature=0;s->new_plane=true;s->under=f.solid;s->outward=f.outward;length_expr(f.offset,s->offset,sizeof s->offset);
    /* what to snap to on the face: its outline when it is a cap of the solid (the solid's profile, in the same plane), its box otherwise; its centre */
    s->face_anchors=0;const LabEvaluatedFeature *ev=lab_cad_feature(a->cad,f.solid);
    #define FA(px_,py_) do{if(s->face_anchors<96)s->face_anchor[s->face_anchors++]=(LabVec2){lab_sketch_tidy(px_),lab_sketch_tidy(py_)};}while(0)
    if(ev&&ref.role!=LAB_SURFACE_SIDE&&ev->profile.count&&ev->profile.plane==f.plane){const LabProfile *pr=&ev->profile;
        for(size_t i=0;i<pr->count;i++)for(size_t j=0;j<pr->loops[i].count;j++){const LabCurve *cv=&pr->loops[i].curves[j];FA(cv->a.x,cv->a.y);if(cv->arc)FA(cv->center.x,cv->center.y);else FA((cv->a.x+cv->b.x)*.5,(cv->a.y+cv->b.y)*.5);}}
    else{FA(f.lo.x,f.lo.y);FA(f.hi.x,f.lo.y);FA(f.hi.x,f.hi.y);FA(f.lo.x,f.hi.y);FA((f.lo.x+f.hi.x)*.5,f.lo.y);FA((f.lo.x+f.hi.x)*.5,f.hi.y);FA(f.lo.x,(f.lo.y+f.hi.y)*.5);FA(f.hi.x,(f.lo.y+f.hi.y)*.5);}
    FA((f.lo.x+f.hi.x)*.5,(f.lo.y+f.hi.y)*.5);
    #undef FA
    static const char *const side[3][2]={{"bottom","top"},{"back","front"},{"left","right"}};char stem[96];snprintf(stem,sizeof stem,"%s of %.60s",side[f.plane][f.outward>0],solid?solid->name:"the part");
    unique(p,stem,false,s->plane_name,sizeof s->plane_name);
    double m=.15*fmax(f.hi.x-f.lo.x,f.hi.y-f.lo.y);return start_drawing(a,(LabVec2){f.lo.x-m,f.lo.y-m},(LabVec2){f.hi.x+m,f.hi.y+m});
}

static int plane_under(LabApp *a,float px,float py);
static bool model_empty(LabApp *a);
/* ---------- every frame ---------- */
void lab_readable_sketch_tick(LabApp *a){
    LabSketchSession *s=S(a);if(!R(a))return;double now=lab_monotonic_seconds();
    if(s->easing){double t=(now-s->ease_at)/EASE;if(t>=1){a->camera=s->to;s->easing=false;}else{double k=t*t*(3-2*t);LabCamera c=s->to;
        c.yaw=s->from.yaw+remainder(s->to.yaw-s->from.yaw,2*LAB_PI)*k;c.pitch=s->from.pitch+(s->to.pitch-s->from.pitch)*k;c.target=lab_add(s->from.target,lab_mul(lab_sub(s->to.target,s->from.target),k));
        c.distance=s->from.distance*pow(s->to.distance/fmax(1e-9,s->from.distance),k);a->camera=c;}}
    if(s->stage==SKETCH_DRAW&&s->draft&&lab_project_revision(lab_project(a->editor))!=s->built_on&&!lab_in_transaction(a->editor)){   /* the model moved (an agent, the text): the sketch goes on, on the newest model */
        LabResult r=rebuild(a);if(r.code)lab_readable_warn(a,r.message);}
    if(s->stage!=SKETCH_OFF&&!lab_readable_active(a))end(a,false);
}
bool lab_readable_sketch_note(LabApp *a,char *out,size_t cap,bool *bad){
    LabSketchSession *s=S(a);*bad=false;out[0]=0;if(s->stage!=SKETCH_DRAW)return false;
    if(s->typed_error[0]&&s->typing){snprintf(out,cap,"%s",s->typed_error);*bad=true;return true;}
    snprintf(out,cap,"%s",s->note);*bad=s->note_bad;return out[0]!=0;
}

/* ---------- what the pointer is on ---------- */
static size_t anchors(LabApp *a,LabSketchAnchor *out,size_t cap){
    LabSketchSession *s=S(a);size_t n=s->solved_ok||s->solved.count?lab_sketch_anchors(&s->solved,out,cap):0;
    for(unsigned k=0;k<s->clicks&&n<cap;k++)out[n++]=(LabSketchAnchor){s->click[k],LAB_SK_END};   /* the points already clicked */
    if(n<cap)out[n++]=(LabSketchAnchor){{0,0},LAB_SK_END};   /* the origin of the plane */
    for(unsigned k=0;k<s->face_anchors&&n<cap;k++)out[n++]=(LabSketchAnchor){s->face_anchor[k],k+1==s->face_anchors?LAB_SK_CENTER:LAB_SK_END};   /* the face drawn on: its outline, its centre */
    return n;
}
static LabSketchGrid grid_of(LabApp *a){double span=pixel(a)*a->viewport.w;return lab_sketch_grid(span,a->viewport.w/36);}
static LabSketchSnap snap_at(LabApp *a,float x,float y,bool *ok){
    LabVec2 q;*ok=on_plane(a,x,y,&q);LabSketchSnap none={.point=q};if(!*ok)return none;LabSketchAnchor list[512];size_t n=anchors(a,list,512);
    return lab_sketch_snap(q,list,n,SNAP_PX*pixel(a),grid_of(a),true);
}
/* A corner a fillet or a chamfer can take: a rectangle's corner, a polygon's vertex, two lines that meet. */
typedef struct { bool ok;LabSketchAct act;LabVec2 at,e0,e1; } Target;
static bool line_end(const LabSolvedElement *e,unsigned end,LabVec2 *p){if(e->definition.type!=LAB_SKETCH_LINE)return false;*p=(LabVec2){e->value[2*end],e->value[2*end+1]};return true;}
static Target corner_at(LabApp *a,LabVec2 q,double radius){
    LabSketchSession *s=S(a);const LabSolvedSketch *k=&s->solved;Target best={0};double bd=radius;
    for(size_t i=0;i<k->count;i++){const LabSolvedElement *e=&k->elements[i];if(e->definition.construction)continue;const double *v=e->value;
        if(e->definition.type==LAB_SKETCH_RECTANGLE){LabVec2 c[4]={{v[0],v[1]},{v[0]+v[2],v[1]},{v[0]+v[2],v[1]+v[3]},{v[0],v[1]+v[3]}};
            for(unsigned j=0;j<4;j++){double d=hypot(q.x-c[j].x,q.y-c[j].y);if(d<bd){bd=d;best=(Target){true,{.kind=ACT_CORNER,.a=ref_of(s,e->definition.id),.a_point=j},c[j],c[(j+3)%4],c[(j+1)%4]};}}}
        if(e->definition.type==LAB_SKETCH_POLYGON){const LabSketchElement *d=&e->definition;
            for(unsigned j=0;j<d->point_count;j++){const LabSolvedElement *pt=lab_solved_element(k,d->points[j]),*pv=lab_solved_element(k,d->points[(j+d->point_count-1)%d->point_count]),*pn=lab_solved_element(k,d->points[(j+1)%d->point_count]);if(!pt||!pv||!pn)continue;
                LabVec2 c={pt->value[0],pt->value[1]};double dd=hypot(q.x-c.x,q.y-c.y);if(dd<bd){bd=dd;best=(Target){true,{.kind=ACT_CORNER,.a=ref_of(s,pt->definition.id)},c,{pv->value[0],pv->value[1]},{pn->value[0],pn->value[1]}};}}}
        if(e->definition.type==LAB_SKETCH_LINE)for(unsigned end=0;end<2;end++){LabVec2 p;line_end(e,end,&p);double d=hypot(q.x-p.x,q.y-p.y);if(d>=bd)continue;
            for(size_t j=0;j<k->count;j++){const LabSolvedElement *f=&k->elements[j];if(j==i||f->definition.construction)continue;for(unsigned fe=0;fe<2;fe++){LabVec2 o;if(!line_end(f,fe,&o)||hypot(o.x-p.x,o.y-p.y)>LAB_LINEAR_TOL*10)continue;
                LabVec2 e0,e1;line_end(e,1-end,&e0);line_end(f,1-fe,&e1);bd=d;best=(Target){true,{.kind=ACT_CORNER,.a=ref_of(s,e->definition.id),.a_point=end,.b=ref_of(s,f->definition.id),.b_point=fe},p,e0,e1};}}}
    }
    return best;
}
/* An edge a dimension can take: a line, a side of a rectangle (its width or height), a side of a polygon, a circle or an arc (its radius). */
static Target edge_at(LabApp *a,LabVec2 q,double radius){
    LabSketchSession *s=S(a);const LabSolvedSketch *k=&s->solved;Target best={0};double bd=radius;
    for(size_t i=0;i<k->count;i++){const LabSolvedElement *e=&k->elements[i];const double *v=e->value;LabSketchRef me=ref_of(s,e->definition.id);
        switch(e->definition.type){
        case LAB_SKETCH_LINE:{LabVec2 p0={v[0],v[1]},p1={v[2],v[3]};double d=lab_sketch_segment_distance(q,p0,p1);if(d<bd){bd=d;best=(Target){true,{.kind=ACT_DIMENSION,.a=me,.what=0},q,p0,p1};}break;}
        case LAB_SKETCH_RECTANGLE:{LabVec2 c[4]={{v[0],v[1]},{v[0]+v[2],v[1]},{v[0]+v[2],v[1]+v[3]},{v[0],v[1]+v[3]}};
            for(unsigned j=0;j<4;j++){double d=lab_sketch_segment_distance(q,c[j],c[(j+1)%4]);if(d<bd){bd=d;best=(Target){true,{.kind=ACT_DIMENSION,.a=me,.what=j%2?2:1},q,c[j],c[(j+1)%4]};}}break;}
        case LAB_SKETCH_POLYGON:{const LabSketchElement *d=&e->definition;for(unsigned j=0;j<d->point_count;j++){const LabSolvedElement *pa=lab_solved_element(k,d->points[j]),*pb=lab_solved_element(k,d->points[(j+1)%d->point_count]);if(!pa||!pb)continue;
            LabVec2 p0={pa->value[0],pa->value[1]},p1={pb->value[0],pb->value[1]};double dd=lab_sketch_segment_distance(q,p0,p1);if(dd<bd){bd=dd;best=(Target){true,{.kind=ACT_DIMENSION,.a=ref_of(s,pa->definition.id),.b=ref_of(s,pb->definition.id),.what=4},q,p0,p1};}}break;}
        case LAB_SKETCH_CIRCLE:case LAB_SKETCH_ARC:{double d=fabs(hypot(q.x-v[0],q.y-v[1])-v[2]);
            if(e->definition.type==LAB_SKETCH_ARC){double t=fmod(atan2(q.y-v[1],q.x-v[0])-v[3]+4*LAB_PI,2*LAB_PI);if(t>v[4])break;}
            if(d<bd){bd=d;best=(Target){true,{.kind=ACT_DIMENSION,.a=me,.what=3},q,{v[0],v[1]},{v[0]+v[2],v[1]}};}break;}
        default:break;}
    }
    return best;
}
/* The value a corner or a dimension starts from: a round fifth of the shorter line at a corner, the present length or radius of an edge. */
static void target_value(LabApp *a,const Target *t,char *out,size_t cap){
    LabSketchSession *s=S(a);double l0=hypot(t->e0.x-t->at.x,t->e0.y-t->at.y),l1=hypot(t->e1.x-t->at.x,t->e1.y-t->at.y);
    if(t->act.kind==ACT_CORNER){length_expr(nice_size(fmin(l0,l1)/5),out,cap);return;}
    const LabProject *p=lab_project(s->draft);LabId a0=made_id(s,t->act.a);const LabSketchElement *e=lab_element(p,a0);
    if(e&&(t->act.what==1||t->act.what==2||t->act.what==3)){snprintf(out,cap,"%s",e->expression[t->act.what==2?3:2]);return;}
    for(size_t i=0;i<lab_constraint_count(p);i++){const LabSketchConstraint *k=lab_constraint_at(p,i);if(k->sketch==s->d_sketch&&k->type==LAB_DISTANCE&&k->a==a0&&k->b==(t->act.what==4?made_id(s,t->act.b):0)){snprintf(out,cap,"%s",k->expression);return;}}
    length_expr(hypot(t->e1.x-t->e0.x,t->e1.y-t->e0.y),out,cap);
}

/* ---------- drawing: the clicks become actions ---------- */
static LabResult finish_polyline(LabApp *a,bool closed_click){
    LabSketchSession *s=S(a);LabVec2 pts[LAB_POLYGON_POINTS+1];size_t n=0;LabPolylineKind k=lab_sketch_polyline(s->click,s->clicks,LAB_LINEAR_TOL,pts,&n);(void)closed_click;
    LabSketchAct x={.construction=s->construction};LabResult r={.code=LAB_OK};
    if(k==LAB_POLY_POLYGON){x.kind=ACT_POLYGON;x.count=(unsigned)n;memcpy(x.p,pts,n*sizeof *pts);r=push_act(a,&x);}
    else if(k==LAB_POLY_LINES){x.kind=ACT_LINES;x.count=(unsigned)n;memcpy(x.p,pts,n*sizeof *pts);r=push_act(a,&x);}
    else if(k==LAB_POLY_TOO_MANY)r=(LabResult){.code=LAB_CONFLICT,.message="A polygon has at most 32 points"};
    s->clicks=0;s->typing=false;if(r.code&&r.message[0])lab_readable_warn(a,r.message);return r;
}
static void place(LabApp *a,LabVec2 q){
    LabSketchSession *s=S(a);LabResult r={.code=LAB_OK};LabSketchAct x={.construction=s->construction};q.x=lab_sketch_tidy(q.x);q.y=lab_sketch_tidy(q.y);
    switch(s->tool){
    case TOOL_LINE:
        if(s->clicks>=3&&hypot(q.x-s->click[0].x,q.y-s->click[0].y)<=LAB_LINEAR_TOL){s->click[s->clicks++]=q;(void)finish_polyline(a,true);return;}   /* back on the first point: closed */
        if(s->clicks&&hypot(q.x-s->click[s->clicks-1].x,q.y-s->click[s->clicks-1].y)<=LAB_LINEAR_TOL){(void)finish_polyline(a,false);return;}         /* the last point again: an open line ends there */
        if(s->clicks>=LAB_POLYGON_POINTS){lab_readable_warn(a,"A polygon has at most 32 points: click the first point to close it, or Enter for open lines");return;}
        s->click[s->clicks++]=q;return;
    case TOOL_RECT:if(!s->clicks){s->click[s->clicks++]=q;return;}
        if(fabs(q.x-s->click[0].x)<LAB_MIN_GEOMETRY||fabs(q.y-s->click[0].y)<LAB_MIN_GEOMETRY){lab_readable_say(a,"A rectangle needs a width and a height: click the opposite corner",false);return;}
        x.kind=ACT_RECT;x.p[0]=(LabVec2){fmin(s->click[0].x,q.x),fmin(s->click[0].y,q.y)};x.p[1]=(LabVec2){lab_sketch_tidy(fabs(q.x-s->click[0].x)),lab_sketch_tidy(fabs(q.y-s->click[0].y))};x.count=2;r=push_act(a,&x);break;
    case TOOL_CIRCLE:if(!s->clicks){s->click[s->clicks++]=q;return;}
        x.kind=ACT_CIRCLE;x.p[0]=s->click[0];x.r=lab_sketch_tidy(hypot(q.x-s->click[0].x,q.y-s->click[0].y));if(x.r<LAB_MIN_GEOMETRY)return;r=push_act(a,&x);break;
    case TOOL_ARC:if(s->clicks<2){s->click[s->clicks++]=q;return;}
        {LabVec2 c;if(!lab_sketch_arc3(s->click[0],s->click[1],q,&c,&x.r,&x.start,&x.sweep)){lab_readable_say(a,"The three points of an arc are on one line: click a point off it",false);return;}x.kind=ACT_ARC;x.p[0]=(LabVec2){lab_sketch_tidy(c.x),lab_sketch_tidy(c.y)};x.r=lab_sketch_tidy(x.r);r=push_act(a,&x);}break;
    default:return;
    }
    s->clicks=0;s->typing=false;if(r.code&&r.message[0])lab_readable_warn(a,r.message);
}
static void open_popover(LabApp *a,const Target *t,float x,float y){
    LabSketchSession *s=S(a);s->pending=t->act;if(s->pending.kind==ACT_CORNER)s->pending.what=s->tool==TOOL_CHAMFER;target_value(a,t,s->pending.expression,sizeof s->pending.expression);
    s->popping=true;s->pop_focus=true;s->pop_error[0]=0;R(a)->popover_anchor=(LabRect){x-2,y-2,4,4};lab_ui_overlay_open(&a->ui,lab_id("sketch-pop"),LAB_LAYER_POPOVER,false);
}
void lab_readable_sketch_open_popover(LabApp *a,float x,float y){
    LabSketchSession *s=S(a);LabVec2 q;if(!on_plane(a,x,y,&q))return;double radius=12*pixel(a);
    Target t=s->tool==TOOL_DIMENSION?edge_at(a,q,radius):corner_at(a,q,radius);
    if(!t.ok){lab_readable_say(a,s->tool==TOOL_DIMENSION?"Click a line, a side or a circle to give it a size":"Click a corner: where two lines meet, a corner of a rectangle or of a polygon",false);return;}
    float sx=x,sy=y;if(s->tool!=TOOL_DIMENSION)screen(a,t.at,&sx,&sy);open_popover(a,&t,sx,sy);
}
void lab_readable_sketch_click(LabApp *a,float x,float y){
    LabSketchSession *s=S(a);
    if(s->stage==SKETCH_PLANE){LabReference ref;int pl=model_empty(a)?plane_under(a,x,y):-1;if(pl>=0&&!lab_readable_pick_face(a,x,y,&ref)){(void)lab_readable_sketch_plane(a,(LabPlane)pl);return;}(void)lab_readable_sketch_on_face(a,x,y);return;}
    if(s->stage!=SKETCH_DRAW)return;
    if(s->tool==TOOL_FILLET||s->tool==TOOL_CHAMFER||s->tool==TOOL_DIMENSION){lab_readable_sketch_open_popover(a,x,y);return;}
    bool ok;LabSketchSnap snap=snap_at(a,x,y,&ok);if(!ok)return;s->typing=false;place(a,snap.point);
}
LabResult lab_readable_sketch_apply_popover(LabApp *a,const char *value){
    LabSketchSession *s=S(a);if(!s->popping)return (LabResult){.code=LAB_CONFLICT,.message="no popover"};
    const LabProject *p=lab_project(s->draft);LabExpressionResult e=lab_project_expression(p,s->d_part,value,LAB_LENGTH);
    if(!e.ok){snprintf(s->pop_error,sizeof s->pop_error,"%s: write a length (8 mm) or an expression of the part's parameters",e.message);return (LabResult){.code=LAB_INVALID};}
    if(!(e.quantity.value>0)){snprintf(s->pop_error,sizeof s->pop_error,"The size must be more than zero");return (LabResult){.code=LAB_INVALID};}
    LabSketchAct x=s->pending;snprintf(x.expression,sizeof x.expression,"%s",value);s->pop_error[0]=0;
    LabResult r=push_act(a,&x);if(r.code){if(!s->pop_error[0])snprintf(s->pop_error,sizeof s->pop_error,"%s",r.message[0]?r.message:"Not possible here");return r;}
    s->popping=false;lab_ui_overlay_close(&a->ui,lab_id("sketch-pop"));return r;
}

/* ---------- typed values ---------- */
static unsigned fields_of(LabSketchTool t){return t==TOOL_LINE||t==TOOL_RECT?2:t==TOOL_CIRCLE?1:0;}
static const char *field_name(LabSketchTool t,unsigned f){return t==TOOL_LINE?(f?"angle":"length"):t==TOOL_RECT?(f?"height":"width"):"radius";}
static bool typed_value(LabApp *a,unsigned f,double *v){
    LabSketchSession *s=S(a);const char *t=s->typed[f];while(*t==' ')t++;if(!*t)return false;bool angle=s->tool==TOOL_LINE&&f==1;
    char text[80];snprintf(text,sizeof text,"%s",t);bool bare=true;for(const char *c=text;*c;c++)if(isalpha((unsigned char)*c))bare=false;
    if(bare){size_t n=strlen(text);snprintf(text+n,sizeof text-n," %s",angle?"deg":"mm");}   /* a bare number is in mm (deg for an angle), as the field says */
    LabExpressionResult e=lab_project_expression(lab_project(s->draft),s->d_part,text,angle?LAB_ANGLE:LAB_LENGTH);
    if(!e.ok){snprintf(s->typed_error,sizeof s->typed_error,"%s %s: %s",field_name(s->tool,f),t,e.message);return false;}*v=e.quantity.value;return true;
}
static void commit_typed(LabApp *a){
    LabSketchSession *s=S(a);bool ok;LabSketchSnap snap=snap_at(a,a->ui.mouse_x,a->ui.mouse_y,&ok);LabVec2 cur=snap.point,o=s->click[s->clicks?s->clicks-1:0];double v0=0,v1=0;s->typed_error[0]=0;
    bool has0=typed_value(a,0,&v0),has1=fields_of(s->tool)>1&&typed_value(a,1,&v1);if(s->typed_error[0])return;
    if(s->tool==TOOL_LINE){double dx=cur.x-o.x,dy=cur.y-o.y,len=hypot(dx,dy),ang=len>0?atan2(dy,dx):0;if(has1)ang=v1;if(has0)len=v0;if(!(len>0)){snprintf(s->typed_error,sizeof s->typed_error,"length: more than zero");return;}
        LabVec2 q={o.x+len*cos(ang),o.y+len*sin(ang)};if(fabs(q.x)<1e-15)q.x=0;if(fabs(q.y)<1e-15)q.y=0;s->typing=false;memset(s->typed,0,sizeof s->typed);place(a,q);return;}
    s->typing=false;memset(s->typed,0,sizeof s->typed);LabSketchAct x={.construction=s->construction};LabResult r={.code=LAB_OK};
    if(s->tool==TOOL_RECT){double w=has0?v0:fabs(cur.x-o.x),h=has1?v1:fabs(cur.y-o.y);if(!(w>=LAB_MIN_GEOMETRY)||!(h>=LAB_MIN_GEOMETRY)){snprintf(s->typed_error,sizeof s->typed_error,"width and height: more than zero");s->typing=true;return;}
        x.kind=ACT_RECT;x.count=2;x.p[0]=(LabVec2){cur.x<o.x?lab_sketch_tidy(o.x-w):o.x,cur.y<o.y?lab_sketch_tidy(o.y-h):o.y};x.p[1]=(LabVec2){lab_sketch_tidy(w),lab_sketch_tidy(h)};r=push_act(a,&x);}   /* the size typed is the size written */
    else if(s->tool==TOOL_CIRCLE&&has0){x.kind=ACT_CIRCLE;x.p[0]=o;x.r=v0;r=push_act(a,&x);}
    s->clicks=0;if(r.code&&r.message[0])lab_readable_warn(a,r.message);
}
void lab_readable_sketch_type(LabApp *a,const char *text){LabSketchSession *s=S(a);if(!fields_of(s->tool)||!s->clicks)return;if(!s->typing){s->typing=true;s->field=0;memset(s->typed,0,sizeof s->typed);}size_t n=strlen(s->typed[s->field]);snprintf(s->typed[s->field]+n,sizeof s->typed[0]-n,"%s",text);s->typed_error[0]=0;}
void lab_readable_sketch_key(LabApp *a,int key){lab_readable_sketch_event(a,&(LabEvent){.kind=LAB_EVENT_KEY,.key=key});}
void lab_readable_sketch_set_tool(LabApp *a,LabSketchTool t){LabSketchSession *s=S(a);if(s->tool==TOOL_LINE&&s->clicks>=2)(void)finish_polyline(a,false);s->tool=t;s->clicks=0;s->typing=false;lab_ui_overlay_close(&a->ui,lab_id("sketch-pop"));s->popping=false;}
static void cancel_session(LabApp *a,bool confirmed){
    LabSketchSession *s=S(a);double now=lab_monotonic_seconds();
    if(!confirmed&&s->acts&&now-s->escape_at>3){s->escape_at=now;lab_readable_warn(a,"Esc again discards this sketch · Done keeps it");return;}
    lab_readable_say(a,"Sketch discarded: the model is unchanged",false);end(a,true);
}
bool lab_readable_sketch_event(LabApp *a,const LabEvent *e){
    LabSketchSession *s=S(a);if(!R(a)||s->stage==SKETCH_OFF)return false;
    if(a->ui.focus&&e->kind!=LAB_EVENT_MOVE){if(e->kind==LAB_EVENT_KEY&&e->key==LAB_KEY_ESCAPE&&s->popping){s->popping=false;lab_ui_overlay_close(&a->ui,lab_id("sketch-pop"));}return false;}   /* a field of the popover or the prompt has the keyboard */
    if(e->kind==LAB_EVENT_TEXT&&s->stage==SKETCH_DRAW){
        if(fields_of(s->tool)&&s->clicks&&e->character>=32&&e->character<127){char c[2]={(char)e->character,0};lab_readable_sketch_type(a,c);return true;}return false;}
    if(e->kind!=LAB_EVENT_KEY)return false;
    LabAction action=e->action?e->action:lab_shortcut(false,e->key,e->ctrl,false,e->shift);
    if(action==LAB_ACTION_UNDO||action==LAB_ACTION_REDO){if(s->stage==SKETCH_DRAW){undo(a,action==LAB_ACTION_REDO);return true;}if(s->stage==SKETCH_DONE)end(a,true);return false;}   /* after Done the model's undo: the sketch is one step of it */
    if(s->stage==SKETCH_PLANE){if(e->key==LAB_KEY_ESCAPE){end(a,false);return true;}return false;}
    if(s->stage==SKETCH_DONE){if(e->key==LAB_KEY_ESCAPE){end(a,true);return true;}if(e->key==LAB_KEY_ENTER){(void)lab_readable_sketch_make(a,s->done_kind,s->done_value);return true;}return false;}
    switch(e->key){
    case LAB_KEY_ESCAPE:if(s->popping){s->popping=false;lab_ui_overlay_close(&a->ui,lab_id("sketch-pop"));}else if(s->typing){s->typing=false;s->typed_error[0]=0;}
        else if(s->tool==TOOL_LINE&&s->clicks>=2)(void)finish_polyline(a,false);else if(s->clicks)s->clicks=0;else cancel_session(a,false);return true;
    case LAB_KEY_ENTER:if(s->typing)commit_typed(a);else if(s->tool==TOOL_LINE&&s->clicks>=2)(void)finish_polyline(a,false);else if(!s->clicks)(void)lab_readable_sketch_done(a);return true;
    case LAB_KEY_TAB:if(fields_of(s->tool)>1&&s->clicks){if(!s->typing){s->typing=true;memset(s->typed,0,sizeof s->typed);s->field=0;}s->field=(s->field+1)%2;}return true;
    case LAB_KEY_BACKSPACE:if(s->typing){size_t n=strlen(s->typed[s->field]);if(n)s->typed[s->field][n-1]=0;s->typed_error[0]=0;}else if(s->clicks)s->clicks--;return true;
    default:if(!e->ctrl&&e->key>=32&&e->key<127)return true;   /* the one-key shortcuts of the window (views, frame) stay off while drawing */
        return false;
    }
}

/* ---------- Done, and the prompt ---------- */
static bool consumed(const LabProject *p,LabId sketch){for(size_t i=0;i<lab_feature_count(p);i++)if(lab_feature_at(p,i)->input==sketch)return true;return false;}
LabResult lab_readable_sketch_done(LabApp *a){
    LabSketchSession *s=S(a);if(s->stage!=SKETCH_DRAW)return (LabResult){.code=LAB_CONFLICT,.message="not drawing"};
    if(s->tool==TOOL_LINE&&s->clicks>=2)(void)finish_polyline(a,false);s->clicks=0;s->typing=false;
    if(!s->acts&&!s->editing){lab_readable_say(a,"Nothing drawn: no sketch was added",false);end(a,true);return (LabResult){.code=LAB_OK};}
    if(!s->acts){end(a,true);return (LabResult){.code=LAB_OK};}
    if(lab_project_revision(lab_project(a->editor))!=s->built_on){LabResult rb=rebuild(a);if(rb.code){lab_readable_say(a,rb.message,true);return rb;}}
    LabResult r=lab_editor_publish(a->editor,s->draft,s->built_on);if(r.code){lab_readable_say(a,r.message,true);return r;}
    lab_readable_attribute(a,"scene","Drawn in the scene: the sketch, one undo step");
    if(!s->profile_ok||consumed(lab_project(a->editor),s->d_sketch)){end(a,true);return r;}
    s->stage=SKETCH_DONE;s->done_kind=0;s->done_error[0]=0;s->done_focus=true;snprintf(s->done_value,sizeof s->done_value,"10 mm");return r;
}
static double through_depth(LabApp *a){   /* along the plane's normal, from the plane to the far side of the solid under it */
    LabSketchSession *s=S(a);LabMeasurements m;if(!s->under||lab_cad_measure(a->cad,s->part,&m).code||!m.bodies)return 0;LabVec3 lo=m.minimum,hi=m.maximum;
    double w=s->solved.offset,low=s->plane==LAB_XY?lo.z:s->plane==LAB_XZ?-hi.y:lo.x,high=s->plane==LAB_XY?hi.z:s->plane==LAB_XZ?-lo.y:hi.x;
    return s->outward>0?w-low:high-w;
}
static void choose(LabApp *a,unsigned kind){
    LabSketchSession *s=S(a);s->done_kind=kind;s->done_error[0]=0;
    if(kind==0)snprintf(s->done_value,sizeof s->done_value,"10 mm");else if(kind==1)snprintf(s->done_value,sizeof s->done_value,"360 deg");else length_expr(through_depth(a),s->done_value,sizeof s->done_value);
    s->done_focus=true;if(a->ui.focus)lab_ui_clear_focus(&a->ui);
}
/* Extrude, Revolve or Cut through: the commands on a fork, evaluated there first (a refusal is said in the prompt and nothing is published), then one undo step. */
LabResult lab_readable_sketch_make(LabApp *a,unsigned kind,const char *value){
    LabSketchSession *s=S(a);if(s->stage!=SKETCH_DONE)return (LabResult){.code=LAB_CONFLICT,.message="no sketch to make solid"};
    const LabProject *live=lab_project(a->editor);LabExpressionResult q=lab_project_expression(live,s->d_part,value,kind==1?LAB_ANGLE:LAB_LENGTH);
    if(!q.ok){snprintf(s->done_error,sizeof s->done_error,"%s",q.message);return (LabResult){.code=LAB_INVALID};}
    if(kind==2&&!s->under){snprintf(s->done_error,sizeof s->done_error,"Cut through needs a sketch drawn on a face of a solid");return (LabResult){.code=LAB_INVALID};}
    LabEditor *e=lab_editor_fork(a->editor);if(!e)return (LabResult){.code=LAB_OOM,.message="memory"};
    const LabProject *p=lab_project(e);LabCommand c={.kind=LAB_CREATE_FEATURE,.feature={.part=s->d_part,.input=s->d_sketch,.version=1,.type=kind==1?LAB_FEATURE_REVOLVE:LAB_FEATURE_EXTRUDE,.axis=s->plane==LAB_XY?LAB_AXIS_Y:LAB_AXIS_Z}};
    double sign=kind==2?-s->outward:s->outward;bool plain=!isalpha((unsigned char)value[0])&&value[0]!='(';
    if(kind==1||sign>0)snprintf(c.feature.expression[0],LAB_EXPR_CAP,"%s",value);else if(plain&&value[0]=='-')snprintf(c.feature.expression[0],LAB_EXPR_CAP,"%s",value+1);else if(plain)snprintf(c.feature.expression[0],LAB_EXPR_CAP,"-%s",value);else snprintf(c.feature.expression[0],LAB_EXPR_CAP,"-(%s)",value);
    unique(p,kind==1?"Revolve":kind==2?"Hole":"Extrude",false,c.feature.name,sizeof c.feature.name);
    LabResult r=lab_apply(e,&c);LabId made=r.id;
    if(!r.code&&kind==2){const LabFeature *A=lab_feature(lab_project(e),s->under);LabCommand cut={.kind=LAB_CREATE_FEATURE,.feature={.part=s->d_part,.input=s->under,.reference=made,.version=1,.type=LAB_FEATURE_CUT}};
        unique(lab_project(e),"Cut",false,cut.feature.name,sizeof cut.feature.name);(void)A;r=lab_apply(e,&cut);made=r.id;}
    if(!r.code){LabCadCache *cache=lab_cad_cache_create();if(cache){(void)lab_cad_update(cache,lab_project(e));const LabEvaluatedFeature *f=lab_cad_feature(cache,made);if(!f)r=(LabResult){.code=LAB_EVALUATION,.message="it could not be evaluated"};else if(f->status.code)r=f->status;lab_cad_cache_destroy(cache);}}
    if(!r.code)r=lab_editor_publish(a->editor,e,lab_project_revision(live));
    lab_editor_destroy(e);
    if(r.code){snprintf(s->done_error,sizeof s->done_error,"%s",r.message);return r;}
    lab_readable_attribute(a,"scene",kind==2?"Cut through in the scene, one undo step":"Made solid in the scene, one undo step");
    end(a,true);return r;
}

/* ---------- the 3D pass: the face a plane would come from ---------- */
void lab_readable_sketch_render(LabApp *a){
    LabSketchSession *s=S(a);if(s->stage!=SKETCH_PLANE||!lab_contains(a->viewport,a->ui.mouse_x,a->ui.mouse_y))return;
    LabReference ref;if(!lab_readable_pick_face(a,a->ui.mouse_x,a->ui.mouse_y,&ref))return;FacePlane f=face_plane(a,&ref);
    const LabSimpleStyle *k=lab_simple_style();lab_readable_highlight_face(a,&ref,f.ok?lab_simple_mix(k->scene,k->select,.45f):lab_simple_mix(k->scene,k->warn,.25f));
}

/* ---------- the 2D pass ---------- */
static LabColor alpha(LabColor c,float v){c.a*=v;return c;}
static void seg(LabApp *a,LabCanvas *c,LabVec2 p,LabVec2 q,float width,LabColor color,bool dashed){
    float x0,y0,x1,y1;if(!screen(a,p,&x0,&y0)||!screen(a,q,&x1,&y1))return;
    if(!dashed){lab_line_2d(c,x0,y0,x1,y1,width,color);return;}
    float l=hypotf(x1-x0,y1-y0);if(l<1)return;for(float t=0;t<l;t+=9){float e=fminf(l,t+5);lab_line_2d(c,x0+(x1-x0)*t/l,y0+(y1-y0)*t/l,x0+(x1-x0)*e/l,y0+(y1-y0)*e/l,width,color);}
}
static void arc_line(LabApp *a,LabCanvas *c,LabVec2 o,double r,double start,double sweep,float width,LabColor color,bool dashed){
    unsigned n=(unsigned)fmax(12,fabs(sweep)/(2*LAB_PI)*72);LabVec2 prev={o.x+r*cos(start),o.y+r*sin(start)};
    for(unsigned i=1;i<=n;i++){double t=start+sweep*i/n;LabVec2 q={o.x+r*cos(t),o.y+r*sin(t)};if(!dashed||i%2)seg(a,c,prev,q,width,color,false);prev=q;}
}
/* the closed profile, faintly filled (even-odd, row by row) so that what is inside reads at once */
static void fill_profile(LabApp *a,LabCanvas *c,const LabProfile *p,LabColor color){
    enum { CAP=4096 };static float sx[CAP][2],sy[CAP][2];size_t n=0;float top=INFINITY,bottom=-INFINITY;
    for(size_t i=0;i<p->count;i++)for(size_t j=0;j<p->loops[i].count;j++){const LabCurve *cv=&p->loops[i].curves[j];unsigned steps=cv->arc?24:1;
        for(unsigned k=0;k<steps&&n<CAP;k++){LabVec2 u=lab_curve_point(cv,(double)k/steps),w=lab_curve_point(cv,(double)(k+1)/steps);float x0,y0,x1,y1;if(!screen(a,u,&x0,&y0)||!screen(a,w,&x1,&y1))return;
            sx[n][0]=x0;sy[n][0]=y0;sx[n][1]=x1;sy[n][1]=y1;n++;top=fminf(top,fminf(y0,y1));bottom=fmaxf(bottom,fmaxf(y0,y1));}}
    float step=c->scale>1?.5f:1;top=fmaxf(top,c->clip.y);bottom=fminf(bottom,c->clip.y+c->clip.h);
    for(float y=top;y<bottom;y+=step){float yy=y+step*.5f,hit[64];unsigned h=0;
        for(size_t i=0;i<n&&h<64;i++){float y0=sy[i][0],y1=sy[i][1];if((yy<y0)==(yy<y1))continue;hit[h++]=sx[i][0]+(sx[i][1]-sx[i][0])*(yy-y0)/(y1-y0);}
        for(unsigned i=1;i<h;i++)for(unsigned j=i;j>0&&hit[j-1]>hit[j];j--){float t=hit[j];hit[j]=hit[j-1];hit[j-1]=t;}
        for(unsigned i=0;i+1<h;i+=2)lab_rect(c,(LabRect){hit[i],y,hit[i+1]-hit[i],step},color);}
}
static void element_lines(LabApp *a,LabCanvas *c,const LabSolvedSketch *k,const LabSolvedElement *e,float width,LabColor color,bool dashed){
    const double *v=e->value;
    switch(e->definition.type){
    case LAB_SKETCH_LINE:seg(a,c,(LabVec2){v[0],v[1]},(LabVec2){v[2],v[3]},width,color,dashed);break;
    case LAB_SKETCH_RECTANGLE:{LabVec2 q[4]={{v[0],v[1]},{v[0]+v[2],v[1]},{v[0]+v[2],v[1]+v[3]},{v[0],v[1]+v[3]}};for(unsigned j=0;j<4;j++)seg(a,c,q[j],q[(j+1)%4],width,color,dashed);break;}
    case LAB_SKETCH_CIRCLE:arc_line(a,c,(LabVec2){v[0],v[1]},v[2],0,2*LAB_PI,width,color,dashed);break;
    case LAB_SKETCH_ARC:arc_line(a,c,(LabVec2){v[0],v[1]},v[2],v[3],v[4],width,color,dashed);break;
    case LAB_SKETCH_POLYGON:{const LabSketchElement *d=&e->definition;for(unsigned j=0;j<d->point_count;j++){const LabSolvedElement *p=lab_solved_element(k,d->points[j]),*q=lab_solved_element(k,d->points[(j+1)%d->point_count]);if(p&&q)seg(a,c,(LabVec2){p->value[0],p->value[1]},(LabVec2){q->value[0],q->value[1]},width,color,dashed);}break;}
    case LAB_SKETCH_POINT:{float x,y;if(screen(a,(LabVec2){v[0],v[1]},&x,&y))lab_circle(c,x,y,2.2f,color);break;}
    }
}
static void label(LabCanvas *c,float x,float y,const char *text,LabColor ink,LabColor ground){
    float size=13,w=lab_font_width_w(LAB_FONT_UI,text,size,LAB_WEIGHT_MEDIUM)+12,h=size+8;LabRect v=c->clip;x=fminf(fmaxf(x,v.x+4),v.x+v.w-w-4);y=fminf(fmaxf(y,v.y+4),v.y+v.h-h-4);
    if(w>v.w-8||h>v.h-8)return;lab_round_rect(c,(LabRect){x,y,w,h},5,ground);lab_text_weight(c,x+6,y+3,text,ink,size,LAB_FONT_UI,LAB_WEIGHT_MEDIUM);
}
static void snap_marker(LabApp *a,LabCanvas *c,const LabSketchSnap *sn){
    const LabSimpleStyle *k=lab_simple_style();float x,y;if(!screen(a,sn->point,&x,&y))return;LabColor m=k->select;LabRect v=c->clip;
    if(sn->vertical){float gx,gy;if(screen(a,sn->from_x,&gx,&gy))for(float t=v.y;t<v.y+v.h;t+=8)lab_line_2d(c,x,t,x,fminf(t+4,v.y+v.h),1,alpha(m,.55f));}
    if(sn->horizontal){float gx,gy;if(screen(a,sn->from_y,&gx,&gy))for(float t=v.x;t<v.x+v.w;t+=8)lab_line_2d(c,t,y,fminf(t+4,v.x+v.w),y,1,alpha(m,.55f));}
    switch(sn->kind){
    case LAB_SK_END:lab_rect(c,(LabRect){x-5,y-5,10,10},k->scene);lab_line_2d(c,x-5,y-5,x+5,y-5,1.6f,m);lab_line_2d(c,x+5,y-5,x+5,y+5,1.6f,m);lab_line_2d(c,x+5,y+5,x-5,y+5,1.6f,m);lab_line_2d(c,x-5,y+5,x-5,y-5,1.6f,m);break;
    case LAB_SK_MID:lab_line_2d(c,x-6,y+4,x+6,y+4,1.6f,m);lab_line_2d(c,x+6,y+4,x,y-6,1.6f,m);lab_line_2d(c,x,y-6,x-6,y+4,1.6f,m);break;
    case LAB_SK_CENTER:lab_circle(c,x,y,5.5f,m);lab_circle(c,x,y,4,k->scene);lab_line_2d(c,x-3,y,x+3,y,1.4f,m);lab_line_2d(c,x,y-3,x,y+3,1.4f,m);break;
    case LAB_SK_ALIGN:lab_line_2d(c,x-4,y-4,x+4,y+4,1.6f,m);lab_line_2d(c,x-4,y+4,x+4,y-4,1.6f,m);break;
    default:lab_line_2d(c,x-4,y,x+4,y,1.2f,alpha(m,.8f));lab_line_2d(c,x,y-4,x,y+4,1.2f,alpha(m,.8f));break;
    }
}
/* The plane stage: the three base planes as squares through the origin of the part (its size from the model), the one under the pointer or its chip in the colour of the
   selection; a click inside one takes it, a click on a face of a part takes the face. */
static double plane_half(LabApp *a){double h=.04;const LabProject *p=lab_project(a->editor);for(size_t i=0;i<lab_entity_count(p);i++){LabMeasurements m;if(lab_cad_measure(a->cad,lab_entity_at(p,i)->id,&m).code||!m.bodies)continue;
    h=fmax(h,.6*fmax(fmax(fabs(m.maximum.x),fabs(m.minimum.x)),fmax(fmax(fabs(m.maximum.y),fabs(m.minimum.y)),fmax(fabs(m.maximum.z),fabs(m.minimum.z)))));}return fmin(h,1);}
static bool plane_quad(LabApp *a,unsigned plane,float *x,float *y){
    LabSketchSession *s=S(a);const LabEntity *e=s->target?part_at(lab_project(a->editor),s->target):NULL;LabMatrix m=e?lab_entity_matrix(lab_project(a->editor),e->id):lab_identity();double h=plane_half(a);static const double su[4]={-1,1,1,-1},sv[4]={-1,-1,1,1};
    for(unsigned q=0;q<4;q++){double sx,sy;if(!lab_camera_project(&a->camera,a->viewport,lab_matrix_point(m,lab_plane_point((LabPlane)plane,0,su[q]*h,sv[q]*h,0)),&sx,&sy))return false;x[q]=(float)sx;y[q]=(float)sy;}return true;
}
static bool in_quad(const float *x,const float *y,float px,float py){float sign=0;for(unsigned k=0;k<4;k++){unsigned j=(k+1)%4;float cr=(x[j]-x[k])*(py-y[k])-(y[j]-y[k])*(px-x[k]);if(fabsf(cr)<1e-6f)continue;if(sign==0)sign=cr;else if((cr>0)!=(sign>0))return false;}return true;}
static int plane_under(LabApp *a,float px,float py){   /* the base plane whose square is under the point and faces the eye most */
    int best=-1;float facing=0;LabVec3 o,d;lab_camera_ray(&a->camera,a->viewport,px,py,&o,&d);
    for(unsigned i=0;i<3;i++){float x[4],y[4];if(!plane_quad(a,i,x,y)||!in_quad(x,y,px,py))continue;LabVec3 n=lab_plane_point((LabPlane)i,0,0,0,1);float f=(float)fabs(lab_dot(n,d));if(f>facing){facing=f;best=(int)i;}}
    return facing>.15f?best:-1;
}
static bool model_empty(LabApp *a){const LabProject *p=lab_project(a->editor);for(size_t i=0;i<lab_entity_count(p);i++){LabMeasurements m;if(!lab_cad_measure(a->cad,lab_entity_at(p,i)->id,&m).code&&m.bodies)return false;}return true;}
static void draw_planes(LabApp *a,LabCanvas *c){   /* an empty model: the three, faint, to click; with parts: only the plane of the chip under the pointer (the faces are what one clicks) */
    LabSketchSession *s=S(a);const LabSimpleStyle *k=lab_simple_style();static const char *const names[3]={"XY","XZ","YZ"};bool empty=model_empty(a);
    s->hover_plane=empty&&lab_contains(a->viewport,a->ui.mouse_x,a->ui.mouse_y)&&!lab_ui_block_layer(&a->ui,a->ui.mouse_x,a->ui.mouse_y)?plane_under(a,a->ui.mouse_x,a->ui.mouse_y):-1;
    for(unsigned i=0;i<3;i++){float x[4],y[4];bool hot=(int)i==s->hover_plane||(int)i==s->hover_chip;if(!empty&&!hot)continue;if(!plane_quad(a,i,x,y))continue;LabColor line=hot?k->select:lab_simple_mix(k->scene,k->muted,.55f);
        if(hot){float y0=fminf(fminf(y[0],y[1]),fminf(y[2],y[3])),y1=fmaxf(fmaxf(y[0],y[1]),fmaxf(y[2],y[3]));for(float yy=y0;yy<y1;yy+=1){float lo=INFINITY,hi=-INFINITY;
            for(unsigned q=0;q<4;q++){unsigned j=(q+1)%4;if((yy+.5f<y[q])==(yy+.5f<y[j]))continue;float t=(yy+.5f-y[q])/(y[j]-y[q]),xx=x[q]+(x[j]-x[q])*t;lo=fminf(lo,xx);hi=fmaxf(hi,xx);}
            if(hi>lo)lab_rect(c,(LabRect){lo,yy,hi-lo,1},lab_simple_mix(k->scene,k->info,.10f));}}
        for(unsigned q=0;q<4;q++)lab_line_2d(c,x[q],y[q],x[(q+1)%4],y[(q+1)%4],hot?1.8f:1.1f,line);
        float w=lab_font_width_w(LAB_FONT_UI,names[i],13,LAB_WEIGHT_SEMIBOLD),lx=x[2]+(x[2]-(x[0]+x[2])*.5f)*.08f-w*.5f,ly=y[2]+(y[2]-(y[0]+y[2])*.5f)*.08f-8;LabRect v=c->clip;   /* at its (+u, +v) corner, a little outside */
        if(lx>=v.x&&ly>=v.y&&lx+w<=v.x+v.w&&ly+16<=v.y+v.h)lab_text_weight(c,lx,ly,names[i],hot?k->select:k->muted,13,LAB_FONT_UI,LAB_WEIGHT_SEMIBOLD);}
}
void lab_readable_sketch_draw(LabApp *a,LabCanvas *c,LabRect view){
    LabSketchSession *s=S(a);const LabSimpleStyle *k=lab_simple_style();if(s->stage==SKETCH_OFF)return;
    if(s->stage==SKETCH_PLANE){LabRect old=c->clip;c->clip=view;draw_planes(a,c);c->clip=old;return;}
    LabRect old=c->clip;c->clip=view;double px_m=pixel(a);
    /* the grid of the plane: light lines, a little stronger every fifth, the two axes */
    if(s->stage==SKETCH_DRAW){LabSketchGrid g=grid_of(a);double step=lab_sketch_grid_step(g);LabVec2 c0,c1;
        if(on_plane(a,view.x,view.y,&c0)&&on_plane(a,view.x+view.w,view.y+view.h,&c1)&&step>0){double x0=fmin(c0.x,c1.x),x1=fmax(c0.x,c1.x),y0=fmin(c0.y,c1.y),y1=fmax(c0.y,c1.y);
            LabColor minor=lab_simple_mix(k->scene,k->rule,.55f),major=lab_simple_mix(k->scene,k->rule,1),axis=lab_simple_mix(k->scene,k->muted,.45f);long i0=(long)floor(x0/step),i1=(long)ceil(x1/step),j0=(long)floor(y0/step),j1=(long)ceil(y1/step);
            if(i1-i0<400&&j1-j0<400){for(long i=i0;i<=i1;i++)seg(a,c,(LabVec2){i*step,y0},(LabVec2){i*step,y1},1,i==0?axis:i%5?minor:major,false);for(long j=j0;j<=j1;j++)seg(a,c,(LabVec2){x0,j*step},(LabVec2){x1,j*step},1,j==0?axis:j%5?minor:major,false);}}}
    /* the sketch: the closed profile as the solid will see it (fillets and chamfers applied), faintly filled; every other element as drawn; construction dashed */
    LabColor ink=k->hint_strong,construction=k->muted,hot=k->select;const LabSolvedSketch *sk=&s->solved;
    if(s->profile_ok){fill_profile(a,c,&s->profile,lab_simple_mix(k->scene,k->info,lab_design()->dark?.16f:.08f));
        for(size_t i=0;i<s->profile.count;i++)for(size_t j=0;j<s->profile.loops[i].count;j++){const LabCurve *cv=&s->profile.loops[i].curves[j];if(cv->arc)arc_line(a,c,cv->center,cv->radius,cv->start,cv->sweep,2,ink,false);else seg(a,c,cv->a,cv->b,2,ink,false);}}
    for(size_t i=0;i<sk->count;i++){const LabSolvedElement *e=&sk->elements[i];bool cons=e->definition.construction;if(s->profile_ok&&!cons&&e->definition.type!=LAB_SKETCH_POINT)continue;
        if(e->definition.type==LAB_SKETCH_POINT){bool vertex=false;for(size_t j=0;j<sk->count;j++){const LabSketchElement *d=&sk->elements[j].definition;if(d->type==LAB_SKETCH_POLYGON)for(unsigned q=0;q<d->point_count;q++)vertex|=d->points[q]==e->definition.id;}if(vertex)continue;}
        element_lines(a,c,sk,e,cons?1.4f:2,cons?construction:s->note_bad?k->warn:ink,cons);}
    if(s->stage!=SKETCH_DRAW){c->clip=old;return;}
    /* under the pointer: the corner or the edge the tool would take, else the snap and the element being drawn */
    bool inside=lab_contains(view,a->ui.mouse_x,a->ui.mouse_y)&&!lab_ui_block_layer(&a->ui,a->ui.mouse_x,a->ui.mouse_y);LabVec2 q;bool on=inside&&on_plane(a,a->ui.mouse_x,a->ui.mouse_y,&q);
    if(on&&(s->tool==TOOL_FILLET||s->tool==TOOL_CHAMFER||s->tool==TOOL_DIMENSION)&&!s->popping){Target t=s->tool==TOOL_DIMENSION?edge_at(a,q,12*px_m):corner_at(a,q,12*px_m);
        if(t.ok&&s->tool==TOOL_DIMENSION){if(t.act.what==3){const LabSketchElement *d=lab_element(lab_project(s->draft),made_id(s,t.act.a));const LabSolvedElement *se=d?lab_solved_element(sk,d->id):NULL;if(se)element_lines(a,c,sk,se,3,hot,false);}else seg(a,c,t.e0,t.e1,3,hot,false);}
        else if(t.ok){float x,y;if(screen(a,t.at,&x,&y)){lab_circle(c,x,y,7,alpha(hot,.25f));lab_circle(c,x,y,3.5f,hot);}seg(a,c,t.at,(LabVec2){t.at.x+(t.e0.x-t.at.x)*.3,t.at.y+(t.e0.y-t.at.y)*.3},3,hot,false);seg(a,c,t.at,(LabVec2){t.at.x+(t.e1.x-t.at.x)*.3,t.at.y+(t.e1.y-t.at.y)*.3},3,hot,false);}}
    else if(on||s->clicks){bool ok=false;LabSketchSnap sn=on?snap_at(a,a->ui.mouse_x,a->ui.mouse_y,&ok):(LabSketchSnap){0};LabVec2 cur=ok?sn.point:s->clicks?s->click[s->clicks-1]:(LabVec2){0,0};
        LabColor pre=lab_simple_mix(hot,k->scene,.1f);char words[96]="";float lx=0,ly=0;bool has_label=false;
        if(s->tool==TOOL_LINE&&s->clicks){for(unsigned i=0;i+1<s->clicks;i++)seg(a,c,s->click[i],s->click[i+1],2,pre,s->construction);seg(a,c,s->click[s->clicks-1],cur,1.6f,pre,true);
            double l=lab_sketch_tidy(hypot(cur.x-s->click[s->clicks-1].x,cur.y-s->click[s->clicks-1].y));if(l>0){length_words(l,words,sizeof words);has_label=screen(a,(LabVec2){(cur.x+s->click[s->clicks-1].x)*.5,(cur.y+s->click[s->clicks-1].y)*.5},&lx,&ly);}
            if(s->clicks>=3){float fx,fy;if(screen(a,s->click[0],&fx,&fy))lab_circle(c,fx,fy,6,alpha(hot,.25f));}}
        if(s->tool==TOOL_RECT&&s->clicks){LabVec2 p0=s->click[0],r4[4]={p0,{cur.x,p0.y},cur,{p0.x,cur.y}};for(unsigned j=0;j<4;j++)seg(a,c,r4[j],r4[(j+1)%4],1.6f,pre,s->construction);
            double dw=lab_sketch_tidy(fabs(cur.x-p0.x)),dh=lab_sketch_tidy(fabs(cur.y-p0.y));char w[40],h[40];length_words(dw,w,sizeof w);length_words(dh,h,sizeof h);snprintf(words,sizeof words,"%s × %s",w,h);has_label=dw>0&&dh>0&&screen(a,cur,&lx,&ly);lx+=14;ly+=10;}
        if(s->tool==TOOL_CIRCLE&&s->clicks){double r=lab_sketch_tidy(hypot(cur.x-s->click[0].x,cur.y-s->click[0].y));arc_line(a,c,s->click[0],r,0,2*LAB_PI,1.6f,pre,s->construction);seg(a,c,s->click[0],cur,1,alpha(pre,.6f),true);
            char rr[40];length_words(r,rr,sizeof rr);snprintf(words,sizeof words,"R %s",rr);has_label=screen(a,cur,&lx,&ly);lx+=14;ly+=10;}
        if(s->tool==TOOL_ARC&&s->clicks){if(s->clicks==1)seg(a,c,s->click[0],cur,1.6f,pre,true);else{LabVec2 o;double r,st,sw;if(lab_sketch_arc3(s->click[0],s->click[1],cur,&o,&r,&st,&sw))arc_line(a,c,o,r,st,sw,1.6f,pre,s->construction);else seg(a,c,s->click[0],s->click[1],1.6f,pre,true);}}
        for(unsigned i=0;i<s->clicks;i++){float x,y;if(screen(a,s->click[i],&x,&y))lab_circle(c,x,y,3,pre);}
        if(ok)snap_marker(a,c,&sn);
        if(has_label&&words[0]&&!s->typing)label(c,lx+8,ly-24,words,k->hint_strong,alpha(k->card,.92f));
        if(s->typing&&ok){float x,y;if(screen(a,cur,&x,&y)){char box[160];unsigned nf=fields_of(s->tool);
            if(nf==2)snprintf(box,sizeof box,"%s %s%s  ·  %s %s%s",field_name(s->tool,0),s->typed[0],s->field==0?"|":"",field_name(s->tool,1),s->typed[1],s->field==1?"|":"");
            else snprintf(box,sizeof box,"%s %s|",field_name(s->tool,0),s->typed[0]);
            label(c,x+16,y+14,box,s->typed_error[0]?k->error:k->hint_strong,alpha(lab_simple_mix(k->card,k->info,.10f),.96f));}}}
    c->clip=old;
}

/* ---------- the bars of the HUD, in the look of the round buttons ---------- */
static LabApp *drawing_app;
typedef enum { G_DONE=TOOL_COUNT,G_CANCEL,G_CONSTRUCTION } Glyph;
/* The glyph of a disc, from the icon set (white, its holes the colour of the disc): the tools at 20 points, Done and Cancel at 22 as on the round buttons. */
static void glyph(LabCanvas *c,unsigned g,float cx,float cy,LabColor w){
    static const LabIcon tools[TOOL_COUNT]={LAB_ICON_LINE,LAB_ICON_RECTANGLE,LAB_ICON_CIRCLE,LAB_ICON_ARC,LAB_ICON_FILLET,LAB_ICON_CHAMFER,LAB_ICON_DIMENSION};
    LabIcon icon=g<TOOL_COUNT?tools[g]:g==G_DONE?LAB_ICON_CHECK:g==G_CANCEL?LAB_ICON_CLOSE:LAB_ICON_CONSTRUCTION;float s=g==G_DONE||g==G_CANCEL?22:20;
    lab_icon(c,icon,(LabRect){cx-s*.5f,cy-s*.5f,s,s},w);
}
static void draw_disc(LabTree *t,const LabLayNode *n,LabCanvas *c,void *user){
    LabApp *a=drawing_app;unsigned g=(unsigned)(uintptr_t)user;const LabSimpleStyle *k=lab_simple_style();LabSketchSession *s=S(a);LabRect r=lab_node_box(n);bool hot=lab_hot(t,lab_node_id(n));
    float cx=r.x+r.w*.5f,cy=r.y+r.h*.5f,rad=fminf(r.w,r.h)*.5f;bool on=(g<TOOL_COUNT&&s->tool==g)||(g==G_CONSTRUCTION&&s->construction);
    LabColor fill=g==G_DONE?k->run:on?k->add:k->more;if(hot)fill=lab_simple_mix(fill,(LabColor){0,0,0,1},.08f);
    lab_circle(c,cx,cy+1,rad+.5f,(LabColor){0,0,0,.10f});lab_circle(c,cx,cy+.5f,rad+.2f,(LabColor){0,0,0,.08f});lab_circle(c,cx,cy,rad,fill);glyph(c,g,cx,cy,k->on_round);
}
static const char *const tool_names[TOOL_COUNT]={"Line","Rectangle","Circle","Arc","Fillet","Chamfer","Dimension"};
static const char *const tool_tips[TOOL_COUNT]={"Line: click points; on the first point it closes into one polygon (32 points at most); Enter ends an open line; type a length, Tab an angle",
    "Rectangle: two corners; or the first corner, then type the width, Tab, the height","Circle: the centre, then a point on it; or type the radius","Arc: where it starts, where it ends, a point on it",
    "Fillet: click a corner, type the radius","Chamfer: click a corner, type the setback","Dimension: click a line, a side or a circle, type its size (parameters allowed)"};
static void disc(LabTree *t,const char *id,unsigned idx,unsigned g,float size,const char *label,const char *tip,bool selected){
    lab_leaf(t,(LabNodeSpec){.id=id,.idx=idx,.w=px(size),.h=px(size),.draw=draw_disc,.user=(void *)(uintptr_t)g,.flags=LAB_NODE_INTERACTIVE|(selected?LAB_NODE_SELECTED:0),.label=label,.tooltip=tip});
}
static void chip(LabTree *t,const char *id,unsigned idx,const char *words,const char *tip,bool on){
    const LabSimpleStyle *k=lab_simple_style();const LabDesign *d=lab_design();
    lab_open(t,(LabNodeSpec){.id=id,.idx=idx,.axis=LAB_LAY_ROW,.h=px(30),.padx=12,.cross=LAB_CROSS_CENTER,.main=LAB_MAIN_CENTER,.fill=on?lab_simple_mix(k->card,k->info,.12f):k->card,.fill_hover=lab_simple_mix(k->card,k->info,.10f),.stroke=on?k->select:k->chip_border,.radius=15,
        .flags=LAB_NODE_INTERACTIVE|(on?LAB_NODE_SELECTED:0),.label=words,.tooltip=tip,.w=LAB_FIT_MAX(220)});
    lab_leaf(t,(LabNodeSpec){.text=words,.ts={.size=d->t_caption,.weight=LAB_WEIGHT_SEMIBOLD,.color=on?k->select:k->hint_strong,.min_chars=2}});lab_close(t);
}
static const char *hint(const LabSketchSession *s){
    switch(s->tool){
    case TOOL_LINE:return !s->clicks?"Line: click where it starts":s->clicks<3?"Click the next point · type a length, Tab an angle, Enter":"Click the next point · the first point closes it · Enter ends an open line";
    case TOOL_RECT:return !s->clicks?"Rectangle: click a corner":"Click the opposite corner · or type the width, Tab, the height, Enter";
    case TOOL_CIRCLE:return !s->clicks?"Circle: click the centre":"Click a point of the circle · or type the radius, Enter";
    case TOOL_ARC:return !s->clicks?"Arc: click where it starts":s->clicks==1?"Click where it ends":"Click a point on the arc";
    case TOOL_FILLET:return "Fillet: click a corner of the profile, then type its radius";
    case TOOL_CHAMFER:return "Chamfer: click a corner of the profile, then type its setback";
    default:return "Dimension: click a line, a side or a circle, then type its size";
    }
}
void lab_readable_sketch_hud(LabApp *a,LabRect view){
    LabSketchSession *s=S(a);LabTree *t=a->tree;const LabSimpleStyle *k=lab_simple_style();const LabDesign *d=lab_design();drawing_app=a;const LabProject *p=lab_project(a->editor);
    float room=fmaxf(160,view.w-32-(VIEW_CUBE+30));
    lab_layer_begin(t,(LabLayerSpec){.layer=LAB_LAYER_HUD,.place=LAB_PLACE_WINDOW,.anchor=view,.offset_x=16,.offset_y=14,.id="sketch-hud",.w=LAB_FIT_MAX(room)});
    lab_open(t,(LabNodeSpec){.id="sketch-bar",.axis=LAB_LAY_COLUMN,.gap=10});
    if(s->stage==SKETCH_PLANE){   /* where the sketch goes: a base plane, a plane of the part, or a flat face clicked in the scene */
        lab_open(t,(LabNodeSpec){.id="plane-row",.axis=LAB_LAY_ROW,.gap=8,.cross=LAB_CROSS_CENTER});
        disc(t,"sketch-cancel",0,G_CANCEL,40,"Cancel sketch","Cancel: nothing is added (Esc)",false);
        lab_leaf(t,(LabNodeSpec){.id="plane-words",.text="Sketch on",.pad_l=8,.ts={.size=d->t_caption,.color=k->hint,.min_chars=4}});
        static const char *const planes[3]={"XY","XZ","YZ"},*const tips[3]={"The XY plane: x right, y back, seen from the top","The XZ plane: seen from the front","The YZ plane: seen from the right"};
        for(unsigned i=0;i<3;i++)chip(t,"sketch-plane",i,planes[i],tips[i],false);
        const LabEntity *target=s->target?part_at(p,s->target):NULL;unsigned shown=0;
        for(size_t i=0;target&&i<lab_feature_count(p)&&shown<3;i++){const LabFeature *f=lab_feature_at(p,i);if(f->part!=target->id||f->type!=LAB_FEATURE_PLANE)continue;chip(t,"sketch-named-plane",(unsigned)i,f->name,"A plane of the part",false);shown++;}
        lab_close(t);
        lab_open(t,(LabNodeSpec){.id="plane-row-2",.axis=LAB_LAY_ROW,.gap=8,.cross=LAB_CROSS_CENTER,.pad_l=48});
        char in[140];snprintf(in,sizeof in,"in %.100s",target?target->name:"a new part");chip(t,"sketch-target",0,in,"The part the sketch goes into: a new part, or one of the model's (click to change)",false);
        lab_leaf(t,(LabNodeSpec){.id="plane-face",.text="or click a flat face",.tooltip="A flat face parallel to XY, XZ or YZ",.w=LAB_FIT_MAX(fmaxf(80,room-260)),.ts={.size=d->t_caption,.color=k->hint,.min_chars=8}});
        lab_close(t);
    }else if(s->stage==SKETCH_DRAW){
        bool narrow=room<470;float size=36;
        lab_open(t,(LabNodeSpec){.id="tool-row",.axis=LAB_LAY_ROW,.gap=8,.cross=LAB_CROSS_CENTER});
        disc(t,"sketch-done",0,G_DONE,40,"Done","Done: the sketch goes into the model, one undo step (Enter)",false);
        disc(t,"sketch-cancel",0,G_CANCEL,40,"Cancel sketch","Discard this sketch (Esc twice)",false);
        if(narrow){lab_close(t);lab_open(t,(LabNodeSpec){.id="tool-row-2",.axis=LAB_LAY_ROW,.gap=6,.cross=LAB_CROSS_CENTER});}
        else lab_leaf(t,(LabNodeSpec){.id="tool-gap",.w=px(6),.h=px(1),.flags=LAB_NODE_DECORATION});
        for(unsigned i=0;i<TOOL_COUNT;i++)disc(t,"sketch-tool",i,i,size,tool_names[i],tool_tips[i],s->tool==i);
        disc(t,"sketch-construction",0,G_CONSTRUCTION,size,"Construction",s->construction?"Construction is on: what you draw now guides, and is not part of the profile":"Construction: what you draw next guides, and is not part of the profile",s->construction);
        lab_close(t);
        char words[200];const LabFeature *pf=s->plane_feature?lab_feature(p,s->plane_feature):NULL;static const char *const planes[3]={"XY","XZ","YZ"};
        snprintf(words,sizeof words,"%s · on %.60s",hint(s),s->new_plane?s->plane_name:pf?pf->name:planes[s->plane]);
        lab_leaf(t,(LabNodeSpec){.id="sketch-hint",.text=words,.w=LAB_FIT_MAX(room),.ts={.size=d->t_caption,.color=k->hint,.min_chars=8}});
    }else{   /* after Done: make it a solid */
        lab_open(t,(LabNodeSpec){.id="make-card",.axis=LAB_LAY_COLUMN,.w=LAB_FIT_MAX(fminf(390,room)),.pad=14,.gap=10,.paint=LAB_PAINT_CARD,.fill=k->card,.stroke=k->card_border,.radius=10});
        lab_leaf(t,(LabNodeSpec){.id="make-title",.text="THE SKETCH IS IN THE MODEL · MAKE IT A SOLID?",.ts={.size=fmaxf(11,d->t_caption-1),.weight=LAB_WEIGHT_MEDIUM,.color=k->muted,.min_chars=8}});
        lab_open(t,(LabNodeSpec){.id="make-kinds",.axis=LAB_LAY_ROW,.gap=6,.cross=LAB_CROSS_CENTER});
        chip(t,"make-kind",0,"Extrude…","Extrude the profile along the plane's normal",s->done_kind==0);chip(t,"make-kind",1,"Revolve…","Turn the profile about the plane's vertical axis",s->done_kind==1);
        if(s->under){const LabFeature *A=lab_feature(p,s->under);char cut[120];snprintf(cut,sizeof cut,"Cut through %.60s",A?A->name:"the part");chip(t,"make-kind",2,cut,"Cut the profile through the solid it was drawn on (the v0.1 Boolean: a through cut)",s->done_kind==2);}
        lab_close(t);
        lab_open(t,(LabNodeSpec){.id="make-row",.axis=LAB_LAY_ROW,.gap=8,.cross=LAB_CROSS_CENTER});
        lab_leaf(t,(LabNodeSpec){.id="make-label",.text=s->done_kind==1?"Angle":s->done_kind==2?"Depth":"Distance",.ts={.size=d->t_caption,.color=k->hint_strong,.min_chars=5}});
        unsigned field=lab_kit_text_field(t,"make-value",0,s->done_value,LAB_PX(118));if(s->done_focus){a->ui.next_focus=field;s->done_focus=false;}
        lab_open(t,(LabNodeSpec){.id="make-apply",.axis=LAB_LAY_ROW,.h=px(30),.padx=14,.cross=LAB_CROSS_CENTER,.main=LAB_MAIN_CENTER,.fill=k->run,.fill_hover=lab_simple_mix(k->run,(LabColor){0,0,0,1},.08f),.radius=6,.flags=LAB_NODE_INTERACTIVE,.label="Make it solid",.tooltip="Applied as one undo step (Enter)"});
        lab_leaf(t,(LabNodeSpec){.text=s->done_kind==2?"Cut":s->done_kind==1?"Revolve":"Extrude",.ts={.size=d->t_caption,.weight=LAB_WEIGHT_SEMIBOLD,.color=k->on_round,.min_chars=3}});lab_close(t);
        lab_leaf(t,(LabNodeSpec){.id="make-later",.text="Not now",.padx=6,.pady=4,.flags=LAB_NODE_INTERACTIVE,.fill_hover=lab_simple_mix(k->card,k->info,.10f),.radius=4,.label="Not now",.tooltip="Keep the sketch as it is",.ts={.size=d->t_caption,.weight=LAB_WEIGHT_MEDIUM,.color=k->info,.min_chars=4}});
        lab_close(t);
        if(s->done_error[0])lab_leaf(t,(LabNodeSpec){.id="make-error",.text=s->done_error,.ts={.size=d->t_caption,.color=k->error,.overflow=LAB_TEXT_WRAP,.max_lines=3}});
        lab_close(t);
    }
    lab_close(t);lab_layer_end(t);
}
void lab_readable_sketch_after_run(LabApp *a){
    LabSketchSession *s=S(a);LabTree *t=a->tree;unsigned i;if(s->stage==SKETCH_OFF)return;
    s->hover_chip=-1;for(unsigned k=0;k<3&&s->stage==SKETCH_PLANE;k++)if(lab_hot(t,lab_node_id_named(t,"sketch-plane",k)))s->hover_chip=(int)k;
    if(lab_clicked(t,"sketch-cancel")){if(s->stage==SKETCH_PLANE)end(a,false);else cancel_session(a,true);return;}
    if(lab_clicked_idx(t,"sketch-plane",&i)&&i<3){(void)lab_readable_sketch_plane(a,(LabPlane)i);return;}
    if(lab_clicked_idx(t,"sketch-named-plane",&i)){const LabFeature *f=lab_feature_at(lab_project(a->editor),i);if(f)(void)use_plane_feature(a,f->id);return;}
    if(lab_clicked(t,"sketch-target")){unsigned n=0;while(part_at(lab_project(a->editor),n+1))n++;s->target=n?(s->target+1)%(n+1):0;}
    if(lab_clicked(t,"sketch-done")){(void)lab_readable_sketch_done(a);return;}
    if(lab_clicked_idx(t,"sketch-tool",&i)&&i<TOOL_COUNT)lab_readable_sketch_set_tool(a,(LabSketchTool)i);
    if(lab_clicked(t,"sketch-construction")){s->construction=!s->construction;}
    if(s->stage==SKETCH_DONE){
        unsigned field=lab_node_id_named(t,"make-value",0);char value[LAB_EXPR_CAP];
        if(field&&lab_field_result(t,field,value,sizeof value)){snprintf(s->done_value,sizeof s->done_value,"%s",value);(void)lab_readable_sketch_make(a,s->done_kind,s->done_value);return;}
        if(lab_clicked_idx(t,"make-kind",&i)&&i<3)choose(a,i);
        if(lab_clicked(t,"make-apply")){if(field&&a->ui.focus==field)snprintf(s->done_value,sizeof s->done_value,"%s",a->ui.edit);(void)lab_readable_sketch_make(a,s->done_kind,s->done_value);return;}
        if(lab_clicked(t,"make-later"))end(a,true);
    }
}
/* the popover of a fillet, a chamfer or a dimension: its size, a quantity or an expression of the part's parameters */
void lab_readable_sketch_overlays(LabApp *a){
    LabSketchSession *s=S(a);if(s->stage!=SKETCH_DRAW||!s->popping)return;if(!lab_ui_overlay_is_open(&a->ui,lab_id("sketch-pop"))){s->popping=false;return;}
    LabTree *t=a->overlay_tree;const LabDesign *d=lab_design();const LabSimpleStyle *k=lab_simple_style();
    if(!lab_readable_pop_begin(a,"sketch-pop",R(a)->popover_anchor,LAB_PLACE_RIGHT,250))return;
    static const char *const what[]={"LENGTH OF THE LINE","WIDTH","HEIGHT","RADIUS","LENGTH OF THE SIDE"};
    const char *title=s->pending.kind==ACT_CORNER?(s->pending.what?"CHAMFER · SETBACK":"FILLET · RADIUS"):what[s->pending.what<5?s->pending.what:0];lab_readable_pop_title(a,title);
    lab_open(t,(LabNodeSpec){.id="pop-row",.axis=LAB_LAY_ROW,.gap=8,.cross=LAB_CROSS_CENTER});
    unsigned field=lab_kit_text_field(t,"sketch-value",0,s->pending.expression,LAB_PX(130));if(s->pop_focus){a->ui.next_focus=field;s->pop_focus=false;}
    lab_open(t,(LabNodeSpec){.id="sketch-apply",.axis=LAB_LAY_ROW,.h=px(30),.padx=12,.cross=LAB_CROSS_CENTER,.main=LAB_MAIN_CENTER,.fill=k->add,.fill_hover=lab_simple_mix(k->add,(LabColor){0,0,0,1},.08f),.radius=6,.flags=LAB_NODE_INTERACTIVE,.label="Apply",.tooltip="One step of the sketch's undo (Enter)"});
    lab_leaf(t,(LabNodeSpec){.text="Apply",.ts={.size=d->t_caption,.weight=LAB_WEIGHT_SEMIBOLD,.color=k->on_round,.min_chars=3}});lab_close(t);
    lab_close(t);
    lab_leaf(t,(LabNodeSpec){.id="sketch-pop-help",.text=s->pending.kind==ACT_CORNER?"8 mm, or an expression: thickness / 2":"60 mm, or an expression of the part's parameters",.ts={.size=fmaxf(11,d->t_caption-1),.color=k->muted,.overflow=LAB_TEXT_WRAP}});
    if(s->pop_error[0])lab_leaf(t,(LabNodeSpec){.id="sketch-pop-error",.text=s->pop_error,.ts={.size=d->t_caption,.color=k->error,.overflow=LAB_TEXT_WRAP,.max_lines=4}});
    lab_readable_pop_end(a);
}
void lab_readable_sketch_overlays_after(LabApp *a){
    LabSketchSession *s=S(a);LabTree *t=a->overlay_tree;if(s->stage!=SKETCH_DRAW||!s->popping)return;
    unsigned field=lab_node_id_named(t,"sketch-value",0);char value[LAB_EXPR_CAP];
    if(field&&lab_field_result(t,field,value,sizeof value)){snprintf(s->pending.expression,sizeof s->pending.expression,"%s",value);(void)lab_readable_sketch_apply_popover(a,value);return;}
    if(lab_clicked(t,"sketch-apply")){if(field&&a->ui.focus==field)snprintf(s->pending.expression,sizeof s->pending.expression,"%s",a->ui.edit);lab_ui_clear_focus(&a->ui);(void)lab_readable_sketch_apply_popover(a,s->pending.expression);}
}

/* ---------- the sketches of the text and of the scene ---------- */
LabId lab_readable_sketch_of_line(LabApp *a,size_t line){
    const LabTextStructure *st=lab_readable_structure(a);const LabProject *p=lab_project(a->editor);if(line>=st->count)return 0;
    const LabReadableLine *l=&st->line[line];if(l->kind==LAB_LINE_DETAIL&&l->owner>=0&&(size_t)l->owner<st->count)l=&st->line[line=(size_t)l->owner];
    if(l->kind!=LAB_LINE_RECORD||!l->record)return 0;
    if(!strcmp(l->record,"element")||!strcmp(l->record,"constraint")){   /* nested in their sketch: the nearest feature line above is it */
        for(size_t k=line;k-->0;){const LabReadableLine *o=&st->line[k];if(o->kind==LAB_LINE_RECORD&&o->record&&strcmp(o->record,"element")&&strcmp(o->record,"constraint")){l=o;break;}}}
    if(strcmp(l->record,"feature")||l->live<0||(size_t)l->live>=lab_feature_count(p))return 0;
    const LabFeature *f=lab_feature_at(p,(size_t)l->live);return f->type==LAB_FEATURE_SKETCH?f->id:0;
}
LabId lab_readable_sketch_of_face(LabApp *a,const LabReference *face){
    const LabProject *p=lab_project(a->editor);
    if(face->role==LAB_SURFACE_SIDE&&face->element){const LabSketchElement *e=lab_element(p,face->element);if(e)return e->sketch;const LabSketchConstraint *k=lab_constraint(p,face->element);if(k)return k->sketch;}
    const LabFeature *g=lab_feature(p,face->generator);const LabFeature *in=g?lab_feature(p,g->input):NULL;return in&&in->type==LAB_FEATURE_SKETCH?in->id:0;
}
bool lab_readable_sketch_screen(LabApp *a,LabVec2 q,float *x,float *y){return S(a)->stage!=SKETCH_OFF&&screen(a,q,x,y);}
