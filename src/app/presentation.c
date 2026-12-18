#include "../app/app.h"
#include <math.h>
static const LabWorkspacePresentation workspaces[]={
    {"Build","Parts, sketches and features",LAB_ICON_PART},{"Simulate","Motion and coupled systems",LAB_ICON_PLAY},
    {"Analyze","Experiments and measurements",LAB_ICON_CHART},{"Wire","Circuits and connections",LAB_ICON_WIRE},
    {"Code","Controller logic and I/O",LAB_ICON_CODE},{"Assistant","Delegate work and review proposals",LAB_ICON_AGENT}};
const LabWorkspacePresentation *lab_workspace_presentation(LabWorkspace w){return &workspaces[w<=LAB_WORKSPACE_AGENT?w:LAB_WORKSPACE_BUILD];}
void lab_app_switch_workspace(LabApp *a,LabWorkspace w){
    if(w>LAB_WORKSPACE_AGENT||a->sketch_mode)return;
    a->workspace=w;
    if(w==LAB_WORKSPACE_ANALYZE)lab_app_load_runs(a);
    if(w==LAB_WORKSPACE_WIRE&&a->selected){a->electrical_selected=0;a->net_selected=0;const LabProject *p=lab_project(a->editor);for(size_t i=0;i<lab_device_count(p);i++)if(lab_device_at(p,i)->entity==a->selected){a->electrical_selected=lab_device_at(p,i)->id;break;}}
    lab_ui_clear_focus(&a->ui);a->tree_scroll=0;a->inspector_scroll=0;a->ui.text_scroll=0;
}
void lab_app_frame_selection(LabApp *a,bool all){
    if(a->sketch_mode){const LabEvaluatedFeature *f=lab_cad_feature(a->cad,a->selected_feature);if(f&&f->profile.count){const LabProfile *p=&f->profile;double aspect=a->viewport.w/fmax(1,a->viewport.h);a->camera.target=lab_plane_point(p->plane,p->offset,(p->minimum.x+p->maximum.x)*.5,(p->minimum.y+p->maximum.y)*.5,0);a->camera.distance=fmax(.01,1.5*fmax((p->maximum.x-p->minimum.x)/fmax(.1,aspect),p->maximum.y-p->minimum.y)/(2*tan(.45)));}return;}

    LabVec3 low={INFINITY,INFINITY,INFINITY},high={-INFINITY,-INFINITY,-INFINITY};bool found=false;const LabProject *p=lab_project(a->editor);
    for(size_t i=0;i<lab_entity_count(p);i++){
        const LabEntity *e=lab_entity_at(p,i);if(!all&&e->id!=a->selected)continue;const LabComponent *display=lab_component(p,e->id,LAB_DISPLAY);if(display&&!display->value.display.visible)continue;
        LabMeasurements m;if(lab_cad_measure(a->cad,e->id,&m).code||!m.bodies)continue;LabMatrix matrix=lab_entity_matrix(p,e->id);
        for(unsigned k=0;k<8;k++){LabVec3 v=lab_matrix_point(matrix,lab_vec(k&1?m.maximum.x:m.minimum.x,k&2?m.maximum.y:m.minimum.y,k&4?m.maximum.z:m.minimum.z));low.x=fmin(low.x,v.x);low.y=fmin(low.y,v.y);low.z=fmin(low.z,v.z);high.x=fmax(high.x,v.x);high.y=fmax(high.y,v.y);high.z=fmax(high.z,v.z);found=true;}
    }
    if(found){a->camera.target=lab_mul(lab_add(low,high),.5);LabVec3 diagonal=lab_sub(high,low);a->camera.distance=fmax(.01,1.6*sqrt(lab_dot(diagonal,diagonal)));}
}
void lab_app_standard_view(LabApp *a,unsigned view){
    if(view>6||a->sketch_mode)return;
    const double yaw[]={-LAB_PI/2,LAB_PI/2,LAB_PI,0,-LAB_PI/2,-LAB_PI/2,-LAB_PI/3};const double pitch[]={0,0,0,0,LAB_PI/2-.00001,-LAB_PI/2+.00001,.62};
    a->standard_view=view;a->camera.yaw=yaw[view];a->camera.pitch=pitch[view];a->camera.orthographic=true;a->camera.free_ortho=true;
}

LabRect lab_workspace_rect(float width,LabWorkspace workspace){const LabWorkspace order[]={LAB_WORKSPACE_BUILD,LAB_WORKSPACE_WIRE,LAB_WORKSPACE_CODE,LAB_WORKSPACE_SIMULATE,LAB_WORKSPACE_ANALYZE,LAB_WORKSPACE_AGENT};unsigned index=0;for(unsigned i=0;i<6;i++)if(order[i]==workspace)index=i;return lab_layout_cell((LabRect){294,6,fminf(600,fmaxf(0,width-478)),32},index,6,4);}
LabRect lab_global_action_rect(unsigned action){return (LabRect){128+action*31,6,28,32};}
/* The size, in metres of the model, of `pixels` screen pixels at a point: the radius the core snaps a picked point within. */
double lab_app_pixel_radius(const LabApp *a,LabVec3 at,double pixels){
    double x0,y0,x1,y1,best=0;if(!lab_camera_project(&a->camera,a->viewport,at,&x0,&y0))return pixels*1e-4;
    for(unsigned k=0;k<3;k++){LabVec3 d=lab_vec(k==0?1e-3:0,k==1?1e-3:0,k==2?1e-3:0);if(lab_camera_project(&a->camera,a->viewport,lab_add(at,d),&x1,&y1)){double px=hypot(x1-x0,y1-y0);if(px>best)best=px;}}
    return best>0?pixels*1e-3/best:pixels*1e-4;
}
