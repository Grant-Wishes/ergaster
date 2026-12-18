#include "../src/fluid/cfd_internal.h"
#include "lab/platform.h"
#include "lab/verification.h"
#include <string.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>
#define CHECK(x) do{if(!(x)){fprintf(stderr,"SST FAIL %d: %s\n",__LINE__,#x);exit(1);}}while(0)
static void ok(LabResult r){if(r.code){fprintf(stderr,"%s: %s\n",lab_code_name(r.code),r.message);exit(1);}}
static LabId command(LabEditor *e,LabCommand *c){LabResult r=lab_apply(e,c);ok(r);return r.id;}
static void closure_test(void){
    double k,w;ok(lab_sst_initialize(10,.05,.1,&k,&w));CHECK(fabs(k-.375)<1e-15);CHECK(fabs(w-sqrt(.375)/(sqrt(.3)*.1))<1e-14);
    LabSstClosure q;ok(lab_sst_evaluate(1,1e-5,.375,w,1e-4,100,0,&q));CHECK(q.f1==1&&q.f2==1);CHECK(fabs(q.sigma_k-.85)<1e-15);CHECK(fabs(q.sigma_omega-.5)<1e-15);CHECK(q.production_k<=.9*.375*w);
    ok(lab_sst_evaluate(1,1e-5,.375,w,100,100,0,&q));CHECK(q.f1<1e-7&&q.f2<1e-3);CHECK(fabs(q.sigma_k-1)<1e-7);
    ok(lab_sst_evaluate(1,1e-5,0,1,1,0,0,&q));CHECK(q.viscosity==0&&q.production_k==0);
    CHECK(lab_sst_evaluate(1,1e-5,-1,1,1,1,0,&q).code);CHECK(lab_sst_evaluate(1,1e-5,1,NAN,1,1,0,&q).code);
}
static double obstacle_distance(unsigned n){
 LabEditor *e=lab_editor_create();CHECK(e);char out[2048];const char *commands[]={"part.create Obstacle","sketch.create 1 XY Profile","sketch.rect 2 \"0.4 m\" \"0.4 m\" \"0.2 m\" \"0.2 m\"","feature.extrude 2 \"1 m\" Obstacle"};for(unsigned i=0;i<4;i++)ok(lab_console(e,commands[i],out,sizeof out));
 LabCommand q={.kind=LAB_SET_FLUID_MEDIUM,.fluid_medium={.version=1,.density=1,.viscosity=.01,.specific_heat=1,.conductivity=.01,.temperature=300,.name="distance test",.provenance="exact rectangular obstacle"}};LabId medium=command(e,&q);
 LabFluidStudy s=lab_fluid_defaults();s.medium=medium;s.flow_model=1;s.obstacle=1;s.z=.5;s.nx=s.ny=n;s.width=s.height=1;q=(LabCommand){.kind=LAB_SET_FLUID_STUDY,.fluid_study=s};LabId id=command(e,&q);LabCfd *c=NULL;ok(lab_cfd_create(lab_project(e),id,&c));double maximum=0;
 for(unsigned j=0;j<n;j++)for(unsigned i=0;i<n;i++){size_t r=(size_t)j*n+i;if(c->grid.solid[r])continue;double x=(i+.5)/n,y=(j+.5)/n,dx=fmax(0,fmax(.4-x,x-.6)),dy=fmax(0,fmax(.4-y,y-.6));double exact=fmin(hypot(dx,dy),fmin(fmin(x,1-x),fmin(y,1-y)));maximum=fmax(maximum,fabs(c->rans->distance[r]-exact));}
 printf("obstacle wall distance n=%u max error %.9g m\n",n,maximum);CHECK(maximum<1.5/n);lab_cfd_destroy(c);lab_editor_destroy(e);return maximum;
}
static LabVerificationLevel channel(unsigned n,bool three,double duration,bool heated,bool thermal_reference){
    LabEditor *e=lab_editor_create();CHECK(e);LabCommand c={.kind=LAB_SET_FLUID_MEDIUM,.fluid_medium={.version=1,.density=1,.viscosity=1.0/(thermal_reference?180:178.12),.specific_heat=1,.conductivity=thermal_reference?1.0/(180*.71):.01,.temperature=300,.name="synthetic",.provenance="MKM Re_tau178.12 channel"}};
    if(thermal_reference)snprintf(c.fluid_medium.provenance,sizeof c.fluid_medium.provenance,"Tsukahara et al. arXiv:1406.0586 Re_tau180 Pr.71 CTD");
    LabId medium=command(e,&c);LabFluidStudy s=lab_fluid_defaults();s.medium=medium;s.flow_model=1;s.nx=4;s.ny=n;s.nz=three?4:0;s.width=1;s.height=2;s.depth=1;s.ax=1;s.dt=.02;s.temperature=heated?310:300;s.turbulent_k=.1;s.turbulent_omega=10;s.advection=0;
    c=(LabCommand){.kind=LAB_SET_FLUID_STUDY,.fluid_study=s};LabId id=command(e,&c);
    for(unsigned f=0;f<(three?6u:4u);f++){c=(LabCommand){.kind=LAB_SET_FLUID_BC,.fluid_bc={.study=id,.face=f,.type=f<2?4:f>3?3:0,.temperature=f==3&&heated?320:300,.thermal=heated&&(f==2||f==3)?1:0}};command(e,&c);}
    LabCfd *flow=NULL;ok(lab_cfd_create(lab_project(e),id,&flow));CHECK(flow->rans);for(size_t i=0;i<flow->cells;i++){unsigned j=(unsigned)(i/4)%n;double y=(j+.5)*2/n;CHECK(fabs(flow->rans->distance[i]-fmin(y,2-y))<1e-12);}
    double before=flow->rans->k[0];CHECK(lab_cfd_step(flow,1,NULL,NULL,0).code);CHECK(flow->rans->k[0]==before&&flow->d.steps==0);
    double start=lab_monotonic_seconds();while(flow->d.time<duration||(duration>100&&!flow->d.steady&&flow->d.time<2*duration))ok(lab_cfd_run(flow,1,NULL));
    double bulk=0;for(unsigned j=0;j<n;j++){LabCfdProbe p;ok(lab_cfd_probe(flow,1,j,&p));bulk+=p.u/n;}
    printf("SST channel n=%u dim=%u time=%.8g steps=%llu bulk=%.9g tau=%.9g yplus=%.6g nut=%.6g residual_k=%.4g omega=%.4g div=%.3g wall=%.3fs\n",n,three?3:2,flow->d.time,(unsigned long long)flow->d.steps,bulk,flow->rans->wall_shear_max,flow->rans->yplus_max,flow->rans->max_nut,flow->rans->k_residual,flow->rans->omega_residual,flow->d.divergence,lab_monotonic_seconds()-start);
    if(duration>100){
        const double dns_bulk=thermal_reference?5680.0/360:15.67873098359455;double cf=2/(bulk*bulk),reference_cf=2/(dns_bulk*dns_bulk);
        printf("DNS Re_tau %.6g: bulk error %.9g friction error %.9g\n",thermal_reference?180:178.12,fabs(bulk/dns_bulk-1),fabs(cf/reference_cf-1));
        CHECK(fabs(bulk/dns_bulk-1)<.05&&fabs(cf/reference_cf-1)<.1);CHECK(fabs(flow->rans->wall_shear_max-1)<1e-5);CHECK(flow->rans->k_residual<1e-6&&flow->rans->omega_residual<1e-6);
        char path[128];snprintf(path,sizeof path,"build/sst-%s-%u.csv",thermal_reference?"thermal-reference":"channel",n);FILE *f=fopen(path,"w");CHECK(f);fprintf(f,"y,u,k,omega,nu_t\n");for(unsigned j=0;j<n/2;j++){LabCfdProbe p;ok(lab_cfd_probe(flow,1,j,&p));fprintf(f,"%.17g,%.17g,%.17g,%.17g,%.17g\n",p.y,p.u,p.turbulent_k,p.turbulent_omega,p.turbulent_viscosity);}CHECK(!fclose(f));
    }
    if(heated&&duration>100){
        double h=2.0/n,resistance=h/flow->m.conductivity;
        for(unsigned j=1;j<n;j++){double nut=.5*(flow->rans->nut[(size_t)j*4]+flow->rans->nut[(size_t)(j-1)*4]);resistance+=h/(flow->m.conductivity+flow->m.density*flow->m.specific_heat*nut/s.turbulent_prandtl);}
        double expected=20/resistance;LabCfdProbe low,high;ok(lab_cfd_probe(flow,1,0,&low));ok(lab_cfd_probe(flow,1,n-1,&high));double qlow=2*flow->m.conductivity*(low.temperature-300)/h,qhigh=2*flow->m.conductivity*(320-high.temperature)/h;
        printf("SST cross-stream heat: flux %.9g / %.9g W/m2 resistance reference %.9g relative error %.9g energy %.3g J\n",qlow,qhigh,expected,fabs(qlow/expected-1),flow->d.energy_residual);
        CHECK(fabs(qlow/expected-1)<1e-5&&fabs(qhigh/expected-1)<1e-5&&fabs(flow->d.energy_residual)<1e-9);
        if(thermal_reference){
            /* Tsukahara et al., arXiv:1406.0586, Eq.8/Fig.7 CTD correlation.
               L=2 delta, reference temperature=310 K by CTD symmetry. */
            LabCfdWallThermal wall;ok(lab_cfd_wall_thermal(flow,3,310,2,bulk,&wall));
            double correlation=.014*pow(wall.reynolds,.8)*sqrt(wall.prandtl);
            printf("CTD thermal reference: Re %.9g Pr %.9g Nu %.9g correlation %.9g relative discrepancy %.9g h %.9g W/m2/K\n",wall.reynolds,wall.prandtl,wall.nusselt,correlation,fabs(wall.nusselt/correlation-1),wall.effective_h_w_m2_k);
            CHECK(wall.coefficient_defined&&fabs(wall.prandtl-.71)<1e-14&&fabs(wall.nusselt/correlation-1)<.15);
        }
    }
    CHECK(isfinite(bulk)&&bulk>0);CHECK(flow->d.divergence<1e-8);CHECK(flow->rans->max_nut>0);for(size_t i=0;i<flow->cells;i++)CHECK(flow->rans->k[i]>0&&flow->rans->omega[i]>0);
    if(duration<1){char path[128];snprintf(path,sizeof path,"build/sst-result-%ld-%u",(long)getpid(),n);ok(lab_cfd_store(flow,path));LabCfd *loaded=NULL;ok(lab_cfd_load(path,&loaded));CHECK(loaded->rans&&loaded->rans->k[0]==flow->rans->k[0]);lab_cfd_destroy(loaded);}
    LabVerificationLevel level={.resolution=2.0/n,.value=bulk,.residual=fmax(flow->rans->k_residual,flow->rans->omega_residual),.solver_tolerance=s.turbulence_tolerance,.balance=flow->d.divergence,.balance_tolerance=1e-8,.design_hash=1,.result_hash=n,.solver_version=LAB_CFD_SOLVER_VERSION,.model_version=1,.warnings=flow->d.warnings,.converged=flow->d.steady,.balance_measured=true};
    lab_cfd_destroy(flow);lab_editor_destroy(e);return level;
}
int main(int argc,char **argv){closure_test();if(argc>1&&!strcmp(argv[1],"--refinement")){LabVerificationStudy study={.version=LAB_VERIFICATION_VERSION,.kind=LAB_REFINE_SPACE,.count=3,.metric="plane-channel bulk velocity",.unit="m/s",.absolute_tolerance=.01,.relative_tolerance=.01};unsigned sizes[]={128,192,256};for(unsigned i=0;i<3;i++){study.levels[i]=channel(sizes[i],false,150,false,false);CHECK(study.levels[i].converged&&study.levels[i].warnings==0);}LabNumericalEvidence evidence;ok(lab_verification_evaluate(&study,&evidence));printf("RANS VerificationStudy trend=%s confidence=%s final_change=%.9g extrapolation=%d warnings=%u\n",lab_convergence_trend_name(evidence.trend),lab_numerical_confidence_name(evidence.confidence),evidence.relative_change[2],evidence.extrapolation_available,evidence.warnings);CHECK(evidence.trend==LAB_TREND_MONOTONIC&&!evidence.extrapolation_available);return 0;}if(argc>1){channel((unsigned)atoi(argv[1]),argc>3&&atoi(argv[3])!=0,argc>2?atof(argv[2]):30,argc>4,argc>4&&!strcmp(argv[4],"reference"));return 0;}double coarse=obstacle_distance(40),fine=obstacle_distance(80);CHECK(fine<coarse);channel(16,false,.1,false,false);channel(8,true,.1,false,false);puts("SST closure, wall-distance, rollback and 2D/3D integration PASS");return 0;}
