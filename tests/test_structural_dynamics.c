/* Phase 25B: transient structural dynamics (study type 4, src/structural/dynamics.c) on a clamped Timoshenko cantilever against
   the closed-form behaviour of a linear system: a suddenly applied load doubles the static deflection, the first peak comes at half
   the first period, Rayleigh damping settles the response on the static deflection, and Newmark average acceleration keeps the
   energy balance (work = kinetic + strain + dissipated) to rounding. Also: the record's validation, the LAB 21 project roundtrip
   (LAB 20 without dynamic records), the dynamic.bin result roundtrip, and a solid T10 cantilever with its consistent mass. */
#include "reduced_fixture.h"
#include "lab/structural.h"
#include <math.h>
#include <string.h>
#define PI 3.141592653589793
static double peak_magnitude(const LabStructuralResult *r){
 size_t nodes=lab_structural_node_count(r);unsigned c=lab_structural_components(r);double best=0;
 for(size_t i=0;i<nodes;i++){double m=0;for(unsigned k=0;k<3;k++)m+=r->displacement[i*c+k]*r->displacement[i*c+k];if(m>best)best=m;}
 return sqrt(best);
}
static void set_type(ReducedFixture *f,unsigned type){LabStructuralStudy s=*lab_structural_study(lab_project(f->editor),f->study);s.type=type;s.modes=1;reduced_apply(f->editor,(LabCommand){.kind=LAB_SET_STRUCTURAL_STUDY,.id=f->study,.structural_study=s});}
static LabId set_dynamic(ReducedFixture *f,LabId id,LabStructuralDynamic d){d.study=f->study;d.version=1;return reduced_apply(f->editor,(LabCommand){.kind=LAB_SET_STRUCTURAL_DYNAMIC,.id=id,.structural_dynamic=d});}
int main(void){
 ReducedFixture f=reduced_fixture(1,0,1,.02,.04,0,0,1./12);reduced_bc(&f,0,0,63);reduced_load(&f,0,0,100,0);   /* along y: the first (weak-axis) mode */
 LabStructuralResult *r=reduced_solve(&f);double u_static=peak_magnitude(r);lab_structural_result_destroy(r);
 set_type(&f,1);r=reduced_solve(&f);double period=1/r->frequencies[0];lab_structural_result_destroy(r);
 REQUIRE(u_static>0&&period>0);
 /* the record is validated against its study */
 set_type(&f,0);
 LabCommand bad={.kind=LAB_SET_STRUCTURAL_DYNAMIC,.structural_dynamic={.study=f.study,.version=1,.steps=10,.dt=1e-4}};
 REQUIRE(lab_apply(f.editor,&bad).code==LAB_INVALID);   /* not a type-4 study */
 set_type(&f,4);
 bad.structural_dynamic.dt=0;REQUIRE(lab_apply(f.editor,&bad).code==LAB_INVALID);
 bad.structural_dynamic.dt=1e-4;bad.structural_dynamic.function=2;REQUIRE(lab_apply(f.editor,&bad).code==LAB_INVALID);   /* a pulse needs its duration */
 /* 1. suddenly applied load, undamped: peak 2 x static at T/2, energy conserved */
 LabId dyn=set_dynamic(&f,0,(LabStructuralDynamic){.steps=300,.function=0,.dt=period/100});
 bad.structural_dynamic.function=0;REQUIRE(lab_apply(f.editor,&bad).code==LAB_CONFLICT);   /* one record per study */
 r=reduced_solve(&f);REQUIRE(r->dynamic&&r->dynamic->steps==301);
 double amplification=r->dynamic->peak_displacement/u_static,peak_phase=r->dynamic->peak_time/period;
 printf("step load: peak %.6g m = %.4f x static %.6g m at %.4f T; energy residual %.2e; factor %.3f s, %u steps %.3f s\n",
        r->dynamic->peak_displacement,amplification,u_static,peak_phase,r->dynamic->energy_residual,r->dynamic->factor_seconds,(unsigned)r->dynamic->steps-1,r->dynamic->step_seconds);
 REQUIRE(amplification>1.95&&amplification<2.02);
 {const LabDynamicResult *d=r->dynamic;size_t first=0;for(size_t i=1;i+1<d->steps;i++)if(d->maximum_displacement[i]>d->maximum_displacement[i-1]&&d->maximum_displacement[i]>=d->maximum_displacement[i+1]&&d->maximum_displacement[i]>u_static){first=i;break;}
  printf("first peak %.4f x static at %.4f T (the largest, %.4f T, adds the higher modes)\n",d->maximum_displacement[first]/u_static,d->time[first]/period,peak_phase);
  REQUIRE(first&&fabs(d->time[first]/period-.5)<.03&&d->maximum_displacement[first]/u_static>1.9);}   /* the first-mode half period */
 REQUIRE(r->dynamic->energy_residual<1e-6);
 REQUIRE(fabs(peak_magnitude(r)-r->dynamic->peak_displacement)<=1e-12*u_static);   /* the result field is the peak field */
 /* result storage roundtrip */
 {(void)mkdir("tmp",0700);char dir[]="tmp/test-dynamics-result";char command[128];snprintf(command,sizeof command,"rm -rf %s",dir);REQUIRE(system(command)==0);
  REQUIRE(!lab_structural_store(r,dir).code);LabStructuralResult *loaded=NULL;REQUIRE(!lab_structural_load_result(dir,&loaded).code&&loaded&&loaded->dynamic);
  REQUIRE(loaded->dynamic->steps==r->dynamic->steps&&loaded->dynamic->peak_step==r->dynamic->peak_step&&!memcmp(loaded->dynamic->work,r->dynamic->work,r->dynamic->steps*sizeof(double)));
  lab_structural_result_destroy(loaded);REQUIRE(system(command)==0);}
 lab_structural_result_destroy(r);
 /* 2. Rayleigh mass damping, zeta 0.2 at the first mode: the step response settles on the static deflection */
 double omega=2*PI/period;set_dynamic(&f,dyn,(LabStructuralDynamic){.steps=2000,.function=0,.dt=period/100,.mass_damping=2*.2*omega});
 r=reduced_solve(&f);double settled=r->dynamic->maximum_displacement[r->dynamic->steps-1]/u_static;
 printf("damped step: final %.5f x static, peak %.4f x static, energy residual %.2e, dissipated %.4g J of %.4g J work\n",settled,r->dynamic->peak_displacement/u_static,r->dynamic->energy_residual,r->dynamic->dissipated[r->dynamic->steps-1],r->dynamic->work[r->dynamic->steps-1]);
 REQUIRE(fabs(settled-1)<.01&&r->dynamic->peak_displacement/u_static<1.6&&r->dynamic->energy_residual<1e-6&&r->dynamic->dissipated[r->dynamic->steps-1]>0);
 lab_structural_result_destroy(r);
 /* 3. a half-sine pulse much shorter than the period: free vibration afterwards keeps the energy the pulse put in */
 set_dynamic(&f,dyn,(LabStructuralDynamic){.steps=400,.function=2,.dt=period/200,.duration=period/20});
 r=reduced_solve(&f);{const LabDynamicResult *d=r->dynamic;size_t end=d->steps-1,after=(size_t)(period/20/d->dt)+2;
  double e_after=d->kinetic[after]+d->strain[after],e_end=d->kinetic[end]+d->strain[end];
  printf("half-sine pulse: energy after the pulse %.6g J, at the end %.6g J, residual %.2e\n",e_after,e_end,d->energy_residual);
  REQUIRE(e_after>0&&fabs(e_end/e_after-1)<1e-6&&d->load_factor[end]==0);}
 lab_structural_result_destroy(r);
 /* 4. LAB 21 roundtrip; LAB 20 without dynamic records */
 {char dir[]="tmp/test-dynamics-project";char command[128];snprintf(command,sizeof command,"rm -rf %s",dir);REQUIRE(system(command)==0);
  REQUIRE(!lab_save(f.editor,dir).code);char path[160];snprintf(path,sizeof path,"%s/manifest",dir);FILE *file=fopen(path,"r");REQUIRE(file);
  {char line[32]={0};REQUIRE(fgets(line,sizeof line,file));fclose(file);REQUIRE(!strcmp(line,"LAB 21\n"));}
  LabEditor *loaded=lab_editor_create();REQUIRE(loaded&&!lab_load(loaded,dir).code&&lab_structural_dynamic_count(lab_project(loaded))==1);
  const LabStructuralDynamic *a=lab_structural_dynamic_at(lab_project(f.editor),0),*b=lab_structural_dynamic_at(lab_project(loaded),0);
  REQUIRE(a->dt==b->dt&&a->steps==b->steps&&a->function==b->function&&a->duration==b->duration&&a->study==b->study);
  lab_editor_destroy(loaded);REQUIRE(system(command)==0);
  REQUIRE(!lab_apply(f.editor,&(LabCommand){.kind=LAB_DELETE_STRUCTURAL,.id=dyn}).code&&lab_structural_dynamic_count(lab_project(f.editor))==0);
  REQUIRE(!lab_save(f.editor,dir).code);
  {file=fopen(path,"r");char line[32]={0};REQUIRE(file&&fgets(line,sizeof line,file));fclose(file);REQUIRE(!strcmp(line,"LAB 20\n"));}
  REQUIRE(system(command)==0);}
 reduced_free(&f);
 /* 5. a solid T10 cantilever (consistent mass): the step load again doubles the static deflection */
 {ReducedFixture s=reduced_fixture(0,0,.2,.02,.02,0,0,.01);LabStructuralStudy st=*lab_structural_study(lab_project(s.editor),s.study);st.element_order=2;st.idealization=0;
  reduced_apply(s.editor,(LabCommand){.kind=LAB_SET_STRUCTURAL_STUDY,.id=s.study,.structural_study=st});
  reduced_apply(s.editor,(LabCommand){.kind=LAB_SET_STRUCTURAL_BC,.structural_bc={.study=s.study,.region=s.region,.selector=1,.axis=0,.coordinate=0,.mask=7,.tolerance=1e-9}});
  reduced_apply(s.editor,(LabCommand){.kind=LAB_SET_STRUCTURAL_LOAD,.structural_load={.study=s.study,.region=s.region,.selector=1,.axis=0,.coordinate=.2,.tolerance=1e-9,.type=6,.z=-100}});
  LabStructuralResult *q=reduced_solve(&s);double us=peak_magnitude(q);lab_structural_result_destroy(q);
  set_type(&s,1);q=reduced_solve(&s);double ts=1/q->frequencies[0];lab_structural_result_destroy(q);
  set_type(&s,4);set_dynamic(&s,0,(LabStructuralDynamic){.steps=150,.function=0,.dt=ts/100});q=reduced_solve(&s);
  printf("solid T10 step load: %zu DOFs, peak %.4f x static at %.3f T, energy residual %.2e\n",q->diagnostics.dofs,q->dynamic->peak_displacement/us,q->dynamic->peak_time/ts,q->dynamic->energy_residual);
  REQUIRE(q->dynamic->peak_displacement/us>1.9&&q->dynamic->peak_displacement/us<2.05&&q->dynamic->energy_residual<1e-6);
  lab_structural_result_destroy(q);reduced_free(&s);}
 puts("transient dynamics: step load amplification and timing, Rayleigh damping, pulse energy, record validation, LAB 21 and result roundtrips, solid T10 PASS");
 return 0;
}
