/* TEST-ONLY ORACLE (Phase 23D-A1): the Phase 23C CR-MITC4 element, moved
   VERBATIM from src/structural/nonlinear_shell.c at baseline af3d4ad. Only the
   public symbol is renamed (lab_nonlinear_shell_element ->
   lab_nonlinear_shell_element_oracle). It is NOT part of liblab; it is linked
   only into tests/benchmarks that compare the production element against it.
   Kinematic values are `long double`; on platforms where long double is
   binary64 it is still exact second-order AD in double. */
#include "oracle_nonlinear_shell.h"
#include "../src/structural/reduced_internal.h"
#include "internal.h"
#include <math.h>
#include <string.h>
/* Extended-precision kinematic values avoid subtractive loss near the linear
   limit (especially thin bending). Derivatives, assembly and solve are FP64.
   Element-private second order differentiation. No differencing in the
   production residual/tangent. Each jet owns 24 first and 24x24 second partials. */
#define N 24
typedef struct {long double v;double g[N],h[N*N];} Jet;
static Jet constant(long double v){Jet a={.v=v};return a;}
static Jet add(Jet a,Jet b){a.v+=b.v;for(unsigned i=0;i<N;i++)a.g[i]+=b.g[i];for(unsigned i=0;i<N*N;i++)a.h[i]+=b.h[i];return a;}
static Jet scale(Jet a,double b){a.v*=b;for(unsigned i=0;i<N;i++)a.g[i]*=b;for(unsigned i=0;i<N*N;i++)a.h[i]*=b;return a;}
static Jet sub(Jet a,Jet b){return add(a,scale(b,-1));}
static Jet mul(Jet a,Jet b){Jet c=constant(a.v*b.v);for(unsigned i=0;i<N;i++){c.g[i]=a.g[i]*b.v+a.v*b.g[i];for(unsigned j=0;j<N;j++)c.h[N*i+j]=a.h[N*i+j]*b.v+a.v*b.h[N*i+j]+a.g[i]*b.g[j]+b.g[i]*a.g[j];}return c;}
static Jet unary(Jet a,long double v,double d,double dd){Jet c=constant(v);for(unsigned i=0;i<N;i++){c.g[i]=d*a.g[i];for(unsigned j=0;j<N;j++)c.h[N*i+j]=d*a.h[N*i+j]+dd*a.g[i]*a.g[j];}return c;}
static Jet invsqrt(Jet a){long double s=1/sqrtl(a.v);return unary(a,s,-.5*s/a.v,.75*s/(a.v*a.v));}
static Jet dot(const Jet a[3],const Jet b[3]){Jet c=constant(0);for(unsigned i=0;i<3;i++)c=add(c,mul(a[i],b[i]));return c;}
static void cross(const Jet a[3],const Jet b[3],Jet c[3]){for(unsigned i=0;i<3;i++)c[i]=sub(mul(a[(i+1)%3],b[(i+2)%3]),mul(a[(i+2)%3],b[(i+1)%3]));}
static bool normalize(Jet a[3]){Jet n=dot(a,a);if(!isfinite(n.v)||n.v<1e-24)return false;Jet s=invsqrt(n);for(unsigned i=0;i<3;i++)a[i]=mul(a[i],s);return true;}
static void exponential(const Jet theta[3],Jet r[3][3]){
 Jet z=dot(theta,theta),a,b;
 if(z.v<1e-6){Jet zz=mul(z,z),zzz=mul(zz,z);a=add(constant(1),add(scale(z,-1./6),add(scale(zz,1./120),scale(zzz,-1./5040))));b=add(constant(.5),add(scale(z,-1./24),add(scale(zz,1./720),scale(zzz,-1./40320))));}
 else {long double x=sqrtl(z.v),s=sinl(x),c=cosl(x);a=unary(z,s/x,(x*c-s)/(2*x*x*x),(-x*x*s-3*x*c+3*s)/(4*x*x*x*x*x));b=unary(z,(1-c)/z.v,(x*s-2*(1-c))/(2*z.v*z.v),(x*x*c-5*x*s+8*(1-c))/(4*z.v*z.v*z.v));}
 Jet skew[3][3];for(unsigned i=0;i<3;i++)for(unsigned j=0;j<3;j++)skew[i][j]=constant(0);
 skew[0][1]=scale(theta[2],-1);skew[0][2]=theta[1];skew[1][0]=theta[2];skew[1][2]=scale(theta[0],-1);skew[2][0]=scale(theta[1],-1);skew[2][1]=theta[0];
 for(unsigned i=0;i<3;i++)for(unsigned j=0;j<3;j++){Jet v=sub(mul(theta[i],theta[j]),i==j?z:constant(0));r[i][j]=add(constant(i==j),add(mul(a,skew[i][j]),mul(b,v)));}
}
static bool logarithm(Jet r[3][3],Jet v[3]){
 Jet c=scale(sub(add(add(r[0][0],r[1][1]),r[2][2]),constant(1)),.5),f;
 if(c.v<-.95||!isfinite(c.v))return false;
 if(c.v>.9999){Jet z=sub(constant(1),c);f=add(constant(.5),add(scale(z,1./6),add(scale(mul(z,z),1./15),scale(mul(mul(z,z),z),1./35))));}
 else {long double s=sqrtl(1-c.v*c.v),a=acosl(c.v),d=-.5/(s*s)+.5*a*c.v/(s*s*s);long double dd=-1.5*c.v/powl(s,4)+.5*a/powl(s,3)+1.5*a*c.v*c.v/powl(s,5);f=unary(c,.5*a/s,d,dd);}
 for(unsigned i=0;i<3;i++)v[i]=mul(f,sub(r[(i+2)%3][(i+1)%3],r[(i+1)%3][(i+2)%3]));
 return true;
}
void lab_shell_local_parts(double a,double b,double t,double e,double nu,double parts[4][576]);
LabResult lab_nonlinear_shell_element_oracle(const LabVec3 p[4],double t,double e,double nu,const double u[24],LabNonlinearShellElement *out){
 if(!p||!u||!out)return lab_result(LAB_INVALID,0,"missing nonlinear shell data");
 LabVec3 ref[3];double stiffness[576],mass[576];LabResult status=lab_shell_element(p,t,e,nu,1,stiffness,mass,ref);if(status.code)return status;
 Jet x[4][3],q[24],frame[3][3],center[3];double center0[3]={0};
 for(unsigned a=0;a<4;a++){double xyz[3]={p[a].x,p[a].y,p[a].z};for(unsigned j=0;j<6;j++){if(!isfinite(u[6*a+j]))return lab_result(LAB_NONLINEAR_INVALID_STATE,0,"nonfinite shell state");q[6*a+j]=constant(u[6*a+j]);q[6*a+j].g[6*a+j]=1;}if(hypot(hypot(u[6*a+3],u[6*a+4]),u[6*a+5])>=3.141592653589793-1e-6)return lab_result(LAB_NONLINEAR_INVALID_STATE,0,"total shell rotation vector outside bounded pi chart");for(unsigned j=0;j<3;j++){x[a][j]=add(constant(xyz[j]),q[6*a+j]);center0[j]+=.25*xyz[j];}}
 for(unsigned j=0;j<3;j++){center[j]=scale(add(add(x[0][j],x[1][j]),add(x[2][j],x[3][j])),.25);frame[0][j]=scale(add(sub(x[1][j],x[0][j]),sub(x[2][j],x[3][j])),.5);frame[1][j]=scale(add(sub(x[3][j],x[0][j]),sub(x[2][j],x[1][j])),.5);}
 if(!normalize(frame[0]))return lab_result(LAB_FEM_BAD_ELEMENT,0,"collapsed shell chord");
 cross(frame[0],frame[1],frame[2]);if(!normalize(frame[2]))return lab_result(LAB_FEM_BAD_ELEMENT,0,"collapsed shell area");
 cross(frame[2],frame[0],frame[1]);
 double axes[3][3]={{ref[0].x,ref[0].y,ref[0].z},{ref[1].x,ref[1].y,ref[1].z},{ref[2].x,ref[2].y,ref[2].z}};
 double a=sqrt(lab_dot(lab_sub(p[1],p[0]),lab_sub(p[1],p[0]))),b=sqrt(lab_dot(lab_sub(p[3],p[0]),lab_sub(p[3],p[0])));
 LabNonlinearShellElement result={0};result.minimum_area_ratio=INFINITY;
 for(unsigned node=0;node<4;node++){
  Jet dx[3],rot[3][3],relative[3][3],localtheta[3];double xyz[3]={p[node].x,p[node].y,p[node].z};
  for(unsigned j=0;j<3;j++)dx[j]=sub(x[node][j],center[j]);
  exponential(q+6*node+3,rot);
  for(unsigned i=0;i<3;i++)for(unsigned j=0;j<3;j++){relative[i][j]=constant(0);for(unsigned k=0;k<3;k++)for(unsigned l=0;l<3;l++)relative[i][j]=add(relative[i][j],scale(mul(frame[i][k],rot[k][l]),axes[j][l]));}
  if(!logarithm(relative,localtheta))return lab_result(LAB_FEM_BAD_ELEMENT,0,"shell director/chord relative rotation exceeds validated chart");
  for(unsigned j=0;j<3;j++){double old=0;for(unsigned k=0;k<3;k++)old+=axes[j][k]*(xyz[k]-center0[k]);q[6*node+j]=sub(dot(frame[j],dx),constant(old));q[6*node+3+j]=localtheta[j];}
 }
 /* Positive projected corner Jacobians and bounded warping; global rotations
    are unrestricted by the normal test (all comparisons use current frame). */
 for(unsigned node=0;node<4;node++){
  LabVec3 normal={frame[2][0].v,frame[2][1].v,frame[2][2].v};double d1[3],d2[3];
  for(unsigned j=0;j<3;j++){d1[j]=x[(node+1)%4][j].v-x[node][j].v;d2[j]=x[(node+3)%4][j].v-x[node][j].v;}
  LabVec3 edge1={d1[0],d1[1],d1[2]},edge2={d2[0],d2[1],d2[2]};
  double ratio=lab_dot(lab_cross(edge1,edge2),normal)/(a*b);result.minimum_area_ratio=fmin(result.minimum_area_ratio,ratio);
  if(ratio<=.05||fabsl(q[6*node+2].v)>.25*fmin(a,b))return lab_result(LAB_FEM_BAD_ELEMENT,0,"shell distorted: corner Jacobian or severe element warping");
 }
 double parts[4][576],k[576]={0},f[24]={0},kj[576]={0};lab_shell_local_parts(a,b,t,e,nu,parts);
 for(unsigned s=0;s<4;s++)for(unsigned i=0;i<24;i++)for(unsigned j=0;j<24;j++){double v=parts[s][24*i+j];k[24*i+j]+=v;result.energy[s]+=.5*q[i].v*v*q[j].v;}
 for(unsigned i=0;i<24;i++){result.local[i]=q[i].v;for(unsigned j=0;j<24;j++)f[i]+=k[24*i+j]*q[j].v;}
 for(unsigned i=0;i<24;i++)for(unsigned j=0;j<24;j++)for(unsigned l=0;l<24;l++)kj[24*i+j]+=k[24*i+l]*q[l].g[j];
 for(unsigned i=0;i<24;i++)for(unsigned j=0;j<24;j++){result.force[i]+=q[j].g[i]*f[j];for(unsigned l=0;l<24;l++)result.tangent[24*i+l]+=q[j].g[i]*kj[24*j+l]+f[j]*q[j].h[24*i+l];}
 LabVec3 localp[4]={{0,0,0},{a,0,0},{a,b,0},{0,b,0}};status=lab_shell_recover(localp,t,e,nu,result.local,&result.stress,NULL);if(status.code)return status;
 for(unsigned i=0;i<3;i++)result.frame[i]=(LabVec3){frame[i][0].v,frame[i][1].v,frame[i][2].v};
 *out=result;return lab_result(LAB_OK,0,"CR-MITC4 v1 exact energy gradient and Hessian");
}
