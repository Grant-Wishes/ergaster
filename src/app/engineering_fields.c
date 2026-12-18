/* One presentation path over the authoritative record catalogs. No UI schema. */
#include "engineering_fields.h"
#include "lab/structural.h"
#include <ctype.h>
#include <errno.h>
#include <limits.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>

void lab_field_label(char *out,size_t cap,const char *key){
    snprintf(out,cap,"%s",key);for(size_t i=0;out[i];i++)if(out[i]=='_'||out[i]=='.')out[i]=' ';
    if(*out)*out=(char)toupper((unsigned char)*out);
}
static const AgentField *named(const AgentRecord *r,const char *key){for(size_t i=0;i<r->field_count;i++)if(!strcmp(r->fields[i].name,key))return r->fields+i;return NULL;}
static bool visible(const AgentField *f){return strcmp(f->name,"id")&& !strstr(f->name,"version");}
unsigned lab_engineering_pages(const AgentRecord *r){unsigned count=0;for(size_t i=0;i<r->field_count;i++)count+=visible(r->fields+i);return (count+6)/7;}
void lab_record_name(const LabProject *p,const AgentRecord *r,const void *v,char *out,size_t cap){
    const AgentField *name=named(r,"name");if(name&&*((const char*)v+name->offset)){snprintf(out,cap,"%s",(const char*)v+name->offset);return;}
    const AgentField *material=named(r,"material"),*part=named(r,"part");
    if(material){const LabMaterial *m=lab_material(p,*(const LabId*)((const char*)v+material->offset));if(m){snprintf(out,cap,"%s",m->name);return;}}
    if(part){const LabEntity *e=lab_entity(p,*(const LabId*)((const char*)v+part->offset));if(e){snprintf(out,cap,"%s region",e->name);return;}}
    char label[80];lab_field_label(label,sizeof label,r->name);size_t ordinal=0;for(size_t i=0;i<r->count(p);i++)if(*(const LabId*)r->at(p,i)==*(const LabId*)v){ordinal=i+1;break;}
    snprintf(out,cap,"%s %zu",label,ordinal);
}
/* Catalog descriptions name the target record; unqualified study/region refers
   to its containing domain. Identity is never inferred from a user label. */
