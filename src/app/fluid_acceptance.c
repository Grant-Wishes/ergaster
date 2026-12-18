#include "../app/app.h"
#include "lab/cfd.h"
#include <string.h>
#include <stdio.h>
#include <stdlib.h>
static void check(LabApp *a,bool ok,const char *text){a->acceptance_checks++;printf("%s fluid UI: %s\n",ok?"PASS":"FAIL",text);if(!ok)a->failed=true;}
static void edit(LabApp *a,const char *text){lab_app_event(a,&(LabEvent){.kind=LAB_EVENT_KEY,.key='A',.ctrl=true});for(const char *p=text;*p;p++)lab_app_event(a,&(LabEvent){.kind=LAB_EVENT_TEXT,.character=(unsigned char)*p});lab_app_event(a,&(LabEvent){.kind=LAB_EVENT_KEY,.key=LAB_KEY_ENTER});}
static void toolbar_layout(LabApp *a){
 const char *labels[]={"Solve network","Run CFD","Verify CFD","Quality","Compute: CPU"};
 LabRect bounds[5]={{0}};bool ok=true;
 for(unsigned i=0;i<5;i++){
  if(!lab_ui_find(&a->ui,labels[i],0,&bounds[i])){ok=false;continue;}
  LabRect r=bounds[i];
  ok=ok&&r.x>=a->viewport.x&&r.x+r.w<=a->width;
  for(unsigned j=0;j<i;j++){LabRect q=bounds[j];if(r.x<q.x+q.w&&q.x<r.x+r.w&&r.y<q.y+q.h&&q.y<r.y+r.h)ok=false;}
 }
 check(a,ok,"solve, verification, quality, cancel and compute controls do not overlap");
}
void lab_fluid_acceptance_tick(LabApp *a){static unsigned stage,wait,compute_stage;static bool setup;static LabThemeMode theme;if(!(a->frames%2))return;if(a->failed){a->quit=true;return;}switch(stage++){
 case 0:{FILE *f=fopen("examples/cfd-cavity.labscript","r");check(a,f!=NULL,"open CFD study command fixture");if(!f)return;char line[2048],out[4096];while(fgets(line,sizeof line,f))if(line[0]!='#'&&strncmp(line,"save ",5)){LabResult r=lab_console(a->editor,line,out,sizeof out);if(r.code){check(a,false,r.message);break;}}fclose(f);break;}
 case 1:lab_acceptance_control(a,"Simulate",0);break;
 case 2:lab_acceptance_control(a,"Fluids",0);break;
 case 3:{const char *request=getenv("LAB_ACCEPTANCE_COMPUTE");bool cuda=request&&!strcmp(request,"cuda");if(compute_stage==0){check(a,a->compute_backend==LAB_COMPUTE_CPU,"CPU default execution");lab_acceptance_control(a,"Compute: CPU",0);compute_stage++;stage--;break;}if(compute_stage==1){check(a,a->compute_backend==LAB_COMPUTE_CUDA,"CUDA selection uses shared widget");lab_acceptance_control(a,"Compute: CUDA",0);compute_stage++;stage--;break;}if(compute_stage==2){check(a,a->compute_backend==LAB_COMPUTE_AUTO,"AUTO selection uses shared widget");lab_acceptance_control(a,"Compute: AUTO",0);compute_stage++;stage--;break;}check(a,a->compute_backend==LAB_COMPUTE_CPU,"CPU selection restored");if(cuda)lab_acceptance_control(a,"Compute: CPU",0);check(a,a->fluid_panel,"contextual fluid workspace");lab_acceptance_control(a,"CFD study",0);break;}
 case 4:if(a->compute_backend==LAB_COMPUTE_CPU)toolbar_layout(a);lab_acceptance_control(a,NULL,9104);break;
 case 5:edit(a,"8");break;
 case 6:check(a,lab_fluid_study(lab_project(a->editor),2)->nx==8,"grid edited through Command Core");lab_acceptance_control(a,"Undo",0);break;
 case 7:check(a,lab_fluid_study(lab_project(a->editor),2)->nx==32,"fluid edit undo");lab_acceptance_control(a,"Redo",0);break;
 case 8:check(a,lab_fluid_study(lab_project(a->editor),2)->nx==8,"fluid edit redo");lab_acceptance_control(a,"Run CFD",0);break;
 case 9:if(!lab_fluid_ui_result(a,0)&&wait++<2000){stage--;break;}check(a,lab_fluid_ui_result(a,0)!=NULL,"bounded CFD run creates immutable snapshot");break;
 case 10:check(a,lab_cfd_compute(lab_fluid_ui_result(a,0))->backend==a->compute_backend,"actual compute backend retained in result");check(a,lab_cfd_diagnostics(lab_fluid_ui_result(a,0))->divergence<1e-6,"native solve continuity");lab_acceptance_control(a,"Analyze",0);break;
 case 11:check(a,a->workspace==LAB_WORKSPACE_ANALYZE,"Analyze fluid fields");lab_acceptance_control(a,"Pressure",0);break;
 case 12:check(a,lab_ui_find(&a->ui,"Velocity",0,&(LabRect){0}),"velocity map selection");lab_acceptance_control(a,"Velocity",0);break;
 case 13:check(a,lab_ui_find(&a->ui,"Temperature",0,&(LabRect){0}),"temperature map");lab_acceptance_control(a,"Streamlines",0);lab_acceptance_control(a,"Grid",0);theme=lab_theme_mode();lab_theme_set(LAB_THEME_LIGHT,false);break;
 case 14:check(a,!a->canvas.overflow,"Light theme scientific frame");lab_theme_set(LAB_THEME_DARK,true);break;
 case 15:check(a,!a->canvas.overflow,"Dark theme scientific frame");lab_theme_set(theme,true);lab_app_event(a,&(LabEvent){.kind=LAB_EVENT_DOWN,.button=0,.x=a->viewport.x+a->viewport.w*.5f,.y=230});break;
 case 16:check(a,lab_cfd_sample_count(lab_fluid_ui_result(a,0))>100,"residual plot samples retained");lab_acceptance_control(a,"Mechanics",0);break;
 case 17:check(a,!a->fluid_panel,"manual dynamics workspace retained");lab_acceptance_control(a,"Fluids",0);break;
 case 18:if(!setup){lab_app_switch_workspace(a,LAB_WORKSPACE_SIMULATE);setup=true;stage--;break;}lab_acceptance_control(a,"CFD study",0);break;
 case 19:lab_acceptance_control(a,"Incompressible laminar",0);break;
 case 20:check(a,lab_fluid_study(lab_project(a->editor),2)->flow_model==1,"SST model selector uses Command Core");lab_acceptance_control(a,NULL,9249);break;
 case 21:edit(a,"20");break;
 case 22:wait=0;lab_acceptance_control(a,"Run CFD",0);break;
 case 23:if(!lab_fluid_ui_result(a,1)&&wait++<200){stage--;break;}check(a,lab_fluid_ui_result(a,1)&&lab_cfd_flow_model(lab_fluid_ui_result(a,1))==1,"native SST snapshot");lab_acceptance_control(a,"Temperature",0);break;
 case 24:lab_acceptance_control(a,"Divergence",0);break;
 case 25:lab_acceptance_control(a,"Vorticity",0);break;
 case 26:check(a,lab_ui_find(&a->ui,"Turbulent k",0,&(LabRect){0}),"SST scientific map available");lab_acceptance_control(a,"Turbulent k",0);break;
 case 27:lab_acceptance_control(a,"Omega",0);break;
 case 28:lab_acceptance_control(a,"Eddy viscosity",0);break;
 case 29:check(a,lab_ui_find(&a->ui,"Wall y+",0,&(LabRect){0}),"wall quality visualization available");check(a,!a->canvas.overflow,"advanced scientific frame preserves canvas bounds");lab_acceptance_control(a,"RANS · SST-2003m",0);break;
 case 30:{
  check(a,lab_fluid_study(lab_project(a->editor),2)->flow_model==2,"Euler model selector uses Command Core");
  /* Uniform closed gas fixture; existing CUDA selection tests remain above.
     The inviscid gas path deliberately executes on CPU. */
  a->compute_backend=LAB_COMPUTE_CPU;
  size_t count=lab_fluid_bc_count(lab_project(a->editor));
  for(size_t i=0;i<count;i++){LabFluidBC bc=*lab_fluid_bc_at(lab_project(a->editor),i);bc.type=3;bc.thermal=0;bc.u=bc.v=bc.w=0;LabCommand c={.kind=LAB_SET_FLUID_BC,.id=bc.id,.fluid_bc=bc};LabResult result=lab_apply(a->editor,&c);if(result.code){check(a,false,result.message);return;}}
  wait=0;lab_acceptance_control(a,"Run CFD",0);break;
 }
 case 31:if(!lab_fluid_ui_result(a,2)&&wait++<200){stage--;break;}check(a,lab_fluid_ui_result(a,2)&&lab_cfd_flow_model(lab_fluid_ui_result(a,2))==2,"native Euler snapshot");lab_acceptance_control(a,"Pressure",0);break;
 case 32:lab_acceptance_control(a,"Velocity",0);break;
 case 33:lab_acceptance_control(a,"Temperature",0);break;
 case 34:check(a,lab_ui_find(&a->ui,"Density",0,&(LabRect){0}),"gas density map available");lab_acceptance_control(a,"Density",0);break;
 case 35:check(a,lab_ui_find(&a->ui,"Mach",0,&(LabRect){0}),"gas Mach map available");lab_acceptance_control(a,"Mach",0);break;
 case 36:check(a,lab_ui_find(&a->ui,"Total energy",0,&(LabRect){0}),"gas energy map available");check(a,!a->canvas.overflow,"gas scientific frame preserves canvas bounds");break;
 case 37:{LabFluidStudy st=*lab_fluid_study(lab_project(a->editor),2);st.flow_model=0;st.u=0;st.dt=.001;st.iterations=1;for(size_t i=0;i<lab_fluid_bc_count(lab_project(a->editor));i++){LabFluidBC bc=*lab_fluid_bc_at(lab_project(a->editor),i);bc.type=0;bc.u=bc.face==3?1:0;check(a,!lab_apply(a->editor,&(LabCommand){.kind=LAB_SET_FLUID_BC,.id=bc.id,.fluid_bc=bc}).code,"prepare cavity wall");}check(a,!lab_apply(a->editor,&(LabCommand){.kind=LAB_SET_FLUID_STUDY,.id=st.id,.fluid_study=st}).code,"prepare bounded pressure failure");lab_acceptance_control(a,"Run CFD",0);break;}
 case 38:check(a,strstr(a->status,"CFD_PRESSURE_NONCONVERGENCE")!=NULL,"failed CFD reports pressure nonconvergence");check(a,!lab_fluid_ui_result(a,3),"failed trial publishes no replacement snapshot");lab_acceptance_control(a,"Pressure",0);break;
 case 39:lab_acceptance_control(a,"Velocity",0);break;
 case 40:lab_acceptance_control(a,"Temperature",0);break;
 case 41:{check(a,lab_ui_find(&a->ui,"Density",0,&(LabRect){0}),"failed trial restores last good gas display");LabFluidStudy st=*lab_fluid_study(lab_project(a->editor),2);st.iterations=4000;check(a,!lab_apply(a->editor,&(LabCommand){.kind=LAB_SET_FLUID_STUDY,.id=st.id,.fluid_study=st}).code,"restore bounded study");lab_acceptance_control(a,"Run CFD",0);break;}
 case 42:lab_acceptance_control(a,"Cancel",0);break;
 case 43:check(a,!lab_fluid_ui_result(a,3)&&lab_fluid_ui_result(a,2),"cancelled trial publishes no replacement snapshot");lab_acceptance_control(a,"Pressure",0);break;
 case 44:lab_acceptance_control(a,"Velocity",0);break;
 case 45:lab_acceptance_control(a,"Temperature",0);break;
 case 46:check(a,lab_ui_find(&a->ui,"Density",0,&(LabRect){0}),"cancel restores last good gas display");break;
 case 47:{LabComputeDevice device;LabComputeStatus status=lab_compute_device(&device);if(a->compute_backend!=LAB_COMPUTE_CPU||(!status.code&&device.available)){a->quit=true;break;}lab_acceptance_control(a,"Compute: CPU",0);break;}
 case 48:lab_acceptance_control(a,"Run CFD",0);break;
 case 49:check(a,strstr(a->status,"unavailable")!=NULL||strstr(a->status,"UNAVAILABLE")!=NULL,"unavailable CUDA reports actionable setup failure");check(a,!lab_fluid_ui_result(a,3),"unavailable backend publishes no snapshot");check(a,lab_ui_find(&a->ui,"Density",0,&(LabRect){0}),"unavailable CUDA preserves last good gas display and map");break;
 case 50:snprintf(a->path,sizeof a->path,"build/fluid-acceptance-current.lab");lab_acceptance_control(a,"Save",0);break;
 case 51:{LabEditor *next=lab_editor_create();check(a,next!=NULL,"allocate next project");if(!next)break;LabResult saved=lab_save(next,"build/fluid-acceptance-next.lab");lab_editor_destroy(next);check(a,!saved.code,"save current-format next project");LabResult opened=lab_app_open_project(a,"build/fluid-acceptance-next.lab");check(a,!opened.code,"open another current project after saving");check(a,!a->fluid&&!a->fluid_panel,"project switch releases old CFD fields and network/cache state");a->quit=true;break;}
 }}
