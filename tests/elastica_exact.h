#ifndef LAB_TEST_ELASTICA_EXACT_H
#define LAB_TEST_ELASTICA_EXACT_H
/* Exact Euler elastica of the cantilever with a dead axial end load (shared by test_elastica and test_arc_length).
   p = sin(alpha/2), alpha the tip rotation:  P/Pcr_Euler = (2K(p)/pi)^2,  w/L = 2p/K(p),  u/L = 2(1 - E(p)/K(p)).
   K, E (complete, AGM) and the incomplete F(phi,p), E(phi,p) (Carlson R_F/R_D). */
#include <math.h>
#define EL_PI 3.14159265358979323846
static inline double el_rf(double x,double y,double z){
 for(int i=0;i<64;i++){
  double lx=sqrt(x),ly=sqrt(y),lz=sqrt(z),lambda=lx*(ly+lz)+ly*lz;x=.25*(x+lambda);y=.25*(y+lambda);z=.25*(z+lambda);
  double mean=(x+y+z)/3,dx=(mean-x)/mean,dy=(mean-y)/mean,dz=(mean-z)/mean;
  if(fmax(fmax(fabs(dx),fabs(dy)),fabs(dz))<1e-4){
   double e2=dx*dy-dz*dz,e3=dx*dy*dz;
   return (1-e2/10+e3/14+e2*e2/24-3*e2*e3/44)/sqrt(mean);
  }
 }
 return NAN;
}
static inline double el_rd(double x,double y,double z){
 double sum=0,fac=1;
 for(int i=0;i<64;i++){
  double lx=sqrt(x),ly=sqrt(y),lz=sqrt(z),lambda=lx*(ly+lz)+ly*lz;sum+=fac/(lz*(z+lambda));fac*=.25;x=.25*(x+lambda);y=.25*(y+lambda);z=.25*(z+lambda);
  double mean=.2*(x+y+3*z),dx=(mean-x)/mean,dy=(mean-y)/mean,dz=(mean-z)/mean;
  if(fmax(fmax(fabs(dx),fabs(dy)),fabs(dz))<1e-4){
   double ea=dx*dy,eb=dz*dz,ec=ea-eb,ed=ea-6*eb,ee=ed+ec+ec;
   return 3*sum+fac*(1+ed*(-3./14+9./88*ed-9./52*dz*ee)+dz*(ee/6+dz*(-9./22*ec+3./26*dz*ea)))/(mean*sqrt(mean));
  }
 }
 return NAN;
}
static inline double el_K(double p){double a=1,b=sqrt(1-p*p);for(int i=0;i<64&&fabs(a-b)>1e-16*a;i++){double t=.5*(a+b);b=sqrt(a*b);a=t;}return EL_PI/(2*a);}
static inline double el_E(double p){
 double a=1,b=sqrt(1-p*p),c=p,sum=.5*c*c,power=.5;
 for(int i=0;i<64&&fabs(c)>1e-15;i++){double t=.5*(a+b);c=.5*(a-b);b=sqrt(a*b);a=t;power*=2;sum+=power*c*c;}
 return EL_PI/(2*a)*(1-sum);
}
static inline double el_F(double phi,double p){double s=sin(phi),c=cos(phi);return s*el_rf(c*c,1-p*p*s*s,1);}
static inline double el_Einc(double phi,double p){double s=sin(phi),c=cos(phi),q=1-p*p*s*s;return s*el_rf(c*c,q,1)-p*p*s*s*s/3*el_rd(c*c,q,1);}

typedef struct {double alpha,deflection,shortening,p;} Exact;
/* Exact elastica for P/Pcr_Euler = ratio (> 1). */
static inline Exact elastica(double ratio){
 double target=EL_PI/2*sqrt(ratio),lo=0,hi=.999999;
 for(int i=0;i<200;i++){double mid=.5*(lo+hi);if(el_K(mid)<target)lo=mid;else hi=mid;}
 double p=.5*(lo+hi),k=el_K(p);
 return (Exact){.alpha=2*asin(p),.deflection=2*p/k,.shortening=2*(1-el_E(p)/k),.p=p};
}
#endif
