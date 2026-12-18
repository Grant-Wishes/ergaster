#include "../app/app.h"
#include "lab/electrical.h"
#include "lab/kit.h"
#include <inttypes.h>
#include "engineering_fields.h"
#include <math.h>
#include <stdlib.h>
#include <string.h>
#include <errno.h>
#define ui_ink (lab_design()->text)
#define ui_muted (lab_design()->muted)
#define ui_accent (lab_design()->accent)
#define ui_green (lab_design()->success)
static LabResult error(const char *text) {
    LabResult r= {
        .code=LAB_INVALID
    };
    snprintf(r.message,sizeof r.message,"%s",text);
    return r;
}
static void apply(LabApp *a,LabCommand c) {
    LabResult r=lab_apply(a->editor,&c);
    lab_app_status(a,r);
    if(!r.code)a->simulation_running=false;
}
static const LabMixedSignal *mixed(LabApp *a) {
    return lab_simulation_mixed(lab_experiment_runtime(a->run));
}
static const LabSchematicSymbol *symbol(const LabProject *p,LabId device) {
    for(size_t i=0;i<lab_symbol_count(p);i++)if(lab_symbol_at(p,i)->device==device)return lab_symbol_at(p,i);
    return NULL;
}
static void position(LabApp *a,LabId device,double *x,double *y) {
    const LabProject *p=lab_project(a->editor);
    const LabSchematicSymbol *s=symbol(p,device);
    size_t i=0;
    while(i<lab_device_count(p)&&lab_device_at(p,i)->id!=device)i++;
    double px=s?s->x:100+(i%3)*170,py=s?s->y:120+(i/3)*150;
    if(a->wire_dragging&&a->wire_drag_device==device) {
        px=a->wire_drag_x;
        py=a->wire_drag_y;
    }
    *x=a->viewport.x+a->wire_pan_x+px*a->wire_zoom;
    *y=a->viewport.y+a->wire_pan_y+py*a->wire_zoom;
}
void lab_electrical_terminal_position(LabApp *a,const LabElectricalTerminal *t,double *x,double *y) {
    position(a,t->device,x,y);
    const LabElectricalDevice *d=lab_device(lab_project(a->editor),t->device);
    bool right=d&&d->type==LAB_E_BRIDGE?t->ordinal>=2:t->ordinal%2;
    *x+=(right?60:-60)*a->wire_zoom;
    if(d&&d->type==LAB_E_BRIDGE)*y+=(t->ordinal%2?18:-18)*a->wire_zoom;
}
/* Axis-aligned schematic strokes; viewport clipping before canvas submission. */ static void stroke(LabApp *a,double x,double y,double X,double Y,LabColor color) {
    LabRect v=a->viewport;
    if(fabs(X-x)<1) {
        if(x<v.x||x>=v.x+v.w)return;
        double lo=fmax(fmin(y,Y),v.y),hi=fmin(fmax(y,Y),v.y+v.h);
        if(hi>lo)lab_rect(&a->canvas,(LabRect) {
            x-1,lo,2,hi-lo
        },color);
    }
    else  {
        if(y<v.y||y>=v.y+v.h)return;
        double lo=fmax(fmin(x,X),v.x),hi=fmin(fmax(x,X),v.x+v.w);
        if(hi>lo)lab_rect(&a->canvas,(LabRect) {
            lo,y-1,hi-lo,2
        },color);
    }
}
static LabResult connect_pair(LabApp *a,LabId first,LabId second) {
    const LabProject *p=lab_project(a->editor);
    const LabElectricalTerminal *ta=lab_terminal(p,first),*tb=lab_terminal(p,second);
    if(!ta||!tb||first==second)return error("Select two distinct terminals");
    LabId net=ta->net,other=tb->net;
    if(other&&lab_enet(p,other)->ground) {
        LabId swap=net;
        net=other;
        other=swap;
    }
    if(!net) {
        net=other;
        other=0;
    }
    LabResult r=lab_begin(a->editor);
    if(r.code)return r;
    if(!net) {
        LabCommand c= {
            .kind=LAB_SET_ENET
        };
        snprintf(c.enet.name,sizeof c.enet.name,"Net %" PRIu64,lab_next_id(p));
        r=lab_apply(a->editor,&c);
        net=r.id;
    }
    size_t count=lab_terminal_count(lab_project(a->editor));
    for(size_t i=0;!r.code&&i<count;i++) {
        LabElectricalTerminal t=*lab_terminal_at(lab_project(a->editor),i);
        if(t.id==first||t.id==second||(other&&t.net==other)) {
            t.net=net;
            r=lab_apply(a->editor,&(LabCommand) {
                .kind=LAB_SET_TERMINAL,.id=t.id,.terminal=t
            });
        }
    }
    if(!r.code)r=lab_apply(a->editor,&(LabCommand) {
        .kind=LAB_SET_WIRE,.wire= {
            .from=first,.to=second
        }
    });
    if(!r.code&&other&&other!=net)r=lab_apply(a->editor,&(LabCommand){.kind=LAB_DELETE_ELECTRICAL,.id=other});
    if(!r.code)r=lab_commit(a->editor);
    else if(lab_in_transaction(a->editor))(void)lab_rollback(a->editor);
    return r;
}
bool lab_electrical_event(LabApp *a,const LabEvent *e) {
    bool inside=lab_contains(a->viewport,e->x,e->y);
    if(a->workspace==LAB_WORKSPACE_CODE)return inside&&e->kind!=LAB_EVENT_KEY&&e->kind!=LAB_EVENT_TEXT;
    if(e->kind==LAB_EVENT_BLUR) {
        a->wire_dragging=false;
        a->drag_button=-1;
        return false;
    }
    if(e->kind==LAB_EVENT_UP) {
        if(a->wire_dragging&&a->wire_moved) {
            const LabSchematicSymbol *s=symbol(lab_project(a->editor),a->wire_drag_device);
            LabSchematicSymbol copy=s?*s:(LabSchematicSymbol) {
                .device=a->wire_drag_device
            };
            copy.x=a->wire_drag_x;
            copy.y=a->wire_drag_y;
            a->wire_dragging=false;
            apply(a,(LabCommand) {
                .kind=LAB_SET_SYMBOL,.id=copy.id,.symbol=copy
            });
        }
        a->wire_dragging=false;
        a->drag_button=-1;
        return inside;
    }
    if(e->kind==LAB_EVENT_MOVE) {
        if(a->wire_dragging) {
            a->wire_moved|=e->dx!=0||e->dy!=0;
            a->wire_drag_x+=e->dx/a->wire_zoom;
            a->wire_drag_y+=e->dy/a->wire_zoom;
            return true;
        }
        if(a->drag_button>=1) {
            a->wire_pan_x+=e->dx;
            a->wire_pan_y+=e->dy;
            return true;
        }
    }
    if(!inside)return false;
    if(e->kind==LAB_EVENT_SCROLL) {
        double old=a->wire_zoom;
        a->wire_zoom=fmax(.4,fmin(2.5,old*exp(e->scroll*.12)));
        double ratio=a->wire_zoom/old;
        a->wire_pan_x=(e->x-a->viewport.x)*(1-ratio)+a->wire_pan_x*ratio;
        a->wire_pan_y=(e->y-a->viewport.y)*(1-ratio)+a->wire_pan_y*ratio;
        return true;
    }
    if(e->kind!=LAB_EVENT_DOWN)return e->kind==LAB_EVENT_MOVE;
    if(e->button!=0) {
        a->drag_button=e->button;
        return true;
    }
    const LabProject *p=lab_project(a->editor);
    for(size_t i=0;i<lab_terminal_count(p);i++) {
        const LabElectricalTerminal *t=lab_terminal_at(p,i);
        double x,y;
        lab_electrical_terminal_position(a,t,&x,&y);
        if(hypot(e->x-x,e->y-y)<12) {
            a->electrical_selected=t->device;
            a->selected=lab_device(p,t->device)->entity;
            a->net_selected=t->net;
            if(a->connect_terminal) {
                LabId first=a->connect_terminal;
                a->connect_terminal=0;
                lab_app_status(a,connect_pair(a,first,t->id));
            }
            else a->connect_terminal=t->id;
            a->ui.clicked=false;
            lab_ui_clear_focus(&a->ui);
            return true;
        }
    }
    for(size_t i=0;i<lab_device_count(p);i++) {
        const LabElectricalDevice *d=lab_device_at(p,i);
        double x,y;
        position(a,d->id,&x,&y);
        if(fabs(e->x-x)<48*a->wire_zoom&&fabs(e->y-y)<38*a->wire_zoom) {
            a->electrical_selected=d->id;
            a->selected=d->entity;
            a->net_selected=0;
            a->connect_terminal=0;
            a->wire_drag_device=d->id;
            a->wire_dragging=true;
            a->wire_moved=false;
            a->wire_drag_x=(x-a->viewport.x-a->wire_pan_x)/a->wire_zoom;
            a->wire_drag_y=(y-a->viewport.y-a->wire_pan_y)/a->wire_zoom;
            a->ui.clicked=false;
            lab_ui_clear_focus(&a->ui);
            return true;
        }
    }
    a->connect_terminal=0;
    return true;
}
/* Schematic symbols are presentation only: terminal IDs and net topology remain authoritative. */
static void symbol_line(LabApp *a,double x,double y,float z,double X,double Y,double u,double v,LabColor c){lab_line_2d(&a->canvas,x+X*z,y+Y*z,x+u*z,y+v*z,1.8f,c);}
static void device_symbol(LabApp *a,const LabElectricalDevice *d,double x,double y,float z,LabColor c){
#define L(X,Y,U,V) symbol_line(a,x,y,z,X,Y,U,V,c)
    if(d->type==LAB_E_RESISTOR){L(-44,0,-28,0);for(int i=0;i<7;i++)L(-28+i*8,i?((i&1)?-9:9):0,-20+i*8,i==6?0:((i&1)?9:-9));L(28,0,44,0);}
    else if(d->type==LAB_E_CAPACITOR||d->type==LAB_E_BATTERY){L(-44,0,-8,0);L(8,0,44,0);L(-8,-20,-8,20);L(8,d->type==LAB_E_BATTERY?-11:-20,8,d->type==LAB_E_BATTERY?11:20);if(d->type==LAB_E_BATTERY){L(-25,-22,-15,-22);L(-20,-27,-20,-17);}}
    else if(d->type==LAB_E_INDUCTOR){L(-44,0,-30,0);for(int i=0;i<4;i++)for(int j=0;j<12;j++){double aa=LAB_PI+j*LAB_PI/12,bb=LAB_PI+(j+1)*LAB_PI/12;L(-22.5+i*15+7.5*cos(aa),7.5*sin(aa),-22.5+i*15+7.5*cos(bb),7.5*sin(bb));}L(30,0,44,0);}
    else if(d->type==LAB_E_MOTOR||d->type==LAB_E_VOLTAGE||d->type==LAB_E_CURRENT){for(unsigned i=0;i<48;i++){double aa=2*LAB_PI*i/48,bb=2*LAB_PI*(i+1)/48;L(25*cos(aa),25*sin(aa),25*cos(bb),25*sin(bb));}L(-44,0,-25,0);L(25,0,44,0);if(d->type==LAB_E_MOTOR)lab_text_size(&a->canvas,x-8*z,y-12*z,"M",c,23*z,LAB_FONT_UI);else if(d->type==LAB_E_VOLTAGE){L(-10,-8,0,-8);L(-5,-13,-5,-3);L(5,8,15,8);}else{L(-12,0,12,0);L(12,0,5,-6);L(12,0,5,6);}}
    else if(d->type==LAB_E_DIODE){L(-44,0,-15,0);L(-15,-18,-15,18);L(-15,-18,15,0);L(-15,18,15,0);L(15,-18,15,18);L(15,0,44,0);}
    else if(d->type==LAB_E_SWITCH){L(-44,0,-20,0);L(-20,0,20,-18);L(20,0,44,0);}
    else{L(-42,-30,42,-30);L(42,-30,42,30);L(42,30,-42,30);L(-42,30,-42,-30);lab_text_size(&a->canvas,x-28*z,y-10*z,d->type==LAB_E_BRIDGE?"H-bridge":"DAC",c,14*z,LAB_FONT_UI);}
#undef L
}

