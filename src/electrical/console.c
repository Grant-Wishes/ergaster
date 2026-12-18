#include "text.h"
#include "lab/circuit.h"
#include "lab/spice.h"
#include "lab/model_card.h"
#include <inttypes.h>
#include <stdarg.h>
#include <string.h>
#include <limits.h>
static bool append(char *out,size_t cap,const char *fmt,...){size_t n=strlen(out);if(n>=cap)return false;va_list args;va_start(args,fmt);int k=vsnprintf(out+n,cap-n,fmt,args);va_end(args);return k>=0&&(size_t)k<cap-n;}
LabResult lab_electrical_console(LabEditor *e,const LabTokens *t,char *out,size_t cap){
    const LabProject *p=lab_project(e);LabCommand c={0};LabId id,ordinal;double value;
#define IS(s,n) (!strcmp(t->token[0],s)&&t->count==(n))
#define ID(i,v) do{if(!lab_parse_id(t->token[i],&(v)))goto bad;}while(0)
#define D(i,v) do{if(!lab_parse_double(t->token[i],&(v)))goto bad;}while(0)
#define OUT(...) do{if(!append(out,cap,__VA_ARGS__))return lab_result(LAB_CONFLICT,0,"response capacity exceeded");}while(0)
    if(IS("e.spice.export",2))return lab_spice_export(p,t->token[1]);
    if(IS("e.spice.import",2))return lab_spice_import(e,t->token[1]);
    if(IS("e.model",2)){const LabModelCard *m=lab_model_card(t->token[1]);if(!m)return lab_result(LAB_NOT_FOUND,0,"model card missing");OUT("%s version %u\n%s\nAssumptions: %s\nParameters: %s\nValidity: %s\nReferences: %s\nValidation: %s\n",m->name,m->version,m->equations,m->assumptions,m->parameters,m->validity,m->references,m->validation);return lab_result(LAB_OK,0,"model card inspected");}
    if(IS("e.help",1)){
        OUT("e.spice.export FILE | e.spice.import FILE | e.model Battery|DCMotor|Diode|Controller|Coupling\ne.net NAME [ground] | e.device TYPE NAME [VALUE]\ne.connect DEVICE ORDINAL NET (NET=0 disconnect)\ne.param DEVICE PARAMETER VALUE | e.wave DEVICE dc|step|pulse|sine P0 P1 P2 P3 P4 P5\ne.bind DEVICE ENTITY JOINT CONTROL | e.symbol DEVICE X Y\ne.delete ID | e.list | e.inspect DEVICE\ne.dc | e.transient DURATION | e.configure be|trap|bdf2 MIN_DT MAX_DT RTOL [V_ATOL I_ATOL]\n");return lab_result(LAB_OK,0,"electrical commands");
    }
    if(!strcmp(t->token[0],"e.net")&&(t->count==2||t->count==3)){
        if(strlen(t->token[1])>=sizeof c.enet.name)goto bad;
        c.kind=LAB_SET_ENET;strcpy(c.enet.name,t->token[1]);
        if(t->count==3){if(strcmp(t->token[2],"ground"))goto bad;c.enet.ground=1;}
        return lab_apply(e,&c);
    }
    if(!strcmp(t->token[0],"e.device")&&(t->count==3||t->count==4)){
        unsigned type=0;for(;type<=LAB_E_DAC;type++)if(!strcmp(t->token[1],lab_device_type_name(type)))break;
        if(type>LAB_E_DAC||strlen(t->token[2])>=sizeof c.device.name)goto bad;
        c.kind=LAB_SET_DEVICE;c.device=lab_device_default(type);strcpy(c.device.name,t->token[2]);if(t->count==4){D(3,value);c.device.parameter[0]=value;}
        /* Motors need their joint at creation; use e.motor for explicit binding. */
        return lab_apply(e,&c);
    }
    if(IS("e.motor",4)){ID(2,id);ID(3,ordinal);c.kind=LAB_SET_DEVICE;c.device=lab_device_default(LAB_E_MOTOR);c.device.entity=id;c.device.joint=ordinal;if(strlen(t->token[1])>=sizeof c.device.name)goto bad;strcpy(c.device.name,t->token[1]);return lab_apply(e,&c);}
    if(IS("e.connect",4)){ID(1,id);ID(2,ordinal);ID(3,c.other);if(ordinal>3)goto bad;const LabElectricalTerminal *v=lab_device_terminal(p,id,(unsigned)ordinal);if(!v)return lab_result(LAB_NOT_FOUND,id,"terminal not found");c.kind=LAB_SET_TERMINAL;c.id=v->id;c.terminal=*v;c.terminal.net=c.other;return lab_apply(e,&c);}
    if(IS("e.param",4)){ID(1,c.id);D(3,value);const LabElectricalDevice *v=lab_device(p,c.id);if(!v)return lab_result(LAB_NOT_FOUND,c.id,"device not found");unsigned k=0;for(;k<12;k++){const char *name=lab_device_parameter_name(v->type,k);if(name&&!strcmp(t->token[2],name))break;}if(k==12)goto bad;c.kind=LAB_SET_DEVICE;c.device=*v;c.device.parameter[k]=value;return lab_apply(e,&c);}
    if(IS("e.wave",9)){ID(1,c.id);const LabElectricalDevice *v=lab_device(p,c.id);if(!v)return lab_result(LAB_NOT_FOUND,c.id,"device not found");const char *names[]={"dc","step","pulse","sine"};unsigned k=0;for(;k<4;k++)if(!strcmp(t->token[2],names[k]))break;if(k==4)goto bad;c.kind=LAB_SET_DEVICE;c.device=*v;c.device.waveform=k;for(unsigned j=0;j<6;j++){D(3+j,c.device.wave[j]);}return lab_apply(e,&c);}
    if(IS("e.bind",5)){ID(1,c.id);const LabElectricalDevice *v=lab_device(p,c.id);if(!v)return lab_result(LAB_NOT_FOUND,c.id,"device not found");c.kind=LAB_SET_DEVICE;c.device=*v;ID(2,c.device.entity);ID(3,c.device.joint);ID(4,c.device.control);return lab_apply(e,&c);}
    if(IS("e.symbol",4)){ID(1,id);c.kind=LAB_SET_SYMBOL;c.symbol.device=id;D(2,c.symbol.x);D(3,c.symbol.y);for(size_t i=0;i<lab_symbol_count(p);i++)if(lab_symbol_at(p,i)->device==id)c.id=lab_symbol_at(p,i)->id;return lab_apply(e,&c);}
    if(IS("e.delete",2)){ID(1,c.id);c.kind=LAB_DELETE_ELECTRICAL;return lab_apply(e,&c);}
    if(IS("e.list",1)){
        for(size_t i=0;i<lab_enet_count(p);i++){const LabElectricalNet *n=lab_enet_at(p,i);OUT("net %" PRIu64 " %s%s\n",n->id,n->name,n->ground?" [ground]":"");}
        for(size_t i=0;i<lab_device_count(p);i++){const LabElectricalDevice *d=lab_device_at(p,i);OUT("device %" PRIu64 " %s %s entity=%" PRIu64 "\n",d->id,lab_device_type_name(d->type),d->name,d->entity);}return lab_result(LAB_OK,0,"electrical graph listed");
    }
    if(IS("e.inspect",2)){ID(1,id);const LabElectricalDevice *d=lab_device(p,id);if(!d)return lab_result(LAB_NOT_FOUND,id,"device missing");OUT("device=%" PRIu64 " model=%s version=%u entity=%" PRIu64 " joint=%" PRIu64 " control=%" PRIu64 "\n",id,lab_device_type_name(d->type),d->version,d->entity,d->joint,d->control);for(unsigned k=0;k<12;k++){const char *n=lab_device_parameter_name(d->type,k);if(n)OUT("%s=%.17g\n",n,d->parameter[k]);}for(unsigned k=0;k<lab_device_terminal_count(d->type);k++){const LabElectricalTerminal *v=lab_device_terminal(p,id,k);OUT("terminal %" PRIu64 " ordinal=%u net=%" PRIu64 "\n",v->id,k,v->net);}return lab_result(LAB_OK,id,"device inspected");}
    if(IS("e.configure",5)||IS("e.configure",7)){
        const char *names[]={"be","trap","bdf2"};unsigned method=0;for(;method<3;method++)if(!strcmp(t->token[1],names[method]))break;if(method==3)goto bad;c.kind=LAB_CONFIGURE_ELECTRICAL;c.electrical=lab_esettings_count(p)?*lab_esettings_at(p,0):lab_electrical_defaults();c.id=c.electrical.id;c.electrical.method=method;D(2,c.electrical.dt_min);D(3,c.electrical.dt_max);D(4,c.electrical.relative_tolerance);if(t->count==7){D(5,c.electrical.voltage_tolerance);D(6,c.electrical.current_tolerance);}return lab_apply(e,&c);
    }
    if(IS("e.dc",1)||IS("e.transient",2)){
        if(lab_in_transaction(e))return lab_result(LAB_CONFLICT,0,"commit before electrical analysis");
        double duration=0;if(t->count==2){D(1,duration);if(duration<=0||duration>3600)goto bad;}
        LabCircuit *circuit=NULL;LabResult r=lab_circuit_create(p,&circuit);if(r.code)return r;r=duration?lab_circuit_advance(circuit,duration):lab_circuit_dc(circuit);
        if(!r.code){
            bool ok=true;for(size_t i=0;i<lab_enet_count(p);i++){const LabElectricalNet *n=lab_enet_at(p,i);ok=append(out,cap,"net %" PRIu64 " V=%.12g\n",n->id,lab_circuit_voltage(circuit,n->id))&&ok;}
            for(size_t i=0;i<lab_device_count(p);i++){const LabDeviceState *d=lab_circuit_device_at(circuit,i);ok=append(out,cap,"device %" PRIu64 " I=%.12g A P=%.12g W\n",d->id,d->current,d->power)&&ok;}
            const LabCircuitDiagnostics *d=lab_circuit_diagnostics(circuit);ok=append(out,cap,"time=%.12g accepted=%" PRIu64 " rejected=%" PRIu64 " Newton=%" PRIu64 " residual=%.9g unknowns=%zu\n",d->time,d->accepted,d->rejected,d->newton_iterations,d->residual,d->unknowns)&&ok;
            if(!ok)r=lab_result(LAB_CONFLICT,0,"electrical result response too large");
        }
        lab_circuit_destroy(circuit);return r;
    }
bad:return lab_result(LAB_INVALID,0,"invalid electrical command; e.help lists syntax (SI values)");
#undef IS
#undef ID
#undef D
#undef OUT
}
