#include "internal.h"
#include "lab/thermal.h"
#include "lab/platform.h"
#include <math.h>
#include <float.h>
#include <stdlib.h>
#include <string.h>
typedef struct {size_t a,b;double g;} Link;
struct LabThermalRuntime {
    const LabProject *p;LabThermalSettings cfg;LabThermalState *state;
    size_t n,groups,*group;Link *links;size_t link_count;
    double *capacity,*initial,*temperature,*fixed,*ambient,*ambient_rhs,*source,*radiation,*radiation_rhs,*candidate;
    double *diag,*rhs,*x,*r,*z,*direction,*product,*input,*flows;
    LabThermalDiagnostics diagnostics;
};
static size_t node_index(const LabThermalRuntime *t,LabId id){const LabIndexEntry *v=lab_index(t->p,id);return v&&v->kind==LAB_ID_TNODE?v->index:SIZE_MAX;}
static size_t root(size_t *parent,size_t a){while(parent[a]!=a){parent[a]=parent[parent[a]];a=parent[a];}return a;}
void lab_thermal_destroy(LabThermalRuntime *t){
    if(!t)return;
    free(t->state);free(t->group);free(t->links);free(t->capacity);free(t->initial);free(t->temperature);free(t->fixed);free(t->ambient);free(t->ambient_rhs);free(t->source);free(t->radiation);free(t->radiation_rhs);free(t->candidate);free(t->diag);free(t->rhs);free(t->x);free(t->r);free(t->z);free(t->direction);free(t->product);free(t->input);free(t->flows);free(t);
}
static void warn(LabThermalRuntime *t,size_t i){
    LabThermalState *s=t->state+i;const LabThermalNode *n=t->p->thermal_nodes+i;
    if(s->temperature>n->maximum_temperature){s->warnings|=LAB_THERMAL_WARNING_LIMIT;if(s->threshold_time<0)s->threshold_time=t->diagnostics.time;}
    LabId material=lab_entity_material(t->p,n->entity);
    for(size_t j=0;j<t->p->thermal_materials_count;j++){
        const LabThermalMaterial *m=t->p->thermal_materials+j;
        if(m->material==material&&(s->temperature<m->minimum_temperature||s->temperature>m->maximum_temperature))s->warnings|=LAB_THERMAL_WARNING_VALIDITY;
    }
    for(size_t j=0;j<t->p->thermal_couplings_count;j++){
        const LabThermalCoupling *c=t->p->thermal_couplings+j;
        if(c->node==s->id&&(s->temperature<c->minimum_temperature||s->temperature>c->maximum_temperature))s->warnings|=LAB_THERMAL_WARNING_VALIDITY;
    }
    t->diagnostics.warnings|=s->warnings;
}
LabResult lab_thermal_reset(LabThermalRuntime *t){
    if(!t)return lab_result(LAB_INVALID,0,"missing thermal runtime");
    size_t memory=t->diagnostics.memory_bytes;t->diagnostics=(LabThermalDiagnostics){.memory_bytes=memory};
    memcpy(t->temperature,t->initial,t->groups*sizeof(double));
    for(size_t i=0;i<t->n;i++){
        LabThermalState old=t->state[i];double temperature=t->initial[t->group[i]];
        t->state[i]=(LabThermalState){.id=old.id,.capacity=old.capacity,.derived=old.derived,.analytic=old.analytic,.temperature=temperature,.peak_temperature=temperature,.threshold_time=-1};
        t->diagnostics.maximum_temperature=fmax(t->diagnostics.maximum_temperature,temperature);warn(t,i);
    }
    memset(t->flows,0,t->p->thermal_connections_count*sizeof(double));
    return lab_result(LAB_OK,0,"thermal initial state restored");
}
LabResult lab_thermal_create(const LabProject *p,LabThermalRuntime **out){
    if(!p||!out)return lab_result(LAB_INVALID,0,"invalid thermal creation arguments");
    *out=NULL;LabResult r=lab_validate(p);if(r.code)return r;
    LabThermalRuntime *t=calloc(1,sizeof *t);if(!t)return lab_result(LAB_OOM,0,"thermal instance allocation failed");
    t->p=p;t->n=p->thermal_nodes_count;t->cfg=p->thermal_settings_count?p->thermal_settings[0]:lab_thermal_defaults();
    LabCadCache *cad=NULL;size_t *parent=NULL,*mapping=NULL;
#define ALLOC(field,count) do{size_t n_=(count)?(count):1;t->field=calloc(n_,sizeof *t->field);if(!t->field){r=lab_result(LAB_OOM,0,"thermal workspace allocation failed");goto fail;}t->diagnostics.memory_bytes+=n_*sizeof *t->field;}while(0)
    ALLOC(state,t->n);ALLOC(group,t->n);ALLOC(links,p->thermal_connections_count);ALLOC(flows,p->thermal_connections_count);
    parent=calloc(t->n?t->n:1,sizeof *parent);mapping=calloc(t->n?t->n:1,sizeof *mapping);
    if(!parent||!mapping){r=lab_result(LAB_OOM,0,"thermal ideal-contact partition allocation failed");goto fail;}
    for(size_t i=0;i<t->n;i++){parent[i]=i;mapping[i]=SIZE_MAX;}
    for(size_t i=0;i<p->thermal_connections_count;i++)if(p->thermal_connections[i].type==LAB_THERMAL_IDEAL){
        const LabThermalConnection *c=p->thermal_connections+i;size_t a=root(parent,node_index(t,c->a)),b=root(parent,node_index(t,c->b));if(a<b)parent[b]=a;else parent[a]=b;
    }
    for(size_t i=0;i<t->n;i++){size_t a=root(parent,i);if(mapping[a]==SIZE_MAX)mapping[a]=t->groups++;t->group[i]=mapping[a];}
    ALLOC(capacity,t->groups);ALLOC(initial,t->groups);ALLOC(temperature,t->groups);ALLOC(fixed,t->groups);ALLOC(ambient,t->groups);ALLOC(ambient_rhs,t->groups);ALLOC(source,t->groups);ALLOC(radiation,t->groups);ALLOC(radiation_rhs,t->groups);ALLOC(candidate,t->groups);
    ALLOC(diag,t->groups);ALLOC(rhs,t->groups);ALLOC(x,t->groups);ALLOC(r,t->groups);ALLOC(z,t->groups);ALLOC(direction,t->groups);ALLOC(product,t->groups);ALLOC(input,t->groups);
    for(size_t i=0;i<t->groups;i++)t->fixed[i]=NAN;
    for(size_t i=0;i<t->n;i++){
        const LabThermalNode *n=p->thermal_nodes+i;
        if(n->policy==LAB_THERMAL_DERIVED&&!cad){cad=lab_cad_cache_create();if(!cad){r=lab_result(LAB_OOM,n->id,"thermal geometry cache allocation failed");goto fail;}r=lab_cad_update(cad,p);if(r.code)goto fail;}
        LabThermalState *s=t->state+i;s->id=n->id;s->derived=n->policy==LAB_THERMAL_DERIVED;
        r=lab_thermal_capacity(p,cad,n,&s->capacity,&s->analytic);if(r.code)goto fail;
        size_t g=t->group[i];t->capacity[g]+=s->capacity;t->initial[g]+=s->capacity*n->initial_temperature;
    }
    for(size_t i=0;i<t->groups;i++)t->initial[i]/=t->capacity[i];
    for(size_t i=0;i<p->thermal_connections_count;i++){
        const LabThermalConnection *c=p->thermal_connections+i;size_t a=t->group[node_index(t,c->a)],b=t->group[node_index(t,c->b)];
        if(a!=b&&c->type==LAB_THERMAL_CONDUCTANCE)t->links[t->link_count++]=(Link){a,b,c->conductance};
    }
    for(size_t i=0;i<p->thermal_boundaries_count;i++){
        const LabThermalBoundary *b=p->thermal_boundaries+i;size_t g=t->group[node_index(t,b->node)];
        if(b->type==LAB_THERMAL_FIXED){
            if(isfinite(t->fixed[g])&&t->fixed[g]!=b->temperature){r=lab_result(LAB_CONFLICT,b->id,"conflicting fixed temperatures across ideal contact");goto fail;}
            t->fixed[g]=b->temperature;t->initial[g]=b->temperature;
        }else if(b->type==LAB_THERMAL_HEAT)t->source[g]+=b->power;
        else if(b->type==LAB_THERMAL_RADIATION){double factor=5.670374419e-8*b->coefficient*b->area;t->radiation[g]+=factor;t->radiation_rhs[g]+=factor*pow(b->temperature,4);}
        else{double g_=b->coefficient*b->area;t->ambient[g]+=g_;t->ambient_rhs[g]+=g_*b->temperature;}
    }
    t->diagnostics.memory_bytes+=sizeof *t;
    free(parent);free(mapping);lab_cad_cache_destroy(cad);r=lab_thermal_reset(t);if(r.code){lab_thermal_destroy(t);return r;}*out=t;return lab_result(LAB_OK,0,"thermal network ready");
fail:free(parent);free(mapping);lab_cad_cache_destroy(cad);lab_thermal_destroy(t);return r;
#undef ALLOC
}
/* Symmetric elimination of fixed-temperature rows preserves positive definiteness.
   Matrix-free Laplacian with Jacobi-preconditioned conjugate gradients. */
