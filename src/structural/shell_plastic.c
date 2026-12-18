#include "lab/shell_plastic.h"
#include "internal.h"
#include <math.h>
#include <string.h>

/* Plane-stress J2 for the layered shell (docs/PLASTICITY_SHELL.md). Notation: sigma = (xx, yy, tau), strain = (xx, yy, gamma) with engineering shear.
   sigma_vm^2 = sigma^T A sigma, A = [[1,-1/2,0],[-1/2,1,0],[0,0,3]]. C^-1 (the elastic compliance) and A share their eigenvectors: S = (1,1)/sqrt2,
   D = (1,-1)/sqrt2 and the shear. In that basis (c = eigenvalues of C^-1, a = eigenvalues of A)
       c = ((1-nu)/E, (1+nu)/E, 2(1+nu)/E),   a = (1/2, 3/2, 3)
   and the implicit Euler update is  sigma = Xi(theta) e,  Xi = (C^-1 + theta A)^-1 = diag(1/(c_i + theta a_i)),  theta = dl / Y(kappa + dl),  e = strain - ep,
   with ONE scalar equation  phi(dl) = sigma^T A sigma - Y(kappa + dl)^2 = 0  (strictly decreasing, so Newton safeguarded by bisection always finds the root).
   Consistent tangent:  C_alg = Xi - (Xi A sigma)(Xi A sigma)^T / (Y^3 H / Y_n + sigma^T A Xi A sigma). */
