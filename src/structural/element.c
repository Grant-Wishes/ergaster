#include "lab/structural.h"
#include "internal.h"
#include <math.h>
#include <string.h>
LabResult lab_fem_constitutive(double e,double nu,double d[6][6]){
 if(!d||!isfinite(e)||e<=0||!isfinite(nu)||nu<=-1||nu>=.5)return lab_result(LAB_FEM_INVALID_MATERIAL,0,"FEM_INVALID_MATERIAL");
 memset(d,0,36*sizeof(double));double mu=e/(2*(1+nu)),lambda=e*nu/((1+nu)*(1-2*nu));
 for(unsigned i=0;i<3;i++)for(unsigned j=0;j<3;j++)d[i][j]=lambda+(i==j?2*mu:0);
 for(unsigned i=3;i<6;i++)d[i][i]=mu;
 return lab_result(LAB_OK,0,"isotropic elasticity");
}
LabResult lab_fem_element(const LabVec3 p[4],double e,double nu,double b[6][12],double k[12][12],double *volume){
 double d[6][6];LabResult r=lab_fem_constitutive(e,nu,d);if(r.code)return r;
 LabVec3 a=lab_sub(p[1],p[0]),c=lab_sub(p[2],p[0]),z=lab_sub(p[3],p[0]);double det=lab_dot(a,lab_cross(c,z));
 if(!isfinite(det)||det<=0)return lab_result(LAB_FEM_BAD_ELEMENT,0,"FEM_BAD_ELEMENT: nonpositive Jacobian");
 LabVec3 g[4];g[1]=lab_mul(lab_cross(c,z),1/det);g[2]=lab_mul(lab_cross(z,a),1/det);g[3]=lab_mul(lab_cross(a,c),1/det);g[0]=lab_mul(lab_add(lab_add(g[1],g[2]),g[3]),-1);
 memset(b,0,72*sizeof(double));memset(k,0,144*sizeof(double));*volume=det/6;
 for(unsigned i=0;i<4;i++){unsigned j=3*i;b[0][j]=g[i].x;b[1][j+1]=g[i].y;b[2][j+2]=g[i].z;b[3][j]=g[i].y;b[3][j+1]=g[i].x;b[4][j+1]=g[i].z;b[4][j+2]=g[i].y;b[5][j]=g[i].z;b[5][j+2]=g[i].x;}
 double db[6][12]={{0}};for(unsigned i=0;i<6;i++)for(unsigned j=0;j<12;j++)for(unsigned q=0;q<6;q++)db[i][j]+=d[i][q]*b[q][j];
 for(unsigned i=0;i<12;i++)for(unsigned j=0;j<12;j++)for(unsigned q=0;q<6;q++)k[i][j]+=b[q][i]*db[q][j]*(*volume);
 return lab_result(LAB_OK,0,"T4 constant strain element");
}
