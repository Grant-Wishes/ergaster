#include "text.h"
#include "lab/controller.h"
#include <inttypes.h>
#include <string.h>
LabResult lab_controller_console(LabEditor *e,const LabTokens *t,char *out,size_t cap) {
    const LabProject *p=lab_project(e);
    LabCommand c= {
        0
    };
    LabId v;
#define IS(s,n) (!strcmp(t->token[0],s)&&t->count==(n))
#define ID(i,x) do{if(!lab_parse_id(t->token[i],&(x)))goto bad;}while(0)
#define U(i,x) do{ID(i,v);if(v>10000000)goto bad;(x)=(unsigned)v;}while(0)
#define D(i,x) do{if(!lab_parse_double(t->token[i],&(x)))goto bad;}while(0)
    if(IS("ctrl.help",1)) {
        snprintf(out,cap,"ctrl.create NAME PERIOD | ctrl.program ID SOURCE | ctrl.compile ID\nctrl.pin CONTROLLER INDEX gpio_in|gpio_out|adc|pwm|dac SOURCE LOW HIGH FREQUENCY BITS\nctrl.inspect ID | ctrl.period ID SECONDS\ndigital.signal NAME 0|1|2|3 | digital.gate not|and|or|delay|comparator INPUT_A INPUT_B OUTPUT DELAY THRESHOLD\nsensor.create NAME JOINT angle|speed SCALE OFFSET [RESOLUTION]\ne.coupling SECONDS\n");
        return lab_result(LAB_OK,0,"functional controller commands");
    }
    if(IS("ctrl.create",3)) {
        if(strlen(t->token[1])>=sizeof c.controller.name)goto bad;
        c.kind=LAB_SET_CONTROLLER;
        c.controller.version=1;
        strcpy(c.controller.name,t->token[1]);
        D(2,c.controller.period);
        return lab_apply(e,&c);
    }
    if(IS("ctrl.program",3)||IS("ctrl.period",3)) {
        ID(1,c.id);
        const LabControllerDefinition *d=lab_controller(p,c.id);
        if(!d)return lab_result(LAB_NOT_FOUND,c.id,"controller not found");
        c.kind=LAB_SET_CONTROLLER;
        c.controller=*d;
        if(IS("ctrl.program",3)) {
            if(strlen(t->token[2])>=sizeof c.controller.source)goto bad;
            strcpy(c.controller.source,t->token[2]);
        }
        else {
            D(2,c.controller.period);
        }
        return lab_apply(e,&c);
    }
    if(IS("ctrl.compile",2)||IS("ctrl.inspect",2)) {
        ID(1,c.id);
        const LabControllerDefinition *d=lab_controller(p,c.id);
        if(!d)return lab_result(LAB_NOT_FOUND,c.id,"controller not found");
        LabControlProgram program;
        LabResult r=lab_controller_compile(d->source,&program);
        if(!r.code)snprintf(out,cap,"controller %" PRIu64 " %s period=%.9g version=%u instructions=%u stack=%u\n%s\n",d->id,d->name,d->period,d->version,program.count,program.maximum_stack,d->source);
        return r;
    }
    if(IS("ctrl.pin",9)) {
        c.kind=LAB_SET_PIN;
        ID(1,c.pin.controller);
        U(2,c.pin.index);
        ID(4,c.pin.source);
        D(5,c.pin.low);
        D(6,c.pin.high);
        D(7,c.pin.frequency);
        U(8,c.pin.bits);
        const char *names[]= {
            "gpio_in","gpio_out","adc","pwm","dac"
        };
        unsigned type=0;
        for(;type<5;type++)if(!strcmp(t->token[3],names[type]))break;
        if(type==5)goto bad;
        c.pin.type=type;
        for(size_t i=0;i<lab_pin_count(p);i++) {
            const LabControllerPin *pin=lab_pin_at(p,i);
            if(pin->controller==c.pin.controller&&pin->index==c.pin.index)c.id=pin->id;
        }
        return lab_apply(e,&c);
    }
    if(IS("digital.signal",3)) {
        c.kind=LAB_SET_SIGNAL;
        if(strlen(t->token[1])>=sizeof c.signal.name)goto bad;
        strcpy(c.signal.name,t->token[1]);
        U(2,c.signal.initial);
        return lab_apply(e,&c);
    }
    if(IS("digital.gate",7)) {
        c.kind=LAB_SET_LOGIC;
        const char *names[]= {
            "not","and","or","delay","comparator"
        };
        unsigned type=0;
        for(;type<5;type++)if(!strcmp(t->token[1],names[type]))break;
        if(type==5)goto bad;
        c.logic.type=type;
        ID(2,c.logic.input_a);
        ID(3,c.logic.input_b);
        ID(4,c.logic.output);
        D(5,c.logic.delay);
        D(6,c.logic.threshold);
        return lab_apply(e,&c);
    }
    if(!strcmp(t->token[0],"sensor.create")&&(t->count==6||t->count==7)) {
        c.kind=LAB_SET_SENSOR;
        if(strlen(t->token[1])>=sizeof c.sensor.name)goto bad;
        strcpy(c.sensor.name,t->token[1]);
        ID(2,c.sensor.joint);
        if(!strcmp(t->token[3],"angle"))c.sensor.type=LAB_SENSOR_ANGLE;
        else if(!strcmp(t->token[3],"speed"))c.sensor.type=LAB_SENSOR_SPEED;
        else goto bad;
        D(4,c.sensor.scale);
        D(5,c.sensor.offset);
        if(t->count==7) {
            U(6,c.sensor.resolution);
        }
        return lab_apply(e,&c);
    }
    if(IS("e.coupling",2)) {
        c.kind=LAB_CONFIGURE_ELECTRICAL;
        c.electrical=lab_esettings_count(p)?*lab_esettings_at(p,0):lab_electrical_defaults();
        c.id=c.electrical.id;
        D(1,c.electrical.coupling_interval);
        return lab_apply(e,&c);
    }
    bad:return lab_result(LAB_INVALID,0,"invalid controller command; see ctrl.help");
#undef IS
#undef ID
#undef U
#undef D
}
