#include "lab/design.h"
#include "lab/format.h"
#include "lab/platform.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#define C(hex) {((hex>>16)&255)/255.f,((hex>>8)&255)/255.f,(hex&255)/255.f,1}
#define METRICS .tiny=4,.small=8,.normal=12,.large=24,.padding=16,.row=32,.section=24,.radius=6,.border_width=1,.control=32,.body=16,.small_text=13,.heading=24,.title=17,.mono=16,.numeric=16,\
    .t_display=30,.t_title=20,.t_headline=16,.t_body=14,.t_caption=13,.t_mono=14,.lead=1.35f,.h_pill=24,.h_row=24,.s1=4,.s2=8,.s3=12,.s4=16,.s5=24,.s6=32,.s7=48,.r_control=8,.r_card=12,.h_compact=28,.h_control=32,.h_primary=40,.toolbar_h=44,.status_h=44
static const LabDesign dark={
    .window=C(0x171a20),.surface=C(0x1e2229),.secondary=C(0x252a33),.raised=C(0x2d333e),.border=C(0x343b47),.border_strong=C(0x747e8d),.text=C(0xe8ecf2),.muted=C(0xa7b3c4),.disabled=C(0x8691a1),
    .accent=C(0x7bb8ef),.selection=C(0x294562),.hover=C(0x303a47),.active=C(0x355576),.success=C(0x7bc8a1),.warning=C(0xe9bc72),.error=C(0xf29698),.info=C(0x87bbef),
    .viewport=C(0x242b35),.grid_major=C(0x485565),.grid_minor=C(0x303b49),.axis={C(0xe88383),C(0x7ec2a1),C(0x82b1eb)},.plot={C(0x81b9f1),C(0xebbe79),C(0x9aceaa),C(0xc1a3e6),C(0xe990a1),C(0x83cecc)},.solid=C(0xb2bdcb),.edge=C(0x6f8196),.shadow=C(0x1d232b),METRICS,
    .primary=C(0x336ba3),.primary_hover=C(0x3977b0),.primary_active=C(0x2d5f90),.on_primary=C(0xffffff),.scrim={0.03f,0.04f,0.06f,0.55f},.ghost=C(0x8691a1),
    .success_bg=C(0x1f3a2e),.warning_bg=C(0x4a3a1c),.error_bg=C(0x4a2528),.info_bg=C(0x294562),.neutral_bg=C(0x2d333e),.dark=true};
static const LabDesign light={
    .window=C(0xe9edf2),.surface=C(0xf8fafc),.secondary=C(0xf0f3f7),.raised=C(0xffffff),.border=C(0xd8dfe8),.border_strong=C(0x7a899b),.text=C(0x223044),.muted=C(0x56677e),.disabled=C(0x778290),
    .accent=C(0x236ba3),.selection=C(0xdceafa),.hover=C(0xe7edf5),.active=C(0xc8def3),.success=C(0x28734e),.warning=C(0x8c5c1a),.error=C(0xb33545),.info=C(0x236ba3),
    .viewport=C(0xe9edf3),.grid_major=C(0xc3cdd9),.grid_minor=C(0xd9e0e9),.axis={C(0xb64751),C(0x338467),C(0x3278b7)},.plot={C(0x276fb0),C(0xa56420),C(0x2c805b),C(0x8258ac),C(0xb34061),C(0x267d88)},.solid=C(0xa4b0bf),.edge=C(0x465c73),.shadow=C(0xd7dfe9),METRICS,
    .primary=C(0x236ba3),.primary_hover=C(0x2a72ad),.primary_active=C(0x1c5a8c),.on_primary=C(0xffffff),.scrim={0.09f,0.12f,0.17f,0.35f},.ghost=C(0x778290),
    .success_bg=C(0xe0f1e7),.warning_bg=C(0xfdebcb),.error_bg=C(0xf8dfe2),.info_bg=C(0xdceafa),.neutral_bg=C(0xe7ebf1),.dark=false};
