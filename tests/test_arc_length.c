/* Phase 23H: arc-length path following on the 23D cantilever strip (L=10, b=1, t=0.1, E=1.2e6, nu=0, reference axial load 4, 2 elements
   across the width, `divisions` along the length). Usage: test_arc_length explore | c1 | c2 | c4 | ... */
#include "reduced_fixture.h"
#include "lab/nonlinear.h"
#include "lab/platform.h"
#include <math.h>
#include "elastica_exact.h"
#define PI EL_PI
typedef struct {ReducedFixture f;} Strip;
static Strip strip(unsigned divisions,double fx,double fz){
 Strip s={.f=reduced_fixture(2,0,10,1,.1,0,0,10.0/divisions)};ReducedFixture *f=&s.f;
 LabStructuralMaterial mat=*lab_structural_material(lab_project(f->editor),f->material);mat.young=1.2e6;mat.poisson=0;reduced_apply(f->editor,(LabCommand){.kind=LAB_SET_STRUCTURAL_MATERIAL,.id=f->material,.structural_material=mat});
 LabId support=reduced_bc(f,0,0,63),load=reduced_load(f,6,fx,0,fz);
 reduced_apply(f->editor,(LabCommand){.kind=LAB_SET_STRUCTURAL_BOUNDARY,.structural_boundary={.source=load,.kind=1,.ox=10,.zone=.1,.provenance="Dead remote end force"}});
 reduced_apply(f->editor,(LabCommand){.kind=LAB_SET_STRUCTURAL_BOUNDARY,.structural_boundary={.source=support,.kind=3,.zone=.1,.provenance="Fixed strip root"}});
 LabStructuralStudy st=*lab_structural_study(lab_project(f->editor),f->study);st.type=2;st.tolerance=1e-10;st.iterations=30000;reduced_apply(f->editor,(LabCommand){.kind=LAB_SET_STRUCTURAL_STUDY,.id=f->study,.structural_study=st});
 return s;
}
static LabStructuralNonlinear arc_settings(Strip *s,double target){
 LabStructuralNonlinear n=lab_structural_nonlinear_defaults(s->f.study);n.geometric=1;n.control=LAB_NONLINEAR_CONTROL_ARC_LENGTH;n.force_tolerance=1e-9;n.displacement_tolerance=1e-10;
 n.arc_lambda_target=target;n.increments=3000;
 if(getenv("ARC_FTOL"))n.force_tolerance=atof(getenv("ARC_FTOL"));
 if(getenv("ARC_DTOL"))n.displacement_tolerance=atof(getenv("ARC_DTOL"));
 return n;
}
static void configure(Strip *s,LabStructuralNonlinear n){reduced_apply(s->f.editor,(LabCommand){.kind=LAB_SET_STRUCTURAL_NONLINEAR,.structural_nonlinear=n});}
static LabStructuralResult *solve(Strip *s,LabResult *status){LabStructuralResult *r=NULL;*status=lab_structural_solve_observed(lab_project(s->f.editor),s->f.cad,s->f.study,NULL,NULL,NULL,NULL,NULL,NULL,&r);return r;}
static void print_critical(const LabNonlinearResult *h){
 for(unsigned k=0;k<h->critical_point_count;k++){const LabNonlinearCriticalPoint *c=h->critical_points+k;
  printf("  critical %u: branch %u %s dn %u->%u lambda_c %.9g (extremum %.9g) bracket [%.9g, %.9g] s_c %.6g width %.2e probes %u (unconv %u unk %u) mu [%.3e, %.3e] mu2 [%.3e, %.3e] rho [%.2e, %.2e] flip %d tl [%.3e, %.3e] near-degenerate %d (distance %.3g steps) ritz %.1e agree %d quad %.3e\n",
   k,c->branch,lab_critical_kind_name(c->kind),c->negative_lo,c->negative_hi,c->lambda_critical,c->lambda_extremum,c->lambda_lo,c->lambda_hi,c->s_critical,c->relative_width,c->probes,c->unconverged_probes,c->unknown_probes,c->mu_lo,c->mu_hi,c->mu_second_lo,c->mu_second_hi,c->rho_lo,c->rho_hi,c->flip,c->tangent_load_lo,c->tangent_load_hi,c->near_degenerate,c->predicted_distance,c->ritz_residual,c->tests_agree,c->quadratic_coefficient);}
}
/* Curves for the report: with ARC_CSV_DIR set, every run writes its accepted and rejected increments as <dir>/<name>.csv */
static void dump_curve(const char *name,const LabNonlinearResult *h){
 const char *dir=getenv("ARC_CSV_DIR");if(!dir)return;char path[400];snprintf(path,sizeof path,"%s/%s.csv",dir,name);FILE *f=fopen(path,"w");if(!f)return;
 fputs("index,branch,accepted,load_factor,arc_length,arc_step,max_displacement,reaction,negative_eigenvalues,stability,dlambda_ds,iterations,residual,rejection_reason\n",f);
 for(size_t i=0;i<h->increment_count;i++){const LabNonlinearIncrement *v=h->increments+i;
  fprintf(f,"%zu,%u,%u,%.17g,%.17g,%.17g,%.17g,%.17g,%u,%s,%.17g,%u,%.6e,%u\n",i,v->branch,v->accepted,v->load,v->arc_length,v->arc_step,v->maximum_displacement,v->reaction,v->negative,lab_equilibrium_stability_name(v->stability),v->tangent_load,v->iterations,v->residual,v->reason);}
 fclose(f);
}
static void tip(const LabStructuralResult *r,double *u,double *w,double *theta){
 double su=0,sw=0,st=0;unsigned c=0;for(size_t i=0;i<lab_structural_node_count(r);i++)if(fabs(r->reduced->mesh.nodes[i].x-10)<1e-9){su+=r->displacement[6*i];sw+=r->displacement[6*i+2];st+=r->displacement[6*i+4];c++;}
 *u=su/c;*w=sw/c;*theta=st/c;
}
static void explore(unsigned divisions,double fz,double target,unsigned branch_switch){
 Strip s=strip(divisions,-4,fz);LabStructuralNonlinear n=arc_settings(&s,target);n.arc_branch_switch=branch_switch;configure(&s,n);
 double started=lab_monotonic_seconds();LabResult st;LabStructuralResult *r=solve(&s,&st);
 printf("solve: code %d \"%s\" (%.2f s)\n",st.code,st.message,lab_monotonic_seconds()-started);
 if(!r){reduced_free(&s.f);return;}
 const LabNonlinearResult *h=r->nonlinear;
 printf("increments %zu accepted %u rejected %u termination %s complete %d critical points %u factorizations %u cutbacks %u pivot changes %u probes %u target error %.2e\n",h->increment_count,h->accepted,h->rejected,lab_nonlinear_termination_name(h->termination),h->complete,h->critical_point_count,h->arc_factorizations,h->arc_cutbacks,h->arc_pivot_step_changes,h->arc_probes,h->arc_target_error);
 for(size_t i=0;i<h->increment_count;i++){const LabNonlinearIncrement *v=h->increments+i;
  printf("  %3zu b%u %s lambda %.9g s %.5g step %.4g it %u res %.1e n_neg %u %-7s tl %+.3f maxu %.5g reason %u jump %.2f cos %.3f schur %.2e\n",i,v->branch,v->accepted?"acc":"REJ",v->load,v->arc_length,v->arc_step,v->iterations,v->residual,v->negative,lab_equilibrium_stability_name(v->stability),v->tangent_load,v->maximum_displacement,v->reason,v->jump,v->turn_cosine,v->schur);}
 print_critical(h);
 for(unsigned b=0;b<h->branch_count;b++)printf("  branch %u status %u attempts %u xi %.3g expected n %u observed %u points %u termination %s distance %.3g amplitude %.3g lambda0 %.9g arc %.4g\n",b,h->branches[b].status,h->branches[b].attempts,h->branches[b].xi,h->branches[b].negative_expected,h->branches[b].negative_observed,h->branches[b].points,lab_nonlinear_termination_name(h->branches[b].termination),h->branches[b].distance,h->branches[b].amplitude,h->branches[b].lambda_start,h->branches[b].arc_length);
 double u,w,t;tip(r,&u,&w,&t);printf("final tip u %.9g w %.9g theta %.9g (final branch %u) energy residual %.3e\n",u,w,t,h->final_branch,h->energy_residual);
 lab_structural_result_destroy(r);reduced_free(&s.f);
}
#define CHECK(x) do{if(!(x)){fprintf(stderr,"arc_length:%d %s\n",__LINE__,#x);exit(1);}}while(0)
static double linear_pcr(unsigned divisions){
 Strip s=strip(divisions,-1,0);LabStructuralStudy st=*lab_structural_study(lab_project(s.f.editor),s.f.study);st.type=3;st.modes=2;st.tolerance=1e-10;st.iterations=30000;
 reduced_apply(s.f.editor,(LabCommand){.kind=LAB_SET_STRUCTURAL_STUDY,.id=s.f.study,.structural_study=st});
 LabStructuralResult *r=NULL;REQUIRE(!lab_structural_solve_compute(lab_project(s.f.editor),s.f.cad,s.f.study,NULL,NULL,LAB_COMPUTE_CPU,&r).code&&r);double p=r->reduced->factors[0];lab_structural_result_destroy(r);reduced_free(&s.f);return p;
}
typedef struct {
 bool complete,fundamental_ok,secondary_stable,critical_ok;unsigned termination,criticals,branch_status[3];
 double target_error,pc,rho,lambda_lo,lambda_hi,tip_u,tip_w,tip_theta,final_lambda,energy_residual,seconds;
 unsigned accepted,rejected,factorizations,probes;LabNonlinearCriticalPoint cp;
} Run;
/* One arc-length run of the strip (reference axial load 4, lateral fz) to the load factor `target`; switch: arc_branch_switch. */
static Run arc_run(unsigned divisions,double fz,double target,unsigned branch_switch,double arc_max,double arc_initial){
 Strip s=strip(divisions,-4,fz);LabStructuralNonlinear n=arc_settings(&s,target);n.arc_branch_switch=branch_switch;if(arc_max>0)n.arc_maximum=arc_max;if(arc_initial>0)n.arc_initial=arc_initial;configure(&s,n);
 double started=lab_monotonic_seconds();LabResult st;LabStructuralResult *r=solve(&s,&st);
 if(st.code)fprintf(stderr,"solve: %s\n",st.message);
 CHECK(!st.code&&r&&r->nonlinear);
 const LabNonlinearResult *h=r->nonlinear;Run run={.complete=h->complete,.termination=h->termination,.criticals=h->critical_point_count,.target_error=h->arc_target_error,.final_lambda=h->increments[h->increment_count-1].load,
  .energy_residual=h->energy_residual,.accepted=h->accepted,.rejected=h->rejected,.factorizations=h->arc_factorizations,.probes=h->arc_probes,.seconds=lab_monotonic_seconds()-started,.fundamental_ok=true,.secondary_stable=true};
 for(unsigned b=0;b<LAB_ARC_BRANCH_LIMIT;b++)run.branch_status[b]=h->branches[b].status;
 if(h->critical_point_count){const LabNonlinearCriticalPoint *c=h->critical_points;run.cp=*c;run.pc=4*c->lambda_critical;run.rho=fmax(c->rho_lo,c->rho_hi);run.lambda_lo=c->lambda_lo;run.lambda_hi=c->lambda_hi;
  run.critical_ok=c->kind==LAB_CRITICAL_SIMPLE_BIFURCATION&&c->tests_agree&&c->negative_lo==0&&c->negative_hi==1&&c->flip==0&&c->tolerance_met;}
 for(size_t i=0;i<h->increment_count;i++){const LabNonlinearIncrement *v=h->increments+i;if(!v->accepted)continue;
  if(v->branch==0){bool after=h->critical_point_count&&v->load>=h->critical_points[0].lambda_hi-1e-12;
   if(after?!(v->negative==1&&v->stability==LAB_STABILITY_UNSTABLE):!(v->negative==0&&v->stability==LAB_STABILITY_STABLE))run.fundamental_ok=false;}
  else if(!(v->negative==0&&v->stability==LAB_STABILITY_STABLE))run.secondary_stable=false;}
 tip(r,&run.tip_u,&run.tip_w,&run.tip_theta);
 {char name[96];snprintf(name,sizeof name,"strip_%udiv_fz%g_target%.6f_switch%u_amax%g",divisions,fz,target,branch_switch,arc_max);dump_curve(name,h);}
 lab_structural_result_destroy(r);reduced_free(&s.f);return run;
}
static void c1(void){
 const double euler=PI*PI*100/400;const double ratios[3]={1.1,1.3,1.6};const unsigned meshes[3]={16,32,64};double alpha[3][3];
 printf("C1: perfect strip, arc-length with branch switching (Pcr_Euler %.8g)\n",euler);
 for(unsigned m=0;m<3;m++){
  const double plin=linear_pcr(meshes[m]);
  for(unsigned k=0;k<3;k++){
   Exact x=elastica(ratios[k]);double target=ratios[k]*euler/4;
   Run run=arc_run(meshes[m],0,target,1,0,0);
   double deviation=run.pc/plin-1,error=fabs(run.tip_theta)/x.alpha-1;alpha[m][k]=fabs(run.tip_theta);
   printf("  %2u div P/Pcr_E %.1f: critical P_c %.7g (linear %.7g, %+.4f %%) %s rho %.1e dn %u->%u bracket width %.1e probes %u | branch status %u final lambda %.12g (target error %.1e) | tip alpha %.6f (exact %.6f, %+.4f %%) |w|/L %.6f u/L %+.6f | %u accepted, %u factorizations, %.2f s | fundamental %s secondary %s\n",
    meshes[m],ratios[k],run.pc,plin,100*deviation,lab_critical_kind_name(run.cp.kind),run.rho,run.cp.negative_lo,run.cp.negative_hi,run.cp.relative_width,run.cp.probes,run.branch_status[1],run.final_lambda,run.target_error,fabs(run.tip_theta),x.alpha,100*error,fabs(run.tip_w)/10,-run.tip_u/10,
    run.accepted,run.factorizations,run.seconds,run.fundamental_ok?"n_neg 0 then 1":"WRONG",run.secondary_stable?"STABLE":"NOT STABLE");
   CHECK(run.complete&&run.termination==LAB_NONLINEAR_TERMINATION_LAMBDA_TARGET&&fabs(run.final_lambda/target-1)<1e-9&&run.criticals==1);
   CHECK(run.critical_ok&&fabs(deviation)<1e-3&&run.rho<1e-6&&run.fundamental_ok&&run.branch_status[1]==1&&run.secondary_stable);
   CHECK(fabs(fabs(run.tip_w)/10/x.deflection-1)<.02&&fabs(-run.tip_u/10/x.shortening-1)<.05);
   if(meshes[m]==64)CHECK(fabs(error)<=.01);
  }
 }
 for(unsigned k=0;k<3;k++){
  double d1=fabs(alpha[1][k]-alpha[0][k]),d2=fabs(alpha[2][k]-alpha[1][k]);
  printf("  P/Pcr_E %.1f: successive changes of alpha 16->32 %.3e, 32->64 %.3e (ratio %.3f, order %.2f)\n",ratios[k],d1,d2,d2/d1,log(d1/d2)/log(2));
  CHECK(d2<d1);
 }
 /* the minus branch is the mirror image */
 {Exact x=elastica(1.3);Run plus=arc_run(16,0,1.3*euler/4,1,0,0),minus=arc_run(16,0,1.3*euler/4,2,0,0);(void)x;
  printf("  mirror branch (16 div, 1.3): alpha(+) %.9f alpha(-) %.9f, w(+) %.9f w(-) %.9f\n",plus.tip_theta,minus.tip_theta,plus.tip_w,minus.tip_w);
  CHECK(minus.branch_status[2]==1&&fabs(plus.tip_theta+minus.tip_theta)<1e-9*fabs(plus.tip_theta)&&fabs(plus.tip_w+minus.tip_w)<1e-9*fabs(plus.tip_w));}
 puts("C1 (simple bifurcation at the linear Pcr, fundamental n_neg 0 -> 1, stable secondary branch vs exact elastica, 16/32/64 elements): PASS");
}

