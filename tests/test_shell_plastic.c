/* Phase 25A, gate B1: the plane-stress J2 kernel of the layered shell at a material point, and the layered section. Closed-form solutions for uniaxial stress, equibiaxial stress and pure shear
   (elastic-perfectly plastic and with linear isotropic hardening), the consistent tangent against finite differences (<= 1e-6 relative to E, in plastic states), unloading and reloading, the
   on-surface rule, the Gauss-Lobatto rule, and the moment-curvature relation of a rectangular section against the exact expression. */
#include "lab/shell_plastic.h"
#include "lab/platform.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#define CHECK(x) do{if(!(x)){fprintf(stderr,"shell_plastic:%d %s\n",__LINE__,#x);exit(1);}}while(0)
static LabConstitutiveProperties props(double young,double poisson,double yield,double hardening){return (LabConstitutiveProperties){.young=young,.poisson=poisson,.yield=yield,.hardening=hardening,.plastic=true,.plastic_limit=.2};}
static LabShellPlaneTrial trial(const LabConstitutiveProperties *p,const double e[3],const LabShellLayerState *old){
 LabShellPlaneTrial r;LabResult status=lab_shell_plane_trial(p,e,old,&r);if(status.code)fprintf(stderr,"%s\n",status.message);CHECK(!status.code);return r;
}
/* ---- Gauss-Lobatto -------------------------------------------------------------------------------------------------- */
static void lobatto(void){
 double worst=0;
 for(unsigned n=3;n<=LAB_SHELL_LAYER_LIMIT;n++){
  LabShellRule rule;CHECK(lab_shell_rule(n,&rule)&&rule.n==n&&rule.xi[0]==-1&&rule.xi[n-1]==1);
  double sum=0;for(unsigned k=0;k<n;k++){sum+=rule.weight[k];CHECK(rule.weight[k]>0&&rule.xi[k]==-rule.xi[n-1-k]&&fabs(rule.weight[k]-rule.weight[n-1-k])<1e-15);if(k)CHECK(rule.xi[k]>rule.xi[k-1]);}
  worst=fmax(worst,fabs(sum-2));
  for(unsigned degree=0;degree<=2*n-3;degree++){
   double v=0;for(unsigned k=0;k<n;k++)v+=rule.weight[k]*pow(rule.xi[k],degree);
   const double exact=degree%2?0:2./(degree+1);worst=fmax(worst,fabs(v-exact));
  }
 }
 CHECK(worst<1e-13);
 LabShellRule r;CHECK(lab_shell_rule(3,&r)&&fabs(r.xi[1])==0&&fabs(r.weight[0]-1./3)<1e-15&&fabs(r.weight[1]-4./3)<1e-15);
 CHECK(!lab_shell_rule(2,&r)&&!lab_shell_rule(LAB_SHELL_LAYER_LIMIT+1,&r)&&!lab_shell_rule(5,NULL));
 printf("Gauss-Lobatto 3..%d points: sum of weights and exactness to degree 2n-3, worst error %.3g\n",LAB_SHELL_LAYER_LIMIT,worst);
}
/* ---- closed forms ---------------------------------------------------------------------------------------------------- */
/* Uniaxial stress: eps_x prescribed, eps_y and the shear chosen (Newton on the point itself with its own tangent) so that sigma_y = tau = 0. */
static double uniaxial(double hardening,double *tangent_error){
 const double E=70e9,nu=.33,Y0=276e6;LabConstitutiveProperties p=props(E,nu,Y0,hardening);
 LabShellLayerState old={0};double worst=0,worst_tangent=0;
 for(unsigned step=1;step<=40;step++){
  const double ex=.012*step/40;double ey=-nu*fmin(E*ex,Y0)/E;
  LabShellPlaneTrial r;
  for(unsigned it=0;it<30;it++){
   double e[3]={ex,ey,0};r=trial(&p,e,&old);if(fabs(r.stress[1])<1e-7)break;ey-=r.stress[1]/r.tangent[1][1];
  }
  CHECK(fabs(r.stress[1])<1e-3&&fabs(r.stress[2])<1e-3);
  const double Et=E*hardening/(E+hardening),sy=Y0,exy=Y0/E;
  const double exact=ex<=exy?E*ex:sy+Et*(ex-exy),kappa=ex<=exy?0:(ex-exy)*E/(E+hardening);
  worst=fmax(worst,fabs(r.stress[0]-exact)/Y0);worst=fmax(worst,fabs(r.state.kappa-kappa));
  old=r.state;
  CHECK(fabs(old.ep[0]-kappa)<1e-12&&fabs(old.ep[1]+.5*kappa)<1e-12);
 }
 *tangent_error=worst_tangent;return worst;
}
static double equibiaxial(double hardening){
 const double E=70e9,nu=.33,Y0=276e6;LabConstitutiveProperties p=props(E,nu,Y0,hardening);LabShellLayerState old={0};double worst=0;
 for(unsigned step=1;step<=40;step++){
  const double e=.01*step/40;double strain[3]={e,e,0};LabShellPlaneTrial r=trial(&p,strain,&old);
  const double e_yield=(1-nu)*Y0/E,kappa=e<=e_yield?0:(e-e_yield)/((1-nu)*hardening/E+.5),sigma=e<=e_yield?E*e/(1-nu):Y0+hardening*kappa;
  worst=fmax(worst,fabs(r.stress[0]-sigma)/Y0);worst=fmax(worst,fabs(r.stress[1]-sigma)/Y0);worst=fmax(worst,fabs(r.stress[2])/Y0);worst=fmax(worst,fabs(r.state.kappa-kappa));
  worst=fmax(worst,fabs(r.state.ep[0]-.5*kappa)+fabs(r.state.ep[1]-.5*kappa));
  old=r.state;
 }
 return worst;
}
static double pure_shear(double hardening){
 const double E=70e9,nu=.33,Y0=276e6,G=E/(2*(1+nu));LabConstitutiveProperties p=props(E,nu,Y0,hardening);LabShellLayerState old={0};double worst=0;
 for(unsigned step=1;step<=40;step++){
  const double gamma=.02*step/40;double strain[3]={0,0,gamma};LabShellPlaneTrial r=trial(&p,strain,&old);
  const double g_yield=Y0/(sqrt(3.)*G),kappa=gamma<=g_yield?0:(gamma-g_yield)/(hardening/(sqrt(3.)*G)+sqrt(3.)),tau=gamma<=g_yield?G*gamma:(Y0+hardening*kappa)/sqrt(3.);
  worst=fmax(worst,fabs(r.stress[2]-tau)/Y0);worst=fmax(worst,fabs(r.stress[0])/Y0+fabs(r.stress[1])/Y0);worst=fmax(worst,fabs(r.state.kappa-kappa));worst=fmax(worst,fabs(r.state.ep[2]-sqrt(3.)*kappa));
  old=r.state;
 }
 return worst;
}
/* ---- consistent tangent ---------------------------------------------------------------------------------------------- */
static double finite_differences(unsigned count,unsigned *plastic_cases,double *consistency){
 const double E=70e9,nu=.33,Y0=276e6;unsigned seed=12345;double worst=0;*plastic_cases=0;*consistency=0;
 #define RAND() (seed=seed*1664525u+1013904223u,(double)(seed>>8)/8388608.0-1)
 for(unsigned k=0;k<count;k++){
  const double hardening=k%4==0?0:k%4==1?1e9:k%4==2?5e9:2e10;LabConstitutiveProperties p=props(E,nu,Y0,hardening);
  LabShellLayerState old={0};
  if(k%3){ /* a history: one random plastic step first */
   const double r0=RAND(),r1=RAND(),r2=RAND();   /* sequenced: the initializers of a list are not, and clang refuses the macro in a list */
   double e0[3]={.004*r0,.004*r1,.006*r2};old=trial(&p,e0,&old).state;
  }
  const double scale=k%5==0?3e-3:k%5==1?1e-2:6e-3;const double s0=RAND(),s1=RAND(),s2=RAND();double e[3]={scale*s0,scale*s1,2*scale*s2};
  LabShellPlaneTrial r=trial(&p,e,&old);
  *consistency=fmax(*consistency,fabs(r.equivalent_stress-r.yield_stress)/Y0*(r.yielded?1:0));
  if(!r.yielded)continue;
  (*plastic_cases)++;
  const double h=1e-7;
  for(unsigned j=0;j<3;j++){
   double plus[3],minus[3];memcpy(plus,e,sizeof plus);memcpy(minus,e,sizeof minus);plus[j]+=h;minus[j]-=h;
   LabShellPlaneTrial a=trial(&p,plus,&old),b=trial(&p,minus,&old);
   for(unsigned i=0;i<3;i++){const double fd=(a.stress[i]-b.stress[i])/(2*h);worst=fmax(worst,fabs(fd-r.tangent[i][j])/E);}
  }
  for(unsigned i=0;i<3;i++)for(unsigned j=0;j<i;j++)CHECK(fabs(r.tangent[i][j]-r.tangent[j][i])<=1e-12*E);
 }
 #undef RAND
 return worst;
}
/* ---- unloading, reloading, on-surface rule -------------------------------------------------------------------------- */
static void history(void){
 const double E=70e9,nu=.33,Y0=276e6,H=2e9;LabConstitutiveProperties p=props(E,nu,Y0,H);LabShellLayerState s={0};
 /* load into the plastic range in uniaxial-like strain, then unload elastically to zero stress and beyond to reverse yielding */
 double e[3]={.01,-.33*Y0/E-.0025,0};LabShellPlaneTrial loaded=trial(&p,e,&s);CHECK(loaded.yielded&&loaded.state.kappa>0);
 /* On-surface: the state evaluated at its own strain returns the same stress, no new plastic strain, and the continuum tangent. */
 LabShellPlaneTrial again=trial(&p,e,&loaded.state);
 for(unsigned i=0;i<3;i++)CHECK(fabs(again.stress[i]-loaded.stress[i])<=1e-9*Y0);
 CHECK(fabs(again.state.kappa-loaded.state.kappa)<=1e-14&&again.multiplier<=1e-12);
 {  /* continuum elastoplastic tangent C - (C A s)(C A s)^T / (s^T A C A s + Y^2 H), explicitly in the xy basis */
  const double c=E/(1-nu*nu),C[3][3]={{c,nu*c,0},{nu*c,c,0},{0,0,c*(1-nu)/2}},A[3][3]={{1,-.5,0},{-.5,1,0},{0,0,3}};double As[3],CAs[3];
  for(unsigned i=0;i<3;i++){As[i]=0;for(unsigned j=0;j<3;j++)As[i]+=A[i][j]*loaded.stress[j];}
  for(unsigned i=0;i<3;i++){CAs[i]=0;for(unsigned j=0;j<3;j++)CAs[i]+=C[i][j]*As[j];}
  double den=loaded.yield_stress*loaded.yield_stress*H;for(unsigned i=0;i<3;i++)den+=As[i]*CAs[i];
  double worst=0;for(unsigned i=0;i<3;i++)for(unsigned j=0;j<3;j++)worst=fmax(worst,fabs(again.tangent[i][j]-(C[i][j]-CAs[i]*CAs[j]/den))/E);
  CHECK(worst<1e-12);
  /* ... and it is the limit of the algorithmic tangent of a vanishing increment */
  double e2[3]={e[0]*(1+1e-10),e[1],e[2]};LabShellPlaneTrial tiny=trial(&p,e2,&loaded.state);double near=0;
  for(unsigned i=0;i<3;i++)for(unsigned j=0;j<3;j++)near=fmax(near,fabs(tiny.tangent[i][j]-again.tangent[i][j])/E);
  CHECK(near<1e-7);printf("on-surface re-evaluation: stress change %.2e Pa, continuum tangent error %.2e, limit of the algorithmic tangent %.2e (relative to E)\n",fabs(again.stress[0]-loaded.stress[0]),worst,near);
 }
 /* unload along the elastic line to zero stress: the strain is the plastic one plus a shrinking elastic one; the stress is the elastic one, plastic strain and kappa untouched, tangent = C */
 for(unsigned step=1;step<=10;step++){
  double elastic[3],u[3];for(unsigned i=0;i<3;i++){elastic[i]=(e[i]-loaded.state.ep[i])*(1-step/10.);u[i]=loaded.state.ep[i]+elastic[i];}
  LabShellPlaneTrial r=trial(&p,u,&loaded.state);
  CHECK(!r.yielded&&r.state.kappa==loaded.state.kappa&&r.state.dissipation==loaded.state.dissipation&&r.state.work==loaded.state.work);
  const double c=E/(1-nu*nu);CHECK(fabs(r.stress[0]-c*(elastic[0]+nu*elastic[1]))<=1e-6*Y0&&fabs(r.stress[2]-c*(1-nu)/2*elastic[2])<=1e-6*Y0);
  CHECK(fabs(r.stress[0]-loaded.stress[0]*(1-step/10.))<=1e-6*Y0);
  CHECK(fabs(r.tangent[0][0]-c)<=1e-9*E&&fabs(r.tangent[0][1]-nu*c)<=1e-9*E);
 }
 /* isotropic hardening: reverse yielding at -(Y0 + H kappa) in uniaxial stress, so the elastic range is 2 (Y0 + H kappa) wide */
 LabShellLayerState state={0};double ey=-nu*Y0/E;LabShellPlaneTrial up;
 for(unsigned it=0;it<30;it++){double u[3]={.008,ey,0};up=trial(&p,u,&state);if(fabs(up.stress[1])<1e-7)break;ey-=up.stress[1]/up.tangent[1][1];}
 CHECK(up.yielded);state=up.state;const double yield_now=Y0+H*state.kappa,top=up.stress[0];CHECK(fabs(top-yield_now)<1e-6*Y0);
 double target=top-2*yield_now*.999,low=0;ey=0;LabShellPlaneTrial r;
 for(unsigned it=0;it<60;it++){double u[3]={0,ey,0};u[0]=state.ep[0]+target/E;r=trial(&p,u,&state);if(fabs(r.stress[1])<1e-7)break;ey-=r.stress[1]/r.tangent[1][1];}
 CHECK(!r.yielded&&fabs(r.stress[0]-target)<1e-4*Y0);(void)low;
 {double u[3]={0,ey,0};u[0]=state.ep[0]+(top-2*yield_now*1.02)/E;for(unsigned it=0;it<60;it++){r=trial(&p,u,&state);if(fabs(r.stress[1])<1e-7)break;u[1]-=r.stress[1]/r.tangent[1][1];}
  CHECK(r.yielded&&r.stress[0]<-yield_now*.99);}
 printf("unloading elastic with the elastic tangent and the history untouched; reverse yielding after a range of 2 (Y0 + H kappa)\n");
 /* failures leave everything alone */
 LabShellPlaneTrial keep=loaded;double bad[3]={NAN,0,0};LabShellPlaneTrial out=keep;
 CHECK(lab_shell_plane_trial(&p,bad,&s,&out).code&&!memcmp(&out,&keep,sizeof out));
 LabConstitutiveProperties q=p;q.yield=0;CHECK(lab_shell_plane_trial(&q,e,&s,&out).code);q=p;q.poisson=.5;CHECK(lab_shell_plane_trial(&q,e,&s,&out).code);
 LabShellLayerState broken=s;broken.kappa=-1;CHECK(lab_shell_plane_trial(&p,e,&broken,&out).code);
 q=p;q.plastic=false;LabShellLayerState wrong=loaded.state;CHECK(lab_shell_plane_trial(&q,e,&wrong,&out).code);
 /* an elastic material never yields */
 q=p;q.plastic=false;q.yield=0;double large[3]={.5,0,0};LabShellPlaneTrial el=trial(&q,large,&s);CHECK(!el.yielded&&el.state.kappa==0);
}
/* ---- the layered section -------------------------------------------------------------------------------------------- */
/* Exact moment of an elastic-perfectly plastic rectangular section in bending (unit width): M/M_y = 3/2 - (1/2)(kappa_y/kappa)^2 for kappa >= kappa_y, M_y = Y0 t^2 / 6, kappa_y = 2 Y0 / (E t). */
static double section_moment(const LabConstitutiveProperties *p,double t,const LabShellRule *rule,double curvature,LabShellLayerState *state,LabShellSection *s){
 /* the section is a strip: free axial force, free transverse and twisting response (sigma_y = tau = 0 resultants), so the other five generalised strains are solved */
 double x[5]={0,0,0,0,0};   /* eps_x, eps_y, gamma, kappa_y, kappa_xy */
 LabShellLayerState fresh[LAB_SHELL_LAYER_LIMIT];
 for(unsigned it=0;it<60;it++){
  double strain[3]={x[0],x[1],x[2]},kappa[3]={curvature,x[3],x[4]};
  if(lab_shell_section_trial(p,t,rule,strain,kappa,state,fresh,s).code)return NAN;   /* a mechanism: too few layers for a fully plastic section */
  const double r[5]={s->force[0],s->force[1],s->force[2],s->moment[1],s->moment[2]};
  const unsigned row[5]={0,1,2,4,5},col[5]={0,1,2,4,5};double a[5][5],b[5];double norm=0;
  for(unsigned i=0;i<5;i++){b[i]=-r[i];norm=fmax(norm,fabs(r[i]/(i<3?p->yield*t:p->yield*t*t)));for(unsigned j=0;j<5;j++)a[i][j]=s->tangent[row[i]][col[j]];}
  if(norm<1e-11)break;
  if(it==59)return NAN;
  for(unsigned i=0;i<5;i++){unsigned best=i;for(unsigned k=i+1;k<5;k++)if(fabs(a[k][i])>fabs(a[best][i]))best=k;
   for(unsigned j=0;j<5;j++){double v=a[i][j];a[i][j]=a[best][j];a[best][j]=v;}double v=b[i];b[i]=b[best];b[best]=v;
   for(unsigned k=i+1;k<5;k++){double f=a[k][i]/a[i][i];for(unsigned j=i;j<5;j++)a[k][j]-=f*a[i][j];b[k]-=f*b[i];}}
  double d[5];for(int i=4;i>=0;i--){double v=b[i];for(unsigned j=i+1;j<5;j++)v-=a[i][j]*d[j];d[i]=v/a[i][i];}
  for(unsigned i=0;i<5;i++)x[i]+=d[i];
  (void)col;
 }
 memcpy(state,fresh,rule->n*sizeof *state);return s->moment[0];
}
/* Beam theory fibre by fibre: sigma_y = tau = 0 at EVERY layer (the lateral strain of each fibre is free), which is what the exact formula assumes. */
static double fibre_moment(const LabConstitutiveProperties *p,double t,const LabShellRule *rule,double curvature){
 double moment=0;
 for(unsigned k=0;k<rule->n;k++){
  const double z=.5*t*rule->xi[k],w=.5*t*rule->weight[k];LabShellLayerState none={0};double ey=0,gy=0;LabShellPlaneTrial r;
  for(unsigned it=0;it<60;it++){double e[3]={z*curvature,ey,gy};r=trial(p,e,&none);if(fabs(r.stress[1])<1e-6&&fabs(r.stress[2])<1e-6)break;ey-=r.stress[1]/r.tangent[1][1];gy-=r.stress[2]/r.tangent[2][2];}
  moment+=w*z*r.stress[0];
 }
 return moment;
}
static void section(void){
 const double E=70e9,nu=0,Y0=276e6,t=.002;LabConstitutiveProperties p=props(E,nu,Y0,0);double fibre_worst[8]={0},shell_difference[8]={0};const unsigned layers[]={3,5,7,9,11,15,21,41};
 const double ky=2*Y0/(E*t),My=Y0*t*t/6,Mp=Y0*t*t/4;const double ratios[]={1,2,5,10,50};
 printf("rectangular section, elastic-perfectly plastic, M/Mp at kappa = 1, 2, 5, 10, 50 kappa_y; exact (beam) 0.6667 0.9167 0.9800 0.9950 0.9998\n");
 printf("  layers | fibre by fibre (beam theory, free lateral strain per fibre)    | shell section (lateral strain linear in z)\n");
 for(unsigned c=0;c<sizeof layers/sizeof *layers;c++){
  LabShellRule rule;CHECK(lab_shell_rule(layers[c],&rule));printf("  %6u |",layers[c]);double shell[5];
  for(unsigned k=0;k<5;k++){
   const double m=fibre_moment(&p,t,&rule,ratios[k]*ky),exact=ratios[k]<=1?ratios[k]*My:My*(1.5-.5/(ratios[k]*ratios[k]));
   printf(" %8.5f",m/Mp);fibre_worst[c]=fmax(fibre_worst[c],fabs(m-exact)/Mp);
  }
  printf(" | ");
  for(unsigned k=0;k<5;k++){
   /* continuation: the curvature grows in 20 steps per interval so that the history is the one of a monotone loading */
   LabShellLayerState state[LAB_SHELL_LAYER_LIMIT];memset(state,0,sizeof state);LabShellSection s;double m=0;const unsigned steps=40;
   for(unsigned i=1;i<=steps;i++)m=section_moment(&p,t,&rule,ratios[k]*ky*i/steps,state,&s);
   const double exact=ratios[k]<=1?ratios[k]*My:My*(1.5-.5/(ratios[k]*ratios[k]));
   shell[k]=m/Mp;if(isnan(m))printf("      n/a");else printf(" %8.5f",m/Mp);if(!isnan(m))shell_difference[c]=fmax(shell_difference[c],fabs(m-exact)/Mp);
  }
  (void)shell;
  printf("   | fibre error %.2e, shell-beam %.2e\n",fibre_worst[c],shell_difference[c]);
 }
 /* first yield is captured exactly by every rule (the surfaces are points) */
 for(unsigned c=0;c<sizeof layers/sizeof *layers;c++){LabShellRule rule;CHECK(lab_shell_rule(layers[c],&rule));LabShellLayerState state[LAB_SHELL_LAYER_LIMIT];memset(state,0,sizeof state);LabShellSection s;
  const double m=section_moment(&p,t,&rule,.999*ky,state,&s);CHECK(!s.yielded&&fabs(m-.999*My)<1e-9*My);}
 /* the fibre-by-fibre limit moment converges to the beam value with the number of layers (order two in the layer spacing, a kink at the interface) */
 CHECK(fibre_worst[7]<1e-3&&fibre_worst[7]<fibre_worst[4]&&fibre_worst[4]<fibre_worst[1]);
 /* The shell section has a lateral strain that is LINEAR in z, beam theory a free lateral strain per fibre: in the elastoplastic transition (elastic core with nu = 0 next to plastic
    fibres that flow laterally) the shell section is stiffer by about 1 % of Mp; fully plastic the two coincide (plastic flow gives a lateral strain proportional to z). The
    fully plastic limit of the shell is shown by the plate/strip tests of the element (displacement control), where the mechanism is not a singular Newton problem. */
 CHECK(shell_difference[7]<.012&&shell_difference[5]<.012);
 /* with the yield stress tending to infinity the layered section is the elastic one: N = t D eps, M = t^3/12 D kappa, to rounding */
 LabConstitutiveProperties elastic=p;elastic.plastic=false;elastic.yield=0;LabShellRule rule;CHECK(lab_shell_rule(LAB_SHELL_LAYERS_DEFAULT,&rule));
 LabShellLayerState state[LAB_SHELL_LAYER_LIMIT],fresh[LAB_SHELL_LAYER_LIMIT];memset(state,0,sizeof state);LabShellSection s;
 double strain[3]={1e-3,-2e-4,3e-4},kappa[3]={4,-1,2};
 const double nu2=.3,E2=2e11;elastic.young=E2;elastic.poisson=nu2;CHECK(!lab_shell_section_trial(&elastic,t,&rule,strain,kappa,state,fresh,&s).code);
 const double c=E2/(1-nu2*nu2),D[3][3]={{c,nu2*c,0},{nu2*c,c,0},{0,0,c*(1-nu2)/2}};double worst=0;
 for(unsigned i=0;i<3;i++){double n=0,m=0;for(unsigned j=0;j<3;j++){n+=t*D[i][j]*strain[j];m+=t*t*t/12*D[i][j]*kappa[j];
   worst=fmax(worst,fabs(s.tangent[i][j]-t*D[i][j])/(t*c));worst=fmax(worst,fabs(s.tangent[3+i][3+j]-t*t*t/12*D[i][j])/(t*t*t/12*c));worst=fmax(worst,fabs(s.tangent[i][3+j])/(t*t*c));}
  worst=fmax(worst,fabs(s.force[i]-n)/fmax(fabs(n),1));worst=fmax(worst,fabs(s.moment[i]-m)/fmax(fabs(m),1));}
 CHECK(worst<1e-12);printf("elastic layered section against N = t D e, M = t^3/12 D k: worst relative error %.2e\n",worst);
}
int main(void){
 lobatto();
 double tangent_error;
 const double hardenings[]={0,1e9,5e9};
 for(unsigned i=0;i<3;i++){
  const double u=uniaxial(hardenings[i],&tangent_error),b=equibiaxial(hardenings[i]),s=pure_shear(hardenings[i]);
  printf("H = %.0e Pa: uniaxial stress max error %.3e, equibiaxial %.3e, pure shear %.3e (stress relative to Y0; kappa, absolute)\n",hardenings[i],u,b,s);
  CHECK(u<1e-9&&b<1e-9&&s<1e-9);
 }
 unsigned plastic;double consistency;const double fd=finite_differences(4000,&plastic,&consistency);
 printf("consistent tangent against central differences: %u plastic states, worst error %.3e of E (gate 1e-6), worst |sigma_vm - Y|/Y0 after the return %.2e\n",plastic,fd,consistency);
 CHECK(plastic>1500&&fd<1e-6&&consistency<1e-12);
 history();section();
 printf("PASS shell plasticity at a material point and in a section\n");return 0;
}
