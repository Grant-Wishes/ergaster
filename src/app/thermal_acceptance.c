#include "../app/app.h"
#include "lab/thermal.h"
#include <math.h>
#include <stdio.h>
#include <string.h>
static void check(LabApp *a,bool ok,const char *message){a->acceptance_checks++;printf("%s thermal UI: %s\n",ok?"PASS":"FAIL",message);if(!ok)a->failed=true;}
static void edit(LabApp *a,const char *text){lab_app_event(a,&(LabEvent){.kind=LAB_EVENT_KEY,.key='A',.ctrl=true});for(const char *p=text;*p;p++)lab_app_event(a,&(LabEvent){.kind=LAB_EVENT_TEXT,.character=(unsigned char)*p});lab_app_event(a,&(LabEvent){.kind=LAB_EVENT_KEY,.key=LAB_KEY_ENTER});}
void lab_thermal_acceptance_tick(LabApp *a){
    static unsigned stage;static uint64_t revision;static LabThemeMode theme;
    if(a->failed){a->quit=true;return;}
    if(lab_acceptance_resizing(a))return;   /* v0.1: the window manager resized the window this frame: the controls are elsewhere (acceptance.c) */
    switch(stage++){
    case 0:{char line[2048],out[4096];FILE *f=fopen("examples/thermal-motor.labscript","r");check(a,f!=NULL,"open coupled acceptance commands");if(!f)return;while(fgets(line,sizeof line,f))if(line[0]!='#'&&line[0]!='\n'&&strncmp(line,"save ",5)){LabResult r=lab_console(a->editor,line,out,sizeof out);if(r.code){check(a,false,r.message);break;}}fclose(f);strcpy(a->path,"build/thermal-native.lab");a->selected=9;lab_app_switch_workspace(a,LAB_WORKSPACE_BUILD);break;}
    case 1:lab_app_event(a,&(LabEvent){.kind=LAB_EVENT_MOVE,.x=100,.y=400});lab_app_event(a,&(LabEvent){.kind=LAB_EVENT_SCROLL,.x=100,.y=400,.scroll=-20});break;   /* the source list scrolls: the networks are at its end */
    case 2:lab_acceptance_control(a,"Thermal network",0);break;
    case 3:break; /* Inspector appears on the frame after its contextual toggle. */
    case 4:check(a,a->thermal_panel,"BUILD thermal inspector");check(a,lab_ui_find(&a->ui,NULL,8106,&(LabRect){0}),"temperature field rendered with units");lab_acceptance_control(a,"Links",0);break;
    case 5:lab_acceptance_control(a,NULL,8104);break;
    case 6:edit(a,"1 W/K");break;
    case 7:check(a,lab_thermal_connection(lab_project(a->editor),50)->conductance==1,"unit-aware edit through Command Core");lab_acceptance_control(a,"Undo",0);break;
    case 8:check(a,lab_thermal_connection(lab_project(a->editor),50)->conductance==.2,"thermal edit undo");lab_acceptance_control(a,"Redo",0);break;
    case 9:check(a,lab_thermal_connection(lab_project(a->editor),50)->conductance==1,"thermal edit redo");lab_acceptance_control(a,"Simulate",0);break;
    case 10:check(a,a->workspace==LAB_WORKSPACE_SIMULATE,"SIMULATE same project");lab_acceptance_control(a,"Nodes",0);break;
    case 11:lab_acceptance_control(a,"Temperature map",0);break;
    case 12:{check(a,a->thermal_colors,"temperature overlay enabled");LabResult r=lab_mechanics_start(a);check(a,!r.code,r.message);if(r.code)break;revision=lab_project_revision(lab_project(a->editor));for(unsigned i=0;i<2000;i++){r=lab_experiment_step(a->run);if(r.code)break;}check(a,!r.code,"coupled electrical/mechanical/thermal steps");break;}
    case 13:{const LabThermalRuntime *t=lab_simulation_thermal(lab_experiment_runtime(a->run));check(a,t&&lab_thermal_state(t,48)->temperature>293.15,"live winding heating");LabColor c;check(a,lab_thermal_entity_color(a,9,&c),"temperature mapped to Part");check(a,lab_project_revision(lab_project(a->editor))==revision,"simulation outside editing history");theme=lab_theme_mode();lab_theme_set(LAB_THEME_LIGHT,false);break;}
    case 14:check(a,!a->canvas.overflow&&a->canvas.count>1000,"Light theme thermal UI / legend rendered");lab_theme_set(LAB_THEME_DARK,true);break;
    case 15:check(a,!a->canvas.overflow&&a->canvas.count>1000,"Dark theme thermal UI / legend rendered");lab_theme_set(theme,true);check(a,!lab_mechanics_finish(a).code,"seal and store thermal experiment");lab_app_switch_workspace(a,LAB_WORKSPACE_ANALYZE);a->dual_plot=true;for(size_t i=0;i<lab_experiment_channels(a->experiments[0]);i++){const LabMeasurementChannel *c=lab_experiment_channel(a->experiments[0],i);if(c->source==48&&c->kind==210)a->plot_channel=i;if(c->source==30&&c->kind==111)a->secondary_channel=i;}break;
    case 16:check(a,a->workspace==LAB_WORKSPACE_ANALYZE&&!a->canvas.overflow,"thermal/current cross-domain plots rendered");check(a,lab_experiment_channel(a->experiments[0],a->plot_channel)->kind==210,"thermal channel selected in ANALYZE");{LabEditor *e=lab_editor_create();check(a,e&&!lab_load(e,a->path).code&&lab_thermal_node_count(lab_project(e))==3,"current-format reload preserves thermal scene");lab_editor_destroy(e);}break;
    case 17:lab_app_switch_workspace(a,LAB_WORKSPACE_SIMULATE);break;
    case 18:lab_acceptance_control(a,"Boundaries",0);break;
    case 19:lab_acceptance_control(a,"Ambient convection",0);break;
    case 20:check(a,lab_thermal_boundary_at(lab_project(a->editor),0)->type==LAB_THERMAL_RADIATION,"radiation boundary selected without invalid emissivity");lab_acceptance_control(a,NULL,8105);break;
    case 21:edit(a,"0.7");break;
    case 22:check(a,lab_thermal_boundary_at(lab_project(a->editor),0)->coefficient==.7&&!a->canvas.overflow,"radiation emissivity uses dimensionless field and current theme");a->quit=true;break;
    }
}