/* The live design is a copy of the chosen theme with the text size applied. */
static LabDesign live;static const LabDesign *base_theme=&dark;static bool ready;static LabThemeMode mode=LAB_THEME_SYSTEM;static LabTextSize text_size=LAB_TEXT_STANDARD;
static void rebuild(void){
    live=*base_theme;ready=true;
    if(text_size==LAB_TEXT_LARGE){live.t_display=34;live.t_title=24;live.t_headline=18;live.t_body=16;live.t_caption=15;live.t_mono=16;live.h_compact=32;live.h_control=36;live.h_primary=44;live.h_pill=28;live.h_row=28;live.toolbar_h=48;}
}
const LabDesign *lab_design(void){if(!ready)rebuild();return &live;}
void lab_theme_set(LabThemeMode m,bool system_dark){if(m>LAB_THEME_LIGHT)m=LAB_THEME_SYSTEM;mode=m;base_theme=(m==LAB_THEME_DARK||(m==LAB_THEME_SYSTEM&&system_dark))?&dark:&light;rebuild();}
void lab_text_size_set(LabTextSize size){if(size>=LAB_TEXT_SIZE_COUNT)size=LAB_TEXT_STANDARD;text_size=size;rebuild();}
LabTextSize lab_text_size_mode(void){return text_size;}
const char *lab_text_size_name(LabTextSize size){return size==LAB_TEXT_LARGE?"Large":"Standard";}
LabTextSize lab_text_size_load(void){char path[LAB_PATH_CAP],text[24]={0};if(!lab_state_path(path,sizeof path,"text_size.txt"))return LAB_TEXT_STANDARD;FILE *f=fopen(path,"r");if(f){if(!fgets(text,sizeof text,f))text[0]=0;fclose(f);}return !strncmp(text,"Large",5)?LAB_TEXT_LARGE:LAB_TEXT_STANDARD;}
bool lab_text_size_save(LabTextSize size){char path[LAB_PATH_CAP],temp[LAB_PATH_CAP];if(!lab_state_path(path,sizeof path,"text_size.txt")||!lab_state_path(temp,sizeof temp,"text_size.tmp"))return false;FILE *f=fopen(temp,"w");if(!f)return false;bool ok=fprintf(f,"%s\n",lab_text_size_name(size))>0;if(fclose(f))ok=false;if(ok)ok=rename(temp,path)==0;if(!ok)remove(temp);return ok;}
LabThemeMode lab_theme_mode(void){return mode;}
const char *lab_theme_name(LabThemeMode m){return m==LAB_THEME_DARK?"Dark":m==LAB_THEME_LIGHT?"Light":"System";}
LabThemeMode lab_theme_load(void){char path[LAB_PATH_CAP],text[24]={0};if(!lab_state_path(path,sizeof path,"appearance.txt"))return LAB_THEME_SYSTEM;FILE *f=fopen(path,"r");if(f){if(!fgets(text,sizeof text,f))text[0]=0;fclose(f);}return !strncmp(text,"Dark",4)?LAB_THEME_DARK:!strncmp(text,"Light",5)?LAB_THEME_LIGHT:LAB_THEME_SYSTEM;}
bool lab_theme_save(LabThemeMode m){char path[LAB_PATH_CAP],temp[LAB_PATH_CAP];if(!lab_state_path(path,sizeof path,"appearance.txt")||!lab_state_path(temp,sizeof temp,"appearance.tmp"))return false;FILE *f=fopen(temp,"w");if(!f)return false;bool ok=fprintf(f,"%s\n",lab_theme_name(m))>0;if(fclose(f))ok=false;if(ok)ok=rename(temp,path)==0;if(!ok)remove(temp);return ok;}
LabRect lab_inset(LabRect r,float p){p=fmaxf(0,fminf(p,fminf(r.w,r.h)/2));return (LabRect){r.x+p,r.y+p,fmaxf(0,r.w-2*p),fmaxf(0,r.h-2*p)};}
LabLayout lab_layout(LabRect r,bool vertical,float gap,float padding){return (LabLayout){.rect=lab_inset(r,padding),.gap=fmaxf(0,gap),.vertical=vertical};}
LabRect lab_layout_next(LabLayout *l,float size){float maximum=l->vertical?l->rect.h:l->rect.w;size=fmaxf(0,fminf(size,maximum-l->cursor));LabRect r=l->rect;if(l->vertical){r.y+=l->cursor;r.h=size;}else{r.x+=l->cursor;r.w=size;}l->cursor=fminf(maximum,l->cursor+size+l->gap);return r;}
LabRect lab_layout_remaining(const LabLayout *l){LabRect r=l->rect;if(l->vertical){r.y+=l->cursor;r.h=fmaxf(0,r.h-l->cursor);}else{r.x+=l->cursor;r.w=fmaxf(0,r.w-l->cursor);}return r;}
LabRect lab_layout_cell(LabRect r,unsigned i,unsigned count,float gap){if(!count||i>=count)return (LabRect){0};float w=fmaxf(0,(r.w-gap*(count-1))/count);return (LabRect){r.x+i*(w+gap),r.y,w,r.h};}
LabShell lab_shell_layout(float w,float h,float left,float right,bool console){
    /* the columns grow with the text size, as far as the window allows */
    float k=lab_design()->t_body/14.f,bar=lab_design()->toolbar_h,bottom=console?176:44;left=fmaxf(180*k,fminf(left*k,w*.25f));right=fmaxf(240*k,fminf(right*k,w*.3f));
    if(w<960){left=fminf(left,w*.22f);right=fminf(right,w*.29f);}float height=fmaxf(1,h-bar-bottom);
    return (LabShell){.navigation={0,bar,left,height},.workspace={left,bar,fmaxf(1,w-left-right),height},.inspector={w-right,bar,right,height},.status={0,h-bottom,w,44},.command={12,h-46,fmaxf(0,w-24),34},.left=left,.right=right};
}
bool lab_plot_point(const LabPlotTransform *t,double x,double y,float *px,float *py){if(!isfinite(x)||!isfinite(y)||t->x1<=t->x0||t->y1<=t->y0||t->rect.w<=0||t->rect.h<=0)return false;*px=t->rect.x+(float)((x-t->x0)/(t->x1-t->x0))*t->rect.w;*py=t->rect.y+t->rect.h-(float)((y-t->y0)/(t->y1-t->y0))*t->rect.h;return true;}
bool lab_plot_value(const LabPlotTransform *t,float px,float py,double *x,double *y){if(t->rect.w<=0||t->rect.h<=0||t->x1<=t->x0||t->y1<=t->y0)return false;*x=t->x0+(px-t->rect.x)/t->rect.w*(t->x1-t->x0);*y=t->y0+(t->rect.y+t->rect.h-py)/t->rect.h*(t->y1-t->y0);return isfinite(*x)&&isfinite(*y);}
static double quantity_scale(double value,const char *unit,const char **prefix){
    *prefix="";double v=fabs(value);if(!v||!isfinite(v))return 1;
    bool scale=!strcmp(unit,"m")||!strcmp(unit,"Pa")||!strcmp(unit,"N")||!strcmp(unit,"W")||!strcmp(unit,"J")||!strcmp(unit,"V")||!strcmp(unit,"A")||!strcmp(unit,"F")||!strcmp(unit,"s")||!strcmp(unit,"Hz")||!strcmp(unit,"Ω")||!strcmp(unit,"H");
    if(!scale)return 1;
    const char *prefixes[]={"n","µ","m","","k","M","G"};
    int power=(int)floor(log10(v)/3);if(power< -3)power=-3;if(power>3)power=3;
    *prefix=prefixes[power+3];return pow(1000,power);
}
static void quantity_at_scale(char *out,size_t cap,double value,const char *unit,double scale,const char *prefix){
    if(!isfinite(value)){snprintf(out,cap,"n/a");return;}
    snprintf(out,cap,"%.4g%s%s%s",value/scale,*unit?" ":"",prefix,unit);
}
void lab_format_quantity(char *out,size_t cap,double value,const char *unit){
    /* Phase UI-2 (R5): a length, force, stress, frequency or mass is formatted by the core library, whose digits follow the kind of quantity and never a rounding of ours. The units below, which the core has no
       kind for (volts, amperes, kelvin of a thermal network), keep the older formatter, and so does the CAD volume and area convention. */
    static const struct { const char *unit;LabFormatKind kind; } core[]={{"m",LAB_FQ_LENGTH},{"N",LAB_FQ_FORCE},{"Pa",LAB_FQ_STRESS},{"Hz",LAB_FQ_FREQUENCY},{"kg",LAB_FQ_MASS}};
    for(size_t i=0;i<sizeof core/sizeof *core;i++)if(!strcmp(unit,core[i].unit)){LabFormatted f;if(!lab_format_value(core[i].kind,value,-1,&f).code){snprintf(out,cap,"%s",f.text);return;}}
    if(!strcmp(unit,"m3")){snprintf(out,cap,"%.6g mm³",value*1e9);return;}
    if(!strcmp(unit,"m2")){snprintf(out,cap,"%.6g mm²",value*1e6);return;}
    const char *prefix;double scale=quantity_scale(value,unit,&prefix);quantity_at_scale(out,cap,value,unit,scale,prefix);
}
void lab_format_quantity_range(char *out,size_t cap,double lo,double hi,const char *unit){
    const char *prefix;double scale=quantity_scale(fmax(fabs(lo),fabs(hi)),unit,&prefix);char a[64],b[64];
    quantity_at_scale(a,sizeof a,lo,unit,scale,prefix);quantity_at_scale(b,sizeof b,hi,unit,scale,prefix);snprintf(out,cap,"%s – %s",a,b);
}
void lab_format_percent_change(char *out,size_t cap,double before,double after){
    if(!isfinite(before)||!isfinite(after)||fabs(before)<=fmax(1e-12,1e-9*fabs(after))){snprintf(out,cap,"n/a (reference ≈ 0)");return;}
    double percent=100*(after-before)/fabs(before);
    if(fabs(percent)>999)snprintf(out,cap,"%s999%%",percent<0?"<−":">");else snprintf(out,cap,"%+.3g%%",percent);
}
double lab_plot_tick_step(double span,unsigned intervals){
    if(!isfinite(span)||span<=0||!intervals)return 1;
    double raw=span/intervals,power=pow(10,floor(log10(raw))),f=raw/power;
    return (f<=1?1:f<=2?2:f<=2.5?2.5:f<=5?5:10)*power;
}