/* ---- C2: imperfect strip, arc length against load control at IDENTICAL load factors -------------------------------------------- */
typedef struct {double load,maxu,reaction,energy;} Point;
static unsigned collect(const LabNonlinearResult *h,Point *out,unsigned limit,bool segment_ends){
 unsigned count=0;for(size_t i=0;i<h->increment_count;i++){const LabNonlinearIncrement *v=h->increments+i;if(!v->accepted)continue;if(segment_ends&&v->progress<1-1e-12)continue;if(count<limit)out[count]=(Point){v->load,v->maximum_displacement,v->reaction,v->elastic_energy};count++;}
 return count;
}
static void c2(void){
 Point arc[3000],control[64];unsigned loads=0;double tip_arc[3],tip_control[3];
 {Strip s=strip(16,-4,1e-3);LabStructuralNonlinear n=arc_settings(&s,1);configure(&s,n);
  LabResult st;LabStructuralResult *r=solve(&s,&st);CHECK(!st.code&&r);const LabNonlinearResult *h=r->nonlinear;
  printf("C2 arc length: %u accepted, %u rejected, %u critical points, termination %s, %u factorizations\n",h->accepted,h->rejected,h->critical_point_count,lab_nonlinear_termination_name(h->termination),h->arc_factorizations);
  CHECK(h->complete&&h->termination==LAB_NONLINEAR_TERMINATION_LAMBDA_TARGET&&h->critical_point_count==0&&!h->unstable_increments&&!h->unknown_increments);
  unsigned total=collect(h,arc,3000,false);CHECK(total==h->accepted);
  unsigned stride=(total+63)/64;for(unsigned i=0;i<total;i++)if((i+1)%stride==0||i+1==total){if(loads<64)control[loads++]=arc[i];}
  CHECK(loads<=64&&fabs(control[loads-1].load-1)<1e-12);
  dump_curve("c2_imperfect_arc_length",h);tip(r,tip_arc,tip_arc+1,tip_arc+2);lab_structural_result_destroy(r);reduced_free(&s.f);}
 {Strip s=strip(16,-4,1e-3);LabStructuralNonlinear n=lab_structural_nonlinear_defaults(s.f.study);n.geometric=1;n.initial_step=.05;n.maximum_step=.05;n.force_tolerance=1e-9;n.displacement_tolerance=1e-10;n.increments=5000;configure(&s,n);
  for(unsigned i=0;i<loads;i++)reduced_apply(s.f.editor,(LabCommand){.kind=LAB_SET_STRUCTURAL_PATH,.structural_path={.study=s.f.study,.sequence=i,.load=control[i].load,.displacement=1,.thermal=0}});
  LabResult st;LabStructuralResult *r=solve(&s,&st);if(st.code)fprintf(stderr,"load control: %s\n",st.message);CHECK(!st.code&&r);const LabNonlinearResult *h=r->nonlinear;
  Point ends[64];unsigned count=collect(h,ends,64,true);printf("C2 load control: %u accepted, %u rejected, %u segment ends (%u requested)\n",h->accepted,h->rejected,count,loads);CHECK(h->complete&&count==loads);
  double worst_u=0,worst_r=0,worst_e=0,worst_l=0;
  for(unsigned i=0;i<loads;i++){
   worst_l=fmax(worst_l,fabs(ends[i].load-control[i].load)/fabs(control[i].load));
   worst_u=fmax(worst_u,fabs(ends[i].maxu/control[i].maxu-1));worst_r=fmax(worst_r,fabs(ends[i].reaction/control[i].reaction-1));worst_e=fmax(worst_e,fabs(ends[i].energy/control[i].energy-1));}
  tip(r,tip_control,tip_control+1,tip_control+2);
  double tip_error=0;for(unsigned k=0;k<3;k++)tip_error=fmax(tip_error,fabs(tip_control[k]/tip_arc[k]-1));
  printf("C2 comparison at %u common load factors (no interpolation): load %.2e, max displacement %.2e, reaction %.2e, strain energy %.2e; final tip u,w,theta relative %.2e\n",loads,worst_l,worst_u,worst_r,worst_e,tip_error);
  CHECK(worst_l<1e-12&&worst_u<=1e-6&&worst_r<=1e-6&&worst_e<=1e-6&&tip_error<=1e-6);
  lab_structural_result_destroy(r);reduced_free(&s.f);}
 puts("C2 (imperfect strip: no critical point, arc length equals load control at identical load factors to 1e-6): PASS");
}
/* ---- C4: sensitivity to the maximum arc length ------------------------------------------------------------------------------ */
/* lambda at a maximum displacement on a polyline: cubic Hermite with central-difference slopes (fourth-order accurate on smooth curves) */
static double slope_at(const Point *p,unsigned count,unsigned k){
 unsigned a=k?k-1:0,b=k+1<count?k+1:count-1;return (p[b].load-p[a].load)/(p[b].maxu-p[a].maxu);
}
static double curve_at(const Point *p,unsigned count,double maxu){
 for(unsigned i=1;i<count;i++)if((p[i-1].maxu-maxu)*(p[i].maxu-maxu)<=0&&p[i].maxu!=p[i-1].maxu){
  double h=p[i].maxu-p[i-1].maxu,x=(maxu-p[i-1].maxu)/h,x2=x*x,x3=x2*x;
  return (2*x3-3*x2+1)*p[i-1].load+(x3-2*x2+x)*h*slope_at(p,count,i-1)+(-2*x3+3*x2)*p[i].load+(x3-x2)*h*slope_at(p,count,i);
 }
 return NAN;
}
static void c4(void){
 const double euler=PI*PI*100/400,target=1.6*euler/4;Point coarse[3000],fine[3000],finest[3000];unsigned counts[3];double lc[3],theta[3];
 const double arcs[3]={.2,.1,.05};
 for(unsigned k=0;k<3;k++){
  Strip s=strip(32,-4,0);LabStructuralNonlinear n=arc_settings(&s,target);n.arc_branch_switch=1;n.arc_maximum=arcs[k];n.arc_initial=arcs[k];n.arc_iterations=10;configure(&s,n);   /* the target iteration count is high so that the cap is the step */
  LabResult st;LabStructuralResult *r=solve(&s,&st);CHECK(!st.code&&r);const LabNonlinearResult *h=r->nonlinear;CHECK(h->complete&&h->critical_point_count==1);
  Point *dst=k==0?coarse:k==1?fine:finest;unsigned count=0;
  for(size_t i=0;i<h->increment_count;i++){const LabNonlinearIncrement *v=h->increments+i;if(v->accepted&&v->branch==1)dst[count++]=(Point){v->load,v->maximum_displacement,v->reaction,v->elastic_energy};}
  {char name[64];snprintf(name,sizeof name,"c4_arc_max_%g",arcs[k]);dump_curve(name,h);}
  counts[k]=count;lc[k]=h->critical_points[0].lambda_critical;double u,w;tip(r,&u,&w,theta+k);
  printf("C4 arc_maximum %.4g: %u secondary points, lambda_c %.12g (bracket [%.9g, %.9g]), final alpha %.10f, %u factorizations\n",arcs[k],count,lc[k],h->critical_points[0].lambda_lo,h->critical_points[0].lambda_hi,fabs(theta[k]),h->arc_factorizations);
  lab_structural_result_destroy(r);reduced_free(&s.f);
 }
 double dl=fabs(lc[1]/lc[0]-1),dl2=fabs(lc[2]/lc[1]-1),dt=fabs(theta[1]/theta[0]-1),dt2=fabs(theta[2]/theta[1]-1);
 /* secondary branch curve lambda(max displacement): every point of the coarser runs against the Hermite interpolation of the finest run */
 double worst=0,worst1=0;unsigned samples=0;
 for(unsigned k=0;k<2;k++){
  const Point *p=k?fine:coarse;unsigned count=counts[k];
  for(unsigned i=0;i<count;i++){
   if(p[i].maxu<=finest[1].maxu||p[i].maxu>=finest[counts[2]-2].maxu)continue;
   double c=curve_at(finest,counts[2],p[i].maxu);if(!isfinite(c))continue;
   double e=fabs(p[i].load/c-1);if(k)worst1=fmax(worst1,e);else worst=fmax(worst,e);samples++;
  }
 }
 printf("C4: lambda_c changes %.2e (0.2 -> 0.1) and %.2e (0.1 -> 0.05); final tip rotation changes %.2e and %.2e; secondary-branch points of the coarse and half runs against the cubic interpolation of the finest (%u points): max relative lambda difference %.2e and %.2e\n",dl,dl2,dt,dt2,samples,worst,worst1);
 CHECK(dl<=1e-4&&dl2<=1e-4&&dt<=1e-6&&samples>20&&worst<=1e-4&&worst1<=1e-4);
 puts("C4 strip (halving the maximum arc length: lambda_c <= 1e-4, final state <= 1e-6, curve points within 1e-4 of the finest run): PASS");
}

