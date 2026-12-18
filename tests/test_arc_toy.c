/* Phase 23H: algorithm tests of the arc-length driver on small SYNTHETIC systems with closed-form solutions (no shell element, no mesh).
   The driver (nonlinear_arc.c) reaches the structure only through the lab_nl_* functions of nonlinear_driver.h; here they are implemented
   by the toy systems below, so the REAL driver code (corrector, tangent, continuity of the sign, bisection, Hermite, eigenpairs,
   classification, branch switching, target hit) runs unchanged on:
     A  shallow von Mises truss under a vertical load: snap-through, two limit points (closed form),
     B  the same truss loaded through a soft spring: the controlled displacement turns back (snap-back), same limit loads,
     C  rigid link with a rotational spring under a dead axial load: symmetric pitchfork at lambda_c = k_theta / L, secondary branch
        lambda(theta) = k_theta theta / (L sin theta) in closed form.
   These are tests of the algorithm, NOT of the literature gate C3 (which needs the shell and the published data). */
#include "../src/structural/nonlinear_driver.h"
#include "internal.h"
#include "lab/platform.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#define CHECK(x) do{if(!(x)){fprintf(stderr,"arc_toy:%d %s\n",__LINE__,#x);exit(1);}}while(0)
#define LAMBDA_NONPOSITIVE_CODE LAB_NONLINEAR_TERMINATION_LAMBDA_NONPOSITIVE
#define MAX_CRITICAL_POINTS_CODE LAB_NONLINEAR_TERMINATION_MAX_CRITICAL_POINTS
#define MAX_DISPLACEMENT_CODE LAB_NONLINEAR_TERMINATION_MAX_DISPLACEMENT
#define MAX_STEPS_CODE LAB_NONLINEAR_TERMINATION_MAX_STEPS
#define MAX_PATH_LENGTH_CODE LAB_NONLINEAR_TERMINATION_MAX_PATH_LENGTH
enum {TOY_TRUSS,TOY_SPRING,TOY_PITCHFORK,TOY_DOUBLE,TOY_TRANSCRITICAL};
static struct {int kind;double a,h,EA,k,kt,kt2,soft,L,cubic;unsigned calls,singular_at,fail_from,fail_to;}toy;   /* cubic: coefficient of the cubic term of the transcritical system; singular_at: the assembly call (1-based) that returns an exactly singular tangent (fault injection) */   /* truss: half span a, rise h, axial stiffness EA, series spring k; pitchfork: stiffness k (axial), kt (rotational), link length L */
/* ---- closed forms ---------------------------------------------------------------------------------------------------------- */
static double bar(double w,double *length){double L=hypot(toy.a,toy.h-w);if(length)*length=L;return L;}
static double truss_force(double w){double L=bar(w,NULL),L0=hypot(toy.a,toy.h);return -2*toy.EA*(L-L0)*(toy.h-w)/(L0*L);}
static double truss_tangent(double w){double L=bar(w,NULL),L0=hypot(toy.a,toy.h);return 2*toy.EA/L0*(1-L0/L+L0*(toy.h-w)*(toy.h-w)/(L*L*L));}
static double truss_energy(double w){double L=bar(w,NULL),L0=hypot(toy.a,toy.h);return toy.EA*(L-L0)*(L-L0)/L0;}
/* ---- the driver hooks ------------------------------------------------------------------------------------------------------ */
LabResult lab_nl_assemble(Nonlinear *n,double thermal){
 (void)thermal;LabStructuralResult *r=n->result;double *u=r->displacement,*f=n->internal;LabSparse *k=n->matrix;toy.calls++;
 memset(k->value,0,k->nnz*sizeof(double));memset(f,0,k->n*sizeof(double));
 #define K(i,j) k->value[k->row[i]+(j)]
 if(toy.kind==TOY_TRUSS){f[0]=truss_force(u[0]);K(0,0)=truss_tangent(u[0]);r->diagnostics.strain_energy=truss_energy(u[0]);}
 else if(toy.kind==TOY_SPRING){
  double w=u[0],v=u[1],s=toy.k*(v-w);f[0]=truss_force(w)-s;f[1]=s;K(0,0)=truss_tangent(w)+toy.k;K(0,1)=K(1,0)=-toy.k;K(1,1)=toy.k;
  r->diagnostics.strain_energy=truss_energy(w)+.5*toy.k*(v-w)*(v-w);
 }else if(toy.kind==TOY_TRANSCRITICAL){
  /* the pitchfork link with a cubic term in the rotational energy: f_theta = -k e L sin(theta) + kt theta + cubic theta^2, secondary branch lambda = (kt + cubic theta) theta / (L sin theta) */
  double d=u[0],th=u[3],e=d-toy.L*(1-cos(th)),s=sin(th),c=cos(th);
  f[0]=toy.k*e;f[3]=-toy.k*e*toy.L*s+toy.kt*th+toy.cubic*th*th;K(0,0)=toy.k;K(0,3)=K(3,0)=-toy.k*toy.L*s;K(3,3)=toy.k*toy.L*toy.L*s*s-toy.k*e*toy.L*c+toy.kt+2*toy.cubic*th;
  r->diagnostics.strain_energy=.5*toy.k*e*e+.5*toy.kt*th*th+toy.cubic*th*th*th/3;
 }else if(toy.kind==TOY_DOUBLE){
  /* two identical links sharing the end shortening: a double eigenvalue at lambda_c = 2 kt / L (DOF 0: shortening, DOF 3 and 4: rotations) */
  double d=u[0],t1=u[3],t2=u[4],e=d-.5*toy.L*(2-cos(t1)-cos(t2));
  const double kt2=toy.kt2>0?toy.kt2:toy.kt;   /* kt2 = 0: two identical links (a double eigenvalue) */
  f[0]=toy.k*e;f[3]=-toy.k*e*.5*toy.L*sin(t1)+toy.kt*t1;f[4]=-toy.k*e*.5*toy.L*sin(t2)+kt2*t2;
  K(0,0)=toy.k;K(0,3)=K(3,0)=-toy.k*.5*toy.L*sin(t1);K(0,4)=K(4,0)=-toy.k*.5*toy.L*sin(t2);
  K(3,3)=toy.k*.25*toy.L*toy.L*sin(t1)*sin(t1)-toy.k*e*.5*toy.L*cos(t1)+toy.kt;K(4,4)=toy.k*.25*toy.L*toy.L*sin(t2)*sin(t2)-toy.k*e*.5*toy.L*cos(t2)+kt2;
  K(3,4)=K(4,3)=toy.k*.25*toy.L*toy.L*sin(t1)*sin(t2);
  if(toy.soft>0){f[1]=toy.soft*u[1];f[2]=toy.soft*u[2];K(1,1)=K(2,2)=toy.soft;}   /* soft decoupled DOFs (like the drilling rotations of a shell) that occupy the Ritz block */
  r->diagnostics.strain_energy=.5*toy.k*e*e+.5*toy.kt*t1*t1+.5*kt2*t2*t2;
 }else{
  double d=u[0],th=u[3],e=d-toy.L*(1-cos(th)),s=sin(th),c=cos(th);   /* DOF 0: end shortening, DOF 3: rotation */
  f[0]=toy.k*e;f[3]=-toy.k*e*toy.L*s+toy.kt*th;K(0,0)=toy.k;K(0,3)=K(3,0)=-toy.k*toy.L*s;K(3,3)=toy.k*toy.L*toy.L*s*s-toy.k*e*toy.L*c+toy.kt;
  r->diagnostics.strain_energy=.5*toy.k*e*e+.5*toy.kt*th*th;
 }
 #undef K
 if(toy.fail_from&&toy.calls>=toy.fail_from&&toy.calls<=toy.fail_to&&(toy.calls-toy.fail_from)%2==0)return lab_result(LAB_FEM_BAD_ELEMENT,0,"injected element failure");
 if(toy.singular_at&&toy.calls==toy.singular_at)memset(k->value,0,k->nnz*sizeof(double));   /* fault injection: an exactly singular tangent */
 return lab_result(LAB_OK,0,"toy assembled");
}
double lab_nl_residual(Nonlinear *n,double load){
 double value=0;for(size_t i=0;i<n->matrix->n;i++){n->rhs[i]=n->fixed[i]?0:load*n->result->force[i]-n->internal[i];value=hypot(value,n->rhs[i]);}
 return value/fmax(n->force_scale,1e-20);
}
double lab_nl_displacement_norm(const Nonlinear *n,const double *v){double s=0;for(size_t i=0;i<n->matrix->n;i++)s=hypot(s,v[i]*(i%6>=3?n->length:1));return s;}
void lab_nl_classify(Nonlinear *n,LabNonlinearIncrement *record,LabLdltInertia *inertia){
 *inertia=(LabLdltInertia){.state=LAB_LDLT_OK,.index=SIZE_MAX};record->stability=LAB_STABILITY_UNKNOWN;
 LabResult st=lab_ldlt_factor(n->factor,n->matrix,0,inertia);if(st.code){inertia->state=LAB_LDLT_NONFINITE;return;}
 record->negative=(unsigned)inertia->negative;record->quasi_null=(unsigned)inertia->quasi_null;record->minimum_scaled_pivot=isfinite(inertia->minimum_scaled_pivot)?inertia->minimum_scaled_pivot:0;
 if(inertia->state==LAB_LDLT_OK)record->stability=inertia->negative?LAB_STABILITY_UNSTABLE:LAB_STABILITY_STABLE;
}
void lab_nl_commit(Nonlinear *n,LabNonlinearIncrement *record,double advance){
 LabStructuralResult *r=n->result;LabNonlinearResult *h=r->nonlinear;(void)advance;size_t count=n->matrix->n;double maximum=0;
 for(size_t i=0;i<count;i++){double external=n->fixed[i]?n->internal[i]:record->load*r->force[i];h->external_work+=.5*(external+n->old_force[i])*(r->displacement[i]-n->previous[i]);n->old_force[i]=external;r->reaction[i]=n->internal[i]-record->load*r->force[i];}
 for(size_t i=0;i<count;i++)maximum=fmax(maximum,fabs(r->displacement[i]));
 memcpy(n->previous,r->displacement,count*sizeof(double));record->accepted=1;h->accepted++;record->maximum_displacement=maximum;record->elastic_energy=r->diagnostics.strain_energy;
 n->committed_load=record->load;
 if(record->stability==LAB_STABILITY_UNSTABLE)h->unstable_increments++;else if(record->stability==LAB_STABILITY_UNKNOWN)h->unknown_increments++;
 if(record->stability!=LAB_STABILITY_UNKNOWN){if(record->negative!=n->accepted_negative)h->inertia_changes++;n->accepted_negative=record->negative;}
}
LabResult lab_nl_assemble_stability(Nonlinear *n,double thermal){return lab_nl_assemble(n,thermal);}   /* Phase 25A: the toy systems are elastic, the stability tangent is the tangent */
LabResult lab_nl_restore(Nonlinear *n){
 memcpy(n->result->displacement,n->previous,n->matrix->n*sizeof(double));LabResult st=lab_nl_assemble(n,0);return st;
}
bool lab_nonlinear_termination_complete(unsigned value){return value==LAB_NONLINEAR_TERMINATION_COMPLETE||(value>=LAB_NONLINEAR_TERMINATION_LAMBDA_TARGET&&value<=LAB_NONLINEAR_TERMINATION_MAX_CRITICAL_POINTS);}
const char *lab_nonlinear_termination_name(unsigned value){static const char *const names[]={"COMPLETE","CRITICAL_POINT","STEP_TOO_SMALL","MAX_ITERATIONS","NO_CONVERGENCE","LAMBDA_TARGET","MAX_DISPLACEMENT","MAX_STEPS","MAX_PATH_LENGTH","LAMBDA_NONPOSITIVE","MAX_CRITICAL_POINTS","ARC_STEP_TOO_SMALL","ARC_NO_CONVERGENCE","ARC_CAPACITY"};return value<14?names[value]:"UNKNOWN";}
/* ---- harness --------------------------------------------------------------------------------------------------------------- */
typedef struct {LabStructuralResult *r;Nonlinear n;LabNonlinearResult *h;LabSparse k;unsigned char fixed[6];LabArcOutcome outcome;LabResult status;}Run;
static Run *run_toy(int kind,unsigned free_mask,const double *force,LabStructuralNonlinear settings){
 Run *run=calloc(1,sizeof *run);CHECK(run);toy.kind=kind;toy.calls=0;
 run->r=calloc(1,sizeof *run->r);run->h=calloc(1,sizeof *run->h);CHECK(run->r&&run->h);run->r->nonlinear=run->h;
 const size_t n=6;run->k=(LabSparse){.n=n,.nnz=n*n,.row=calloc(n+1,sizeof(size_t)),.col=calloc(n*n,sizeof(uint32_t)),.value=calloc(n*n,sizeof(double)),.diagonal=calloc(n,sizeof(double))};
 for(size_t i=0;i<n;i++){run->k.row[i+1]=(i+1)*n;for(size_t j=0;j<n;j++)run->k.col[i*n+j]=(uint32_t)j;run->fixed[i]=!(free_mask>>i&1);}
 run->r->displacement=calloc(n,sizeof(double));run->r->reaction=calloc(n,sizeof(double));run->r->force=calloc(n,sizeof(double));memcpy(run->r->force,force,n*sizeof(double));
 Nonlinear *s=&run->n;*s=(Nonlinear){.result=run->r,.settings=settings,.matrix=&run->k,.fixed=run->fixed,.direct=true,.nodes=1,.length=1,.components=6};
 double *block=calloc(n*9,sizeof(double));CHECK(block);   /* prescribed, previous, internal, rhs, correction, base, old_force (+ slope, appended by the driver) */
 s->prescribed=block;s->previous=block+n;s->internal=block+2*n;s->rhs=block+3*n;s->correction=block+4*n;s->base=block+5*n;s->old_force=block+6*n;
 double fn=0;for(size_t i=0;i<n;i++)fn=hypot(fn,force[i]);s->force_scale=fn;
 LabLdltEstimate estimate;CHECK(!lab_ldlt_symbolic(&run->k,run->fixed,0,&s->symbolic,&estimate).code);CHECK(!lab_ldlt_create(s->symbolic,&s->factor).code);
 run->h->increments=calloc(settings.increments,sizeof *run->h->increments);CHECK(run->h->increments);
 run->status=lab_nl_arc_run(s,NULL,NULL,&run->outcome);
 run->h->termination=run->outcome.termination;
 return run;
}
LabResult lab_result(LabCode code,LabId id,const char *message){LabResult r={.code=code,.id=id};snprintf(r.message,sizeof r.message,"%s",message?message:"");return r;}
const char *lab_critical_kind_name(unsigned value){static const char *const names[]={"LIMIT_POINT","SIMPLE_BIFURCATION","MULTIPLE_BIFURCATION","INDETERMINATE"};return value<4?names[value]:"UNKNOWN";}
static LabStructuralNonlinear settings(double target,double initial,double maximum){
 LabStructuralNonlinear n={.study=1,.iterations=30,.increments=1000,.line_search=1,.initial_step=.1,.minimum_step=1e-5,.maximum_step=.25,.force_tolerance=1e-7,.displacement_tolerance=1e-8,.solver=LAB_NONLINEAR_SOLVER_AUTO,.critical_tolerance=1e-3,.direct_memory_mb=1024};n.geometric=1;n.control=LAB_NONLINEAR_CONTROL_ARC_LENGTH;n.force_tolerance=1e-11;n.displacement_tolerance=1e-12;n.increments=2000;
 n.arc_lambda_target=target;n.arc_initial=initial;n.arc_maximum=maximum;n.arc_allow_negative=1;return n;
}
static double limit_load(double lo,double hi){   /* root of the closed-form tangent in (lo, hi) by bisection, then the load */
 double a=lo,b=hi;for(int i=0;i<200;i++){double m=.5*(a+b);if((truss_tangent(a)>0)==(truss_tangent(m)>0))a=m;else b=m;}return truss_force(.5*(a+b));
}
static void listing(const Run *run,const char *name){
 const LabNonlinearResult *h=run->h;printf("%s: %zu increments (%u accepted, %u rejected), termination %s, %u factorizations, %u probes\n",name,h->increment_count,h->accepted,h->rejected,lab_nonlinear_termination_name(h->termination),h->arc_factorizations,h->arc_probes);
 for(unsigned k=0;k<h->critical_point_count;k++){const LabNonlinearCriticalPoint *c=h->critical_points+k;
  printf("   critical %u: %s dn %u->%u lambda_c %.10g extremum %.10g bracket [%.10g, %.10g] rho [%.3g, %.3g] flip %d near-degenerate %d agree %d probes %u width %.1e\n",k,lab_critical_kind_name(c->kind),c->negative_lo,c->negative_hi,c->lambda_critical,c->lambda_extremum,c->lambda_lo,c->lambda_hi,c->rho_lo,c->rho_hi,c->flip,c->near_degenerate,c->tests_agree,c->probes,c->relative_width);}
}
static void destroy(Run *run){
 free(run->h->increments);free(run->h->modes);free(run->r->displacement);free(run->r->reaction);free(run->r->force);free(run->k.row);free(run->k.col);free(run->k.value);free(run->k.diagonal);
 lab_ldlt_destroy(run->n.factor);lab_ldlt_symbolic_destroy(run->n.symbolic);free(run->n.prescribed);free(run->h);free(run->r);free(run);
}
/* ---- A: snap-through ------------------------------------------------------------------------------------------------------ */
static void truss(void){
 toy.a=1;toy.h=.2;toy.EA=1;
 const double w1=toy.h*(1-sqrt(1./3)),w1b=toy.h*(1+sqrt(1./3));(void)w1;(void)w1b;
 /* locate the limit points of the closed form: K changes sign between 0 and h and between h and 2h */
 double wa=0,wb=0;
 {double prev=truss_tangent(0);
  for(double w=1e-4;w<2*toy.h;w+=1e-4){
   double now=truss_tangent(w);
   if(prev>0&&now<=0&&!wa)wa=w;
   if(prev<=0&&now>0&&wa&&!wb)wb=w;
   prev=now;
  }}
 CHECK(wa>0&&wb>wa);
 const double lmax=limit_load(wa-2e-4,wa+2e-4),lmin=limit_load(wb-2e-4,wb+2e-4);CHECK(lmax>0&&lmin<0);
 const double force[6]={1,0,0,0,0,0};
 Run *run=run_toy(TOY_TRUSS,1u,force,settings(2*lmax,.05,.25));
 CHECK(!run->status.code);
 listing(run,"A truss");
 printf("   closed form: lambda_max %.10g at w=%.6g, lambda_min %.10g at w=%.6g\n",lmax,wa,lmin,wb);
 const LabNonlinearResult *h=run->h;
 CHECK(run->outcome.termination==LAB_NONLINEAR_TERMINATION_LAMBDA_TARGET&&h->critical_point_count==2);
 const LabNonlinearCriticalPoint *c0=h->critical_points,*c1=h->critical_points+1;
 CHECK(c0->kind==LAB_CRITICAL_LIMIT_POINT&&c1->kind==LAB_CRITICAL_LIMIT_POINT&&c0->tests_agree&&c1->tests_agree);
 CHECK(c0->negative_lo==0&&c0->negative_hi==1&&c1->negative_lo==1&&c1->negative_hi==0&&c0->flip==1&&c1->flip==1);
 printf("   limit loads: extremum %.10g vs %.10g (%.2e), %.10g vs %.10g (%.2e); at the mu root %.10g, %.10g\n",c0->lambda_extremum,lmax,fabs(c0->lambda_extremum/lmax-1),c1->lambda_extremum,lmin,fabs(c1->lambda_extremum/lmin-1),c0->lambda_critical,c1->lambda_critical);
 CHECK(fabs(c0->lambda_extremum/lmax-1)<1e-7&&fabs(c1->lambda_extremum/lmin-1)<1e-7);
 /* n_neg 0 outside, 1 between the limit points; the load factor decreases on the unstable branch */
 unsigned unstable=0;double previous=-INFINITY;bool decreased=false;
 for(size_t i=0;i<h->increment_count;i++){const LabNonlinearIncrement *v=h->increments+i;if(!v->accepted)continue;
  if(v->negative==1)unstable++;
  if(v->load<previous-1e-12)decreased=true;
  previous=v->load;}
 CHECK(unstable>0&&decreased);
 destroy(run);
 puts("A (von Mises truss, snap-through: two LIMIT_POINT with n_neg 0 -> 1 -> 0, limit loads to 1e-7 of the closed form): PASS");
}
/* ---- B: snap-back --------------------------------------------------------------------------------------------------------- */
static void spring(void){
 toy.a=1;toy.h=.2;toy.EA=1;double kmin=1e300;for(double w=0;w<2*toy.h;w+=1e-4)kmin=fmin(kmin,truss_tangent(w));CHECK(kmin<0);
 toy.k=.5*fabs(kmin);   /* softer than the most negative tangent: the controlled displacement v turns back */
 double wa=0,wb=0;
 {double prev=truss_tangent(0);
  for(double w=1e-4;w<2*toy.h;w+=1e-4){
   double now=truss_tangent(w);
   if(prev>0&&now<=0&&!wa)wa=w;
   if(prev<=0&&now>0&&wa&&!wb)wb=w;
   prev=now;
  }}
 const double lmax=limit_load(wa-2e-4,wa+2e-4),lmin=limit_load(wb-2e-4,wb+2e-4);
 const double force[6]={0,1,0,0,0,0};
 Run *run=run_toy(TOY_SPRING,3u,force,settings(2*lmax,.05,.25));
 CHECK(!run->status.code);listing(run,"B truss + soft spring");
 const LabNonlinearResult *h=run->h;CHECK(run->outcome.termination==LAB_NONLINEAR_TERMINATION_LAMBDA_TARGET);
 /* The controlled displacement v (DOF 1, the largest displacement of the model) turns back while the path goes on: the maximum displacement of
    the accepted points decreases somewhere, and it does so where the load factor has a limit point on one side (the snap-back, not a fold of lambda alone). */
 unsigned backs=0;double last=-1;
 for(size_t i=0;i<h->increment_count;i++){const LabNonlinearIncrement *v=h->increments+i;if(!v->accepted)continue;if(v->maximum_displacement<last-1e-9)backs++;last=v->maximum_displacement;}
 printf("   the controlled displacement decreases at %u accepted steps\n",backs);
 CHECK(backs>0);
 CHECK(h->critical_point_count==2);
 const LabNonlinearCriticalPoint *c0=h->critical_points,*c1=h->critical_points+1;
 CHECK(c0->kind==LAB_CRITICAL_LIMIT_POINT&&c1->kind==LAB_CRITICAL_LIMIT_POINT&&c0->negative_lo==0&&c0->negative_hi==1&&c1->negative_lo==1&&c1->negative_hi==0);
 printf("   limit loads: %.10g vs %.10g (%.2e), %.10g vs %.10g (%.2e)\n",c0->lambda_extremum,lmax,fabs(c0->lambda_extremum/lmax-1),c1->lambda_extremum,lmin,fabs(c1->lambda_extremum/lmin-1));
 CHECK(fabs(c0->lambda_extremum/lmax-1)<1e-7&&fabs(c1->lambda_extremum/lmin-1)<1e-7);
 destroy(run);
 puts("B (snap-back through a soft spring: the controlled displacement turns back, the same two LIMIT_POINT, limit loads to 1e-7): PASS");
}
/* ---- C: symmetric pitchfork ------------------------------------------------------------------------------------------------ */
static void pitchfork(void){
 toy.k=100;toy.kt=1;toy.L=1;const double lambda_c=toy.kt/toy.L,force[6]={1,0,0,0,0,0};
 for(unsigned sign=1;sign<=2;sign++){
  LabStructuralNonlinear s=settings(2,.05,.1);s.arc_branch_switch=sign;s.arc_allow_negative=0;
  Run *run=run_toy(TOY_PITCHFORK,1u|8u,force,s);CHECK(!run->status.code);if(sign==1)listing(run,"C pitchfork");
  const LabNonlinearResult *h=run->h;CHECK(h->critical_point_count==1);const LabNonlinearCriticalPoint *c=h->critical_points;
  printf("   lambda_c %.12g (closed form %.12g, %+.2e) rho %.2e quad %.2e\n",c->lambda_critical,lambda_c,c->lambda_critical/lambda_c-1,fmax(c->rho_lo,c->rho_hi),c->quadratic_coefficient);
  CHECK(c->kind==LAB_CRITICAL_SIMPLE_BIFURCATION&&c->tests_agree&&c->negative_lo==0&&c->negative_hi==1&&c->flip==0&&fabs(c->lambda_critical/lambda_c-1)<1e-8);
  CHECK(h->branches[sign].status==1&&h->branches[sign].negative_observed==0);
  /* every secondary point lies on lambda = kt theta / (L sin theta); the rotation is recovered from the energy: U = (k e^2 + kt theta^2)/2 with e = lambda / k */
  unsigned points=0;double worst=0;
  for(size_t i=0;i<h->increment_count;i++){const LabNonlinearIncrement *v=h->increments+i;if(!v->accepted||v->branch!=sign)continue;
   double e=v->load/toy.k,energy=v->elastic_energy,theta2=2*(energy-.5*toy.k*e*e)/toy.kt,theta=sqrt(fmax(theta2,0));
   double exact=theta>1e-9?toy.kt*theta/(toy.L*sin(theta)):lambda_c;worst=fmax(worst,fabs(v->load/exact-1));points++;
   CHECK(v->negative==0&&v->stability==LAB_STABILITY_STABLE);}
  printf("   branch %u: %u points, worst relative distance to the closed-form branch %.2e\n",sign,points,worst);
  CHECK(points>10&&worst<1e-7);
  destroy(run);
 }
 puts("C (pitchfork: SIMPLE_BIFURCATION at lambda_c = kt/L to 1e-8, both secondary branches on lambda = kt theta/(L sin theta) to 1e-7, STABLE): PASS");
}
/* ---- D: a double eigenvalue is declared MULTIPLE and never switched ------------------------------------------------------------- */
static void cluster(void){
 toy.k=100;toy.kt=1;toy.kt2=0;toy.L=1;const double lambda_c=2*toy.kt/toy.L,force[6]={1,0,0,0,0,0};
 LabStructuralNonlinear s=settings(3,.05,.1);s.arc_branch_switch=3;s.arc_allow_negative=0;
 Run *run=run_toy(TOY_DOUBLE,1u|8u|16u,force,s);CHECK(!run->status.code);listing(run,"D double eigenvalue");
 const LabNonlinearResult *h=run->h;CHECK(h->critical_point_count==1);const LabNonlinearCriticalPoint *c=h->critical_points;
 CHECK(c->kind==LAB_CRITICAL_MULTIPLE_BIFURCATION&&c->negative_lo==0&&c->negative_hi==2&&fabs(c->lambda_critical/lambda_c-1)<1e-6);
 CHECK(h->branch_count==1&&h->branches[1].status==0&&h->branches[2].status==0);   /* no branch switch at a multiple bifurcation */
 destroy(run);
 puts("D (double eigenvalue: MULTIPLE_BIFURCATION with n_neg 0 -> 2 at the closed-form load, no branch switching): PASS");
}
/* ---- H: two crossings inside ONE step (two close, distinct modes): both are located and recorded --------------------------------------- */
static void two_crossings(void){
 toy.k=100;toy.kt=1;toy.kt2=1.04;toy.L=1;toy.singular_at=0;toy.fail_from=toy.fail_to=0;const double force[6]={1,0,0,0,0,0},l1=2*toy.kt/toy.L,l2=2*toy.kt2/toy.L;
 LabStructuralNonlinear s=settings(3,.1,.1);s.arc_allow_negative=0;s.arc_max_steps=100;
 Run *run=run_toy(TOY_DOUBLE,1u|8u|16u,force,s);CHECK(!run->status.code);listing(run,"H two modes 4 % apart");
 const LabNonlinearResult *h=run->h;CHECK(h->critical_point_count==2);
 const LabNonlinearCriticalPoint *c0=h->critical_points,*c1=h->critical_points+1;
 /* both lie in the same detecting step: the first is bracketed on n_neg 0 -> 1, the second from the upper end of the first on 1 -> 2 */
 CHECK(c0->negative_lo==0&&c0->negative_hi==1&&c1->negative_lo==1&&c1->negative_hi==2&&c0->index_hi==c1->index_hi);
 CHECK(fabs(c0->lambda_critical/l1-1)<1e-6&&fabs(c1->lambda_critical/l2-1)<1e-6&&c0->lambda_critical<c1->lambda_critical);
 CHECK(c0->kind!=LAB_CRITICAL_LIMIT_POINT&&c1->kind!=LAB_CRITICAL_LIMIT_POINT&&(c0->near_degenerate||c0->kind==LAB_CRITICAL_MULTIPLE_BIFURCATION));
 /* the committed history ends on n_neg = 2 without a gap */
 const LabNonlinearIncrement *last=h->increments+h->increment_count-1;CHECK(last->accepted&&last->negative==2);
 toy.kt2=0;destroy(run);
 puts("H (two crossings in one step: both critical points located at the closed-form loads 2 and 2.08, n_neg 0 -> 1 -> 2, the first flagged near-degenerate): PASS");
}
/* ---- I: a neighbour hidden behind soft modes and in another step: the cluster rule on consecutive critical points ------------------------- */
static void hidden_neighbour(void){
 toy.k=100;toy.kt=1;toy.kt2=1.04;toy.soft=1e-3;toy.L=1;toy.singular_at=0;toy.fail_from=toy.fail_to=0;const double force[6]={1,0,0,0,0,0};
 LabStructuralNonlinear s=settings(3,.01,.01);s.arc_allow_negative=0;s.arc_max_steps=1000;s.arc_branch_switch=1;
 Run *run=run_toy(TOY_DOUBLE,1u|2u|4u|8u|16u,force,s);CHECK(!run->status.code);listing(run,"I neighbour behind soft modes");
 const LabNonlinearResult *h=run->h;CHECK(h->critical_point_count==2);
 const LabNonlinearCriticalPoint *c0=h->critical_points,*c1=h->critical_points+1;
 printf("   first point: near-degenerate by its own eigenvalues? the estimate saw second eigenvalue %.3g (soft modes %.3g): flagged after the fact\n",c0->mu_second_lo,toy.soft);
 CHECK(c0->index_hi!=c1->index_hi);   /* really two different steps */
 CHECK(c0->kind==LAB_CRITICAL_MULTIPLE_BIFURCATION&&c1->kind==LAB_CRITICAL_MULTIPLE_BIFURCATION&&c0->near_degenerate&&c1->near_degenerate);
 CHECK(h->branches[1].status==0&&h->branch_count==1);   /* the requested branch switch was withdrawn */
 toy.kt2=0;toy.soft=0;destroy(run);
 puts("I (a close mode hidden behind soft modes and met in another step: both points become MULTIPLE (5 % window), the branch switch is withdrawn): PASS");
}
/* ---- E: transcritical bifurcation (asymmetric), branch switching with the orthogonalised direction ---------------------------------- */
static void transcritical(void){
 toy.k=100;toy.kt=1;toy.L=1;toy.cubic=.4;const double lambda_c=toy.kt/toy.L,force[6]={1,0,0,0,0,0};toy.singular_at=0;
 for(unsigned sign=1;sign<=2;sign++){
  LabStructuralNonlinear s=settings(2,.05,.05);s.arc_branch_switch=sign;s.arc_allow_negative=0;s.arc_max_steps=25;
  Run *run=run_toy(TOY_TRANSCRITICAL,1u|8u,force,s);CHECK(!run->status.code);
  const LabNonlinearResult *h=run->h;CHECK(h->critical_point_count>=1);const LabNonlinearCriticalPoint *c=h->critical_points;
  CHECK(c->kind==LAB_CRITICAL_SIMPLE_BIFURCATION&&fabs(c->lambda_critical/lambda_c-1)<1e-8&&c->branch==0);
  CHECK(h->branches[sign].status==1||h->branches[sign].status==2);
  unsigned points=0,unstable=0;double worst=0;
  for(size_t i=0;i<h->increment_count;i++){const LabNonlinearIncrement *v=h->increments+i;if(!v->accepted||v->branch!=sign)continue;
   /* theta from the energy is not signed: use the exact relation lambda(theta) = (kt + cubic theta) theta / (L sin theta) and the strain energy to find the theta of the branch side */
   double e=v->load/toy.k,u_energy=v->elastic_energy-.5*toy.k*e*e;   /* kt theta^2/2 + cubic theta^3/3 */
   double theta=(sign==1?1:-1)*sqrt(fmax(2*u_energy/toy.kt,0));
   for(int it=0;it<50;it++){double f=.5*toy.kt*theta*theta+toy.cubic*theta*theta*theta/3-u_energy,g=toy.kt*theta+toy.cubic*theta*theta;if(fabs(g)<1e-14)break;theta-=f/g;}
   double exact=fabs(theta)>1e-9?(toy.kt+toy.cubic*theta)*theta/(toy.L*sin(theta)):lambda_c;worst=fmax(worst,fabs(v->load/exact-1));points++;unstable+=v->negative==1;}
  printf("E transcritical branch %u: status %u (expected n %u observed %u), %u points, %u unstable, worst distance to the closed-form branch %.2e\n",sign,h->branches[sign].status,h->branches[sign].negative_expected,h->branches[sign].negative_observed,points,unstable,worst);
  CHECK(points>=10&&worst<1e-7);
  if(sign==1)CHECK(unstable==0);   /* theta > 0 raises the load: the stable (supercritical) side */
  destroy(run);
 }
 puts("E (transcritical bifurcation: lambda_c to 1e-8, both secondary branches on lambda = (kt + c theta) theta / (L sin theta) to 1e-7, the + side stable): PASS");
}
/* ---- F: the requested terminations, the quasi-null pivot and the capacity ---------------------------------------------------------- */
static void terminations(void){
 toy.a=1;toy.h=.2;toy.EA=1;toy.singular_at=0;const double force[6]={1,0,0,0,0,0};
 struct {const char *name;unsigned expected;} cases[5]={{"LAMBDA_NONPOSITIVE",LAMBDA_NONPOSITIVE_CODE},{"MAX_CRITICAL_POINTS",MAX_CRITICAL_POINTS_CODE},{"MAX_DISPLACEMENT",MAX_DISPLACEMENT_CODE},{"MAX_STEPS",MAX_STEPS_CODE},{"MAX_PATH_LENGTH",MAX_PATH_LENGTH_CODE}};
 for(unsigned k=0;k<5;k++){
  LabStructuralNonlinear s=settings(0,.05,.1);s.arc_allow_negative=0;
  if(k==1)s.arc_max_critical=1;else if(k==2)s.arc_max_displacement=.15;else if(k==3)s.arc_max_steps=7;else if(k==4)s.arc_max_path=.5;
  if(k==0)s.arc_max_steps=100000;   /* the criterion under test is the only one that can end it */
  if(k==0)s.arc_allow_negative=0;else s.arc_allow_negative=1;
  if(k==0){s.arc_lambda_target=0;}
  Run *run=run_toy(TOY_TRUSS,1u,force,s);CHECK(!run->status.code);const LabNonlinearResult *h=run->h;
  printf("F termination %-20s -> %s (%u accepted, %u critical points, last load %.6g)\n",cases[k].name,lab_nonlinear_termination_name(run->outcome.termination),h->accepted,h->critical_point_count,h->increments[h->increment_count-1].load);
  CHECK(run->outcome.termination==cases[k].expected&&lab_nonlinear_termination_complete(run->outcome.termination));
  if(k==0)CHECK(h->increments[h->increment_count-1].load<=0&&h->critical_point_count==1);
  if(k==1)CHECK(h->critical_point_count==1);
  if(k==2)CHECK(h->increments[h->increment_count-1].maximum_displacement>=.15);
  if(k==3)CHECK(h->accepted==7);
  if(k==4)CHECK(h->arc_length_total>=0&&h->increments[h->increment_count-1].arc_length>=.5);
  destroy(run);
 }
 /* the attempted-increment capacity ends the run with a valid partial path (not complete) */
 {LabStructuralNonlinear s=settings(1,.05,.1);s.increments=6;s.arc_allow_negative=1;Run *run=run_toy(TOY_TRUSS,1u,force,s);CHECK(!run->status.code);
  printf("F capacity: %s, %zu increments, last accepted %d\n",lab_nonlinear_termination_name(run->outcome.termination),run->h->increment_count,run->h->increments[run->h->increment_count-1].accepted);
  CHECK(run->outcome.termination==LAB_NONLINEAR_TERMINATION_ARC_CAPACITY&&!lab_nonlinear_termination_complete(run->outcome.termination)&&run->h->increments[run->h->increment_count-1].accepted);destroy(run);}
 /* a quasi-null pivot at an iterate: the step is shortened by 10 % and counted, never silent; the path and the limit loads are unchanged */
 {LabStructuralNonlinear s=settings(0.004,.05,.1);s.arc_allow_negative=1;
  Run *clean=run_toy(TOY_TRUSS,1u,force,s);CHECK(!clean->status.code);
  toy.singular_at=9;Run *faulty=run_toy(TOY_TRUSS,1u,force,s);toy.singular_at=0;CHECK(!faulty->status.code);
  printf("F quasi-null pivot injected at assembly 9: %u pivot step changes, %u rejected (clean run %u), limit load %.10g (clean run %.10g)\n",faulty->h->arc_pivot_step_changes,faulty->h->rejected,clean->h->rejected,faulty->h->critical_points[0].lambda_extremum,clean->h->critical_points[0].lambda_extremum);
  CHECK(faulty->h->arc_pivot_step_changes==1&&faulty->h->rejected>=1&&faulty->h->critical_point_count==clean->h->critical_point_count&&fabs(faulty->h->critical_points[0].lambda_extremum/clean->h->critical_points[0].lambda_extremum-1)<1e-7);
  destroy(clean);destroy(faulty);}
 puts("F (every requested termination, the capacity ending with a partial path, a quasi-null pivot as a counted small step change): PASS");
}
/* ---- G: a requested branch that fails is reported FAILED and the published state is the last successful one ------------------------- */
static void failed_branch(void){
 toy.k=100;toy.kt=1;toy.L=1;const double force[6]={1,0,0,0,0,0};toy.singular_at=0;toy.fail_from=toy.fail_to=0;
 LabStructuralNonlinear plain=settings(2,.05,.1);plain.arc_allow_negative=0;
 Run *clean=run_toy(TOY_PITCHFORK,1u|8u,force,plain);CHECK(!clean->status.code);const unsigned calls=toy.calls;   /* assemblies of the fundamental run, including the final restore */
 LabStructuralNonlinear s=plain;s.arc_branch_switch=1;
 toy.fail_from=calls+1;toy.fail_to=calls+5;   /* every second assembly after the re-base fails: the corrector of each of the three attempts of the switch (the re-bases are calls `calls`, +2, +4) */
 Run *faulty=run_toy(TOY_PITCHFORK,1u|8u,force,s);toy.fail_from=toy.fail_to=0;CHECK(!faulty->status.code);
 const LabNonlinearResult *h=faulty->h,*c=clean->h;
 printf("G failed branch: status %u after %u attempts, branch_failed %d, final branch %u, published load %.12g (fundamental %.12g)\n",h->branches[1].status,h->branches[1].attempts,faulty->outcome.branch_failed,h->final_branch,faulty->n.committed_load,clean->n.committed_load);
 CHECK(h->branches[1].status==3&&h->branches[1].attempts==3&&faulty->outcome.branch_failed&&h->final_branch==0);
 CHECK(faulty->n.committed_load==clean->n.committed_load&&!memcmp(faulty->r->displacement,clean->r->displacement,6*sizeof(double))&&!memcmp(faulty->n.previous,clean->n.previous,6*sizeof(double)));
 CHECK(h->external_work==c->external_work&&faulty->outcome.termination==clean->outcome.termination);
 destroy(clean);destroy(faulty);
 puts("G (a requested branch that cannot start: status FAILED, the published fields stay those of the fundamental path): PASS");
}
int main(void){truss();spring();pitchfork();cluster();transcritical();terminations();failed_branch();two_crossings();hidden_neighbour();return 0;}
