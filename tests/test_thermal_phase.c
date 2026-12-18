/* Phase 25B: solid-liquid phase change in transient thermal FEM (the enthalpy method of src/thermal/fem_solve.c), against the
   one-phase Stefan problem of Neumann: a slab at its melting temperature with one face raised to T_w melts with the front at
   X(t) = 2 lambda sqrt(alpha t), lambda exp(lambda^2) erf(lambda) = St / sqrt(pi), St = cp (T_w - T_m) / L; the same law for the
   solidification of a liquid at the melting temperature with a cold face. Also: the energy balance (heat in = sensible + latent),
   the record validation, the LAB 21 roundtrip and the phase.bin result roundtrip. */
#include "lab/thermal_fem.h"
#include "lab/thermal.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#define PHASE_PI 3.14159265358979323846   /* M_PI is not ISO C: glibc hides it under -std=c17 -D_POSIX_C_SOURCE (gcc on Linux, 3 Dec 2026) */
#define CHECK(v) do{if(!(v)){fprintf(stderr,"thermal phase %d %s\n",__LINE__,#v);exit(1);}}while(0)
static LabId apply(LabEditor *e,LabCommand c){LabResult r=lab_apply(e,&c);if(r.code)fprintf(stderr,"%s\n",r.message);CHECK(!r.code);return r.id;}
static void command(LabEditor *e,const char *line){char out[2048];LabResult r=lab_console(e,line,out,sizeof out);if(r.code)fprintf(stderr,"%s: %s\n",line,r.message);CHECK(!r.code);}
/* a 0.5 m bar of 0.1 m x 0.1 m section, rho = cp = k = 1 (alpha 1 m2/s), melting at 300 K with a 0.02 K mushy interval, L = 100 J/kg.
   The front reaches 0.21 m; ahead of it the solid stays at the melting temperature (one-phase problem), so the length beyond does not
   enter the solution. */
