#include "lab/nonlinear_shell.h"
#include "reduced_internal.h"
#include "internal.h"
#include <math.h>
#include <stdlib.h>
#include <string.h>
/* Corotational MITC4 kinematics, differentiated exactly in double.
   Every local coordinate depends on few quantities, never on all 24 DOFs:
   the current frame is a function of the two mean edge vectors w=(A,B) (6
   variables, linear in the 12 translations); a deformation coordinate d_a is
   bilinear in the frame and s_a=x_a-c (w + 3 variables); a rotation coordinate
   phi_a=log(Ec exp(theta_a) R0) depends on w and theta_a only (6+3 variables).
   Jets therefore carry 3, 6 or 9 variables (packed second derivatives) instead
   of a 24x24 Hessian, and the chain to the 24 element DOFs is the exact linear
   map w=W u_t, s_a=u_a-mean(u), theta_a=theta_a. Force and tangent:
   f=J^T K q, K_t=J^T K J + sum_i (Kq)_i H_i, no differencing, no omitted term.
   K is block diagonal in the in-plane {dx,dy,phiz} and out-of-plane
   {dz,phix,phiy} groups of every node, which the contraction exploits. */
#define JN 3
#include "nonlinear_shell_jet.h"
#undef JN
#define JN 6
#include "nonlinear_shell_jet.h"
#undef JN
#define JN 9
#include "nonlinear_shell_jet.h"
#undef JN
void lab_shell_local_parts(double a,double b,double t,double e,double nu,double parts[4][576]);
void lab_shell_local_strains(double xi,double eta,double a,double b,double bm[3][24],double bb[3][24],double bs[2][24],double drill[24]);
/* The large frames below (jets, scratch forms) must not stack: keep them in separate calls. */
#if defined(__GNUC__)||defined(__clang__)
#define NOINLINE __attribute__((noinline))
#else
#define NOINLINE
#endif
static const unsigned char GROUP_OF[6]={0,0,1,1,1,0},POSITION_OF[6]={0,1,0,1,2,2},PART_GROUP[4]={0,1,1,0};
static const double WA[4]={-.5,.5,.5,-.5},WB[4]={-.5,-.5,.5,.5};
typedef struct LabNonlinearShellStiffness {double a,b,thickness,young,poisson,part[4][144],total[2][144];} Stiffness;
/* point/offset: reference nodes and X-c0; A0,B0,N0=A0xB0 and the reference frame e0 (built exactly as the current
   frame) give cancellation-free current-minus-reference frame vectors; gap=e0-axes and shift=gap.offset are the
   (rounding-sized) mismatch between that frame and the edge-based reference frame, a smooth constant. */
struct LabNonlinearShellReference {bool valid;double a,b,thickness,young,poisson,center[3],axes[3][3],point[4][3],offset[4][3],A0[3],B0[3],N0[3],norm_a,norm_n,e0[3][3],gap[3][3],shift[4][3];int slot;const Stiffness *stiffness;bool plastic;LabConstitutiveProperties material;const LabShellRule *rule;};
struct LabNonlinearShellTable {uint64_t hash;size_t count,unique;LabNonlinearShellReference *reference;Stiffness *stiffness;LabShellRule rule;};
static inline unsigned h6(unsigned i,unsigned j){return 5*i-i*(i-1)/2+j;}
static inline unsigned h9(unsigned i,unsigned j){return 8*i-i*(i-1)/2+j;}
/* p = P(z), d1 = P'(z), d2 = P''(z) for P = sum c[k] z^k, k<=degree. */
static void horner(const double *c,unsigned degree,double z,double *p,double *d1,double *d2){
 double v=c[degree],a=0,b=0;
 for(unsigned k=degree;k-->0;){b=b*z+2*a;a=a*z+v;v=v*z+c[k];}
 *p=v;*d1=a;*d2=b;
}
/* Rodrigues R=I+a(z)[th]x+b(z)[th]x^2, z=|th|^2: a,a',a'',b,b',b''. Power series
   (with derivatives) below z=1 avoids the 1-cos(x) cancellation of the closed form. */
static void rotation_coefficients(double z,double out[6]){
 if(z<1){
  double ca[13],cb[13],factorial=1,sign=1;
  for(unsigned k=0;k<13;k++){ca[k]=sign/factorial;cb[k]=sign/(factorial*(2*k+2));factorial*=(2.*k+2)*(2.*k+3);sign=-sign;}
  horner(ca,12,z,out,out+1,out+2);horner(cb,12,z,out+3,out+4,out+5);
 }else{
  double x=sqrt(z),s=sin(x),c=cos(x);
  out[0]=s/x;out[1]=(x*c-s)/(2*x*x*x);out[2]=(-x*x*s-3*x*c+3*s)/(4*x*x*x*x*x);
  out[3]=(1-c)/z;out[4]=(x*s-2*(1-c))/(2*z*z);out[5]=(x*x*c-5*x*s+8*(1-c))/(4*z*z*z);
 }
}
/* f(c)=phi/(2 sin phi), c=cos phi: f, df/dc, d2f/dc2. Series in y=1-c (radius 2)
   near the identity, closed form elsewhere (c<=.75). */
