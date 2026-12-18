#include "reduced_internal.h"
#include "internal.h"
#include <math.h>
#include <string.h>
#define SD 24
static LabResult geometry(const LabVec3 p[4],LabVec3 f[3],double *a,double *b){
 LabVec3 x=lab_sub(p[1],p[0]),y=lab_sub(p[3],p[0]);LabResult r=lab_element_frame(x,y,f);if(r.code)return r;
 *a=sqrt(lab_dot(x,x));*b=sqrt(lab_dot(y,y));double scale=fmax(*a,*b);
 LabVec3 diagonal=lab_sub(p[2],lab_add(p[1],lab_sub(p[3],p[0])));
 if(fabs(lab_dot(x,y))>1e-9*(*a)*(*b)||sqrt(lab_dot(diagonal,diagonal))>1e-9*scale||fmin(*a,*b)<1e-10||scale/fmin(*a,*b)>1e4)return lab_result(LAB_FEM_BAD_ELEMENT,0,"shell supports nondegenerate rectangular planar quads; skew/warped/inverted geometry rejected");
 return lab_result(LAB_OK,0,"flat rectangular shell frame");
}
LabResult lab_shell_geometry(const LabVec3 p[4],LabVec3 f[3],double *a,double *b){return geometry(p,f,a,b);}
static void shape(double xi,double eta,double a,double b,double n[4],double dx[4],double dy[4]){
 const double sx[4]={-1,1,1,-1},sy[4]={-1,-1,1,1};
 for(unsigned i=0;i<4;i++){n[i]=(1+sx[i]*xi)*(1+sy[i]*eta)/4;dx[i]=sx[i]*(1+sy[i]*eta)/(2*a);dy[i]=sy[i]*(1+sx[i]*xi)/(2*b);}
}
static void strains(double xi,double eta,double a,double b,double bm[3][SD],double bb[3][SD],double bs[2][SD],double drill[SD]){
 double n[4],dx[4],dy[4];shape(xi,eta,a,b,n,dx,dy);
 memset(bm,0,3*SD*sizeof(double));memset(bb,0,3*SD*sizeof(double));memset(bs,0,2*SD*sizeof(double));memset(drill,0,SD*sizeof(double));
 for(unsigned i=0;i<4;i++){
  unsigned k=6*i;bm[0][k]=dx[i];bm[1][k+1]=dy[i];bm[2][k]=dy[i];bm[2][k+1]=dx[i];
  bb[0][k+4]=dx[i];bb[1][k+3]=-dy[i];bb[2][k+4]=dy[i];bb[2][k+3]=-dx[i];
  drill[k]=.5*dy[i];drill[k+1]=-.5*dx[i];drill[k+5]=n[i];
 }
 /* MITC4 transverse shear: tie gamma_x at (0,+/-1), gamma_y at (+/-1,0).
    Cartesian = covariant components up to constant rectangular metric factors. */
 for(unsigned end=0;end<2;end++){
  double t=end?1:-1,wx=(1+t*eta)/2,wy=(1+t*xi)/2;
  shape(0,t,a,b,n,dx,dy);for(unsigned i=0;i<4;i++){bs[0][6*i+2]+=wx*dx[i];bs[0][6*i+4]+=wx*n[i];}
  shape(t,0,a,b,n,dx,dy);for(unsigned i=0;i<4;i++){bs[1][6*i+2]+=wy*dy[i];bs[1][6*i+3]-=wy*n[i];}
 }
}
/* The same B matrices for the layered nonlinear element (Phase 25A): one definition of the kinematics for the elastic and the plastic path. */
void lab_shell_local_strains(double xi,double eta,double a,double b,double bm[3][24],double bb[3][24],double bs[2][24],double drill[24]){strains(xi,eta,a,b,bm,bb,bs,drill);}
static void material(double e,double nu,double d[3][3]){
 memset(d,0,9*sizeof(double));double c=e/(1-nu*nu);d[0][0]=d[1][1]=c;d[0][1]=d[1][0]=nu*c;d[2][2]=e/(2*(1+nu));
}
LabResult lab_shell_element(const LabVec3 p[4],double t,double e,double nu,double rho,double *k,double *mass,LabVec3 f[3]){
 double a,b;LabResult r=geometry(p,f,&a,&b);if(r.code)return r;
 if(!isfinite(t)||t<=0||!isfinite(e)||e<=0||!isfinite(nu)||nu<=-1||nu>=.5||!isfinite(rho)||rho<=0)return lab_result(LAB_INVALID,0,"invalid shell thickness/material");
 double local[SD*SD]={0},m[SD*SD]={0},d[3][3];material(e,nu,d);
 for(unsigned q=0;q<4;q++){
  double xi=(q&1?1:-1)/sqrt(3.),eta=(q&2?1:-1)/sqrt(3.),w=a*b/4,n[4],dx[4],dy[4],bm[3][SD],bb[3][SD],bs[2][SD],drill[SD];
  shape(xi,eta,a,b,n,dx,dy);strains(xi,eta,a,b,bm,bb,bs,drill);
  for(unsigned i=0;i<SD;i++)for(unsigned j=0;j<SD;j++){
   double v=0;for(unsigned u=0;u<3;u++)for(unsigned z=0;z<3;z++)v+=d[u][z]*(t*bm[u][i]*bm[z][j]+t*t*t/12*bb[u][i]*bb[z][j]);
   for(unsigned u=0;u<2;u++)v+=5./6*d[2][2]*t*bs[u][i]*bs[u][j];
   /* Explicit drilling constraint, not a physical membrane/bending term. */
   v+=1e-3*d[2][2]*t*drill[i]*drill[j];local[SD*i+j]+=w*v;
  }
  for(unsigned i=0;i<4;i++)for(unsigned j=0;j<4;j++)for(unsigned c=0;c<6;c++)m[(6*i+c)*SD+6*j+c]+=w*rho*n[i]*n[j]*(c<3?t:t*t*t/12*(c==5?1e-3:1));
 }
 lab_element_transform(4,f,local,k);lab_element_transform(4,f,m,mass);return lab_result(LAB_OK,0,"rectangular MITC4 shear / Q4 membrane-bending shell");
}
static double vm(const double s[3]){return sqrt(fmax(0,s[0]*s[0]+s[1]*s[1]-s[0]*s[1]+3*s[2]*s[2]));}
LabResult lab_shell_recover(const LabVec3 p[4],double t,double e,double nu,const double *u,LabReducedElementResult *out,double *kg){
 LabVec3 f[3];double a,b;LabResult r=geometry(p,f,&a,&b);if(r.code)return r;
 double local[SD],d[3][3],geometric[SD*SD]={0};lab_element_local_vector(4,f,u,local);material(e,nu,d);memset(out,0,sizeof *out);
 for(unsigned q=0;q<5;q++){
  double xi=q<4?(q&1?1:-1)/sqrt(3.):0,eta=q<4?(q&2?1:-1)/sqrt(3.):0;
  double bm[3][SD],bb[3][SD],bs[2][SD],drill[SD],eps[3]={0},curv[3]={0},stress[3]={0},bend[3]={0};
  strains(xi,eta,a,b,bm,bb,bs,drill);
  for(unsigned i=0;i<3;i++)for(unsigned j=0;j<SD;j++){eps[i]+=bm[i][j]*local[j];curv[i]+=bb[i][j]*local[j];}
  for(unsigned i=0;i<3;i++)for(unsigned j=0;j<3;j++){stress[i]+=d[i][j]*eps[j];bend[i]+=d[i][j]*curv[j];}
  if(q==4){for(unsigned i=0;i<3;i++){out->membrane[i]=stress[i]*t;out->bending[i]=bend[i]*t*t*t/12;out->mid[i]=stress[i];out->top[i]=stress[i]+t/2*bend[i];out->bottom[i]=stress[i]-t/2*bend[i];}for(unsigned i=0;i<2;i++)for(unsigned j=0;j<SD;j++)out->shear[i]+=5./6*d[2][2]*t*bs[i][j]*local[j];out->maximum_stress=fmax(vm(out->top),vm(out->bottom));}
  else if(kg){
   double n[4],dx[4],dy[4];shape(xi,eta,a,b,n,dx,dy);
   for(unsigned i=0;i<4;i++)for(unsigned j=0;j<4;j++){
    double v=(stress[0]*dx[i]*dx[j]+stress[1]*dy[i]*dy[j]+stress[2]*(dx[i]*dy[j]+dy[i]*dx[j]))*t*a*b/4;
    for(unsigned c=0;c<5;c++)geometric[(6*i+c)*SD+6*j+c]+=v*(c<3?1:t*t/12);
   }
  }
 }
 if(kg)lab_element_transform(4,f,geometric,kg);
 return lab_result(LAB_OK,0,"raw shell centroid membrane/moment/top/bottom; initial stress geometric stiffness");
}

