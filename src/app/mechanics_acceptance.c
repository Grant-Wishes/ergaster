#include "../app/app.h"
#include <stdio.h>
#include <string.h>
#include <math.h>
#include <unistd.h>
static void check(LabApp *a,bool value,const char *message) {
    a->acceptance_checks++;
    if(!value) {
        fprintf(stderr,"FAIL mechanics acceptance frame %u: %s [%s]\n",a->frames,message,a->status);
        a->failed=true;
    }
}
static void click(LabApp *a,float x,float y) {
    lab_app_event(a,&(LabEvent) {
        .kind=LAB_EVENT_DOWN,.button=0,.x=x,.y=y
    });
    lab_app_event(a,&(LabEvent) {
        .kind=LAB_EVENT_UP,.button=0,.x=x,.y=y
    });
}
static void type(LabApp *a,const char *s) {
    lab_app_event(a,&(LabEvent) {
        .kind=LAB_EVENT_KEY,.key='A',.ctrl=true
    });
    for(;*s;s++)lab_app_event(a,&(LabEvent) {
        .kind=LAB_EVENT_TEXT,.character=(unsigned char)*s
    });
    lab_app_event(a,&(LabEvent) {
        .kind=LAB_EVENT_KEY,.key=LAB_KEY_ENTER
    });
}
static void command(LabApp *a,const char *s) {
    char out[2048];
    LabResult r=lab_console(a->editor,s,out,sizeof out);
    lab_app_status(a,r);
    check(a,!r.code,s);
}
static void run_steps(LabApp *a,unsigned count) {
    size_t history=lab_history_entries(a->editor);
    LabResult r= {
        0
    };
    for(unsigned i=0;i<count&&!r.code;i++)r=lab_experiment_step(a->run);
    check(a,!r.code,"representative native physics steps");
    check(a,lab_history_entries(a->editor)==history,"physics excluded from editing history");
}
void lab_mechanics_acceptance_tick(LabApp *a) {
    float left=a->viewport.x,right=a->viewport.x+a->viewport.w;
    switch(a->frames) {
        case 0: {
            FILE *f=fopen("examples/motorized-arm.labscript","r");
            check(a,f!=NULL,"motorized arm script available");
            if(!f)break;
            char line[2048];
            while(fgets(line,sizeof line,f)&&!a->failed)if(line[0]!='#'&&line[0]!='\n')command(a,line);
            fclose(f);
            snprintf(a->path,sizeof a->path,"build/mechanics-native-%ld.lab",(long)getpid());
            a->camera.target=lab_vec(.1,0,.2);
            a->camera.distance=.8;
            a->selected=9;
            lab_acceptance_control(a,"Simulate",0);
            break;
        }
        case 1:check(a,a->workspace==LAB_WORKSPACE_SIMULATE,"SIMULATE workspace navigation");
        check(a,lab_ui_find(&a->ui,"Arm / Base",0,&(LabRect){0}),"joint names resolve rigid bodies to Parts, not internal IDs");
        a->mechanics_tab=1;
        click(a,left+150,92);
        break;
        case 2:check(a,a->run&&lab_simulation_diagnostics(lab_experiment_runtime(a->run))->steps==1,"Step control creates isolated simulation");
        check(a,lab_simulation_body(lab_experiment_runtime(a->run),15)->mass.mass>.17,"automatic CAD mass in runtime");
        click(a,left+40,92);
        break;
        case 3:check(a,a->simulation_running,"Run control");
        click(a,left+40,92);
        break;
        case 4:check(a,!a->simulation_running,"Pause control");
        click(a,left+240,92);
        break;
        case 5:check(a,a->run&&lab_simulation_diagnostics(lab_experiment_runtime(a->run))->steps==0,"Reset recreates initial state");
        run_steps(a,500);
        click(a,left+355,92);
        break;
        case 6:check(a,a->experiment_count==1&&!a->run,"Finish stores immutable experiment A");
        a->ui.focus=200;
        type(a,"param.set 9 arm_length length \"400 mm\"");
        break;
        case 7: {
            LabMassProperties m;
            check(a,!lab_mass_properties(lab_project(a->editor),a->cad,lab_body(lab_project(a->editor),15),&m).code&&fabs(m.mass-.24)<1e-10,"console CAD edit updates automatic mass/inertia");
            click(a,left+240,92);
            break;
        }
        case 8:check(a,a->run&&fabs(lab_simulation_body(lab_experiment_runtime(a->run),15)->mass.mass-.24)<1e-10,"reset uses modified design");
        run_steps(a,500);
        click(a,left+355,92);
        break;
        case 9:check(a,a->experiment_count==2,"experiment B preserved separately");
        check(a,lab_experiment_revision(a->experiments[0])!=lab_experiment_revision(a->experiments[1]),"experiments retain distinct project revisions");
        a->mechanics_tab=0;
        click(a,right+220,343);
        break;
        case 10:/* Density edit through inspector; field geometry is stable for one material. */a->ui.focus=3110;
        type(a,"1200");
        break;
        case 11:check(a,lab_material(lab_project(a->editor),5)->density==1200,"material inspector command edit");
        lab_acceptance_control(a,"Save",0);
        break;
        case 12:check(a,!a->status_error,"save mechanics document");
        lab_acceptance_control(a,"Reload",0);
        break;
        case 13:check(a,lab_body(lab_project(a->editor),15)&&lab_joint(lab_project(a->editor),17)&&lab_actuator(lab_project(a->editor),18),"reload stable mechanics IDs");
        lab_acceptance_control(a,"Analyze",0);
        break;
        case 14:check(a,a->workspace==LAB_WORKSPACE_ANALYZE,"ANALYZE workspace navigation");
        a->experiment_selected=1;
        a->compare_selected=0;
        a->plot_channel=49;
        break;
        case 15: {
            LabExperimentComparison c;
            check(a,!lab_experiment_compare(a->experiments[0],a->experiments[1],49,49,&c).code,"angle comparison");
            check(a,isfinite(c.final_difference),"finite comparison result");
            check(a,a->canvas.world_count==0&&a->canvas.count>1000&&!a->canvas.overflow,"custom result plot rendered");
            lab_acceptance_control(a,"Simulate",0);
            break;
        }
        case 16:click(a,left+240,92);
        break;
        case 17:run_steps(a,100);
        break;
        case 18:printf("mechanics render vertices: %zu\n",a->canvas.world_count);
        check(a,a->canvas.world_count>400&&!a->canvas.overflow,"native simulated CAD and overlays rendered");
        check(a,!lab_validate(lab_project(a->editor)).code,"final project invariants");
        a->quit=true;
        break;
        default:break;
    }
}
