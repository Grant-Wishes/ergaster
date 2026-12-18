#include "../app/app.h"
#include <math.h>
#include <stdio.h>
#include <string.h>
static void check(LabApp *a,bool value,const char *message){a->acceptance_checks++;if(!value){fprintf(stderr,"FAIL CAD acceptance frame %u: %s [%s]\n",a->frames,message,a->status);a->failed=true;}}
static void click(LabApp *a,float x,float y){lab_app_event(a,&(LabEvent){.kind=LAB_EVENT_DOWN,.button=0,.x=x,.y=y});lab_app_event(a,&(LabEvent){.kind=LAB_EVENT_UP,.button=0,.x=x,.y=y});}
static void type(LabApp *a,const char *s){lab_app_event(a,&(LabEvent){.kind=LAB_EVENT_KEY,.key='A',.ctrl=true});for(;*s;s++)lab_app_event(a,&(LabEvent){.kind=LAB_EVENT_TEXT,.character=(unsigned char)*s});lab_app_event(a,&(LabEvent){.kind=LAB_EVENT_KEY,.key=LAB_KEY_ENTER});}
static void console(LabApp *a,const char *s){a->ui.focus=200;type(a,s);}
static void point(LabApp *a,LabVec3 p){double x,y;check(a,lab_camera_project(&a->camera,a->viewport,p,&x,&y),"project sketch/solid point");click(a,(float)x,(float)y);}
static bool volume(LabApp *a,LabId part,double expected){LabMeasurements m;return !lab_cad_measure(a->cad,part,&m).code && fabs(m.volume-expected)<expected*1e-9;}
/* The Model chapter is driven through the controls the user sees (found by label or field id in the registry of the frame), never by a coordinate. */
static bool retry;static unsigned step,waited;
static void ctl(LabApp *a,const char *label){if(!lab_acceptance_try(a,label,0))retry=true;}
static void fld(LabApp *a,unsigned id){if(!lab_acceptance_try(a,NULL,id))retry=true;}
/* A step runs once per frame; one whose control is not drawn yet (it appears because of the previous step) is repeated on the next frame, at most 30 times. */
static void tick(LabApp *a);
void lab_cad_acceptance_tick(LabApp *a){
    if(!a->frames){step=waited=0;}
    /* A tiling window manager resizes a new window a few frames after it opened (OmniWM: 1440 x 900 became 954 x 1013 at frame 2, 3 or 5, a different one every run). The controls
       found in the registry are those of the previous frame, at the old size: a click at them then lands on something else (the run failed at frame 2, 7 or 9 depending on when the
       resize came). Nothing is done in a frame whose size is not the previous frame's; the step runs in the next one, whose registry was drawn at the new size. */
    if(lab_acceptance_resizing(a))return;
    retry=false;tick(a);
    if(retry){if(++waited>30){fprintf(stderr,"FAIL CAD acceptance step %u: a control never appeared [%s]\n",step,a->status);a->failed=true;}}
    else{waited=0;step++;}
}
static void tick(LabApp *a){
    const LabProject *p=lab_project(a->editor);
    switch(step){
    /* UI-4: a person starts on the two-pane screen; the chapters are its advanced view. The old flow is reached as a person reaches it: ⋯ → ADVANCED → Model. */
    case 0:lab_app_open_simple(a);check(a,lab_readable_active(a),"the two-pane screen");break;
    case 1:ctl(a,"More");break;
    case 2:ctl(a,"Model");break;
    case 3:check(a,!a->simple&&lab_model_active(a),"⋯ → Advanced → Model opens the Model chapter");check(a,!lab_entity_count(p),"blank CAD workspace");break;
    case 4:ctl(a,"New part");break;
    case 5:check(a,a->selected==1,"New part button");ctl(a,"Details");break;
    case 6:fld(a,410);break;
    case 7:type(a,"Motor Mount");break;
    case 8:check(a,!strcmp(lab_entity(p,1)->name,"Motor Mount"),"Part inspector name");console(a,"param.set 1 width length \"80 mm\"");break;
    case 9:ctl(a,"Sketch");break;
    case 10:check(a,a->sketch_mode&&a->camera.orthographic&&a->selected_feature==3,"New Sketch opens aligned transactional edit mode");point(a,lab_vec(0,0,0));break;
    case 11:point(a,lab_vec(.08,.05,0));break;
    case 12:check(a,lab_element(p,4)&&lab_element(p,4)->type==LAB_SKETCH_RECTANGLE,"rectangle drawing");fld(a,422);break;
    case 13:type(a,"width");break;
    case 14:check(a,!strcmp(lab_element(p,4)->expression[2],"width"),"rectangle dimension binds named parameter through inspector");ctl(a,"Circle");break;
    case 15:point(a,lab_vec(.02,.025,0));break;
    case 16:point(a,lab_vec(.023,.025,0));break;
    case 17:check(a,lab_element(p,5)!=NULL,"circle drawing");fld(a,422);break;
    case 18:type(a,"2.5 mm");break;
    case 19:point(a,lab_vec(.06,.025,0));break;
    case 20:point(a,lab_vec(.063,.025,0));break;
    case 21:fld(a,422);break;
    case 22:type(a,"2.5 mm");break;
    case 23:ctl(a,"Diameter");break;
    case 24:check(a,lab_constraint_count(p)==1,"persistent diameter constraint from inspector");ctl(a,"Finish");break;
    case 25:check(a,!a->sketch_mode&&!lab_in_transaction(a->editor),"Finish Sketch commits grouped creation");ctl(a,"Extrude");break;
    case 26:check(a,a->selected_feature==8&&volume(a,1,(.08*.05-2*LAB_PI*.0025*.0025)*.008),"Extrude button and analytic hole volume");point(a,lab_vec(.01,.01,.008));break;
    case 27:check(a,a->selected==1&&a->selected_feature==8&&a->picked_surface.generator==8,"viewport/tree/inspector semantic selection");fld(a,401);break;
    case 28:type(a,"10 mm");break;
    case 29:check(a,volume(a,1,(.08*.05-2*LAB_PI*.0025*.0025)*.01),"unit-aware feature inspector dimension");console(a,"begin");break;
    case 30:console(a,"param.set 1 width length \"100 mm\"");break;
    case 31:console(a,"feature.set 8 0 \"8 mm\"");break;
    case 32:console(a,"commit");break;
    case 33:check(a,volume(a,1,(.1*.05-2*LAB_PI*.0025*.0025)*.008),"console transaction reevaluates plate");lab_acceptance_control(a,"Undo",0);break;
    case 34:check(a,volume(a,1,(.08*.05-2*LAB_PI*.0025*.0025)*.01),"atomic CAD transaction undo");lab_acceptance_control(a,"Redo",0);break;
    case 35:check(a,volume(a,1,(.1*.05-2*LAB_PI*.0025*.0025)*.008),"CAD transaction redo");ctl(a,"Add to the model");break;
    case 36:ctl(a,"Part");break;
    case 37:check(a,a->selected==9,"second Part");fld(a,410);break;
    case 38:type(a,"Turned shaft");break;
    case 39:ctl(a,"XY");break;
    case 40:ctl(a,"Sketch");break;
    case 41:check(a,a->sketch_mode&&a->camera.plane==LAB_XZ,"XZ sketch mode");point(a,lab_vec(0,0,0));break;
    case 42:point(a,lab_vec(.01,0,.04));break;
    case 43:ctl(a,"Finish");break;
    case 44:ctl(a,"Revolve");break;
    case 45:check(a,volume(a,9,LAB_PI*.01*.01*.04),"Revolve button analytic shaft");console(a,"entity.move 9 0.14 0 0");break;
    case 46:console(a,"feature.linear 8 X \"2\" \"120 mm\" \"Plate pair\"");break;
    case 47:check(a,volume(a,1,2*(.1*.05-2*LAB_PI*.0025*.0025)*.008),"parametric pattern");console(a,"cad.inspect 1");break;
    case 48:check(a,!a->status_error,"console inspection");snprintf(a->path,sizeof a->path,"build/cad-acceptance.lab");lab_acceptance_control(a,"Save",0);break;
    case 49:check(a,!a->status_error,"save v2");lab_agent_ui_destroy(a);lab_editor_destroy(a->editor);a->editor=lab_editor_create();if(a->editor)a->saved_serial=lab_editor_content_serial(a->editor);if(a->editor)check(a,lab_agent_ui_init(a),"recreate agent host after project close");lab_cad_cache_destroy(a->cad);a->cad=lab_cad_cache_create();check(a,a->editor&&a->cad,"close project/editor cache");break;
    case 50:lab_acceptance_control(a,"Reload",0);break;
    case 51:check(a,lab_entity(p,1)&&!strcmp(lab_entity(p,1)->name,"Motor Mount")&&lab_feature(p,8)&&lab_element(p,5)&&lab_parameter(p,2),"reload stable IDs names features parameters");check(a,volume(a,9,LAB_PI*.01*.01*.04),"reloaded analytic geometry");console(a,"stl.export 1 \"build/cad-acceptance.stl\" 1 1000");break;
    case 52:check(a,!a->status_error,"STL export through console");a->quality=0;ctl(a,"Motor Mount");break;
    case 53:check(a,a->selected==1,"Part tree selection");break;
    case 54:check(a,volume(a,1,2*(.1*.05-2*LAB_PI*.0025*.0025)*.008),"measurements independent of quality");a->view_mode=1;break;
    case 55:{LabVec3 o=lab_vec(0,0,0),end=lab_vec(a->camera.distance*.18,0,0);double x,y,ox,oy;check(a,lab_camera_project(&a->camera,a->viewport,end,&x,&y)&&lab_camera_project(&a->camera,a->viewport,o,&ox,&oy),"project gizmo");lab_app_event(a,&(LabEvent){.kind=LAB_EVENT_DOWN,.button=0,.x=(float)x,.y=(float)y});lab_app_event(a,&(LabEvent){.kind=LAB_EVENT_MOVE,.x=(float)(x+20),.y=(float)y});lab_app_event(a,&(LabEvent){.kind=LAB_EVENT_UP,.button=0,.x=(float)(x+20),.y=(float)y});break;}
    case 56:check(a,lab_component(p,1,LAB_TRANSFORM)->value.transform.position[0]!=0&&!lab_in_transaction(a->editor),"translation gizmo commits command transaction");lab_acceptance_control(a,"Undo",0);break;
    case 57:check(a,lab_component(p,1,LAB_TRANSFORM)->value.transform.position[0]==0,"gizmo undo");ctl(a,"Measure");break;
    case 58:point(a,lab_vec(.01,.01,.008));break;
    case 59:point(a,lab_vec(.03,.01,.008));break;
    case 60:check(a,a->measure_count==2&&fabs(sqrt(lab_dot(lab_sub(a->measured[1],a->measured[0]),lab_sub(a->measured[1],a->measured[0])))-.02)<1e-6,"viewport distance and point coordinates");break;
    case 61:check(a,a->model!=NULL&&lab_model_active(a),"the Model chapter is the surface under test");break;
    case 65:check(a,!lab_validate(p).code,"final CAD invariants");check(a,a->canvas.world_count>1000&&!a->canvas.overflow,"native renderer has CAD geometry");a->quit=true;break;
    default:break;
    }
}