/* ---------- the Model chapter, section Circuit ---------- */
/* The schematic is drawn under the layout tree (lab_circuit_render, like the 3D scene of Shape) and moved by the pointer (lab_electrical_event); the source list, the short inspector, the floating palette
   and the popovers are declared with the engine (lab_circuit_*). Electrical warnings are drawn on the schematic: an open component is dashed and says so, a net with a single terminal says "Floating", the
   missing source and the missing ground are said once at the top. Running simulations is the business of Study: here the operating point (DC) can be drawn on the schematic, and the strip below
   carries the question. */
typedef enum { CIRC_NONE,CIRC_COMPONENT,CIRC_SOURCE,CIRC_WIRE,CIRC_GROUND } CircuitStep;
struct LabCircuitUi {
    bool dc_valid;uint64_t dc_revision;unsigned nets,devices;
    LabId net_id[48],device_id[48];double net_voltage[48],device_voltage[48],device_current[48];
};
bool lab_circuit_ui_init(LabApp *a){a->circuit=calloc(1,sizeof *a->circuit);return a->circuit!=NULL;}
void lab_circuit_ui_destroy(LabApp *a){free(a->circuit);a->circuit=NULL;}
enum { F_DEVICE_NAME=7001,F_DEVICE_PARAMETER=7010,F_WAVE=7051,F_NET_NAME=7100,F_SOLVER=7400 };

