#include "records.h"
#include "lab/cad.h"
#include "lab/mechanics.h"
#include "lab/electrical.h"
#include "lab/thermal.h"
#include "lab/structural.h"
#include "lab/thermal_fem.h"
#include "lab/fluid.h"
#include "lab/requirement.h"
#include "lab/variant.h"
#include <inttypes.h>
#include <math.h>
#include <stdio.h>
#include <string.h>
#include <limits.h>
#include "record_catalog.inc"
size_t lab_agent_record_count(void){return sizeof records/sizeof *records;}
const AgentRecord *lab_agent_record_at(size_t i){return i<lab_agent_record_count()?records+i:NULL;}
const AgentRecord *lab_agent_record(const char *name){for(size_t i=0;i<lab_agent_record_count();i++)if(!strcmp(name,records[i].name))return records+i;return NULL;}
static LabResult result(LabCode c,const char *m){LabResult r={.code=c};snprintf(r.message,sizeof r.message,"%s",m);return r;}
static void atom(LabJsonWriter *w,const AgentField *f,const void *p){switch(f->type){case AF_ID:lab_json_write(w,"\"%" PRIu64 "\"",*(const LabId*)p);break;case AF_UINT:lab_json_write(w,"%u",*(const unsigned*)p);break;case AF_BOOL:lab_json_write(w,*(const bool*)p?"true":"false");break;case AF_DOUBLE:lab_json_write(w,"%.17g",*(const double*)p);break;case AF_STRING:lab_json_quote(w,p);break;}}
void lab_agent_record_write(LabJsonWriter *w,const AgentRecord *r,const void *p){lab_json_write(w,"{");for(size_t i=0;i<r->field_count;i++){const AgentField *f=r->fields+i;if(i)lab_json_write(w,",");lab_json_quote(w,f->name);lab_json_write(w,":");if(f->count>1)lab_json_write(w,"[");for(size_t k=0;k<f->count;k++){if(k)lab_json_write(w,",");atom(w,f,(const char*)p+f->offset+k*f->width);}if(f->count>1)lab_json_write(w,"]");}lab_json_write(w,"}");}
static void field_schema(LabJsonWriter *w,const AgentField *f){
    const char *type=f->type==AF_ID||f->type==AF_STRING?"string":f->type==AF_UINT?"integer":f->type==AF_BOOL?"boolean":"number";
    lab_json_write(w,"{\"type\":\"%s\"",type);
    if(f->type==AF_ID)lab_json_write(w,",\"pattern\":\"^(0|[1-9][0-9]{0,19})$\"");
    if(f->type==AF_STRING)lab_json_write(w,",\"maxLength\":%zu",f->width-1);
    if(f->type==AF_UINT)lab_json_write(w,",\"minimum\":0,\"maximum\":%u",UINT_MAX);
    lab_json_write(w,"}");
}
static const char *enum_description(const char *record,const char *field){
    if(!strcmp(field,"type")){
        if(!strcmp(record,"entity"))return "0 GENERIC, 1 PART (Box), 2 ASSEMBLY";
        if(!strcmp(record,"feature"))return "0 Sketch, 1 Extrude, 2 Revolve, 3 Linear Pattern, 4 Radial Pattern, 5 Mirror, 6 Plane, 7 Union, 8 Cut, 9 Intersect";
        if(!strcmp(record,"element"))return "0 Point, 1 Line, 2 Rectangle, 3 Circle, 4 Arc, 5 Polygon; expressions in model order";
        if(!strcmp(record,"constraint"))return "0 Coincident, 1 Horizontal, 2 Vertical, 3 Distance, 4 Radius, 5 Diameter, 6 Angle, 7 Parallel, 8 Perpendicular, 9 Equal, 10 Concentric, 11 Fillet, 12 Chamfer";
        if(!strcmp(record,"collider"))return "0 Plane, 1 Sphere, 2 Box, 3 Capsule, 4 Cylinder";
        if(!strcmp(record,"joint"))return "0 Fixed, 1 Revolute, 2 Prismatic, 3 Distance, 4 Spherical";
        if(!strcmp(record,"actuator"))return "0 Torque, 1 Force, 2 Velocity, 3 Servo";
        if(!strcmp(record,"device"))return "0 Resistor, 1 Capacitor, 2 Inductor, 3 Voltage, 4 Current, 5 Switch, 6 Diode, 7 Battery, 8 Motor, 9 Bridge, 10 DAC";
        if(!strcmp(record,"pin"))return "0 GPIO input, 1 GPIO output, 2 ADC, 3 PWM, 4 DAC";
        if(!strcmp(record,"sensor"))return "0 Angle, 1 Speed";
    }
    if(!strcmp(record,"device")&&!strcmp(field,"waveform"))return "0 DC, 1 Step, 2 Pulse, 3 Sine";
    if(!strcmp(field,"plane"))return "0 XY, 1 XZ, 2 YZ";
    if(!strcmp(field,"axis"))return "0 X, 1 Y, 2 Z (feature); unit vector (joint)";
    if(!strcmp(field,"motion"))return "0 STATIC, 1 DYNAMIC, 2 KINEMATIC";
    if(!strcmp(field,"mass_policy"))return "0 AUTO, 1 MANUAL";
    if(!strcmp(record,"parameter")&&!strcmp(field,"kind"))return "0 dimensionless, 1 length metres, 2 angle radians";
    if(!strcmp(field,"method"))return "0 Backward Euler, 1 Trapezoidal, 2 BDF2";
    return NULL;
}
const char *lab_agent_field_description(const AgentRecord *r,const AgentField *f){const char *d=enum_description(r->name,f->name);return d?d:f->description;}
void lab_agent_record_schema(LabJsonWriter *w,const AgentRecord *r){
    lab_json_write(w,"{\"type\":\"object\",\"additionalProperties\":false,\"properties\":{");
    for(size_t i=0;i<r->field_count;i++){
        const AgentField *f=r->fields+i;if(i)lab_json_write(w,",");lab_json_quote(w,f->name);lab_json_write(w,":");
        if(f->count>1)lab_json_write(w,"{\"type\":\"array\",\"maxItems\":%zu,\"items\":",f->count);
        field_schema(w,f);if(f->count>1)lab_json_write(w,"}");
        if(!w->failed){w->size--;w->data[w->size]=0;lab_json_write(w,",\"description\":");const char *description=enum_description(r->name,f->name);lab_json_quote(w,description?description:f->description);lab_json_write(w,"}");}
    }
    lab_json_write(w,"}}");
}
/* The create branch of lab_agent_record_apply: the record a set with no "id" starts from, before its argument fields are assigned. */
static void initial(const AgentRecord *r,LabCommand *c,unsigned device_type){
    if(!strcmp(r->name,"device"))c->device=lab_device_default(device_type);
    c->feature.version=!strcmp(r->name,"feature")?1:c->feature.version;
    if(!strcmp(r->name,"material")){c->material.version=1;c->material.density=1000;c->material.color[0]=c->material.color[1]=c->material.color[2]=0.5;}
    if(!strcmp(r->name,"body")){c->body.version=1;c->body.motion=LAB_DYNAMIC;}
    if(!strcmp(r->name,"collider")){c->collider.type=LAB_COLLIDER_BOX;c->collider.automatic=1;}
    if(!strcmp(r->name,"joint"))c->joint.axis[2]=1;
    if(!strcmp(r->name,"actuator")){c->actuator.maximum=1;c->actuator.gain=1;}
    if(!strcmp(r->name,"controller")){c->controller.version=1;c->controller.period=0.001;}
    if(!strcmp(r->name,"pin")){c->pin.high=1;c->pin.frequency=1000;c->pin.bits=12;}
    if(!strcmp(r->name,"sensor"))c->sensor.scale=1;
    if(!strcmp(r->name,"settings"))c->simulation=lab_simulation_preset(0);
    if(!strcmp(r->name,"thermal.material")){c->thermal_material.version=1;c->thermal_material.specific_heat=1000;c->thermal_material.minimum_temperature=1;c->thermal_material.maximum_temperature=1000;strcpy(c->thermal_material.provenance,"User specified; unverified");}
    if(!strcmp(r->name,"thermal.node")){c->thermal_node.version=1;c->thermal_node.capacity=1;c->thermal_node.initial_temperature=293.15;c->thermal_node.maximum_temperature=373.15;strcpy(c->thermal_node.name,"Thermal node");}
    if(!strcmp(r->name,"thermal.connection"))c->thermal_connection.conductance=1;
    if(!strcmp(r->name,"thermal.boundary")){c->thermal_boundary.temperature=293.15;c->thermal_boundary.coefficient=10;c->thermal_boundary.area=.01;}
    if(!strcmp(r->name,"thermal.coupling")){c->thermal_coupling.version=1;c->thermal_coupling.reference_temperature=293.15;c->thermal_coupling.minimum_temperature=250;c->thermal_coupling.maximum_temperature=500;}
    if(!strcmp(r->name,"thermal.settings"))c->thermal_settings=lab_thermal_defaults();
    if(!strcmp(r->name,"electrical_settings"))c->electrical=lab_electrical_defaults();
    if(!strcmp(r->name,"requirement")){c->requirement.version=LAB_REQUIREMENT_VERSION;c->requirement.safety_factor=0;}
    if(!strcmp(r->name,"variant"))c->variant.version=LAB_VARIANT_VERSION;
}
void lab_agent_record_initial(const AgentRecord *r,unsigned device_type,void *out){
    LabCommand c={.kind=r->create};initial(r,&c,device_type);
    if(!strcmp(r->name,"entity"))memset(out,0,r->size);else memcpy(out,(const char*)&c+r->offset,r->size);
}
static bool assign(const LabJson *j,unsigned i,const AgentField *f,void *p){double d;switch(f->type){case AF_ID:return lab_json_id(j,i,p);case AF_UINT:if(!lab_json_number(j,i,&d)||d<0||d>UINT_MAX||floor(d)!=d)return false;*(unsigned*)p=(unsigned)d;return true;case AF_BOOL:if(j->nodes[i].type!=LJ_BOOL)return false;*(bool*)p=!strcmp(j->nodes[i].text,"true");return true;case AF_DOUBLE:return lab_json_number(j,i,p);case AF_STRING:{const char *s=lab_json_string(j,i);if(!s||strlen(s)>=f->width)return false;strcpy(p,s);return true;}}return false;}
LabResult lab_agent_record_apply(LabEditor *e,const AgentRecord *r,const LabJson *j,unsigned args){
    if(!args||j->nodes[args].type!=LJ_OBJECT)return result(LAB_INVALID,"arguments must be an object");
    LabCommand c={.kind=r->create};LabId id=0;unsigned idnode=lab_json_get(j,args,"id");if(idnode&&!lab_json_id(j,idnode,&id))return result(LAB_INVALID,"ID must be a uint64 decimal string");
    const LabProject *p=lab_project(e);void *data=(char*)&c+r->offset;LabEntity entity={0};if(!strcmp(r->name,"entity"))data=&entity;
    if(id){const void *old=NULL;for(size_t k=0;k<r->count(p);k++){const void *v=r->at(p,k);if(*(const LabId*)v==id){old=v;break;}}if(!old)return result(LAB_NOT_FOUND,"record not found");memcpy(data,old,r->size);c.kind=r->edit;}
    else {
        unsigned device_type=0;
        if(!strcmp(r->name,"device")){double type=0;unsigned n=lab_json_get(j,args,"type");if(n&&!lab_json_number(j,n,&type))return result(LAB_INVALID,"invalid device type");if(type<0||type>LAB_E_DAC||floor(type)!=type)return result(LAB_INVALID,"invalid device type");device_type=(unsigned)type;}
        initial(r,&c,device_type);
    }
    for(unsigned n=j->nodes[args].child;n;n=j->nodes[n].next){const AgentField *f=NULL;for(size_t k=0;k<r->field_count;k++)if(!strcmp(j->nodes[n].key,r->fields[k].name))f=r->fields+k;if(!f)return result(LAB_INVALID,"unknown argument field");void *dst=(char*)data+f->offset;
        if(f->count==1){if(!assign(j,n,f,dst))return result(LAB_INVALID,"field type, size or finite-value validation failed");}
        else {if(j->nodes[n].type!=LJ_ARRAY)return result(LAB_INVALID,"array required");size_t k=0;for(unsigned a=j->nodes[n].child;a;a=j->nodes[a].next,k++)if(k>=f->count||!assign(j,a,f,(char*)dst+k*f->width))return result(LAB_INVALID,"invalid array item or length");}
    }
    c.id=id;
    if(!strcmp(r->name,"entity")){if(id)return result(LAB_INVALID,"use entity.rename/transform/reparent for existing entities");c.entity_type=entity.type;c.parent=entity.parent;memcpy(c.name,entity.name,sizeof c.name);c.box=(LabBox){{0.1,0.1,0.1}};}
    return lab_apply(e,&c);
}
