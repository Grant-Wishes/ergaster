#include "app.h"
#include "results.h"
#include "readable_ui.h"
#include <unistd.h>
#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

/* Scripted UI sessions for screenshots and layout measurements (never part of the acceptance checks). With LAB_UX_SCRIPT=<file> the application executes one command per few frames and holds at `shot`
   commands (LAB_ACCEPTANCE_HOLD_DIR, see tools/mac_window_shots.py) so that an external tool can capture the window; at every shot it also writes <name>.ui.json with the registry of controls, every
   text drawn (with the clip in force), and the audit of the shell tree. Commands:
     wait N | solves SECONDS | click "Label" [id] | clickxy X Y | move X Y | scroll X Y N | theme dark|light|system | textsize standard|large | key NAME [ctrl] [shift] | text STRING | field ID STRING | point X Y Z | drag X0 Y0 X1 Y1 | console TEXT | shot NAME | quit
   UI-4 v0.1, for the sessions with live agents (the window keeps serving the Engineering API while it waits; `shot` blocks it for the capture only):
     simple (the two-pane screen) | changes ask|auto (Agent changes, for this run) | until-file PATH SECONDS | until-said WORDS SECONDS (the sentence on the scene) | until "Label" SECONDS (a control drawn) */
static char lines[800][384];static unsigned count,pc,delay;static bool loaded;static LabTextLog text_log;
bool lab_ux_active(void){return getenv("LAB_UX_SCRIPT")!=NULL;}
void lab_ux_frame_begin(LabApp *a,LabRect reserved){lab_text_log_begin(&a->canvas,&text_log,reserved);}
void lab_ux_frame_end(LabApp *a){lab_text_log_end(&a->canvas);}
static void load(void){
    loaded=true;const char *path=getenv("LAB_UX_SCRIPT");if(!path)return;FILE *f=fopen(path,"r");if(!f)return;
    while(count<800&&fgets(lines[count],sizeof lines[0],f)){size_t n=strlen(lines[count]);while(n&&(lines[count][n-1]=='\n'||lines[count][n-1]=='\r'))lines[count][--n]=0;if(n&&lines[count][0]!='#')count++;}
    fclose(f);
}
static void escape(const char *in,char *out,size_t cap){size_t k=0;for(const char *p=in;*p&&k+2<cap;p++){if(*p=='"'||*p=='\\')out[k++]='\\';if((unsigned char)*p>=32)out[k++]=*p;}out[k]=0;}
static void dump(LabApp *a,const char *name){
    const char *dir=getenv("LAB_ACCEPTANCE_HOLD_DIR");if(!dir)return;char path[600];snprintf(path,sizeof path,"%s/%s.ui.json",dir,name);FILE *f=fopen(path,"w");if(!f)return;
    LabAudit au;lab_tree_audit(a->tree,&au);
    fprintf(f,"{\"name\":\"%s\",\"width\":%d,\"height\":%d,\"workspace\":%d,\"theme\":\"%s\",\"viewport\":[%g,%g,%g,%g],\n\"audit\":{\"total\":%u,\"nodes\":%u",name,a->width,a->height,(int)a->workspace,lab_theme_name(lab_theme_mode()),a->viewport.x,a->viewport.y,a->viewport.w,a->viewport.h,au.total,au.nodes);
    for(unsigned k=0;k<LAB_AUDIT_KINDS;k++)if(au.counts[k])fprintf(f,",\"%s\":%u",lab_audit_name((LabAuditKind)k),au.counts[k]);
    fprintf(f,"},\n\"controls\":[");
    for(unsigned i=0;i<a->ui.control_count;i++){const LabUiControl *c=&a->ui.controls[i];char esc[200];escape(c->label,esc,sizeof esc);fprintf(f,"%s{\"id\":%u,\"label\":\"%s\",\"x\":%g,\"y\":%g,\"w\":%g,\"h\":%g,\"layer\":%u,\"visible\":%d}",i?",":"",c->id,esc,c->rect.x,c->rect.y,c->rect.w,c->rect.h,c->layer,c->visible);}
    fprintf(f,"],\n\"texts\":[");
    for(unsigned i=0;i<text_log.count;i++){const LabTextRecord *t=&text_log.items[i];char esc[100];escape(t->text,esc,sizeof esc);fprintf(f,"%s{\"t\":\"%s\",\"x\":%g,\"y\":%g,\"w\":%g,\"h\":%g,\"cut\":%d,\"c\":\"%02x%02x%02x\",\"f\":%d,\"req\":%g}",i?",":"",esc,t->x,t->y,t->w,t->h,t->cut,(unsigned)(t->color.r*255+.5f),(unsigned)(t->color.g*255+.5f),(unsigned)(t->color.b*255+.5f),(int)t->face,t->requested);}
    fprintf(f,"],\"cut\":%u,\"outside_window\":%u,\"under_status\":%u}\n",text_log.cut,text_log.outside_window,text_log.under_reserved);fclose(f);
}
static void press(LabApp *a,int key,bool ctrl,bool shift){lab_app_event(a,&(LabEvent){.kind=LAB_EVENT_KEY,.key=key,.ctrl=ctrl,.shift=shift});}
void lab_ux_tick(LabApp *a){
    if(!loaded)load();
    if(pc>=count)return;
    if(delay){delay--;return;}
    char *line=lines[pc++];char cmd[32]={0};int off=0;sscanf(line,"%31s%n",cmd,&off);const char *arg=line+off;while(*arg==' ')arg++;
    if(!strcmp(cmd,"wait")){delay=(unsigned)atoi(arg);return;}
    if(!strcmp(cmd,"click")){char label[200]={0};unsigned id=0;if(*arg=='"'){const char *e=strchr(arg+1,'"');if(e){snprintf(label,sizeof label,"%.*s",(int)(e-arg-1),arg+1);id=(unsigned)atoi(e+1);}}else snprintf(label,sizeof label,"%s",arg);lab_acceptance_control(a,label,id);delay=4;return;}
    if(!strcmp(cmd,"clickxy")){float x,y;if(sscanf(arg,"%f %f",&x,&y)==2){lab_app_event(a,&(LabEvent){.kind=LAB_EVENT_MOVE,.x=x,.y=y});lab_app_event(a,&(LabEvent){.kind=LAB_EVENT_DOWN,.button=0,.x=x,.y=y});lab_app_event(a,&(LabEvent){.kind=LAB_EVENT_UP,.button=0,.x=x,.y=y});}delay=4;return;}
    if(!strcmp(cmd,"move")){float x,y;if(sscanf(arg,"%f %f",&x,&y)==2)lab_app_event(a,&(LabEvent){.kind=LAB_EVENT_MOVE,.x=x,.y=y});delay=2;return;}
    if(!strcmp(cmd,"scroll")){float x,y,n;if(sscanf(arg,"%f %f %f",&x,&y,&n)==3){lab_app_event(a,&(LabEvent){.kind=LAB_EVENT_MOVE,.x=x,.y=y});lab_app_event(a,&(LabEvent){.kind=LAB_EVENT_SCROLL,.x=x,.y=y,.scroll=n});}delay=3;return;}
    if(!strcmp(cmd,"theme")){lab_theme_set(!strcmp(arg,"light")?LAB_THEME_LIGHT:!strcmp(arg,"system")?LAB_THEME_SYSTEM:LAB_THEME_DARK,!strcmp(arg,"dark"));delay=3;return;}
    if(!strcmp(cmd,"textsize")){lab_text_size_set(!strcmp(arg,"large")?LAB_TEXT_LARGE:LAB_TEXT_STANDARD);delay=3;return;}
    if(!strcmp(cmd,"key")){char name[32]={0},m1[16]={0},m2[16]={0};sscanf(arg,"%31s %15s %15s",name,m1,m2);int key=0;
        if(!strcmp(name,"ENTER"))key=LAB_KEY_ENTER;else if(!strcmp(name,"ESC"))key=LAB_KEY_ESCAPE;else if(!strcmp(name,"TAB"))key=LAB_KEY_TAB;else if(!strcmp(name,"DOWN"))key=LAB_KEY_DOWN;else if(!strcmp(name,"UP"))key=LAB_KEY_UP;else key=toupper((unsigned char)name[0]);
        press(a,key,!strcmp(m1,"ctrl")||!strcmp(m2,"ctrl"),!strcmp(m1,"shift")||!strcmp(m2,"shift"));delay=3;return;}
    if(!strcmp(cmd,"text")){for(const char *p=arg;*p;p++)lab_app_event(a,&(LabEvent){.kind=LAB_EVENT_TEXT,.character=(unsigned char)*p});delay=2;return;}
    if(!strcmp(cmd,"field")){
        static int armed=-1;unsigned id=(unsigned)atoi(arg);while(*arg&&*arg!=' ')arg++;while(*arg==' ')arg++;
        if(armed!=(int)pc-1){armed=(int)pc-1;lab_acceptance_control(a,NULL,id);pc--;delay=3;return;}
        armed=-1;lab_app_event(a,&(LabEvent){.kind=LAB_EVENT_KEY,.key='A',.ctrl=true});for(const char *p=arg;*p;p++)lab_app_event(a,&(LabEvent){.kind=LAB_EVENT_TEXT,.character=(unsigned char)*p});lab_app_event(a,&(LabEvent){.kind=LAB_EVENT_KEY,.key=LAB_KEY_ENTER});delay=3;return;
    }
    if(!strcmp(cmd,"point")){double x,y,z,px,py;if(sscanf(arg,"%lf %lf %lf",&x,&y,&z)==3&&lab_camera_project(&a->camera,a->viewport,lab_vec(x,y,z),&px,&py)){lab_app_event(a,&(LabEvent){.kind=LAB_EVENT_MOVE,.x=(float)px,.y=(float)py});lab_app_event(a,&(LabEvent){.kind=LAB_EVENT_DOWN,.button=0,.x=(float)px,.y=(float)py});lab_app_event(a,&(LabEvent){.kind=LAB_EVENT_UP,.button=0,.x=(float)px,.y=(float)py});}delay=3;return;}
    if(!strcmp(cmd,"drag")){float x0,y0,x1,y1;if(sscanf(arg,"%f %f %f %f",&x0,&y0,&x1,&y1)==4){lab_app_event(a,&(LabEvent){.kind=LAB_EVENT_DOWN,.button=0,.x=x0,.y=y0});lab_app_event(a,&(LabEvent){.kind=LAB_EVENT_MOVE,.x=x1,.y=y1,.dx=x1-x0,.dy=y1-y0});lab_app_event(a,&(LabEvent){.kind=LAB_EVENT_UP,.button=0,.x=x1,.y=y1});}delay=3;return;}
    if(!strcmp(cmd,"console")){a->ui.focus=200;lab_app_event(a,&(LabEvent){.kind=LAB_EVENT_KEY,.key='A',.ctrl=true});for(const char *p=arg;*p;p++)lab_app_event(a,&(LabEvent){.kind=LAB_EVENT_TEXT,.character=(unsigned char)*p});lab_app_event(a,&(LabEvent){.kind=LAB_EVENT_KEY,.key=LAB_KEY_ENTER});delay=3;return;}
    if(!strcmp(cmd,"shot")){
        /* the mouse leaves the window content so that no hover state or tooltip is photographed */
        static int armed=-1;
        if(armed!=(int)pc-1){armed=(int)pc-1;lab_app_event(a,&(LabEvent){.kind=LAB_EVENT_MOVE,.x=1,.y=1});pc--;delay=4;return;}
        armed=-1;dump(a,arg);lab_acceptance_hold(a,arg);return;
    }
    if(!strcmp(cmd,"solves")){   /* solves SECONDS: hold the script until no job of the window is running (a solve in the background ends by itself), at most that long */
        static double until=0;if(!until)until=lab_monotonic_seconds()+atof(arg);
        if(lab_hub_active(a,0)&&lab_monotonic_seconds()<until){pc--;delay=10;return;}until=0;delay=6;return;}
    if(!strcmp(cmd,"simple")){lab_app_open_simple(a);delay=3;return;}
    if(!strcmp(cmd,"changes")){(void)lab_readable_set_auto_apply(a,!strcmp(arg,"auto"),false);delay=2;return;}
    if(!strcmp(cmd,"until-file")||!strcmp(cmd,"until-said")||!strcmp(cmd,"until")){   /* hold the script (not the window) until it holds, at most SECONDS; then go on either way and say so on stderr */
        static double until=0;char what[256]={0};double seconds=0;
        if(*arg=='"'){const char *e=strchr(arg+1,'"');if(e){snprintf(what,sizeof what,"%.*s",(int)(e-arg-1),arg+1);seconds=atof(e+1);}}
        else{const char *sp=strrchr(arg,' ');if(sp){snprintf(what,sizeof what,"%.*s",(int)(sp-arg),arg);seconds=atof(sp+1);}}
        if(!until)until=lab_monotonic_seconds()+seconds;
        bool ok=!strcmp(cmd,"until-file")?access(what,F_OK)==0:!strcmp(cmd,"until")?lab_ui_find(&a->ui,what,0,&(LabRect){0})
               :(a->readable&&strstr(a->readable->said,what)&&lab_monotonic_seconds()-a->readable->said_at<2);
        if(!ok&&lab_monotonic_seconds()<until){pc--;delay=6;return;}
        if(!ok)fprintf(stderr,"ux: %s %s: not after %.0f s\n",cmd,what,seconds);
        until=0;return;}
    if(!strcmp(cmd,"quit")){a->quit=true;return;}
}