typedef struct { unsigned devices,nets,open_terminals,floating_nets,sources;bool ground; } Health;
static unsigned terminals_on(const LabProject *p,LabId net){unsigned n=0;for(size_t i=0;i<lab_terminal_count(p);i++)if(lab_terminal_at(p,i)->net==net)n++;return n;}
static Health health(const LabProject *p){
    Health h={.devices=(unsigned)lab_device_count(p),.nets=(unsigned)lab_enet_count(p)};
    for(size_t i=0;i<lab_terminal_count(p);i++)if(!lab_terminal_at(p,i)->net)h.open_terminals++;
    for(size_t i=0;i<lab_enet_count(p);i++){const LabElectricalNet *n=lab_enet_at(p,i);if(n->ground)h.ground=true;else if(terminals_on(p,n->id)<2)h.floating_nets++;}
    for(size_t i=0;i<lab_device_count(p);i++){unsigned type=lab_device_at(p,i)->type;if(type==LAB_E_VOLTAGE||type==LAB_E_CURRENT||type==LAB_E_BATTERY)h.sources++;}
    return h;
}
static unsigned open_on(const LabProject *p,const LabElectricalDevice *d){
    unsigned n=0;for(unsigned k=0;k<lab_device_terminal_count(d->type);k++){const LabElectricalTerminal *t=lab_device_terminal(p,d->id,k);if(t&&!t->net)n++;}return n;
}
/* The natural next step: components first, then something to drive them, then wires, then a reference. */
static CircuitStep next_step(const LabProject *p){
    Health h=health(p);
    if(!h.devices)return CIRC_COMPONENT;
    if(!h.sources)return CIRC_SOURCE;
    if(h.open_terminals||h.floating_nets)return CIRC_WIRE;
    if(!h.ground)return CIRC_GROUND;
    return CIRC_NONE;
}
bool lab_circuit_wants_primary(LabApp *a){CircuitStep s=next_step(lab_project(a->editor));return s==CIRC_COMPONENT||s==CIRC_SOURCE||s==CIRC_GROUND;}

/* ---------- actions ---------- */
static void add_device(LabApp *a,unsigned type){
    const LabProject *p=lab_project(a->editor);
    LabElectricalDevice d=lab_device_default(type);
    snprintf(d.name,sizeof d.name,"%s %" PRIu64,type==LAB_E_DAC?"DAC":lab_device_type_name(d.type),lab_next_id(p));
    d.entity=a->selected;
    if(d.type==LAB_E_MOTOR){const LabJointDefinition *j=lab_joint_at(p,0);d.joint=j?j->id:0;}
    LabResult r=lab_apply(a->editor,&(LabCommand){.kind=LAB_SET_DEVICE,.device=d});
    lab_app_status(a,r);
    if(!r.code){a->electrical_selected=r.id;a->net_selected=0;a->wire_fitted=false;a->simulation_running=false;}
}
static void add_net(LabApp *a,bool ground){
    const LabProject *p=lab_project(a->editor);LabCommand c={.kind=LAB_SET_ENET};c.enet.ground=ground;
    snprintf(c.enet.name,sizeof c.enet.name,ground?"Ground":"Net %" PRIu64,lab_next_id(p));
    LabResult r=lab_apply(a->editor,&c);lab_app_status(a,r);
    if(!r.code){a->net_selected=r.id;a->electrical_selected=0;a->simulation_running=false;}
}
static void delete_selected(LabApp *a){
    LabId id=a->net_selected?a->net_selected:a->electrical_selected;if(!id)return;
    apply(a,(LabCommand){.kind=LAB_DELETE_ELECTRICAL,.id=id});a->net_selected=a->electrical_selected=0;a->connect_terminal=0;
}
static void fit(LabApp *a){
    const LabProject *p=lab_project(a->editor);LabRect v=a->viewport;a->wire_fitted=true;
    double loX=1e30,loY=1e30,hiX=-1e30,hiY=-1e30;
    for(size_t i=0;i<lab_device_count(p);i++){const LabSchematicSymbol *s=symbol(p,lab_device_at(p,i)->id);double x=s?s->x:100+(i%3)*170,y=s?s->y:120+(i/3)*150;loX=fmin(loX,x);hiX=fmax(hiX,x);loY=fmin(loY,y);hiY=fmax(hiY,y);}
    if(loX<=hiX){a->wire_zoom=fmin(1.6,fmax(.4,fmin((v.w-60)/(hiX-loX+200),(v.h-170)/(hiY-loY+190))));a->wire_pan_x=v.w*.5-(loX+hiX)*a->wire_zoom*.5;a->wire_pan_y=v.h*.5-12-(loY+hiY)*a->wire_zoom*.5;}
}
/* The operating point, kept for drawing on the schematic until the circuit is edited. */
static void solve_dc(LabApp *a){
    const LabProject *p=lab_project(a->editor);struct LabCircuitUi *u=a->circuit;LabCircuit *c=NULL;
    LabResult r=lab_circuit_create(p,&c);if(!r.code)r=lab_circuit_dc(c);
    if(!r.code){
        u->nets=u->devices=0;
        for(size_t i=0;i<lab_enet_count(p)&&u->nets<48;i++){u->net_id[u->nets]=lab_enet_at(p,i)->id;u->net_voltage[u->nets++]=lab_circuit_voltage(c,lab_enet_at(p,i)->id);}
        for(size_t i=0;i<lab_device_count(p)&&u->devices<48;i++){const LabDeviceState *s=lab_circuit_device(c,lab_device_at(p,i)->id);if(!s)continue;u->device_id[u->devices]=lab_device_at(p,i)->id;u->device_voltage[u->devices]=s->voltage;u->device_current[u->devices++]=s->current;}
        u->dc_valid=true;u->dc_revision=lab_project_revision(p);
        const LabDeviceState *d=lab_circuit_device(c,a->electrical_selected);
        if(d)snprintf(r.message,sizeof r.message,"DC: %.9g V, %.9g A, %.9g W",d->voltage,d->current,d->power);
        else snprintf(r.message,sizeof r.message,"DC converged: %zu unknowns",lab_circuit_diagnostics(c)->unknowns);
    }else u->dc_valid=false;
    lab_app_status(a,r);
    if(c)lab_circuit_destroy(c);
}
static bool dc_shown(const LabApp *a,const LabProject *p){return a->circuit->dc_valid&&a->circuit->dc_revision==lab_project_revision(p);}

