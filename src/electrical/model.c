#include "internal.h"
#include "lab/electrical.h"
#include "lab/mechanics.h"
#include "lab/controller.h"
#include <math.h>
#include <string.h>
#define ACCESS(n,table,t,k) \
 size_t lab_##n##_count(const LabProject *p){return p?p->table##_count:0;} \
 const t *lab_##n##_at(const LabProject *p,size_t i){return p&&i<p->table##_count?&p->table[i]:NULL;} \
 const t *lab_##n(const LabProject *p,LabId id){const LabIndexEntry *v=lab_index(p,id);return v&&v->kind==k?&p->table[v->index]:NULL;}
ACCESS(enet,enets,LabElectricalNet,LAB_ID_ENET)
ACCESS(device,devices,LabElectricalDevice,LAB_ID_DEVICE)
ACCESS(terminal,terminals,LabElectricalTerminal,LAB_ID_TERMINAL)
ACCESS(symbol,symbols,LabSchematicSymbol,LAB_ID_SYMBOL)
ACCESS(wire,wires,LabSchematicWire,LAB_ID_WIRE)
ACCESS(controller,controllers,LabControllerDefinition,LAB_ID_CONTROLLER)
ACCESS(pin,pins,LabControllerPin,LAB_ID_PIN)
ACCESS(signal,signals,LabDigitalSignal,LAB_ID_SIGNAL)
ACCESS(logic,logic,LabLogicDevice,LAB_ID_LOGIC)
ACCESS(sensor,sensors,LabSensorDefinition,LAB_ID_SENSOR)
ACCESS(esettings,esettings,LabElectricalSettings,LAB_ID_ESETTINGS)
#undef ACCESS
unsigned lab_device_terminal_count(unsigned type){return type==LAB_E_BRIDGE?4:2;}
const char *lab_device_type_name(unsigned type){
    static const char *names[]={"resistor","capacitor","inductor","voltage","current","switch","diode","battery","motor","bridge","dac"};
    return type<=LAB_E_DAC?names[type]:"invalid";
}
LabElectricalDevice lab_device_default(unsigned type){
    LabElectricalDevice d={.version=1,.type=type};
    snprintf(d.name,sizeof d.name,"%s",lab_device_type_name(type));
    switch(type){
    case LAB_E_RESISTOR:d.parameter[0]=1000;break;
    case LAB_E_CAPACITOR:d.parameter[0]=1e-6;break;
    case LAB_E_INDUCTOR:d.parameter[0]=.001;break;
    case LAB_E_VOLTAGE:d.parameter[0]=5;break;
    case LAB_E_CURRENT:d.parameter[0]=.001;break;
    case LAB_E_SWITCH:d.parameter[0]=.01;d.parameter[1]=1e9;d.parameter[2]=1;break;
    case LAB_E_DIODE:d.parameter[0]=1e-12;d.parameter[1]=1;d.parameter[2]=.02585;break;
    case LAB_E_BATTERY:d.parameter[0]=12;d.parameter[1]=.1;d.parameter[2]=3600;d.parameter[3]=1;d.parameter[4]=9;d.parameter[5]=1;break;
    case LAB_E_MOTOR:d.parameter[0]=2;d.parameter[1]=.001;d.parameter[2]=d.parameter[3]=.1;d.parameter[4]=20;d.parameter[5]=24;break;
    case LAB_E_BRIDGE:d.parameter[0]=0;d.parameter[1]=1;break;
    case LAB_E_DAC:d.parameter[0]=3.3;break;
    }
    return d;
}
LabElectricalSettings lab_electrical_defaults(void){
    return (LabElectricalSettings){.version=1,.controller_version=1,.coupling_version=1,.method=LAB_E_TRAPEZOIDAL,.newton_limit=80,.dt_min=1e-9,.dt_max=1e-4,.relative_tolerance=1e-3,.voltage_tolerance=1e-6,.current_tolerance=1e-9,.coupling_interval=.001};
}
const LabElectricalTerminal *lab_device_terminal(const LabProject *p,LabId device,unsigned ordinal){
    if(p)for(size_t i=0;i<p->terminals_count;i++)if(p->terminals[i].device==device&&p->terminals[i].ordinal==ordinal)return &p->terminals[i];
    return NULL;
}
static bool finite_array(const double *a,size_t n){for(size_t i=0;i<n;i++)if(!isfinite(a[i]))return false;return true;}
LabResult lab_electrical_validate(const LabProject *p){
#define CHECK(x,id,msg) do{if(!(x))return lab_result(LAB_INVALID,id,msg);}while(0)
    unsigned grounds=0;
    for(size_t i=0;i<p->enets_count;i++){
        const LabElectricalNet *n=&p->enets[i];CHECK(lab_name_valid(n->name)&&n->ground<=1,n->id,"invalid electrical net");grounds+=n->ground;
    }
    CHECK(grounds<=1,0,"only one electrical reference net is permitted");
    for(size_t i=0;i<p->devices_count;i++){
        const LabElectricalDevice *d=&p->devices[i];const double *v=d->parameter;
        if(d->version!=LAB_ELECTRICAL_VERSION)return lab_result(LAB_VERSION,d->id,"unsupported device model version");
        CHECK(d->type<=LAB_E_DAC&&d->waveform<=LAB_WAVE_SINE&&lab_name_valid(d->name)&&(!d->entity||lab_entity(p,d->entity)),d->id,"invalid electrical device identity/type");
        CHECK(finite_array(v,12)&&finite_array(d->wave,6),d->id,"nonfinite device parameters");
        for(unsigned k=0;k<12;k++)CHECK(fabs(v[k])<=1e15,d->id,"device parameter exceeds supported numeric range");
        if(d->waveform==LAB_WAVE_STEP)CHECK(d->wave[2]>=0,d->id,"negative step delay");
        if(d->waveform==LAB_WAVE_PULSE)CHECK(d->wave[2]>=0&&d->wave[3]>0&&d->wave[4]>d->wave[3]&&d->wave[5]>=0&&d->wave[5]<=fmin(d->wave[3],d->wave[4]-d->wave[3])/2,d->id,"invalid pulse timing");
        if(d->waveform==LAB_WAVE_SINE)CHECK(d->wave[2]>0&&d->wave[4]>=0,d->id,"invalid sine timing");
        switch(d->type){
        case LAB_E_RESISTOR:case LAB_E_CAPACITOR:case LAB_E_INDUCTOR:CHECK(v[0]>=1e-15,d->id,"passive value must be positive");break;
        case LAB_E_SWITCH:CHECK(v[0]>=0&&v[1]>=0&&(v[2]==0||v[2]==1),d->id,"invalid switch resistances/state");break;
        case LAB_E_DIODE:CHECK(v[0]>0&&v[1]>0&&v[2]>0&&v[3]>=0,d->id,"invalid diode Is/n/Vt/gmin");break;
        case LAB_E_BATTERY:CHECK(v[0]>0&&v[1]>=0&&v[2]>0&&v[3]>=0&&v[3]<=1&&v[4]>=0&&v[4]<=v[0]&&v[5]>=0&&v[5]<=2&&v[5]==floor(v[5]),d->id,"invalid battery model");break;
        case LAB_E_MOTOR:{const LabJointDefinition *j=lab_joint(p,d->joint);CHECK(j&&j->type==LAB_JOINT_REVOLUTE,d->id,"motor requires revolute joint");CHECK(v[0]>0&&v[1]>=0&&v[2]>0&&v[3]>0&&v[4]>0&&v[5]>0,d->id,"invalid motor R/L/Kt/Ke/limits");break;}
        case LAB_E_BRIDGE:CHECK((v[0]==0||v[0]==1)&&fabs(v[1])<=1,d->id,"bridge mode must be averaged/switched and duty within [-1,1]");break;
        default:break;
        }
        CHECK(!d->control||lab_pin(p,d->control)||lab_signal(p,d->control),d->id,"missing explicit device control bridge");
        if(d->control){
            const LabControllerPin *pin=lab_pin(p,d->control);
            CHECK(d->type==LAB_E_SWITCH||d->type==LAB_E_BRIDGE||d->type==LAB_E_DAC,d->id,"device has no control input");
            if(pin)CHECK((d->type==LAB_E_SWITCH&&(pin->type==LAB_PIN_GPIO_OUT||pin->type==LAB_PIN_PWM))||(d->type==LAB_E_BRIDGE&&pin->type==LAB_PIN_PWM)||(d->type==LAB_E_DAC&&pin->type==LAB_PIN_DAC),d->id,"control pin type mismatch");
            else CHECK(d->type==LAB_E_SWITCH,d->id,"bridge/DAC requires explicitly typed output pin");
        }
        for(unsigned k=0;k<lab_device_terminal_count(d->type);k++)CHECK(lab_device_terminal(p,d->id,k),d->id,"device terminal missing");
    }
    for(size_t i=0;i<p->terminals_count;i++){
        const LabElectricalTerminal *t=&p->terminals[i];const LabElectricalDevice *d=lab_device(p,t->device);
        CHECK(d&&t->ordinal<lab_device_terminal_count(d->type)&&(!t->net||lab_enet(p,t->net)),t->id,"invalid terminal/net reference");
        for(size_t j=0;j<i;j++)CHECK(p->terminals[j].device!=t->device||p->terminals[j].ordinal!=t->ordinal,t->id,"duplicate device terminal");
    }
    for(size_t i=0;i<p->symbols_count;i++){
        const LabSchematicSymbol *s=&p->symbols[i];CHECK(lab_device(p,s->device)&&isfinite(s->x)&&isfinite(s->y)&&fabs(s->x)<=1e6&&fabs(s->y)<=1e6&&s->rotation<4,s->id,"invalid schematic placement");
        for(size_t j=0;j<i;j++)CHECK(p->symbols[j].device!=s->device,s->id,"duplicate schematic symbol");
    }
    for(size_t i=0;i<p->wires_count;i++){
        const LabSchematicWire *w=&p->wires[i];const LabElectricalTerminal *a=lab_terminal(p,w->from),*b=lab_terminal(p,w->to);
        CHECK(a&&b&&a!=b&&a->net&&a->net==b->net&&isfinite(w->bend_x)&&isfinite(w->bend_y),w->id,"visual wire endpoints must share a connected net");
    }
    for(size_t i=0;i<p->controllers_count;i++){
        const LabControllerDefinition *c=&p->controllers[i];
        if(c->version!=1)return lab_result(LAB_VERSION,c->id,"unsupported controller model");
        CHECK(lab_name_valid(c->name)&&(!c->entity||lab_entity(p,c->entity))&&isfinite(c->period)&&c->period>=1e-6&&c->period<=10&&memchr(c->source,0,sizeof c->source),c->id,"invalid controller definition");
        for(const unsigned char *v=(const unsigned char*)c->source;*v;v++)CHECK(*v>=32&&*v<127,c->id,"controller source must use printable ASCII; statements separated by semicolons");
        LabControlProgram program;LabResult compiled=lab_controller_compile(c->source,&program);if(compiled.code){compiled.id=c->id;return compiled;}
    }
    for(size_t i=0;i<p->pins_count;i++){
        const LabControllerPin *v=&p->pins[i];CHECK(lab_controller(p,v->controller)&&v->index<16&&v->type<=LAB_PIN_DAC&&isfinite(v->low)&&isfinite(v->high)&&v->high>v->low&&isfinite(v->frequency)&&v->frequency>0&&v->frequency<=1e6&&v->bits>=1&&v->bits<=24,v->id,"invalid controller pin configuration");
        CHECK(!v->source||((v->type==LAB_PIN_ADC)?(lab_enet(p,v->source)!=NULL||lab_sensor(p,v->source)!=NULL):lab_signal(p,v->source)!=NULL),v->id,"pin source type/reference mismatch");
        if(v->source&&(v->type==LAB_PIN_GPIO_OUT||v->type==LAB_PIN_PWM)){
            for(size_t j=0;j<i;j++)CHECK(p->pins[j].source!=v->source||(p->pins[j].type!=LAB_PIN_GPIO_OUT&&p->pins[j].type!=LAB_PIN_PWM),v->id,"multiple digital output drivers");
            for(size_t j=0;j<p->logic_count;j++)CHECK(p->logic[j].output!=v->source,v->id,"pin and gate both drive signal");
        }
        for(size_t j=0;j<i;j++)CHECK(p->pins[j].controller!=v->controller||p->pins[j].index!=v->index,v->id,"duplicate controller pin number");
    }
    for(size_t i=0;i<p->signals_count;i++)CHECK(lab_name_valid(p->signals[i].name)&&p->signals[i].initial<=LAB_LOGIC_Z,p->signals[i].id,"invalid digital signal");
    for(size_t i=0;i<p->logic_count;i++){
        const LabLogicDevice *g=&p->logic[i];CHECK(g->type<=LAB_LOGIC_COMPARATOR&&lab_signal(p,g->output)&&isfinite(g->delay)&&g->delay>=1e-9&&isfinite(g->threshold),g->id,"invalid digital gate");
        CHECK(g->type==LAB_LOGIC_COMPARATOR?lab_enet(p,g->input_a)!=NULL:lab_signal(p,g->input_a)!=NULL,g->id,"invalid gate input");
        if(g->type==LAB_LOGIC_AND||g->type==LAB_LOGIC_OR)CHECK(lab_signal(p,g->input_b),g->id,"missing second digital input");
        for(size_t j=0;j<i;j++)CHECK(p->logic[j].output!=g->output,g->id,"multiple gate drivers are not supported");
    }
    for(size_t i=0;i<p->sensors_count;i++){
        const LabSensorDefinition *s=&p->sensors[i];const LabJointDefinition *j=lab_joint(p,s->joint);
        CHECK(lab_name_valid(s->name)&&j&&j->type==LAB_JOINT_REVOLUTE&&(!s->entity||lab_entity(p,s->entity))&&s->type<=LAB_SENSOR_SPEED&&s->resolution<=10000000&&isfinite(s->scale)&&isfinite(s->offset),s->id,"invalid encoder/sensor reference");
    }
    CHECK(p->esettings_count<=1,0,"multiple electrical solver configurations");
    for(size_t i=0;i<p->esettings_count;i++){
        const LabElectricalSettings *s=&p->esettings[i];
        if(s->version!=1||s->controller_version!=1||s->coupling_version!=1)return lab_result(LAB_VERSION,s->id,"unsupported electrical/controller/coupling model");
        CHECK(s->method<=LAB_E_BDF2&&s->newton_limit>=2&&s->newton_limit<=200&&isfinite(s->dt_min)&&s->dt_min>=1e-12&&isfinite(s->dt_max)&&s->dt_max>=s->dt_min&&s->dt_max<=1&&isfinite(s->relative_tolerance)&&s->relative_tolerance>=1e-9&&s->relative_tolerance<=.1&&isfinite(s->voltage_tolerance)&&s->voltage_tolerance>0&&isfinite(s->current_tolerance)&&s->current_tolerance>0&&isfinite(s->coupling_interval)&&s->coupling_interval>=1e-6&&s->coupling_interval<=.02,s->id,"invalid electrical integration settings");
    }
    return lab_result(LAB_OK,0,"electrical definitions valid");
#undef CHECK
}
LabResult lab_electrical_mutate(LabProject *p,const LabCommand *c){
    LabId id=c->id;
    if(c->kind==LAB_DELETE_ELECTRICAL){
        if(lab_device(p,id)){
            /* Delete owned presentation/terminal records, but never connected nets. */
            for(size_t i=p->wires_count;i-->0;){const LabElectricalTerminal *a=lab_terminal(p,p->wires[i].from),*b=lab_terminal(p,p->wires[i].to);if((a&&a->device==id)||(b&&b->device==id)){memmove(p->wires+i,p->wires+i+1,(--p->wires_count-i)*sizeof *p->wires);}}
            for(size_t i=p->terminals_count;i-->0;)if(p->terminals[i].device==id){memmove(p->terminals+i,p->terminals+i+1,(--p->terminals_count-i)*sizeof *p->terminals);}
            for(size_t i=p->symbols_count;i-->0;)if(p->symbols[i].device==id){memmove(p->symbols+i,p->symbols+i+1,(--p->symbols_count-i)*sizeof *p->symbols);}
        }
#define DEL(table) for(size_t i=0;i<p->table##_count;i++)if(p->table[i].id==id){memmove(p->table+i,p->table+i+1,(--p->table##_count-i)*sizeof *p->table);return lab_result(LAB_OK,id,"electrical record deleted");}
        DEL(enets) DEL(devices) DEL(terminals) DEL(symbols) DEL(wires) DEL(controllers) DEL(pins) DEL(signals) DEL(logic) DEL(sensors) DEL(esettings)
#undef DEL
        return lab_result(LAB_NOT_FOUND,id,"electrical record not found");
    }
    if(c->kind==LAB_SET_TERMINAL&&id){
        const LabElectricalTerminal *old=lab_terminal(p,id);
        if(old&&(old->device!=c->terminal.device||old->ordinal!=c->terminal.ordinal))return lab_result(LAB_CONFLICT,id,"terminal identity is immutable");
        if(old&&old->net!=c->terminal.net)for(size_t i=p->wires_count;i-->0;)if(p->wires[i].from==id||p->wires[i].to==id){memmove(p->wires+i,p->wires+i+1,(--p->wires_count-i)*sizeof *p->wires);}
    }
    if(c->kind==LAB_SET_DEVICE&&!id){
        unsigned count=lab_device_terminal_count(c->device.type);
        if(p->next_id>=UINT64_MAX-count)return lab_result(LAB_CONFLICT,0,"ID allocator exhausted");
        LabElectricalDevice d=c->device;d.id=p->next_id++;
        LabResult r=lab_append_devices(p,&d);if(r.code)return r;
        for(unsigned k=0;k<count;k++){LabElectricalTerminal t={.id=p->next_id++,.device=d.id,.ordinal=k};r=lab_append_terminals(p,&t);if(r.code)return r;}
        return lab_result(LAB_OK,d.id,"electrical device and stable terminals created");
    }
    if(!id&&p->next_id==UINT64_MAX)return lab_result(LAB_CONFLICT,0,"ID allocator exhausted");
#define SET(kind,table,field,type) case kind:{type v=c->field;if(id){for(size_t i=0;i<p->table##_count;i++)if(p->table[i].id==id){v.id=id;p->table[i]=v;return lab_result(LAB_OK,id,"electrical record edited");}return lab_result(LAB_NOT_FOUND,id,"record missing");}v.id=p->next_id++;LabResult r=lab_append_##table(p,&v);r.id=v.id;return r;}
    switch(c->kind){
        SET(LAB_SET_ENET,enets,enet,LabElectricalNet) SET(LAB_SET_DEVICE,devices,device,LabElectricalDevice)
        SET(LAB_SET_TERMINAL,terminals,terminal,LabElectricalTerminal) SET(LAB_SET_SYMBOL,symbols,symbol,LabSchematicSymbol)
        SET(LAB_SET_WIRE,wires,wire,LabSchematicWire) SET(LAB_SET_CONTROLLER,controllers,controller,LabControllerDefinition)
        SET(LAB_SET_PIN,pins,pin,LabControllerPin) SET(LAB_SET_SIGNAL,signals,signal,LabDigitalSignal)
        SET(LAB_SET_LOGIC,logic,logic,LabLogicDevice) SET(LAB_SET_SENSOR,sensors,sensor,LabSensorDefinition)
        SET(LAB_CONFIGURE_ELECTRICAL,esettings,electrical,LabElectricalSettings)
        default:return lab_result(LAB_INVALID,id,"unknown electrical command");
    }
#undef SET
}