static void logarithm_coefficients(double c,double out[3]){
 double y=1-c;
 if(y<.25){
  double s[21],r=1,scale=.5;
  for(unsigned k=0;k<21;k++){s[k]=scale*r;r*=(2.*k+2)/(2.*k+3);scale*=.5;}
  double f,d1,d2;horner(s,20,y,&f,&d1,&d2);out[0]=f;out[1]=-d1;out[2]=d2;
 }else{
  double s2=1-c*c,s=sqrt(s2),a=acos(c);
  out[0]=.5*a/s;out[1]=-.5/s2+.5*a*c/(s2*s);out[2]=-1.5*c/(s2*s2)+.5*a/(s2*s)+1.5*a*c*c/(s2*s2*s);
 }
}
static void invsqrt6(Jet6 *c,const Jet6 *a){double s=1/sqrt(a->v);jet6_unary(c,a,s,-.5*s/a->v,.75*s/(a->v*a->v));}
static void dot6(Jet6 *c,const Jet6 a[3],const Jet6 b[3]){jet6_constant(c,0);for(unsigned i=0;i<3;i++)jet6_mul_add(c,a+i,b+i);}
static void cross6(Jet6 c[3],const Jet6 a[3],const Jet6 b[3]){
 for(unsigned i=0;i<3;i++){jet6_constant(c+i,0);jet6_mul_add(c+i,a+(i+1)%3,b+(i+2)%3);Jet6 t;jet6_constant(&t,0);jet6_mul_add(&t,a+(i+2)%3,b+(i+1)%3);jet6_axpy(c+i,-1,&t);}
}
/* c += a(w)*b(theta), both over the 9 variables (w, theta); packed Hessian order of Jet9. */
static void mul63_add(Jet9 *c,const Jet6 *a,const Jet3 *b){
 c->v+=a->v*b->v;
 for(unsigned m=0;m<6;m++)c->g[m]+=a->g[m]*b->v;
 for(unsigned m=0;m<3;m++)c->g[6+m]+=a->v*b->g[m];
 unsigned k=0;
 for(unsigned i=0;i<6;i++)for(unsigned j=i;j<6;j++,k++)c->h[h9(i,j)]+=a->h[k]*b->v;
 k=0;
 for(unsigned i=0;i<3;i++)for(unsigned j=i;j<3;j++,k++)c->h[h9(6+i,6+j)]+=a->v*b->h[k];
 for(unsigned i=0;i<6;i++)for(unsigned j=0;j<3;j++)c->h[h9(i,6+j)]+=a->g[i]*b->g[j];
}
NOINLINE static LabResult stiffness_build(Stiffness *s,double a,double b,double t,double e,double nu){
 double parts[4][576];lab_shell_local_parts(a,b,t,e,nu,parts);
 memset(s,0,sizeof *s);s->a=a;s->b=b;s->thickness=t;s->young=e;s->poisson=nu;
 for(unsigned p=0;p<4;p++)for(unsigned i=0;i<24;i++)for(unsigned j=0;j<24;j++){
  double v=parts[p][24*i+j];
  if(GROUP_OF[i%6]!=PART_GROUP[p]||GROUP_OF[j%6]!=PART_GROUP[p]){if(v!=0)return lab_result(LAB_INVALID,0,"shell reference form couples the in-plane and out-of-plane groups");continue;}
  s->part[p][12*(3*(i/6)+POSITION_OF[i%6])+3*(j/6)+POSITION_OF[j%6]]=v;
 }
 /* Exactly symmetric forms: the tangent contraction below is symmetric by construction. */
 for(unsigned p=0;p<4;p++)for(unsigned i=0;i<12;i++)for(unsigned j=0;j<i;j++){double v=.5*(s->part[p][12*i+j]+s->part[p][12*j+i]);s->part[p][12*i+j]=s->part[p][12*j+i]=v;}
 for(unsigned p=0;p<4;p++)for(unsigned k=0;k<144;k++)s->total[PART_GROUP[p]][k]+=s->part[p][k];
 return lab_result(LAB_OK,0,"separated reference forms");
}
/* Same validity rules as the linear lab_shell_element, without its stiffness/mass work. */
static LabResult reference_init(LabNonlinearShellReference *r,const LabVec3 p[4],double t,double e,double nu){
 LabVec3 f[3];double a,b;LabResult st=lab_shell_geometry(p,f,&a,&b);if(st.code)return st;
 if(!isfinite(t)||t<=0||!isfinite(e)||e<=0||!isfinite(nu)||nu<=-1||nu>=.5)return lab_result(LAB_INVALID,0,"invalid shell thickness/material");
 memset(r,0,sizeof *r);r->a=a;r->b=b;r->thickness=t;r->young=e;r->poisson=nu;r->slot=-1;
 double axes[3][3]={{f[0].x,f[0].y,f[0].z},{f[1].x,f[1].y,f[1].z},{f[2].x,f[2].y,f[2].z}};memcpy(r->axes,axes,sizeof axes);
 for(unsigned n=0;n<4;n++){double xyz[3]={p[n].x,p[n].y,p[n].z};for(unsigned j=0;j<3;j++){r->point[n][j]=xyz[j];r->center[j]+=.25*xyz[j];}}

 for(unsigned n=0;n<4;n++)for(unsigned j=0;j<3;j++)r->offset[n][j]=r->point[n][j]-r->center[j];
 for(unsigned j=0;j<3;j++){r->A0[j]=((r->point[1][j]-r->point[0][j])+(r->point[2][j]-r->point[3][j]))*.5;r->B0[j]=((r->point[3][j]-r->point[0][j])+(r->point[2][j]-r->point[1][j]))*.5;}
 r->norm_a=sqrt(r->A0[0]*r->A0[0]+r->A0[1]*r->A0[1]+r->A0[2]*r->A0[2]);
 r->N0[0]=r->A0[1]*r->B0[2]-r->A0[2]*r->B0[1];r->N0[1]=r->A0[2]*r->B0[0]-r->A0[0]*r->B0[2];r->N0[2]=r->A0[0]*r->B0[1]-r->A0[1]*r->B0[0];
 r->norm_n=sqrt(r->N0[0]*r->N0[0]+r->N0[1]*r->N0[1]+r->N0[2]*r->N0[2]);
 for(unsigned j=0;j<3;j++){r->e0[0][j]=r->A0[j]/r->norm_a;r->e0[2][j]=r->N0[j]/r->norm_n;}
 r->e0[1][0]=r->e0[2][1]*r->e0[0][2]-r->e0[2][2]*r->e0[0][1];r->e0[1][1]=r->e0[2][2]*r->e0[0][0]-r->e0[2][0]*r->e0[0][2];r->e0[1][2]=r->e0[2][0]*r->e0[0][1]-r->e0[2][1]*r->e0[0][0];
 for(unsigned i=0;i<3;i++)for(unsigned j=0;j<3;j++)r->gap[i][j]=r->e0[i][j]-axes[i][j];
 for(unsigned n=0;n<4;n++)for(unsigned j=0;j<3;j++){double v=0;for(unsigned k=0;k<3;k++)v+=r->gap[j][k]*r->offset[n][k];r->shift[n][j]=v;}
 r->valid=true;return lab_result(LAB_OK,0,"nonlinear shell reference");
}
static double dot3(const double a[3],const double b[3]){return a[0]*b[0]+a[1]*b[1]+a[2]*b[2];}
static void cross3(const double a[3],const double b[3],double c[3]){c[0]=a[1]*b[2]-a[2]*b[1];c[1]=a[2]*b[0]-a[0]*b[2];c[2]=a[0]*b[1]-a[1]*b[0];}
/* Current-minus-reference frame vectors from the displacement-induced edge increments dA, dB only:
   e(A0+dA)-e(A0) = dA/|A| - A0 (|A|-|A0|)/(|A||A0|), |A|-|A0| = (2 A0.dA + |dA|^2)/(|A|+|A0|),
   and the same for N=AxB (dN = dA x B0 + A0 x dB + dA x dB). No difference of nearly equal O(1) numbers. */