/* ---------- the schematic ---------- */
static float pill(LabCanvas *c,float x,float y,const char *text,LabColor fg,LabColor bg){
    const LabDesign *d=lab_design();float size=d->t_caption,w=ceilf(lab_font_width_w(LAB_FONT_UI,text,size,LAB_WEIGHT_MEDIUM))+16,h=roundf(size*1.3f)+8;
    lab_round_rect(c,(LabRect){roundf(x),roundf(y),w,h},h*.5f,bg);lab_text_weight(c,roundf(x)+8,roundf(y)+(h-size)*.5f-1,text,fg,size,LAB_FONT_UI,LAB_WEIGHT_MEDIUM);return w;
}
static void dashed(LabCanvas *c,float x0,float y0,float x1,float y1,LabColor color){
    float length=hypotf(x1-x0,y1-y0);if(length<1)return;float ux=(x1-x0)/length,uy=(y1-y0)/length;
    for(float at=0;at<length;at+=9){float end=fminf(length,at+5);lab_line_2d(c,x0+ux*at,y0+uy*at,x0+ux*end,y0+uy*end,1.6f,color);}
}
static LabRect clip_to(LabRect a,LabRect b){float x=fmaxf(a.x,b.x),y=fmaxf(a.y,b.y);return (LabRect){x,y,fmaxf(0,fminf(a.x+a.w,b.x+b.w)-x),fmaxf(0,fminf(a.y+a.h,b.y+b.h)-y)};}
void lab_circuit_render(LabApp *a){
    const LabProject *p=lab_project(a->editor);const LabDesign *d=lab_design();LabCanvas *c=&a->canvas;LabRect v=a->viewport,old=c->clip;
    c->clip=clip_to(v,old);
    lab_rect(c,v,d->viewport);
    if(!a->wire_fitted)fit(a);
    float z=(float)a->wire_zoom,grid=25*z;
    if(grid>=8)for(double x=v.x+fmod(a->wire_pan_x,grid);x<v.x+v.w;x+=grid)for(double y=v.y+fmod(a->wire_pan_y,grid);y<v.y+v.h;y+=grid)lab_rect(c,(LabRect){(float)x,(float)y,1,1},d->grid_major);
    /* Deterministic net spanning lines are a view of topology, not its definition. */
    for(size_t i=0;i<lab_enet_count(p);i++){
        const LabElectricalNet *n=lab_enet_at(p,i);const LabElectricalTerminal *first=NULL;
        for(size_t j=0;j<lab_terminal_count(p);j++){
            const LabElectricalTerminal *t=lab_terminal_at(p,j);if(t->net!=n->id)continue;
            if(!first){first=t;continue;}
            double x,y,X,Y;lab_electrical_terminal_position(a,first,&x,&y);lab_electrical_terminal_position(a,t,&X,&Y);
            LabColor color=n->id==a->net_selected?d->accent:d->edge;
            const LabElectricalDevice *fd=lab_device(p,first->device),*td=lab_device(p,t->device);bool fr=fd->type==LAB_E_BRIDGE?first->ordinal>=2:first->ordinal%2,tr=td->type==LAB_E_BRIDGE?t->ordinal>=2:t->ordinal%2;
            double bend=fr==tr?(fr?fmax(x,X)+18:fmin(x,X)-18):(x+X)/2;
            stroke(a,x,y,bend,y,color);stroke(a,bend,y,bend,Y,color);stroke(a,bend,Y,X,Y,color);
        }
    }
    bool dc=dc_shown(a,p);const struct LabCircuitUi *u=a->circuit;
    for(size_t i=0;i<lab_device_count(p);i++){
        const LabElectricalDevice *dev=lab_device_at(p,i);double x,y;position(a,dev->id,&x,&y);
        if(x-80*z>v.x+v.w||x+80*z<v.x||y-80*z>v.y+v.h||y+80*z<v.y)continue;
        bool selected=dev->id==a->electrical_selected;unsigned open=open_on(p,dev),terminals=lab_device_terminal_count(dev->type);
        LabColor ink=selected?d->accent:d->text;
        LabRect box={(float)x-47*z,(float)y-33*z,94*z,66*z};
        lab_round_rect(c,box,6,selected?d->selection:d->raised);
        if(open)for(unsigned k=0;k<4;k++){float xs[5]={box.x,box.x+box.w,box.x+box.w,box.x,box.x},ys[5]={box.y,box.y,box.y+box.h,box.y+box.h,box.y};dashed(c,xs[k],ys[k],xs[k+1],ys[k+1],d->warning);}
        device_symbol(a,dev,x,y,z,ink);
        {float nw=fminf(148*z,ceilf(lab_font_width_w(LAB_FONT_UI,dev->name,d->t_caption,LAB_WEIGHT_MEDIUM)));lab_text_fit_w(c,(LabRect){roundf((float)x-nw*.5f),(float)y-58*z-(float)d->t_caption,nw,roundf(d->t_caption*1.4f)},dev->name,ink,d->t_caption,LAB_FONT_UI,LAB_WEIGHT_MEDIUM);}
        const LabDeviceState *live=mixed(a)?lab_circuit_device(lab_mixed_circuit(mixed(a)),dev->id):NULL;
        if(live){char values[64];snprintf(values,sizeof values,"%.3g V · %.3g A",live->voltage,live->current);lab_text_fit(c,(LabRect){(float)x-74*z,(float)y+40*z,148*z,22},values,d->success,d->t_caption,LAB_FONT_MONO);}
        else if(dc)for(unsigned k=0;k<u->devices;k++)if(u->device_id[k]==dev->id){char vs[40],as[40],text[96];lab_format_quantity(vs,sizeof vs,u->device_voltage[k],"V");lab_format_quantity(as,sizeof as,u->device_current[k],"A");snprintf(text,sizeof text,"%s · %s",vs,as);lab_text_fit(c,(LabRect){(float)x-74*z,(float)y+40*z,148*z,22},text,d->accent,d->t_caption,LAB_FONT_MONO);}
        if(open&&!dc&&!live)pill(c,(float)x-34,(float)y+42*z,open==terminals?"Not connected":"Terminal open",d->warning,d->warning_bg);
        for(unsigned k=0;k<terminals;k++){
            const LabElectricalTerminal *t=lab_device_terminal(p,dev->id,k);double X,Y;lab_electrical_terminal_position(a,t,&X,&Y);
            stroke(a,x+((dev->type==LAB_E_BRIDGE?k>=2:k%2)?45:-45)*z,Y,X,Y,ink);
            const LabElectricalNet *n=lab_enet(p,t->net);bool waiting=t->id==a->connect_terminal;
            if(!t->net){lab_circle(c,(float)X,(float)Y,6.5f,d->warning);lab_circle(c,(float)X,(float)Y,4.5f,d->viewport);}   /* an open terminal is a ring: the next thing to connect */
            lab_circle(c,(float)X,(float)Y,3.5f,waiting?d->accent:t->net?d->edge:d->warning);
            if(n&&n->ground){stroke(a,X,Y,X,Y+18*z,ink);stroke(a,X-8*z,Y+18*z,X+8*z,Y+18*z,ink);stroke(a,X-4*z,Y+23*z,X+4*z,Y+23*z,ink);}
            if(n&&!n->ground&&terminals_on(p,n->id)<2)pill(c,(float)X-26,(float)Y+8*z,"Floating",d->warning,d->warning_bg);
            if(z>=.7f){char terminal[16];snprintf(terminal,sizeof terminal,"%u",k);lab_text_size(c,(float)X-4*z,(float)Y-24*z,terminal,d->muted,d->t_caption,LAB_FONT_MONO);}
            if(dc&&n)for(unsigned j=0;j<u->nets;j++)if(u->net_id[j]==n->id){char vs[40];lab_format_quantity(vs,sizeof vs,u->net_voltage[j],"V");lab_text_weight(c,(float)X+6,(float)Y-30*z,vs,d->accent,d->t_caption,LAB_FONT_MONO,LAB_WEIGHT_MEDIUM);}
        }
    }
    /* what the circuit as a whole is missing, once, under the title */
    Health h=health(p);float y=v.y+74;
    if(h.devices&&!h.sources){pill(c,v.x+12,y,"No source: nothing drives this circuit",d->warning,d->warning_bg);y+=roundf(d->t_caption*1.3f)+8+6;}
    if(h.devices&&h.nets&&!h.ground){pill(c,v.x+12,y,"No ground: nets need a 0 V reference",d->warning,d->warning_bg);}
    c->clip=old;
}

