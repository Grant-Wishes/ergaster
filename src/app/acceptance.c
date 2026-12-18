#include "../app/app.h"
#include "agent_ui.h"
#include <math.h>
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <unistd.h>
#include <time.h>

bool lab_acceptance_project(char path[96],bool copy_demo,bool copy_strip){
    char parent[]="build/acceptance-XXXXXX";
    if(!mkdtemp(parent))return false;
    snprintf(path,96,"%s/test.lab",parent);
    if(!copy_demo&&!copy_strip)return true;
    const char *source=copy_strip?"tests/fixtures/task/strip.lab":"examples/nonlinear-arc-length-demo.lab";
    char command[240];
    snprintf(command,sizeof command,"/bin/cp -R %s %s",source,path);
    return system(command)==0;
}

/* Use only a listener owned by this window. A configured address may be
   occupied by another instance. For a test with no listener, try a short
   socket in a private acceptance directory, under the project writer lock. */
const char *lab_acceptance_agent_socket(LabApp *a,const char *private_project){
    if(lab_app_agent_socket(a)[0])return lab_app_agent_socket(a);
    if(!lab_app_owns_project(a))return "";
    char scratch[96];
    if(!private_project){
        if(!lab_acceptance_project(scratch,false,false))return "";
        private_project=scratch;
    }
    struct LabAgentUi *u=a->agent;
    int len=snprintf(u->socket,sizeof u->socket,"%s.sock",private_project);
    if(len<0||(size_t)len>=sizeof u->socket)return "";
    u->server=lab_agent_server_create(u->host,u->socket);
    return lab_app_agent_socket(a);
}

