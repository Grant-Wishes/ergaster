#include "reduced_internal.h"
#include "internal.h"
#include <math.h>
#include <string.h>
static void pair(double *a,unsigned i,unsigned j,double v){a[i*12+i]+=v;a[j*12+j]+=v;a[i*12+j]-=v;a[j*12+i]-=v;}
LabResult lab_beam_element(double l,const LabSectionProperties *s,double e,double nu,double rho,double *k,double *m){
 if(!s||!k||!m||!isfinite(l)||l<=1e-12||!isfinite(e)||e<=0||!isfinite(nu)||nu<=-1||nu>=.5||!isfinite(rho)||rho<=0)return lab_result(LAB_INVALID,0,"invalid beam element/material");
 memset(k,0,144*sizeof *k);memset(m,0,144*sizeof *m);double g=e/(2*(1+nu));
 pair(k,0,6,e*s->area/l);pair(k,3,9,g*s->j/l);
 for(unsigned plane=0;plane<2;plane++){
  double inertia=plane?s->iy:s->iz,area=plane?s->az:s->ay,sign=plane?-1:1,phi=12*e*inertia/(g*area*l*l),c=e*inertia/(l*l*l*(1+phi));
  unsigned ix[4]={plane?2:1,plane?4:5,plane?8:7,plane?10:11};
  double a[4][4]={{12,6*l*sign,-12,6*l*sign},{6*l*sign,(4+phi)*l*l,-6*l*sign,(2-phi)*l*l},{-12,-6*l*sign,12,-6*l*sign},{6*l*sign,(2-phi)*l*l,-6*l*sign,(4+phi)*l*l}};
  for(unsigned i=0;i<4;i++)for(unsigned j=0;j<4;j++)k[ix[i]*12+ix[j]]+=c*a[i][j];
 }
 /* Consistent linear translation/section-rotation inertia. Under length refinement
    this converges to Timoshenko kinetic energy, including rotary inertia. */
 double inertia[6]={s->area,s->area,s->area,s->iy+s->iz,s->iy,s->iz};
 for(unsigned d=0;d<6;d++)for(unsigned a=0;a<2;a++)for(unsigned b=0;b<2;b++)m[(6*a+d)*12+6*b+d]=rho*inertia[d]*l*(a==b?2:1)/6;
 return lab_result(LAB_OK,0,"locking-free two-node Timoshenko stiffness");
}
void lab_beam_geometric(double l,double force,double *kg){
 memset(kg,0,144*sizeof *kg);
 /* Initial axial stress, Hermite transverse slopes; tension is positive KG. */
 for(unsigned plane=0;plane<2;plane++){
  double sign=plane?-1:1,a[4][4]={{36,3*l*sign,-36,3*l*sign},{3*l*sign,4*l*l,-3*l*sign,-l*l},{-36,-3*l*sign,36,-3*l*sign},{3*l*sign,-l*l,-3*l*sign,4*l*l}};
  unsigned ix[4]={plane?2:1,plane?4:5,plane?8:7,plane?10:11};
  for(unsigned i=0;i<4;i++)for(unsigned j=0;j<4;j++)kg[ix[i]*12+ix[j]]=force/(30*l)*a[i][j];
 }
}