/* ---------- declaration ---------- */
static const char *step_hint(const LabApp *a,CircuitStep s){
    if(a->connect_terminal)return "Click the second terminal · a click on empty space cancels";
    switch(s){
    case CIRC_COMPONENT:return "Add a component to start the circuit";
    case CIRC_SOURCE:return "Add a voltage or current source to drive the circuit";
    case CIRC_WIRE:return "Click a terminal, then another, to connect them";
    case CIRC_GROUND:return "Add a ground: the circuit needs a 0 V reference";
    default:return (a->electrical_selected||a->net_selected)?"Drag a component to move it · click its terminals to wire":"Select a component to edit its values";
    }
}
void lab_circuit_centre(LabApp *a,LabRect view){
    LabTree *t=a->tree;const LabProject *p=lab_project(a->editor);(void)view;
    if(!a->electrical_selected&&!a->net_selected&&a->selected)for(size_t i=0;i<lab_device_count(p);i++)if(lab_device_at(p,i)->entity==a->selected){a->electrical_selected=lab_device_at(p,i)->id;break;}
    Health h=health(p);char sub[128];snprintf(sub,sizeof sub,"%u component%s · %u net%s",h.devices,h.devices==1?"":"s",h.nets,h.nets==1?"":"s");
    lab_open(t,(LabNodeSpec){.id="titles",.axis=LAB_LAY_COLUMN,.w=LAB_FILL,.h=LAB_FILL,.pad=12,.gap=2,.cross=LAB_CROSS_START,.main=LAB_MAIN_START});
    lab_leaf(t,(LabNodeSpec){.id="name",.text="Circuit",.w=((LabSize){LAB_SZ_FIT,0,0,420}),.ts={.size=lab_design()->t_headline,.role=LAB_ROLE_TEXT,.min_chars=6}});
    lab_leaf(t,(LabNodeSpec){.id="sub",.text=sub,.w=((LabSize){LAB_SZ_FIT,0,0,420}),.ts={.size=lab_design()->t_caption,.role=LAB_ROLE_MUTED,.min_chars=6}});
    lab_close(t);
}
void lab_circuit_hud(LabApp *a,LabRect view){
    LabTree *t=a->tree;const LabProject *p=lab_project(a->editor);CircuitStep step=next_step(p);
    lab_layer_begin(t,(LabLayerSpec){.layer=LAB_LAYER_HUD,.place=LAB_PLACE_INSIDE_TOP_RIGHT,.anchor=view,.id="cviews",.w=((LabSize){LAB_SZ_FIT,0,0,fmaxf(80,view.w*.55f)})});
    lab_open(t,(LabNodeSpec){.id="cviews",.axis=LAB_LAY_ROW,.pad=4,.gap=2,.paint=LAB_PAINT_HUD,.cross=LAB_CROSS_CENTER});
    lab_model_tool(t,"cview",0,"Fit",0,false,false);lab_model_tool(t,"cview",1,"Check DC",lab_device_count(p)?0:LAB_NODE_DISABLED,false,false);
    lab_close(t);lab_layer_end(t);
    lab_layer_begin(t,(LabLayerSpec){.layer=LAB_LAYER_HUD,.place=LAB_PLACE_INSIDE_BOTTOM,.anchor=view,.id="cpalette",.w=((LabSize){LAB_SZ_FIT,0,0,fmaxf(120,view.w-24)})});
    lab_open(t,(LabNodeSpec){.id="cpalette",.axis=LAB_LAY_COLUMN,.pad=6,.gap=4,.paint=LAB_PAINT_HUD,.cross=LAB_CROSS_CENTER});
    lab_open(t,(LabNodeSpec){.id="ctools",.axis=LAB_LAY_ROW,.gap=2,.cross=LAB_CROSS_CENTER});
    lab_model_tool(t,"ctool",0,"Component",0,step==CIRC_COMPONENT||step==CIRC_SOURCE,true);
    lab_model_tool(t,"ctool",1,"Net",0,false,false);
    lab_model_tool(t,"ctool",2,"Ground",0,step==CIRC_GROUND,false);
    lab_model_tool(t,"ctool",3,"Delete",(a->electrical_selected||a->net_selected)?0:LAB_NODE_DISABLED,false,false);
    lab_close(t);
    lab_leaf(t,(LabNodeSpec){.id="hint",.text=step_hint(a,step),.ts={.size=lab_design()->t_caption,.role=step==CIRC_NONE&&!a->connect_terminal?LAB_ROLE_MUTED:LAB_ROLE_ACCENT,.align=LAB_TEXT_CENTERED,.min_chars=8}});
    lab_close(t);lab_layer_end(t);
}