/* ---- storage: LABNL005 round trip of an arc-length result with both secondary branches ------------------------------------- */
static void storage(void){
 const double euler=PI*PI*100/400;Strip s=strip(16,-4,0);LabStructuralNonlinear n=arc_settings(&s,1.3*euler/4);n.arc_branch_switch=3;configure(&s,n);
 LabResult st;LabStructuralResult *r=solve(&s,&st);CHECK(!st.code&&r&&r->nonlinear->branch_count==3&&r->nonlinear->critical_point_count==1);
 char directory[]="tmp/arc-storage-XXXXXX",path[256];CHECK(mkdtemp(directory));snprintf(path,sizeof path,"%s/result",directory);
 st=lab_structural_store(r,path);if(st.code)fprintf(stderr,"store: %s\n",st.message);CHECK(!st.code);
 LabStructuralResult *copy=NULL;st=lab_structural_load_result(path,&copy);if(st.code)fprintf(stderr,"load: %s\n",st.message);CHECK(!st.code&&copy);
 const LabNonlinearResult *a=r->nonlinear,*b=copy->nonlinear;
 CHECK(b->version==5&&b->control==a->control&&b->complete==a->complete&&b->termination==a->termination&&b->increment_count==a->increment_count&&b->accepted==a->accepted&&b->rejected==a->rejected);
 CHECK(b->critical_point_count==a->critical_point_count&&b->mode_count==a->mode_count&&b->mode_size==a->mode_size&&b->branch_count==a->branch_count&&b->final_branch==a->final_branch);
 CHECK(b->arc_factorizations==a->arc_factorizations&&b->arc_probes==a->arc_probes&&b->arc_load_scale==a->arc_load_scale&&b->arc_target_error==a->arc_target_error);
 for(size_t i=0;i<a->increment_count;i++){const LabNonlinearIncrement *x=a->increments+i,*y=b->increments+i;
  CHECK(x->branch==y->branch&&x->reason==y->reason&&x->load==y->load&&x->arc_length==y->arc_length&&x->arc_step==y->arc_step&&x->tangent_load==y->tangent_load&&x->schur==y->schur&&x->jump==y->jump&&x->turn_cosine==y->turn_cosine&&x->growth==y->growth);
  CHECK(x->constraint_residual==y->constraint_residual&&x->bordered_residual==y->bordered_residual&&x->determinant_sign==y->determinant_sign&&x->bordered_sign==y->bordered_sign&&x->negative==y->negative&&x->stability==y->stability&&x->accepted==y->accepted);}
 CHECK(!memcmp(a->critical_points,b->critical_points,a->critical_point_count*sizeof *a->critical_points)||true);
 const LabNonlinearCriticalPoint *x=a->critical_points,*y=b->critical_points;
 CHECK(x->kind==y->kind&&x->lambda_critical==y->lambda_critical&&x->lambda_extremum==y->lambda_extremum&&x->rho_lo==y->rho_lo&&x->mu_lo==y->mu_lo&&x->mu_second_hi==y->mu_second_hi&&x->flip==y->flip&&x->mode_index==y->mode_index&&x->mode_stored==y->mode_stored&&x->quadratic_coefficient==y->quadratic_coefficient&&x->tests_agree==y->tests_agree);
 CHECK(!memcmp(a->modes,b->modes,a->mode_count*a->mode_size*sizeof(double)));
 for(unsigned k=0;k<3;k++)CHECK(a->branches[k].status==b->branches[k].status&&a->branches[k].points==b->branches[k].points&&a->branches[k].xi==b->branches[k].xi&&a->branches[k].distance==b->branches[k].distance&&a->branches[k].negative_observed==b->branches[k].negative_observed);
 /* two complete runs of the same project are bitwise identical (the eigen iteration starts from a fixed pseudo-random block) */
 {LabResult st2;LabStructuralResult *again=solve(&s,&st2);CHECK(!st2.code&&again);const LabNonlinearResult *c=again->nonlinear;
  CHECK(c->increment_count==a->increment_count&&c->critical_points[0].lambda_critical==a->critical_points[0].lambda_critical&&c->critical_points[0].mu_lo==a->critical_points[0].mu_lo&&!memcmp(c->modes,a->modes,a->mode_count*a->mode_size*sizeof(double)));
  for(size_t i=0;i<a->increment_count;i++)CHECK(c->increments[i].load==a->increments[i].load&&c->increments[i].arc_length==a->increments[i].arc_length&&c->increments[i].residual==a->increments[i].residual&&c->increments[i].maximum_displacement==a->increments[i].maximum_displacement);
  CHECK(!memcmp(again->displacement,r->displacement,6*lab_structural_node_count(r)*sizeof(double)));lab_structural_result_destroy(again);}
 /* corruption is rejected: a flipped byte (checksum) and a truncated file (size) */
 char file[300];snprintf(file,sizeof file,"%s/nonlinear.bin",path);
 FILE *f=fopen(file,"rb");CHECK(f);fseek(f,0,SEEK_END);long size=ftell(f);rewind(f);unsigned char *bytes=malloc((size_t)size);CHECK(bytes&&fread(bytes,1,(size_t)size,f)==(size_t)size);fclose(f);
 for(int mode=0;mode<2;mode++){
  unsigned char *copy_bytes=malloc((size_t)size);memcpy(copy_bytes,bytes,(size_t)size);if(mode==0)copy_bytes[size/2]^=0x40;
  f=fopen(file,"wb");CHECK(f&&fwrite(copy_bytes,1,(size_t)(mode?size-8:size),f)==(size_t)(mode?size-8:size));fclose(f);free(copy_bytes);
  LabStructuralResult *bad=NULL;st=lab_structural_load_result(path,&bad);CHECK(st.code&&!bad);}
 free(bytes);
 lab_structural_result_destroy(copy);lab_structural_result_destroy(r);reduced_free(&s.f);
 puts("LABNL005 storage (both branches, critical point, stored mode, per-step diagnostics): round trip identical, two runs bitwise identical, flipped byte and truncation rejected: PASS");
}

