/* Phase 23D-A performance gate: microseconds per lab_nonlinear_shell_element call
   (forces + exact consistent tangent) on the 23D-0 A4 reference states: element
   0.625 x 0.5, t=0.1, E=1.2e6, nu=0; a rigid rotation phi about a fixed axis plus
   a small deformation (the state is inside the validated chart). Single thread.
   Usage: bench_nonlinear_shell_element [calls] [oracle_calls] */
#include "oracle_nonlinear_shell.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
static double now(void){struct timespec t;clock_gettime(CLOCK_MONOTONIC,&t);return t.tv_sec+1e-9*t.tv_nsec;}
static double rnd(unsigned *s){*s=*s*1664525u+1013904223u;return ((*s>>8)&0xFFFF)/32768.0-1.0;}
static void rodrigues(const double th[3],double R[3][3]){
 double a=sqrt(th[0]*th[0]+th[1]*th[1]+th[2]*th[2]);double K[3][3]={{0,-th[2],th[1]},{th[2],0,-th[0]},{-th[1],th[0],0}};
 double s=a<1e-8?1:sin(a)/a,c=a<1e-8?.5:(1-cos(a))/(a*a);
 for(int i=0;i<3;i++)for(int j=0;j<3;j++){double kk=0;for(int k=0;k<3;k++)kk+=K[i][k]*K[k][j];R[i][j]=(i==j)+s*K[i][j]+c*kk;}
}
int main(int argc,char **argv){
 long calls=argc>1?atol(argv[1]):20000,oracle_calls=argc>2?atol(argv[2]):50;
 const double a=.625,b=.5,t=.1,E=1.2e6,nu=0;
 LabVec3 p[4]={{0,0,0},{a,0,0},{a,b,0},{0,b,0}};
 const double phis[]={0,1e-4,.1,.5,1.5};const char *names[]={"zero state","phi=1e-4 (series)","phi=0.1","phi=0.5","phi=1.5"};
 double axis[3]={.3,-.5,.8};double an=sqrt(axis[0]*axis[0]+axis[1]*axis[1]+axis[2]*axis[2]);for(int i=0;i<3;i++)axis[i]/=an;
 LabReducedMesh mesh={.nodes=p,.element_count=1,.node_count=4,.hash=1};LabReducedElement element={.node={0,1,2,3},.count=4,.thickness=t};mesh.elements=&element;
 LabNonlinearShellTable *table=NULL;double young=E,poisson=nu;if(lab_nonlinear_shell_table_create(&mesh,&young,&poisson,&table).code)return 1;
 const LabNonlinearShellReference *reference=lab_nonlinear_shell_table_element(table,0);
 printf("calls per case %ld (oracle %ld); columns: self-contained | cached reference | oracle (long double) | speedup\n",calls,oracle_calls);
 double worst=0,sum=0;
 for(unsigned c=0;c<5;c++){
  double th[3]={axis[0]*phis[c],axis[1]*phis[c],axis[2]*phis[c]},R[3][3];rodrigues(th,R);
  double u[24];unsigned seed=12345;double cx=a/2,cy=b/2;
  for(unsigned n=0;n<4;n++){
   double X[3]={p[n].x-cx,p[n].y-cy,0};
   for(int i=0;i<3;i++){double rx=0;for(int j=0;j<3;j++)rx+=R[i][j]*X[j];u[6*n+i]=rx-X[i]+(phis[c]>0?.01:0)*a*phis[c]+1e-4*a*(phis[c]>0?rnd(&seed):0);}
   for(int i=0;i<3;i++)u[6*n+3+i]=th[i]+(phis[c]>0?1e-4*rnd(&seed):0);
  }
  LabNonlinearShellElement out;LabResult r=lab_nonlinear_shell_element(p,t,E,nu,u,&out);if(r.code){printf("%-20s REJECTED: %s\n",names[c],r.message);continue;}
  double t0=now();for(long i=0;i<calls;i++)r=lab_nonlinear_shell_element(p,t,E,nu,u,&out);double plain=1e6*(now()-t0)/calls;
  t0=now();for(long i=0;i<calls;i++)r=lab_nonlinear_shell_evaluate(reference,u,&out);double cached=1e6*(now()-t0)/calls;
  t0=now();for(long i=0;i<oracle_calls;i++)r=lab_nonlinear_shell_element_oracle(p,t,E,nu,u,&out);double oracle=1e6*(now()-t0)/oracle_calls;
  printf("%-20s %9.2f us  %9.2f us  %10.1f us  x%.0f\n",names[c],plain,cached,oracle,oracle/cached);
  worst=fmax(worst,cached);sum+=cached;
 }
 printf("worst cached-reference call %.2f us, mean %.2f us\n",worst,sum/5);
 lab_nonlinear_shell_table_destroy(table);return 0;
}
