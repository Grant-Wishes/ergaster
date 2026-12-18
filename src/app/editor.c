#include "lab/platform.h"
#include "../app/app.h"
#include "results.h"
#include <ctype.h>
#include <inttypes.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <errno.h>
#include "readable_ui.h"

#define ui_text_color (lab_design()->text)
#define ui_muted (lab_design()->muted)
/* The status strip speaks plainly; the internal wording stays in the console log, which keeps the original message (L22). */
static const char *plain_status(const char *message){
    static const struct { const char *needle,*plain; } table[]={{"eigenpairs converged","Mode shapes computed"},{"runtime event applied","Done"},{"ordinary result","Result ready"},{"cpu reference execution","Computed on the CPU"},{"subspace","Computed"}};
    char lower[256];size_t n=0;for(;message[n]&&n+1<sizeof lower;n++)lower[n]=(char)tolower((unsigned char)message[n]);lower[n]=0;
    for(size_t i=0;i<sizeof table/sizeof *table;i++)if(strstr(lower,table[i].needle))return table[i].plain;
    return message;
}
void lab_app_status(LabApp *a,LabResult r) {
    if(!r.code&&!strcmp(r.message,"project saved")){a->saved_serial=lab_editor_content_serial(a->editor);if(a->quit_after_save)a->quit=true;}
    if(r.code){a->save_requested=false;a->quit_after_save=false;} /* Never hide a failed pending edit with a successful save. */
    a->log_scroll=0;
    snprintf(a->status,sizeof a->status,"%s: %s",lab_code_name(r.code),r.message);
    memmove(a->logs[0],a->logs[1],sizeof a->logs[0]*63); snprintf(a->logs[63],sizeof a->logs[63],"%.159s",a->status);
    lab_log(a->log,r.code?LAB_WARN:LAB_INFO,a->status);
    if(!r.code){
        if(!strcmp(r.message,"ok")||!strcmp(r.message,"stepped")||strstr(r.message,"definitions valid"))snprintf(a->status,sizeof a->status,"Ready");
        else snprintf(a->status,sizeof a->status,"%s",plain_status(r.message));
        if(a->status[0]>='a'&&a->status[0]<='z')a->status[0]-='a'-'A';
    }
    a->status_error=r.code!=LAB_OK;
}
static void command(LabApp *a,LabCommand c) { lab_app_status(a,lab_apply(a->editor,&c)); }
bool lab_app_init(LabApp *a,const char *path,bool acceptance) {
    *a=(LabApp){.camera=lab_camera_default(),.drag_button=-1,.acceptance=acceptance,.cad_mode=!acceptance,.show_construction=true,.gizmo_axis=-1,.quality=1,.simulation_speed=1,.thermal_auto=true,.thermal_min=293.15,.thermal_max=373.15,.overlays=1,.wire_zoom=1,.navigation_width=256,.inspector_width=344,.splitter=-1,.standard_view=6,.display_scale=1};
    lab_theme_set(lab_theme_load(),true);lab_text_size_set(lab_text_size_load());
    a->editor=lab_editor_create(); if(!a->editor) return false;
    if(!lab_canvas_init(&a->canvas,524288)) { lab_editor_destroy(a->editor); a->editor=NULL; return false; }
    a->cad=lab_cad_cache_create();if(!a->cad){lab_canvas_destroy(&a->canvas);lab_editor_destroy(a->editor);return false;}
    if(a->cad_mode){a->camera.distance=.22;a->camera.target=lab_vec(.04,.025,0);}
    strcpy(a->material_name,"Generic solid");strcpy(a->material_density,"1000");
    strcpy(a->parameter_name,"width");strcpy(a->parameter_expression,"80 mm");
    char logpath[LAB_PATH_CAP]; if(lab_state_path(logpath,sizeof logpath,"lab.log"))a->log=fopen(logpath,"a");
    if(!a->log) lab_log(stderr,LAB_WARN,"runtime log unavailable; editor remains usable");
    if(path){if(strlen(path)>=sizeof a->path){lab_app_destroy(a);return false;}strcpy(a->path,path);}
    else if(!lab_state_path(a->path,sizeof a->path,"project.lab")){lab_app_destroy(a);return false;}
    snprintf(a->status,sizeof a->status,"Ready - create a Part, then a Sketch. Dimensions accept mm and deg.");
    if(path) { LabResult r=lab_load(a->editor,path); lab_app_status(a,r); if(r.code) a->failed=true; }
    a->saved_serial=lab_editor_content_serial(a->editor);
    if(path&&!a->failed){lab_cad_update(a->cad,lab_project(a->editor));lab_app_frame_selection(a,true);}
    if(!lab_agent_ui_init(a)||!lab_shell_init(a)||!lab_hub_init(a)){lab_app_destroy(a);return false;}
    return true;
}
/* Called by the interactive launcher under the project writer lock. */
bool lab_app_restore_default(LabApp *a){
    struct stat st;
    if(lstat(a->path,&st)&&errno==ENOENT)return true;
    LabResult r=lab_load(a->editor,a->path);lab_app_status(a,r);
    if(r.code)return false;
    a->saved_serial=lab_editor_content_serial(a->editor);
    lab_hub_project_reloaded(a);lab_cad_update(a->cad,lab_project(a->editor));lab_app_frame_selection(a,true);
    return true;
}
void lab_app_destroy(LabApp *a) { free(a->clipboard_owned);a->clipboard_owned=NULL;lab_hub_destroy(a);lab_shell_destroy(a);lab_verification_destroy(a->numerical); lab_fluid_ui_destroy(a);lab_structural_ui_destroy(a); lab_agent_ui_destroy(a); lab_mechanics_destroy(a); lab_cad_cache_destroy(a->cad); lab_editor_destroy(a->editor); lab_canvas_destroy(&a->canvas); if(a->log) fclose(a->log); }
void lab_app_event(LabApp *a,const LabEvent *e) {
    lab_ui_event(&a->ui,e);
    /* The shell sees keys first (Find or ask); an open overlay then owns the press, the wheel and the keyboard: the cascades below must not see them. UP, MOVE and BLUR always pass. */
    if(lab_shell_event(a,e)||a->ui.consumed)return;
    if(lab_readable_event(a,e))return;
    if(lab_model_event(a,e)||lab_study_event(a,e)||lab_result_event(a,e)||lab_assistant_event(a,e))return;
    if(e->kind==LAB_EVENT_SCROLL&&a->numerical_visible&&a->numerical&&(a->workspace==LAB_WORKSPACE_SIMULATE||a->workspace==LAB_WORKSPACE_ANALYZE)&&lab_contains((LabRect){a->viewport.x+12,a->viewport.y+140,a->viewport.w-24,a->viewport.h-152},e->x,e->y)){a->numerical_scroll=fmaxf(0,fminf(a->numerical_overflow,a->numerical_scroll-e->scroll*30));return;}
    if(e->kind==LAB_EVENT_KEY&&!a->ui.focus){
        if(e->ctrl&&e->key=='L'){a->console_visible=true;a->ui.next_focus=200;return;}
        if(e->ctrl&&e->key=='O'){a->open_requested=true;return;}
        if(e->key=='F'){lab_app_frame_selection(a,e->shift);return;}
        if(e->key=='O'&&!a->sketch_mode){a->camera.orthographic=!a->camera.orthographic;a->camera.free_ortho=true;return;}
        if(e->key>='1'&&e->key<='7'&&!a->sketch_mode){lab_app_standard_view(a,(unsigned)(e->key-'1'));return;}
    }
    if(e->kind==LAB_EVENT_DOWN&&e->button==0&&e->y>44&&e->y<a->viewport.y+a->viewport.h&&!lab_readable_active(a)){   /* the two-pane screen has its own divider */
        if(fabsf(e->x-a->viewport.x)<4)a->splitter=0;
        else if(fabsf(e->x-a->viewport.x-a->viewport.w)<4)a->splitter=1;
    }
    if(a->splitter>=0){if(e->kind==LAB_EVENT_MOVE){{float k=lab_design()->t_body/14.f;if(!a->splitter)a->navigation_width=e->x/k;else a->inspector_width=(a->width-e->x)/k;}return;}if(e->kind==LAB_EVENT_UP||e->kind==LAB_EVENT_BLUR){a->splitter=-1;return;}}
    if(e->kind==LAB_EVENT_SCROLL&&lab_contains(a->ui.text_rect,e->x,e->y))return;
    /* Save is a project action even when an already-applied field retains
       keyboard focus. Pending field text still uses Enter/Tab to apply. */
    if(e->kind==LAB_EVENT_KEY && (e->action==LAB_ACTION_SAVE ||
       (!e->action && lab_shortcut(false,e->key,e->ctrl,false,e->shift)==LAB_ACTION_SAVE))) {
        /* Enter/Tab submits fields for the next UI frame. Save after those
           commands, including when Enter and Command-S arrive in one frame. */
        a->save_requested=true;
        return;
    }
    if(a->workspace==LAB_WORKSPACE_WIRE && lab_electrical_event(a,e)) return;
    if(lab_fluid_event(a,e))return;
    if(!lab_study_active(a)&&!lab_result_active(a)&&lab_structural_event(a,e))return;
    if((a->workspace==LAB_WORKSPACE_SIMULATE||a->workspace==LAB_WORKSPACE_ANALYZE) && lab_mechanics_event(a,e)) return;
    if(a->workspace==LAB_WORKSPACE_BUILD && a->cad_mode && !lab_readable_active(a) && lab_cad_event(a,e)) return;   /* the two-pane screen picks and orbits itself (readable_scene.c) */
    if(e->kind==LAB_EVENT_DOWN && lab_contains(a->viewport,e->x,e->y)) {
        if(e->button==0 && a->workspace==LAB_WORKSPACE_BUILD) {
            LabVec3 origin,direction; lab_camera_ray(&a->camera,a->viewport,e->x,e->y,&origin,&direction);
            a->selected=lab_pick(lab_project(a->editor),origin,direction); lab_ui_clear_focus(&a->ui);
        } else if(e->button!=0)a->drag_button=e->button;
    }
    if(e->kind==LAB_EVENT_UP || e->kind==LAB_EVENT_BLUR) a->drag_button=-1;
    if(e->kind==LAB_EVENT_MOVE) {
        if(a->drag_button==1 && !a->sketch_mode) lab_camera_orbit(&a->camera,e->dx,e->dy);
        if(a->drag_button==2) lab_camera_pan(&a->camera,e->dx,e->dy,a->viewport.h);
    }
    if(e->kind==LAB_EVENT_SCROLL) {
        if(lab_contains(a->viewport,e->x,e->y)) lab_camera_zoom(&a->camera,e->scroll);
        else if(e->x<a->viewport.x && e->y>100 && e->y<a->viewport.y+a->viewport.h) {
            a->tree_scroll-=(int)(e->scroll*3); int maximum=(int)(lab_entity_count(lab_project(a->editor))+lab_feature_count(lab_project(a->editor))+1);
            if(a->workspace==LAB_WORKSPACE_WIRE)maximum=(int)(lab_device_count(lab_project(a->editor))+lab_enet_count(lab_project(a->editor)));
            if(a->structural_panel&&!lab_study_active(a)&&!lab_result_active(a)&&(a->workspace==LAB_WORKSPACE_SIMULATE||a->workspace==LAB_WORKSPACE_ANALYZE))maximum=lab_structural_nav_rows(a);
            if(a->tree_scroll>maximum) a->tree_scroll=maximum;
            if(a->tree_scroll<0) a->tree_scroll=0;
        } else if(e->y>=a->viewport.y+a->viewport.h && e->y<a->height-70) {
            a->log_scroll+=(int)(e->scroll*3);
            if(a->log_scroll<0) a->log_scroll=0;
            if(a->log_scroll>61) a->log_scroll=61;
        } else if(e->x>a->viewport.x+a->viewport.w && e->y>110 && e->y<a->viewport.y+a->viewport.h) {
            a->inspector_scroll=fmaxf(0,fminf(20000,a->inspector_scroll-e->scroll*30));
        }
    }
    if(e->kind==LAB_EVENT_KEY && !a->ui.focus) {
        LabAction action=e->action?e->action:lab_shortcut(false,e->key,e->ctrl,false,e->shift);
        if(action==LAB_ACTION_UNDO){lab_app_status(a,lab_undo(a->editor));lab_readable_attribute(a,"undo","Undo (⌘Z outside the text)");}
        if(action==LAB_ACTION_REDO){lab_app_status(a,lab_redo(a->editor));lab_readable_attribute(a,"redo","Redo (⇧⌘Z outside the text)");}
        if(e->key==LAB_KEY_DELETE && a->selected && !a->cad_mode) command(a,(LabCommand){.kind=LAB_DELETE,.id=a->selected});
    }
}
static void create_box(LabApp *a) {
    LabCommand c={.kind=LAB_CREATE,.entity_type=LAB_PART,.box={{1,1,1}}};
    snprintf(c.name,sizeof c.name,"Box %" PRIu64,lab_next_id(lab_project(a->editor)));
    LabResult r=lab_begin(a->editor); if(r.code) { lab_app_status(a,r); return; }
    r=lab_apply(a->editor,&c);
    if(!r.code) {
        LabId id=r.id; LabTransform t=lab_transform_identity(); t.position[0]=((double)lab_entity_count(lab_project(a->editor))-1)*1.7-0.85; t.position[2]=0.5;
        r=lab_apply(a->editor,&(LabCommand){.kind=LAB_SET_TRANSFORM,.id=id,.transform=t});
        if(!r.code) { r=lab_commit(a->editor); a->selected=id; }
    }
    lab_app_status(a,r);
}
static void tree(LabApp *a) {
    LabCanvas *c=&a->canvas; LabUi *ui=&a->ui; float bottom=a->viewport.y+a->viewport.h;
    lab_rect(c,(LabRect){0,44,a->viewport.x,bottom-44},lab_design()->surface);
    lab_text(c,14,62,"Project tree",ui_text_color,1.6f);
    if(lab_ui_button(ui,c,(LabRect){12,88,100,30},"+ BOX",false)) create_box(a);
    if(lab_ui_button(ui,c,(LabRect){120,88,96,30},"Delete",false) && a->selected) command(a,(LabCommand){.kind=LAB_DELETE,.id=a->selected});
    const LabProject *p=lab_project(a->editor); size_t count=lab_entity_count(p),row=0;
    /* Iterative preorder with no recursion or allocation. */
    const LabEntity *current=NULL;
    for(size_t i=0;i<count;i++) if(!lab_entity_at(p,i)->parent) { current=lab_entity_at(p,i);break; }
    while(current) {
        size_t depth=0; LabId parent=current->parent;
        while(parent) { const LabEntity *e=lab_entity(p,parent); if(!e) break; depth++;parent=e->parent; }
        float y=132+((float)row-a->tree_scroll)*32;
        if(y>=132 && y+30<bottom-32) {
            char label[32]; unsigned indent=(unsigned)(depth>5?5:depth)*2;
            snprintf(label,sizeof label,"%*s%.20s",(int)indent,"",current->name);
            if(lab_ui_button(ui,c,(LabRect){12,y,a->viewport.x-24,29},label,current->id==a->selected)) a->selected=current->id;
        }
        row++;
        const LabEntity *next=NULL;
        for(size_t i=0;i<count;i++) if(lab_entity_at(p,i)->parent==current->id) { next=lab_entity_at(p,i); break; }
        while(!next && current) {
            for(size_t i=0;i<count;i++) { const LabEntity *candidate=lab_entity_at(p,i); if(candidate->parent==current->parent && candidate->id>current->id) { next=candidate; break; } }
            current=next?current:lab_entity(p,current->parent);
        }
        current=next;
    }
    char summary[48]; snprintf(summary,sizeof summary,"%zu ENTITIES / SI UNITS",count); lab_text(c,14,bottom-22,summary,ui_muted,1.3f);
}
static void inspector(LabApp *a) {
    LabCanvas *c=&a->canvas; float x=a->viewport.x+a->viewport.w,w=a->width-x,bottom=a->viewport.y+a->viewport.h;
    lab_rect(c,(LabRect){x,44,w,bottom-44},lab_design()->surface); lab_text(c,x+16,62,"Inspector",ui_text_color,1.6f);
    const LabEntity *e=lab_entity(lab_project(a->editor),a->selected);
    if(!e) { lab_text(c,x+16,104,"Select an entity",ui_muted,1.5f);return; }
    char info[96]; snprintf(info,sizeof info,"%s",e->name); lab_text(c,x+16,94,info,ui_muted,1.5f);
    snprintf(info,sizeof info,"PARENT %" PRIu64,e->parent); lab_text(c,x+16,116,info,ui_muted,1.5f);
    char value[512],edited[512]; float y=144-a->inspector_scroll;
    if(y>=140 && y+54<bottom) {
        lab_text(c,x+16,y,"NAME",ui_muted,1.3f);
        if(lab_ui_field(&a->ui,c,100,(LabRect){x+16,y+18,w-32,32},e->name,edited,sizeof edited)) {
            LabCommand cmd={.kind=LAB_RENAME,.id=a->selected};
            if(strlen(edited)>=sizeof cmd.name) lab_app_status(a,(LabResult){.code=LAB_INVALID,.message="name exceeds 95 bytes"});
            else { strcpy(cmd.name,edited); command(a,cmd); }
        }
    }
    y+=74;
    static const char *labels[]={"Position / meters","Rotation / degrees","Scale","Box size / meters"};
    static const char *axis[]={"X","Y","Z"};
    for(int group=0;group<4;group++) {
        const LabComponent *component=lab_component(lab_project(a->editor),a->selected,group==3?LAB_GEOMETRY:LAB_TRANSFORM);
        if(!component) continue;
        double values[3],originals[3];
        for(int k=0;k<3;k++) values[k]=group==0?component->value.transform.position[k]:group==1?component->value.transform.rotation[k]*180/3.141592653589793:group==2?component->value.transform.scale[k]:component->value.box.size[k];
        for(int k=0;k<3;k++) originals[k]=group==1?component->value.transform.rotation[k]:values[k];
        if(y>=140 && y+52<bottom) {
            lab_text(c,x+16,y,labels[group],ui_muted,1.3f);
            float field=(w-40)/3;
            for(int k=0;k<3;k++) {
                snprintf(value,sizeof value,"%.6g",values[k]);
                lab_text(c,x+16+k*(field+4),y+17,axis[k],ui_muted,1);
                if(lab_ui_field(&a->ui,c,101+(unsigned)group*3+(unsigned)k,(LabRect){x+16+k*(field+4),y+28,field,30},value,edited,sizeof edited)) {
                    /* Reuse the console's strict numeric grammar and the same commands. */
                    char line[768],out[512]; const char *op=group==0?"move":group==1?"rotate":group==2?"scale":"size";
                    char args[3][512];
                    for(int j=0;j<3;j++) snprintf(args[j],sizeof args[j],"%.17g",originals[j]);
                    if(group==1) {
                        char *end; double v=strtod(edited,&end);
                        if(end==edited || *end || !isfinite(v)) { lab_app_status(a,(LabResult){.code=LAB_INVALID,.message="invalid angle"}); continue; }
                        snprintf(args[k],sizeof args[k],"%.17g",v*3.141592653589793/180);
                    } else snprintf(args[k],sizeof args[k],"%s",edited);
                    snprintf(line,sizeof line,"entity.%s %" PRIu64 " %.200s %.200s %.200s",op,a->selected,args[0],args[1],args[2]);
                    lab_app_status(a,lab_console(a->editor,line,out,sizeof out));
                }
            }
        }
        y+=84;
    }
    lab_text(c,x+16,bottom-20,"Enter apply / esc cancel",ui_muted,1.2f);
}
void lab_app_frame(LabApp *a,int width,int height) {
    double frame_started=lab_monotonic_seconds();
    a->width=width;a->height=height;lab_hub_tick(a);
    if(a->ui.focus==200||a->ui.next_focus==200)a->console_visible=true;
    LabShell shell=lab_shell_layout((float)width,(float)height,a->navigation_width,a->inspector_width,a->console_visible);
    float left=shell.left,bottom=height-shell.status.y;
    a->viewport=shell.workspace;if(lab_model_active(a))a->viewport.h=fmaxf(1,a->viewport.h-lab_model_strip_height());   /* the strip of questions is not part of the model's viewport */
    if(lab_readable_active(a))a->viewport=lab_readable_viewport(a,(float)width,lab_readable_status_hidden(a)?(float)height:shell.status.y);
    lab_agent_ui_tick(a);lab_assistant_tick(a);lab_fluid_ui_tick(a);
    if(a->fluid_acceptance)lab_fluid_acceptance_tick(a);
    else if(a->study_acceptance)lab_study_acceptance_tick(a);
    else if(a->thermal_acceptance) lab_thermal_acceptance_tick(a);
    else if(a->agent_acceptance) lab_agent_acceptance_tick(a);
    else if(a->assistant_acceptance)lab_assistant_acceptance_tick(a);
    else if(a->readable_acceptance)lab_readable_acceptance_tick(a);
    else if(a->electrical_acceptance) lab_electrical_acceptance_tick(a);
    else if(a->mechanics_acceptance) lab_mechanics_acceptance_tick(a);
    else if(a->cad_acceptance) lab_cad_acceptance_tick(a);
    else if(a->shell_acceptance) lab_shell_acceptance_tick(a);
    else if(a->acceptance) lab_acceptance_tick(a);
    else if(lab_ux_active())lab_ux_tick(a);
    if((a->ui.focus==200||a->ui.next_focus==200)&&!a->console_visible){a->console_visible=true;shell=lab_shell_layout(width,height,a->navigation_width,a->inspector_width,true);a->viewport=shell.workspace;if(lab_model_active(a))a->viewport.h=fmaxf(1,a->viewport.h-lab_model_strip_height());left=shell.left;bottom=height-shell.status.y;}
    bool no_status=lab_readable_status_hidden(a);   /* UI-4 4a: the two-pane screen has no status bar (its messages are said on the scene) unless the console is open */
    if(lab_readable_active(a))a->viewport=lab_readable_viewport(a,(float)width,no_status?(float)height:shell.status.y);   /* the acceptance may have changed the screen */
    LabResult evaluated=lab_cad_update(a->cad,lab_project(a->editor));if(evaluated.code)lab_app_status(a,evaluated);
    if(a->selected && !lab_entity(lab_project(a->editor),a->selected)) { a->selected=0;lab_ui_clear_focus(&a->ui); }
    lab_canvas_reset(&a->canvas,width,height);a->canvas.scale=a->display_scale>0?a->display_scale:1;
    LabRect window={0,0,(float)width,(float)height},reserved=no_status?(LabRect){0,(float)height,(float)width,0}:(LabRect){0,shell.status.y,(float)width,(float)height-shell.status.y};
    lab_readable_tick(a);
    if(lab_ux_active())lab_ux_frame_begin(a,reserved);
    lab_shell_declare(a,window,reserved);
    lab_mechanics_clock(a);
    if(a->workspace==LAB_WORKSPACE_SIMULATE||a->workspace==LAB_WORKSPACE_ANALYZE){if(a->fluid_panel){}else if(lab_study_active(a))lab_study_render(a);else if(lab_result_active(a))lab_result_render(a);else if(a->structural_panel)lab_structural_render(a);else lab_mechanics_render(a);}
    else if(a->workspace==LAB_WORKSPACE_WIRE&&lab_model_active(a))lab_circuit_render(a);   /* the schematic is under the layout tree, as the 3D scene is */
    else if(lab_readable_active(a))lab_readable_scene_render(a);   /* the scene of the two-pane screen: no floor grid, what the text says drawn on the parts, the result in place */
    else if(a->workspace==LAB_WORKSPACE_BUILD&&!a->sketch_mode)lab_render_scene(&a->canvas,lab_project(a->editor),a->selected,&a->camera,a->viewport);
    if(a->workspace==LAB_WORKSPACE_BUILD && a->cad_mode && !lab_readable_active(a))lab_cad_render(a);
    lab_ui_begin(&a->ui);
    const LabDesign *d=lab_design();
    lab_shell_run(a);
    /* The hosted editors draw with their own coordinates, but never into the toolbar or under the status bar and the console: a control that does not fit in the region is clipped (and cannot be
       clicked), not painted over by the status bar (L10). */
    LabRect hosted=a->canvas.clip;a->canvas.clip=(LabRect){0,lab_design()->toolbar_h,(float)width,fmaxf(0,shell.status.y-lab_design()->toolbar_h)};
    if(a->workspace==LAB_WORKSPACE_AGENT){/* the Assistant is declared with the layout engine (assistant.c) */}
    else if(a->workspace==LAB_WORKSPACE_WIRE||a->workspace==LAB_WORKSPACE_CODE){/* Circuit and Code are declared with the layout engine (circuit.c, code.c) */}
    else if(a->fluid_panel&&(a->workspace==LAB_WORKSPACE_BUILD||a->workspace==LAB_WORKSPACE_SIMULATE||a->workspace==LAB_WORKSPACE_ANALYZE))lab_fluid_ui(a);
    else if(a->workspace!=LAB_WORKSPACE_BUILD){if(lab_study_active(a)||lab_result_active(a)){/* Study and Result are declared with the layout engine (study.c, result.c) */}else if(a->structural_panel)lab_structural_ui(a);else lab_mechanics_ui(a);}
    else if(a->cad_mode){/* the Shape section is drawn by the layout engine (model.c); the thermal network keeps its own panes */if(a->thermal_panel)lab_thermal_ui(a);}else {tree(a);if(a->thermal_panel)lab_thermal_ui(a);else inspector(a);}
    if(lab_result_active(a))lab_result_chart(a);   /* the equilibrium-path chart of a nonlinear result, drawn into the rectangle the layout left for it */
    if((a->workspace==LAB_WORKSPACE_SIMULATE||a->workspace==LAB_WORKSPACE_ANALYZE)&&!lab_study_active(a)&&!lab_result_active(a)){
        const char *domains[]={"Mechanics","Structural","Thermal","Fluids"};
        unsigned current=a->fluid_panel?3:a->structural_panel?1:a->thermal_panel?2:0;
        LabRect row={a->viewport.x+12,49,a->viewport.w-24,28};
        for(unsigned i=0;i<4;i++)if(lab_ui_button(&a->ui,&a->canvas,lab_layout_cell(row,i,4,6),domains[i],current==i)){
            a->fluid_panel=i==3;a->structural_panel=i==1;a->thermal_panel=i==2;a->mechanics_domain=i==0;a->hosted_heat=false;a->inspector_scroll=0;lab_ui_clear_focus(&a->ui);
        }
        if(!a->fluid_panel)lab_structural_labels(a);
        if(a->thermal_panel)lab_thermal_legend(a);
    }
    if(a->workspace==LAB_WORKSPACE_BUILD&&!a->cad_mode){
        if(lab_ui_button(&a->ui,&a->canvas,(LabRect){width-181,49,84,26},"Fluids",a->fluid_panel)){a->fluid_panel=!a->fluid_panel;lab_ui_clear_focus(&a->ui);}
        if(!a->fluid_panel&&lab_ui_button(&a->ui,&a->canvas,(LabRect){width-89,49,77,26},"Thermal",a->thermal_panel)){a->thermal_panel=!a->thermal_panel;lab_ui_clear_focus(&a->ui);}
        if(a->thermal_panel)lab_thermal_legend(a);
    }
    a->canvas.clip=hosted;
    if(a->workspace==LAB_WORKSPACE_BUILD&&!a->cad_mode&&!a->fluid_panel)lab_text(&a->canvas,left+14,60,a->sketch_mode?"Sketch · orthographic":a->camera.orthographic?"Orthographic":"Perspective",ui_muted,1.3f);
    if(!lab_model_active(a)&&!lab_study_active(a)&&!lab_result_active(a)&&!lab_assistant_active(a)&&!lab_readable_active(a)){lab_rect(&a->canvas,(LabRect){left-1,44,1,shell.workspace.h},d->border);lab_rect(&a->canvas,(LabRect){shell.inspector.x,44,1,shell.workspace.h},d->border);}
    if(a->canvas.log)a->canvas.log->reserved.w=0; /* from here on the text drawn in that region is the status bar's own */
    if(!no_status){
    lab_rect(&a->canvas,shell.status,d->surface);lab_rect(&a->canvas,(LabRect){0,shell.status.y,(float)width,1},d->border);
    bool error=a->status_error;LabColor status_color=error?d->error:d->muted;
    lab_icon(&a->canvas,error?LAB_ICON_WARNING:LAB_ICON_CHECK,(LabRect){14,shell.status.y+14,16,16},status_color);
    lab_text_fit(&a->canvas,(LabRect){40,shell.status.y+14,fmaxf(0,width-210),20},a->status,status_color,14,LAB_FONT_UI);
    if(lab_ui_icon_button(&a->ui,&a->canvas,(LabRect){width-145,shell.status.y+6,132,32},LAB_ICON_CODE,"Console","Console · Command-L",a->console_visible))a->console_visible=!a->console_visible;
    if(a->console_visible){
        lab_rect(&a->canvas,(LabRect){0,shell.status.y+44,(float)width,bottom-44},d->window);
        for(int i=0;i<3;i++)lab_text_fit(&a->canvas,(LabRect){16,shell.status.y+52+i*19,(float)width-32,20},a->logs[61+i-a->log_scroll],d->muted,13,LAB_FONT_MONO);
        char line[512];if(lab_ui_field(&a->ui,&a->canvas,200,shell.command,a->console,line,sizeof line)){
            char out[4096];LabResult r=lab_console(a->editor,line,out,sizeof out);lab_app_status(a,r);char *start=out;
            {char tip[200];snprintf(tip,sizeof tip,"Changed by a labscript command in the console: %.150s",line);lab_readable_attribute(a,"script",tip);}
            for(int i=0;i<64&&*start;i++){char *end=strchr(start,'\n');if(end)*end=0;memmove(a->logs[0],a->logs[1],sizeof a->logs[0]*63);snprintf(a->logs[63],sizeof a->logs[63],"%.159s",start);if(!end)break;start=end+1;}
            a->console[0]=0;if(a->ui.focus==200){a->ui.edit[0]=0;a->ui.cursor=a->ui.anchor=0;}
        }
    }
    }
    lab_shell_overlays(a,window,reserved);
    if(a->ui.quantity_error){lab_app_status(a,(LabResult){.code=LAB_INVALID,.message="Invalid quantity: enter a finite value with compatible units"});a->ui.quantity_error=false;}lab_ui_finish(&a->ui,&a->canvas);
    lab_ui_end(&a->ui);
    if(lab_ux_active())lab_ux_frame_end(a);
    evaluated=lab_cad_update(a->cad,lab_project(a->editor));if(evaluated.code)lab_app_status(a,evaluated);
    if(a->save_requested){
        a->save_requested=false;lab_readable_apply_now(a);
        LabResult saved=lab_readable_dirty(a)||lab_readable_conflict(a)?
            (LabResult){.code=LAB_CONFLICT,.message="Resolve pending text before saving"}:lab_save(a->editor,a->path);
        if(!saved.code){
            lab_readable_notes_flush(a);
            if(lab_readable_notes_pending(a))saved=(LabResult){.code=LAB_IO,.message="Project saved, but notes are still unsaved"};
        }
        lab_app_status(a,saved);
        if(saved.code)lab_readable_say(a,saved.message,true);
    }
    const LabEvaluatedFeature *selected_evaluation=lab_cad_feature(a->cad,a->selected_feature);
    if(selected_evaluation && selected_evaluation->status.code && selected_evaluation->generation!=a->reported_error_generation){lab_app_status(a,selected_evaluation->status);a->reported_error_generation=selected_evaluation->generation;}
    a->frames++;a->frame_ms=(lab_monotonic_seconds()-frame_started)*1000;if(a->frame_ms>a->frame_ms_max)a->frame_ms_max=a->frame_ms;
    if(a->canvas.overflow) { snprintf(a->status,sizeof a->status,"Render capacity exceeded; simplify scene"); a->failed=true; }
}
