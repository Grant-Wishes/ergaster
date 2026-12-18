#include "../app/app.h"
#include "lab/thermal.h"
#include "engineering_fields.h"
#include <errno.h>
#include <inttypes.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>

static void fail(LabApp *a,const char *message){LabResult r={.code=LAB_INVALID};snprintf(r.message,sizeof r.message,"%s",message);lab_app_status(a,r);}
static void apply(LabApp *a,LabCommand c){LabResult r=lab_apply(a->editor,&c);lab_app_status(a,r);if(!r.code){a->thermal_selected=r.id;a->simulation_running=false;}}
static bool number(LabApp *a,unsigned id,float x,float *y,const char *label,const char *unit,double *v){
    char text[96],out[128];snprintf(text,sizeof text,"%.9g %s",*v,unit);
    lab_text_size(&a->canvas,x,*y+4,label,lab_design()->muted,12,LAB_FONT_UI);
    bool edit=lab_ui_field(&a->ui,&a->canvas,id,(LabRect){x+142,*y,140,25},text,out,sizeof out);*y+=31;
    if(edit){double parsed;if(!lab_parse_quantity(out,unit,&parsed)){fail(a,"Invalid thermal quantity or unit");return false;}*v=parsed;}return edit;
}
static const LabThermalRuntime *runtime(LabApp *a){return lab_simulation_thermal(lab_experiment_runtime(a->run));}
static const LabProject *display_project(LabApp *a){LabSimulationInstance *s=lab_experiment_runtime(a->run);return s?lab_simulation_definition(s):lab_project(a->editor);}
static void range(LabApp *a,double *lo,double *hi){
    *lo=a->thermal_min;*hi=a->thermal_max;if(!a->thermal_auto&&*hi>*lo)return;
    const LabProject *p=display_project(a);const LabThermalRuntime *r=runtime(a);*lo=INFINITY;*hi=-INFINITY;
    for(size_t i=0;i<lab_thermal_node_count(p);i++){const LabThermalNode *n=lab_thermal_node_at(p,i);const LabThermalState *s=lab_thermal_state(r,n->id);double t=s?s->temperature:n->initial_temperature;*lo=fmin(*lo,t);*hi=fmax(*hi,t);}
    if(!isfinite(*lo)){*lo=293.15;*hi=303.15;}if(*hi-*lo<1)*hi=*lo+1;
}
static LabColor color(double f){/* Sequential blue/teal/yellow, no cyclic rainbow. */
    const LabColor stops[]={{.r=.12f,.g=.20f,.b=.42f,.a=1},{.r=.10f,.g=.62f,.b=.58f,.a=1},{.r=.98f,.g=.90f,.b=.30f,.a=1}};
    f=fmax(0,fmin(1,f))*2;unsigned k=f<1?0:1;double t=f-k;LabColor c=stops[k],d=stops[k+1];return (LabColor){c.r+(d.r-c.r)*(float)t,c.g+(d.g-c.g)*(float)t,c.b+(d.b-c.b)*(float)t,1};
}
bool lab_thermal_entity_color(LabApp *a,LabId entity,LabColor *out){
    if(!a->thermal_colors)return false;
    const LabProject *p=display_project(a);const LabThermalRuntime *r=runtime(a);double t=-INFINITY,lo,hi;
    for(size_t i=0;i<lab_thermal_node_count(p);i++){const LabThermalNode *n=lab_thermal_node_at(p,i);if(n->entity!=entity)continue;const LabThermalState *s=lab_thermal_state(r,n->id);t=fmax(t,s?s->temperature:n->initial_temperature);}
    if(!isfinite(t))return false;
    range(a,&lo,&hi);*out=color((t-lo)/(hi-lo));return true;
}
static bool marker(LabApp *a,LabId id,double *x,double *y){
    const LabProject *p=display_project(a);const LabThermalNode *n=lab_thermal_node(p,id);if(!n||!n->entity)return false;
    LabVec3 position=lab_matrix_point(lab_entity_matrix(p,n->entity),lab_vec(0,0,0));
    LabSimulationInstance *sim=lab_experiment_runtime(a->run);
    if(sim)for(size_t i=0;i<lab_simulation_diagnostics(sim)->bodies;i++){const LabBodyState *b=lab_simulation_body_at(sim,i);if(b->entity==n->entity){position=b->position;break;}}
    if(!lab_camera_project(&a->camera,a->viewport,position,x,y))return false;
    /* Screen-space annotation fan-out only; no geometric/thermal displacement. */
    unsigned offset=0;for(size_t i=0;i<lab_thermal_node_count(p);i++){const LabThermalNode *other=lab_thermal_node_at(p,i);if(other->id==id)break;if(other->entity==n->entity)offset++;}
    *x+=14;*y-=24+offset*32;return true;
}
static void markers(LabApp *a){
    const LabProject *p=display_project(a);const LabThermalRuntime *t=runtime(a);LabRect clip=a->canvas.clip;a->canvas.clip=a->viewport;
    for(size_t i=0;i<lab_thermal_connection_count(p);i++){const LabThermalConnection *c=lab_thermal_connection_at(p,i);double x,y,xx,yy,q=lab_thermal_connection_flow(t,c->id);if(!isfinite(q)||!marker(a,c->a,&x,&y)||!marker(a,c->b,&xx,&yy))continue;
        lab_line_2d(&a->canvas,(float)x,(float)y,(float)xx,(float)yy,2,lab_design()->warning);double dx=xx-x,dy=yy-y,length=hypot(dx,dy);if(length>1&&fabs(q)>1e-12){double sign=q>0?1:-1,px=(x+xx)*.5,py=(y+yy)*.5;dx*=sign/length;dy*=sign/length;lab_line_2d(&a->canvas,(float)px,(float)py,(float)(px-7*dx+4*dy),(float)(py-7*dy-4*dx),2,lab_design()->warning);lab_line_2d(&a->canvas,(float)px,(float)py,(float)(px-7*dx-4*dy),(float)(py-7*dy+4*dx),2,lab_design()->warning);}}
    for(size_t i=0;i<lab_thermal_node_count(p);i++){const LabThermalNode *n=lab_thermal_node_at(p,i);double x,y;if(!marker(a,n->id,&x,&y))continue;const LabThermalState *v=lab_thermal_state(t,n->id);char text[160];snprintf(text,sizeof text,"%s · %.2f K",n->name,v?v->temperature:n->initial_temperature);lab_circle(&a->canvas,(float)x,(float)y,5,lab_design()->accent);lab_text_size(&a->canvas,(float)x+10,(float)y-7,text,lab_design()->text,12,LAB_FONT_MONO);}
    a->canvas.clip=clip;
}
void lab_thermal_legend(LabApp *a){
    if(!a->thermal_colors||(a->workspace!=LAB_WORKSPACE_SIMULATE&&a->workspace!=LAB_WORKSPACE_ANALYZE))return;
    markers(a);double lo,hi;range(a,&lo,&hi);
    float x=a->viewport.x+a->viewport.w-250,y=a->viewport.y+160;lab_round_rect(&a->canvas,(LabRect){x-10,y-8,246,115},6,lab_design()->surface);
    lab_text_size(&a->canvas,x,y,"Temperature · K",lab_design()->text,14,LAB_FONT_UI);
    for(unsigned i=0;i<100;i++)lab_rect(&a->canvas,(LabRect){x+i*2.2f,y+28,2.3f,14},color((double)i/99));
    char text[128];snprintf(text,sizeof text,"%.3f — %.3f K",lo,hi);lab_text_size(&a->canvas,x,y+49,text,lab_design()->text,12,LAB_FONT_MONO);
    lab_text_size(&a->canvas,x,y+72,"Entity color = hottest attached node",lab_design()->muted,11,LAB_FONT_UI);
    lab_text_size(&a->canvas,x,y+88,runtime(a)?"Live frozen experiment":"Initial definition",lab_design()->muted,11,LAB_FONT_UI);
}
/* The left pane of the thermal view: the thermal nodes of the project with their temperature (the mechanics list that used to be here named bodies and joints, L7). */
void lab_thermal_list(LabApp *a){
    const LabProject *p=display_project(a);const LabThermalRuntime *r=runtime(a);float bottom=a->viewport.y+a->viewport.h;
    lab_text_size(&a->canvas,14,62,"Thermal network",lab_design()->text,17,LAB_FONT_UI);
    if(!lab_thermal_node_count(p)){lab_text_size(&a->canvas,14,100,"No thermal nodes yet",lab_design()->muted,14,LAB_FONT_UI);return;}
    for(size_t i=0;i<lab_thermal_node_count(p);i++){
        float y=94+(float)i*34;if(y+30>bottom-12)break;const LabThermalNode *n=lab_thermal_node_at(p,i);const LabThermalState *v=lab_thermal_state(r,n->id);char label[160],temperature[48];
        lab_format_quantity(temperature,sizeof temperature,v?v->temperature:n->initial_temperature,"K");snprintf(label,sizeof label,"%.60s · %s",n->name,temperature);
        if(lab_ui_tree_row(&a->ui,&a->canvas,(LabRect){8,y,a->viewport.x-16,30},LAB_ICON_MATERIAL,label,0,n->id==a->thermal_selected,false,false)){a->thermal_tab=0;a->thermal_selected=n->id;}
    }
}
void lab_thermal_ui(LabApp *a){
    const LabProject *p=lab_project(a->editor);float x=a->viewport.x+a->viewport.w+12,y=84;char line[256];
    if(a->workspace==LAB_WORKSPACE_ANALYZE){
        lab_text_size(&a->canvas,x,y,"Thermal results",lab_design()->text,17,LAB_FONT_UI);y+=32;
        if(lab_ui_button(&a->ui,&a->canvas,(LabRect){x,y,282,28},"Back to setup",false))lab_app_switch_workspace(a,LAB_WORKSPACE_SIMULATE);
        y+=40;
        const LabThermalRuntime *t=runtime(a);if(!t){lab_text_size(&a->canvas,x,y,"No live thermal result yet.",lab_design()->muted,14,LAB_FONT_UI);y+=25;lab_text_fit(&a->canvas,(LabRect){x,y,282,18},"Run the simulation in Study, then store it.",lab_design()->muted,13,LAB_FONT_UI);y+=26;if(lab_ui_button(&a->ui,&a->canvas,(LabRect){x,y,282,28},"Show recorded temperature channels",false))a->thermal_panel=false;return;}
        for(size_t i=0;i<lab_thermal_node_count(display_project(a));i++){const LabThermalNode *n=lab_thermal_node_at(display_project(a),i);const LabThermalState *v=lab_thermal_state(t,n->id);if(!v)continue;char quantity[64];lab_format_quantity(quantity,sizeof quantity,v->temperature,"K");snprintf(line,sizeof line,"%s · %s",n->name,quantity);lab_text_fit(&a->canvas,(LabRect){x,y,282,22},line,lab_design()->text,14,LAB_FONT_UI);y+=30;}
        return;
    }
    const char *tabs[]={"Nodes","Links","Boundaries","Materials","Feedback","Solver"};
    for(unsigned i=0;i<6;i++)if(lab_ui_button(&a->ui,&a->canvas,(LabRect){x+(i%3)*96,y+(i/3)*30,90,26},tabs[i],a->thermal_tab==i)){a->thermal_tab=i;a->thermal_selected=0;a->thermal_page=0;}
    y+=68;LabCommand c={0};size_t count=0,index=0;LabId first_node=lab_thermal_node_count(p)?lab_thermal_node_at(p,0)->id:0;
#define CHOOSE(label,typ,member,kind_value) case label: {count=lab_##member##_count(p);for(size_t i=0;i<count;i++)if(lab_##member##_at(p,i)->id==a->thermal_selected)index=i;const typ *v=count?lab_##member##_at(p,index):NULL;c.kind=kind_value;if(v){c.member=*v;c.id=v->id;}break;}
    switch(a->thermal_tab){
        CHOOSE(0,LabThermalNode,thermal_node,LAB_SET_THERMAL_NODE)
        CHOOSE(1,LabThermalConnection,thermal_connection,LAB_SET_THERMAL_CONNECTION)
        CHOOSE(2,LabThermalBoundary,thermal_boundary,LAB_SET_THERMAL_BOUNDARY)
        CHOOSE(3,LabThermalMaterial,thermal_material,LAB_SET_THERMAL_MATERIAL)
        CHOOSE(4,LabThermalCoupling,thermal_coupling,LAB_SET_THERMAL_COUPLING)
        CHOOSE(5,LabThermalSettings,thermal_settings,LAB_CONFIGURE_THERMAL)
    }
#undef CHOOSE
    a->thermal_selected=c.id;
    if(lab_ui_button(&a->ui,&a->canvas,(LabRect){x,y,84,26},"Previous",false)&&count>1){index=(index+count-1)%count;c.id=0;}
    if(lab_ui_button(&a->ui,&a->canvas,(LabRect){x+88,y,54,26},"Next",false)&&count>1){index=(index+1)%count;c.id=0;}
    if(!c.id&&count){switch(a->thermal_tab){
#define SELECT(k,n) case k:a->thermal_selected=lab_##n##_at(p,index)->id;break;
    SELECT(0,thermal_node) SELECT(1,thermal_connection) SELECT(2,thermal_boundary) SELECT(3,thermal_material) SELECT(4,thermal_coupling) SELECT(5,thermal_settings)
#undef SELECT
    }return;}
    if(lab_ui_button(&a->ui,&a->canvas,(LabRect){x+146,y,54,26},"New",false)){
        c.id=0;switch(a->thermal_tab){
        case 0:c.thermal_node=(LabThermalNode){.entity=a->selected,.version=1,.capacity=10,.initial_temperature=293.15,.maximum_temperature=373.15};strcpy(c.thermal_node.name,"Thermal node");break;
        case 1:if(lab_thermal_node_count(p)<2){fail(a,"Create two nodes before a connection");return;}c.thermal_connection=(LabThermalConnection){.a=first_node,.b=lab_thermal_node_at(p,1)->id,.conductance=1};break;
        case 2:c.thermal_boundary=(LabThermalBoundary){.node=first_node,.type=LAB_THERMAL_CONVECTION,.temperature=293.15,.coefficient=10,.area=.01};break;
        case 3:c.thermal_material=(LabThermalMaterial){.version=1,.specific_heat=1000,.conductivity=1,.emissivity=.9,.minimum_temperature=250,.maximum_temperature=400};strcpy(c.thermal_material.provenance,"Generic unverified example; replace with sourced values");for(size_t i=0;i<lab_material_count(p);i++){LabId id=lab_material_at(p,i)->id;bool used=false;for(size_t j=0;j<lab_thermal_material_count(p);j++)if(lab_thermal_material_at(p,j)->material==id)used=true;if(!used){c.thermal_material.material=id;break;}}if(!c.thermal_material.material){fail(a,"Create a Material without thermal data, or edit its existing record");return;}break;
        case 4:c.thermal_coupling=(LabThermalCoupling){.node=first_node,.version=1,.reference_temperature=293.15,.minimum_temperature=250,.maximum_temperature=450};for(size_t i=0;i<lab_device_count(p);i++){const LabElectricalDevice *d=lab_device_at(p,i);if(d->type==LAB_E_MOTOR||d->type==LAB_E_RESISTOR||d->type==LAB_E_BATTERY){bool used=false;for(size_t j=0;j<lab_thermal_coupling_count(p);j++)if(lab_thermal_coupling_at(p,j)->device==d->id)used=true;if(!used){c.thermal_coupling.device=d->id;break;}}}if(!c.thermal_coupling.device){fail(a,"No unlinked resistor, motor or battery; edit existing feedback");return;}break;
        case 5:c.thermal_settings=lab_thermal_defaults();break;
        }apply(a,c);return;
    }
    if(lab_ui_button(&a->ui,&a->canvas,(LabRect){x+204,y,78,26},"Delete",false)&&c.id){apply(a,(LabCommand){.kind=LAB_DELETE_THERMAL,.id=c.id});return;}y+=34;
    snprintf(line,sizeof line,"Definition %zu of %zu",count?index+1:0,count);lab_text_size(&a->canvas,x,y,line,lab_design()->muted,12,LAB_FONT_MONO);y+=28;
    bool changed=false;
    const char *record_names[]={"thermal.node","thermal.connection","thermal.boundary","thermal.material","thermal.coupling","thermal.settings"};
    const AgentRecord *record=lab_agent_record(record_names[a->thermal_tab]);
    if(c.id)changed=lab_engineering_fields(a,record,(char*)&c+record->offset,8100,a->thermal_page,x,&y,a->width-x-14);
    if(changed){if(a->thermal_tab==2&&c.thermal_boundary.type==LAB_THERMAL_RADIATION&&lab_thermal_boundary(p,c.id)->type!=LAB_THERMAL_RADIATION)c.thermal_boundary.coefficient=.8;apply(a,c);return;}
    if(lab_ui_button(&a->ui,&a->canvas,(LabRect){x,y,282,28},"More fields",false))a->thermal_page=(a->thermal_page+1)%lab_engineering_pages(record);
    y+=35;
    y+=12;if(lab_ui_button(&a->ui,&a->canvas,(LabRect){x,y,282,26},"Temperature map",a->thermal_colors))a->thermal_colors=!a->thermal_colors;y+=34;
    if(lab_ui_button(&a->ui,&a->canvas,(LabRect){x,y,282,26},a->thermal_auto?"Range: automatic":"Range: manual",a->thermal_auto))a->thermal_auto=!a->thermal_auto;
    y+=34;
    if(!a->thermal_auto){number(a,8160,x,&y,"Map minimum","K",&a->thermal_min);number(a,8161,x,&y,"Map maximum","K",&a->thermal_max);}
    if(a->thermal_tab==5&&runtime(a)){const LabThermalDiagnostics *d=lab_thermal_diagnostics(runtime(a));snprintf(line,sizeof line,"LIVE t %.5g s · ticks %" PRIu64,d->time,d->steps);lab_text_size(&a->canvas,x,y,line,lab_design()->accent,12,LAB_FONT_MONO);y+=24;snprintf(line,sizeof line,"Balance %.4g J · residual %.4g W",d->energy_residual,d->residual);lab_text_size(&a->canvas,x,y,line,lab_design()->muted,12,LAB_FONT_MONO);y+=24;snprintf(line,sizeof line,"Newton %u · roundoff %.3g W",d->nonlinear_iterations,d->roundoff_residual);lab_text_size(&a->canvas,x,y,line,lab_design()->warning,12,LAB_FONT_MONO);y+=24;}
    if(a->run)lab_text_size(&a->canvas,x,y,"Edits apply after Reset / next experiment",lab_design()->warning,12,LAB_FONT_UI);
}
