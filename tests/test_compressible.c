#include "../src/fluid/cfd_internal.h"
#include "lab/platform.h"
#include "lab/verification.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>
#include <string.h>
#define CHECK(x) do{if(!(x)){fprintf(stderr,"GAS FAIL %d: %s\n",__LINE__,#x);exit(1);}}while(0)
static void ok(LabResult r){if(r.code){fprintf(stderr,"%s: %s\n",lab_code_name(r.code),r.message);exit(1);}}
static LabId apply(LabEditor *e,LabCommand c){LabResult r=lab_apply(e,&c);ok(r);return r.id;}
static LabCfd *create(unsigned n,unsigned scheme,bool three,LabEditor **editor){
    LabEditor *e=lab_editor_create();CHECK(e);*editor=e;
    LabId medium=apply(e,(LabCommand){.kind=LAB_SET_FLUID_MEDIUM,.fluid_medium={.version=1,.density=1,.viscosity=.001,.specific_heat=3.5,.conductivity=0,.temperature=1,.name="Ideal gas reference",.provenance="dimensionless equations in SI"}});
    LabFluidStudy s=lab_fluid_defaults();s.medium=medium;s.flow_model=2;s.nx=n;s.ny=4;s.nz=three?4:0;s.width=1;s.height=4;s.depth=4;s.temperature=1;s.reference_pressure=1;s.gas_constant=1;s.u=.2*sqrt(1.4);s.dt=.1;s.advection=scheme;
    LabId id=apply(e,(LabCommand){.kind=LAB_SET_FLUID_STUDY,.fluid_study=s});
    for(unsigned f=0;f<(three?6u:4u);f++)apply(e,(LabCommand){.kind=LAB_SET_FLUID_BC,.fluid_bc={.study=id,.face=f,.type=f<2?4:3,.temperature=1}});
    LabCfd *c=NULL;ok(lab_cfd_create(lab_project(e),id,&c));CHECK(c->gas);CHECK(lab_cfd_set_compute(c,LAB_COMPUTE_CUDA).code==LAB_GPU_UNSUPPORTED_OPERATION);return c;
}
static void initial(LabCfd *c,unsigned kind,double eps){
    memset(c->gas->initial,0,sizeof c->gas->initial);
    for(size_t i=0;i<c->cells;i++){
        double x=(i%c->s.nx+.5)/c->s.nx,rho=1+eps*sin(2*acos(-1.)*x),p,u;
        if(kind==0){p=1+1.4*(rho-1);u=c->s.u+sqrt(1.4)*(rho-1);}
        else if(kind==1){p=pow(rho,1.4);u=c->s.u+2*sqrt(1.4)*(pow(rho,.2)-1)/.4;}
        else {p=1;u=c->s.u;}
        double *v=c->gas->state+5*i;v[0]=rho;v[1]=rho*u;v[2]=v[3]=0;v[4]=p/.4+.5*rho*u*u;
        double volume=c->grid.dx*c->grid.dy*(c->s.nz?c->grid.dz:c->s.depth);
        for(unsigned a=0;a<5;a++)c->gas->initial[a]+=v[a]*volume;
    }
}
static double wave(unsigned n,unsigned scheme,unsigned kind,bool three){
    LabEditor *e;LabCfd *c=create(n,scheme,three,&e);double eps=kind==0?1e-5:.02;
    initial(c,kind,eps);double a=sqrt(1.4),speed=c->s.u+a,end=.5/speed;
    CHECK(lab_cfd_step(c,.1,NULL,NULL,0).code==LAB_COMPRESSIBLE_CFL_EXCEEDED);CHECK(c->d.steps==0);
    double start=lab_monotonic_seconds();while(c->d.time<end-1e-14){double dt=fmin(end-c->d.time,.98*c->s.compressible_cfl/lab_compressible_rate(c));ok(lab_cfd_step(c,dt,NULL,NULL,0));}
    double error=0,cosine=0,sine=0,entropy=0;
    for(unsigned i=0;i<n;i++){
        double x=(i+.5)/n,reference;
        if(kind==0)reference=1+eps*sin(2*acos(-1.)*(x-speed*end));
        else {
            double foot=x-speed*end;
            for(unsigned it=0;it<100;it++){double rho=1+eps*sin(2*acos(-1.)*foot),sound=a*pow(rho,.2),u=c->s.u+2*(sound-a)/.4;foot=x-(u+sound)*end;}
            reference=1+eps*sin(2*acos(-1.)*foot);
        }
        LabCfdProbe p;ok(lab_cfd_probe(c,i,1,&p));error+=(p.density-reference)*(p.density-reference)/n;
        sine+=2*(p.density-1)*sin(2*acos(-1.)*x)/n;cosine+=2*(p.density-1)*cos(2*acos(-1.)*x)/n;
        entropy=fmax(entropy,fabs(p.pressure/pow(p.density,1.4)-1));CHECK(p.mach<1&&p.temperature>0);
    }
    error=sqrt(error)/eps;
    printf("gas %s n=%u scheme=%u dim=%u relative_RMS=%.9g amplitude=%.9g phase_error_rad=%.9g entropy=%.3g mass=%.3g energy=%.3g seconds=%.4g\n",kind?"isentropic":"acoustic",n,scheme,three?3:2,error,hypot(sine,cosine)/eps,fabs(remainder(atan2(cosine,sine)+acos(-1.),2*acos(-1.))),entropy,c->gas->balance[0],c->gas->balance[4],lab_monotonic_seconds()-start);
    CHECK(fabs(c->gas->balance[0])<1e-10);CHECK(fabs(c->gas->balance[4])<1e-10);CHECK(error<.4);
    LabCfd *continued=NULL;ok(lab_cfd_clone(c,LAB_COMPUTE_CPU,&continued));double dt=.1*c->s.compressible_cfl/lab_compressible_rate(c);ok(lab_cfd_step(c,dt,NULL,NULL,0));ok(lab_cfd_step(continued,dt,NULL,NULL,0));CHECK(!memcmp(c->gas->state,continued->gas->state,5*c->cells*sizeof(double)));lab_cfd_destroy(continued);
    double last=c->gas->state[0];c->gas->state[0]=-1;CHECK(lab_cfd_step(c,1e-4,NULL,NULL,0).code==LAB_COMPRESSIBLE_INVALID_STATE);c->gas->state[0]=last;
    char path[128];snprintf(path,sizeof path,"build/gas-result-%ld-%u-%u-%u-%u",(long)getpid(),n,scheme,kind,three);ok(lab_cfd_store(c,path));LabCfd *loaded=NULL;ok(lab_cfd_load(path,&loaded));CHECK(loaded->gas&&loaded->gas->state[0]==c->gas->state[0]);lab_cfd_destroy(loaded);
    lab_cfd_destroy(c);lab_editor_destroy(e);return error;
}
static void duct(void){
    LabEditor *e;LabCfd *c=create(32,1,true,&e);LabId study=c->s.id;lab_cfd_destroy(c);
    /* Exact uniform subsonic duct. Inlet total p,T must reproduce the static
       state with outlet static pressure and outgoing acoustic invariants. */
    double mach=.2,ratio=1+.2*mach*mach;
    for(unsigned f=0;f<2;f++){
        LabFluidBC b=*lab_fluid_bc_at(lab_project(e),f);b.type=f?2:1;b.pressure=f?1:pow(ratio,3.5);b.temperature=f?1:ratio;b.u=f?0:1;
        apply(e,(LabCommand){.kind=LAB_SET_FLUID_BC,.id=b.id,.fluid_bc=b});
    }
    ok(lab_cfd_create(lab_project(e),study,&c));ok(lab_cfd_run(c,100,NULL));
    double error=0;for(unsigned i=0;i<32;i++){LabCfdProbe p;ok(lab_cfd_probe3(c,i,1,1,&p));error=fmax(error,fabs(p.pressure-1));error=fmax(error,fabs(p.density-1));error=fmax(error,fabs(p.mach-.2));}
    printf("subsonic characteristic duct: max state error %.9g mass %.3g energy %.3g\n",error,c->gas->balance[0],c->gas->balance[4]);
    CHECK(error<1e-12&&fabs(c->gas->balance[0])<1e-10&&fabs(c->gas->balance[4])<1e-10);
    lab_cfd_destroy(c);lab_editor_destroy(e);
}
static void cfl_refinement(void){
 LabVerificationStudy study={.version=LAB_VERIFICATION_VERSION,.kind=LAB_REFINE_TIME,.count=3,.metric="acoustic Fourier sine amplitude at fixed grid",.unit="1",.absolute_tolerance=1e-4,.relative_tolerance=1e-4};
 for(unsigned level=0;level<3;level++){
  /* First-order spatial flux isolates SSP-RK2 time convergence from
     minmod switching at smooth extrema; grid convergence tests MUSCL above. */
  LabEditor *e;LabCfd *c=create(64,0,false,&e);initial(c,0,1e-5);
  double courant=.4/(1u<<level),end=.5/(c->s.u+sqrt(1.4));
  while(c->d.time<end-1e-14){double dt=fmin(end-c->d.time,courant/lab_compressible_rate(c));ok(lab_cfd_step(c,dt,NULL,NULL,0));}
  double amplitude=0;for(unsigned i=0;i<64;i++){LabCfdProbe v;ok(lab_cfd_probe(c,i,1,&v));amplitude+=2*(v.density-1)*sin(2*acos(-1.)*(i+.5)/64)/(64e-5);}
  double balance=fmax(fabs(c->gas->balance[0]),fabs(c->gas->balance[4]));CHECK(balance<1e-10);
  study.levels[level]=(LabVerificationLevel){.resolution=courant,.value=amplitude,.solver_tolerance=1e-9,.balance=balance,.balance_tolerance=1e-10,.design_hash=1,.result_hash=level+1,.solver_version=LAB_CFD_SOLVER_VERSION,.model_version=1,.converged=true,.balance_measured=true};
  printf("gas CFL refinement CFL %.3g amplitude %.12g steps %llu balance %.3g\n",courant,amplitude,(unsigned long long)c->d.steps,balance);
  lab_cfd_destroy(c);lab_editor_destroy(e);
 }
 LabNumericalEvidence evidence;ok(lab_verification_evaluate(&study,&evidence));
 printf("gas CFL VerificationStudy trend=%s order=%.8g final_change=%.8g\n",lab_convergence_trend_name(evidence.trend),evidence.observed_order,evidence.relative_change[2]);
 CHECK(evidence.trend==LAB_TREND_MONOTONIC&&evidence.extrapolation_available&&evidence.observed_order>1.5&&evidence.observed_order<2.5);
}
int main(void){
    double first=wave(32,0,0,false),a=wave(32,1,0,false),b=wave(64,1,0,false),c=wave(128,1,0,false);
    CHECK(a<first*.5&&b<a*.5&&c<b*.5);
    LabVerificationStudy refinement={.version=LAB_VERIFICATION_VERSION,.kind=LAB_REFINE_SPACE,.count=3,.metric="acoustic normalized RMS error",.unit="1",.absolute_tolerance=.02,.relative_tolerance=.01};
    double errors[]={a,b,c};for(unsigned i=0;i<3;i++)refinement.levels[i]=(LabVerificationLevel){.resolution=1.0/(32u<<i),.value=errors[i],.solver_tolerance=1e-9,.balance_tolerance=1e-10,.design_hash=1,.result_hash=i+1,.solver_version=LAB_CFD_SOLVER_VERSION,.model_version=1,.converged=true,.balance_measured=true};
    LabNumericalEvidence evidence;ok(lab_verification_evaluate(&refinement,&evidence));CHECK(evidence.trend==LAB_TREND_MONOTONIC&&evidence.extrapolation_available&&evidence.observed_order>1);
    printf("acoustic VerificationStudy: observed order %.6g trend %s confidence %s\n",evidence.observed_order,lab_convergence_trend_name(evidence.trend),lab_numerical_confidence_name(evidence.confidence));

    a=wave(32,1,1,false);b=wave(64,1,1,false);c=wave(128,1,1,false);CHECK(b<a*.5&&c<b*.5);
    cfl_refinement();duct();wave(32,1,0,true);puts("PASS conservative gas, acoustic and smooth isentropic refinement, positivity, 3D");return 0;
}
