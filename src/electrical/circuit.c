#include "device.h"
#include "lab/linear.h"
#include "lab/general_solver.h"
#include "internal.h"
#include <math.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include "lab/platform.h"
#include <float.h>
struct LabCircuit {
    const LabProject *project;LabElectricalSettings settings;
    LabDeviceEquation *devices;LabDeviceHistory *saved;LabDeviceState *states,*middle,*end;
    size_t n,nodes,count;size_t *net_index,*connect_parent;
    double *matrix,*residual,*rhs,*delta,*iterate,*candidate,*x,*full,*half,*trial;
    LabSparse sparse;LabLinearSolver *linear;LabCircuitDiagnostics diagnostics;double suggested_dt;bool restart;
};
static double seconds(void){return lab_monotonic_seconds();}
static void add_jacobian(void *context,size_t r,size_t c,double value){LabCircuit *s=context;if(s->sparse.n)lab_sparse_add(&s->sparse,r,c,value);else s->matrix[r*s->n+c]+=value;}
static void add_residual(void *context,size_t r,double value){LabCircuit *s=context;s->residual[r]+=value;}
static double assemble(LabCircuit *s,const double *x,double t,double h,unsigned method,bool dc){
    double start=seconds();if(s->sparse.n)memset(s->sparse.value,0,s->sparse.nnz*sizeof(double));else memset(s->matrix,0,s->n*s->n*sizeof(double));memset(s->residual,0,s->n*sizeof(double));
    LabDeviceStamp stamp={s,x,add_jacobian,add_residual};
    for(size_t i=0;i<s->count;i++)lab_device_stamp(&s->devices[i],&stamp,t,h,method,dc);
    s->diagnostics.assembly_seconds+=seconds()-start;
    /* RHS is scratch until Newton forms -F. Ideal-open switch rows constrain
       branch current, so their residual has amperes rather than volts. */
    for(size_t i=0;i<s->n;i++)s->rhs[i]=i<s->nodes?s->settings.current_tolerance:s->settings.voltage_tolerance;
    for(size_t i=0;i<s->count;i++){const LabDeviceEquation *d=&s->devices[i];if(d->definition->type==LAB_E_SWITCH&&d->control<.5&&d->definition->parameter[1]==0)s->rhs[d->branch]=s->settings.current_tolerance;}
    double residual=0;for(size_t i=0;i<s->n;i++){
        double tolerance=s->rhs[i];
        /* Componentwise backward-error floor: companion conductances at tiny
           dt can make absolute KCL requests smaller than binary64 assembly
           resolution. Expose the floor instead of chasing roundoff with dt. */
        double row_magnitude=0;if(s->sparse.n){for(size_t k=s->sparse.row[i];k<s->sparse.row[i+1];k++)row_magnitude+=fabs(s->sparse.value[k]*x[s->sparse.col[k]]);}else for(size_t k=0;k<s->n;k++)row_magnitude+=fabs(s->matrix[i*s->n+k]*x[k]);
        if(!isfinite(row_magnitude))return INFINITY;
        double floor=64*DBL_EPSILON*row_magnitude;if(floor>tolerance)s->diagnostics.warnings|=8;tolerance=fmax(tolerance,floor);
        if(!isfinite(s->residual[i]))return INFINITY;
        residual=fmax(residual,fabs(s->residual[i])/tolerance);
    }
    return residual;
}
static size_t root(size_t *parent,size_t i){while(parent[i]!=i){parent[i]=parent[parent[i]];i=parent[i];}return i;}
static LabResult grounded(LabCircuit *s,bool dc){
 for(size_t i=0;i<=s->nodes;i++)s->connect_parent[i]=i;
 for(size_t i=0;i<s->count;i++){const LabDeviceEquation *d=s->devices+i;unsigned type=d->definition->type;if(type==LAB_E_CURRENT||(dc&&type==LAB_E_CAPACITOR)||(type==LAB_E_SWITCH&&d->control<.5&&d->definition->parameter[1]==0))continue;
  unsigned ports=lab_device_terminal_count(type);for(unsigned k=0;k+1<ports;k+=2){size_t a=d->node[k]==SIZE_MAX?s->nodes:d->node[k],b=d->node[k+1]==SIZE_MAX?s->nodes:d->node[k+1];s->connect_parent[root(s->connect_parent,a)]=root(s->connect_parent,b);}}
 size_t ground=root(s->connect_parent,s->nodes);for(size_t i=0;i<s->nodes;i++)if(root(s->connect_parent,i)!=ground)return lab_result(LAB_EVALUATION,i,"floating potential: no conductive path to reference in this analysis");
 return lab_result(LAB_OK,0,"potential reference connected");
}
static LabResult solve(LabCircuit *s,const double *guess,double *out,double time,double dt,unsigned method,bool dc){
    LabResult topology=grounded(s,dc);if(topology.code){s->diagnostics.singular=true;return topology;}
    memcpy(s->iterate,guess,s->n*sizeof(double));
    double residual=assemble(s,s->iterate,time,dt,method,dc);
    for(unsigned iter=0;iter<s->settings.newton_limit;iter++){
        s->diagnostics.newton_iterations++;
        /* Factor even a zero residual to detect a singular zero-RHS circuit. */
        for(size_t k=0;k<s->n;k++)s->rhs[k]=-s->residual[k];
        LabResult r;
        if(s->sparse.n){LabGeneralDiagnostics d;r=lab_sparse_gmres(&s->sparse,s->rhs,s->delta,1e-11,48,2000,&d);s->diagnostics.linear_seconds+=d.seconds;s->diagnostics.linear_iterations=d.iterations;s->diagnostics.linear_residual=d.residual;}else r=lab_linear_solve(s->linear,s->matrix,s->rhs,s->delta);
        if(r.code){s->diagnostics.singular=true;s->diagnostics.problem=r.id;return r;}
        if(s->linear)s->diagnostics.linear_seconds+=lab_linear_diagnostics(s->linear)->seconds;
        if(residual<=1){memcpy(out,s->iterate,s->n*sizeof(double));s->diagnostics.residual=residual;return lab_result(LAB_OK,0,"MNA converged");}
        double alpha=1,best=INFINITY;
        for(unsigned search=0;search<30;search++,alpha*=.5){
            for(size_t k=0;k<s->n;k++)s->candidate[k]=s->iterate[k]+alpha*s->delta[k];
            best=assemble(s,s->candidate,time,dt,method,dc);
            if(best<=1||best<residual*(1-1e-4*alpha))break;
        }
        if(!isfinite(best)||best>=residual)return lab_result(LAB_EVALUATION,0,"Newton line search failed to decrease normalized KCL/KVL residual");
        memcpy(s->iterate,s->candidate,s->n*sizeof(double));residual=best;
    }
    s->diagnostics.residual=residual;
    return lab_result(LAB_EVALUATION,0,"Newton iteration limit exceeded; no unconverged state accepted");
}
void lab_circuit_destroy(LabCircuit *c){
    if(!c)return;
    free(c->devices);free(c->saved);free(c->states);free(c->middle);free(c->end);free(c->net_index);free(c->connect_parent);
    free(c->matrix);free(c->residual);free(c->rhs);free(c->delta);free(c->iterate);free(c->candidate);free(c->x);free(c->full);free(c->half);free(c->trial);lab_linear_destroy(c->linear);lab_sparse_free(&c->sparse);free(c);
}
static int compare_pair(const void *a,const void *b){uint64_t x=*(const uint64_t*)a,y=*(const uint64_t*)b;return x<y?-1:x>y;}
static LabResult sparse_pattern(LabCircuit *c){
 size_t capacity=c->n+c->count*25,count=0;uint64_t *pairs=malloc(capacity*sizeof *pairs);if(!pairs)return lab_result(LAB_OOM,0,"MNA sparse pattern");
 for(size_t i=0;i<c->n;i++)pairs[count++]=((uint64_t)i<<32)|i;
 for(size_t i=0;i<c->count;i++){const LabDeviceEquation *d=c->devices+i;size_t indices[5],n=lab_device_terminal_count(d->definition->type);for(size_t j=0;j<n;j++)indices[j]=d->node[j];if(d->branch!=SIZE_MAX)indices[n++]=d->branch;for(size_t a=0;a<n;a++)for(size_t b=0;b<n;b++)if(indices[a]!=SIZE_MAX&&indices[b]!=SIZE_MAX)pairs[count++]=((uint64_t)indices[a]<<32)|indices[b];}
 qsort(pairs,count,sizeof *pairs,compare_pair);size_t unique=0;for(size_t i=0;i<count;i++)if(!i||pairs[i]!=pairs[i-1])pairs[unique++]=pairs[i];LabSparse *a=&c->sparse;a->n=c->n;a->nnz=unique;a->row=calloc(a->n+1,sizeof *a->row);a->col=malloc(unique*sizeof *a->col);a->value=calloc(unique,sizeof *a->value);if(!a->row||!a->col||!a->value){free(pairs);return lab_result(LAB_OOM,0,"MNA sparse values");}
 size_t cursor=0;for(size_t i=0;i<a->n;i++){a->row[i]=cursor;while(cursor<unique&&(pairs[cursor]>>32)==i){a->col[cursor]=(uint32_t)pairs[cursor];cursor++;}}a->row[a->n]=cursor;free(pairs);return lab_result(LAB_OK,0,"MNA deterministic CSR pattern");
}
LabResult lab_circuit_create_backend(const LabProject *p,unsigned backend,LabCircuit **out){
    if(!out||!p||backend>2)return lab_result(LAB_INVALID,0,"invalid circuit arguments");
    *out=NULL;
    LabResult r=lab_validate(p);if(r.code)return r;
    LabCircuit *c=calloc(1,sizeof *c);if(!c)return lab_result(LAB_OOM,0,"circuit allocation failed");
    c->project=p;c->settings=p->esettings_count?p->esettings[0]:lab_electrical_defaults();c->count=p->devices_count;
#define ALLOC(field,count) do{c->field=calloc((count)!=0?(count):1,sizeof *c->field);if(!c->field){r=lab_result(LAB_OOM,0,"circuit workspace allocation failed");goto fail;}}while(0)
    ALLOC(net_index,p->enets_count);ALLOC(connect_parent,p->enets_count+1);unsigned ground=0;
    for(size_t i=0;i<p->enets_count;i++){if(p->enets[i].ground){c->net_index[i]=SIZE_MAX;ground++;}else c->net_index[i]=c->nodes++;}
    if(c->count&&ground!=1){r=lab_result(LAB_EVALUATION,0,"circuit requires one explicit ground/reference net");goto fail;}
    c->n=c->nodes;for(size_t i=0;i<c->count;i++)if(lab_device_branch(p->devices[i].type))c->n++;
    if(c->n>8192){r=lab_result(LAB_CONFLICT,0,"MNA capacity exceeded: 8192 unknowns");goto fail;}
    ALLOC(devices,c->count);ALLOC(saved,c->count);ALLOC(states,c->count);ALLOC(middle,c->count);ALLOC(end,c->count);
    size_t branch=c->nodes;
    for(size_t i=0;i<c->count;i++){
        LabDeviceEquation *d=&c->devices[i];d->definition=&p->devices[i];d->branch=lab_device_branch(d->definition->type)?branch++:SIZE_MAX;
        for(unsigned k=0;k<lab_device_terminal_count(d->definition->type);k++){
            const LabElectricalTerminal *t=lab_device_terminal(p,d->definition->id,k);
            const LabIndexEntry *net=t?lab_index(p,t->net):NULL;
            if(!net||net->kind!=LAB_ID_ENET){r=lab_result(LAB_EVALUATION,d->definition->id,"unconnected electrical terminal");goto fail;}
            d->node[k]=c->net_index[net->index];
        }
    }
    if(backend==1||(backend==0&&c->n<512)){if(c->n>2048){r=lab_result(LAB_INVALID,0,"dense LU limit 2048");goto fail;}ALLOC(matrix,c->n*c->n);}else{r=sparse_pattern(c);if(r.code)goto fail;}ALLOC(residual,c->n);ALLOC(rhs,c->n);ALLOC(delta,c->n);ALLOC(iterate,c->n);ALLOC(candidate,c->n);ALLOC(x,c->n);ALLOC(full,c->n);ALLOC(half,c->n);ALLOC(trial,c->n);
    if(c->n&&!c->sparse.n){r=lab_linear_create(c->n,&c->linear);if(r.code)goto fail;}
    r=lab_circuit_reset(c);if(r.code)goto fail;*out=c;return lab_result(LAB_OK,0,"electrical circuit ready");
fail:lab_circuit_destroy(c);return r;
#undef ALLOC
}
LabResult lab_circuit_reset(LabCircuit *c){
    if(!c)return lab_result(LAB_INVALID,0,"missing circuit");
    memset(c->x,0,c->n*sizeof(double));memset(c->states,0,c->count*sizeof *c->states);
    c->diagnostics=(LabCircuitDiagnostics){.unknowns=c->n,.devices=c->count,.linear_backend=c->sparse.n?2:1,.min_dt=INFINITY,.memory_bytes=sizeof *c+c->count*(sizeof *c->devices+sizeof *c->saved+3*sizeof *c->states)+c->project->enets_count*sizeof(size_t)+((c->sparse.n?c->sparse.nnz:c->n*c->n)+9*c->n)*sizeof(double)+(c->sparse.n?(c->n+1)*sizeof(size_t)+c->sparse.nnz*sizeof(uint32_t):0)+lab_linear_bytes(c->linear)};
    c->suggested_dt=c->settings.dt_max;c->restart=true;
    for(size_t i=0;i<c->count;i++){
        LabDeviceEquation *d=&c->devices[i];const double *p=d->definition->parameter;
        d->history=(LabDeviceHistory){.soc=d->definition->type==LAB_E_BATTERY?p[3]:0};d->omega=0;d->resistance_factor=1;d->control=d->definition->type==LAB_E_SWITCH?p[2]:d->definition->type==LAB_E_BRIDGE?p[1]:0;
        if(d->definition->type==LAB_E_CAPACITOR)d->history.voltage=p[1];
        if(d->definition->type==LAB_E_INDUCTOR)d->history.current=p[1];
        if(d->definition->type==LAB_E_MOTOR)d->history.current=p[6];
        if(d->branch!=SIZE_MAX)c->x[d->branch]=d->history.current;
        c->states[i]=(LabDeviceState){.id=d->definition->id,.voltage=d->history.voltage,.current=d->history.current,.soc=d->history.soc};
    }
    return lab_result(LAB_OK,0,"electrical initial conditions restored");
}
static void warnings(LabCircuit *c,const LabElectricalDevice *d,const LabDeviceState *v){
    if(d->type==LAB_E_MOTOR&&(fabs(v->current)>d->parameter[4]||fabs(v->voltage)>d->parameter[5]||fabs(d->parameter[2]-d->parameter[3])>1e-12))c->diagnostics.warnings|=1;
    if(d->type==LAB_E_BATTERY&&(v->soc<=0||v->voltage<0))c->diagnostics.warnings|=2;
    if(d->type==LAB_E_DIODE&&v->voltage/(d->parameter[1]*d->parameter[2])>40)c->diagnostics.warnings|=4;
}
LabResult lab_circuit_dc(LabCircuit *c){
    if(!c)return lab_result(LAB_INVALID,0,"missing circuit");
    if(!c->n){c->diagnostics.dc=true;return lab_result(LAB_OK,0,"empty circuit");}
    LabResult r=solve(c,c->x,c->trial,0,1,LAB_E_BE,true);
    if(r.code){c->diagnostics.failed=true;return r;}
    memcpy(c->x,c->trial,c->n*sizeof(double));c->diagnostics.dc=true;c->diagnostics.failed=false;
    for(size_t i=0;i<c->count;i++){
        lab_device_measure(&c->devices[i],c->x,0,1,LAB_E_BE,true,&c->states[i]);
        if(!isfinite(c->states[i].power)||!isfinite(c->states[i].heat)||!isfinite(c->states[i].stored_energy)){c->diagnostics.failed=true;return lab_result(LAB_EVALUATION,c->states[i].id,"nonfinite DC device quantity");}
        warnings(c,c->devices[i].definition,&c->states[i]);
    }
    return lab_result(LAB_OK,0,"DC operating point converged");
}
static void measure(LabCircuit *c,const double *x,double time,double dt,unsigned method,LabDeviceState *out){
    for(size_t i=0;i<c->count;i++)lab_device_measure(&c->devices[i],x,time,dt,method,false,&out[i]);
}
static void history_update(LabCircuit *c,const LabDeviceState *values,double dt){
    for(size_t i=0;i<c->count;i++){
        LabDeviceEquation *d=&c->devices[i];LabDeviceHistory *h=&d->history;
        h->older_voltage=h->voltage;h->older_current=h->current;h->voltage=values[i].voltage;h->current=values[i].current;h->emf=values[i].back_emf;h->previous_dt=dt;h->history++;
        if(d->definition->type==LAB_E_BATTERY&&d->definition->parameter[5]>=2)h->soc=fmax(0,fmin(1,h->soc+dt*values[i].current/d->definition->parameter[2]));
    }
}
LabResult lab_circuit_advance(LabCircuit *c,double target){
    if(!c||!isfinite(target)||target<c->diagnostics.time||c->diagnostics.failed)return lab_result(LAB_CONFLICT,0,"invalid electrical target/failed state; reset required");
    if(c->diagnostics.dc)return lab_result(LAB_CONFLICT,0,"reset declared initial conditions before transient after DC analysis");
    if(!c->n){c->diagnostics.time=target;return lab_result(LAB_OK,0,"empty circuit advanced");}
    unsigned attempts=0;
    while(c->diagnostics.time<target){
        if(target-c->diagnostics.time<=8*DBL_EPSILON*fmax(1,fabs(target))){c->diagnostics.time=target;break;}
        if(++attempts>1000000)return lab_result(LAB_CONFLICT,0,"electrical step budget exceeded");
        double time=c->diagnostics.time,breakpoint=INFINITY;
        for(size_t i=0;i<c->count;i++)breakpoint=fmin(breakpoint,lab_source_breakpoint(c->devices[i].definition,time));
        double stop=fmin(target,breakpoint);
        double h=fmin(c->suggested_dt,stop-time);if(!(h>0)||time+h==time)return lab_result(LAB_EVALUATION,0,"electrical clock resolution exhausted");
        unsigned method=c->diagnostics.accepted&&!c->restart?c->settings.method:LAB_E_BE;
        for(size_t i=0;i<c->count;i++)c->saved[i]=c->devices[i].history;
        double end_time=nextafter(time+h,time),mid_time=time+h/2;
        LabResult r=solve(c,c->x,c->full,end_time,h,method,false);
        if(!r.code)r=solve(c,c->x,c->half,mid_time,h/2,method,false);
        if(!r.code){measure(c,c->half,mid_time,h/2,method,c->middle);history_update(c,c->middle,h/2);r=solve(c,c->half,c->trial,end_time,h/2,method,false);}
        double error=0;
        if(!r.code){
            measure(c,c->trial,end_time,h/2,method,c->end);
            for(size_t i=0;i<c->count;i++)if(!isfinite(c->end[i].power)||!isfinite(c->end[i].heat)||!isfinite(c->end[i].stored_energy)||!isfinite(c->middle[i].power)||!isfinite(c->middle[i].heat)){
                r=lab_result(LAB_EVALUATION,c->end[i].id,"nonfinite device power/energy");error=INFINITY;break;
            }
            for(size_t k=0;k<c->n;k++){
                double absolute=k<c->nodes?c->settings.voltage_tolerance:c->settings.current_tolerance;
                double scale=absolute+c->settings.relative_tolerance*fmax(fabs(c->trial[k]),fabs(c->full[k]));
                error=fmax(error,fabs(c->trial[k]-c->full[k])/scale/(method==LAB_E_BE?1:3));
            }
        }else error=INFINITY;
        c->diagnostics.error_estimate=error;
        if(error>1||!isfinite(error)){
            for(size_t i=0;i<c->count;i++)c->devices[i].history=c->saved[i];
            c->diagnostics.rejected++;
            if(h<=c->settings.dt_min*(1+1e-12)){c->diagnostics.failed=true;return r.code?r:lab_result(LAB_EVALUATION,0,"local electrical error exceeds tolerance at dt_min");}
            c->suggested_dt=fmax(c->settings.dt_min,h*.5);continue;
        }
        history_update(c,c->end,h/2);
        for(size_t i=0;i<c->count;i++){
            LabDeviceState old=c->states[i],v=c->end[i],m=c->middle[i];
            v.current_integral=old.current_integral+h/4*(old.current+2*m.current+v.current);
            v.electrical_energy=old.electrical_energy+h/4*(old.power+2*m.power+v.power);
            v.heat_energy=old.heat_energy+h/4*(old.heat+2*m.heat+v.heat);
            v.conversion_energy=old.conversion_energy+h/4*(old.back_emf*old.current+2*m.back_emf*m.current+v.back_emf*v.current);
            if(!isfinite(v.current_integral)||!isfinite(v.electrical_energy)||!isfinite(v.heat_energy)||!isfinite(v.conversion_energy)){
                c->diagnostics.failed=true;return lab_result(LAB_EVALUATION,v.id,"nonfinite integrated electrical quantity; run stopped");
            }
            v.soc=c->devices[i].history.soc;c->states[i]=v;
            const LabElectricalDevice *d=c->devices[i].definition;
            warnings(c,d,&v);
        }
        memcpy(c->x,c->trial,c->n*sizeof(double));c->diagnostics.time=time+h;c->diagnostics.last_dt=h;c->diagnostics.min_dt=fmin(c->diagnostics.min_dt,h);c->diagnostics.max_dt=fmax(c->diagnostics.max_dt,h);c->diagnostics.accepted++;c->diagnostics.singular=false;c->restart=c->diagnostics.time==breakpoint;
        double factor=error>1e-12?.9*pow(1/error,method==LAB_E_BE?.5:1./3):2;
        c->suggested_dt=fmax(c->settings.dt_min,fmin(c->settings.dt_max,h*fmax(.5,fmin(2,factor))));
    }
    return lab_result(LAB_OK,0,"electrical transient advanced");
}
static size_t device_index(const LabCircuit *c,LabId id){const LabIndexEntry *v=c?lab_index(c->project,id):NULL;return v&&v->kind==LAB_ID_DEVICE?v->index:SIZE_MAX;}
LabResult lab_circuit_set_control(LabCircuit *c,LabId id,double value){size_t i=device_index(c,id);if(i==SIZE_MAX||!isfinite(value)||fabs(value)>1)return lab_result(LAB_INVALID,id,"control must reference a device and lie in [-1,1]");if(c->devices[i].control!=value)c->restart=true;c->devices[i].control=value;return lab_result(LAB_OK,id,"device runtime control updated");}
LabResult lab_circuit_set_speed(LabCircuit *c,LabId id,double omega){size_t i=device_index(c,id);if(i==SIZE_MAX||c->devices[i].definition->type!=LAB_E_MOTOR||!isfinite(omega))return lab_result(LAB_INVALID,id,"invalid motor speed input");if(c->devices[i].omega!=omega)c->restart=true;c->devices[i].omega=omega;return lab_result(LAB_OK,id,"back-EMF speed sampled");}
double lab_circuit_voltage(const LabCircuit *c,LabId id){const LabIndexEntry *v=c?lab_index(c->project,id):NULL;if(!v||v->kind!=LAB_ID_ENET)return NAN;size_t k=c->net_index[v->index];return k==SIZE_MAX?0:c->x[k];}
const LabDeviceState *lab_circuit_device(const LabCircuit *c,LabId id){size_t i=device_index(c,id);return i==SIZE_MAX?NULL:&c->states[i];}
const LabDeviceState *lab_circuit_device_at(const LabCircuit *c,size_t i){return c&&i<c->count?&c->states[i]:NULL;}
const LabCircuitDiagnostics *lab_circuit_diagnostics(const LabCircuit *c){return c?&c->diagnostics:NULL;}