static void frame_increment(const LabNonlinearShellReference *ref,const double dA[3],const double dB[3],double de[3][3]){
 double A[3]={ref->A0[0]+dA[0],ref->A0[1]+dA[1],ref->A0[2]+dA[2]},mA=sqrt(dot3(A,A)),sA=(2*dot3(ref->A0,dA)+dot3(dA,dA))/(mA+ref->norm_a);
 double t1[3],t2[3],t3[3],dN[3],N[3];
 cross3(dA,ref->B0,t1);cross3(ref->A0,dB,t2);cross3(dA,dB,t3);
 for(unsigned k=0;k<3;k++){de[0][k]=dA[k]/mA-ref->A0[k]*sA/(mA*ref->norm_a);dN[k]=(t1[k]+t2[k])+t3[k];N[k]=ref->N0[k]+dN[k];}
 double mN=sqrt(dot3(N,N)),sN=(2*dot3(ref->N0,dN)+dot3(dN,dN))/(mN+ref->norm_n);
 for(unsigned k=0;k<3;k++)de[2][k]=dN[k]/mN-ref->N0[k]*sN/(mN*ref->norm_n);
 /* e2 = e3 x e1:  de3 x e1_0 + e3_0 x de1 + de3 x de1 */
 cross3(de[2],ref->e0[0],t1);cross3(ref->e0[2],de[0],t2);cross3(de[2],de[0],t3);
 for(unsigned k=0;k<3;k++)de[1][k]=(t1[k]+t2[k])+t3[k];
}
/* Local coordinates q (d and phi) in displacement-relative form: every term is O(|u|), so q has
   relative accuracy ~eps in |u| instead of eps/|u|. This (not extended precision) is what keeps the
   energy and the Armijo test usable at small loads. Returns false beyond the logarithm chart. */
static bool incremental_values(const LabNonlinearShellReference *ref,const double u[24],double q[24],double coefficient[4][3]){
 double dA[3],dB[3],ubar[3],du[4][3],de[3][3];
 for(unsigned j=0;j<3;j++){dA[j]=((u[6+j]-u[j])+(u[12+j]-u[18+j]))*.5;dB[j]=((u[18+j]-u[j])+(u[12+j]-u[6+j]))*.5;ubar[j]=((u[j]+u[6+j])+(u[12+j]+u[18+j]))*.25;}
 for(unsigned a=0;a<4;a++)for(unsigned j=0;j<3;j++)du[a][j]=u[6*a+j]-ubar[j];
 frame_increment(ref,dA,dB,de);
 for(unsigned a=0;a<4;a++)for(unsigned j=0;j<3;j++){
  double v=ref->shift[a][j];for(unsigned k=0;k<3;k++)v+=de[j][k]*ref->offset[a][k]+(ref->e0[j][k]+de[j][k])*du[a][k];
  q[6*a+j]=v;
 }
 double dq[3][3];for(unsigned i=0;i<3;i++)for(unsigned j=0;j<3;j++){double v=0;for(unsigned k=0;k<3;k++)v+=(de[i][k]+ref->gap[i][k])*ref->axes[j][k];dq[i][j]=v;}
 for(unsigned a=0;a<4;a++){
  const double *th=u+6*a+3;double z=th[0]*th[0]+th[1]*th[1]+th[2]*th[2],co[6];rotation_coefficients(z,co);
  double tl[3]={dot3(ref->axes[0],th),dot3(ref->axes[1],th),dot3(ref->axes[2],th)},e1[3][3];
  double skew[3][3]={{0,-tl[2],tl[1]},{tl[2],0,-tl[0]},{-tl[1],tl[0],0}};
  for(unsigned i=0;i<3;i++)for(unsigned j=0;j<3;j++)e1[i][j]=co[0]*skew[i][j]+co[3]*(tl[i]*tl[j]-(i==j?z:0));
  double m[3][3];for(unsigned i=0;i<3;i++)for(unsigned j=0;j<3;j++){double v=dq[i][j]+e1[i][j];for(unsigned k=0;k<3;k++)v+=dq[i][k]*e1[k][j];m[i][j]=v;}
  double c=1+.5*((m[0][0]+m[1][1])+m[2][2]);
  if(c<-.95||!isfinite(c))return false;
  logarithm_coefficients(c,coefficient[a]);
  for(unsigned j=0;j<3;j++)q[6*a+3+j]=coefficient[a][0]*(m[(j+2)%3][(j+1)%3]-m[(j+1)%3][(j+2)%3]);
 }
 return true;
}
/* ---- Phase 25A: the layered membrane/bending response ------------------------------------------------------------------------------------------------------------------------
   16 local coordinates carry it: (dx, dy, phix, phiy) of the four nodes, index 4a + c. B (6 x 16) maps them to the generalized strain (membrane strain, curvature) at a Gauss point; the
   section law (shell_plastic.c) gives the resultants (N, M) and the 6 x 6 tangent. f = sum_gp w B^T R,  K = sum_gp w B^T D B, w = ab/4. The matrices B are the ones of the elastic element. */
