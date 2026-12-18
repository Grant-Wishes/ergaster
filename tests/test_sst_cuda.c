#include "lab/cfd.h"
#include "lab/compute_result.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#define CHECK(x) do{if(!(x)){fprintf(stderr,"SST CUDA FAIL %d %s\n",__LINE__,#x);exit(1);}}while(0)
static void ok(LabResult r){if(r.code){fprintf(stderr,"%s %s\n",lab_code_name(r.code),r.message);exit(1);}}
static LabId set(LabEditor *e,LabCommand c){LabResult r=lab_apply(e,&c);ok(r);return r.id;}
static void compare(bool three,bool channel){
 LabEditor *e=lab_editor_create();CHECK(e);LabId m=set(e,(LabCommand){.kind=LAB_SET_FLUID_MEDIUM,.fluid_medium={.version=1,.density=1,.viscosity=.001,.specific_heat=1,.conductivity=.01,.temperature=300,.name="SST CPU CUDA",.provenance="Equivalence, not empirical flow validation"}});
 LabFluidStudy s=lab_fluid_defaults();s.medium=m;s.flow_model=1;s.nx=s.ny=12;s.nz=three?12:0;s.dt=.001;s.turbulent_k=.1;s.turbulent_omega=10;s.temperature=300;s.advection=1;s.ax=channel?1:0;
 LabId id=set(e,(LabCommand){.kind=LAB_SET_FLUID_STUDY,.fluid_study=s});
 for(unsigned f=0;f<(three?6u:4u);f++)set(e,(LabCommand){.kind=LAB_SET_FLUID_BC,.fluid_bc={.study=id,.face=f,.type=channel&&f<2?4:0,.u=!channel&&f==3?1:0,.temperature=f==3?310:300,.thermal=f==3?1:0}});
 LabCfd *cpu=NULL,*gpu=NULL,*repeat=NULL;ok(lab_cfd_create(lab_project(e),id,&cpu));ok(lab_cfd_create(lab_project(e),id,&gpu));ok(lab_cfd_set_compute(gpu,LAB_COMPUTE_CUDA));
 ok(lab_cfd_run(cpu,50,NULL));ok(lab_cfd_run(gpu,50,NULL));
 ok(lab_cfd_create(lab_project(e),id,&repeat));ok(lab_cfd_set_compute(repeat,LAB_COMPUTE_CUDA));ok(lab_cfd_run(repeat,50,NULL));
 double maxima[8]={0},repeat_max=0;for(unsigned k=0;k<(three?12u:1u);k++)for(unsigned j=0;j<12;j++)for(unsigned i=0;i<12;i++){
  LabCfdProbe a,b;ok(three?lab_cfd_probe3(cpu,i,j,k,&a):lab_cfd_probe(cpu,i,j,&a));ok(three?lab_cfd_probe3(gpu,i,j,k,&b):lab_cfd_probe(gpu,i,j,&b));
  double av[]={a.u,a.v,a.w,a.pressure,a.temperature,a.turbulent_k,a.turbulent_omega,a.turbulent_viscosity},bv[]={b.u,b.v,b.w,b.pressure,b.temperature,b.turbulent_k,b.turbulent_omega,b.turbulent_viscosity};
  LabCfdProbe repeated;ok(three?lab_cfd_probe3(repeat,i,j,k,&repeated):lab_cfd_probe(repeat,i,j,&repeated));
  double rv[]={repeated.u,repeated.v,repeated.w,repeated.pressure,repeated.temperature,repeated.turbulent_k,repeated.turbulent_omega,repeated.turbulent_viscosity};
  LabBackendEquivalence repeat_evidence;ok(lab_compute_equivalence(bv,rv,8,1e-12,1e-12,&repeat_evidence));CHECK(repeat_evidence.passed);for(unsigned f=0;f<8;f++)repeat_max=fmax(repeat_max,fabs(bv[f]-rv[f]));
  LabBackendEquivalence evidence;ok(lab_compute_equivalence(av,bv,8,1e-7,1e-7,&evidence));CHECK(evidence.passed);
  for(unsigned f=0;f<8;f++)maxima[f]=fmax(maxima[f],fabs(av[f]-bv[f]));
 }
 const LabCfdDiagnostics *a=lab_cfd_diagnostics(cpu),*b=lab_cfd_diagnostics(gpu);CHECK(b->pressure_residual<=s.tolerance&&b->divergence<1e-7&&fabs(a->energy_residual-b->energy_residual)<1e-9&&a->steady==b->steady);
 LabSstDiagnostics x,y;CHECK(lab_cfd_sst_diagnostics(cpu,&x)&&lab_cfd_sst_diagnostics(gpu,&y));CHECK(x.wall_valid==y.wall_valid&&x.transport_converged==y.transport_converged);CHECK(lab_cfd_compute(gpu)->backend==LAB_COMPUTE_CUDA);
 printf("SST %uD %s CPU/CUDA max u/v/w/p/T/k/omega/nu_t:",three?3:2,channel?"heated duct":"heated cavity");for(unsigned f=0;f<8;f++)printf(" %.6g",maxima[f]);printf("; div %.3g energy %.3g\n",b->divergence,b->energy_residual);
 printf("SST CUDA repeated-run max absolute field delta %.17g\n",repeat_max);lab_cfd_destroy(repeat);
 LabCfd *copy=NULL;ok(lab_cfd_clone(gpu,LAB_COMPUTE_CUDA,&copy));ok(lab_cfd_run(copy,1,NULL));lab_cfd_destroy(copy);lab_cfd_destroy(cpu);lab_cfd_destroy(gpu);lab_editor_destroy(e);
}
int main(void){compare(false,false);compare(true,false);compare(true,true);puts("PASS SST CUDA pressure hybrid, transport equivalence and conservation");}