bool lab_parse_quantity(const char *text,const char *unit,double *value){
    char *end;double n=strtod(text,&end);if(end==text||!isfinite(n))return false;while(*end==' ')end++;
    double factor=1;const char *suffix=end;
    if(!strcmp(unit,"m")){if(!strcmp(suffix,"mm"))factor=.001;else if(!strcmp(suffix,"cm"))factor=.01;else if(!strcmp(suffix,"µm")||!strcmp(suffix,"um"))factor=1e-6;else if(!strcmp(suffix,"nm"))factor=1e-9;else if(!strcmp(suffix,"km"))factor=1e3;else if(*suffix&&strcmp(suffix,"m"))return false;}
    else if(*suffix&&strcmp(suffix,unit)){if(suffix[0]=='n'&&!strcmp(suffix+1,unit))factor=1e-9;else if(suffix[0]=='m'&&!strcmp(suffix+1,unit))factor=.001;else if(suffix[0]=='k'&&!strcmp(suffix+1,unit))factor=1000;else if(suffix[0]=='M'&&!strcmp(suffix+1,unit))factor=1e6;else if(suffix[0]=='G'&&!strcmp(suffix+1,unit))factor=1e9;else if(!strncmp(suffix,"µ",2)&&!strcmp(suffix+2,unit))factor=1e-6;else return false;}
    n*=factor;if(!isfinite(n))return false;*value=n;return true;
}