static const AgentRecord *reference(const AgentRecord *r,const AgentField *f){
    const char *d=f->description;char name[96];
    if(strstr(d,"parameter ID"))return lab_agent_record("parameter");
    if(strstr(d,"base material"))return lab_agent_record("material");
    if(strstr(d,"Part")||strstr(d,"entity")||!strcmp(f->name,"obstacle"))return lab_agent_record("entity");
    if(strstr(d,"generat")||!strcmp(f->name,"generator"))return lab_agent_record("feature");
    if(strstr(d,"sketch element"))return lab_agent_record("element");
    if(!strcmp(f->name,"thermal_node"))return lab_agent_record("thermal.node");
    if(!strcmp(f->name,"device"))return lab_agent_record("device");
    for(size_t i=0;i<lab_agent_record_count();i++){
        const AgentRecord *target=lab_agent_record_at(i);char words[96];snprintf(words,sizeof words,"%s",target->name);for(char *c=words;*c;c++)if(*c=='.')*c=' ';
        if(strchr(target->name,'.')&&(strstr(d,words)||strstr(d,target->name)))return target;
    }
    const char *dot=strchr(r->name,'.');if(dot){snprintf(name,sizeof name,"%.*s.%s",(int)(dot-r->name),r->name,f->name);const AgentRecord *target=lab_agent_record(name);if(target)return target;}
    return lab_agent_record(f->name);
}
static unsigned choices(const char *description,unsigned *values,char labels[][96]){
    unsigned count=0;const char *p=description;
    while(*p&&count<24){if((p==description||p[-1]==' '||p[-1]==','||p[-1]==';')&&isdigit((unsigned char)*p)){
        char *end;unsigned long value=strtoul(p,&end,10);
        if(*end==' '&&isalpha((unsigned char)end[1])){
            const char *start=end+1,*stop=start;while(*stop){if(stop>start&&stop[-1]==' '&&isdigit((unsigned char)*stop)){char *q;strtoul(stop,&q,10);if(*q==' '&&isalpha((unsigned char)q[1]))break;}stop++;}
            size_t n=(size_t)(stop-start);while(n&&(start[n-1]==' '||start[n-1]==','||start[n-1]==';'))n--;
            if(n>3&&!strncmp(start+n-3," or",3))n-=3;
            if(n>95)n=95;
            memcpy(labels[count],start,n);labels[count][n]=0;labels[count][0]=(char)toupper((unsigned char)labels[count][0]);values[count++]=(unsigned)value;p=stop;continue;
        }
    }p++;}return count>=2?count:0;
}
void lab_engineering_enum_name(const char *record,const char *field,unsigned value,char *out,size_t cap){
 const AgentRecord *r=lab_agent_record(record);const AgentField *f=r?named(r,field):NULL;unsigned values[24];char labels[24][96];unsigned count=f?choices(lab_agent_field_description(r,f),values,labels):0;
 snprintf(out,cap,"Unsupported value");for(unsigned i=0;i<count;i++)if(values[i]==value){char *suffix=strchr(labels[i],';');if(suffix)*suffix=0;snprintf(out,cap,"%s",labels[i]);break;}
}
bool lab_engineering_choice(LabApp *a,const char *description,unsigned *value,LabRect rect){
 unsigned values[24];char labels[24][96];unsigned count=choices(description,values,labels),index=0;if(!count)return false;while(index<count&&values[index]!=*value)index++;
 if(index<count){char *suffix=strchr(labels[index],';');if(suffix)*suffix=0;}
 lab_ui_tooltip(&a->ui,rect,description);if(!lab_ui_button(&a->ui,&a->canvas,rect,index<count?labels[index]:"Unsupported value",false))return false;*value=values[(index+1)%count];return true;
}
bool lab_engineering_enum(LabApp *a,const char *record,const char *field,unsigned *value,LabRect rect){
 const AgentRecord *r=lab_agent_record(record);const AgentField *f=r?named(r,field):NULL;return f&&lab_engineering_choice(a,lab_agent_field_description(r,f),value,rect);
}
const char *lab_engineering_unit(const AgentRecord *r,const AgentField *f,const void *data){
    const char *d=f->description;
    if(!strcmp(r->name,"structural.bc")&&(!strcmp(f->name,"x")||!strcmp(f->name,"y")||!strcmp(f->name,"z")))return "m";
    if(!strcmp(r->name,"structural.load")&&(!strcmp(f->name,"x")||!strcmp(f->name,"y")||!strcmp(f->name,"z"))){unsigned type=((const LabStructuralLoad*)data)->type;return type==1?"Pa":type==3?"m/s2":type==4?"Nm":type==5?"N/m":"N";}
    if(!strcmp(r->name,"thermal.boundary")&&!strcmp(f->name,"coefficient")&&((const LabThermalBoundary*)data)->type==3)return "";
    /* Longest unit first, bounded by punctuation or whitespace. */
    const char *units[]={"J/(kg K)","W/(m2 K)","W/(m K)","W/m3","W/m2","kg/m3","kg/s","rad/s","m3/s","m2/s2","m2/s","m/s2","m/s","Pa/m","Pa s","J/m3","1/K","1/s","W/K","J/K","m3","m2","Pa","Hz","rad","Nm","V","A","Ω","H","F","K","N","W","J","s","m"};
    for(size_t i=0;i<sizeof units/sizeof *units;i++){const char *p=d;while((p=strstr(p,units[i]))){char next=p[strlen(units[i])];if((p==d||p[-1]==' '||p[-1]==';')&&(!next||next==' '||next==';'||next==','))return units[i];p++;}}
    if(strstr(d,"kelvin"))return "K";
    return "";
}
/* The candidates of a reference field in catalog order, the name of the current one and the one after it (the picker steps through them). */
static void reference_resolve(LabApp *a,const AgentRecord *r,const AgentField *f,LabId value,char *name,size_t cap,LabId *first,LabId *next,bool *found){
    const LabProject *p=lab_project(a->editor);const AgentRecord *single=reference(r,f);const char *refs=strstr(f->description,"References: ");
    *first=0;*next=0;*found=value==0;snprintf(name,cap,"None");
    for(size_t k=0;k<lab_agent_record_count();k++){
        const AgentRecord *target=lab_agent_record_at(k);bool include=target==single;
        if(refs){include=false;const char *word=refs+12;while(*word&&*word!=';'){while(*word==' ')word++;size_t n=strcspn(word," ;");if(n==strlen(target->name)&&!strncmp(word,target->name,n))include=true;word+=n;if(!n)break;}}
        if(!include)continue;
        for(size_t i=0;i<target->count(p);i++){const void *item=target->at(p,i);LabId id=*(const LabId*)item;if(!*first)*first=id;if(*found&&!*next&&id!=value)*next=id;if(id==value){lab_record_name(p,target,item,name,cap);*found=true;}}
    }
    if(value&&!*found)snprintf(name,cap,"Missing reference");
}
static bool reference_picker(LabApp *a,const AgentRecord *r,const AgentField *f,LabId *value,LabRect rect){
    LabId first,next;bool found;char name[160];reference_resolve(a,r,f,*value,name,sizeof name,&first,&next,&found);
    bool changed=lab_ui_enabled_button(&a->ui,&a->canvas,rect,name,first!=0||*value!=0);
    if(changed)*value=(!*value||!found)?first:next;
    char help[160];snprintf(help,sizeof help,"%.100s · next selection · ID %llu",f->description,(unsigned long long)*value);lab_ui_tooltip(&a->ui,rect,help);return changed;
}
/* For the surfaces declared with the layout engine: the name of what a reference field points to, and the reference after it (a click steps through the candidates, as the picker does). */
bool lab_engineering_reference_name(LabApp *a,const char *record,const char *field,LabId value,char *name,size_t cap){
    const AgentRecord *r=lab_agent_record(record);const AgentField *f=r?named(r,field):NULL;if(!f)return false;
    LabId first,next;bool found;reference_resolve(a,r,f,value,name,cap,&first,&next,&found);return true;
}
LabId lab_engineering_reference_next(LabApp *a,const char *record,const char *field,LabId value){
    const AgentRecord *r=lab_agent_record(record);const AgentField *f=r?named(r,field):NULL;if(!f)return value;
    LabId first,next;bool found;char name[16];reference_resolve(a,r,f,value,name,sizeof name,&first,&next,&found);return (!value||!found)?first:next;
}
/* The same for a field with numbered choices ("0 off, 1 on"). */
void lab_engineering_choice_name(const char *description,unsigned value,char *out,size_t cap){
    unsigned values[24];char labels[24][96];unsigned count=choices(description,values,labels),index=0;snprintf(out,cap,"Unsupported value");
    while(index<count&&values[index]!=value){index++;}
    if(index<count){char *suffix=strchr(labels[index],';');if(suffix)*suffix=0;snprintf(out,cap,"%s",labels[index]);}
}
unsigned lab_engineering_choice_next(const char *description,unsigned value){
    unsigned values[24];char labels[24][96];unsigned count=choices(description,values,labels),index=0;if(!count)return value;
    while(index<count&&values[index]!=value){index++;}
    return values[(index+1)%count];
}
const char *lab_engineering_enum_description(const char *record,const char *field){
    const AgentRecord *r=lab_agent_record(record);const AgentField *f=r?named(r,field):NULL;return f?lab_agent_field_description(r,f):"";
}
bool lab_engineering_fields(LabApp *a,const AgentRecord *r,void *data,unsigned base,unsigned page,float x,float *y,float width){
    unsigned ordinal=0;bool changed=false;
    for(size_t i=0;i<r->field_count;i++){
        const AgentField *f=r->fields+i;if(!visible(f))continue;unsigned at=ordinal++;if(at/7!=page)continue;
        char label[96];lab_field_label(label,sizeof label,f->name);
        if(strlen(f->name)==1&&strstr(f->description,"origin"))snprintf(label,sizeof label,"Origin %c",(char)toupper((unsigned char)*f->name));
        LabRect label_rect={x,*y,width,19},control={x,*y+21,width,28};
        lab_text_fit(&a->canvas,label_rect,label,lab_design()->muted,13,LAB_FONT_UI);lab_ui_tooltip(&a->ui,label_rect,f->description);
        void *v=(char*)data+f->offset;unsigned id=base+(unsigned)i;
        if(f->type==AF_DOUBLE)changed|=lab_ui_quantity(&a->ui,&a->canvas,id,control,v,lab_engineering_unit(r,f,data));
        else if(f->type==AF_ID){
            changed|=reference_picker(a,r,f,v,control);
        }else if(f->type==AF_UINT&&!strcmp(f->name,"mask")){
            unsigned components=3;if(!strcmp(r->name,"structural.bc")){const LabStructuralStudy *study=lab_structural_study(lab_project(a->editor),((const LabStructuralBC*)data)->study);if(study&&study->idealization)components=6;}
            for(unsigned k=0;k<components;k++){bool on=(*(unsigned*)v&(1u<<k))!=0;const char *axis[]={"X","Y","Z","Rx","Ry","Rz"};if(lab_ui_toggle(&a->ui,&a->canvas,lab_layout_cell(control,k,components,3),axis[k],&on)){*(unsigned*)v^=1u<<k;changed=true;}}
        }else if(f->type==AF_UINT){
            unsigned values[24];char labels[24][96];const char *desc=lab_agent_field_description(r,f);unsigned count=choices(desc,values,labels),index=0;
            if(count){while(index<count&&values[index]!=*(unsigned*)v)index++;if(lab_ui_button(&a->ui,&a->canvas,control,index<count?labels[index]:"Unsupported value",false)){*(unsigned*)v=values[(index+1)%count];changed=true;}lab_ui_tooltip(&a->ui,control,desc);}
            else{char raw[32],out[64];snprintf(raw,sizeof raw,"%u",*(unsigned*)v);if(lab_ui_field(&a->ui,&a->canvas,id,control,raw,out,sizeof out)){char *end;errno=0;unsigned long n=strtoul(out,&end,10);if(!errno&&end!=out&&!*end&&*out!='-'&&n<=UINT_MAX){*(unsigned*)v=(unsigned)n;changed=true;}else lab_app_status(a,(LabResult){.code=LAB_INVALID,.message="Enter a nonnegative whole number"});}}
        }else if(f->type==AF_BOOL)changed|=lab_ui_toggle(&a->ui,&a->canvas,control,*(bool*)v?"Enabled":"Disabled",v);
        else if(f->type==AF_STRING){char out[1024];if(lab_ui_field(&a->ui,&a->canvas,id,control,v,out,sizeof out)){if(strlen(out)<f->width){strcpy(v,out);changed=true;}else lab_app_status(a,(LabResult){.code=LAB_INVALID,.message="Text exceeds the field limit"});}}
        *y+=57;
    }
    return changed;
}

