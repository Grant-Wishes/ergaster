#include "lab/structural_metrics.h"
#include "internal.h"
#include <math.h>
#include <string.h>
static double vm(const double s[6]){return sqrt(.5*(pow(s[0]-s[1],2)+pow(s[1]-s[2],2)+pow(s[2]-s[0],2))+3*(s[3]*s[3]+s[4]*s[4]+s[5]*s[5]));}
static bool sample(const LabStructuralResult *r,LabVec3 point,double stress[6]){
 for(size_t i=0;i<r->mesh.element_count;i++){const LabFemTet *t=r->mesh.elements+i;LabVec3 a=r->mesh.nodes[t->node[0]],b=lab_sub(r->mesh.nodes[t->node[1]],a),c=lab_sub(r->mesh.nodes[t->node[2]],a),d=lab_sub(r->mesh.nodes[t->node[3]],a),q=lab_sub(point,a);double det=lab_dot(b,lab_cross(c,d));if(!(det>0))continue;double l[4];l[1]=lab_dot(q,lab_cross(c,d))/det;l[2]=lab_dot(b,lab_cross(q,d))/det;l[3]=lab_dot(b,lab_cross(c,q))/det;l[0]=1-l[1]-l[2]-l[3];bool inside=true;for(unsigned j=0;j<4;j++)inside=inside&&l[j]>=-1e-9&&l[j]<=1+1e-9;if(!inside)continue;
  const LabFemElementResult *s=r->elements+i;memset(stress,0,6*sizeof(double));if(r->mesh.order!=2){memcpy(stress,s->stress,6*sizeof(double));return true;}
  /* The affine stress field of an affine T10 is determined by its four quadrature samples. */
  const double delta=.44721359549995793928;for(unsigned j=0;j<4;j++){double w=.25+(l[j]-.25)/delta;for(unsigned k=0;k<6;k++)stress[k]+=w*s->integration_stress[j][k];}return true;
 }return false;
}
LabResult lab_structural_linearize(const LabStructuralResult *r,LabVec3 start,LabVec3 end,unsigned intervals,LabStressLinearization *out){
 if(!r||r->reduced||r->nonlinear||r->mode_count||!out||intervals<2||intervals>256||intervals%2||!isfinite(start.x+start.y+start.z+end.x+end.y+end.z))return lab_result(LAB_INVALID,0,"linearization requires a linear solid result and 2..256 even path intervals");
 LabVec3 d=lab_sub(end,start);if(lab_dot(d,d)<=1e-24)return lab_result(LAB_INVALID,r->study,"nonzero stress classification path required");LabStressLinearization v={.global_raw_peak=r->diagnostics.maximum_stress,.samples=intervals+1};
 for(unsigned i=0;i<=intervals;i++){double t=(double)i/intervals,w=(i==0||i==intervals?1:i%2?4:2)/(3.0*intervals),s[6];if(!sample(r,lab_add(start,lab_mul(d,t)),s))return lab_result(LAB_REFERENCE_MISSING,r->study,"stress linearization path leaves the solid");for(unsigned k=0;k<6;k++){v.membrane[k]+=w*s[k];v.bending[k]+=6*w*(t-.5)*s[k];}v.path_raw_peak=fmax(v.path_raw_peak,vm(s));}
 v.membrane_vm=vm(v.membrane);double plus[6],minus[6];for(unsigned k=0;k<6;k++){plus[k]=v.membrane[k]+v.bending[k];minus[k]=v.membrane[k]-v.bending[k];}v.linearized_vm=fmax(vm(plus),vm(minus));*out=v;return lab_result(LAB_OK,r->study,"membrane and linear bending tensor integrated; not a peak replacement");
}