static void multiply(const LabThermalRuntime *t,const double *x,double *y){
    for(size_t i=0;i<t->groups;i++)y[i]=t->diag[i]*x[i];
    for(size_t k=0;k<t->link_count;k++){Link e=t->links[k];if(!isfinite(t->fixed[e.a])&&!isfinite(t->fixed[e.b])){y[e.a]-=e.g*x[e.b];y[e.b]-=e.g*x[e.a];}}
}
static double dot(const double *a,const double *b,size_t n){double sum=0;for(size_t i=0;i<n;i++)sum+=a[i]*b[i];return sum;}
static LabResult linear_increment(LabThermalRuntime *t,unsigned *iterations){
    size_t n=t->groups;
    multiply(t,t->x,t->product);
    double scale=1,residual=0;
    for(size_t i=0;i<n;i++){t->r[i]=t->rhs[i]-t->product[i];t->z[i]=t->r[i]/t->diag[i];t->direction[i]=t->z[i];scale=fmax(scale,fabs(t->rhs[i]));residual=fmax(residual,fabs(t->r[i]));}
    double rz=dot(t->r,t->z,n);unsigned iteration=0;
    for(;residual>t->cfg.tolerance*scale&&iteration<t->cfg.iterations;iteration++){
        multiply(t,t->direction,t->product);double den=dot(t->direction,t->product,n);
        if(!isfinite(den)||den<=0||!isfinite(rz))return lab_result(LAB_EVALUATION,0,"thermal PCG lost positive definiteness");
        double alpha=rz/den;residual=0;
        for(size_t i=0;i<n;i++){t->x[i]+=alpha*t->direction[i];t->r[i]-=alpha*t->product[i];t->z[i]=t->r[i]/t->diag[i];residual=fmax(residual,fabs(t->r[i]));}
        double next=dot(t->r,t->z,n),beta=next/rz;rz=next;
        for(size_t i=0;i<n;i++)t->direction[i]=t->z[i]+beta*t->direction[i];
    }
    multiply(t,t->x,t->product);residual=0;
    for(size_t i=0;i<n;i++)residual=fmax(residual,fabs(t->rhs[i]-t->product[i]));
    if(residual>t->cfg.tolerance*scale*4)return lab_result(LAB_EVALUATION,0,"thermal PCG did not converge; state unchanged");
    *iterations+=iteration;return lab_result(LAB_OK,0,"thermal increment solved");
}
static LabResult solve(LabThermalRuntime *t,double dt,const double *energy,size_t count,bool steady){
    if(!t||!isfinite(dt)||dt<=0||dt>1e6||(energy?count!=t->n:count!=0))return lab_result(LAB_INVALID,0,"invalid thermal step/input count");
    double started=lab_monotonic_seconds();size_t n=t->groups;
    memset(t->input,0,n*sizeof(double));
    for(size_t i=0;i<count;i++){if(!isfinite(energy[i]))return lab_result(LAB_INVALID,t->state[i].id,"nonfinite thermal input");t->input[t->group[i]]+=energy[i]/dt;}
    /* Every steady connected component must have a sink; no zero-RHS singular acceptance. */
    if(steady){
        for(size_t i=0;i<n;i++)t->z[i]=(isfinite(t->fixed[i])||t->ambient[i]>0||t->radiation[i]>0)?1:0;
        for(size_t pass=0;pass<n;pass++){bool changed=false;for(size_t k=0;k<t->link_count;k++){Link e=t->links[k];if(t->z[e.a]!=t->z[e.b]){t->z[e.a]=t->z[e.b]=1;changed=true;}}if(!changed)break;}
        for(size_t i=0;i<n;i++)if(!t->z[i])return lab_result(LAB_EVALUATION,0,"steady thermal component has no fixed temperature or ambient sink");
    }
    memcpy(t->candidate,t->temperature,n*sizeof(double));
    unsigned iteration=0;double residual=INFINITY,scale=1;bool converged=false,radiative=false;
    for(size_t i=0;i<n;i++)radiative|=t->radiation[i]>0;
    double roundoff=0;unsigned newton_count=0,search_count=0;
    for(unsigned newton=0;newton<60;newton++){
        newton_count=newton+1;roundoff=0;
        for(size_t i=0;i<n;i++){
            double c=steady?0:t->capacity[i]/dt,temperature=t->candidate[i];
            t->diag[i]=c+t->ambient[i]+4*t->radiation[i]*temperature*temperature*temperature;
            t->rhs[i]=t->source[i]+t->input[i]+t->ambient_rhs[i]-t->ambient[i]*temperature
                +t->radiation_rhs[i]-t->radiation[i]*pow(temperature,4)-c*(temperature-t->temperature[i]);
            t->x[i]=0;
        }
        for(size_t k=0;k<t->link_count;k++){
            Link e=t->links[k];t->diag[e.a]+=e.g;t->diag[e.b]+=e.g;
            double flow=e.g*(t->candidate[e.b]-t->candidate[e.a]);t->rhs[e.a]+=flow;t->rhs[e.b]-=flow;
        }
        residual=0;
        for(size_t i=0;i<n;i++){
            if(isfinite(t->fixed[i])){t->diag[i]=1;t->rhs[i]=0;}
            if(!isfinite(t->diag[i])||t->diag[i]<=0||!isfinite(t->rhs[i]))return lab_result(LAB_EVALUATION,0,"invalid thermal system coefficients");
            if(newton==0)scale=fmax(scale,fabs(t->rhs[i]));
            /* Subtracting Kelvin states has an absolute assembly-roundoff floor.
               Report it separately; do not chase corrections below one ulp. */
            roundoff=fmax(roundoff,8*DBL_EPSILON*(fabs(t->diag[i]*t->candidate[i])+fabs(t->source[i])+fabs(t->input[i])+fabs(t->radiation_rhs[i])));
            residual=fmax(residual,fabs(t->rhs[i]));
        }
        if(residual<=4*t->cfg.tolerance*scale+roundoff){converged=true;break;}
        LabResult status=linear_increment(t,&iteration);if(status.code)return status;
        double factor=1;bool accepted=false;
        for(unsigned search=0;search<30;search++){
            bool valid=true;
            for(size_t i=0;i<n;i++){t->product[i]=t->candidate[i]+factor*t->x[i];if(!isfinite(t->product[i])||t->product[i]<.001||t->product[i]>1e6)valid=false;}
            if(valid){
                for(size_t i=0;i<n;i++){double c=steady?0:t->capacity[i]/dt,temperature=t->product[i];t->r[i]=t->source[i]+t->input[i]+t->ambient_rhs[i]-t->ambient[i]*temperature+t->radiation_rhs[i]-t->radiation[i]*pow(temperature,4)-c*(temperature-t->temperature[i]);}
                for(size_t k=0;k<t->link_count;k++){Link e=t->links[k];double flow=e.g*(t->product[e.b]-t->product[e.a]);t->r[e.a]+=flow;t->r[e.b]-=flow;}
                double next=0;for(size_t i=0;i<n;i++)if(!isfinite(t->fixed[i]))next=fmax(next,fabs(t->r[i]));
                if(next<residual*(1-1e-4*factor)||next<=4*t->cfg.tolerance*scale+roundoff){accepted=true;break;}
            }
            factor*=.5;search_count++;
        }
        if(!accepted)return lab_result(radiative?LAB_NONLINEAR_NONCONVERGENCE:LAB_EVALUATION,0,"thermal positive-temperature line search failed; state unchanged");
        memcpy(t->candidate,t->product,n*sizeof(double));
    }
    if(!converged)return lab_result(radiative?LAB_NONLINEAR_NONCONVERGENCE:LAB_EVALUATION,0,"thermal positive-temperature equilibrium did not converge; state unchanged");
    memcpy(t->x,t->candidate,n*sizeof(double));
    t->diagnostics.steady=steady;
    if(!steady){t->diagnostics.time+=dt;t->diagnostics.steps++;}
    t->diagnostics.residual=residual;t->diagnostics.roundoff_residual=roundoff;t->diagnostics.nonlinear_iterations=newton_count;t->diagnostics.line_searches=search_count;t->diagnostics.iterations=iteration;t->diagnostics.maximum_temperature=0;
    /* In ideal groups, generated/environment/net conductive power is attributed
       by heat-capacity fraction; finite connection flows remain directly queryable. */
    memset(t->r,0,n*sizeof(double));
    for(size_t k=0;k<t->link_count;k++){Link e=t->links[k];double q=e.g*(t->x[e.b]-t->x[e.a]);t->r[e.a]+=q;t->r[e.b]-=q;}
    for(size_t i=0;i<n;i++){
        double generated=t->source[i]+t->input[i],environment=t->ambient[i]*t->x[i]-t->ambient_rhs[i]+t->radiation[i]*pow(t->x[i],4)-t->radiation_rhs[i];
        if(isfinite(t->fixed[i]))environment=generated+t->r[i];
        t->z[i]=environment;
        if(!steady){t->diagnostics.source_energy+=generated*dt;t->diagnostics.environment_energy+=environment*dt;}
    }
    t->diagnostics.stored_energy=0;
    for(size_t i=0;i<t->n;i++){
        LabThermalState *s=t->state+i;size_t g=t->group[i];double fraction=s->capacity/t->capacity[g];
        s->temperature=t->x[g];s->generated=(t->source[g]+t->input[g])*fraction;s->conducted=t->r[g]*fraction;s->environment=t->z[g]*fraction;
        s->stored_energy=s->capacity*(s->temperature-t->initial[g]);s->peak_temperature=fmax(s->peak_temperature,s->temperature);
        t->diagnostics.stored_energy+=s->stored_energy;t->diagnostics.maximum_temperature=fmax(t->diagnostics.maximum_temperature,s->temperature);warn(t,i);
        double rate=t->diag[g]-(steady?0:t->capacity[g]/dt);
        if(!steady&&!isfinite(t->fixed[g])&&dt*rate/t->capacity[g]>.25){s->warnings|=LAB_THERMAL_WARNING_TIMESTEP;t->diagnostics.warnings|=LAB_THERMAL_WARNING_TIMESTEP;}
    }
    for(size_t i=0;i<t->p->thermal_connections_count;i++){
        const LabThermalConnection *c=t->p->thermal_connections+i;
        t->flows[i]=c->type==LAB_THERMAL_CONDUCTANCE?c->conductance*(t->x[t->group[node_index(t,c->a)]]-t->x[t->group[node_index(t,c->b)]]):0;
    }
    t->diagnostics.energy_residual=t->diagnostics.stored_energy-t->diagnostics.source_energy+t->diagnostics.environment_energy;
    memcpy(t->temperature,t->x,n*sizeof(double));t->diagnostics.seconds+=lab_monotonic_seconds()-started;
    return lab_result(LAB_OK,0,steady?"steady thermal equilibrium solved (time unchanged)":"thermal backward Euler step converged");
}
LabResult lab_thermal_step(LabThermalRuntime *t,double dt,const double *energy,size_t count){if(t&&t->diagnostics.steady)return lab_result(LAB_CONFLICT,0,"reset thermal runtime after steady-state analysis before transient stepping");return solve(t,dt,energy,count,false);}
LabResult lab_thermal_steady(LabThermalRuntime *t,const double *power,size_t count){return solve(t,1,power,count,true);}
const LabThermalState *lab_thermal_state(const LabThermalRuntime *t,LabId id){if(!t)return NULL;size_t i=node_index(t,id);return i==SIZE_MAX?NULL:t->state+i;}
const LabThermalState *lab_thermal_state_at(const LabThermalRuntime *t,size_t i){return t&&i<t->n?t->state+i:NULL;}
const LabThermalDiagnostics *lab_thermal_diagnostics(const LabThermalRuntime *t){return t?&t->diagnostics:NULL;}
double lab_thermal_connection_flow(const LabThermalRuntime *t,LabId id){if(!t)return NAN;const LabIndexEntry *v=lab_index(t->p,id);return v&&v->kind==LAB_ID_TCONNECTION&&t->p->thermal_connections[v->index].type!=LAB_THERMAL_IDEAL?t->flows[v->index]:NAN;}