/* Rigid offset condensation. r points from the shared reference DOF to the
   physical midsurface: u_p=u_r+theta cross r, f_r=T^T f_p. Consequently
   m_r=m_p+r cross f_p. Apply the identical congruence to K, M and Kg. */
LabVec3 lab_reduced_point(const LabReducedMesh *m,const LabReducedElement *e,unsigned n){return lab_add(m->nodes[e->node[n]],e->offset[n]);}
LabVec3 lab_reduced_translation(const LabReducedElement *e,unsigned n,const double v[6]){return lab_add((LabVec3){v[0],v[1],v[2]},lab_cross((LabVec3){v[3],v[4],v[5]},e->offset[n]));}
void lab_shell_offset_vector(const LabReducedElement *e,const double *reference,double *physical){
 for(unsigned n=0;n<4;n++){const double *v=reference+6*n;LabVec3 shift=lab_cross((LabVec3){v[3],v[4],v[5]},e->offset[n]);double copy[6]={v[0]+shift.x,v[1]+shift.y,v[2]+shift.z,v[3],v[4],v[5]};memcpy(physical+6*n,copy,sizeof copy);}
}
void lab_shell_offset_matrix(const LabReducedElement *e,double *matrix){
 bool offset=false;for(unsigned n=0;n<4;n++)offset=offset||lab_dot(e->offset[n],e->offset[n])>0;if(!offset)return;
 double right[576];memcpy(right,matrix,sizeof right);
 for(unsigned n=0;n<4;n++){LabVec3 r=e->offset[n];double b[3][3]={{0,r.z,-r.y},{-r.z,0,r.x},{r.y,-r.x,0}};
  for(unsigned row=0;row<24;row++)for(unsigned j=0;j<3;j++)for(unsigned k=0;k<3;k++)right[24*row+6*n+3+j]+=matrix[24*row+6*n+k]*b[k][j];
 }
 memcpy(matrix,right,sizeof right);
 for(unsigned n=0;n<4;n++){LabVec3 r=e->offset[n];double b[3][3]={{0,r.z,-r.y},{-r.z,0,r.x},{r.y,-r.x,0}};
  for(unsigned col=0;col<24;col++)for(unsigned j=0;j<3;j++)for(unsigned k=0;k<3;k++)matrix[24*(6*n+3+j)+col]+=b[k][j]*right[24*(6*n+k)+col];
 }
}
LabResult lab_reduced_shell_element(const LabReducedMesh *m,const LabReducedElement *e,double young,double poisson,double density,double *k,double *mass){
 LabVec3 p[4],frame[3];for(unsigned n=0;n<4;n++)p[n]=lab_reduced_point(m,e,n);
 LabResult st=lab_shell_element(p,e->thickness,young,poisson,density,k,mass,frame);if(!st.code){lab_shell_offset_matrix(e,k);lab_shell_offset_matrix(e,mass);}return st;
}