typedef struct {const LabShellLayerState *committed;LabShellLayerState *trial;} PlasticIO;
typedef struct {
 double force[16],tangent[16][16],energy_total,energy_bending,dissipation,work,hardening,max_kappa,max_ratio,max_strain,membrane[3],bending[3],top[3],bottom[3],max_equivalent;unsigned yielded;
} Layered;
NOINLINE static LabResult layered_response(const LabNonlinearShellReference *ref,const double q[24],const LabShellLayerState *committed,LabShellLayerState *trial,Layered *out){
 const LabShellRule *rule=ref->rule;const unsigned layers=rule->n;double q16[16];
 for(unsigned a=0;a<4;a++){q16[4*a]=q[6*a];q16[4*a+1]=q[6*a+1];q16[4*a+2]=q[6*a+3];q16[4*a+3]=q[6*a+4];}
 Layered l;memset(&l,0,sizeof l);const double w=ref->a*ref->b/4,third=1/sqrt(3.);
 for(unsigned gp=0;gp<4;gp++){
  double bm[3][24],bb[3][24],bs[2][24],drill[24],B[6][16];
  lab_shell_local_strains((gp&1?1:-1)*third,(gp&2?1:-1)*third,ref->a,ref->b,bm,bb,bs,drill);
  for(unsigned r=0;r<3;r++)for(unsigned a=0;a<4;a++){
   B[r][4*a]=bm[r][6*a];B[r][4*a+1]=bm[r][6*a+1];B[r][4*a+2]=bm[r][6*a+3];B[r][4*a+3]=bm[r][6*a+4];
   B[3+r][4*a]=bb[r][6*a];B[3+r][4*a+1]=bb[r][6*a+1];B[3+r][4*a+2]=bb[r][6*a+3];B[3+r][4*a+3]=bb[r][6*a+4];
  }
  double e6[6];for(unsigned r=0;r<6;r++){double v=0;for(unsigned k=0;k<16;k++)v+=B[r][k]*q16[k];e6[r]=v;}
  LabShellSection section;
  LabResult status=lab_shell_section_trial(&ref->material,ref->thickness,rule,e6,e6+3,committed+(size_t)gp*layers,trial+(size_t)gp*layers,&section);if(status.code)return status;
  const double resultant[6]={section.force[0],section.force[1],section.force[2],section.moment[0],section.moment[1],section.moment[2]};
  double DB[6][16];
  for(unsigned r=0;r<6;r++)for(unsigned k=0;k<16;k++){double v=0;for(unsigned c=0;c<6;c++)v+=section.tangent[r][c]*B[c][k];DB[r][k]=v;}
  for(unsigned k=0;k<16;k++){
   double f=0;for(unsigned r=0;r<6;r++)f+=B[r][k]*resultant[r];l.force[k]+=w*f;
   for(unsigned m=0;m<16;m++){double v=0;for(unsigned r=0;r<6;r++)v+=B[r][k]*DB[r][m];l.tangent[k][m]+=w*v;}
  }
  l.energy_total+=w*section.elastic_energy;for(unsigned i=0;i<3;i++)l.energy_bending+=w*.5*section.moment[i]*e6[3+i];
  l.dissipation+=w*section.dissipation;l.work+=w*section.plastic_work;l.hardening+=w*section.hardening_energy;
  l.max_kappa=fmax(l.max_kappa,section.maximum_kappa);l.max_ratio=fmax(l.max_ratio,section.maximum_trial_ratio);l.max_equivalent=fmax(l.max_equivalent,section.maximum_equivalent);l.yielded+=section.layers_yielded;
  for(unsigned i=0;i<3;i++){
   l.membrane[i]+=.25*section.force[i];l.bending[i]+=.25*section.moment[i];l.top[i]+=.25*section.top_stress[i];l.bottom[i]+=.25*section.bottom_stress[i];
   const double scale=i==2?.5:1;   /* engineering shear to tensor shear for the size of the strain */
   l.max_strain=fmax(l.max_strain,scale*fmax(fabs(e6[i]+.5*ref->thickness*e6[3+i]),fabs(e6[i]-.5*ref->thickness*e6[3+i])));
  }
 }
 for(unsigned k=0;k<16;k++)for(unsigned m=0;m<k;m++){const double v=.5*(l.tangent[k][m]+l.tangent[m][k]);l.tangent[k][m]=l.tangent[m][k]=v;}
 *out=l;return lab_result(LAB_OK,0,"layered membrane and bending response");
}
NOINLINE static LabResult evaluate_core(const LabNonlinearShellReference *ref,const Stiffness *K,const double u[24],const PlasticIO *plastic,LabNonlinearShellElement *out){
 double x[4][3],c[3]={0},A[3],B[3];
 for(unsigned a=0;a<4;a++){
  for(unsigned j=0;j<6;j++)if(!isfinite(u[6*a+j]))return lab_result(LAB_NONLINEAR_INVALID_STATE,0,"nonfinite shell state");
  if(hypot(hypot(u[6*a+3],u[6*a+4]),u[6*a+5])>=3.141592653589793-1e-6)return lab_result(LAB_NONLINEAR_INVALID_STATE,0,"total shell rotation vector outside bounded pi chart");
  for(unsigned j=0;j<3;j++)x[a][j]=ref->point[a][j]+u[6*a+j];
 }
 for(unsigned j=0;j<3;j++){c[j]=((x[0][j]+x[1][j])+(x[2][j]+x[3][j]))*.25;A[j]=((x[1][j]-x[0][j])+(x[2][j]-x[3][j]))*.5;B[j]=((x[3][j]-x[0][j])+(x[2][j]-x[1][j]))*.5;}
 /* Current frame as 6-variable jets of w=(A,B): e1=A/|A|, e3=(e1 x B)/|.|, e2=e3 x e1. */
 Jet6 Aj[3],Bj[3],e[3][3],n2,s,raw[3];
 for(unsigned j=0;j<3;j++){jet6_variable(Aj+j,A[j],j);jet6_variable(Bj+j,B[j],3+j);}
 dot6(&n2,Aj,Aj);if(!isfinite(n2.v)||n2.v<1e-24)return lab_result(LAB_FEM_BAD_ELEMENT,0,"collapsed shell chord");
 invsqrt6(&s,&n2);for(unsigned j=0;j<3;j++)jet6_mul(e[0]+j,Aj+j,&s);
 cross6(raw,e[0],Bj);dot6(&n2,raw,raw);if(!isfinite(n2.v)||n2.v<1e-24)return lab_result(LAB_FEM_BAD_ELEMENT,0,"collapsed shell area");
 invsqrt6(&s,&n2);for(unsigned j=0;j<3;j++)jet6_mul(e[2]+j,raw+j,&s);
 cross6(e[1],e[2],e[0]);
 Jet9 jet[24];double q[24],coefficient[4][3];
 if(!incremental_values(ref,u,q,coefficient))return lab_result(LAB_FEM_BAD_ELEMENT,0,"shell director/chord relative rotation exceeds validated chart");
 for(unsigned a=0;a<4;a++){
  /* Translational coordinates d_aj = e_j . (x_a-c) - reference: bilinear in (w, s_a). */
  double rel[3]={x[a][0]-c[0],x[a][1]-c[1],x[a][2]-c[2]};
  for(unsigned j=0;j<3;j++){
   Jet9 *o=jet+6*a+j;jet9_constant(o,0);double value=0;
   for(unsigned k=0;k<3;k++)value+=e[j][k].v*rel[k];
   o->v=value;
   for(unsigned m=0;m<6;m++){double g=0;for(unsigned k=0;k<3;k++)g+=e[j][k].g[m]*rel[k];o->g[m]=g;}
   for(unsigned k=0;k<3;k++)o->g[6+k]=e[j][k].v;
   for(unsigned m=0;m<6;m++)for(unsigned n=m;n<6;n++){double h=0;for(unsigned k=0;k<3;k++)h+=e[j][k].h[h6(m,n)]*rel[k];o->h[h9(m,n)]=h;}
   for(unsigned m=0;m<6;m++)for(unsigned k=0;k<3;k++)o->h[h9(m,6+k)]=e[j][k].g[m];
  }
  /* Rotational coordinates phi_a = log(Ec exp(theta_a) R0) in (w, theta_a). */
  Jet3 th[3],z,ja,jb,rot[3][3],rq[3][3];
  for(unsigned j=0;j<3;j++)jet3_variable(th+j,u[6*a+3+j],j);
  jet3_constant(&z,0);for(unsigned j=0;j<3;j++)jet3_mul_add(&z,th+j,th+j);
  double co[6];rotation_coefficients(z.v,co);jet3_unary(&ja,&z,co[0],co[1],co[2]);jet3_unary(&jb,&z,co[3],co[4],co[5]);
  for(unsigned i=0;i<3;i++)for(unsigned j=0;j<3;j++){
   Jet3 *r=&rot[i][j];jet3_constant(r,i==j);
   if(i!=j){const Jet3 *source=th+(i==0?(j==1?2:1):i==1?(j==2?0:2):(j==0?1:0));
    /* skew[0][1]=-th2 skew[0][2]=th1 skew[1][0]=th2 skew[1][2]=-th0 skew[2][0]=-th1 skew[2][1]=th0 */
    double sign=(i==0&&j==1)||(i==1&&j==2)||(i==2&&j==0)?-1:1;
    Jet3 t;jet3_constant(&t,0);jet3_mul_add(&t,&ja,source);jet3_axpy(r,sign,&t);
   }
   Jet3 v,t;jet3_constant(&v,0);jet3_mul_add(&v,th+i,th+j);if(i==j)jet3_axpy(&v,-1,&z);
   jet3_constant(&t,0);jet3_mul_add(&t,&jb,&v);jet3_axpy(r,1,&t);
  }
  for(unsigned k=0;k<3;k++)for(unsigned qq=0;qq<3;qq++){jet3_constant(&rq[k][qq],0);for(unsigned l=0;l<3;l++)jet3_axpy(&rq[k][qq],ref->axes[qq][l],&rot[k][l]);}
  Jet9 M[3][3],tr,f,diff;
  for(unsigned p=0;p<3;p++)for(unsigned qq=0;qq<3;qq++){jet9_constant(&M[p][qq],0);for(unsigned k=0;k<3;k++)mul63_add(&M[p][qq],&e[p][k],&rq[k][qq]);}
  jet9_constant(&tr,-.5);for(unsigned p=0;p<3;p++)jet9_axpy(&tr,.5,&M[p][p]);
  jet9_unary(&f,&tr,coefficient[a][0],coefficient[a][1],coefficient[a][2]);
  for(unsigned j=0;j<3;j++){jet9_sub(&diff,&M[(j+2)%3][(j+1)%3],&M[(j+1)%3][(j+2)%3]);jet9_mul(jet+6*a+3+j,&f,&diff);}
 }
 /* The jets carry exact derivatives; the values are the displacement-relative ones. */
 for(unsigned i=0;i<24;i++)jet[i].v=q[i];
 /* Positive projected corner Jacobians and bounded warping. */
 LabNonlinearShellElement result;memset(&result,0,sizeof result);result.minimum_area_ratio=INFINITY;
 LabVec3 normal={e[2][0].v,e[2][1].v,e[2][2].v};
 for(unsigned node=0;node<4;node++){
  double d1[3],d2[3];for(unsigned j=0;j<3;j++){d1[j]=x[(node+1)%4][j]-x[node][j];d2[j]=x[(node+3)%4][j]-x[node][j];}
  LabVec3 edge1={d1[0],d1[1],d1[2]},edge2={d2[0],d2[1],d2[2]};
  double ratio=lab_dot(lab_cross(edge1,edge2),normal)/(ref->a*ref->b);result.minimum_area_ratio=fmin(result.minimum_area_ratio,ratio);
  if(ratio<=.05||fabs(q[6*node+2])>.25*fmin(ref->a,ref->b))return lab_result(LAB_FEM_BAD_ELEMENT,0,"shell distorted: corner Jacobian or severe element warping");
 }
 /* f = K q and the four reference energies (membrane/drilling in-plane, bending/shear out-of-plane). */
 double qg[2][12],fg[2][12]={{0}};
 for(unsigned a=0;a<4;a++)for(unsigned j=0;j<6;j++)qg[GROUP_OF[j]][3*a+POSITION_OF[j]]=q[6*a+j];
 /* Plastic element: membrane and bending (parts 0 and 1) come from the layered integral; shear and drilling (parts 2 and 3) stay elastic. */
 Layered layered;
 if(plastic){LabResult st=layered_response(ref,q,plastic->committed,plastic->trial,&layered);if(st.code)return st;}
 for(unsigned p=plastic?2u:0u;p<4;p++){
  const double *form=K->part[p],*vector=qg[PART_GROUP[p]];double energy=0;
  for(unsigned i=0;i<12;i++){double sum=0;for(unsigned j=0;j<12;j++)sum+=form[12*i+j]*vector[j];energy+=vector[i]*sum;fg[PART_GROUP[p]][i]+=sum;}
  result.energy[p]=.5*energy;
 }
 if(plastic){
  for(unsigned a=0;a<4;a++){fg[0][3*a]+=layered.force[4*a];fg[0][3*a+1]+=layered.force[4*a+1];fg[1][3*a+1]+=layered.force[4*a+2];fg[1][3*a+2]+=layered.force[4*a+3];}
  result.energy[1]=layered.energy_bending;result.energy[0]=layered.energy_total-layered.energy_bending;
  result.dissipation=layered.dissipation;result.plastic_work=layered.work;result.hardening_energy=layered.hardening;result.maximum_kappa=layered.max_kappa;
  result.maximum_trial_ratio=layered.max_ratio;result.maximum_total_strain=layered.max_strain;result.layers_yielded=layered.yielded;
 }
 double fq[24];for(unsigned a=0;a<4;a++)for(unsigned j=0;j<6;j++)fq[6*a+j]=fg[GROUP_OF[j]][3*a+POSITION_OF[j]];
 /* Exact Jacobian rows of each group through the linear chain w=W u_t, s_a=u_a-mean(u). */
 double J[2][12][24];memset(J,0,sizeof J);
 for(unsigned a=0;a<4;a++)for(unsigned j=0;j<6;j++){
  const Jet9 *o=jet+6*a+j;double *row=J[GROUP_OF[j]][3*a+POSITION_OF[j]];
  for(unsigned m=0;m<6;m++){const double *w=m<3?WA:WB;for(unsigned b=0;b<4;b++)row[6*b+m%3]+=o->g[m]*w[b];}
  if(j<3){for(unsigned k=0;k<3;k++)for(unsigned b=0;b<4;b++)row[6*b+k]+=o->g[6+k]*(b==a?.75:-.25);}
  else for(unsigned k=0;k<3;k++)row[6*a+3+k]=o->g[6+k];
 }
 for(unsigned g=0;g<2;g++)for(unsigned r=0;r<12;r++)for(unsigned col=0;col<24;col++)result.force[col]+=J[g][r][col]*fg[g][r];
 /* J^T K J (upper triangle, mirrored) plus the geometric term sum_i f_i H_i. */
 double *kt=result.tangent;
 for(unsigned g=0;g<2;g++){
  double kj[12][24];const double *total=plastic?(g==0?K->part[3]:K->part[2]):K->total[g];
  for(unsigned r=0;r<12;r++)for(unsigned col=0;col<24;col++){double sum=0;for(unsigned k=0;k<12;k++)sum+=total[12*r+k]*J[g][k][col];kj[r][col]=sum;}
  for(unsigned r=0;r<12;r++)for(unsigned c1=0;c1<24;c1++){double jv=J[g][r][c1];if(jv==0)continue;for(unsigned c2=c1;c2<24;c2++)kt[24*c1+c2]+=jv*kj[r][c2];}
 }
 if(plastic){
  /* the 16 layered coordinates (dx, dy, phix, phiy per node) through their rows of J */
  double J16[16][24],kj[16][24];
  for(unsigned a=0;a<4;a++)for(unsigned c=0;c<4;c++){const unsigned j=c<2?c:c+1;memcpy(J16[4*a+c],J[GROUP_OF[j]][3*a+POSITION_OF[j]],sizeof J16[0]);}
  for(unsigned r=0;r<16;r++)for(unsigned col=0;col<24;col++){double sum=0;for(unsigned k=0;k<16;k++)sum+=layered.tangent[r][k]*J16[k][col];kj[r][col]=sum;}
  for(unsigned r=0;r<16;r++)for(unsigned c1=0;c1<24;c1++){double jv=J16[r][c1];if(jv==0)continue;for(unsigned c2=c1;c2<24;c2++)kt[24*c1+c2]+=jv*kj[r][c2];}
 }
 double Gww[6][6]={{0}},GwS[4][6][3]={{{0}}},GwT[4][6][3]={{{0}}},GTT[4][3][3]={{{0}}};
 for(unsigned i=0;i<24;i++){
  unsigned a=i/6,j=i%6;const Jet9 *o=jet+i;double fw=fq[i];
  for(unsigned m=0;m<6;m++)for(unsigned n=m;n<6;n++){double v=fw*o->h[h9(m,n)];Gww[m][n]+=v;if(n!=m)Gww[n][m]+=v;}
  if(j<3){for(unsigned m=0;m<6;m++)for(unsigned k=0;k<3;k++)GwS[a][m][k]+=fw*o->h[h9(m,6+k)];}
  else{
   for(unsigned m=0;m<6;m++)for(unsigned k=0;k<3;k++)GwT[a][m][k]+=fw*o->h[h9(m,6+k)];
   for(unsigned k=0;k<3;k++)for(unsigned l=k;l<3;l++){double v=fw*o->h[h9(6+k,6+l)];GTT[a][k][l]+=v;if(l!=k)GTT[a][l][k]+=v;}
  }
 }
 #define WM(m,b) ((m)<3?WA[b]:WB[b])
 for(unsigned b=0;b<4;b++)for(unsigned cc=0;cc<3;cc++)for(unsigned b2=0;b2<4;b2++)for(unsigned c2=0;c2<3;c2++){
  unsigned i=6*b+cc,j=6*b2+c2;if(i>j)continue;
  double v=0;for(unsigned mi=0;mi<2;mi++)for(unsigned ni=0;ni<2;ni++){unsigned m=cc+3*mi,n=c2+3*ni;v+=WM(m,b)*Gww[m][n]*WM(n,b2);}
  kt[24*i+j]+=v;
 }
 for(unsigned a=0;a<4;a++){
  /* X[i][j] = sum_m W[m][i] GwS[m][c_j] sigma(a,b_j); the contribution is X + X^T. */
  double X[12][12];
  for(unsigned b=0;b<4;b++)for(unsigned cc=0;cc<3;cc++)for(unsigned b2=0;b2<4;b2++)for(unsigned c2=0;c2<3;c2++){
   double v=0;for(unsigned mi=0;mi<2;mi++){unsigned m=cc+3*mi;v+=WM(m,b)*GwS[a][m][c2];}
   X[3*b+cc][3*b2+c2]=v*(b2==a?.75:-.25);
  }
  for(unsigned i=0;i<12;i++)for(unsigned j=i;j<12;j++)kt[24*(6*(i/3)+i%3)+6*(j/3)+j%3]+=X[i][j]+X[j][i];
  for(unsigned b=0;b<4;b++)for(unsigned cc=0;cc<3;cc++)for(unsigned k=0;k<3;k++){
   double v=0;for(unsigned mi=0;mi<2;mi++){unsigned m=cc+3*mi;v+=WM(m,b)*GwT[a][m][k];}
   unsigned i=6*b+cc,j=6*a+3+k;if(i<j)kt[24*i+j]+=v;else kt[24*j+i]+=v;
  }
  for(unsigned k=0;k<3;k++)for(unsigned l=k;l<3;l++)kt[24*(6*a+3+k)+6*a+3+l]+=GTT[a][k][l];
 }
 #undef WM
 for(unsigned i=0;i<24;i++)for(unsigned j=0;j<i;j++)kt[24*i+j]=kt[24*j+i];
 for(unsigned i=0;i<24;i++)result.local[i]=q[i];
 LabVec3 localp[4]={{0,0,0},{ref->a,0,0},{ref->a,ref->b,0},{0,ref->b,0}};
 LabResult status=lab_shell_recover(localp,ref->thickness,ref->young,ref->poisson,result.local,&result.stress,NULL);if(status.code)return status;
 if(plastic){
  /* the elastic recovery gave the transverse shear (elastic by declaration); membrane, bending and the stresses come from the layers, averaged over the four Gauss points (their centroid value for a bilinear field) */
  LabReducedElementResult *s=&result.stress;
  for(unsigned i=0;i<3;i++){s->membrane[i]=layered.membrane[i];s->bending[i]=layered.bending[i];s->mid[i]=layered.membrane[i]/ref->thickness;s->top[i]=layered.top[i];s->bottom[i]=layered.bottom[i];}
  s->maximum_stress=layered.max_equivalent;
 }
 for(unsigned i=0;i<3;i++)result.frame[i]=(LabVec3){e[i][0].v,e[i][1].v,e[i][2].v};
 *out=result;return lab_result(LAB_OK,0,"CR-MITC4 v1 exact energy gradient and Hessian");
}
NOINLINE static LabResult evaluate_rebuilt(const LabNonlinearShellReference *ref,const double u[24],const PlasticIO *plastic,LabNonlinearShellElement *out){
 Stiffness scratch;LabResult st=stiffness_build(&scratch,ref->a,ref->b,ref->thickness,ref->young,ref->poisson);if(st.code)return st;
 return evaluate_core(ref,&scratch,u,plastic,out);
}
LabResult lab_nonlinear_shell_evaluate(const LabNonlinearShellReference *ref,const double u[24],LabNonlinearShellElement *out){
 if(!ref||!ref->valid||!u||!out)return lab_result(LAB_INVALID,0,"missing nonlinear shell data");
 if(ref->plastic)return lab_result(LAB_INVALID,0,"a plastic shell element needs its layer history: use lab_nonlinear_shell_evaluate_plastic");
 return ref->stiffness?evaluate_core(ref,ref->stiffness,u,NULL,out):evaluate_rebuilt(ref,u,NULL,out);
}
LabResult lab_nonlinear_shell_evaluate_plastic(const LabNonlinearShellReference *ref,const double u[24],const LabShellLayerState *committed,LabShellLayerState *trial,LabNonlinearShellElement *out){
 if(!ref||!ref->valid||!ref->plastic||!ref->rule||!u||!committed||!trial||!out)return lab_result(LAB_INVALID,0,"missing plastic shell data");
 const PlasticIO io={committed,trial};
 return ref->stiffness?evaluate_core(ref,ref->stiffness,u,&io,out):evaluate_rebuilt(ref,u,&io,out);
}
LabResult lab_nonlinear_shell_element(const LabVec3 p[4],double t,double e,double nu,const double u[24],LabNonlinearShellElement *out){
 if(!p||!u||!out)return lab_result(LAB_INVALID,0,"missing nonlinear shell data");
 LabNonlinearShellReference ref;LabResult status=reference_init(&ref,p,t,e,nu);if(status.code)return status;
 return lab_nonlinear_shell_evaluate(&ref,u,out);
}

