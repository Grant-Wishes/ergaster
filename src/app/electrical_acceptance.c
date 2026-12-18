#include "../app/app.h"
#include <stdio.h>
#include <string.h>
#include <math.h>
#include <unistd.h>
static void check(LabApp *a,bool ok,const char *what){a->acceptance_checks++;if(!ok){fprintf(stderr,"FAIL electrical UI frame %u: %s [%s]\n",a->frames,what,a->status);a->failed=true;}}
static void click(LabApp *a,float x,float y){lab_app_event(a,&(LabEvent){.kind=LAB_EVENT_DOWN,.button=0,.x=x,.y=y});lab_app_event(a,&(LabEvent){.kind=LAB_EVENT_UP,.button=0,.x=x,.y=y});}
static void terminal(LabApp *a,LabId device,unsigned ordinal){double x,y;lab_electrical_terminal_position(a,lab_device_terminal(lab_project(a->editor),device,ordinal),&x,&y);click(a,x,y);}
static void device_point(LabApp *a,LabId device,double *x,double *y){double X,Y;lab_electrical_terminal_position(a,lab_device_terminal(lab_project(a->editor),device,0),x,y);lab_electrical_terminal_position(a,lab_device_terminal(lab_project(a->editor),device,1),&X,&Y);*x=(*x+X)/2;*y=(*y+Y)/2;}
static void type(LabApp *a,const char *s){lab_app_event(a,&(LabEvent){.kind=LAB_EVENT_KEY,.key='A',.ctrl=true});for(;*s;s++)lab_app_event(a,&(LabEvent){.kind=LAB_EVENT_TEXT,.character=(unsigned char)*s});lab_app_event(a,&(LabEvent){.kind=LAB_EVENT_KEY,.key=LAB_KEY_ENTER,.ctrl=a->ui.focus==7300});}
static void cmd(LabApp *a,const char *line){char out[2048];LabResult r=lab_console(a->editor,line,out,sizeof out);lab_app_status(a,r);check(a,!r.code,line);}
void lab_electrical_acceptance_tick(LabApp *a){
    if(lab_acceptance_resizing(a))return;   /* v0.1: the window manager resized the window this frame: the controls are elsewhere (acceptance.c) */
    const LabProject *p=lab_project(a->editor);
    static unsigned stage;switch(stage++){
    case 0:
        snprintf(a->path,sizeof a->path,"build/electrical-native-%ld.lab",(long)getpid());
        cmd(a,"e.net Ground ground");cmd(a,"e.net Supply");cmd(a,"e.device voltage V1 5");cmd(a,"e.connect 3 0 2");cmd(a,"e.connect 3 1 1");lab_acceptance_control(a,"Wire",0);break;
    case 1:check(a,a->workspace==LAB_WORKSPACE_WIRE&&lab_model_active(a),"Circuit section of the Model chapter");lab_acceptance_control(a,"Component",0);break;
    case 2:lab_acceptance_control(a,lab_device_type_name(LAB_E_RESISTOR),0);break;   /* the palette menu: "Component", then the type */
    case 3:break;                                                                      /* one frame for the schematic to fit the new component */
    case 4:check(a,lab_device_count(p)==2,"GUI creates resistor");check(a,a->electrical_selected==6,"the new component is selected");terminal(a,3,0);break;
    case 5:check(a,a->connect_terminal==4,"positive terminal selection");terminal(a,6,0);break;
    case 6:check(a,lab_device_terminal(p,6,0)->net==2,"wire command connects positive net");terminal(a,3,1);break;
    case 7:terminal(a,6,1);break;
    case 8:check(a,lab_device_terminal(p,6,1)->net==1,"wire command connects reference net");check(a,lab_wire_count(p)==2,"visual wires independent records");lab_acceptance_control(a,"Check DC",0);break;
    case 9:{check(a,!a->status_error,"GUI DC solve");size_t history=lab_history_entries(a->editor);double dx,dy;device_point(a,6,&dx,&dy);click(a,dx,dy);check(a,lab_history_entries(a->editor)==history&&lab_symbol_count(lab_project(a->editor))==0,"selection is presentation state, not a symbol edit");break;}
    case 10:lab_acceptance_control(a,NULL,7010);break;
    case 11:check(a,a->ui.focus==7010,"resistance field focus");type(a,"2000");break;
    case 12:{double dx,dy;device_point(a,6,&dx,&dy);check(a,lab_device(p,6)->parameter[0]==2000,"inspector command changes resistance");lab_app_event(a,&(LabEvent){.kind=LAB_EVENT_DOWN,.button=0,.x=dx,.y=dy});lab_app_event(a,&(LabEvent){.kind=LAB_EVENT_MOVE,.x=dx+40,.y=dy+40,.dx=40,.dy=40});lab_app_event(a,&(LabEvent){.kind=LAB_EVENT_UP,.button=0,.x=dx+40,.y=dy+40});break;}
    case 13:check(a,lab_symbol_count(p)==1,"symbol drag persisted separately");check(a,lab_device_terminal(p,6,0)->net==2,"symbol motion preserves topology");lab_acceptance_control(a,"Code",0);break;
    case 14:check(a,a->workspace==LAB_WORKSPACE_CODE&&lab_model_active(a),"Code section of the Model chapter");lab_acceptance_control(a,"New controller",0);break;
    case 15:check(a,lab_controller_count(p)==1,"GUI controller creation");break;
    case 16:lab_acceptance_control(a,NULL,7300);break;   /* the editor appears one frame after the controller */
    case 17:check(a,a->ui.focus==7300,"source editor focus");type(a,"s0 = s0 + dt;");break;
    case 18:check(a,!strcmp(lab_controller_at(p,0)->source,"s0 = s0 + dt;"),"source compilation through command core");lab_acceptance_control(a,"Validate",0);break;
    case 19:check(a,!a->status_error,"GUI program validation");lab_acceptance_control(a,"Save",0);break;
    case 20:check(a,!a->status_error,"save v4");lab_acceptance_control(a,"Reload",0);break;
    case 21:check(a,lab_device(p,6)&&lab_device(p,6)->parameter[0]==2000&&lab_controller_count(p)==1,"reload stable device/controller definitions");lab_acceptance_control(a,"Simulate",0);break;
    case 22:lab_acceptance_control(a,"Step",0);break;
    case 23:{check(a,a->run!=NULL,"mixed simulation instance from GUI Step");if(!a->run)break;size_t history=lab_history_entries(a->editor);LabResult r={0};for(unsigned i=0;i<100&&!r.code;i++)r=lab_experiment_step(a->run);check(a,!r.code,"mixed runtime advances");check(a,history==lab_history_entries(a->editor),"runtime events excluded from undo");const LabMixedSignal *m=lab_simulation_mixed(lab_experiment_runtime(a->run));const LabControllerRuntime *c=lab_mixed_controller(m,lab_controller_at(p,0)->id);check(a,c&&c->execution.ticks>50,"simulation-time controller ticks");lab_acceptance_control(a,"Finish and store experiment",0);break;}
    case 24:check(a,a->experiment_count==1,"mixed results immutable store");lab_acceptance_control(a,"Analyze",0);break;
    case 25:check(a,a->workspace==LAB_WORKSPACE_ANALYZE,"cross-domain ANALYZE");for(size_t i=0;i<lab_experiment_channels(a->experiments[0]);i++)if(lab_experiment_channel(a->experiments[0],i)->kind==111){a->plot_channel=i;break;}a->dual_plot=true;a->secondary_channel=1;break;
    case 26:{check(a,a->canvas.count>1000,"native electrical plots rendered");
        lab_agent_ui_destroy(a);lab_editor_destroy(a->editor);a->editor=lab_editor_create();if(a->editor)check(a,lab_agent_ui_init(a),"recreate agent host after project close");check(a,a->editor!=NULL,"new acceptance definition");if(!a->editor)break;
        FILE *f=fopen("examples/controlled-arm.labscript","r");check(a,f!=NULL,"coupled arm script");if(!f)break;char line[2048];while(fgets(line,sizeof line,f)&&!a->failed)if(line[0]!='#'&&line[0]!='\n'&&strncmp(line,"save ",5))cmd(a,line);fclose(f);
        a->selected=9;a->camera.target=lab_vec(.1,0,.2);a->camera.distance=.8;lab_acceptance_control(a,"Simulate",0);break;}
    case 27:lab_acceptance_control(a,"Step",0);break;
    case 28:{check(a,a->run!=NULL,"native coupled instance");if(!a->run)break;LabResult r={0};for(unsigned i=0;i<1000&&!r.code;i++)r=lab_experiment_step(a->run);check(a,!r.code,"native PWM motor and gravity run");const LabMixedSignal *m=lab_simulation_mixed(lab_experiment_runtime(a->run));check(a,m&&lab_mixed_event_count(m)>1000,"native controller/event activity");lab_acceptance_control(a,"Finish and store experiment",0);break;}
    case 29:check(a,a->experiment_count==2,"arm experiment A stored");a->ui.focus=200;type(a,"param.set 9 arm_length length \"400 mm\"");break;
    case 30:lab_acceptance_control(a,"Reset",0);break;
    case 31:{check(a,a->run!=NULL,"reset after CAD edit");if(!a->run)break;check(a,fabs(lab_simulation_body(lab_experiment_runtime(a->run),15)->mass.mass-.24)<1e-10,"native CAD -> mass -> motor dynamics");LabResult r={0};for(unsigned i=0;i<1000&&!r.code;i++)r=lab_experiment_step(a->run);check(a,!r.code,"native coupled rerun");lab_acceptance_control(a,"Finish and store experiment",0);break;}
    case 32:check(a,a->experiment_count==3,"separate immutable coupled runs");check(a,lab_experiment_revision(a->experiments[1])!=lab_experiment_revision(a->experiments[2]),"coupled revisions differ");lab_acceptance_control(a,"Save",0);break;
    case 33:lab_acceptance_control(a,"Reload",0);break;
    case 34:check(a,lab_device_count(p)==3&&lab_sensor_count(p)==2&&lab_controller_count(p)==1,"coupled save/reload retains models");lab_acceptance_control(a,"Analyze",0);a->experiment_selected=2;a->compare_selected=1;break;
    case 35:for(size_t i=0;i<lab_experiment_channels(a->experiments[2]);i++){const LabMeasurementChannel *ch=lab_experiment_channel(a->experiments[2],i);if(ch->kind==111)a->plot_channel=i;if(ch->kind==30)a->secondary_channel=i;}break;
    case 36:check(a,a->canvas.count>1000,"cross-domain current/angle comparison plot");a->quit=true;break;
    default:break;
    }
}