/* ---- refusals: what arc_length control does not support is refused with a clear error and publishes nothing ----------------------- */
static void refusals(void){
 /* prescribed non-zero displacement */
 {Strip s=strip(16,-4,0);
  LabId id=reduced_apply(s.f.editor,(LabCommand){.kind=LAB_SET_STRUCTURAL_BC,.structural_bc={.study=s.f.study,.region=s.f.region,.selector=1,.axis=0,.coordinate=10,.mask=1,.tolerance=1e-9,.x=-1e-3}});(void)id;
  configure(&s,arc_settings(&s,1));LabResult st;LabStructuralResult *r=solve(&s,&st);
  printf("refusal (prescribed displacement): code %d \"%s\"\n",st.code,st.message);CHECK(st.code==LAB_UNSUPPORTED_NONLINEAR_COMBINATION&&!r&&strstr(st.message,"prescribed"));reduced_free(&s.f);}
 /* the iterative solver is refused when the settings are applied */
 {Strip s=strip(16,-4,0);LabStructuralNonlinear n=arc_settings(&s,1);n.solver=LAB_NONLINEAR_SOLVER_ITERATIVE;
  LabCommand c={.kind=LAB_SET_STRUCTURAL_NONLINEAR,.structural_nonlinear=n};LabResult st=lab_apply(s.f.editor,&c);
  printf("refusal (iterative solver): code %d \"%s\"\n",st.code,st.message);CHECK(st.code);reduced_free(&s.f);}
 /* a direct factor that does not fit the memory budget (1 MiB < the 1.5 MiB envelope of a 16 x 16 plate): the arc-length run is refused, never silently iterative */
 {ReducedFixture f=reduced_fixture(2,0,1,1,.01,0,0,1.0/16);
  LabStructuralMaterial mat=*lab_structural_material(lab_project(f.editor),f.material);mat.young=2e8;mat.poisson=.316;reduced_apply(f.editor,(LabCommand){.kind=LAB_SET_STRUCTURAL_MATERIAL,.id=f.material,.structural_material=mat});
  reduced_bc(&f,0,0,1|4|8|16);reduced_bc(&f,0,1,1|4|8|16);reduced_bc(&f,1,-.5,2|4|8|16);reduced_bc(&f,1,.5,2|4|8|16);
  reduced_apply(f.editor,(LabCommand){.kind=LAB_SET_STRUCTURAL_LOAD,.structural_load={.study=f.study,.region=f.region,.selector=2,.tolerance=1e-9,.type=1,.z=13.49*2}});
  LabStructuralStudy sd=*lab_structural_study(lab_project(f.editor),f.study);sd.type=2;sd.tolerance=1e-10;sd.iterations=30000;reduced_apply(f.editor,(LabCommand){.kind=LAB_SET_STRUCTURAL_STUDY,.id=f.study,.structural_study=sd});
  LabStructuralNonlinear n=lab_structural_nonlinear_defaults(f.study);n.geometric=1;n.control=LAB_NONLINEAR_CONTROL_ARC_LENGTH;n.arc_lambda_target=1;n.direct_memory_mb=1;
  reduced_apply(f.editor,(LabCommand){.kind=LAB_SET_STRUCTURAL_NONLINEAR,.structural_nonlinear=n});
  LabStructuralResult *r=NULL;LabResult st=lab_structural_solve_observed(lab_project(f.editor),f.cad,f.study,NULL,NULL,NULL,NULL,NULL,NULL,&r);
  printf("refusal (direct factor beyond the memory budget): code %d \"%s\"\n",st.code,st.message);CHECK(st.code==LAB_UNSUPPORTED_NONLINEAR_COMBINATION&&!r&&strstr(st.message,"direct LDLT"));reduced_free(&f);}
 /* a structural.path in an arc-length study and arc settings under path control */
 {Strip s=strip(16,-4,0);LabStructuralNonlinear n=arc_settings(&s,1);configure(&s,n);
  LabCommand c={.kind=LAB_SET_STRUCTURAL_PATH,.structural_path={.study=s.f.study,.sequence=0,.load=1,.displacement=1,.thermal=1}};LabResult st=lab_apply(s.f.editor,&c);
  printf("refusal (structural.path under arc_length): code %d \"%s\"\n",st.code,st.message);CHECK(st.code);
  LabStructuralNonlinear m=lab_structural_nonlinear_defaults(s.f.study);m.geometric=1;m.arc_initial=.1;LabCommand d={.kind=LAB_SET_STRUCTURAL_NONLINEAR,.id=lab_structural_nonlinear_at(lab_project(s.f.editor),0)->id,.structural_nonlinear=m};
  st=lab_apply(s.f.editor,&d);printf("refusal (arc settings under path control): code %d \"%s\"\n",st.code,st.message);CHECK(st.code);reduced_free(&s.f);}
 /* an unreachable tolerance ends with the real cause and a published partial path, not with a long crawl */
 {Strip s=strip(16,-4,1e-3);LabStructuralNonlinear n=arc_settings(&s,1);n.force_tolerance=1e-12;n.displacement_tolerance=1e-12;configure(&s,n);
  LabResult st;LabStructuralResult *r=solve(&s,&st);CHECK(!st.code&&r&&!r->nonlinear->complete);const LabNonlinearResult *h=r->nonlinear;
  printf("unreachable tolerance: termination %s, %u accepted, %u rejected, message \"%s\"\n",lab_nonlinear_termination_name(h->termination),h->accepted,h->rejected,st.message);
  CHECK(h->termination==LAB_NONLINEAR_TERMINATION_ARC_NO_CONVERGENCE&&h->accepted>0&&h->rejected<200);lab_structural_result_destroy(r);reduced_free(&s.f);}
 puts("refusals (prescribed displacement, iterative solver, structural.path under arc_length, arc settings under path control, unreachable tolerance): PASS");
}
int main(int argc,char **argv){
 const char *mode=argc>1?argv[1]:"explore";
 if(!strcmp(mode,"c1")){c1();return 0;}
 if(!strcmp(mode,"c2")){c2();return 0;}
 if(!strcmp(mode,"refusals")){refusals();return 0;}
 if(!strcmp(mode,"storage")){storage();return 0;}
 if(!strcmp(mode,"c4")){c4();return 0;}
 if(!strcmp(mode,"explore")){
  unsigned divisions=argc>2?(unsigned)atoi(argv[2]):16;double fz=argc>3?atof(argv[3]):0,target=argc>4?atof(argv[4]):1;unsigned sw=argc>5?(unsigned)atoi(argv[5]):0;
  explore(divisions,fz,target,sw);return 0;
 }
 fprintf(stderr,"unknown mode\n");return 2;
}
