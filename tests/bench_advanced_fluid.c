#include "../src/fluid/cfd_internal.h"
#include "lab/platform.h"
#include "lab/compute_result.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/resource.h>
static void ok(LabResult r){if(r.code){fprintf(stderr,"%s %s\n",lab_code_name(r.code),r.message);exit(1);}}
static LabId set(LabEditor *e,LabCommand c){LabResult r=lab_apply(e,&c);ok(r);return r.id;}
int main(int argc,char **argv){
 unsigned n=argc>1?(unsigned)atoi(argv[1]):32,model=argc>2?(unsigned)atoi(argv[2]):1,steps=argc>3?(unsigned)atoi(argv[3]):20;
 LabEditor *e=lab_editor_create();if(!e)return 1;
 LabId medium=set(e,(LabCommand){.kind=LAB_SET_FLUID_MEDIUM,.fluid_medium={.version=1,.density=1,.viscosity=.001,.specific_heat=1000,.conductivity=.01,.temperature=300,.name="Throughput fixture",.provenance="Synthetic, not steady scientific validation"}});
 LabFluidStudy s=lab_fluid_defaults();s.medium=medium;s.nx=s.ny=s.nz=n;s.flow_model=model;s.dt=.001;s.temperature=300;s.turbulent_k=.01;s.turbulent_omega=10;s.advection=1;s.u=model==2?50:0;
 LabId study=set(e,(LabCommand){.kind=LAB_SET_FLUID_STUDY,.fluid_study=s});
 for(unsigned f=0;f<6;f++)set(e,(LabCommand){.kind=LAB_SET_FLUID_BC,.fluid_bc={.study=study,.face=f,.type=model==2?4:0,.u=model==1&&f==3?1:0,.temperature=300}});
 double start=lab_monotonic_seconds(),study_start=start;LabCfd *c=NULL;ok(lab_cfd_create(lab_project(e),study,&c));if(argc>4&&model==1){ok(lab_cfd_set_compute(c,!strcmp(argv[4],"auto")?LAB_COMPUTE_AUTO:LAB_COMPUTE_CUDA));}
 double initialization=lab_monotonic_seconds()-start;double warm_start=lab_monotonic_seconds();ok(lab_cfd_run(c,2,NULL));double warmup=lab_monotonic_seconds()-warm_start;
 double momentum=c->d.momentum_seconds,pressure=c->d.pressure_seconds,thermal=c->d.thermal_seconds,k=model==1?c->rans->transport_seconds[0]:0,w=model==1?c->rans->transport_seconds[1]:0,closure=model==1?c->rans->closure_seconds:0,flux=model==2?c->gas->flux_seconds:0;
 start=lab_monotonic_seconds();ok(lab_cfd_run(c,steps,NULL));double total=lab_monotonic_seconds()-start,study_total=lab_monotonic_seconds()-study_start;
 printf("model=%u cells=%zu init_s=%.6g steps=%u total_s=%.6g step_s=%.6g momentum_s=%.6g pressure_s=%.6g thermal_s=%.6g k_s=%.6g omega_s=%.6g closure_s=%.6g flux_s=%.6g last_pressure_iterations=%u tracked_bytes=%zu dt=%.6g\n",model,c->cells,initialization,steps,total,total/steps,c->d.momentum_seconds-momentum,c->d.pressure_seconds-pressure,c->d.thermal_seconds-thermal,model==1?c->rans->transport_seconds[0]-k:0,model==1?c->rans->transport_seconds[1]-w:0,model==1?c->rans->closure_seconds-closure:0,model==2?c->gas->flux_seconds-flux:0,c->d.pressure_iterations,c->d.memory_bytes,c->d.dt);
 printf("warmup_s=%.9g study_wall_s=%.9g\n",warmup,study_total);
 struct rusage usage;if(!getrusage(RUSAGE_SELF,&usage))printf("peak_host_rss=%ld (Linux KiB; macOS bytes)\n",usage.ru_maxrss);
 const LabComputeStats *stats=lab_cfd_compute(c);printf("backend=%s device_s=%.9g peak_device_bytes=%zu uploaded_bytes=%llu downloaded_bytes=%llu\n",lab_compute_backend_name(stats->backend),stats->device_seconds,stats->peak_bytes,(unsigned long long)stats->uploaded_bytes,(unsigned long long)stats->downloaded_bytes);
 if(argc>5){
  /* Validation is outside the timing window and uses the identical initial
     study, warmup count, step count and physical pressure tolerance. */
  LabCfd *reference=NULL;ok(lab_cfd_create(lab_project(e),study,&reference));ok(lab_cfd_run(reference,steps+2,NULL));double maximum[8]={0};
  for(unsigned k=0;k<n;k++)for(unsigned j=0;j<n;j++)for(unsigned i=0;i<n;i++){
   LabCfdProbe a,b;ok(lab_cfd_probe3(reference,i,j,k,&a));ok(lab_cfd_probe3(c,i,j,k,&b));
   double av[]={a.u,a.v,a.w,a.pressure,a.temperature,a.turbulent_k,a.turbulent_omega,a.turbulent_viscosity},bv[]={b.u,b.v,b.w,b.pressure,b.temperature,b.turbulent_k,b.turbulent_omega,b.turbulent_viscosity};LabBackendEquivalence evidence;ok(lab_compute_equivalence(av,bv,8,1e-7,1e-7,&evidence));if(!evidence.passed){fprintf(stderr,"benchmark field equivalence failed\n");return 1;}
   for(unsigned field=0;field<8;field++)maximum[field]=fmax(maximum[field],fabs(av[field]-bv[field]));
  }
  printf("CPU_reference_max_delta_u_v_w_p_T_k_omega_nut:");for(unsigned field=0;field<8;field++)printf(" %.9g",maximum[field]);printf("\n");
  if(reference->d.steady!=c->d.steady||c->d.pressure_residual>s.tolerance||c->d.divergence>1e-7||fabs(reference->d.energy_residual-c->d.energy_residual)>1e-8)return 1;
  lab_cfd_destroy(reference);
 }
 lab_cfd_destroy(c);lab_editor_destroy(e);return 0;
}
