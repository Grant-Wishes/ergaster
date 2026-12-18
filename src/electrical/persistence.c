#include "text.h"
#include <inttypes.h>
#include <limits.h>
#include <string.h>
/* Explicit v4 schema: no raw layout serialization. */
void lab_electrical_write(FILE *f,const LabProject *p){
    for(size_t i=0;i<p->enets_count;i++){
        const LabElectricalNet *v=&p->enets[i];
        fputs("ENET",f);
        fprintf(f," %" PRIu64,v->id);
        fprintf(f," %u",v->ground);
        fputc(' ',f);lab_write_string(f,v->name);
        fputc('\n',f);
    }
    for(size_t i=0;i<p->devices_count;i++){
        const LabElectricalDevice *v=&p->devices[i];
        fputs("DEVICE",f);
        fprintf(f," %" PRIu64,v->id);
        fprintf(f," %" PRIu64,v->entity);
        fprintf(f," %" PRIu64,v->joint);
        fprintf(f," %" PRIu64,v->control);
        fprintf(f," %u",v->type);
        fprintf(f," %u",v->version);
        fprintf(f," %u",v->waveform);
        fprintf(f," %.17g",v->parameter[0]);
        fprintf(f," %.17g",v->parameter[1]);
        fprintf(f," %.17g",v->parameter[2]);
        fprintf(f," %.17g",v->parameter[3]);
        fprintf(f," %.17g",v->parameter[4]);
        fprintf(f," %.17g",v->parameter[5]);
        fprintf(f," %.17g",v->parameter[6]);
        fprintf(f," %.17g",v->parameter[7]);
        fprintf(f," %.17g",v->parameter[8]);
        fprintf(f," %.17g",v->parameter[9]);
        fprintf(f," %.17g",v->parameter[10]);
        fprintf(f," %.17g",v->parameter[11]);
        fprintf(f," %.17g",v->wave[0]);
        fprintf(f," %.17g",v->wave[1]);
        fprintf(f," %.17g",v->wave[2]);
        fprintf(f," %.17g",v->wave[3]);
        fprintf(f," %.17g",v->wave[4]);
        fprintf(f," %.17g",v->wave[5]);
        fputc(' ',f);lab_write_string(f,v->name);
        fputc('\n',f);
    }
    for(size_t i=0;i<p->terminals_count;i++){
        const LabElectricalTerminal *v=&p->terminals[i];
        fputs("TERMINAL",f);
        fprintf(f," %" PRIu64,v->id);
        fprintf(f," %" PRIu64,v->device);
        fprintf(f," %" PRIu64,v->net);
        fprintf(f," %u",v->ordinal);
        fputc('\n',f);
    }
    for(size_t i=0;i<p->symbols_count;i++){
        const LabSchematicSymbol *v=&p->symbols[i];
        fputs("SYMBOL",f);
        fprintf(f," %" PRIu64,v->id);
        fprintf(f," %" PRIu64,v->device);
        fprintf(f," %.17g",v->x);
        fprintf(f," %.17g",v->y);
        fprintf(f," %u",v->rotation);
        fputc('\n',f);
    }
    for(size_t i=0;i<p->wires_count;i++){
        const LabSchematicWire *v=&p->wires[i];
        fputs("EWIRE",f);
        fprintf(f," %" PRIu64,v->id);
        fprintf(f," %" PRIu64,v->from);
        fprintf(f," %" PRIu64,v->to);
        fprintf(f," %.17g",v->bend_x);
        fprintf(f," %.17g",v->bend_y);
        fputc('\n',f);
    }
    for(size_t i=0;i<p->controllers_count;i++){
        const LabControllerDefinition *v=&p->controllers[i];
        fputs("CONTROLLER",f);
        fprintf(f," %" PRIu64,v->id);
        fprintf(f," %" PRIu64,v->entity);
        fprintf(f," %u",v->version);
        fprintf(f," %.17g",v->period);
        fputc(' ',f);lab_write_string(f,v->name);
        fputc(' ',f);lab_write_string(f,v->source);
        fputc('\n',f);
    }
    for(size_t i=0;i<p->pins_count;i++){
        const LabControllerPin *v=&p->pins[i];
        fputs("PIN",f);
        fprintf(f," %" PRIu64,v->id);
        fprintf(f," %" PRIu64,v->controller);
        fprintf(f," %" PRIu64,v->source);
        fprintf(f," %u",v->index);
        fprintf(f," %u",v->type);
        fprintf(f," %.17g",v->low);
        fprintf(f," %.17g",v->high);
        fprintf(f," %.17g",v->frequency);
        fprintf(f," %u",v->bits);
        fputc('\n',f);
    }
    for(size_t i=0;i<p->signals_count;i++){
        const LabDigitalSignal *v=&p->signals[i];
        fputs("SIGNAL",f);
        fprintf(f," %" PRIu64,v->id);
        fprintf(f," %u",v->initial);
        fputc(' ',f);lab_write_string(f,v->name);
        fputc('\n',f);
    }
    for(size_t i=0;i<p->logic_count;i++){
        const LabLogicDevice *v=&p->logic[i];
        fputs("LOGIC",f);
        fprintf(f," %" PRIu64,v->id);
        fprintf(f," %" PRIu64,v->input_a);
        fprintf(f," %" PRIu64,v->input_b);
        fprintf(f," %" PRIu64,v->output);
        fprintf(f," %u",v->type);
        fprintf(f," %.17g",v->delay);
        fprintf(f," %.17g",v->threshold);
        fputc('\n',f);
    }
    for(size_t i=0;i<p->sensors_count;i++){
        const LabSensorDefinition *v=&p->sensors[i];
        fputs("SENSOR",f);
        fprintf(f," %" PRIu64,v->id);
        fprintf(f," %" PRIu64,v->entity);
        fprintf(f," %" PRIu64,v->joint);
        fprintf(f," %u",v->type);
        fprintf(f," %u",v->resolution);
        fprintf(f," %.17g",v->scale);
        fprintf(f," %.17g",v->offset);
        fputc(' ',f);lab_write_string(f,v->name);
        fputc('\n',f);
    }
    for(size_t i=0;i<p->esettings_count;i++){
        const LabElectricalSettings *v=&p->esettings[i];
        fputs("ELECTRICAL",f);
        fprintf(f," %" PRIu64,v->id);
        fprintf(f," %u",v->version);
        fprintf(f," %u",v->controller_version);
        fprintf(f," %u",v->coupling_version);
        fprintf(f," %u",v->method);
        fprintf(f," %u",v->newton_limit);
        fprintf(f," %.17g",v->dt_min);
        fprintf(f," %.17g",v->dt_max);
        fprintf(f," %.17g",v->relative_tolerance);
        fprintf(f," %.17g",v->voltage_tolerance);
        fprintf(f," %.17g",v->current_tolerance);
        fprintf(f," %.17g",v->coupling_interval);
        fputc('\n',f);
    }
}
LabResult lab_electrical_read(LabProject *p,const LabTokens *t){
#define ID(i,v) do{if(!lab_parse_id(t->token[i],&(v)))goto bad;}while(0)
#define U(i,v) do{LabId u;ID(i,u);if(u>UINT_MAX)goto bad;v=(unsigned)u;}while(0)
#define D(i,v) do{if(!lab_parse_double(t->token[i],&(v)))goto bad;}while(0)
#define S(i,v) do{if(strlen(t->token[i])>=sizeof(v))goto bad;strcpy(v,t->token[i]);}while(0)
    if(!strcmp(t->token[0],"ENET")&&t->count==4){
        LabElectricalNet v={0};
        { ID(1,v.id); }
        { U(2,v.ground); }
        { S(3,v.name); }
        if(p->enets_count&&v.id<=p->enets[p->enets_count-1].id)goto bad;
        return lab_append_enets(p,&v);
    }
    if(!strcmp(t->token[0],"DEVICE")&&t->count==27){
        LabElectricalDevice v={0};
        { ID(1,v.id); }
        { ID(2,v.entity); }
        { ID(3,v.joint); }
        { ID(4,v.control); }
        { U(5,v.type); }
        { U(6,v.version); }
        { U(7,v.waveform); }
        { D(8,v.parameter[0]); }
        { D(9,v.parameter[1]); }
        { D(10,v.parameter[2]); }
        { D(11,v.parameter[3]); }
        { D(12,v.parameter[4]); }
        { D(13,v.parameter[5]); }
        { D(14,v.parameter[6]); }
        { D(15,v.parameter[7]); }
        { D(16,v.parameter[8]); }
        { D(17,v.parameter[9]); }
        { D(18,v.parameter[10]); }
        { D(19,v.parameter[11]); }
        { D(20,v.wave[0]); }
        { D(21,v.wave[1]); }
        { D(22,v.wave[2]); }
        { D(23,v.wave[3]); }
        { D(24,v.wave[4]); }
        { D(25,v.wave[5]); }
        { S(26,v.name); }
        if(p->devices_count&&v.id<=p->devices[p->devices_count-1].id)goto bad;
        return lab_append_devices(p,&v);
    }
    if(!strcmp(t->token[0],"TERMINAL")&&t->count==5){
        LabElectricalTerminal v={0};
        { ID(1,v.id); }
        { ID(2,v.device); }
        { ID(3,v.net); }
        { U(4,v.ordinal); }
        if(p->terminals_count&&v.id<=p->terminals[p->terminals_count-1].id)goto bad;
        return lab_append_terminals(p,&v);
    }
    if(!strcmp(t->token[0],"SYMBOL")&&t->count==6){
        LabSchematicSymbol v={0};
        { ID(1,v.id); }
        { ID(2,v.device); }
        { D(3,v.x); }
        { D(4,v.y); }
        { U(5,v.rotation); }
        if(p->symbols_count&&v.id<=p->symbols[p->symbols_count-1].id)goto bad;
        return lab_append_symbols(p,&v);
    }
    if(!strcmp(t->token[0],"EWIRE")&&t->count==6){
        LabSchematicWire v={0};
        { ID(1,v.id); }
        { ID(2,v.from); }
        { ID(3,v.to); }
        { D(4,v.bend_x); }
        { D(5,v.bend_y); }
        if(p->wires_count&&v.id<=p->wires[p->wires_count-1].id)goto bad;
        return lab_append_wires(p,&v);
    }
    if(!strcmp(t->token[0],"CONTROLLER")&&t->count==7){
        LabControllerDefinition v={0};
        { ID(1,v.id); }
        { ID(2,v.entity); }
        { U(3,v.version); }
        { D(4,v.period); }
        { S(5,v.name); }
        { S(6,v.source); }
        if(p->controllers_count&&v.id<=p->controllers[p->controllers_count-1].id)goto bad;
        return lab_append_controllers(p,&v);
    }
    if(!strcmp(t->token[0],"PIN")&&t->count==10){
        LabControllerPin v={0};
        { ID(1,v.id); }
        { ID(2,v.controller); }
        { ID(3,v.source); }
        { U(4,v.index); }
        { U(5,v.type); }
        { D(6,v.low); }
        { D(7,v.high); }
        { D(8,v.frequency); }
        { U(9,v.bits); }
        if(p->pins_count&&v.id<=p->pins[p->pins_count-1].id)goto bad;
        return lab_append_pins(p,&v);
    }
    if(!strcmp(t->token[0],"SIGNAL")&&t->count==4){
        LabDigitalSignal v={0};
        { ID(1,v.id); }
        { U(2,v.initial); }
        { S(3,v.name); }
        if(p->signals_count&&v.id<=p->signals[p->signals_count-1].id)goto bad;
        return lab_append_signals(p,&v);
    }
    if(!strcmp(t->token[0],"LOGIC")&&t->count==8){
        LabLogicDevice v={0};
        { ID(1,v.id); }
        { ID(2,v.input_a); }
        { ID(3,v.input_b); }
        { ID(4,v.output); }
        { U(5,v.type); }
        { D(6,v.delay); }
        { D(7,v.threshold); }
        if(p->logic_count&&v.id<=p->logic[p->logic_count-1].id)goto bad;
        return lab_append_logic(p,&v);
    }
    if(!strcmp(t->token[0],"SENSOR")&&t->count==9){
        LabSensorDefinition v={0};
        { ID(1,v.id); }
        { ID(2,v.entity); }
        { ID(3,v.joint); }
        { U(4,v.type); }
        { U(5,v.resolution); }
        { D(6,v.scale); }
        { D(7,v.offset); }
        { S(8,v.name); }
        if(p->sensors_count&&v.id<=p->sensors[p->sensors_count-1].id)goto bad;
        return lab_append_sensors(p,&v);
    }
    if(!strcmp(t->token[0],"ELECTRICAL")&&t->count==13){
        LabElectricalSettings v={0};
        { ID(1,v.id); }
        { U(2,v.version); }
        { U(3,v.controller_version); }
        { U(4,v.coupling_version); }
        { U(5,v.method); }
        { U(6,v.newton_limit); }
        { D(7,v.dt_min); }
        { D(8,v.dt_max); }
        { D(9,v.relative_tolerance); }
        { D(10,v.voltage_tolerance); }
        { D(11,v.current_tolerance); }
        { D(12,v.coupling_interval); }
        if(p->esettings_count&&v.id<=p->esettings[p->esettings_count-1].id)goto bad;
        return lab_append_esettings(p,&v);
    }
bad:return lab_result(LAB_MALFORMED,0,"malformed electrical record");
#undef ID
#undef U
#undef D
#undef S
}
