/* Conservative Cartesian ideal-gas Euler, Rusanov flux, primitive minmod
   reconstruction and SSP-RK2. Separate from incompressible MAC physics. */
#include "cfd_internal.h"
#include "lab/platform.h"
#include <float.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>
static unsigned dims(const LabCfd *c){return c->s.nz?3:2;}
static unsigned extent(const LabCfd *c,unsigned a){return a==0?c->s.nx:a==1?c->s.ny:c->s.nz;}
static double spacing(const LabCfd *c,unsigned a){return a==0?c->grid.dx:a==1?c->grid.dy:c->grid.dz;}
static void coords(const LabCfd *c,size_t r,int p[3]){p[0]=(int)(r%c->s.nx);r/=c->s.nx;p[1]=(int)(r%c->s.ny);p[2]=(int)(r/c->s.ny);}
static int neighbor(const LabCfd *c,size_t r,unsigned axis,int sign){
    int p[3];coords(c,r,p);p[axis]+=sign;int n=(int)extent(c,axis);
    if(c->periodic[axis])p[axis]=(p[axis]%n+n)%n;
    else if(p[axis]<0||p[axis]>=n)return -1;
    return (p[2]*(int)c->s.ny+p[1])*(int)c->s.nx+p[0];
}
static double volume(const LabCfd *c){return c->grid.dx*c->grid.dy*(c->s.nz?c->grid.dz:c->s.depth);}
static bool primitive(const LabCfd *c,const double u[5],double q[5]){
    for(unsigned a=0;a<5;a++)if(!isfinite(u[a]))return false;
    if(u[0]<=0)return false;
    q[0]=u[0];double kinetic=0;
    for(unsigned a=1;a<4;a++){q[a]=u[a]/u[0];kinetic+=.5*u[a]*q[a];}
    q[4]=(c->s.gas_gamma-1)*(u[4]-kinetic);
    return isfinite(q[4])&&q[4]>0;
}
static void conserved(const LabCfd *c,const double q[5],double u[5]){
    u[0]=q[0];u[4]=q[4]/(c->s.gas_gamma-1);
    for(unsigned a=1;a<4;a++){u[a]=q[0]*q[a];u[4]+=.5*u[a]*q[a];}
}
static double minmod(double a,double b){return a*b<=0?0:copysign(fmin(fabs(a),fabs(b)),a);}
static LabResult boundary(const LabCfd *c,const double q[5],unsigned face,double ghost[5]){
    const LabFluidBC *b=&c->bc[face];unsigned axis=face/2;double sign=face%2?1:-1;
    memcpy(ghost,q,5*sizeof(double));
    if(b->type==3){ghost[axis+1]=-q[axis+1];return lab_result(LAB_OK,0,"slip reflection");}
    double gamma=c->s.gas_gamma,sound=sqrt(gamma*q[4]/q[0]),un=sign*q[axis+1];
    double invariant=un+2*sound/(gamma-1);
    if(b->type==2){
        ghost[4]=b->pressure;ghost[0]=q[0]*pow(b->pressure/q[4],1/gamma);
        double a=sqrt(gamma*ghost[4]/ghost[0]);
        double normal=invariant-2*a/(gamma-1);
        if(normal<0||normal>=a)return lab_result(LAB_COMPRESSIBLE_BOUNDARY_INVALID,b->id,"pressure outlet requires subsonic outward flow");
        ghost[axis+1]=sign*normal;
    }else if(b->type==1){
        /* Total p,T and flow direction, outgoing acoustic invariant from the
           interior. Magnitude of the direction vector is not an inlet speed. */
        double direction[3]={b->u,b->v,b->w};double norm=hypot(hypot(direction[0],direction[1]),direction[2]);
        if(norm<=0||sign*direction[axis]>=0)return lab_result(LAB_COMPRESSIBLE_BOUNDARY_INVALID,b->id,"inlet direction must point into domain");
        double cosine=-sign*direction[axis]/norm,a02=gamma*c->s.gas_constant*b->temperature;
        double lo=0,hi=sqrt(a02/(1+.5*(gamma-1)))*(1-1e-10);
        double left=2*sqrt(a02)/(gamma-1),right=-cosine*hi+2*sqrt(a02-.5*(gamma-1)*hi*hi)/(gamma-1);
        if(invariant>left*(1+1e-12)||invariant<right)return lab_result(LAB_COMPRESSIBLE_BOUNDARY_INVALID,b->id,"total-condition inlet incompatible with subsonic characteristic");
        for(unsigned iteration=0;iteration<50;iteration++){
            double speed=.5*(lo+hi),value=-cosine*speed+2*sqrt(a02-.5*(gamma-1)*speed*speed)/(gamma-1);
            if(value>invariant)lo=speed;else hi=speed;
        }
        double speed=.5*(lo+hi),temperature=b->temperature-.5*speed*speed*(gamma-1)/(gamma*c->s.gas_constant);
        ghost[4]=b->pressure*pow(temperature/b->temperature,gamma/(gamma-1));ghost[0]=ghost[4]/(c->s.gas_constant*temperature);
        for(unsigned a=0;a<3;a++)ghost[a+1]=speed*direction[a]/norm;
    }else return lab_result(LAB_COMPRESSIBLE_BOUNDARY_INVALID,b->id,"Euler supports slip, periodic, total-condition inlet and pressure outlet only");
    return lab_result(LAB_OK,0,"subsonic characteristic boundary");
}
static LabResult adjacent_primitive(const LabCfd *c,const double *u,size_t r,unsigned a,int sign,double q[5]){
    int nb=neighbor(c,r,a,sign);double center[5];
    if(nb>=0&&!c->grid.solid[nb])return lab_result(primitive(c,u+5*(size_t)nb,q)?LAB_OK:LAB_COMPRESSIBLE_INVALID_STATE,c->s.id,"neighbor gas state");
    if(!primitive(c,u+5*r,center))return lab_result(LAB_COMPRESSIBLE_INVALID_STATE,c->s.id,"gas state");
    if(nb>=0){memcpy(q,center,sizeof center);q[a+1]=-q[a+1];return lab_result(LAB_OK,0,"static obstacle slip");}
    return boundary(c,center,2*a+(sign>0),q);
}
static LabResult reconstruction(const LabCfd *c,const double *u,size_t r,unsigned a,int side,double q[5]){
    if(!primitive(c,u+5*r,q))return lab_result(LAB_COMPRESSIBLE_INVALID_STATE,c->s.id,"invalid conserved state");
    if(!c->s.advection)return lab_result(LAB_OK,0,"first-order reconstruction");
    double l[5],h[5];LabResult status=adjacent_primitive(c,u,r,a,-1,l);if(status.code)return status;
    status=adjacent_primitive(c,u,r,a,1,h);if(status.code)return status;
    for(unsigned k=0;k<5;k++)q[k]+=.5*side*minmod(q[k]-l[k],h[k]-q[k]);
    if(q[0]<=0||q[4]<=0)return lab_result(LAB_COMPRESSIBLE_INVALID_STATE,c->s.id,"nonpositive reconstructed gas state");
    return lab_result(LAB_OK,0,"limited primitive reconstruction");
}
static void flux(const LabCfd *c,const double l[5],const double r[5],unsigned a,double f[5]){
    double ul[5],ur[5];conserved(c,l,ul);conserved(c,r,ur);
    double speed=fmax(fabs(l[a+1])+sqrt(c->s.gas_gamma*l[4]/l[0]),fabs(r[a+1])+sqrt(c->s.gas_gamma*r[4]/r[0]));
    for(unsigned k=0;k<5;k++){
        double fl=ul[k]*l[a+1],fr=ur[k]*r[a+1];
        if(k==a+1){fl+=l[4];fr+=r[4];}
        if(k==4){fl+=l[4]*l[a+1];fr+=r[4]*r[a+1];}
        f[k]=.5*(fl+fr-speed*(ur[k]-ul[k]));
    }
}
/* One evaluation per interior face gives equal/opposite updates, including the
   periodic seam. Boundary sums use the same numerical flux, not sampled rho*u. */