void lab_scientific_axes(LabCanvas *c,const LabPlotTransform *p,const char *title,const char *xunit,const char *yunit){
    const LabDesign *d=lab_design();LabRect r=p->rect;lab_rect(c,r,d->raised);
    lab_text_fit(c,(LabRect){r.x,r.y-25,r.w,21},title,d->text,14,LAB_FONT_UI);
    double ys=lab_plot_tick_step(p->y1-p->y0,4),xs=lab_plot_tick_step(p->x1-p->x0,4);char text[80];
    for(double v=ceil(p->y0/ys)*ys;v<=p->y1+ys*1e-8;v+=ys){float x,y;if(!lab_plot_point(p,p->x0,v,&x,&y))break;lab_line_2d(c,r.x,y,r.x+r.w,y,1,d->border);lab_format_quantity(text,sizeof text,fabs(v)<ys*1e-8?0:v,yunit);lab_text_fit(c,(LabRect){r.x-85,y-7,79,20},text,d->muted,13,LAB_FONT_MONO);}
    for(double v=ceil(p->x0/xs)*xs;v<=p->x1+xs*1e-8;v+=xs){float x,y;if(!lab_plot_point(p,v,p->y0,&x,&y))break;lab_line_2d(c,x,r.y,x,r.y+r.h,1,d->border);lab_format_quantity(text,sizeof text,fabs(v)<xs*1e-8?0:v,xunit);lab_text_fit(c,(LabRect){x-20,r.y+r.h+7,90,20},text,d->muted,13,LAB_FONT_MONO);}
}
void lab_warning_callout(LabCanvas *c,LabRect area,float *y,const char *message){
    float width=fmaxf(40,area.w-38);const char *p=message;unsigned lines=0;
    while(*p){size_t n=lab_font_fit(LAB_FONT_UI,p,13,width);if(!n)n=1;while(p[n]&&n>1&&p[n]!=' ')n--;p+=n;while(*p==' ')p++;lines++;}
    float height=lines*19+16;lab_round_rect(c,(LabRect){area.x,*y,area.w,height},5,lab_design()->secondary);lab_rect(c,(LabRect){area.x,*y,3,height},lab_design()->warning);lab_icon(c,LAB_ICON_WARNING,(LabRect){area.x+9,*y+8,15,15},lab_design()->warning);
    p=message;float row=*y+8;while(*p){size_t n=lab_font_fit(LAB_FONT_UI,p,13,width);if(!n)n=1;while(p[n]&&n>1&&p[n]!=' ')n--;char line[512];if(n>=sizeof line)n=sizeof line-1;memcpy(line,p,n);line[n]=0;lab_text_size(c,area.x+31,row,line,lab_design()->warning,13,LAB_FONT_UI);row+=19;p+=n;while(*p==' ')p++;}*y+=height+8;
}
void lab_result_legend(LabCanvas *c,LabRect r,const char *quantity,const char *unit,double lo,double hi){
    const LabDesign *d=lab_design();char range[160];lab_format_quantity_range(range,sizeof range,lo,hi,unit);char title[256];snprintf(title,sizeof title,"%s · %s",quantity,range);lab_text_fit(c,(LabRect){r.x,r.y,r.w,22},title,d->text,14,LAB_FONT_UI);
    float w=fminf(320,r.w-24);for(unsigned i=0;i<100;i++){float f=i/99.f;lab_rect(c,(LabRect){r.x+i*w/100,r.y+27,w/100+.1f,12},(LabColor){.12f+.8f*f,.20f+.67f*f,.43f-.2f*f,1});}
    for(unsigned i=0;i<3;i++){float x=r.x+i*w/2;lab_line_2d(c,x,r.y+39,x,r.y+44,1,d->text);char value[64];lab_format_quantity(value,sizeof value,lo+(hi-lo)*i/2,unit);lab_text_fit(c,(LabRect){x-(i==2?90:i==1?45:0),r.y+47,100,20},value,d->muted,13,LAB_FONT_MONO);}
}

bool lab_engineering_reference(LabApp *a,const char *record,const char *field,LabId *value,float x,float *y,float width){
    const AgentRecord *r=lab_agent_record(record);const AgentField *f=r?named(r,field):NULL;if(!f)return false;
    char label[96];lab_field_label(label,sizeof label,field);
    lab_text_size(&a->canvas,x,*y,label,lab_design()->muted,13,LAB_FONT_UI);*y+=21;
    bool changed=reference_picker(a,r,f,value,(LabRect){x,*y,width,28});*y+=35;return changed;
}