#define SQRT_HALF 0.70710678118654752440
static void to_xy(const double m[3],double v[3]){v[0]=SQRT_HALF*(m[0]+m[1]);v[1]=SQRT_HALF*(m[0]-m[1]);v[2]=m[2];}
static void to_modes(const double v[3],double m[3]){m[0]=SQRT_HALF*(v[0]+v[1]);m[1]=SQRT_HALF*(v[0]-v[1]);m[2]=v[2];}
/* The columns of the (orthogonal) change of basis: modal vector m -> sum m[i] column[i]. */
static const double COLUMN[3][3]={{SQRT_HALF,SQRT_HALF,0},{SQRT_HALF,-SQRT_HALF,0},{0,0,1}};
static void tangent_to_xy(double modal[3][3],double out[3][3]){
 for(unsigned r=0;r<3;r++)for(unsigned c=0;c<3;c++){double v=0;for(unsigned i=0;i<3;i++)for(unsigned j=0;j<3;j++)v+=modal[i][j]*COLUMN[i][r]*COLUMN[j][c];out[r][c]=v;}
}
typedef struct {double c[3],a[3];} Modes;
static Modes modes(double young,double poisson){return (Modes){.c={(1-poisson)/young,(1+poisson)/young,2*(1+poisson)/young},.a={.5,1.5,3}};}
/* Stress of the update with multiplier dl, the equation phi and its derivative. */
static void evaluate(const Modes *m,const double e[3],double yield_before,double hardening,double dl,double s[3],double xi[3],double *y,double *phi,double *dphi){
 *y=yield_before+hardening*dl;const double theta=dl/ *y;double q2=0,g=0;
 for(unsigned i=0;i<3;i++){xi[i]=1/(m->c[i]+theta*m->a[i]);s[i]=xi[i]*e[i];q2+=m->a[i]*s[i]*s[i];g+=m->a[i]*m->a[i]*xi[i]*s[i]*s[i];}
 *phi=q2-(*y)*(*y);*dphi=-2*(yield_before/((*y)*(*y)))*g-2*(*y)*hardening;
}
LabResult lab_shell_plane_trial(const LabConstitutiveProperties *p,const double strain[3],const LabShellLayerState *old,LabShellPlaneTrial *out){
 if(!p||!strain||!old||!out||!isfinite(p->young)||p->young<=0||!isfinite(p->poisson)||p->poisson<=-1||p->poisson>=.5||!isfinite(p->hardening)||p->hardening<0||!isfinite(p->yield)||p->yield<0||(p->plastic&&p->yield<=0))
  return lab_result(LAB_FEM_INVALID_MATERIAL,0,"invalid isotropic shell material");
 if(!isfinite(old->kappa)||old->kappa<0||!isfinite(old->dissipation)||old->dissipation<0||!isfinite(old->work)||old->work<0||(!p->plastic&&(old->kappa>0||old->work>0)))
  return lab_result(LAB_INVALID,0,"invalid committed shell layer history");
 double e[3],em[3];
 for(unsigned i=0;i<3;i++){if(!isfinite(strain[i])||!isfinite(old->ep[i]))return lab_result(LAB_INVALID,0,"nonfinite shell strain/history");e[i]=strain[i]-old->ep[i];}
 const Modes m=modes(p->young,p->poisson);to_modes(e,em);
 double trial[3],q2=0;for(unsigned i=0;i<3;i++){trial[i]=em[i]/m.c[i];q2+=m.a[i]*trial[i]*trial[i];}
 const double q=sqrt(q2),yield_before=p->plastic?p->yield+p->hardening*old->kappa:0;
 LabShellPlaneTrial r;memset(&r,0,sizeof r);r.state=*old;r.trial_ratio=p->plastic?q/yield_before:0;
 const bool surface=p->plastic&&(old->kappa>0?q>=yield_before*(1-1e-9):q>yield_before);
 double s[3],xi[3],y=yield_before,dl=0;
 if(!surface){for(unsigned i=0;i<3;i++){s[i]=trial[i];xi[i]=1/m.c[i];}}
 else{
  double phi,dphi;
  if(q2>yield_before*yield_before){
   /* Bracket [lo, hi] with phi(lo) > 0 > phi(hi); Newton from a plane-strain-like estimate, bisection whenever it leaves the bracket. */
   const double mu=p->young/(2*(1+p->poisson));double lo=0,hi=(q-yield_before)/(3*mu+p->hardening);if(!(hi>0))hi=1e-12;
   unsigned guard=0;
   for(;;){evaluate(&m,em,yield_before,p->hardening,hi,s,xi,&y,&phi,&dphi);if(phi<=0)break;lo=hi;hi*=2;if(++guard>200||!isfinite(hi))return lab_result(LAB_MATERIAL_RETURN_MAPPING_FAILED,0,"shell return mapping: no bracket");}
   dl=.5*(lo+hi);bool converged=false;
   for(unsigned it=0;it<100;it++){
    r.iterations=it+1;evaluate(&m,em,yield_before,p->hardening,dl,s,xi,&y,&phi,&dphi);
    if(!isfinite(phi))return lab_result(LAB_MATERIAL_RETURN_MAPPING_FAILED,0,"shell return mapping: nonfinite");
    if(phi>0)lo=dl;else hi=dl;
    if(fabs(phi)<=1e-13*y*y){
     /* one polishing step: quadratic convergence turns 1e-13 into the rounding floor, kept only if it does not leave the bracket */
     double next=dl-phi/dphi;if(next>lo&&next<hi){double s2[3],x2[3],y2,p2,d2;evaluate(&m,em,yield_before,p->hardening,next,s2,x2,&y2,&p2,&d2);
      if(fabs(p2)<=fabs(phi)){dl=next;memcpy(s,s2,sizeof s);memcpy(xi,x2,sizeof xi);y=y2;}}
     converged=true;break;
    }
    double next=dl-phi/dphi;if(!(next>lo&&next<hi))next=.5*(lo+hi);
    dl=next;
   }
   if(!converged)return lab_result(LAB_MATERIAL_RETURN_MAPPING_FAILED,0,"shell return mapping did not converge; committed history unchanged");
  }else evaluate(&m,em,yield_before,p->hardening,0,s,xi,&y,&phi,&dphi);
 }
 /* Stress, state, tangent, energies. */
 to_xy(s,r.stress);
 double modal_tangent[3][3];
 if(surface){
  double v[3],den=y*y*y*p->hardening/yield_before,flow[3];
  for(unsigned i=0;i<3;i++){flow[i]=m.a[i]*s[i];v[i]=xi[i]*flow[i];den+=flow[i]*v[i];}
  for(unsigned i=0;i<3;i++)for(unsigned j=0;j<3;j++)modal_tangent[i][j]=(i==j?xi[i]:0)-v[i]*v[j]/den;
  double dep[3];to_xy(flow,dep);
  for(unsigned i=0;i<3;i++)r.state.ep[i]+=dl/y*dep[i];
  r.state.kappa+=dl;r.state.dissipation+=p->yield*dl;r.state.work+=p->yield*dl+.5*p->hardening*dl*(2*old->kappa+dl);
  r.multiplier=dl;r.yielded=dl>0;
 }else for(unsigned i=0;i<3;i++)for(unsigned j=0;j<3;j++)modal_tangent[i][j]=i==j?1/m.c[i]:0;
 tangent_to_xy(modal_tangent,r.tangent);
 double q2n=0,energy=0;for(unsigned i=0;i<3;i++){q2n+=m.a[i]*s[i]*s[i];energy+=m.c[i]*s[i]*s[i];}
 r.elastic_energy=.5*energy;r.equivalent_stress=sqrt(q2n);r.yield_stress=p->plastic?p->yield+p->hardening*r.state.kappa:0;
 if(!isfinite(r.elastic_energy)||!isfinite(r.equivalent_stress)||!isfinite(r.state.work))return lab_result(LAB_MATERIAL_RETURN_MAPPING_FAILED,0,"shell return mapping: nonfinite result");
 for(unsigned i=0;i<3;i++)for(unsigned j=0;j<3;j++)if(!isfinite(r.tangent[i][j]))return lab_result(LAB_EVALUATION,0,"nonfinite shell material tangent");
 *out=r;return lab_result(LAB_OK,0,"plane-stress J2 update evaluated; not committed");
}

