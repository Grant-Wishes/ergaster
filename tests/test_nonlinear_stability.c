/* Phase 23D-B5: inertia-based stability of load-controlled shell equilibria on the 23D-0 cantilever strip
   (L=10, b=1, t=0.1, E=1.2e6, nu=0): S1 below the critical load, S2 perfect strip through the critical load
   (stop_at_critical and continue_flagged), S3 imperfect strip through the critical load with the direct solver. */
#include "reduced_fixture.h"
#include "lab/nonlinear.h"
#include "lab/platform.h"
static LabStructuralNonlinear configure_budget(ReducedFixture *f,unsigned solver,unsigned policy,double tolerance,double initial,double maximum,unsigned budget_mb){
 LabStructuralStudy s=*lab_structural_study(lab_project(f->editor),f->study);s.type=2;s.tolerance=1e-10;s.iterations=30000;reduced_apply(f->editor,(LabCommand){.kind=LAB_SET_STRUCTURAL_STUDY,.id=f->study,.structural_study=s});
 LabStructuralNonlinear n=lab_structural_nonlinear_defaults(f->study);n.geometric=1;n.initial_step=initial;n.maximum_step=maximum;n.force_tolerance=1e-7;n.displacement_tolerance=1e-8;n.solver=solver;n.stability_policy=policy;n.direct_memory_mb=budget_mb;if(tolerance>0)n.critical_tolerance=tolerance;
 reduced_apply(f->editor,(LabCommand){.kind=LAB_SET_STRUCTURAL_NONLINEAR,.structural_nonlinear=n});return n;
}
static LabStructuralNonlinear configure(ReducedFixture *f,unsigned solver,unsigned policy,double tolerance,double initial,double maximum){return configure_budget(f,solver,policy,tolerance,initial,maximum,0);}
static ReducedFixture strip(unsigned divisions,double fx,double fz){
 ReducedFixture f=reduced_fixture(2,0,10,1,.1,0,0,10.0/divisions);
 LabStructuralMaterial mat=*lab_structural_material(lab_project(f.editor),f.material);mat.young=1.2e6;mat.poisson=0;reduced_apply(f.editor,(LabCommand){.kind=LAB_SET_STRUCTURAL_MATERIAL,.id=f.material,.structural_material=mat});
 LabId support=reduced_bc(&f,0,0,63),load=reduced_load(&f,6,fx,0,fz);
 reduced_apply(f.editor,(LabCommand){.kind=LAB_SET_STRUCTURAL_BOUNDARY,.structural_boundary={.source=load,.kind=1,.ox=10,.zone=.1,.provenance="Dead remote end force"}});
 reduced_apply(f.editor,(LabCommand){.kind=LAB_SET_STRUCTURAL_BOUNDARY,.structural_boundary={.source=support,.kind=3,.zone=.1,.provenance="Fixed strip root"}});
 return f;
}
static LabStructuralResult *solve(ReducedFixture *f,LabResult *status){LabStructuralResult *r=NULL;*status=lab_structural_solve_observed(lab_project(f->editor),f->cad,f->study,NULL,NULL,NULL,NULL,NULL,NULL,&r);return r;}
static double linear_critical_load(void){
 ReducedFixture f=strip(16,-1,0);LabStructuralStudy s=*lab_structural_study(lab_project(f.editor),f.study);s.type=3;s.modes=2;s.tolerance=1e-10;s.iterations=30000;reduced_apply(f.editor,(LabCommand){.kind=LAB_SET_STRUCTURAL_STUDY,.id=f.study,.structural_study=s});
 LabStructuralResult *r=NULL;REQUIRE(!lab_structural_solve_compute(lab_project(f.editor),f.cad,f.study,NULL,NULL,LAB_COMPUTE_CPU,&r).code&&r);double p=r->reduced->factors[0];lab_structural_result_destroy(r);reduced_free(&f);return p;
}
static void table(const char *name,const LabStructuralResult *r){
 const LabNonlinearResult *h=r->nonlinear;printf("%s: solver %u (requested %u) inertia %s, %u accepted / %u rejected increments, unstable %u unknown %u, termination %u complete %d\n",name,h->solver,h->solver_requested,h->inertia_available?"yes":"no",h->accepted,h->rejected,h->unstable_increments,h->unknown_increments,h->termination,h->complete);
 for(size_t i=0;i<h->increment_count;i++){const LabNonlinearIncrement *v=h->increments+i;if(v->accepted)printf("   increment %2zu load %.6f n_neg %u %-8s min scaled pivot %.3e newton %u\n",i,v->load,v->negative,lab_equilibrium_stability_name(v->stability),v->minimum_scaled_pivot,v->iterations);}
 if(h->critical_found){const LabNonlinearCritical *c=&h->critical;printf("   bracket load [%.9g, %.9g] n_neg %u -> %u quasi-null %u probes %u unconverged %u relative width %.3e (tolerance %.1e %s)\n",c->load_lo,c->load_hi,c->negative_lo,c->negative_hi,c->quasi_null_hi,c->probes,c->unconverged_probes,c->relative_width,c->tolerance,c->tolerance_met?"met":"NOT met");}
}
int main(void){
 const double pcr_linear=linear_critical_load()*1,euler=3.14159265358979323846*3.14159265358979323846*100/400;
 printf("linear critical axial load (unit reference) %.9g, Euler %.9g\n",pcr_linear,euler);
 REQUIRE(fabs(pcr_linear/2.4712-1)<1e-4);
 /* S1: below the critical load, small lateral imperfection. */
 {ReducedFixture f=strip(16,-2.4,1e-3);configure(&f,LAB_NONLINEAR_SOLVER_AUTO,LAB_STABILITY_POLICY_STOP_AT_CRITICAL,0,.1,.1);LabResult st;LabStructuralResult *r=solve(&f,&st);REQUIRE(!st.code&&r);table("S1 (0.971 Pcr, Fz 1e-3)",r);
  const LabNonlinearResult *h=r->nonlinear;REQUIRE(h->solver==LAB_NONLINEAR_SOLVER_DIRECT&&h->inertia_available&&h->complete&&h->termination==LAB_NONLINEAR_TERMINATION_COMPLETE&&!h->critical_found);
  for(size_t i=0;i<h->increment_count;i++)if(h->increments[i].accepted)REQUIRE(h->increments[i].stability==LAB_STABILITY_STABLE&&h->increments[i].negative==0);
  REQUIRE(!h->unstable_increments&&!h->unknown_increments);lab_structural_result_destroy(r);reduced_free(&f);}
 /* S2: perfect strip, target 1.619 Pcr, stop_at_critical. */
 double lambda_lo=0,lambda_hi=0;
 {ReducedFixture f=strip(16,-4,0);configure(&f,LAB_NONLINEAR_SOLVER_AUTO,LAB_STABILITY_POLICY_STOP_AT_CRITICAL,0,.1,.1);LabResult st;LabStructuralResult *r=solve(&f,&st);REQUIRE(!st.code&&r);table("S2 stop_at_critical",r);printf("   status: %s\n",st.message);
  const LabNonlinearResult *h=r->nonlinear;const LabNonlinearCritical *c=&h->critical;
  REQUIRE(h->termination==LAB_NONLINEAR_TERMINATION_CRITICAL_POINT&&!h->complete&&h->critical_found&&c->negative_lo==0&&c->negative_hi==1&&c->tolerance_met&&h->inertia_changes==1);
  REQUIRE(strstr(st.message,"critical point")&&!strstr(st.message,"load path converged"));
  lambda_lo=c->load_lo;lambda_hi=c->load_hi;double p_lo=4*lambda_lo,p_hi=4*lambda_hi,mid=.5*(p_lo+p_hi);
  printf("   critical axial load in [%.6f, %.6f] (linear %.6f, Euler %.6f): midpoint deviation from linear %.4f %%, bracket contains the linear value: %s\n",p_lo,p_hi,pcr_linear,euler,100*(mid/pcr_linear-1),(p_lo<=pcr_linear&&pcr_linear<=p_hi)?"yes":"no");
  REQUIRE(fabs(mid/pcr_linear-1)<.01);
  const LabNonlinearIncrement *last=h->increments+h->increment_count-1;REQUIRE(last->accepted&&last->load<=lambda_lo+1e-12&&h->unstable_increments==0);
  /* The published fields are those of the last STABLE equilibrium (load factor lambda_lo), not of an unstable probe. */
  double applied=0,tip=0;unsigned tips=0;for(size_t i=0;i<lab_structural_node_count(r);i++){applied+=r->force[6*i];if(fabs(r->reduced->mesh.nodes[i].x-10)<1e-9){tip+=r->displacement[6*i];tips++;}}
  printf("   final fields: applied axial force %.9g (expected %.9g), tip shortening %.9g (P L / EA = %.9g), equilibrium %.2e\n",applied,-4*lambda_lo,-tip/tips,4*lambda_lo*10/(1.2e6*.1),r->diagnostics.equilibrium);
  REQUIRE(fabs(applied+4*lambda_lo)<1e-9&&fabs(-tip/tips/(4*lambda_lo*10/(1.2e6*.1))-1)<1e-4&&r->diagnostics.equilibrium<1e-6);
  lab_structural_result_destroy(r);reduced_free(&f);}
 /* S2 with continue_flagged: the increments beyond the bracket are UNSTABLE with one negative eigenvalue. */
 {ReducedFixture f=strip(16,-4,0);configure(&f,LAB_NONLINEAR_SOLVER_AUTO,LAB_STABILITY_POLICY_CONTINUE_FLAGGED,0,.1,.1);LabResult st;LabStructuralResult *r=solve(&f,&st);REQUIRE(!st.code&&r);table("S2 continue_flagged",r);
  const LabNonlinearResult *h=r->nonlinear;REQUIRE(h->critical_found&&h->unstable_increments>0&&h->termination==LAB_NONLINEAR_TERMINATION_COMPLETE&&h->complete&&h->inertia_changes==1);
  REQUIRE(fabs(h->critical.load_lo-lambda_lo)<1e-12&&fabs(h->critical.load_hi-lambda_hi)<1e-12);
  unsigned beyond=0;for(size_t i=0;i<h->increment_count;i++){const LabNonlinearIncrement *v=h->increments+i;if(!v->accepted)continue;if(v->load>h->critical.load_hi-1e-12){REQUIRE(v->stability==LAB_STABILITY_UNSTABLE&&v->negative==1);beyond++;}else REQUIRE(v->stability==LAB_STABILITY_STABLE);}
  REQUIRE(beyond==h->unstable_increments);lab_structural_result_destroy(r);reduced_free(&f);}
 /* S3: imperfect strip through the critical load: the cantilever post-buckling path is stable in load control. */
 {ReducedFixture f=strip(16,-4,1e-3);configure(&f,LAB_NONLINEAR_SOLVER_AUTO,LAB_STABILITY_POLICY_STOP_AT_CRITICAL,0,.1,.1);LabResult st;LabStructuralResult *r=solve(&f,&st);REQUIRE(!st.code&&r);table("S3 (imperfect, 1.619 Pcr)",r);
  const LabNonlinearResult *h=r->nonlinear;REQUIRE(h->complete&&h->termination==LAB_NONLINEAR_TERMINATION_COMPLETE&&!h->critical_found&&!h->unstable_increments&&!h->unknown_increments);
  const LabNonlinearIncrement *last=h->increments+h->increment_count-1;REQUIRE(last->load>.999999&&last->stability==LAB_STABILITY_STABLE);
  bool beyond=false;for(size_t i=0;i<h->increment_count;i++)if(h->increments[i].accepted&&h->increments[i].load>.6178*1.01)beyond=true;REQUIRE(beyond);
  lab_structural_result_destroy(r);reduced_free(&f);}
 /* S2 result: store / load roundtrip of a path that stopped at a critical point (LABNL003), partial results stay publishable. */
 {ReducedFixture f=strip(16,-4,0);configure(&f,LAB_NONLINEAR_SOLVER_AUTO,LAB_STABILITY_POLICY_STOP_AT_CRITICAL,0,.1,.1);LabResult st;LabStructuralResult *r=solve(&f,&st);REQUIRE(!st.code&&r&&!r->nonlinear->complete);
  char directory[]="tmp/nonlinear-stability-XXXXXX",path[256];REQUIRE(mkdtemp(directory));snprintf(path,sizeof path,"%s/result",directory);
  st=lab_structural_store(r,path);if(st.code)fprintf(stderr,"store: %s\n",st.message);REQUIRE(!st.code);LabStructuralResult *copy=NULL;st=lab_structural_load_result(path,&copy);if(st.code)fprintf(stderr,"load: %s\n",st.message);REQUIRE(!st.code&&copy);
  const LabNonlinearResult *a=r->nonlinear,*b=copy->nonlinear;
  REQUIRE(b->termination==a->termination&&!b->complete&&b->critical_found&&b->solver==a->solver&&b->inertia_changes==a->inertia_changes&&b->accepted==a->accepted&&b->increment_count==a->increment_count);
  REQUIRE(b->critical.load_lo==a->critical.load_lo&&b->critical.load_hi==a->critical.load_hi&&b->critical.negative_hi==a->critical.negative_hi&&b->critical.probes==a->critical.probes&&b->critical.tolerance_met==a->critical.tolerance_met);
  for(size_t i=0;i<a->increment_count;i++)REQUIRE(b->increments[i].stability==a->increments[i].stability&&b->increments[i].negative==a->increments[i].negative&&b->increments[i].minimum_scaled_pivot==a->increments[i].minimum_scaled_pivot);
  puts("S2 critical-point result stored and reloaded (LABNL003): identical bracket, inertia and increments");
  lab_structural_result_destroy(copy);lab_structural_result_destroy(r);reduced_free(&f);}
 /* The memory budget (1 MiB < the 1.5 MiB envelope of a 16x16 plate): auto falls back to MINRES (no inertia, stated),
    an explicit direct request fails with the estimate. */
 for(unsigned mode=0;mode<2;mode++){
  ReducedFixture f=reduced_fixture(2,0,1,1,.01,0,0,1.0/16);
  LabStructuralMaterial mat=*lab_structural_material(lab_project(f.editor),f.material);mat.young=2e8;mat.poisson=.316;reduced_apply(f.editor,(LabCommand){.kind=LAB_SET_STRUCTURAL_MATERIAL,.id=f.material,.structural_material=mat});
  reduced_bc(&f,0,0,1|4|8|16);reduced_bc(&f,0,1,1|4|8|16);reduced_bc(&f,1,-.5,2|4|8|16);reduced_bc(&f,1,.5,2|4|8|16);
  reduced_apply(f.editor,(LabCommand){.kind=LAB_SET_STRUCTURAL_LOAD,.structural_load={.study=f.study,.region=f.region,.selector=2,.tolerance=1e-9,.type=1,.z=13.49*2}});
  configure_budget(&f,mode?LAB_NONLINEAR_SOLVER_DIRECT:LAB_NONLINEAR_SOLVER_AUTO,LAB_STABILITY_POLICY_STOP_AT_CRITICAL,0,1,1,1);LabResult st;LabStructuralResult *r=solve(&f,&st);
  if(!mode){
   REQUIRE(!st.code&&r);const LabNonlinearResult *h=r->nonlinear;printf("budget 1 MiB, auto: solver %u inertia %d, direct estimate %zu bytes, note \"%s\"\n",h->solver,h->inertia_available,h->direct_bytes,h->solver_note);
   REQUIRE(h->solver==LAB_NONLINEAR_SOLVER_ITERATIVE&&!h->inertia_available&&h->direct_bytes>(1u<<20)&&strstr(h->solver_note,"direct LDLT unavailable")&&h->complete&&h->unknown_increments==h->accepted&&!h->unstable_increments);
   for(size_t i=0;i<h->increment_count;i++)if(h->increments[i].accepted)REQUIRE(h->increments[i].stability==LAB_STABILITY_UNKNOWN);
   lab_structural_result_destroy(r);
  }else{printf("budget 1 MiB, direct requested: code %d \"%s\"\n",st.code,st.message);REQUIRE(st.code==LAB_OOM&&!r&&strstr(st.message,"direct LDLT envelope needs"));}
  reduced_free(&f);
 }
 /* Phase 23E-0: the vocabulary of how a run ended. Only COMPLETE and CRITICAL_POINT can accompany a result; the others name an error. */
 REQUIRE(!strcmp(lab_nonlinear_termination_name(LAB_NONLINEAR_TERMINATION_COMPLETE),"COMPLETE")&&!strcmp(lab_nonlinear_termination_name(LAB_NONLINEAR_TERMINATION_CRITICAL_POINT),"CRITICAL_POINT"));
 REQUIRE(!strcmp(lab_nonlinear_termination_name(LAB_NONLINEAR_TERMINATION_STEP_TOO_SMALL),"STEP_TOO_SMALL")&&!strcmp(lab_nonlinear_termination_name(99),"UNKNOWN"));
 REQUIRE(!strcmp(lab_nonlinear_termination_for_code(LAB_NONLINEAR_STEP_TOO_SMALL),"STEP_TOO_SMALL")&&!strcmp(lab_nonlinear_termination_for_code(LAB_NONLINEAR_MAX_ITERATIONS),"MAX_ITERATIONS")&&!strcmp(lab_nonlinear_termination_for_code(LAB_NONLINEAR_NONCONVERGENCE),"NO_CONVERGENCE"));
 REQUIRE(!lab_nonlinear_termination_for_code(LAB_OK)&&!lab_nonlinear_termination_for_code(LAB_CANCELLED)&&!lab_nonlinear_termination_for_code(LAB_FEM_SINGULAR));
 puts("nonlinear shell stability (S1 stable, S2 critical point bracket, S3 stable post-buckling, memory budget, stored critical-point result): PASS");return 0;
}