LabResult lab_thermal_copy_state(LabThermalRuntime *d,const LabThermalRuntime *s){if(!d||!s||d->p!=s->p||d->n!=s->n)return lab_result(LAB_INVALID,0,"thermal checkpoint definition mismatch");memcpy(d->state,s->state,s->n*sizeof *s->state);memcpy(d->temperature,s->temperature,s->groups*sizeof(double));memcpy(d->flows,s->flows,s->p->thermal_connections_count*sizeof(double));d->diagnostics=s->diagnostics;return lab_result(LAB_OK,0,"thermal checkpoint restored");}
LabResult lab_thermal_exchange_view(LabThermalRuntime *t,const double *values,size_t count){if(!t||!values||count!=t->n)return lab_result(LAB_INVALID,0,"thermal exchange view count");for(size_t i=0;i<count;i++)if(!isfinite(values[i])||values[i]<=0)return lab_result(LAB_INVALID,0,"invalid exchange temperature");for(size_t i=0;i<count;i++)t->state[i].temperature=values[i];return lab_result(LAB_OK,0,"trial exchange view only; restore before solving");}

LabResult lab_thermal_clone(const LabThermalRuntime *source,LabThermalRuntime **out){if(!source||!out)return lab_result(LAB_INVALID,0,"thermal clone arguments");*out=NULL;LabThermalRuntime *copy=NULL;LabResult r=lab_thermal_create(source->p,&copy);if(!r.code)r=lab_thermal_copy_state(copy,source);if(r.code)lab_thermal_destroy(copy);else *out=copy;return r;}

uint64_t lab_thermal_definition_hash(const LabThermalRuntime *t){return t?lab_definition_hash(t->p):0;}