/* ---------- inspector ---------- */
static const char *const methods[]={"Backward Euler","Trapezoidal","BDF2"};
static void device_view(LabApp *a,const LabElectricalDevice *d){
    LabTree *t=a->tree;const LabProject *p=lab_project(a->editor);const struct LabCircuitUi *u=a->circuit;bool details=lab_model_details_open(a);
    char subtitle[96],label[128];unsigned open=open_on(p,d),terminals=lab_device_terminal_count(d->type);
    snprintf(subtitle,sizeof subtitle,"%s · %u terminal%s",d->type==LAB_E_DAC?"DAC":lab_device_type_name(d->type),terminals,terminals==1?"":"s");
    lab_model_header(a,d->name,subtitle,true);
    if(open==terminals)snprintf(label,sizeof label,"Not connected");else if(open)snprintf(label,sizeof label,"%u of %u terminals open",open,terminals);else snprintf(label,sizeof label,"Connected");
    lab_kit_status(t,"connected",0,open?LAB_STATE_WARNING:LAB_STATE_DONE,label);
    if(dc_shown(a,p)){for(unsigned k=0;k<u->devices;k++)if(u->device_id[k]==d->id){char vs[40],as[40];lab_format_quantity(vs,sizeof vs,u->device_voltage[k],"V");lab_format_quantity(as,sizeof as,u->device_current[k],"A");
        lab_open(t,(LabNodeSpec){.id="tiles",.axis=LAB_LAY_ROW,.gap=8});lab_kit_metric(t,"dcv",0,vs,"Voltage (DC)");lab_kit_metric(t,"dci",0,as,"Current (DC)");lab_close(t);}}
    lab_kit_section_title(t,"VALUES");
    unsigned shown=0;
    for(unsigned k=0;k<12;k++){
        const LabDeviceParameterInfo *info=lab_device_parameter_info(d->type,k);if(!info)continue;
        if(shown>=4&&!details){continue;}
        if(shown==4){lab_kit_section_title(t,"OTHER VALUES");}
        shown++;
        lab_field_label(label,sizeof label,info->name);
        if(info->choices){char name[96];lab_engineering_choice_name(info->choices,(unsigned)d->parameter[k],name,sizeof name);lab_model_choice_row(t,"dparam",k,label,name,true);}
        else lab_model_quantity_row(t,F_DEVICE_PARAMETER+k,label,d->parameter[k],info->unit,132);
    }
    if(d->type==LAB_E_VOLTAGE||d->type==LAB_E_CURRENT){
        char name[96];lab_engineering_choice_name(lab_engineering_enum_description("device","waveform"),d->waveform,name,sizeof name);lab_model_choice_row(t,"dwave",0,"Waveform",name,true);
    }
    const LabMixedSignal *m=mixed(a);const LabDeviceState *live=m?lab_circuit_device(lab_mixed_circuit(m),d->id):NULL;
    if(live){lab_kit_section_title(t,"LIVE");char v[48];snprintf(v,sizeof v,"%.5g V",live->voltage);lab_kit_row_value(t,"lv",0,"Voltage",v,LAB_ROLE_TEXT);snprintf(v,sizeof v,"%.5g A",live->current);lab_kit_row_value(t,"li",0,"Current",v,LAB_ROLE_TEXT);snprintf(v,sizeof v,"%.5g W",live->power);lab_kit_row_value(t,"lp",0,"Power",v,LAB_ROLE_TEXT);}
    lab_kit_hairline(t,false);lab_model_details_toggle(a);
    if(details){
        lab_model_field_row(t,F_DEVICE_NAME,0,"Name",d->name,150);
        char name[128];
        lab_kit_section_title(t,"LINKS");
        lab_engineering_reference_name(a,"device","entity",d->entity,name,sizeof name);lab_model_choice_row(t,"dref",0,"Part",name,true);
        lab_engineering_reference_name(a,"device","joint",d->joint,name,sizeof name);lab_model_choice_row(t,"dref",1,"Revolute joint",name,true);
        lab_engineering_reference_name(a,"device","control",d->control,name,sizeof name);lab_model_choice_row(t,"dref",2,"Control signal",name,true);
        lab_kit_section_title(t,"TERMINALS");
        for(unsigned k=0;k<terminals;k++){const LabElectricalTerminal *tt=lab_device_terminal(p,d->id,k);if(!tt)continue;snprintf(label,sizeof label,"Terminal %u",k);
            lab_engineering_reference_name(a,"terminal","net",tt->net,name,sizeof name);lab_model_choice_row(t,"tref",k,label,name,true);}
        if(d->type==LAB_E_VOLTAGE||d->type==LAB_E_CURRENT){lab_kit_section_title(t,"WAVEFORM PARAMETERS");for(unsigned i=0;i<6;i++){snprintf(label,sizeof label,"Parameter %u",i);lab_model_quantity_row(t,F_WAVE+i,label,d->wave[i],"",132);}}
    }
}
static void net_view(LabApp *a,const LabElectricalNet *n){
    LabTree *t=a->tree;const LabProject *p=lab_project(a->editor);const struct LabCircuitUi *u=a->circuit;unsigned count=terminals_on(p,n->id);char subtitle[96];
    snprintf(subtitle,sizeof subtitle,"%s · %u terminal%s",n->ground?"Reference ground, 0 V":"Net",count,count==1?"":"s");
    lab_model_header(a,n->name,subtitle,true);
    if(!n->ground&&count<2)lab_kit_status(t,"floating",0,LAB_STATE_WARNING,count?"Floating: one terminal":"Floating: no terminal");
    lab_model_field_row(t,F_NET_NAME,0,"Name",n->name,150);
    lab_open(t,(LabNodeSpec){.id="ground-row",.axis=LAB_LAY_ROW,.gap=6});lab_kit_chip(t,"netground",0,"Reference ground (0 V)",n->ground?LAB_NODE_SELECTED:0,false);lab_close(t);
    if(dc_shown(a,p))for(unsigned k=0;k<u->nets;k++)if(u->net_id[k]==n->id){char vs[40];lab_format_quantity(vs,sizeof vs,u->net_voltage[k],"V");lab_open(t,(LabNodeSpec){.id="tiles",.axis=LAB_LAY_ROW,.gap=8});lab_kit_metric(t,"dcnet",0,vs,"Voltage (DC)");lab_close(t);}
    const LabMixedSignal *m=mixed(a);
    if(m){char v[48];snprintf(v,sizeof v,"%.8g V",lab_circuit_voltage(lab_mixed_circuit(m),n->id));lab_kit_section_title(t,"LIVE");lab_kit_row_value(t,"live",0,"Voltage",v,LAB_ROLE_TEXT);}
    if(count){lab_kit_section_title(t,"CONNECTED TO");
        for(size_t i=0;i<lab_terminal_count(p);i++){const LabElectricalTerminal *tt=lab_terminal_at(p,i);if(tt->net!=n->id)continue;const LabElectricalDevice *dev=lab_device(p,tt->device);char label[160];snprintf(label,sizeof label,"%.60s · terminal %u",dev?dev->name:"?",tt->ordinal);
            lab_model_list_row(t,"netterm",(unsigned)i,LAB_ICON_WIRE,label,"",0,0,LAB_ROLE_TEXT);}}
}
static void overview(LabApp *a){
    LabTree *t=a->tree;const LabProject *p=lab_project(a->editor);Health h=health(p);bool details=lab_model_details_open(a);char sub[128];
    snprintf(sub,sizeof sub,"%u component%s · %u net%s",h.devices,h.devices==1?"":"s",h.nets,h.nets==1?"":"s");
    lab_model_header(a,"Circuit",sub,false);
    if(!h.devices)lab_model_caption(t,"Add a component from the palette, then connect its terminals.",LAB_ROLE_MUTED);
    else lab_model_caption(t,"Select a component or a net on the schematic to see its values. Warnings are drawn on the schematic, next to what they are about.",LAB_ROLE_MUTED);
    if(dc_shown(a,p))lab_kit_status(t,"dc",0,LAB_STATE_DONE,"Operating point drawn on the schematic");
    lab_kit_hairline(t,false);lab_model_details_toggle(a);
    if(details){
        const LabElectricalSettings *old=lab_esettings_at(p,0);LabElectricalSettings cfg=old?*old:lab_electrical_defaults();
        lab_kit_section_title(t,"SOLVER");
        lab_model_choice_row(t,"smethod",0,"Method",methods[cfg.method<3?cfg.method:0],true);
        lab_model_quantity_row(t,F_SOLVER,"Minimum step",cfg.dt_min,"s",132);lab_model_quantity_row(t,F_SOLVER+1,"Maximum step",cfg.dt_max,"s",132);
        lab_model_quantity_row(t,F_SOLVER+2,"Relative tolerance",cfg.relative_tolerance,"",132);lab_model_quantity_row(t,F_SOLVER+3,"Voltage tolerance",cfg.voltage_tolerance,"V",132);
        lab_model_quantity_row(t,F_SOLVER+4,"Current tolerance",cfg.current_tolerance,"A",132);lab_model_quantity_row(t,F_SOLVER+5,"Coupling interval",cfg.coupling_interval,"s",132);
        lab_model_quantity_row(t,F_SOLVER+6,"Newton iteration limit",cfg.newton_limit,"",132);
    }
}
void lab_circuit_inspector(LabApp *a){
    const LabProject *p=lab_project(a->editor);const LabElectricalNet *n=lab_enet(p,a->net_selected);const LabElectricalDevice *d=lab_device(p,a->electrical_selected);
    if(n)net_view(a,n);else if(d)device_view(a,d);else overview(a);
}

