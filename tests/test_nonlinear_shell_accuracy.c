/* Phase 23D-A gate: production CR-MITC4 (double, structured exact AD) against
   the Phase 23C long-double oracle (tests/oracle_nonlinear_shell.c), plus
   bitwise determinism, failure parity and cached-versus-uncached identity. */
#include "oracle_nonlinear_shell.h"
#include "../src/structural/reduced_internal.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#define CHECK(x) do{if(!(x)){fprintf(stderr,"nonlinear shell accuracy:%d %s\n",__LINE__,#x);exit(1);}}while(0)
typedef struct {const char *name;LabVec3 p[4];double t,e,nu;} Geometry;
static void rodrigues(const double th[3],double r[3][3]){
 double z=th[0]*th[0]+th[1]*th[1]+th[2]*th[2],x=sqrt(z),a=x>1e-4?sin(x)/x:1-z/6,b=x>1e-4?(1-cos(x))/z:.5-z/24;
 double s[3][3]={{0,-th[2],th[1]},{th[2],0,-th[0]},{-th[1],th[0],0}};
 for(unsigned i=0;i<3;i++)for(unsigned j=0;j<3;j++){double ss=0;for(unsigned k=0;k<3;k++)ss+=s[i][k]*s[k][j];r[i][j]=(i==j)+a*s[i][j]+b*ss;}
}
static bool logarithm(double r[3][3],double th[3]){
 double c=(r[0][0]+r[1][1]+r[2][2]-1)/2;if(c<-.95)return false;c=fmin(1,c);double angle=acos(c),f=angle<1e-8?.5:angle/(2*sin(angle));
 for(unsigned i=0;i<3;i++)th[i]=f*(r[(i+2)%3][(i+1)%3]-r[(i+1)%3][(i+2)%3]);
 return true;
}
/* Rigid motion about the element centroid applied to a (possibly deformed) state. */
static bool rigid_motion(const Geometry *g,const double *deformed,double phi,const double *axis,const double *translation,double *u){
 double n=sqrt(axis[0]*axis[0]+axis[1]*axis[1]+axis[2]*axis[2]),th[3]={phi*axis[0]/n,phi*axis[1]/n,phi*axis[2]/n},q[3][3],c[3]={0};
 rodrigues(th,q);for(unsigned a=0;a<4;a++){c[0]+=.25*g->p[a].x;c[1]+=.25*g->p[a].y;c[2]+=.25*g->p[a].z;}
 for(unsigned a=0;a<4;a++){
  double x[3]={g->p[a].x+deformed[6*a],g->p[a].y+deformed[6*a+1],g->p[a].z+deformed[6*a+2]},rn[3][3],composed[3][3]={{0}},t[3]={deformed[6*a+3],deformed[6*a+4],deformed[6*a+5]},v[3];
  for(unsigned i=0;i<3;i++){double s=c[i]+translation[i];for(unsigned j=0;j<3;j++)s+=q[i][j]*(x[j]-c[j]);u[6*a+i]=s-(i==0?g->p[a].x:i==1?g->p[a].y:g->p[a].z);}
  rodrigues(t,rn);for(unsigned i=0;i<3;i++)for(unsigned j=0;j<3;j++)for(unsigned k=0;k<3;k++)composed[i][j]+=q[i][k]*rn[k][j];
  if(!logarithm(composed,v))return false;
  for(unsigned i=0;i<3;i++)u[6*a+3+i]=v[i];
 }
 return true;
}
enum {RIGID,MEMBRANE,BENDING,SHEAR,COMBINED,RANDOM,CATEGORIES};
static const char *category_name[CATEGORIES]={"rigid rotation","membrane","bending","transverse shear","rotation + deformation","random"};
static void field(const Geometry *g,unsigned kind,double amp,double u[24]){
 memset(u,0,24*sizeof(double));double cx=0,cy=0,cz=0;for(unsigned a=0;a<4;a++){cx+=.25*g->p[a].x;cy+=.25*g->p[a].y;cz+=.25*g->p[a].z;}
 LabVec3 f[3];double a_,b_;CHECK(!lab_shell_geometry(g->p,f,&a_,&b_).code);
 for(unsigned n=0;n<4;n++){
  LabVec3 d={g->p[n].x-cx,g->p[n].y-cy,g->p[n].z-cz};double x=lab_dot(d,f[0]),y=lab_dot(d,f[1]);double *v=u+6*n;
  LabVec3 tx=lab_mul(f[0],1),ty=lab_mul(f[1],1),tz=lab_mul(f[2],1);
  double lx=0,ly=0,lz=0,rx=0,ry=0,rz=0;
  if(kind==MEMBRANE){lx=amp*x+.5*amp*y;ly=.3*amp*y+.5*amp*x;rz=.1*amp*(x-y)/a_;}
  else if(kind==BENDING){double k1=amp/(a_*a_),k2=.4*amp/(b_*b_),k12=.3*amp/(a_*b_);lz=.5*k1*x*x+.5*k2*y*y+k12*x*y;ry=-(k1*x+k12*y);rx=k2*y+k12*x;}
  else if(kind==SHEAR){lz=amp*(x/a_+.7*y/b_);}
  else if(kind==RANDOM){unsigned s=(unsigned)(n*7+1);lx=amp*a_*sin(1.3*s);ly=amp*a_*cos(2.1*s);lz=amp*a_*sin(3.7*s+.4);rx=amp*cos(.9*s+1);ry=amp*sin(1.7*s+2);rz=amp*cos(2.9*s);}
  LabVec3 t=lab_add(lab_add(lab_mul(tx,lx),lab_mul(ty,ly)),lab_mul(tz,lz)),r=lab_add(lab_add(lab_mul(tx,rx),lab_mul(ty,ry)),lab_mul(tz,rz));
  v[0]=t.x;v[1]=t.y;v[2]=t.z;v[3]=r.x;v[4]=r.y;v[5]=r.z;
 }
}
typedef struct {double force,force_floor,tangent,energy,local,sym_p,sym_o;} Error;
static double raw_worst;static Error worst[CATEGORIES];static unsigned counts[CATEGORIES],total_states,rejected_equal;
static double norm(const double *a,size_t n){double s=0;for(size_t i=0;i<n;i++)s+=a[i]*a[i];return sqrt(s);}
static double asymmetry(const double *k){double d=0;for(unsigned i=0;i<24;i++)for(unsigned j=0;j<24;j++)d+=(k[24*i+j]-k[24*j+i])*(k[24*i+j]-k[24*j+i]);return sqrt(d)/norm(k,576);}
static void compare(const Geometry *g,unsigned category,const char *label,const double u[24],const double *k0norm,double length){
 LabNonlinearShellElement oracle,production,again;
 LabResult so=lab_nonlinear_shell_element_oracle(g->p,g->t,g->e,g->nu,u,&oracle),sp=lab_nonlinear_shell_element(g->p,g->t,g->e,g->nu,u,&production);
 if(so.code||sp.code){CHECK(so.code==sp.code);rejected_equal++;printf("%-18s %-26s both reject: %s\n",g->name,label,sp.message);return;}
 CHECK(!lab_nonlinear_shell_element(g->p,g->t,g->e,g->nu,u,&again).code);CHECK(!memcmp(&again,&production,sizeof again));
 double df=0,dk=0,dq=0,de=0,eo=0;
 for(unsigned i=0;i<24;i++){df+=(production.force[i]-oracle.force[i])*(production.force[i]-oracle.force[i]);dq=fmax(dq,fabs(production.local[i]-oracle.local[i]));}
 for(unsigned i=0;i<576;i++)dk+=(production.tangent[i]-oracle.tangent[i])*(production.tangent[i]-oracle.tangent[i]);
 for(unsigned s=0;s<4;s++){de=fmax(de,fabs(production.energy[s]-oracle.energy[s]));eo=fmax(eo,fabs(oracle.energy[s]));}
 double fo=norm(oracle.force,24),floor=1e-4*(*k0norm)*length;
 Error e={.force=sqrt(df)/fmax(fo,floor),.force_floor=fo<floor,.tangent=sqrt(dk)/norm(oracle.tangent,576),.energy=de/fmax(eo,1e-8*floor*length),.local=dq,.sym_p=asymmetry(production.tangent),.sym_o=asymmetry(oracle.tangent)};
 double raw=fo>0?sqrt(df)/fo:0;
 printf("%-18s %-26s |f|=%.3e force %.2e%s (raw %.1e) tangent %.2e energy %.2e local %.2e sym prod %.1e oracle %.1e\n",g->name,label,fo,e.force,e.force_floor?"*":" ",raw,e.tangent,e.energy,e.local,e.sym_p,e.sym_o);
 if(!e.force_floor&&category!=RIGID)raw_worst=fmax(raw_worst,raw);
 Error *w=worst+category;w->force=fmax(w->force,e.force);w->tangent=fmax(w->tangent,e.tangent);w->energy=fmax(w->energy,e.energy);w->local=fmax(w->local,e.local);w->sym_p=fmax(w->sym_p,e.sym_p);w->sym_o=fmax(w->sym_o,e.sym_o);counts[category]++;total_states++;
 for(unsigned i=0;i<4;i++)CHECK(isfinite(production.energy[i]));
}
static void parity(const char *label,const LabVec3 p[4],double t,double e,double nu,const double u[24]){
 LabNonlinearShellElement a,b;memset(&a,0x5a,sizeof a);b=a;LabNonlinearShellElement snapshot=a;
 LabResult so=lab_nonlinear_shell_element_oracle(p,t,e,nu,u,&a),sp=lab_nonlinear_shell_element(p,t,e,nu,u,&b);
 printf("rejection parity %-34s oracle %d \"%s\" | production %d \"%s\"\n",label,so.code,so.message,sp.code,sp.message);
 CHECK(so.code&&sp.code==so.code&&!strcmp(so.message,sp.message));CHECK(!memcmp(&a,&snapshot,sizeof a)&&!memcmp(&b,&snapshot,sizeof b));
}
static void rejections(void){
 const LabVec3 p[4]={{0,0,0},{2,0,0},{2,1,0},{0,1,0}};double u[24]={0};
 u[3]=NAN;parity("nonfinite state",p,.02,2e8,.3,u);
 memset(u,0,sizeof u);u[3]=3.1415927;parity("rotation outside pi chart",p,.02,2e8,.3,u);
 memset(u,0,sizeof u);u[6]=-3;parity("inverted corner (distortion)",p,.02,2e8,.3,u);
 memset(u,0,sizeof u);for(unsigned n=0;n<4;n++)u[6*n+2]=n==2?2:0;parity("severe warping",p,.02,2e8,.3,u);
 memset(u,0,sizeof u);u[6]=-2;u[12]=-2;parity("collapsed chord",p,.02,2e8,.3,u);
 memset(u,0,sizeof u);u[5]=3.0;parity("relative rotation beyond log chart",p,.02,2e8,.3,u);
 memset(u,0,sizeof u);LabVec3 skew[4]={p[0],p[1],{2.01,1,0},p[3]};parity("skew reference element",skew,.02,2e8,.3,u);
 LabVec3 warped[4]={p[0],p[1],{2,1,1e-6},p[3]};parity("1 um out-of-plane reference corner",warped,.02,2e8,.3,u);
 parity("zero thickness",p,0,2e8,.3,u);parity("negative Young",p,.02,-1,.3,u);parity("Poisson 0.5",p,.02,2e8,.5,u);parity("nonfinite thickness",p,NAN,2e8,.3,u);
 LabNonlinearShellElement out;CHECK(lab_nonlinear_shell_element(NULL,.02,2e8,.3,u,&out).code==LAB_INVALID&&lab_nonlinear_shell_element(p,.02,2e8,.3,NULL,&out).code==LAB_INVALID&&lab_nonlinear_shell_element(p,.02,2e8,.3,u,NULL).code==LAB_INVALID);
}
int main(void){
 double ra[3]={1,2,-3},rn=sqrt(14),rth[3]={.4*ra[0]/rn,.4*ra[1]/rn,.4*ra[2]/rn},rr[3][3];rodrigues(rth,rr);
 Geometry geometry[3]={
  {"2x1 thin",{{0,0,0},{2,0,0},{2,1,0},{0,1,0}},.02,2e8,.3},
  {"0.625x0.5 A4",{{0,0,0},{.625,0,0},{.625,.5,0},{0,.5,0}},.1,1.2e6,0},
  {"0.4x0.9 3D plate",{{0,0,0},{0,0,0},{0,0,0},{0,0,0}},.005,69e9,.33}};
 {double base[4][3]={{0,0,0},{.4,0,0},{.4,.9,0},{0,.9,0}};for(unsigned a=0;a<4;a++){double v[3];for(unsigned i=0;i<3;i++){v[i]=0;for(unsigned j=0;j<3;j++)v[i]+=rr[i][j]*base[a][j];}geometry[2].p[a]=(LabVec3){v[0]+3,v[1]-2,v[2]+.5};}}
 const double axis[3]={.3,-.5,.8},translation[3]={1.5,-.7,.4};
 for(unsigned gi=0;gi<3;gi++){
  const Geometry *g=geometry+gi;double length=fmax(sqrt(lab_dot(lab_sub(g->p[1],g->p[0]),lab_sub(g->p[1],g->p[0]))),sqrt(lab_dot(lab_sub(g->p[3],g->p[0]),lab_sub(g->p[3],g->p[0]))));
  double zero[24]={0},k0[576],mass[576];LabVec3 frame[3];CHECK(!lab_shell_element(g->p,g->t,g->e,g->nu,1,k0,mass,frame).code);double k0norm=norm(k0,576);
  char label[64];double u[24],deformed[24],zero_rotation[24]={0};
  const double phis[]={0,1e-8,1e-4,.1,.5,1.5,2.5};
  for(unsigned i=0;i<7;i++){CHECK(rigid_motion(g,zero_rotation,phis[i],axis,translation,u));snprintf(label,sizeof label,"rigid phi=%g",phis[i]);compare(g,RIGID,label,u,&k0norm,length);}
  (void)zero;
  const double amps[]={1e-2,1e-3,1e-6};
  for(unsigned i=0;i<3;i++){
   field(g,MEMBRANE,amps[i],u);snprintf(label,sizeof label,"membrane %g",amps[i]);compare(g,MEMBRANE,label,u,&k0norm,length);
   field(g,BENDING,amps[i],u);snprintf(label,sizeof label,"bending %g",amps[i]);compare(g,BENDING,label,u,&k0norm,length);
   field(g,SHEAR,amps[i],u);snprintf(label,sizeof label,"shear %g",amps[i]);compare(g,SHEAR,label,u,&k0norm,length);
  }
  const double combos[]={.1,.5,1.5,2.5};
  for(unsigned i=0;i<4;i++){
   double a1[24],a2[24],a3[24];field(g,MEMBRANE,1e-3,a1);field(g,BENDING,1e-2,a2);field(g,SHEAR,1e-3,a3);
   for(unsigned j=0;j<24;j++)deformed[j]=a1[j]+a2[j]+a3[j];
   if(!rigid_motion(g,deformed,combos[i],axis,translation,u)){puts("composition outside chart (skipped)");continue;}
   snprintf(label,sizeof label,"rot %g + m/b/s",combos[i]);compare(g,COMBINED,label,u,&k0norm,length);
   field(g,BENDING,1e-6,a2);for(unsigned j=0;j<24;j++)deformed[j]=a2[j];
   if(rigid_motion(g,deformed,combos[i],axis,translation,u)){snprintf(label,sizeof label,"rot %g + bending 1e-6",combos[i]);compare(g,COMBINED,label,u,&k0norm,length);}
  }
  for(unsigned i=0;i<2;i++){field(g,RANDOM,i?1e-3:3e-2,u);snprintf(label,sizeof label,"random %s",i?"1e-3":"3e-2");compare(g,RANDOM,label,u,&k0norm,length);}
 }
 puts("\nmaximum production-vs-oracle differences by category (force normalized by max(|f_oracle|, 1e-4 |K0|_F L); * = near-rigid floor):");
 double wf=0,wk=0;
 for(unsigned c=0;c<CATEGORIES;c++){printf("%-24s states %2u force %.3e tangent %.3e energy %.3e local %.3e asym prod %.2e oracle %.2e\n",category_name[c],counts[c],worst[c].force,worst[c].tangent,worst[c].energy,worst[c].local,worst[c].sym_p,worst[c].sym_o);wf=fmax(wf,worst[c].force);wk=fmax(wk,worst[c].tangent);}
 printf("largest raw relative force error over deformed (non-floor) states %.3e\n",raw_worst);
 printf("states compared %u, identical rejections %u, maximum force %.3e (limit 1e-10), maximum tangent %.3e (limit 1e-9)\n",total_states,rejected_equal,wf,wk);
 CHECK(total_states>=20&&wf<=1e-10&&wk<=1e-9);
 for(unsigned c=0;c<CATEGORIES;c++)CHECK(worst[c].sym_p<=fmax(worst[c].sym_o,1e-15));
 rejections();
 puts("nonlinear shell production vs oracle accuracy, determinism, symmetry, rejection parity: PASS");return 0;
}
