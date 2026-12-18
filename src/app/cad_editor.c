#include "../app/app.h"
#include <inttypes.h>
#include "engineering_fields.h"
#include <math.h>
#include <stdio.h>
#include <string.h>
static LabVec2 sketch_point(LabApp *a,const LabSolvedSketch *s,float x,float y);
#define ui_ink (lab_design()->text)
#define ui_muted (lab_design()->muted)
#define ui_orange (lab_design()->warning)
#define ui_blue (lab_design()->info)
#define ui_green (lab_design()->success)
static LabResult apply(LabApp *a,LabCommand command){LabResult r=lab_apply(a->editor,&command);lab_app_status(a,r);return r;}
static void select_feature(LabApp *a,LabId id){a->selected_feature=id;a->selected_element=a->selected_constraint=0;lab_ui_clear_focus(&a->ui);const LabFeature *f=lab_feature(lab_project(a->editor),id);if(f)a->selected=f->part;}
static void edit_sketch(LabApp *a,LabId id,bool is_new){
    const LabFeature *f=lab_feature(lab_project(a->editor),id);if(!f)return;
    if(!is_new){LabResult r=lab_begin(a->editor);if(r.code){lab_app_status(a,r);return;}}
    select_feature(a,id);a->sketch_mode=true;a->sketch_new=is_new;a->draw_stage=a->polygon_count=0;a->sketch_tool=3;a->saved_camera=a->camera;
    a->camera.orthographic=true;a->camera.free_ortho=false;a->camera.plane=f->plane;a->camera.distance=.22;a->camera.target=lab_plane_point(f->plane,0,.04,.025,0);
    if(f->reference){const LabFeature *ref=lab_feature(lab_project(a->editor),f->reference);a->camera.plane=ref->plane;a->camera.target=lab_plane_point(ref->plane,lab_project_expression(lab_project(a->editor),f->part,ref->expression[0],LAB_LENGTH).quantity.value,.04,.025,0);}
    if(!is_new)lab_app_frame_selection(a,false);
}
static void finish_sketch(LabApp *a,bool commit){
    lab_app_status(a,commit?lab_commit(a->editor):lab_rollback(a->editor));a->sketch_mode=false;a->draw_stage=0;a->camera=a->saved_camera;a->selected_element=a->selected_constraint=0;lab_ui_clear_focus(&a->ui);
    if(!lab_feature(lab_project(a->editor),a->selected_feature))select_feature(a,0);
}
static void new_part(LabApp *a){LabCommand c={.kind=LAB_CREATE_PART};snprintf(c.name,sizeof c.name,"Part %" PRIu64,lab_next_id(lab_project(a->editor)));LabResult r=apply(a,c);if(!r.code){a->selected=r.id;select_feature(a,0);a->camera.distance=.22;a->camera.target=lab_vec(.04,.025,0);}}
static void new_sketch(LabApp *a);
void lab_cad_new_sketch(LabApp *a){new_sketch(a);}
static void new_sketch(LabApp *a){
    const LabEntity *e=lab_entity(lab_project(a->editor),a->selected);if(!e||e->type!=LAB_PART){lab_app_status(a,(LabResult){.code=LAB_INVALID,.message="Select a Part first"});return;}
    LabResult r=lab_begin(a->editor);if(r.code){lab_app_status(a,r);return;}
    LabCommand c={.kind=LAB_CREATE_FEATURE,.feature={.part=a->selected,.type=LAB_FEATURE_SKETCH,.version=1,.plane=a->new_plane}};snprintf(c.feature.name,sizeof c.feature.name,"Sketch %" PRIu64,lab_next_id(lab_project(a->editor)));r=apply(a,c);if(!r.code)edit_sketch(a,r.id,true);
}
static void create_feature(LabApp *a,LabFeatureType type){
    const LabFeature *input=lab_feature(lab_project(a->editor),a->selected_feature);if(!input){lab_app_status(a,(LabResult){.code=LAB_INVALID,.message="Select an input feature"});return;}
    LabCommand c={.kind=LAB_CREATE_FEATURE,.feature={.part=input->part,.input=input->id,.type=type,.version=1,.axis=LAB_AXIS_Z}};
    snprintf(c.feature.name,sizeof c.feature.name,"%s %" PRIu64,lab_feature_type_name(type),lab_next_id(lab_project(a->editor)));
    strcpy(c.feature.expression[0],type==LAB_FEATURE_EXTRUDE?"8 mm":type==LAB_FEATURE_REVOLVE?"360 deg":type==LAB_FEATURE_MIRROR?"0":"3");
    if(type==LAB_FEATURE_REVOLVE)c.feature.axis=input->plane==LAB_XY?LAB_AXIS_Y:LAB_AXIS_Z;
    if(type==LAB_FEATURE_LINEAR){c.feature.axis=LAB_AXIS_X;strcpy(c.feature.expression[1],"120 mm");}
    if(type==LAB_FEATURE_RADIAL)strcpy(c.feature.expression[1],"120 deg");
    LabResult r=apply(a,c);if(!r.code)select_feature(a,r.id);
}
static void delete_selected(LabApp *a){
    if(a->selected_constraint){apply(a,(LabCommand){.kind=LAB_DELETE_CONSTRAINT,.id=a->selected_constraint});a->selected_constraint=0;}
    else if(a->selected_element){apply(a,(LabCommand){.kind=LAB_DELETE_ELEMENT,.id=a->selected_element});a->selected_element=0;}
    else if(a->selected_feature){LabId id=a->selected_feature;LabResult r=apply(a,(LabCommand){.kind=LAB_DELETE_FEATURE,.id=id});if(!r.code)select_feature(a,0);}
    else if(a->selected)apply(a,(LabCommand){.kind=LAB_DELETE,.id=a->selected});
}
static void add_constraint(LabApp *a){
    const LabSketchElement *e=lab_element(lab_project(a->editor),a->selected_element);if(!e)return;
    LabConstraintType type=e->type==LAB_SKETCH_CIRCLE||e->type==LAB_SKETCH_ARC?LAB_DIAMETER:a->constraint_tool==0?LAB_HORIZONTAL:a->constraint_tool==1?LAB_VERTICAL:a->constraint_tool==2?LAB_DISTANCE:LAB_ANGLE_CONSTRAINT;
    LabCommand c={.kind=LAB_ADD_CONSTRAINT,.constraint={.sketch=e->sketch,.a=e->id,.type=type}};
    strcpy(c.constraint.expression,type==LAB_DIAMETER?"5 mm":type==LAB_DISTANCE?"20 mm":type==LAB_ANGLE_CONSTRAINT?"0 deg":"0");LabResult r=apply(a,c);if(!r.code)a->selected_constraint=r.id;
}
/* Sketch display and hit testing share the same evaluated element segments. */
typedef void (*Segment)(LabVec2,LabVec2,LabId,void *);
static void segments(const LabSolvedSketch *s,Segment fn,void *context){
    for(size_t i=0;i<s->count;i++){const LabSolvedElement *e=&s->elements[i];const double *v=e->value;LabId id=e->definition.id;
        if(e->definition.type==LAB_SKETCH_POINT){LabVec2 p={v[0],v[1]};fn(p,p,id,context);}
        else if(e->definition.type==LAB_SKETCH_LINE)fn((LabVec2){v[0],v[1]},(LabVec2){v[2],v[3]},id,context);
        else if(e->definition.type==LAB_SKETCH_RECTANGLE){LabVec2 p[4]={{v[0],v[1]},{v[0]+v[2],v[1]},{v[0]+v[2],v[1]+v[3]},{v[0],v[1]+v[3]}};for(unsigned j=0;j<4;j++)fn(p[j],p[(j+1)%4],id,context);}
        else if(e->definition.type==LAB_SKETCH_POLYGON){for(unsigned j=0;j<e->definition.point_count;j++){const LabSolvedElement *aa=lab_solved_element(s,e->definition.points[j]),*bb=lab_solved_element(s,e->definition.points[(j+1)%e->definition.point_count]);if(aa&&bb)fn((LabVec2){aa->value[0],aa->value[1]},(LabVec2){bb->value[0],bb->value[1]},id,context);}}
        else {double start=e->definition.type==LAB_SKETCH_ARC?v[3]:0,sweep=e->definition.type==LAB_SKETCH_ARC?v[4]:2*LAB_PI;for(unsigned j=0;j<64;j++){double aa=start+sweep*j/64,bb=start+sweep*(j+1)/64;fn((LabVec2){v[0]+v[2]*cos(aa),v[1]+v[2]*sin(aa)},(LabVec2){v[0]+v[2]*cos(bb),v[1]+v[2]*sin(bb)},id,context);}}
    }
}
typedef struct {LabApp *a;const LabSolvedSketch *sketch;LabMatrix matrix;double x,y,nearest;LabId hit;} SegmentContext;
static LabVec3 world(SegmentContext *c,LabVec2 p){return lab_matrix_point(c->matrix,lab_plane_point(c->sketch->plane,c->sketch->offset,p.x,p.y,0));}
static void draw_segment(LabVec2 aa,LabVec2 bb,LabId id,void *context){
    SegmentContext *c=context;const LabSolvedElement *e=lab_solved_element(c->sketch,id);if(e->definition.construction&&!c->a->show_construction)return;
    LabColor color=id==c->a->selected_element?ui_orange:c->sketch->diagnostics.state>=LAB_SOLVE_CONFLICT?lab_design()->error:e->definition.construction?ui_blue:e->definition.fixed_mask?ui_green:ui_ink;
    LabVec3 p=world(c,aa),q=world(c,bb);
    if(aa.x==bb.x&&aa.y==bb.y){double d=c->a->camera.distance*.006;lab_render_line(&c->a->canvas,&c->a->camera,c->a->viewport,world(c,(LabVec2){aa.x-d,aa.y}),world(c,(LabVec2){aa.x+d,aa.y}),color,2);lab_render_line(&c->a->canvas,&c->a->camera,c->a->viewport,world(c,(LabVec2){aa.x,aa.y-d}),world(c,(LabVec2){aa.x,aa.y+d}),color,2);}
    else lab_render_line(&c->a->canvas,&c->a->camera,c->a->viewport,p,q,color,2);
}
static void pick_segment(LabVec2 aa,LabVec2 bb,LabId id,void *context){SegmentContext *c=context;if(lab_solved_element(c->sketch,id)->definition.construction&&!c->a->show_construction)return;double ax,ay,bx,by;if(!lab_camera_project(&c->a->camera,c->a->viewport,world(c,aa),&ax,&ay)||!lab_camera_project(&c->a->camera,c->a->viewport,world(c,bb),&bx,&by))return;double dx=bx-ax,dy=by-ay,t=fmax(0,fmin(1,((c->x-ax)*dx+(c->y-ay)*dy)/fmax(1e-12,dx*dx+dy*dy))),dist=hypot(c->x-ax-t*dx,c->y-ay-t*dy);if(dist<c->nearest){c->nearest=dist;c->hit=id;}}
static bool gizmo_points(LabApp *a,unsigned axis,LabVec3 *origin,LabVec3 *end){
    const LabEntity *e=lab_entity(lab_project(a->editor),a->selected);if(!e||a->sketch_mode)return false;
    *origin=lab_matrix_point(lab_entity_matrix(lab_project(a->editor),a->selected),lab_vec(0,0,0));LabMatrix parent=lab_entity_matrix(lab_project(a->editor),e->parent);LabVec3 v={0};if(axis==0)v.x=1;else if(axis==1)v.y=1;else v.z=1;
    v=lab_normalize(lab_sub(lab_matrix_point(parent,v),lab_matrix_point(parent,lab_vec(0,0,0))));*end=lab_add(*origin,lab_mul(v,a->camera.distance*.18));return true;
}
/* The solid of one Part, shaded, with its edges (Study and Result draw the Part a question is about and nothing else; the colour and the lighting are the Model chapter's). */
void lab_cad_render_part(LabApp *a,LabId part,bool selected){
    const LabProject *p=lab_project(a->editor);const LabComponent *display=lab_component(p,part,LAB_DISPLAY);if(!display||!display->value.display.visible)return;LabMatrix matrix=lab_entity_matrix(p,part);
    for(size_t i=0;i<lab_cad_cache_count(a->cad);i++){
        const LabEvaluatedFeature *f=lab_cad_cache_at(a->cad,i);if(f->part!=part||!f->terminal||!f->body_count||f->status.code)continue;
        const LabCadMesh *m;if(lab_cad_mesh(a->cad,f->id,a->quality,&m).code)continue;
        LabColor color=lab_design()->solid;for(unsigned k=0;k<3;k++){float *v=k==0?&color.r:k==1?&color.g:&color.b;*v=.6f**v+.4f*(float)display->value.display.color[k];}
        LabMeasurements measure;if(!lab_cad_measure(a->cad,part,&measure).code)lab_render_shadow(&a->canvas,&a->camera,a->viewport,lab_matrix_point(matrix,measure.minimum),lab_matrix_point(matrix,measure.maximum));
        for(size_t j=0;j<m->count;j++){const LabTriangle *t=&m->triangles[j];lab_render_triangle(&a->canvas,&a->camera,a->viewport,lab_matrix_point(matrix,t->a),lab_matrix_point(matrix,t->b),lab_matrix_point(matrix,t->c),color);}
        lab_render_edges(&a->canvas,&a->camera,a->viewport,m,matrix,selected?lab_design()->accent:lab_design()->edge,selected?1.65f:.8f);
    }
}
void lab_cad_render(LabApp *a){
    const LabProject *p=lab_project(a->editor);
    for(size_t i=0;i<lab_cad_cache_count(a->cad);i++){
        const LabEvaluatedFeature *f=lab_cad_cache_at(a->cad,i);const LabComponent *display=lab_component(p,f->part,LAB_DISPLAY);if(!display||!display->value.display.visible)continue;LabMatrix matrix=lab_entity_matrix(p,f->part);
        if(!a->sketch_mode&&f->terminal&&f->body_count&&!f->status.code){const LabCadMesh *m;LabResult r=lab_cad_mesh(a->cad,f->id,a->quality,&m);if(r.code){lab_app_status(a,r);continue;}
            LabColor color=lab_design()->solid;
            for(unsigned k=0;k<3;k++){float *v=k==0?&color.r:k==1?&color.g:&color.b;*v=.6f**v+.4f*(float)display->value.display.color[k];}
            LabMeasurements measure;if(!lab_cad_measure(a->cad,f->part,&measure).code)lab_render_shadow(&a->canvas,&a->camera,a->viewport,lab_matrix_point(matrix,measure.minimum),lab_matrix_point(matrix,measure.maximum));
            for(size_t j=0;j<m->count;j++){const LabTriangle *t=&m->triangles[j];LabVec3 v[3]={lab_matrix_point(matrix,t->a),lab_matrix_point(matrix,t->b),lab_matrix_point(matrix,t->c)};
                if(a->view_mode!=2)lab_render_triangle(&a->canvas,&a->camera,a->viewport,v[0],v[1],v[2],color);
                if(a->view_mode)for(unsigned k=0;k<3;k++)lab_render_line(&a->canvas,&a->camera,a->viewport,v[k],v[(k+1)%3],f->part==a->selected?ui_orange:ui_muted,1);
            }
            if(a->view_mode!=2)lab_render_edges(&a->canvas,&a->camera,a->viewport,m,matrix,f->part==a->selected?lab_design()->accent:f->part==a->hovered_part?lab_design()->text:lab_design()->edge,f->part==a->selected?1.65f:f->part==a->hovered_part?1.25f:.8f);
        }
        if(lab_feature(p,f->id)->type==LAB_FEATURE_SKETCH && ((a->sketch_mode&&f->id==a->selected_feature)||(!a->sketch_mode&&f->id==a->selected_feature))){
            SegmentContext context={.a=a,.sketch=&f->sketch,.matrix=a->sketch_mode?lab_identity():matrix};
            if(a->sketch_mode){double grid=pow(10,floor(log10(a->camera.distance/4)));for(int k=-20;k<=20;k++){lab_render_line(&a->canvas,&a->camera,a->viewport,world(&context,(LabVec2){k*grid,-20*grid}),world(&context,(LabVec2){k*grid,20*grid}),lab_design()->grid_minor,1);lab_render_line(&a->canvas,&a->camera,a->viewport,world(&context,(LabVec2){-20*grid,k*grid}),world(&context,(LabVec2){20*grid,k*grid}),lab_design()->grid_minor,1);}}
            if(a->sketch_mode){double extent=a->camera.distance;lab_render_line(&a->canvas,&a->camera,a->viewport,world(&context,(LabVec2){-extent,0}),world(&context,(LabVec2){extent,0}),lab_design()->axis[0],1.2f);lab_render_line(&a->canvas,&a->camera,a->viewport,world(&context,(LabVec2){0,-extent}),world(&context,(LabVec2){0,extent}),lab_design()->axis[1],1.2f);}
            segments(&f->sketch,draw_segment,&context);
            if(a->sketch_mode&&a->draw_stage){
                LabVec2 q=sketch_point(a,&f->sketch,a->ui.mouse_x,a->ui.mouse_y),p0=a->draw_start;
                if(a->sketch_tool==3){LabVec2 corners[4]={p0,{q.x,p0.y},q,{p0.x,q.y}};for(unsigned k=0;k<4;k++)lab_render_line(&a->canvas,&a->camera,a->viewport,world(&context,corners[k]),world(&context,corners[(k+1)%4]),ui_orange,1);}
                else if(a->sketch_tool==4){double radius=hypot(q.x-p0.x,q.y-p0.y);for(unsigned k=0;k<48;k++){double aa=2*LAB_PI*k/48,bb=2*LAB_PI*(k+1)/48;lab_render_line(&a->canvas,&a->camera,a->viewport,world(&context,(LabVec2){p0.x+radius*cos(aa),p0.y+radius*sin(aa)}),world(&context,(LabVec2){p0.x+radius*cos(bb),p0.y+radius*sin(bb)}),ui_orange,1);}}
                else lab_render_line(&a->canvas,&a->camera,a->viewport,world(&context,p0),world(&context,q),ui_orange,1);
            }
        }
    }
    for(unsigned k=0;k<3;k++){
        LabVec3 o,end;if(!gizmo_points(a,k,&o,&end))continue;double sx,sy;bool hover=lab_camera_project(&a->camera,a->viewport,end,&sx,&sy)&&hypot(sx-a->ui.mouse_x,sy-a->ui.mouse_y)<14;
        LabColor color=lab_design()->axis[k];if(hover||a->gizmo_axis==(int)k)color=lab_design()->text;
        LabVec3 axis=lab_normalize(lab_sub(end,o)),base=lab_sub(end,lab_mul(axis,a->camera.distance*.018)),u=lab_normalize(lab_cross(axis,fabs(axis.z)<.8?lab_vec(0,0,1):lab_vec(1,0,0))),v=lab_cross(axis,u);double radius=a->camera.distance*.006;
        lab_render_line(&a->canvas,&a->camera,a->viewport,o,base,color,a->gizmo_axis==(int)k?4:2);
        for(unsigned j=0;j<12;j++){double aa=j*2*LAB_PI/12,bb=(j+1)*2*LAB_PI/12;LabVec3 p0=lab_add(base,lab_mul(lab_add(lab_mul(u,cos(aa)),lab_mul(v,sin(aa))),radius)),p1=lab_add(base,lab_mul(lab_add(lab_mul(u,cos(bb)),lab_mul(v,sin(bb))),radius));lab_render_triangle(&a->canvas,&a->camera,a->viewport,p0,p1,end,color);}
    }
    if(a->measure_count==2)lab_render_line(&a->canvas,&a->camera,a->viewport,a->measured[0],a->measured[1],ui_orange,3);
    a->canvas.world_count=a->canvas.count;
}
static LabVec2 sketch_point(LabApp *a,const LabSolvedSketch *s,float x,float y){
    LabVec3 o,d;lab_camera_ray(&a->camera,a->viewport,x,y,&o,&d);LabVec3 normal=lab_plane_point(s->plane,0,0,0,1);double t=(s->offset-lab_dot(o,normal))/lab_dot(d,normal);LabVec3 p=lab_add(o,lab_mul(d,t));LabVec2 result=s->plane==LAB_XY?(LabVec2){p.x,p.y}:s->plane==LAB_XZ?(LabVec2){p.x,p.z}:(LabVec2){p.y,p.z};
    double snap=pow(10,floor(log10(a->camera.distance/4)))/10;result.x=round(result.x/snap)*snap;result.y=round(result.y/snap)*snap;
    double threshold=a->camera.distance*.008;
    for(size_t i=0;i<s->count;i++){const LabSolvedElement *e=&s->elements[i];LabVec2 pts[3]={{e->value[0],e->value[1]}};unsigned n=1;if(e->definition.type==LAB_SKETCH_LINE){pts[1]=(LabVec2){e->value[2],e->value[3]};pts[2]=(LabVec2){(pts[0].x+pts[1].x)/2,(pts[0].y+pts[1].y)/2};n=3;}for(unsigned j=0;j<n;j++){double dist=hypot(result.x-pts[j].x,result.y-pts[j].y);if(dist<threshold){result=pts[j];threshold=dist;}}}
    return result;
}
static LabId add_element(LabApp *a,LabElementType type,const double *values){LabCommand c={.kind=LAB_ADD_ELEMENT,.element={.sketch=a->selected_feature,.type=type}};unsigned n=lab_element_value_count(type);c.element.fixed_mask=(1u<<n)-1;for(unsigned k=0;k<n;k++){double shown=values[k]*(lab_element_value_kind(type,k)==LAB_LENGTH?1000:180/LAB_PI);if(shown==0)shown=0; /* never "-0 mm" (L13) */snprintf(c.element.expression[k],LAB_EXPR_CAP,"%.12g %s",shown,lab_element_value_kind(type,k)==LAB_LENGTH?"mm":"deg");}LabResult r=apply(a,c);if(!r.code)a->selected_element=r.id;return r.code?0:r.id;}
bool lab_cad_event(LabApp *a,const LabEvent *event){
    if(event->kind==LAB_EVENT_KEY&&!a->ui.focus){if(event->key==LAB_KEY_ESCAPE){a->draw_stage=0;a->polygon_count=0;return true;}if(event->key==LAB_KEY_DELETE){delete_selected(a);return true;}}
    if(a->gizmo_axis>=0){
        if(event->kind==LAB_EVENT_MOVE){LabTransform t=a->gizmo_start;double delta=((event->x-a->gizmo_px)*a->draw_start.x+(event->y-a->gizmo_py)*a->draw_start.y)*a->gizmo_scale;t.position[a->gizmo_axis]+=delta;apply(a,(LabCommand){.kind=LAB_SET_TRANSFORM,.id=a->selected,.transform=t});return true;}
        if(event->kind==LAB_EVENT_UP||event->kind==LAB_EVENT_BLUR){lab_app_status(a,event->kind==LAB_EVENT_BLUR?lab_rollback(a->editor):lab_commit(a->editor));a->gizmo_axis=-1;return true;}
    }
    bool hovering=event->kind==LAB_EVENT_MOVE&&a->drag_button<0&&!a->sketch_mode;
    if((!hovering&&(event->kind!=LAB_EVENT_DOWN||event->button!=0))||!lab_contains(a->viewport,event->x,event->y))return false;
    if(!hovering)lab_ui_clear_focus(&a->ui);
    if(a->sketch_mode){
        const LabEvaluatedFeature *f=lab_cad_feature(a->cad,a->selected_feature);if(!f)return true;const LabSolvedSketch *s=&f->sketch;
        if(a->measure_mode){LabVec2 pt=sketch_point(a,s,event->x,event->y);if(a->measure_count==2)a->measure_count=0;a->measured[a->measure_count++]=lab_plane_point(s->plane,s->offset,pt.x,pt.y,0);return true;}
        if(a->sketch_tool==0){SegmentContext c={.a=a,.sketch=s,.matrix=lab_identity(),.x=event->x,.y=event->y,.nearest=12};segments(s,pick_segment,&c);a->selected_element=c.hit;a->selected_constraint=0;return true;}
        LabVec2 p=sketch_point(a,s,event->x,event->y);double values[6]={p.x,p.y};
        if(a->sketch_tool==1){add_element(a,LAB_SKETCH_POINT,values);return true;}
        if(a->sketch_tool==6){if(a->polygon_count<LAB_POLYGON_POINTS){LabId id=add_element(a,LAB_SKETCH_POINT,values);if(id)a->polygon_points[a->polygon_count++]=id;}return true;}
        if(!a->draw_stage){a->draw_start=p;a->draw_stage=1;return true;}
        values[0]=a->draw_start.x;values[1]=a->draw_start.y;
        if(a->sketch_tool==2){values[2]=p.x;values[3]=p.y;add_element(a,LAB_SKETCH_LINE,values);}
        if(a->sketch_tool==3){values[0]=fmin(values[0],p.x);values[1]=fmin(values[1],p.y);values[2]=fabs(p.x-a->draw_start.x);values[3]=fabs(p.y-a->draw_start.y);add_element(a,LAB_SKETCH_RECTANGLE,values);}
        if(a->sketch_tool==4){values[2]=hypot(p.x-values[0],p.y-values[1]);add_element(a,LAB_SKETCH_CIRCLE,values);}
        if(a->sketch_tool==5){if(a->draw_stage==1){a->draw_second=p;a->draw_stage=2;return true;}values[2]=hypot(a->draw_second.x-values[0],a->draw_second.y-values[1]);values[3]=atan2(a->draw_second.y-values[1],a->draw_second.x-values[0]);values[4]=fmod(atan2(p.y-values[1],p.x-values[0])-values[3]+2*LAB_PI,2*LAB_PI);add_element(a,LAB_SKETCH_ARC,values);}
        a->draw_stage=0;return true;
    }
    for(unsigned k=0;!hovering&&!a->measure_mode&&k<3;k++){LabVec3 o,end;double x,y,ox,oy;if(!gizmo_points(a,k,&o,&end)||!lab_camera_project(&a->camera,a->viewport,end,&x,&y)||!lab_camera_project(&a->camera,a->viewport,o,&ox,&oy))continue;if(hypot(event->x-x,event->y-y)<12){LabResult r=lab_begin(a->editor);if(r.code){lab_app_status(a,r);return true;}a->gizmo_axis=(int)k;a->gizmo_start=lab_component(lab_project(a->editor),a->selected,LAB_TRANSFORM)->value.transform;a->gizmo_px=event->x;a->gizmo_py=event->y;double length=hypot(x-ox,y-oy);a->draw_start=(LabVec2){(x-ox)/length,(y-oy)/length};a->gizmo_scale=a->camera.distance*.18/length;const LabEntity *entity=lab_entity(lab_project(a->editor),a->selected);LabMatrix parent=lab_entity_matrix(lab_project(a->editor),entity->parent);LabVec3 axis_vector=lab_vec(k==0?1:0,k==1?1:0,k==2?1:0);LabVec3 transformed=lab_sub(lab_matrix_point(parent,axis_vector),lab_matrix_point(parent,lab_vec(0,0,0)));a->gizmo_scale/=sqrt(lab_dot(transformed,transformed));return true;}}
    LabVec3 origin,direction;lab_camera_ray(&a->camera,a->viewport,event->x,event->y,&origin,&direction);double nearest=INFINITY;LabReference ref={0};
    for(size_t i=0;i<lab_cad_cache_count(a->cad);i++){const LabEvaluatedFeature *f=lab_cad_cache_at(a->cad,i);if(!f->terminal||!f->body_count||f->status.code)continue;const LabComponent *display=lab_component(lab_project(a->editor),f->part,LAB_DISPLAY);if(!display||!display->value.display.visible)continue;const LabCadMesh *mesh;if(lab_cad_mesh(a->cad,f->id,a->quality,&mesh).code)continue;LabMatrix matrix=lab_entity_matrix(lab_project(a->editor),f->part);
        for(size_t j=0;j<mesh->count;j++){LabTriangle t=mesh->triangles[j];t.a=lab_matrix_point(matrix,t.a);t.b=lab_matrix_point(matrix,t.b);t.c=lab_matrix_point(matrix,t.c);LabCadMesh one={.triangles=&t,.count=1};double distance;LabReference hit;if(lab_cad_ray(&one,origin,direction,&distance,&hit)&&distance<nearest){nearest=distance;ref=hit;}}}
    if(hovering){a->hovered_part=ref.part;return false;}
    if(a->measure_mode){if(ref.feature){if(a->measure_count==2)a->measure_count=0;
        /* the point of a click is only as good as the pointer (a float pixel through the projection): it snaps to the kernel's own vertex within a few pixels, and the distance is then read from the core (24B-D2) */
        LabVec3 hit=lab_add(origin,lab_mul(direction,nearest));a->measured[a->measure_count]=hit;LabSnap snap;
        if(!lab_cad_snap(lab_project(a->editor),a->cad,hit,lab_app_pixel_radius(a,hit,8),&snap).code&&snap.kind!=LAB_SNAP_NONE)a->measured[a->measure_count]=snap.point;
        a->measure_count++;}return true;}
    if(ref.feature){a->selected=ref.part;select_feature(a,ref.feature);a->picked_surface=ref;}else {a->selected=lab_pick(lab_project(a->editor),origin,direction);select_feature(a,0);a->picked_surface=(LabReference){0};}
    return true;
}

/* The Model chapter (src/app/model.c) drives the same editing operations. */
LabResult lab_cad_apply(LabApp *a,LabCommand c){return apply(a,c);}
void lab_cad_select_feature(LabApp *a,LabId id){select_feature(a,id);}
void lab_cad_edit_sketch(LabApp *a,LabId id,bool is_new){edit_sketch(a,id,is_new);}
void lab_cad_finish_sketch(LabApp *a,bool commit){finish_sketch(a,commit);}
void lab_cad_create_feature(LabApp *a,LabFeatureType type){create_feature(a,type);}
void lab_cad_delete_selected(LabApp *a){delete_selected(a);}
void lab_cad_add_constraint(LabApp *a){add_constraint(a);}
bool lab_cad_gizmo_point(LabApp *a,unsigned axis,LabVec3 *origin,LabVec3 *end){return gizmo_points(a,axis,origin,end);}
void lab_cad_new_part(LabApp *a){new_part(a);}