/* Gauss-Lobatto: the interior points are the roots of P'_{n-1}, w = 2 / (m (m+1) P_m(x)^2), m = n-1. */
bool lab_shell_rule(unsigned n,LabShellRule *rule){
 if(!rule||n<3||n>LAB_SHELL_LAYER_LIMIT)return false;
 memset(rule,0,sizeof *rule);rule->n=n;const unsigned m=n-1;const double pi=3.14159265358979323846;
 rule->xi[0]=-1;rule->xi[m]=1;
 for(unsigned k=1;k<m;k++){
  double x=-cos(pi*k/m);
  for(unsigned it=0;it<100;it++){
   double p0=1,p1=x;for(unsigned j=2;j<=m;j++){double p2=((2.*j-1)*x*p1-(j-1.)*p0)/j;p0=p1;p1=p2;}
   const double d1=m*(p0-x*p1)/(1-x*x),d2=(2*x*d1-(double)m*(m+1)*p1)/(1-x*x),dx=d1/d2;x-=dx;if(fabs(dx)<1e-16)break;
  }
  rule->xi[k]=x;
 }
 for(unsigned k=1;2*k<m;k++){double x=.5*(rule->xi[m-k]-rule->xi[k]);rule->xi[k]=-x;rule->xi[m-k]=x;}
 if(m%2==0)rule->xi[m/2]=0;
 for(unsigned k=0;k<n;k++){
  const double x=rule->xi[k];double p0=1,p1=x;for(unsigned j=2;j<=m;j++){double p2=((2.*j-1)*x*p1-(j-1.)*p0)/j;p0=p1;p1=p2;}
  if(k==0||k==m)p1=1;
  rule->weight[k]=2/((double)m*(m+1)*p1*p1);
 }
 return true;
}

LabResult lab_shell_section_trial(const LabConstitutiveProperties *p,double thickness,const LabShellRule *rule,const double strain[3],const double curvature[3],const LabShellLayerState *old,LabShellLayerState *fresh,LabShellSection *out){
 if(!p||!rule||!rule->n||!strain||!curvature||!old||!fresh||!out||!isfinite(thickness)||thickness<=0)return lab_result(LAB_INVALID,0,"invalid shell section request");
 LabShellLayerState next[LAB_SHELL_LAYER_LIMIT];LabShellSection s;memset(&s,0,sizeof s);
 for(unsigned k=0;k<rule->n;k++){
  const double z=.5*thickness*rule->xi[k],w=.5*thickness*rule->weight[k];double eps[3];
  for(unsigned i=0;i<3;i++)eps[i]=strain[i]+z*curvature[i];
  LabShellPlaneTrial layer;LabResult status=lab_shell_plane_trial(p,eps,old+k,&layer);if(status.code)return status;
  next[k]=layer.state;
  for(unsigned i=0;i<3;i++){
   s.force[i]+=w*layer.stress[i];s.moment[i]+=w*z*layer.stress[i];
   for(unsigned j=0;j<3;j++){
    const double c=layer.tangent[i][j];
    s.tangent[i][j]+=w*c;s.tangent[i][3+j]+=w*z*c;s.tangent[3+i][j]+=w*z*c;s.tangent[3+i][3+j]+=w*z*z*c;
   }
  }
  s.elastic_energy+=w*layer.elastic_energy;s.dissipation+=w*layer.state.dissipation;s.plastic_work+=w*layer.state.work;
  s.hardening_energy+=w*.5*p->hardening*layer.state.kappa*layer.state.kappa;
  s.maximum_kappa=fmax(s.maximum_kappa,layer.state.kappa);s.maximum_trial_ratio=fmax(s.maximum_trial_ratio,layer.trial_ratio);s.maximum_equivalent=fmax(s.maximum_equivalent,layer.equivalent_stress);
  if(layer.yielded){s.yielded=true;s.layers_yielded++;}
  if(k==0)memcpy(s.bottom_stress,layer.stress,sizeof s.bottom_stress);
  if(k+1==rule->n)memcpy(s.top_stress,layer.stress,sizeof s.top_stress);
 }
 memcpy(fresh,next,rule->n*sizeof *fresh);*out=s;return lab_result(LAB_OK,0,"layered shell section evaluated; not committed");
}