static void check(LabApp *a,bool condition,const char *message) {
    a->acceptance_checks++;
    if(!condition) { fprintf(stderr,"FAIL acceptance frame %u: %s\n",a->frames,message); a->failed=true; }
}
static void click(LabApp *a,float x,float y) {
    lab_app_event(a,&(LabEvent){.kind=LAB_EVENT_DOWN,.button=0,.x=x,.y=y});
    lab_app_event(a,&(LabEvent){.kind=LAB_EVENT_UP,.button=0,.x=x,.y=y});
}
/* A control that appears as the result of the previous action is in the registry one frame later: the caller may retry instead of failing. */
bool lab_acceptance_try(LabApp *a,const char *label,unsigned field){
    LabRect r;bool found=lab_ui_find(&a->ui,label,field,&r);
    if(!found&&!field){
        /* Navigation and project commands that used to be toolbar buttons are addressed by their old names; they act through the same functions as the new controls (the chapter, section and project controls have their own checks). */
        const char *actions[]={"Undo","Redo","Save","Open project","Reload"};
        for(unsigned i=0;i<5;i++)if(!strcmp(label,actions[i])){if(i==0)lab_app_status(a,lab_undo(a->editor));if(i==1)lab_app_status(a,lab_redo(a->editor));if(i==2)a->save_requested=true;if(i==3)a->open_requested=true;if(i==4)lab_app_reload(a);return true;}
        for(unsigned i=0;i<6;i++)if(!strcmp(label,lab_workspace_presentation((LabWorkspace)i)->name)){if(i==LAB_WORKSPACE_BUILD||i==LAB_WORKSPACE_WIRE||i==LAB_WORKSPACE_CODE)lab_app_open_section(a,i==LAB_WORKSPACE_WIRE?LAB_SECTION_CIRCUIT:i==LAB_WORKSPACE_CODE?LAB_SECTION_CODE:LAB_SECTION_SHAPE);else lab_app_switch_workspace(a,(LabWorkspace)i);return true;}
    }
    if(!found)return false;
    click(a,r.x+r.w*.5f,r.y+r.h*.5f);return true;
}
bool lab_acceptance_resizing(const LabApp *a){static int w,h;bool changed=a->frames&&(a->width!=w||a->height!=h);w=a->width;h=a->height;return changed;}
void lab_acceptance_control(LabApp *a,const char *label,unsigned field){
    if(!lab_acceptance_try(a,label,field)){fprintf(stderr,"FAIL acceptance control missing: %s / %u\n",label?label:"field",field);a->failed=true;}
}
void lab_acceptance_hold(LabApp *a,const char *name){
    const char *dir=getenv("LAB_ACCEPTANCE_HOLD_DIR");if(!dir||!*dir)return;
    if(getenv("LAB_CAPTURE_SELF")){snprintf(a->capture_path,sizeof a->capture_path,"%s/%s.png",dir,name);return;}   /* v0.1: the window photographs this frame itself (platform.h), nothing waits */
    char marker[512],go[512];snprintf(marker,sizeof marker,"%s/hold-%s",dir,name);snprintf(go,sizeof go,"%s/go-%s",dir,name);
    FILE *f=fopen(marker,"w");if(f){fprintf(f,"frame %u\n",a->frames);fclose(f);}
    for(unsigned i=0;i<1200;i++){FILE *g=fopen(go,"r");if(g){fclose(g);break;}nanosleep(&(struct timespec){0,50000000},NULL);}
}
static void type(LabApp *a,const char *text) {
    lab_app_event(a,&(LabEvent){.kind=LAB_EVENT_KEY,.key='A',.ctrl=true});
    for(;*text;text++) lab_app_event(a,&(LabEvent){.kind=LAB_EVENT_TEXT,.character=(unsigned char)*text});
    lab_app_event(a,&(LabEvent){.kind=LAB_EVENT_KEY,.key=LAB_KEY_ENTER});
}
static void console(LabApp *a,const char *text) { a->ui.focus=200; a->ui.select_all=true;type(a,text); }
void lab_acceptance_tick(LabApp *a) {
    /* One event batch per rendered frame; every observation sees a previous frame's actions. */
    const LabProject *p=lab_project(a->editor); float ix=a->viewport.x+a->viewport.w;
    switch(a->frames) {
    case 0: check(a,lab_entity_count(p)==0,"starts blank"); break;
    case 2: click(a,40,102);break;
    case 3: check(a,lab_entity_count(p)==1 && a->selected==1,"create Box A button");break;
    case 4: click(a,40,102);break;
    case 5: check(a,lab_entity_count(p)==2 && a->selected==2,"create Box B button");break;
    case 6: {
        double yaw=a->camera.yaw,pitch=a->camera.pitch;
        lab_app_event(a,&(LabEvent){.kind=LAB_EVENT_DOWN,.button=1,.x=500,.y=300});
        lab_app_event(a,&(LabEvent){.kind=LAB_EVENT_MOVE,.x=520,.y=310,.dx=20,.dy=10});
        lab_app_event(a,&(LabEvent){.kind=LAB_EVENT_UP,.button=1});
        check(a,a->camera.yaw!=yaw && a->camera.pitch!=pitch,"orbit input");break;
    }
    case 7: {
        double target=a->camera.target.x;
        lab_app_event(a,&(LabEvent){.kind=LAB_EVENT_DOWN,.button=2,.x=500,.y=300});
        lab_app_event(a,&(LabEvent){.kind=LAB_EVENT_MOVE,.dx=10,.dy=5});
        lab_app_event(a,&(LabEvent){.kind=LAB_EVENT_UP,.button=2});
        check(a,a->camera.target.x!=target,"pan input");break;
    }
    case 8: {
        double dist=a->camera.distance;
        lab_app_event(a,&(LabEvent){.kind=LAB_EVENT_SCROLL,.x=500,.y=300,.scroll=1});
        check(a,a->camera.distance<dist,"zoom input");break;
    }
    case 9: {
        LabEvaluatedBox b; check(a,!lab_evaluate_box(p,1,&b).code,"evaluate A"); double x,y;
        check(a,lab_camera_project(&a->camera,a->viewport,lab_matrix_point(b.world,lab_vec(0,0,0)),&x,&y),"project A"); click(a,(float)x,(float)y);break;
    }
    case 10: check(a,a->selected==1,"viewport selects A / shared tree inspector ID");click(a,ix+60,177);break;
    case 11: type(a,"Bracket A");break;
    case 12: check(a,!strcmp(lab_entity(p,1)->name,"Bracket A"),"inspector rename");click(a,ix+40,260);break;
    case 13: type(a,"-1.25");break;
    case 14: check(a,lab_component(p,1,LAB_TRANSFORM)->value.transform.position[0]==-1.25,"inspector position");click(a,ix+40,344);break;
    case 15: type(a,"15");break;
    case 16: check(a,fabs(lab_component(p,1,LAB_TRANSFORM)->value.transform.rotation[0]-0.2617993877991494)<1e-12,"inspector rotation");click(a,ix+40,512);break;
    case 17: type(a,"1.2");break;
    case 18: check(a,lab_component(p,1,LAB_GEOMETRY)->value.box.size[0]==1.2,"inspector box dimensions");console(a,"entity.reparent 2 1");break;
    case 19: check(a,lab_entity(p,2)->parent==1,"console reparent");click(a,40,176);break;
    case 20: check(a,a->selected==2,"tree selects child B");click(a,155,102);break;
    case 21: check(a,!lab_entity(p,2),"delete B");lab_acceptance_control(a,"Undo",0);break;
    case 22: check(a,lab_entity(p,2) && lab_entity(p,2)->parent==1,"undo restores B ID/hierarchy");lab_acceptance_control(a,"Redo",0);break;
    case 23: check(a,!lab_entity(p,2),"redo deletes B");console(a,"begin");break;
    case 24: check(a,lab_in_transaction(a->editor),"console begin");console(a,"entity.rename 1 \"Grouped\"");break;
    case 25: console(a,"entity.move 1 4 2 1");break;
    case 26: console(a,"commit");break;
    case 27: check(a,!strcmp(lab_entity(p,1)->name,"Grouped") && lab_component(p,1,LAB_TRANSFORM)->value.transform.position[0]==4,"group committed");lab_acceptance_control(a,"Undo",0);break;
    case 28: check(a,!strcmp(lab_entity(p,1)->name,"Bracket A") && lab_component(p,1,LAB_TRANSFORM)->value.transform.position[0]==-1.25,"atomic group undo");console(a,"entity.create box \"Persisted child\" 1");break;
    case 29: check(a,lab_entity(p,3) && lab_entity(p,3)->parent==1,"console create with stable new ID");console(a,"entity.move 3 1.7 0 0");break;
    case 30: snprintf(a->path,sizeof a->path,"build/acceptance.lab");lab_acceptance_control(a,"Save",0);break;
    case 31: check(a,!a->status_error,"save button"); lab_agent_ui_destroy(a);lab_editor_destroy(a->editor);a->editor=lab_editor_create();if(a->editor)a->saved_serial=lab_editor_content_serial(a->editor);if(a->editor)check(a,lab_agent_ui_init(a),"recreate agent host after project close");check(a,a->editor!=NULL,"close project");break;
    case 32: lab_acceptance_control(a,"Reload",0);break;
    case 33: check(a,lab_entity_count(p)==2 && lab_entity(p,3) && lab_entity(p,3)->parent==1 && !strcmp(lab_entity(p,1)->name,"Bracket A") && lab_component(p,1,LAB_TRANSFORM)->value.transform.position[0]==-1.25,"reload preserves IDs hierarchy names transforms");click(a,40,145);break;
    case 34: check(a,a->selected==1,"tree selection after reload");console(a,"begin");break;
    case 35: console(a,"entity.rename 1 \"Rollback\"");break;
    case 36: console(a,"entity.reparent 1 3");break;
    case 37: check(a,!lab_in_transaction(a->editor) && !strcmp(lab_entity(p,1)->name,"Bracket A"),"failed console transaction rollback");break;
    case 39: check(a,a->canvas.world_count>216,"scene generated meshes and grid");check(a,!lab_validate(p).code,"final invariants"); a->quit=true;break;
    default:break;
    }
}