/* ---------- results of the frame ---------- */
static LabId next_candidate(LabApp *a,const char *record,const char *field,LabId value){return lab_engineering_reference_next(a,record,field,value);}
void lab_circuit_after_run(LabApp *a){
    LabTree *t=a->tree;const LabProject *p=lab_project(a->editor);unsigned i;char out[1024];
    /* the floating palette and the pill of the view */
    if(lab_clicked_idx(t,"ctool",&i)){
        if(i==0)lab_ui_overlay_open(&a->ui,lab_id("components"),LAB_LAYER_POPOVER,false);else if(i==1)add_net(a,false);else if(i==2)add_net(a,true);else if(i==3)delete_selected(a);
        return;
    }
    if(lab_clicked_idx(t,"cview",&i)){if(i==0)fit(a);else solve_dc(a);return;}
    if(lab_clicked(t,"delete")){delete_selected(a);return;}
    /* a terminal listed under a net selects its device */
    if(lab_clicked_idx(t,"netterm",&i)&&i<lab_terminal_count(p)){const LabElectricalDevice *dev=lab_device(p,lab_terminal_at(p,i)->device);if(dev){a->electrical_selected=dev->id;a->net_selected=0;a->selected=dev->entity;}return;}
    const LabElectricalNet *n=lab_enet(p,a->net_selected);
    if(n){LabElectricalNet copy=*n;bool edit=false;
        if(lab_field_result(t,F_NET_NAME,out,sizeof out)&&strlen(out)<sizeof copy.name){strcpy(copy.name,out);edit=true;}
        if(lab_clicked(t,"netground")){copy.ground=!copy.ground;edit=true;}
        if(edit)apply(a,(LabCommand){.kind=LAB_SET_ENET,.id=copy.id,.enet=copy});
        return;
    }
    const LabElectricalDevice *d=lab_device(p,a->electrical_selected);
    if(d){LabElectricalDevice copy=*d;bool edit=false;double v;
        if(lab_field_result(t,F_DEVICE_NAME,out,sizeof out)){if(strlen(out)>=sizeof copy.name)lab_app_status(a,error("Name too long"));else{strcpy(copy.name,out);edit=true;}}
        for(unsigned k=0;k<12;k++){const LabDeviceParameterInfo *info=lab_device_parameter_info(copy.type,k);if(!info)continue;
            if(info->choices){if(lab_clicked_idx(t,"dparam",&i)&&i==k){copy.parameter[k]=lab_engineering_choice_next(info->choices,(unsigned)copy.parameter[k]);edit=true;}}
            else if(lab_quantity_result(t,F_DEVICE_PARAMETER+k,&v)){copy.parameter[k]=v;edit=true;}}
        if(lab_clicked(t,"dwave")){copy.waveform=lab_engineering_choice_next(lab_engineering_enum_description("device","waveform"),copy.waveform);edit=true;}
        for(unsigned k=0;k<6;k++)if(lab_quantity_result(t,F_WAVE+k,&v)){copy.wave[k]=v;edit=true;}
        if(lab_clicked_idx(t,"dref",&i)){if(i==0)copy.entity=next_candidate(a,"device","entity",copy.entity);else if(i==1)copy.joint=next_candidate(a,"device","joint",copy.joint);else copy.control=next_candidate(a,"device","control",copy.control);edit=true;}
        if(edit){apply(a,(LabCommand){.kind=LAB_SET_DEVICE,.id=copy.id,.device=copy});return;}
        if(lab_clicked_idx(t,"tref",&i)){const LabElectricalTerminal *tt=lab_device_terminal(p,d->id,i);if(tt){LabElectricalTerminal tc=*tt;tc.net=next_candidate(a,"terminal","net",tc.net);apply(a,(LabCommand){.kind=LAB_SET_TERMINAL,.id=tc.id,.terminal=tc});}return;}
        return;
    }
    /* nothing selected: the solver settings of the circuit */
    const LabElectricalSettings *old=lab_esettings_at(p,0);LabElectricalSettings cfg=old?*old:lab_electrical_defaults();bool edit=false;double v;
    if(lab_clicked(t,"smethod")){cfg.method=(cfg.method+1)%3;edit=true;}
    if(lab_quantity_result(t,F_SOLVER,&v)){cfg.dt_min=v;edit=true;}if(lab_quantity_result(t,F_SOLVER+1,&v)){cfg.dt_max=v;edit=true;}if(lab_quantity_result(t,F_SOLVER+2,&v)){cfg.relative_tolerance=v;edit=true;}
    if(lab_quantity_result(t,F_SOLVER+3,&v)){cfg.voltage_tolerance=v;edit=true;}if(lab_quantity_result(t,F_SOLVER+4,&v)){cfg.current_tolerance=v;edit=true;}if(lab_quantity_result(t,F_SOLVER+5,&v)){cfg.coupling_interval=v;edit=true;}
    if(lab_quantity_result(t,F_SOLVER+6,&v)){if(v>=1&&v<=1000&&floor(v)==v){cfg.newton_limit=(unsigned)v;edit=true;}else lab_app_status(a,error("Newton iteration limit: a whole number from 1 to 1000"));}
    if(edit)apply(a,(LabCommand){.kind=LAB_CONFIGURE_ELECTRICAL,.id=cfg.id,.electrical=cfg});
}

/* ---------- popovers ---------- */
void lab_circuit_overlays(LabApp *a){
    LabTree *t=a->overlay_tree;LabRect anchor;
    if(lab_node_rect_named(a->tree,"ctool",0,&anchor)&&lab_kit_popover_begin(t,&a->ui,"components",anchor,LAB_PLACE_ABOVE,260)){
        for(unsigned k=0;k<LAB_E_DAC+1;k++){char detail[32];snprintf(detail,sizeof detail,"%u terminals",lab_device_terminal_count(k));lab_model_menu_item(t,"ctype",k,k==LAB_E_DAC?"DAC":lab_device_type_name(k),detail,LAB_ICON_WIRE);}
        lab_kit_popover_end(t);
    }
}
void lab_circuit_overlays_after(LabApp *a){
    LabTree *t=a->overlay_tree;unsigned i;
    if(lab_clicked_idx(t,"ctype",&i)){lab_ui_overlay_close(&a->ui,lab_id("components"));add_device(a,i);}
}