static LabResult rhs(LabCfd *c,const double *u,double *du,double external[5]){
    memset(du,0,5*c->cells*sizeof(double));memset(external,0,5*sizeof(double));
    double vol=volume(c);
    for(size_t r=0;r<c->cells;r++){
        if(c->grid.solid[r])continue;
        for(unsigned a=0;a<dims(c);a++)for(unsigned side=0;side<2;side++){
            int sign=side?1:-1,nb=neighbor(c,r,a,sign);
            if(!side&&nb>=0&&!c->grid.solid[nb])continue;
            double center[5],other[5],f[5];LabResult status=reconstruction(c,u,r,a,sign,center);if(status.code)return status;
            bool interior=nb>=0&&!c->grid.solid[nb];
            if(interior)status=reconstruction(c,u,(size_t)nb,a,-sign,other);
            else if(nb>=0){memcpy(other,center,sizeof other);other[a+1]=-center[a+1];}
            else status=boundary(c,center,2*a+side,other);
            if(status.code)return status;
            flux(c,side?center:other,side?other:center,a,f);
            double h=spacing(c,a);
            for(unsigned k=0;k<5;k++){
                double rate=sign*f[k]/h;du[5*r+k]-=rate;
                if(interior)du[5*(size_t)nb+k]+=rate;
                else external[k]-=rate*vol;
            }
        }
    }
    return lab_result(LAB_OK,c->s.id,"conservative Rusanov flux divergence");
}
static LabResult state_check(const LabCfd *c,const double *u,double *rate,double *mach_min,double *mach_max){
    *rate=0;*mach_min=DBL_MAX;*mach_max=0;
    for(size_t r=0;r<c->cells;r++){
        if(c->grid.solid[r])continue;
        double q[5];
        if(!primitive(c,u+5*r,q))return lab_result(LAB_COMPRESSIBLE_INVALID_STATE,c->s.id,"nonpositive/nonfinite density or internal energy");
        double sound=sqrt(c->s.gas_gamma*q[4]/q[0]),speed=hypot(hypot(q[1],q[2]),q[3]),local=0;
        if(!isfinite(sound)||!isfinite(speed)||q[4]/(q[0]*c->s.gas_constant)<=0)return lab_result(LAB_COMPRESSIBLE_INVALID_STATE,c->s.id,"nonfinite temperature/wave speed");
        double mach=speed/sound;*mach_min=fmin(*mach_min,mach);*mach_max=fmax(*mach_max,mach);
        if(mach>=1)return lab_result(LAB_COMPRESSIBLE_OUTSIDE_VALIDATED_REGIME,c->s.id,"only subsonic Euler states supported");
        for(unsigned a=0;a<dims(c);a++)local+=(fabs(q[a+1])+sound)/spacing(c,a);
        *rate=fmax(*rate,local);
    }
    if(*mach_min==DBL_MAX)return lab_result(LAB_CFD_GRID_FAILED,c->s.id,"gas domain contains no fluid cells");
    return lab_result(LAB_OK,c->s.id,"physical subsonic ideal-gas state");
}
void lab_compressible_destroy(LabCompressible *g){if(g){free(g->state);free(g->trial);free(g->rhs);free(g);}}
LabResult lab_compressible_create(const LabProject *p,LabId study,LabCfd **out){
    const LabFluidStudy *s=lab_fluid_study(p,study);LabCfd *c=calloc(1,sizeof *c);
    LabResult status=lab_result(LAB_OOM,study,"compressible runtime");if(!c)return status;
    c->s=*s;c->m=*lab_fluid_medium(p,s->medium);
    if(!lab_project_clone(&c->definition,p))goto fail;
    c->definition_hash=lab_cfd_definition_hash(p);if(!c->definition_hash)goto fail;
    for(unsigned f=0;f<6;f++)c->bc[f]=(LabFluidBC){.face=f,.type=3,.temperature=s->temperature};
    for(size_t i=0;i<p->fluid_bcs_count;i++)if(p->fluid_bcs[i].study==study)c->bc[p->fluid_bcs[i].face]=p->fluid_bcs[i];
    for(unsigned a=0;a<dims(c);a++){
        c->periodic[a]=c->bc[2*a].type==4;
        if(c->periodic[a]!=(c->bc[2*a+1].type==4)){status=lab_result(LAB_COMPRESSIBLE_BOUNDARY_INVALID,study,"periodic gas faces require pairs");goto fail;}
    }
    for(unsigned f=0;f<2*dims(c);f++){
        const LabFluidBC *b=&c->bc[f];
        if(!b->type||b->thermal||((b->type==1||b->type==2)&&b->pressure<=0)){
            status=lab_result(LAB_COMPRESSIBLE_BOUNDARY_INVALID,study,"inviscid gas: slip/periodic or positive absolute inlet/outlet pressure; no thermal wall BC");goto fail;
        }
    }
    if(s->ax||s->ay||s->az){status=lab_result(LAB_INVALID,study,"Euler body forces not implemented");goto fail;}
    c->cells=(size_t)s->nx*s->ny*(s->nz?s->nz:1);c->pitch=s->nx+2;c->size=c->pitch*(s->ny+2)*(s->nz?s->nz+2:1);
    c->grid=(LabCfdGrid){.nx=s->nx,.ny=s->ny,.nz=s->nz,.x=s->x,.y=s->y,.z=s->z,.dx=s->width/s->nx,.dy=s->height/s->ny,.dz=s->nz?s->depth/s->nz:0,.depth=s->depth};
    c->grid.solid=calloc(c->cells,1);c->gas=calloc(1,sizeof *c->gas);if(!c->grid.solid||!c->gas)goto fail;
    c->gas->state=calloc(c->cells,5*sizeof(double));c->gas->trial=calloc(c->cells,5*sizeof(double));c->gas->rhs=calloc(c->cells,5*sizeof(double));
    if(!c->gas->state||!c->gas->trial||!c->gas->rhs)goto fail;
    {size_t total=c->cells;unsigned char *solid=c->grid.solid;c->cells=(size_t)s->nx*s->ny;
     for(unsigned k=0;k<(s->nz?s->nz:1);k++){c->grid.solid=solid+k*c->cells;c->s.z=s->z+(s->nz?(k+.5)*c->grid.dz:0);status=lab_cfd_classify(c);if(status.code)break;}
     c->s.z=s->z;c->grid.solid=solid;c->cells=total;if(status.code)goto fail;}
    for(size_t i=0;i<c->cells;i++)if(c->grid.solid[i]){int pos[3];coords(c,i,pos);for(unsigned a=0;a<dims(c);a++)for(unsigned side=0;side<2;side++)if(pos[a]==(side?(int)extent(c,a)-1:0)&&c->bc[2*a+side].type!=3){status=lab_result(LAB_COMPRESSIBLE_BOUNDARY_INVALID,study,"gas obstacle intersects open/periodic boundary");goto fail;}}
    c->grid.hash=c->definition_hash;
    double q[5]={s->reference_pressure/(s->gas_constant*s->temperature),s->u,s->v,s->w,s->reference_pressure};
    for(size_t i=0;i<c->cells;i++){conserved(c,q,c->gas->state+5*i);if(!c->grid.solid[i])for(unsigned k=0;k<5;k++)c->gas->initial[k]+=c->gas->state[5*i+k]*volume(c);}
    double rate;status=state_check(c,c->gas->state,&rate,&c->gas->mach_min,&c->gas->mach_max);if(status.code)goto fail;
    c->d.maximum_temperature=s->temperature;c->d.maximum_velocity=hypot(hypot(s->u,s->v),s->w);
    c->d.memory_bytes=sizeof *c+sizeof *c->gas+lab_project_bytes(p)+c->cells*(1+15*sizeof(double));
    *out=c;return lab_result(LAB_OK,study,"conservative ideal-gas Euler runtime");
fail:lab_cfd_destroy(c);return status;
}
double lab_compressible_rate(const LabCfd *c){double rate,lo,hi;return state_check(c,c->gas->state,&rate,&lo,&hi).code?NAN:rate;}
LabResult lab_compressible_step(LabCfd *c,double dt){
    if(c->sealed)return lab_result(LAB_CONFLICT,c->s.id,"sealed gas result");
    if(!isfinite(dt)||dt<=0||dt>c->s.dt*(1+1e-12))return lab_result(LAB_INVALID,c->s.id,"invalid gas timestep");
    LabCompressible *g=c->gas;double rate,lo,hi;LabResult status=state_check(c,g->state,&rate,&lo,&hi);if(status.code)return status;
    if(dt*rate>c->s.compressible_cfl*(1+1e-12))return lab_result(LAB_COMPRESSIBLE_CFL_EXCEEDED,c->s.id,"wave-speed CFL exceeded");
    double start=lab_monotonic_seconds(),b0[5],b1[5];status=rhs(c,g->state,g->rhs,b0);if(status.code)return status;
    for(size_t i=0;i<5*c->cells;i++)g->trial[i]=g->state[i]+dt*g->rhs[i];
    double stage_rate;status=state_check(c,g->trial,&stage_rate,&lo,&hi);if(status.code)return status;
    if(dt*stage_rate>c->s.compressible_cfl*(1+1e-10))return lab_result(LAB_COMPRESSIBLE_CFL_EXCEEDED,c->s.id,"stage acoustic speed requires smaller step");
    status=rhs(c,g->trial,g->rhs,b1);if(status.code)return status;
    double change=0;for(size_t i=0;i<5*c->cells;i++){g->trial[i]=.5*(g->state[i]+g->trial[i]+dt*g->rhs[i]);change=fmax(change,fabs(g->trial[i]-g->state[i])/fmax(1,fabs(g->state[i])));}
    status=state_check(c,g->trial,&stage_rate,&lo,&hi);if(status.code)return status;
    double total[5]={0};c->d.maximum_velocity=0;c->d.maximum_temperature=0;
    for(size_t r=0;r<c->cells;r++)if(!c->grid.solid[r]){
        double q[5];primitive(c,g->trial+5*r,q);
        c->d.maximum_velocity=fmax(c->d.maximum_velocity,hypot(hypot(q[1],q[2]),q[3]));c->d.maximum_temperature=fmax(c->d.maximum_temperature,q[4]/(q[0]*c->s.gas_constant));
        for(unsigned k=0;k<5;k++)total[k]+=g->trial[5*r+k]*volume(c);
    }
    double *swap=g->state;g->state=g->trial;g->trial=swap;
    for(unsigned k=0;k<5;k++){g->boundary[k]+=.5*dt*(b0[k]+b1[k]);g->balance[k]=total[k]-g->initial[k]-g->boundary[k];}
    g->mach_min=lo;g->mach_max=hi;g->flux_seconds+=lab_monotonic_seconds()-start;
    c->d.time+=dt;c->d.steps++;c->d.dt=dt;c->d.requested_dt=c->s.dt;c->d.dt_limiter=dt<c->s.dt*(1-1e-12);c->d.stability_rate=rate;c->d.cfl=dt*fmax(rate,stage_rate);c->d.momentum_change=change/dt;
    c->d.energy_residual=g->balance[4];c->d.stored_energy=total[4]-g->initial[4];c->d.boundary_energy=g->boundary[4];
    c->d.mass_imbalance=fabs(g->balance[0])/fmax(c->d.time,dt);c->d.steady=c->d.steps>10&&change/dt<c->s.tolerance;
    c->d.warnings&=~(256u|512u);if(hi<.03)c->d.warnings|=256;if(hi>.8)c->d.warnings|=512;
    if(c->sample_count==256){memmove(c->samples,c->samples+1,255*sizeof *c->samples);c->sample_count--;}
    c->samples[c->sample_count++]=(LabCfdSample){c->d.time,change/dt,c->d.maximum_velocity,c->d.maximum_temperature,c->d.mass_imbalance};
    return lab_result(LAB_OK,c->s.id,"conservative Euler SSP-RK2 step accepted");
}
LabResult lab_compressible_probe(const LabCfd *c,unsigned i,unsigned j,unsigned k,LabCfdProbe *out){
    if(!out||i>=c->s.nx||j>=c->s.ny||k>=(c->s.nz?c->s.nz:1))return lab_result(LAB_INVALID,c->s.id,"gas cell out of range");
    size_t r=((size_t)k*c->s.ny+j)*c->s.nx+i;double q[5];
    if(!primitive(c,c->gas->state+5*r,q))return lab_result(LAB_COMPRESSIBLE_INVALID_STATE,c->s.id,"invalid probe state");
    *out=(LabCfdProbe){.solid=c->grid.solid[r],.x=c->s.x+(i+.5)*c->grid.dx,.y=c->s.y+(j+.5)*c->grid.dy,.z=c->s.z+(c->s.nz?(k+.5)*c->grid.dz:0),.pressure=q[4],.temperature=q[4]/(q[0]*c->s.gas_constant),.u=q[1],.v=q[2],.w=q[3],.density=q[0],.total_energy=c->gas->state[5*r+4],.mach=hypot(hypot(q[1],q[2]),q[3])/sqrt(c->s.gas_gamma*q[4]/q[0])};
    return lab_result(LAB_OK,c->s.id,"conservative ideal-gas cell");
}

bool lab_cfd_gas_diagnostics(const LabCfd *c,LabGasDiagnostics *out){
 if(!c||!c->gas||!out)return false;
 const LabCompressible *g=c->gas;*out=(LabGasDiagnostics){.mass=g->balance[0],.momentum={g->balance[1],g->balance[2],g->balance[3]},.energy=g->balance[4],.mach_min=g->mach_min,.mach_max=g->mach_max,.flux_seconds=g->flux_seconds,.rejected_steps=g->rejected_steps};return true;
}
