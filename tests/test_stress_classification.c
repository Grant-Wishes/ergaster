/* Phase 23F-A3: the stress convergence classification with unequal refinement ratios and a LOCAL resolution.
   Synthetic series only. The statuses of series with one constant ratio are those of Phase 20-23E (bit for bit: the ratio is the raw ratio of increments);
   a ladder in an integer number of layers (ratios 1.5, 1.33, 1.5) is read through the signed observed order of each triplet (Celik et al. 2008 without the
   absolute values): an order p corresponds to the ratio 2^-p, the scale the thresholds are written in, and growing increments can never be called converged. */
#include "lab/verification.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#define CHECK(x) do{if(!(x)){fprintf(stderr,"stress classification:%d %s\n",__LINE__,#x);exit(1);}}while(0)
typedef struct {double thickness;const double *local;} Options;
static LabNumericalEvidence evaluate(size_t n,const double *h,const double *f,const double *companion,double thickness,const double *local){
 LabVerificationStudy s={.version=1,.kind=LAB_REFINE_SPACE,.count=n,.quantity=LAB_QUANTITY_STRESS_LINEARIZED,.relative_tolerance=.03,.absolute_tolerance=1e-12,.unit="Pa"};
 snprintf(s.metric,sizeof s.metric,"synthetic SCL");
 for(size_t i=0;i<n;i++)s.levels[i]=(LabVerificationLevel){.resolution=h[i],.value=f[i],.region_mean=companion?companion[i]:f[i],.region_elements=40,.minimum_thickness=thickness,.local_size=local?local[i]:0,
   .residual=1e-9,.solver_tolerance=1e-8,.converged=true,.design_hash=7,.solver_version=LAB_FEM_SOLVER_VERSION,.model_version=1};
 LabNumericalEvidence e;LabResult r=lab_verification_evaluate(&s,&e);if(r.code)fprintf(stderr,"%s\n",r.message);CHECK(!r.code);return e;
}
static LabStressStatus status(size_t n,const double *h,const double *f){return evaluate(n,h,f,NULL,0,NULL).stress_status;}
int main(void){
 /* 1. one constant ratio (2): unchanged. f = 100 + 4h, increments -2, -1: ratio 0.5, last change 1 % */
 {double h[3]={1,.5,.25},f[3]={104,102,101};LabNumericalEvidence e=evaluate(3,h,f,NULL,0,NULL);CHECK(e.stress_status==LAB_STRESS_CONVERGED&&e.stress_ratio==(f[2]-f[1])/(f[1]-f[0]));}
 /* the raw ratio is kept bit for bit for a constant ratio that is not 2 (sqrt 2): a ratio 0.6 is converged, 0.65 is not */
 {double r=sqrt(2),h[3]={1,1/r,.5},f[3]={104,102,100.8};CHECK(evaluate(3,h,f,NULL,0,NULL).stress_ratio==(f[2]-f[1])/(f[1]-f[0]));}
 /* 2. the same first-order function on the ladder of layers 2, 3, 4 (ratios 1.5, 1.33): the observed order is 1, the equivalent ratio 0.5 -> converged */
 {double h[3]={1./2,1./3,1./4},f[3];for(int i=0;i<3;i++)f[i]=100+4*h[i];LabNumericalEvidence e=evaluate(3,h,f,NULL,0,NULL);CHECK(e.stress_status==LAB_STRESS_CONVERGED&&fabs(e.stress_ratio-.5)<1e-9);
  CHECK(e.warnings&LAB_VERIFY_IRREGULAR_RATIO);}
 /* the ladder 2, 3, 4, 6 with a second-order function: still converged, the order is recovered whatever the ratios */
 {double h[4]={1./2,1./3,1./4,1./6},f[4];for(int i=0;i<4;i++)f[i]=100+3*h[i]*h[i];LabNumericalEvidence e=evaluate(4,h,f,NULL,0,NULL);CHECK(e.stress_status==LAB_STRESS_CONVERGED&&fabs(e.stress_ratio-.25)<1e-9);}
 /* 3. an oscillating convergent series */
 {double h[3]={1./2,1./3,1./4},f[3]={102,99,100.3};CHECK(status(3,h,f)==LAB_STRESS_CONVERGED);}
 /* 4. a singular series, power h^-0.45, on irregular ladders in both orders: SINGULARITY_SUSPECTED */
 {double h[3]={1./2,1./3,1./4},f[3];for(int i=0;i<3;i++)f[i]=100*pow(h[i],-.45);CHECK(status(3,h,f)==LAB_STRESS_SINGULARITY_SUSPECTED);}
 {double h[3]={.5,.25,.2},f[3];for(int i=0;i<3;i++)f[i]=100*pow(h[i],-.45);CHECK(status(3,h,f)==LAB_STRESS_SINGULARITY_SUSPECTED);}
 {double h[3]={.5,.4,.2},f[3];for(int i=0;i<3;i++)f[i]=100*pow(h[i],-.45);CHECK(status(3,h,f)==LAB_STRESS_SINGULARITY_SUSPECTED);}
 /* 5. logarithmic divergence (order 0): the raw ratio of the increments is 0.71 on the ladder 2, 3, 4 (not 'singular' by the raw thresholds), the order says 0 */
 {double h[3]={1./2,1./3,1./4},f[3];for(int i=0;i<3;i++)f[i]=100-10*log(h[i]);double raw=(f[2]-f[1])/(f[1]-f[0]);CHECK(raw>.7&&raw<.72);
  LabNumericalEvidence e=evaluate(3,h,f,NULL,0,NULL);CHECK(e.stress_status==LAB_STRESS_SINGULARITY_SUSPECTED&&fabs(e.stress_ratio-1)<1e-6);}
 /* 6. growing increments of one sign are never converged, on any ladder */
 {double h[3]={1./2,1./3,1./4},f[3]={100,101,103.5};CHECK(status(3,h,f)!=LAB_STRESS_CONVERGED&&status(3,h,f)!=LAB_STRESS_HOTSPOT_SENSITIVE);}
 {double h[3]={1,.5,.25},f[3]={100,101,103.5};CHECK(status(3,h,f)!=LAB_STRESS_CONVERGED);}
 {double h[3]={1./2,1./3,1./4},f[3]={100,100.3,101.5};CHECK(status(3,h,f)==LAB_STRESS_SINGULARITY_SUSPECTED);}
 /* 7. noise of 1e-4 relative on a converged first-order series, ratio 1.33 */
 {double h[3]={1./3,1./4,1./6},f[3];double noise[3]={1e-4,-1e-4,5e-5};for(int i=0;i<3;i++)f[i]=(100+.4*h[i])*(1+noise[i]);CHECK(status(3,h,f)==LAB_STRESS_CONVERGED);}
 /* 8. a vanishing last increment */
 {double h[3]={1./2,1./3,1./4},f[3]={101,100.5,100.5};CHECK(status(3,h,f)==LAB_STRESS_CONVERGED);}
 /* 9. four levels, the first triplet in a different regime (large early changes, then converged second order) */
 {double h[4]={1./2,1./3,1./4,1./6},f[4]={125,104.5,101.8,100.55};CHECK(status(4,h,f)==LAB_STRESS_CONVERGED);}
 /* four levels whose last triplet diverges slowly while the first converged: not converged */
 {double h[4]={1./2,1./3,1./4,1./6},f[4]={100,100.1,100.4,101.5};CHECK(status(4,h,f)!=LAB_STRESS_CONVERGED);}
 /* 10. the resolution rule reads the MEASURED local size when the series has one */
 {const double t=1.4e-3;double h[3]={t/2,t/3,t/4},f[3]={104,102,101};
  double ok[3]={1.2*t,1.1*t,1.0*t},big[3]={3*t,2.5*t,2.2*t},mid[3]={3*t,2.5*t,1.9*t};
  CHECK(evaluate(3,h,f,NULL,t,ok).stress_status==LAB_STRESS_CONVERGED);
  CHECK(evaluate(3,h,f,NULL,t,big).stress_status==LAB_STRESS_UNVERIFIED);
  CHECK(evaluate(3,h,f,NULL,t,mid).stress_status==LAB_STRESS_CONVERGED);                                         /* only the finest level counts, as before */
  CHECK(evaluate(3,h,f,NULL,t,NULL).stress_status==LAB_STRESS_CONVERGED);                                        /* nominal resolution 0.25 t is far below 2 t */
  double hh[3]={6*t,4*t,3*t};CHECK(evaluate(3,hh,f,NULL,t,NULL).stress_status==LAB_STRESS_UNVERIFIED);          /* legacy: requested size 3 t > 2 t on the finest level */
  double ugly[3]={1.0*t,1.5*t,1.2*t};CHECK(evaluate(3,h,f,NULL,t,ugly).stress_status==LAB_STRESS_CONVERGED);}    /* a non-monotone local size is data, not a refinement order */
 /* 11. refinement still has to be strictly decreasing in the nominal resolution */
 {LabVerificationStudy s={.version=1,.kind=LAB_REFINE_SPACE,.count=3,.quantity=LAB_QUANTITY_STRESS_LINEARIZED,.relative_tolerance=.03,.absolute_tolerance=1e-12,.unit="Pa"};snprintf(s.metric,sizeof s.metric,"x");
  double h[3]={.5,.5,.25};for(int i=0;i<3;i++)s.levels[i]=(LabVerificationLevel){.resolution=h[i],.value=100+i,.region_mean=100+i,.residual=1e-9,.solver_tolerance=1e-8,.converged=true,.design_hash=7,.solver_version=LAB_FEM_SOLVER_VERSION,.model_version=1};
  LabNumericalEvidence e;CHECK(lab_verification_evaluate(&s,&e).code==LAB_CONFLICT);}
 puts("PASS stress classification: constant ratios unchanged bit for bit; layers ladders read through the signed observed order (first, second order, oscillating, noisy); singular and logarithmic divergence never converged on any ratio sequence; four-level triplets; the resolution rule reads the measured local size");
 return 0;
}
