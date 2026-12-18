#include "../src/fluid/cfd_internal.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include "compute_test.h"
#define CHECK(v) do{if(!(v)){fprintf(stderr,"transport %d %s\n",__LINE__,#v);exit(1);}}while(0)
static LabId apply(LabEditor *e,LabCommand c){LabResult r=lab_apply(e,&c);CHECK(!r.code);return r.id;}
static double run(unsigned scheme,unsigned dim,unsigned n,bool step){LabEditor *e=lab_editor_create();LabId m=apply(e,(LabCommand){.kind=LAB_SET_FLUID_MEDIUM,.fluid_medium={.version=1,.density=1,.viscosity=1e-8,.specific_heat=1,.temperature=300,.name="Scalar verification",.provenance="Synthetic zero thermal diffusivity"}});LabFluidStudy s=lab_fluid_defaults();s.medium=m;s.nx=n;s.ny=4;s.nz=dim==3?4:0;s.u=1;s.advection=scheme;s.dt=.1/n;s.tolerance=1e-9;s.temperature=300;LabId id=apply(e,(LabCommand){.kind=LAB_SET_FLUID_STUDY,.fluid_study=s});for(unsigned f=0;f<(dim==3?6u:4u);f++)apply(e,(LabCommand){.kind=LAB_SET_FLUID_BC,.fluid_bc={.study=id,.face=f,.type=f<2?4:3,.temperature=300}});LabCfd *c=NULL;CHECK(!lab_cfd_create(lab_project(e),id,&c).code);
 /* Analytic test initial field, not an alternate production solver. */
 for(unsigned k=dim==3?1:0;k<=(dim==3?4u:0u);k++)for(unsigned j=1;j<=4;j++)for(unsigned i=1;i<=n;i++){double x=(i-.5)/n;size_t index=((size_t)k*6+j)*(n+2)+i;c->t[index]=300+(step?(x>.25&&x<.5?1:0):sin(2*3.141592653589793*x));}
 /* Upload the analytic initial condition after test-only field initialization. */
 CHECK(!lab_cfd_set_compute(c,test_compute_backend()).code);
 CHECK(!lab_cfd_run(c,5*n,NULL).code);double l2=0,min=1e9,max=-1e9;for(unsigned i=0;i<n;i++){LabCfdProbe p;CHECK(!lab_cfd_probe(c,i,2,&p).code);double exact=300+sin(2*3.141592653589793*((i+.5)/n-.5));l2+=(p.temperature-exact)*(p.temperature-exact)/n;min=fmin(min,p.temperature);max=fmax(max,p.temperature);}CHECK(fabs(c->d.stored_energy-c->d.boundary_energy)<1e-8);if(step)CHECK(min>=300-1e-8&&max<=301+1e-8);printf("%uD scheme %u n %u %s: RMS %.8g / range %.9g .. %.9g\n",dim,scheme,n,step?"step":"sine",sqrt(l2),min,max);lab_cfd_destroy(c);lab_editor_destroy(e);return sqrt(l2);}
int main(void){for(unsigned dim=2;dim<=3;dim++){double old=run(0,dim,32,false),next=run(1,dim,32,false);CHECK(next<old*.5);run(1,dim,32,true);double refined=run(1,dim,64,false);CHECK(refined<next*.7);}puts("PASS conservative limited transport: lower diffusion, grid improvement and bounded discontinuity");}