/* The existing device parameter catalog is shared by console and UI. */
const LabDeviceParameterInfo *lab_device_parameter_info(unsigned type,unsigned index){
    static const LabDeviceParameterInfo parameters[11][12]={
        {{"resistance","Ω",NULL}},
        {{"capacitance","F",NULL},{"initial_voltage","V",NULL}},
        {{"inductance","H",NULL},{"initial_current","A",NULL}},
        {{"voltage","V",NULL}},{{"current","A",NULL}},
        {{"ron","Ω",NULL},{"roff","Ω",NULL},{"closed","","0 Open, 1 Closed"}},
        {{"is","A",NULL},{"n","",NULL},{"vt","V",NULL},{"gmin","S",NULL}},
        {{"voltage","V",NULL},{"resistance","Ω",NULL},{"capacity","C",NULL},{"soc","",NULL},{"empty_voltage","V",NULL},{"model","","0 Ideal source, 1 Internal resistance, 2 Linear state of charge"}},
        {{"resistance","Ω",NULL},{"inductance","H",NULL},{"kt","Nm/A",NULL},{"ke","V s/rad",NULL},{"current_limit","A",NULL},{"voltage_limit","V",NULL},{"initial_current","A",NULL}},
        {{"mode","","0 Averaged, 1 Switched"},{"duty","",NULL}},{{"voltage","V",NULL}}
    };
    return type<=LAB_E_DAC&&index<12&&parameters[type][index].name?&parameters[type][index]:NULL;
}
const char *lab_device_parameter_name(unsigned type,unsigned index){const LabDeviceParameterInfo *info=lab_device_parameter_info(type,index);return info?info->name:NULL;}
