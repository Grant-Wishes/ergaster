/* Phase 23E-0.2: the PRODUCTION nonlinear driver solves its direct Newton systems with iterative refinement.
   lab_ldlt_solve_refined is redirected to a spy (the two driver files are compiled with the call renamed, see the Makefile): every call the driver makes is observed, its residual is measured once
   without refinement (steps = 0) and once as requested, then the real result is returned unchanged. The tangents are the
   real ones of the Phase 23D cantilever strip: S1 (0.971 Pcr, nearly singular, positive definite) and S2 (perfect strip
   beyond the critical load with continue_flagged, so Newton solves indefinite tangents on the unstable branch). */
#include "reduced_fixture.h"
#include "lab/nonlinear.h"
#include "lab/ldlt.h"
#include <stdlib.h>
typedef struct {unsigned calls,wrong_steps,worse,improved;double raw_max,refined_max,raw_sum,refined_sum;} Spy;
static Spy spy;
LabResult spy_lab_ldlt_solve_refined(const LabLdlt *f,const LabSparse *a,size_t nrhs,const double *rhs,double *x,unsigned steps,double *relative_residual){
 spy.calls++;if(steps!=2)spy.wrong_steps++;
 double *scratch=malloc(a->n*nrhs*sizeof *scratch);double raw=0;
 if(scratch){LabResult first=lab_ldlt_solve_refined(f,a,nrhs,rhs,scratch,0,&raw);if(first.code)raw=INFINITY;free(scratch);}else raw=INFINITY;
 double refined=0;LabResult status=lab_ldlt_solve_refined(f,a,nrhs,rhs,x,steps,&refined);
 if(relative_residual)*relative_residual=refined;
 if(!status.code){
  if(refined>raw*(1+1e-9)+1e-16)spy.worse++;
  if(refined<raw)spy.improved++;
  if(raw>spy.raw_max)spy.raw_max=raw;
  if(refined>spy.refined_max)spy.refined_max=refined;
  spy.raw_sum+=raw;spy.refined_sum+=refined;
 }
 return status;
}
static LabStructuralNonlinear configure(ReducedFixture *f,unsigned policy,double step){
 LabStructuralStudy s=*lab_structural_study(lab_project(f->editor),f->study);s.type=2;s.tolerance=1e-10;s.iterations=30000;reduced_apply(f->editor,(LabCommand){.kind=LAB_SET_STRUCTURAL_STUDY,.id=f->study,.structural_study=s});
 LabStructuralNonlinear n=lab_structural_nonlinear_defaults(f->study);n.geometric=1;n.initial_step=step;n.maximum_step=step;n.force_tolerance=1e-7;n.displacement_tolerance=1e-8;n.solver=LAB_NONLINEAR_SOLVER_DIRECT;n.stability_policy=policy;
 reduced_apply(f->editor,(LabCommand){.kind=LAB_SET_STRUCTURAL_NONLINEAR,.structural_nonlinear=n});return n;
}
static ReducedFixture strip(double fx,double fz){
 ReducedFixture f=reduced_fixture(2,0,10,1,.1,0,0,10.0/16);
 LabStructuralMaterial mat=*lab_structural_material(lab_project(f.editor),f.material);mat.young=1.2e6;mat.poisson=0;reduced_apply(f.editor,(LabCommand){.kind=LAB_SET_STRUCTURAL_MATERIAL,.id=f.material,.structural_material=mat});
 LabId support=reduced_bc(&f,0,0,63),load=reduced_load(&f,6,fx,0,fz);
 reduced_apply(f.editor,(LabCommand){.kind=LAB_SET_STRUCTURAL_BOUNDARY,.structural_boundary={.source=load,.kind=1,.ox=10,.zone=.1,.provenance="Dead remote end force"}});
 reduced_apply(f.editor,(LabCommand){.kind=LAB_SET_STRUCTURAL_BOUNDARY,.structural_boundary={.source=support,.kind=3,.zone=.1,.provenance="Fixed strip root"}});
 return f;
}
static void run(const char *name,double fx,double fz,unsigned policy,bool expect_unstable){
 ReducedFixture f=strip(fx,fz);configure(&f,policy,.1);
 memset(&spy,0,sizeof spy);
 LabStructuralResult *r=NULL;LabResult st=lab_structural_solve_observed(lab_project(f.editor),f.cad,f.study,NULL,NULL,NULL,NULL,NULL,NULL,&r);REQUIRE(!st.code&&r&&r->nonlinear);
 const LabNonlinearResult *h=r->nonlinear;unsigned indefinite=0,newton=0;double recorded_max=0;
 for(size_t i=0;i<h->increment_count;i++){
  const LabNonlinearIncrement *v=h->increments+i;newton+=v->iterations;
  if(v->accepted&&v->negative)indefinite++;
  if(v->linear_residual>recorded_max)recorded_max=v->linear_residual;
 }
 printf("%-34s newton iterations %3u, refined solves %3u, steps always 2: %s, residual raw max %.3e -> refined max %.3e (mean %.2e -> %.2e), improved %u, worsened %u; accepted indefinite increments %u; driver-recorded max %.3e\n",
        name,newton,spy.calls,spy.wrong_steps?"NO":"yes",spy.raw_max,spy.refined_max,spy.calls?spy.raw_sum/spy.calls:0,spy.calls?spy.refined_sum/spy.calls:0,spy.improved,spy.worse,indefinite,recorded_max);
 REQUIRE(spy.calls>0&&spy.calls<=newton);                                  /* at most one refined solve per Newton iteration of an accepted or rejected increment */
 REQUIRE(spy.wrong_steps==0);                                               /* the driver always asks for two refinement steps */
 REQUIRE(spy.worse==0);                                                     /* refinement never degrades a solve */
 REQUIRE(spy.refined_max<=spy.raw_max&&recorded_max<=spy.refined_max*(1+1e-9)+1e-300);  /* what the driver records is the refined residual */
 if(expect_unstable)REQUIRE(h->unstable_increments>0&&indefinite>0);
 lab_structural_result_destroy(r);reduced_free(&f);
}
int main(void){
 run("S1 0.971 Pcr, Fz 1e-3 (definite)",-2.4,1e-3,LAB_STABILITY_POLICY_STOP_AT_CRITICAL,false);
 run("S2 1.62 Pcr perfect (indefinite)",-4,0,LAB_STABILITY_POLICY_CONTINUE_FLAGGED,true);
 run("S3 1.62 Pcr imperfect, Fz 1e-3",-4,1e-3,LAB_STABILITY_POLICY_STOP_AT_CRITICAL,false);
 puts("production LDLT solves use iterative refinement (2 steps) on definite and indefinite tangents: PASS");return 0;
}