/* The same reference membrane/bending/MITC shear/drilling bilinear forms used
   above, separated for corotational energy and its diagnostics. */
void lab_shell_local_parts(double a,double b,double t,double e,double nu,double parts[4][576]){
 memset(parts,0,4*576*sizeof(double));double d[3][3];material(e,nu,d);
 for(unsigned q=0;q<4;q++){
  double bm[3][24],bb[3][24],bs[2][24],drill[24];
  strains((q&1?1:-1)/sqrt(3.),(q&2?1:-1)/sqrt(3.),a,b,bm,bb,bs,drill);
  for(unsigned i=0;i<24;i++)for(unsigned j=0;j<24;j++){
   unsigned at=24*i+j;double w=a*b/4;
   for(unsigned u=0;u<3;u++)for(unsigned v=0;v<3;v++){
    parts[0][at]+=w*d[u][v]*t*bm[u][i]*bm[v][j];
    parts[1][at]+=w*d[u][v]*t*t*t/12*bb[u][i]*bb[v][j];
   }
   for(unsigned u=0;u<2;u++)parts[2][at]+=w*5./6*d[2][2]*t*bs[u][i]*bs[u][j];
   parts[3][at]+=w*1e-3*d[2][2]*t*drill[i]*drill[j];
  }
 }
}