/* Per-run table: one reference per element, stiffness forms shared by identical
   (a,b,t,E,nu) up to a bound; beyond it an element rebuilds its forms per call. */
#define TABLE_SHARED_LIMIT 1024
static uint64_t key_hash(const double key[5]){uint64_t h=UINT64_C(14695981039346656037);const unsigned char *b=(const unsigned char*)key;for(size_t i=0;i<5*sizeof(double);i++){h^=b[i];h*=UINT64_C(1099511628211);}return h;}
static uint64_t table_hash(const LabReducedMesh *m){return m->hash^((uint64_t)m->element_count*UINT64_C(0x9e3779b97f4a7c15));}
void lab_nonlinear_shell_table_destroy(LabNonlinearShellTable *t){if(!t)return;free(t->reference);free(t->stiffness);free(t);}
LabResult lab_nonlinear_shell_table_create(const LabReducedMesh *mesh,const double *young,const double *poisson,LabNonlinearShellTable **out){
 if(!mesh||!young||!poisson||!out||!mesh->element_count)return lab_result(LAB_INVALID,0,"nonlinear shell table inputs");
 LabNonlinearShellTable *t=calloc(1,sizeof *t);if(!t)return lab_result(LAB_OOM,0,"nonlinear shell reference table");
 size_t limit=mesh->element_count<TABLE_SHARED_LIMIT?mesh->element_count:TABLE_SHARED_LIMIT;
 t->count=mesh->element_count;t->hash=table_hash(mesh);t->reference=calloc(t->count,sizeof *t->reference);
 double (*keys)[5]=malloc(limit*sizeof *keys);int *slot=malloc(2*TABLE_SHARED_LIMIT*sizeof *slot);
 if(!t->reference||!keys||!slot){free(keys);free(slot);lab_nonlinear_shell_table_destroy(t);return lab_result(LAB_OOM,0,"nonlinear shell reference table");}
 for(unsigned i=0;i<2*TABLE_SHARED_LIMIT;i++)slot[i]=-1;
 size_t unique=0;
 for(size_t i=0;i<t->count;i++){
  const LabReducedElement *element=mesh->elements+i;LabVec3 p[4];for(unsigned a=0;a<4;a++)p[a]=mesh->nodes[element->node[a]];
  LabNonlinearShellReference *r=t->reference+i;
  if(reference_init(r,p,element->thickness,young[i],poisson[i]).code){memset(r,0,sizeof *r);continue;}
  double key[5]={r->a,r->b,r->thickness,r->young,r->poisson};
  for(size_t probe=key_hash(key)%(2*TABLE_SHARED_LIMIT);;probe=(probe+1)%(2*TABLE_SHARED_LIMIT)){
   if(slot[probe]<0){if(unique<limit){memcpy(keys[unique],key,sizeof key);slot[probe]=(int)unique++;r->slot=slot[probe];}break;}
   if(!memcmp(keys[slot[probe]],key,sizeof key)){r->slot=slot[probe];break;}
  }
 }
 t->unique=unique;t->stiffness=malloc((unique?unique:1)*sizeof *t->stiffness);
 if(!t->stiffness){free(keys);free(slot);lab_nonlinear_shell_table_destroy(t);return lab_result(LAB_OOM,0,"nonlinear shell reference table");}
 for(size_t k=0;k<unique;k++){LabResult st=stiffness_build(t->stiffness+k,keys[k][0],keys[k][1],keys[k][2],keys[k][3],keys[k][4]);if(st.code){free(keys);free(slot);lab_nonlinear_shell_table_destroy(t);return st;}}
 for(size_t i=0;i<t->count;i++)if(t->reference[i].valid&&t->reference[i].slot>=0)t->reference[i].stiffness=t->stiffness+t->reference[i].slot;
 free(keys);free(slot);*out=t;return lab_result(LAB_OK,0,"nonlinear shell reference table");
}
LabResult lab_nonlinear_shell_table_set_layers(LabNonlinearShellTable *t,unsigned layers){
 if(!t||!lab_shell_rule(layers,&t->rule))return lab_result(LAB_INVALID,0,"shell layers must be between 3 and the limit");
 return lab_result(LAB_OK,0,"shell through-thickness rule built");
}
unsigned lab_nonlinear_shell_table_layers(const LabNonlinearShellTable *t){return t?t->rule.n:0;}
LabResult lab_nonlinear_shell_table_set_plastic(LabNonlinearShellTable *t,size_t i,const LabConstitutiveProperties *material){
 if(!t||i>=t->count||!material||!t->rule.n)return lab_result(LAB_INVALID,0,"plastic shell element needs a table with layers");
 LabNonlinearShellReference *r=t->reference+i;if(!r->valid)return lab_result(LAB_INVALID,0,"plastic shell element has an invalid reference");
 r->plastic=true;r->material=*material;r->rule=&t->rule;return lab_result(LAB_OK,0,"plastic shell element");
}
bool lab_nonlinear_shell_plastic(const LabNonlinearShellReference *r){return r&&r->plastic;}
bool lab_nonlinear_shell_table_matches(const LabNonlinearShellTable *t,const LabReducedMesh *mesh){return t&&mesh&&t->count==mesh->element_count&&t->hash==table_hash(mesh);}
size_t lab_nonlinear_shell_table_unique(const LabNonlinearShellTable *t){return t?t->unique:0;}
const LabNonlinearShellReference *lab_nonlinear_shell_table_element(const LabNonlinearShellTable *t,size_t i){return t&&i<t->count&&t->reference[i].valid?t->reference+i:NULL;}

LabVec3 lab_nonlinear_shell_spatial_moment(LabVec3 theta,LabVec3 generalized){
 double z=lab_dot(theta,theta),a;
 if(z<1e-6)a=1./12+z/720+z*z/30240;
 else {double angle=sqrt(z);a=(1-.5*angle/tan(.5*angle))/z;}
 LabVec3 cross=lab_cross(theta,generalized);
 return lab_add(generalized,lab_add(lab_mul(cross,.5),lab_mul(lab_cross(theta,cross),a)));
}