typedef struct {LabEditor *e;LabId study,region,material,phase;} Bar;
static Bar bar(double h,double initial){
 Bar b={.e=lab_editor_create()};CHECK(b.e);command(b.e,"part.create Slab");command(b.e,"sketch.create 1 XY Profile");command(b.e,"sketch.rect 2 0 0 \"0.5 m\" \"0.1 m\"");command(b.e,"feature.extrude 2 \"0.1 m\" Bar");
 b.material=apply(b.e,(LabCommand){.kind=LAB_SET_MATERIAL,.material={.version=1,.density=1,.name="Stefan slab"}});
 LabId elastic=apply(b.e,(LabCommand){.kind=LAB_SET_STRUCTURAL_MATERIAL,.structural_material={.version=1,.material=b.material,.young=1e6,.poisson=.3,.expansion=0,.reference_temperature=300,.provenance="Synthetic"}});
 LabCommand bad={.kind=LAB_SET_THERMAL_PHASE,.thermal_phase={.version=1,.material=b.material,.solidus=300,.liquidus=300.02,.latent_heat=100}};
 CHECK(lab_apply(b.e,&bad).code==LAB_INVALID);   /* no thermal material yet */
 apply(b.e,(LabCommand){.kind=LAB_SET_THERMAL_MATERIAL,.thermal_material={.version=1,.material=b.material,.conductivity=1,.specific_heat=1,.minimum_temperature=200,.maximum_temperature=500,.provenance="Synthetic Stefan validation"}});
 bad.thermal_phase.liquidus=300.001;CHECK(lab_apply(b.e,&bad).code==LAB_INVALID);   /* mushy interval below 0.01 K */
 bad.thermal_phase.liquidus=300.02;bad.thermal_phase.latent_heat=0;CHECK(lab_apply(b.e,&bad).code==LAB_INVALID);
 b.phase=apply(b.e,(LabCommand){.kind=LAB_SET_THERMAL_PHASE,.thermal_phase={.version=1,.material=b.material,.solidus=300,.liquidus=300.02,.latent_heat=100}});
 bad.thermal_phase.latent_heat=100;CHECK(lab_apply(b.e,&bad).code==LAB_INVALID);   /* one per material */
 LabStructuralStudy mesh=lab_structural_defaults();mesh.size=h;mesh.element_order=0;LabId mesh_id=apply(b.e,(LabCommand){.kind=LAB_SET_STRUCTURAL_STUDY,.structural_study=mesh});
 b.region=apply(b.e,(LabCommand){.kind=LAB_SET_STRUCTURAL_REGION,.structural_region={.study=mesh_id,.part=1,.material=elastic,.temperature=300}});
 b.study=apply(b.e,(LabCommand){.kind=LAB_SET_THERMAL_FEM_STUDY,.thermal_fem_study={.version=1,.mesh_study=mesh_id,.type=1,.steps=200,.iterations=20000,.dt=2.5e-4,.initial_temperature=initial,.tolerance=1e-12,.name="Stefan"}});
 return b;
}
static double neumann_lambda(double st){double l=.5;for(int i=0;i<100;i++){double f=l*exp(l*l)*erf(l)-st/sqrt(PHASE_PI),d=exp(l*l)*erf(l)*(1+2*l*l)+l*exp(l*l)*2/sqrt(PHASE_PI)*exp(-l*l);l-=f/d;}return l;}
static LabThermalFemResult *run(Bar *b,double wall){
 apply(b->e,(LabCommand){.kind=LAB_SET_THERMAL_FEM_BC,.thermal_fem_bc={.study=b->study,.region=b->region,.selector=1,.axis=0,.coordinate=0,.tolerance=1e-9,.type=0,.temperature=wall}});
 LabCadCache *cad=lab_cad_cache_create();LabThermalFemResult *r=NULL;LabResult s=lab_thermal_fem_solve(lab_project(b->e),cad,b->study,&r);if(s.code)fprintf(stderr,"%s\n",s.message);CHECK(!s.code&&r);lab_cad_cache_destroy(cad);return r;
}
int main(void){
 const double area=.01,latent=100,t_end=200*2.5e-4,st=.5,lambda=neumann_lambda(st),front=2*lambda*sqrt(t_end);
 /* melting: solid at the solidus, the face raised by St L / cp = 50 K */
 Bar m=bar(.02,300);LabThermalFemResult *r=run(&m,350);CHECK(r->liquid_fraction&&r->phase_iterations>=r->steps);
 double x_melt=r->molten_volume/area,error_melt=fabs(x_melt/front-1),balance_melt=fabs(r->energy-r->heat_input)/r->heat_input;
 printf("melting: front %.5f m, Neumann %.5f m (lambda %.6f), error %.2f %%; latent %.5g J (rho L X A %.5g J); heat in %.6g J, stored %.6g J, balance %.1e; %u Newton iterations, %u tangent factorizations, %u PCG iterations over %u steps; %zu nodes, %.2f s (linear %.2f s)\n",
        x_melt,front,lambda,100*error_melt,r->latent_energy,latent*x_melt*area,r->heat_input,r->energy,balance_melt,r->phase_iterations,r->phase_factorizations,r->iterations,r->steps,r->mesh.node_count,r->seconds,r->linear_seconds);
 CHECK(error_melt<.03&&balance_melt<1e-8&&fabs(r->latent_energy/(latent*x_melt*area)-1)<1e-9);
 /* the phase.bin roundtrip */
 {(void)mkdir("tmp",0700);const char *dir="tmp/test-thermal-phase-result";char cmd[96];snprintf(cmd,sizeof cmd,"rm -rf %s",dir);CHECK(system(cmd)==0);
  CHECK(!lab_thermal_fem_store(r,dir).code);LabThermalFemResult *back=NULL;CHECK(!lab_thermal_fem_load(dir,&back).code&&back&&back->liquid_fraction);
  CHECK(back->phase_iterations==r->phase_iterations&&back->phase_factorizations==r->phase_factorizations&&back->latent_energy==r->latent_energy&&back->molten_volume==r->molten_volume&&!memcmp(back->liquid_fraction,r->liquid_fraction,r->mesh.node_count*sizeof(double)));
  lab_thermal_fem_destroy(back);CHECK(system(cmd)==0);}
 lab_thermal_fem_destroy(r);
 /* LAB 21 with a phase record; LAB 20 once it is deleted */
 {const char *dir="tmp/test-thermal-phase-project";char cmd[96],path[128],line[32];snprintf(cmd,sizeof cmd,"rm -rf %s",dir);CHECK(system(cmd)==0);
  CHECK(!lab_save(m.e,dir).code);snprintf(path,sizeof path,"%s/manifest",dir);FILE *f=fopen(path,"r");CHECK(f&&fgets(line,sizeof line,f));fclose(f);CHECK(!strcmp(line,"LAB 21\n"));
  LabEditor *loaded=lab_editor_create();CHECK(loaded&&!lab_load(loaded,dir).code&&lab_thermal_phase_count(lab_project(loaded))==1);
  const LabThermalPhase *a=lab_thermal_phase_at(lab_project(loaded),0);CHECK(a->solidus==300&&a->liquidus==300.02&&a->latent_heat==100&&a->material==m.material);lab_editor_destroy(loaded);
  CHECK(system(cmd)==0);apply(m.e,(LabCommand){.kind=LAB_DELETE_THERMAL,.id=m.phase});CHECK(!lab_save(m.e,dir).code);
  f=fopen(path,"r");CHECK(f&&fgets(line,sizeof line,f));fclose(f);CHECK(!strcmp(line,"LAB 20\n"));CHECK(system(cmd)==0);
  /* the console command thermal.phase (generated dispatch) creates the record again */
  char console[128];snprintf(console,sizeof console,"thermal.phase 0 %llu 1 300 300.02 100",(unsigned long long)m.material);command(m.e,console);
  CHECK(lab_thermal_phase_count(lab_project(m.e))==1&&lab_thermal_phase_at(lab_project(m.e),0)->latent_heat==100);}
 lab_editor_destroy(m.e);
 /* solidification: liquid at the liquidus, the face lowered by 50 K */
 Bar s=bar(.02,300.02);r=run(&s,250.02);
 double x_solid=(.5*area-r->molten_volume)/area,error_solid=fabs(x_solid/front-1),balance_solid=fabs(r->energy-r->heat_input)/fabs(r->heat_input);
 printf("solidification: front %.5f m, Neumann %.5f m, error %.2f %%; heat out %.6g J, stored %.6g J, balance %.1e\n",x_solid,front,100*error_solid,r->heat_input,r->energy,balance_solid);
 CHECK(error_solid<.03&&balance_solid<1e-8&&r->energy<0);
 lab_thermal_fem_destroy(r);lab_editor_destroy(s.e);
 puts("thermal phase change: Stefan melting and solidification, energy balance, record validation, console, LAB 21 and phase.bin roundtrips PASS");
 return 0;
}
