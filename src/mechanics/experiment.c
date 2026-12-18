#include "lab/platform.h"
#include "lab/experiment.h"
#include "runtime.h"
#include "text.h"
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include <inttypes.h>
#include <errno.h>
#include <float.h>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>
struct LabExperiment  {
    LabId id;
    uint64_t revision;
    LabSimulationInstance *runtime;
    LabMeasurementChannel *channels;
    size_t channel_count,samples,capacity;
    double *values;
    unsigned stride,shares;
    bool complete;
    LabCode failure;
};
static LabResult reserve(LabExperiment *e) {
    if(e->samples<e->capacity)return lab_result(LAB_OK,0,"sample capacity available");
    size_t cap=e->capacity?e->capacity*2:256;
    if(cap>1000000||e->channel_count>16000000/cap)return lab_result(LAB_CONFLICT,0,"experiment result capacity exceeded (16 million values)");
    double *v=realloc(e->values,cap*e->channel_count*sizeof *v);
    if(!v)return lab_result(LAB_OOM,0,"result buffer allocation failed");
    e->values=v;
    e->capacity=cap;
    return lab_result(LAB_OK,0,"result buffer reserved");
}
static double value(const LabSimulationInstance *s,const LabMeasurementChannel *c) {
    const LabSimulationDiagnostics *d=lab_simulation_diagnostics(s);
    const LabMixedSignal *mixed=lab_simulation_mixed(s);
    if(c->kind>=400&&c->kind<=407){const LabCouplingDiagnostics *q=lab_simulation_coupling(s);switch(c->kind){case 400:return d->actual_substeps;case 401:return d->smooth_integration;case 402:return d->contact_velocity_residual;case 403:return d->friction_impulse_change;case 404:return q->strong_iterations;case 405:return q->strong_residual;case 406:return q->relaxation;case 407:return q->strong_converged;}}
    const LabThermalRuntime *thermal=lab_simulation_thermal(s);
    if(c->kind>=300&&s->fluid){
        const LabFluidDiagnostics *fd=lab_fluid_network_diagnostics(s->fluid);
        if(!c->source){switch(c->kind){case 300:return fd->time;case 301:return fd->residual;case 302:return fd->energy_residual;case 303:return fd->solid_energy;case 304:return fd->reservoir_energy;case 305:return fd->warnings;}}
        if(c->kind>=320){const LabFluidBranchState *v=lab_fluid_network_branch(s->fluid,c->source);if(!v)return 0;switch(c->kind){case 320:return v->flow;case 321:return v->mass_flow;case 322:return v->velocity;case 323:return v->reynolds;case 324:return v->pressure_drop;case 325:return v->pump_power;}}
        else {const LabFluidNodeState *v=lab_fluid_network_node(s->fluid,c->source);if(!v)return 0;switch(c->kind){case 310:return v->pressure;case 311:return v->temperature;case 312:return v->volume;case 313:return v->level;case 314:return v->heat;}}
        return 0;
    }
    if(c->kind>=200&&thermal){
        const LabThermalDiagnostics *td=lab_thermal_diagnostics(thermal);
        if(!c->source)switch(c->kind){
            case 200:return td->time;case 201:return td->stored_energy;case 202:return td->source_energy;
            case 203:return td->environment_energy;case 204:return td->energy_residual;case 205:return td->maximum_temperature;
            case 206:return td->warnings;case 207:return (double)td->steps;case 208:return lab_simulation_thermal_pending(s);case 209:return td->residual;case 231:return td->roundoff_residual;case 232:return td->nonlinear_iterations;case 233:return td->line_searches;
        }
        if(c->kind==230)return lab_thermal_connection_flow(thermal,c->source);
        const LabThermalState *v=lab_thermal_state(thermal,c->source);if(!v)return 0;
        switch(c->kind){case 210:return v->temperature;case 211:return v->generated;case 212:return v->conducted;
            case 213:return v->environment;case 214:return v->stored_energy;case 215:return v->peak_temperature;case 216:return v->threshold_time;case 217:return v->capacity;}
    }
    if(c->kind>=40&&mixed){
        const LabCircuit *circuit=lab_mixed_circuit(mixed);
        const LabCircuitDiagnostics *electrical=lab_circuit_diagnostics(circuit);
        const LabCouplingDiagnostics *coupling=lab_simulation_coupling(s);
        if(!c->source)switch(c->kind){
            case 40:return electrical->time;case 41:return (double)electrical->accepted;
            case 42:return (double)electrical->rejected;case 43:return (double)electrical->newton_iterations;
            case 44:return electrical->residual;case 45:return coupling->mechanical_work;
            case 46:return coupling->electrical_conversion_energy;case 47:return coupling->energy_residual;
            case 48:return electrical->warnings|coupling->warnings|lab_mixed_diagnostics(mixed)->warnings;
            case 49:return (double)lab_mixed_diagnostics(mixed)->events;
        }
        if(c->kind==100)return lab_circuit_voltage(circuit,c->source);
        if(c->kind>=110&&c->kind<=121){
            const LabDeviceState *v=lab_circuit_device(circuit,c->source);if(!v)return 0;
            switch(c->kind){case 110:return v->voltage;case 111:return v->current;case 112:return v->power;
                case 113:return v->heat;case 114:return v->soc;case 115:return v->back_emf;case 116:return v->torque;
                case 117:return v->electrical_energy;case 118:return v->heat_energy;case 119:return v->conversion_energy;
                case 120:return v->stored_energy;case 121:return v->current_integral;}
        }
        if(c->kind>=130&&c->kind<=132){const LabPinState *v=lab_mixed_pin(mixed,c->source);return !v?0:c->kind==130?v->value:c->kind==131?v->sampled:v->level;}
        if(c->kind>=140&&c->kind<=143){const LabControllerRuntime *v=lab_mixed_controller(mixed,c->source);if(!v)return 0;return c->kind==140?(double)v->execution.ticks:c->kind==141?(double)v->execution.instructions:c->kind==142?v->time:v->execution.warnings;}
        if(c->kind==150){double v=0;(void)lab_simulation_sensor(s,c->source,&v);return v;}
    }
    if(!c->source) {
        switch(c->kind) {
            case 0:return d->time;
            case 1:return d->kinetic_energy;
            case 2:return d->potential_energy;
            case 3:return d->maximum_penetration;
            case 4:return d->maximum_joint_error;
            case 5:return d->residual;
            case 6:return (double)d->contacts;
        case 7:return d->energy_change;
        case 8:case 9:{double sum=0;for(size_t i=0;i<d->contacts;i++){const LabContact *contact=lab_simulation_contact_at(s,i);sum+=c->kind==8?contact->normal_impulse:norm(contact->friction_impulse);}return sum;}
            default:return 0;
        }
    }
    if(c->kind<30) {
        const LabBodyState *b=lab_simulation_body(s,c->source);
        if(!b)return 0;
        switch(c->kind) {
            case 10:return b->position.x;
            case 11:return b->position.y;
            case 12:return b->position.z;
            case 13:return b->velocity.x;
            case 14:return b->velocity.y;
            case 15:return b->velocity.z;
            case 16:return b->angular_velocity.x;
            case 17:return b->angular_velocity.y;
            case 18:return b->angular_velocity.z;
            case 19:return b->orientation.w;
            case 20:return b->orientation.x;
            case 21:return b->orientation.y;
            case 22:return b->orientation.z;
            case 23:return .5*b->mass.mass*lab_dot(b->velocity,b->velocity)+.5*lab_dot(b->angular_velocity,inertia_apply(b,b->angular_velocity,false));
            default:return 0;
        }
    }
    for(size_t i=0;i<d->joints;i++) {
        const LabJointState *j=lab_simulation_joint_at(s,i);
        if(j->id==c->source)switch(c->kind) {
            case 30:return j->position;
            case 31:return j->velocity;
            case 32:return j->effort;
            case 33:return j->reaction_force;
            case 34:return j->reaction_torque;
            case 35:return j->error;
            default:return 0;
        }
    }
    return 0;
}
static void sample(LabExperiment *e) {
    for(size_t i=0;i<e->channel_count;i++)e->values[e->samples*e->channel_count+i]=value(e->runtime,&e->channels[i]);
    e->samples++;
}
static void channel(LabExperiment *e,LabId id,unsigned kind,const char *name,const char *unit) {
    LabMeasurementChannel *c=&e->channels[e->channel_count++];
    c->source=id;
    c->kind=kind;
    snprintf(c->name,sizeof c->name,"%s",name);
    snprintf(c->unit,sizeof c->unit,"%s",unit);
}
LabResult lab_experiment_create(const LabProject *p,unsigned stride,LabExperiment **out) {
    if(!p||!out||!stride||stride>100000)return lab_result(LAB_INVALID,0,"invalid experiment arguments");
    *out=NULL;
    LabExperiment *e=calloc(1,sizeof *e);
    if(!e)return lab_result(LAB_OOM,0,"experiment allocation failed");
    LabResult r=lab_simulation_create(p,&e->runtime);
    if(r.code) {
        free(e);
        return r;
    }
    e->stride=stride;
    e->revision=lab_project_revision(p);
    size_t total=18+p->bodies_count*14+p->joints_count*6;
    if(e->runtime->mixed)total+=10+p->enets_count+12*p->devices_count+3*p->pins_count+4*p->controllers_count+p->sensors_count;
    if(e->runtime->thermal)total+=13+8*p->thermal_nodes_count+p->thermal_connections_count;
    if(e->runtime->fluid)total+=6+5*p->fluid_nodes_count+6*p->fluid_components_count;
    if(total>40000){lab_experiment_destroy(e);return lab_result(LAB_CONFLICT,0,"experiment channel capacity exceeds 40000");}
    e->channels=calloc(total,sizeof *e->channels);
    if(!e->channels) {
        lab_experiment_destroy(e);
        return lab_result(LAB_OOM,0,"channel allocation failed");
    }
    channel(e,0,0,"time","s");
    channel(e,0,1,"kinetic_energy","J");
    channel(e,0,2,"potential_energy","J");
    channel(e,0,3,"penetration","m");
    channel(e,0,4,"joint_error","m");
    channel(e,0,5,"constraint_residual","mixed");
    channel(e,0,6,"contact_count","1");
    static const char *names[]= {
        "position_x","position_y","position_z","velocity_x","velocity_y","velocity_z","omega_x","omega_y","omega_z","quaternion_w","quaternion_x","quaternion_y","quaternion_z","body_kinetic_energy"
    };
    for(size_t i=0;i<p->bodies_count;i++)for(unsigned k=0;k<14;k++)channel(e,p->bodies[i].id,10+k,names[k],k<3?"m":k<6?"m/s":k<9?"rad/s":k<13?"1":"J");
    const char *jn[]= {
        "joint_position","joint_velocity","actuator_effort","reaction_force","reaction_torque","anchor_error"
    };
    for(size_t i=0;i<p->joints_count;i++)for(unsigned k=0;k<6;k++) {
        bool angular=p->joints[i].type==LAB_JOINT_REVOLUTE;
        channel(e,p->joints[i].id,30+k,jn[k],k==0?(angular?"rad":"m"):k==1?(angular?"rad/s":"m/s"):k==2?(angular?"N*m":"N"):k==3?"N":k==4?"N*m":"m");
    }
    const char *numerical[]={"actual_substeps","smooth_integrator","contact_velocity_residual","friction_impulse_change","coupling_iterations","coupling_residual","coupling_relaxation","coupling_converged"};for(unsigned k=0;k<8;k++)channel(e,0,400+k,numerical[k],k==2?"m/s":k==3?"N*s":"1");
    channel(e,0,7,"energy_change","J");channel(e,0,8,"normal_impulse_sum","N*s");channel(e,0,9,"friction_impulse_sum","N*s");
    if(e->runtime->mixed){
        const char *names[]={"electrical_time","electrical_steps","electrical_rejections","newton_iterations","electrical_residual","motor_mechanical_work","motor_conversion_energy","coupling_energy_error","model_warnings","digital_events"};
        for(unsigned i=0;i<10;i++)channel(e,0,40+i,names[i],i==0?"s":i>=5&&i<=7?"J":"1");
        for(size_t i=0;i<p->enets_count;i++)channel(e,p->enets[i].id,100,"net_voltage","V");
        const char *dn[]={"device_voltage","device_current","device_power","heat_power","battery_soc","back_emf","motor_torque","electrical_energy","heat_energy","conversion_energy","stored_energy","charge_integral"};
        const char *du[]={"V","A","W","W","1","V","N*m","J","J","J","J","C"};
        for(size_t i=0;i<p->devices_count;i++)for(unsigned k=0;k<12;k++)channel(e,p->devices[i].id,110+k,dn[k],du[k]);
        for(size_t i=0;i<p->pins_count;i++){const LabControllerPin *pin=&p->pins[i];const LabSensorDefinition *sensor=lab_sensor(p,pin->source);const char *unit=sensor?(sensor->type==LAB_SENSOR_ANGLE?"rad":"rad/s"):"V";channel(e,pin->id,130,"pin_output","1");channel(e,pin->id,131,"adc_sample",unit);channel(e,pin->id,132,"pin_level","1");}
        for(size_t i=0;i<p->controllers_count;i++){channel(e,p->controllers[i].id,140,"controller_ticks","1");channel(e,p->controllers[i].id,141,"controller_instructions","1");channel(e,p->controllers[i].id,142,"controller_time","s");channel(e,p->controllers[i].id,143,"controller_warnings","1");}
        for(size_t i=0;i<p->sensors_count;i++)channel(e,p->sensors[i].id,150,"sensor_value",p->sensors[i].type==LAB_SENSOR_ANGLE?"rad":"rad/s");
    }
    if(e->runtime->thermal){
        const char *tn[]={"thermal_time","thermal_stored_energy","thermal_source_energy","thermal_environment_energy","thermal_energy_residual","thermal_maximum_temperature","thermal_warnings","thermal_steps","thermal_pending_heat","thermal_residual"};
        const char *tu[]={"s","J","J","J","J","K","1","1","J","W"};
        for(unsigned k=0;k<10;k++)channel(e,0,200+k,tn[k],tu[k]);
        channel(e,0,231,"thermal_roundoff_residual","W");channel(e,0,232,"thermal_newton_iterations","1");channel(e,0,233,"thermal_line_searches","1");
        const char *nn[]={"temperature","generated_heat","conducted_heat","environment_loss","stored_thermal_energy","peak_temperature","temperature_threshold_time","thermal_capacity"};
        const char *nu[]={"K","W","W","W","J","K","s","J/K"};
        for(size_t i=0;i<p->thermal_nodes_count;i++)for(unsigned k=0;k<8;k++)channel(e,p->thermal_nodes[i].id,210+k,nn[k],nu[k]);
        for(size_t i=0;i<p->thermal_connections_count;i++)if(p->thermal_connections[i].type!=LAB_THERMAL_IDEAL)channel(e,p->thermal_connections[i].id,230,"connection_heat_flow","W");
    }
    if(e->runtime->fluid){
        const char *dn[]={"fluid_time","fluid_residual","fluid_energy_residual","fluid_solid_energy","fluid_reservoir_energy","fluid_warnings"};const char *du[]={"s","1","J","J","J","1"};
        for(unsigned k=0;k<6;k++)channel(e,0,300+k,dn[k],du[k]);
        const char *nn[]={"fluid_pressure","fluid_temperature","fluid_volume","fluid_level","fluid_heat"};const char *nu[]={"Pa","K","m3","m","W"};
        for(size_t i=0;i<p->fluid_nodes_count;i++)for(unsigned k=0;k<5;k++)channel(e,p->fluid_nodes[i].id,310+k,nn[k],nu[k]);
        const char *bn[]={"volume_flow","mass_flow","fluid_velocity","reynolds","pressure_drop","pump_power"};const char *bu[]={"m3/s","kg/s","m/s","1","Pa","W"};
        for(size_t i=0;i<p->fluid_components_count;i++)for(unsigned k=0;k<6;k++)channel(e,p->fluid_components[i].id,320+k,bn[k],bu[k]);
    }
    r=reserve(e);
    if(r.code) {
        lab_experiment_destroy(e);
        return r;
    }
    sample(e);
    *out=e;
    return lab_result(LAB_OK,0,"experiment recording started");
}
LabExperiment *lab_experiment_retain(LabExperiment *e){if(!e||!e->complete||e->shares==UINT32_MAX)return NULL;e->shares++;return e;}
void lab_experiment_destroy(LabExperiment *e) {
    if(e&&e->shares){e->shares--;return;}
    if(e) {
        lab_simulation_destroy(e->runtime);
        free(e->channels);
        free(e->values);
        free(e);
    }
}
LabSimulationInstance *lab_experiment_runtime(LabExperiment *e) {
    return e&&!e->complete?e->runtime:NULL;
}
const LabSimulationInstance *lab_experiment_simulation(const LabExperiment *e){return e?e->runtime:NULL;}
LabResult lab_experiment_step(LabExperiment *e) {
    if(!e||e->complete)return lab_result(LAB_CONFLICT,0,"experiment is immutable or missing");
    bool capture=(lab_simulation_diagnostics(e->runtime)->steps+1)%e->stride==0;
    if(capture) {
        LabResult r=reserve(e);
        if(r.code)return r;
    }
    LabResult r=lab_simulation_step(e->runtime);
    if(r.code) {
        e->failure=r.code;
        e->complete=true;
        e->runtime->sealed=true;
        return r;
    }
    if(capture)sample(e);
    return r;
}
LabResult lab_experiment_finish(LabExperiment *e) {
    if(!e)return lab_result(LAB_INVALID,0,"null experiment");
    if(e->complete)return lab_result(LAB_OK,e->id,"already completed");
    bool capture=e->values[(e->samples-1)*e->channel_count]!=lab_simulation_diagnostics(e->runtime)->time;
    if(capture){LabResult r=reserve(e);if(r.code)return r;}
    LabResult flush=lab_simulation_flush_thermal(e->runtime);
    if(flush.code){e->failure=flush.code;e->complete=true;e->runtime->sealed=true;return flush;}
    if(capture) sample(e);
    else if(e->runtime->thermal||e->runtime->fluid){for(size_t i=0;i<e->channel_count;i++)if(e->channels[i].kind>=200)e->values[(e->samples-1)*e->channel_count+i]=value(e->runtime,e->channels+i);}
    e->complete=true;
    e->runtime->sealed=true;
    return lab_result(LAB_OK,e->id,"experiment completed; results immutable");
}
bool lab_experiment_complete(const LabExperiment *e) {
    return e&&e->complete;
}
size_t lab_experiment_samples(const LabExperiment *e) {
    return e?e->samples:0;
}
size_t lab_experiment_channels(const LabExperiment *e) {
    return e?e->channel_count:0;
}
const LabMeasurementChannel *lab_experiment_channel(const LabExperiment *e,size_t i) {
    return e&&i<e->channel_count?&e->channels[i]:NULL;
}
double lab_experiment_value(const LabExperiment *e,size_t sample_index,size_t c) {
    return e&&sample_index<e->samples&&c<e->channel_count?e->values[sample_index*e->channel_count+c]:NAN;
}
LabId lab_experiment_id(const LabExperiment *e) {
    return e?e->id:0;
}
uint64_t lab_experiment_revision(const LabExperiment *e) {
    return e?e->revision:0;
}
LabResult lab_experiment_statistics(const LabExperiment *e,size_t c,LabChannelStatistics *out) {
    if(!e||!out||c>=e->channel_count||!e->samples)return lab_result(LAB_INVALID,0,"invalid channel statistics");
    *out=(LabChannelStatistics) {
        .minimum=INFINITY,.maximum=-INFINITY
    };
    double sum=0;
    for(size_t i=0;i<e->samples;i++) {
        double x=e->values[i*e->channel_count+c];
        out->minimum=fmin(out->minimum,x);
        out->maximum=fmax(out->maximum,x);
        out->peak=fmax(out->peak,fabs(x));

        out->final=x;
    }
    if(out->peak>0)for(size_t i=0;i<e->samples;i++){double normalized=e->values[i*e->channel_count+c]/out->peak;sum+=normalized*normalized;}
    out->rms=out->peak*sqrt(sum/e->samples);
    return lab_result(LAB_OK,0,"statistics computed");
}
LabResult lab_experiment_compare(const LabExperiment *a,const LabExperiment *b,size_t ca,size_t cb,LabExperimentComparison *out) {
    if(!a||!b||!out||ca>=a->channel_count||cb>=b->channel_count||strcmp(a->channels[ca].unit,b->channels[cb].unit)||a->channels[ca].kind!=b->channels[cb].kind)return lab_result(LAB_INVALID,0,"comparison requires matching channel quantity and units");
    memset(out,0,sizeof *out);
    LabResult r=lab_experiment_statistics(a,ca,&out->a);
    if(r.code)return r;
    r=lab_experiment_statistics(b,cb,&out->b);
    if(r.code)return r;
    out->final_difference=out->b.final-out->a.final;
    out->percent_defined=fabs(out->a.final)>1e-15;
    if(out->percent_defined)out->final_percent=100*out->final_difference/fabs(out->a.final);
    out->rms_difference=out->b.rms-out->a.rms;
    return lab_result(LAB_OK,0,"channel summaries compared (independent time grids)");
}
/* Results use explicit little-endian IEEE754 binary64 values; metadata stays text. */ static bool put64(FILE *f,uint64_t u) {
    for(unsigned i=0;i<8;i++)if(fputc((int)((u>>(8*i))&255),f)==EOF)return false;
    return true;
}
static bool get64(FILE *f,uint64_t *u) {
    *u=0;
    for(unsigned i=0;i<8;i++) {
        int c=fgetc(f);
        if(c==EOF)return false;
        *u|=(uint64_t)(unsigned)c<<(8*i);
    }
    return true;
}
static FILE *exclusive(const char *path) {
    int fd=open(path,O_WRONLY|O_CREAT|O_EXCL|O_NOFOLLOW,0600);
    if(fd<0)return NULL;
    FILE *f=fdopen(fd,"wb");
    if(!f)close(fd);
    return f;
}
static bool finish_file(FILE *f) {
    bool ok=!ferror(f);
    if(fflush(f)||lab_sync_file(fileno(f)))ok=false;
    if(fclose(f))ok=false;
    return ok;
}
LabResult lab_experiment_store(LabExperiment *e,const char *directory) {
    if(!e||!e->complete||!directory||!*directory||!e->runtime)return lab_result(LAB_CONFLICT,0,"only completed locally recorded experiments can be stored");
    if(e->id)return lab_result(LAB_CONFLICT,e->id,"experiment already stored");
    if(sizeof(double)!=8||DBL_MANT_DIG!=53||DBL_MAX_EXP!=1024)return lab_result(LAB_VERSION,0,"binary64 result storage unsupported");
    char runs[1024],temp[1200],path[1400],final[1200];
    if(snprintf(runs,sizeof runs,"%s/runs",directory)>=(int)sizeof runs)return lab_result(LAB_INVALID,0,"result path too long");
    if(mkdir(directory,0700)&&errno!=EEXIST)return lab_result(LAB_IO,0,"cannot create result root");
    if(mkdir(runs,0700)&&errno!=EEXIST)return lab_result(LAB_IO,0,"cannot create runs directory");
    LabId id=1;
    for(;id<1000000;id++) {
        snprintf(final,sizeof final,"%s/%06" PRIu64,runs,id);
        struct stat st;
        if(lstat(final,&st)&&errno==ENOENT)break;
    }
    if(id==1000000)return lab_result(LAB_CONFLICT,0,"run ID capacity exhausted");
    snprintf(temp,sizeof temp,"%s/.%06" PRIu64 "-%ld-XXXXXX",runs,id,(long)getpid());
    if(!mkdtemp(temp))return lab_result(LAB_IO,0,"cannot reserve private run directory");
    snprintf(path,sizeof path,"%s/definition.lab",temp);
    LabEditor snapshot= {
        .project=e->runtime->definition
    };
    LabResult r=lab_save(&snapshot,path);
    if(r.code)return r;
    char manifest[1500];
    snprintf(manifest,sizeof manifest,"%s/manifest",path);
    FILE *f=fopen(manifest,"rb");
    if(!f)return lab_result(LAB_IO,0,"cannot hash definition");
    uint64_t hash=UINT64_C(14695981039346656037);
    int c;
    while((c=fgetc(f))!=EOF) {
        hash^=(unsigned)c;
        hash*=UINT64_C(1099511628211);
    }
    bool ok=!ferror(f);
    fclose(f);
    if(!ok)return lab_result(LAB_IO,0,"definition hash read failure");
    snprintf(path,sizeof path,"%s/series.bin",temp);
    f=exclusive(path);
    if(!f)return lab_result(LAB_IO,0,"cannot write series");
    ok=fwrite("LABTS001",1,8,f)==8&&put64(f,e->channel_count)&&put64(f,e->samples);
    for(size_t i=0;i<e->channel_count*e->samples&&ok;i++) {
        uint64_t u;
        memcpy(&u,&e->values[i],8);
        ok=put64(f,u);
    }
    if(!finish_file(f)||!ok)return lab_result(LAB_IO,0,"series write failed");
    snprintf(path,sizeof path,"%s/events.txt",temp);
    f=exclusive(path);
    if(!f)return lab_result(LAB_IO,0,"cannot write event log");
    fprintf(f,"LAB_EVENTS 2\n");
    for(size_t i=0;i<e->runtime->event_count;i++) {
        const LabRuntimeEvent *v=&e->runtime->events[i];
        fprintf(f,"%" PRIu64 " %u %" PRIu64 " %.17g %.17g %.17g %.17g %.17g %.17g %.17g\n",v->step,(unsigned)v->type,v->target,v->value.x,v->value.y,v->value.z,v->point.x,v->point.y,v->point.z,v->scalar);
    }
    if(!finish_file(f))return lab_result(LAB_IO,0,"event write failed");
    if(e->runtime->mixed){
        snprintf(path,sizeof path,"%s/mixed-events.txt",temp);f=exclusive(path);
        if(!f)return lab_result(LAB_IO,0,"cannot write controller event log");
        fputs("LAB_MIXED_EVENTS 1\n",f);
        for(size_t i=0;i<lab_mixed_event_count(e->runtime->mixed);i++){
            const LabMixedEvent *v=lab_mixed_event_at(e->runtime->mixed,i);
            fprintf(f,"%.17g %" PRIu64 " %" PRIu64 " %u %.17g\n",v->time,v->sequence,v->target,v->kind,v->value);
        }
        if(!finish_file(f))return lab_result(LAB_IO,0,"controller event log write failed");
    }
    snprintf(path,sizeof path,"%s/metadata",temp);
    f=exclusive(path);
    if(!f)return lab_result(LAB_IO,0,"cannot write metadata");
    const LabSimulationSettings *settings=&e->runtime->settings;
    fprintf(f,"LAB_EXPERIMENT %u\nID %" PRIu64 "\nREVISION %" PRIu64 "\nDEFINITION_FNV1A64 %016" PRIx64 "\nMODELS %u 2 1 1 1 1 1 1 1 1 1 1 1\nSOLVER %.17g %u %.17g %.17g %.17g\n",6u,id,e->revision,hash,LAB_DOCUMENT_VERSION,settings->dt,settings->iterations,settings->slop,settings->bias,settings->restitution_threshold);
    LabElectricalSettings electrical=e->runtime->definition.esettings_count?e->runtime->definition.esettings[0]:lab_electrical_defaults();
    fprintf(f,"ELECTRICAL %u %u %.17g %.17g %.17g %.17g %.17g %.17g\n",electrical.method,electrical.newton_limit,electrical.dt_min,electrical.dt_max,electrical.relative_tolerance,electrical.voltage_tolerance,electrical.current_tolerance,e->runtime->settings.dt);
    LabThermalSettings thermal=e->runtime->definition.thermal_settings_count?e->runtime->definition.thermal_settings[0]:lab_thermal_defaults();
    fprintf(f,"THERMAL %.17g %.17g %.17g %u\n",thermal.interval,e->runtime->thermal_stride*settings->dt,thermal.tolerance,thermal.iterations);
    fprintf(f,"NUMERICS %u %u %.17g %u %u %u %.17g %.17g\n",settings->integration,settings->substeps,settings->maximum_rotation,thermal.coupling_mode,thermal.coupling_iterations,thermal.aitken,thermal.coupling_tolerance,thermal.relaxation);
    fprintf(f,"STATUS %u\nSAMPLES %zu\nCHANNELS %zu\n",(unsigned)e->failure,e->samples,e->channel_count);
    for(size_t i=0;i<e->channel_count;i++) {
        LabMeasurementChannel *ch=&e->channels[i];
        fprintf(f,"CHANNEL %" PRIu64 " %u %s %s\n",ch->source,ch->kind,ch->name,ch->unit);
    }
    if(!finish_file(f))return lab_result(LAB_IO,0,"metadata write failed");
    /* Exclusive publication lock prevents two writers selecting the same ID. */ char lock[1400];
    snprintf(lock,sizeof lock,"%s/.publish-%06" PRIu64,runs,id);
    int fd=open(lock,O_WRONLY|O_CREAT|O_EXCL|O_NOFOLLOW,0600);
    if(fd<0)return lab_result(LAB_CONFLICT,0,"concurrent result publication; retry after inspecting private run");
    close(fd);
    struct stat st;
    ok=lstat(final,&st)!=0&&errno==ENOENT;
    if(ok)ok=rename(temp,final)==0;
    unlink(lock);
    if(!ok)return lab_result(LAB_IO,0,"immutable publication failed");
    e->id=id;
    int dir=open(runs,O_RDONLY|O_DIRECTORY|O_NOFOLLOW);
    if(dir<0||lab_sync_directory(dir)) {
        if(dir>=0)close(dir);
        return lab_result(LAB_IO,0,"run directory sync failed");
    }
    close(dir);
    e->id=id;
    return lab_result(LAB_OK,id,"immutable experiment stored");
}
static bool read_tokens(FILE *f,LabTokens *t,const char *tag,size_t count){char line[LAB_LINE_CAP];return fgets(line,sizeof line,f)&&strchr(line,'\n')&&lab_tokenize(line,t)&&t->count==count&&!strcmp(t->token[0],tag);}
LabResult lab_experiment_load(const char *directory,LabExperiment **out) {
    if(!directory||!out)return lab_result(LAB_INVALID,0,"invalid result load arguments");
    *out=NULL;
    char path[1400];
    if(snprintf(path,sizeof path,"%s/metadata",directory)>=(int)sizeof path)return lab_result(LAB_INVALID,0,"result path too long");
    int fd=open(path,O_RDONLY|O_NOFOLLOW|O_NONBLOCK);
    if(fd<0)return lab_result(LAB_IO,0,"cannot open experiment metadata");
    struct stat st;
    if(fstat(fd,&st)||!S_ISREG(st.st_mode)||st.st_size>8*1024*1024) {
        close(fd);
        return lab_result(LAB_MALFORMED,0,"invalid metadata file");
    }
    FILE *f=fdopen(fd,"r");
    if(!f) {
        close(fd);
        return lab_result(LAB_IO,0,"metadata stream failed");
    }
    LabExperiment *e=calloc(1,sizeof *e);
    if(!e) {
        fclose(f);
        return lab_result(LAB_OOM,0,"result allocation failed");
    }
    LabTokens t;
    LabId version=0,status=0,channels_id=0,samples_id=0,models[13]={0},iterations=0;
    size_t channels=0,samples=0;
    double dt=0,slop=0,bias=0,threshold=0;
    bool ok=read_tokens(f,&t,"LAB_EXPERIMENT",2)&&lab_parse_id(t.token[1],&version);
    if(ok&&version!=6){fclose(f);lab_experiment_destroy(e);return lab_result(LAB_RESULT_FORMAT_UNSUPPORTED,0,"supported experiment format: 6");}
    ok=ok&&read_tokens(f,&t,"ID",2)&&lab_parse_id(t.token[1],&e->id)&&e->id>0;
    ok=ok&&read_tokens(f,&t,"REVISION",2)&&lab_parse_id(t.token[1],&e->revision);
    ok=ok&&read_tokens(f,&t,"DEFINITION_FNV1A64",2)&&strlen(t.token[1])==16;
    if(ok)for(unsigned i=0;i<16;i++)if(!strchr("0123456789abcdef",t.token[1][i]))ok=false;
    ok=ok&&read_tokens(f,&t,"MODELS",14);
    if(ok)for(unsigned i=0;i<13;i++)ok=ok&&lab_parse_id(t.token[i+1],&models[i]);
    if(ok)for(unsigned i=0;i<13;i++)if(models[i]!=(i==0?LAB_DOCUMENT_VERSION:i==1?2:1))ok=false;
    ok=ok&&read_tokens(f,&t,"SOLVER",6)&&lab_parse_double(t.token[1],&dt)&&lab_parse_id(t.token[2],&iterations)&&lab_parse_double(t.token[3],&slop)&&lab_parse_double(t.token[4],&bias)&&lab_parse_double(t.token[5],&threshold)&&dt>=1e-6&&dt<=.02&&iterations>=1&&iterations<=256&&slop>=0&&slop<=.01&&bias>=0&&bias<=.5&&threshold>=0;
    if(ok){
        LabId method=0,newton=0;double v[6]={0};
        ok=read_tokens(f,&t,"ELECTRICAL",9)&&lab_parse_id(t.token[1],&method)&&method<=2&&lab_parse_id(t.token[2],&newton)&&newton>=2&&newton<=200;
        for(unsigned k=0;k<6&&ok;k++)ok=lab_parse_double(t.token[k+3],&v[k]);
        ok=ok&&v[0]>=1e-12&&v[1]>=v[0]&&v[1]<=1&&v[2]>=1e-9&&v[2]<=.1&&v[3]>0&&v[4]>0&&v[5]>=1e-6&&v[5]<=.02;
    }
    if(ok){
        double interval=0,effective=0,tolerance=0;LabId count=0;
        ok=read_tokens(f,&t,"THERMAL",5)&&lab_parse_double(t.token[1],&interval)&&lab_parse_double(t.token[2],&effective)&&lab_parse_double(t.token[3],&tolerance)&&lab_parse_id(t.token[4],&count)&&interval>=1e-5&&interval<=10&&effective>=0&&effective<=10.02&&tolerance>=1e-13&&tolerance<=1e-5&&count>=1&&count<=20000;
    }
    if(ok){LabId integration=0,substeps=0,mode=0,limit=0,aitken=0;double rotation=0,tolerance=0,relaxation=0;ok=read_tokens(f,&t,"NUMERICS",9)&&lab_parse_id(t.token[1],&integration)&&integration<=1&&lab_parse_id(t.token[2],&substeps)&&substeps<=128&&lab_parse_double(t.token[3],&rotation)&&rotation>=0&&lab_parse_id(t.token[4],&mode)&&mode<=1&&lab_parse_id(t.token[5],&limit)&&limit<=128&&lab_parse_id(t.token[6],&aitken)&&aitken<=1&&lab_parse_double(t.token[7],&tolerance)&&tolerance>=0&&lab_parse_double(t.token[8],&relaxation)&&relaxation>=0&&relaxation<=1;}
    ok=ok&&read_tokens(f,&t,"STATUS",2)&&lab_parse_id(t.token[1],&status)&&status<=LAB_RESULT_FORMAT_UNSUPPORTED;
    ok=ok&&read_tokens(f,&t,"SAMPLES",2)&&lab_parse_id(t.token[1],&samples_id)&&samples_id>0&&samples_id<=1000000;
    ok=ok&&read_tokens(f,&t,"CHANNELS",2)&&lab_parse_id(t.token[1],&channels_id)&&channels_id>0&&channels_id<=40000&&samples_id<=16000000/channels_id;
    if(ok){channels=(size_t)channels_id;samples=(size_t)samples_id;}
    if(ok) {
        e->channels=calloc(channels,sizeof *e->channels);
        e->values=malloc(samples*channels*sizeof *e->values);
        if(!e->channels||!e->values) {
            fclose(f);
            lab_experiment_destroy(e);
            return lab_result(LAB_OOM,0,"loaded result buffer allocation failed");
        }
    }
    for(size_t i=0;i<channels&&ok;i++) {
        LabMeasurementChannel *ch=&e->channels[i];
        LabId kind=0;
        ok=read_tokens(f,&t,"CHANNEL",5)&&lab_parse_id(t.token[1],&ch->source)&&lab_parse_id(t.token[2],&kind)&&(kind<=35||(kind>=400&&kind<=407)||(((kind>=40&&kind<=49)||kind==100||(kind>=110&&kind<=121)||(kind>=130&&kind<=132)||(kind>=140&&kind<=143)||kind==150))||(((kind>=200&&kind<=217)||(kind>=230&&kind<=233)))||(((kind>=300&&kind<=305)||(kind>=310&&kind<=314)||(kind>=320&&kind<=325))))&&strlen(t.token[3])<sizeof ch->name&&lab_parameter_name_valid(t.token[3])&&strlen(t.token[4])<sizeof ch->unit;
        if(ok){ch->kind=(unsigned)kind;strcpy(ch->name,t.token[3]);strcpy(ch->unit,t.token[4]);const char *units[]={"s","J","m","m/s","rad/s","1","rad","N","N*m","N*s","mixed","V","A","W","C","K","J/K","Pa","m3","m3/s","kg/s"};bool found=false;for(unsigned u=0;u<sizeof units/sizeof units[0];u++)found|=!strcmp(ch->unit,units[u]);ok=found;}

    }
    if(ok)ok=e->channels[0].source==0&&e->channels[0].kind==0&&!strcmp(e->channels[0].name,"time")&&!strcmp(e->channels[0].unit,"s");
    if(ok)ok=fgetc(f)==EOF&&!ferror(f);
    fclose(f);
    if(!ok) {
        lab_experiment_destroy(e);
        return lab_result(LAB_MALFORMED,0,"invalid experiment metadata/version");
    }
    snprintf(path,sizeof path,"%s/series.bin",directory);
    fd=open(path,O_RDONLY|O_NOFOLLOW|O_NONBLOCK);
    if(fd<0) {
        lab_experiment_destroy(e);
        return lab_result(LAB_IO,0,"cannot open result series");
    }
    if(fstat(fd,&st)||!S_ISREG(st.st_mode)||st.st_size!=(off_t)(24+samples*channels*8)) {
        close(fd);
        lab_experiment_destroy(e);
        return lab_result(LAB_MALFORMED,0,"result series size mismatch");
    }
    f=fdopen(fd,"rb");
    if(!f) {
        close(fd);
        lab_experiment_destroy(e);
        return lab_result(LAB_IO,0,"series stream failed");
    }
    char magic[8];
    uint64_t nc,ns;
    ok=fread(magic,1,8,f)==8&&!memcmp(magic,"LABTS001",8)&&get64(f,&nc)&&get64(f,&ns)&&nc==channels&&ns==samples;
    for(size_t i=0;i<samples*channels&&ok;i++) {
        uint64_t u=0;
        ok=get64(f,&u);
        memcpy(&e->values[i],&u,8);
        ok=ok&&isfinite(e->values[i]);
    }
    if(fclose(f))ok=false;
    for(size_t i=1;i<samples&&ok;i++)ok=e->values[i*channels]>e->values[(i-1)*channels];
    if(!ok) {
        lab_experiment_destroy(e);
        return lab_result(LAB_MALFORMED,0,"invalid/nonfinite result series");
    }
    e->samples=samples;
    e->channel_count=channels;
    e->capacity=samples;
    e->complete=true;
    e->failure=(LabCode)status;
    *out=e;
    return lab_result(LAB_OK,e->id,"immutable experiment loaded");
}
LabResult lab_experiment_csv(const LabExperiment *e,const char *path) {
    if(!e||!e->complete||!path)return lab_result(LAB_INVALID,0,"CSV requires completed experiment");
    FILE *f=exclusive(path);
    if(!f)return lab_result(LAB_IO,0,"CSV path exists or cannot be created");
    for(size_t c=0;c<e->channel_count;c++)fprintf(f,"%s%s_%" PRIu64 "[%s]",c?",":"",e->channels[c].name,e->channels[c].source,e->channels[c].unit);
    fputc('\n',f);
    for(size_t i=0;i<e->samples;i++) {
        for(size_t c=0;c<e->channel_count;c++)fprintf(f,"%s%.17g",c?",":"",e->values[i*e->channel_count+c]);
        fputc('\n',f);
    }
    return lab_result(finish_file(f)?LAB_OK:LAB_IO,0,"CSV export finished");
}