LabResult lab_circuit_set_resistance_factor(LabCircuit *c,LabId id,double factor){
    size_t i=device_index(c,id);
    if(i==SIZE_MAX||!isfinite(factor)||factor<=0||factor>1e6)return lab_result(LAB_EVALUATION,id,"temperature produced invalid resistance factor; reset required");
    LabDeviceEquation *d=c->devices+i;unsigned type=d->definition->type;
    if(type!=LAB_E_RESISTOR&&type!=LAB_E_MOTOR&&type!=LAB_E_BATTERY)return lab_result(LAB_INVALID,id,"device has no supported resistance-temperature model");
    if(d->resistance_factor!=factor){d->resistance_factor=factor;c->restart=true;}
    return lab_result(LAB_OK,id,"runtime resistance factor sampled");
}

LabResult lab_circuit_create(const LabProject *p,LabCircuit **out){return lab_circuit_create_backend(p,0,out);}

LabResult lab_circuit_copy_state(LabCircuit *d,const LabCircuit *s){if(!d||!s||d->project!=s->project||d->n!=s->n)return lab_result(LAB_INVALID,0,"circuit checkpoint definition mismatch");memcpy(d->devices,s->devices,s->count*sizeof *s->devices);memcpy(d->states,s->states,s->count*sizeof *s->states);memcpy(d->x,s->x,s->n*sizeof(double));d->diagnostics=s->diagnostics;d->suggested_dt=s->suggested_dt;d->restart=s->restart;return lab_result(LAB_OK,0,"circuit checkpoint restored");}
