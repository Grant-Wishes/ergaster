#include "lab/nonlinear_shell.h"
#include "../src/structural/reduced_internal.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#define CHECK(x) do{if(!(x)){fprintf(stderr,"nonlinear shell:%d %s\n",__LINE__,#x);exit(1);}}while(0)
static const LabVec3 p[4]={{0,0,0},{2,0,0},{2,1,0},{0,1,0}};
static LabNonlinearShellElement element(const double u[24]){LabNonlinearShellElement r;LabResult s=lab_nonlinear_shell_element(p,.02,2e8,.3,u,&r);if(s.code)fprintf(stderr,"%s\n",s.message);CHECK(!s.code);return r;}
static void rigid(double angle,LabVec3 axis,LabVec3 translation){
 double norm=hypot(hypot(axis.x,axis.y),axis.z),v[3]={axis.x/norm,axis.y/norm,axis.z/norm},u[24]={0},max=0;
 for(unsigned a=0;a<4;a++){double x[3]={p[a].x,p[a].y,p[a].z},tr[3]={translation.x,translation.y,translation.z};double dot=x[0]*v[0]+x[1]*v[1]+x[2]*v[2];for(unsigned j=0;j<3;j++){u[6*a+j]=(cos(angle)-1)*x[j]+sin(angle)*(v[(j+1)%3]*x[(j+2)%3]-v[(j+2)%3]*x[(j+1)%3])+(1-cos(angle))*dot*v[j]+tr[j];u[6*a+3+j]=angle*v[j];}}
 LabNonlinearShellElement r=element(u);for(unsigned j=0;j<24;j++)max=fmax(max,fabs(r.local[j]));double energy=0;for(unsigned j=0;j<4;j++)energy+=r.energy[j];printf("objectivity angle %.9g local %.12g energy %.12g stress %.12g\n",angle,max,energy,r.stress.maximum_stress);CHECK(max<5e-14&&fabs(energy)<1e-18&&r.stress.maximum_stress<1e-5);
}
static void matrix_rotation(const double theta[3],double r[3][3]){
 double angle=hypot(hypot(theta[0],theta[1]),theta[2]),a=angle?sin(angle)/angle:1,b=angle?(1-cos(angle))/(angle*angle):.5;
 double skew[3][3]={{0,-theta[2],theta[1]},{theta[2],0,-theta[0]},{-theta[1],theta[0],0}};
 for(unsigned j=0;j<3;j++)for(unsigned k=0;k<3;k++)r[j][k]=(j==k)+a*skew[j][k]+b*(theta[j]*theta[k]-(j==k?angle*angle:0));
}
static void deformed_objectivity(void){
 double u[24],v[24],q[3][3],rotation[3]={.6,-1.2,.4};matrix_rotation(rotation,q);
 for(unsigned i=0;i<24;i++)u[i]=.01*sin((i+1)*.7);
 for(unsigned node=0;node<4;node++){
  double rn[3][3],composed[3][3]={{0}},x[3]={p[node].x,p[node].y,p[node].z};matrix_rotation(u+6*node+3,rn);
  for(unsigned i=0;i<3;i++){v[6*node+i]=2-x[i];for(unsigned j=0;j<3;j++)v[6*node+i]+=q[i][j]*(x[j]+u[6*node+j]);for(unsigned j=0;j<3;j++)for(unsigned k=0;k<3;k++)composed[i][j]+=q[i][k]*rn[k][j];}
  double angle=acos((composed[0][0]+composed[1][1]+composed[2][2]-1)/2),factor=angle/(2*sin(angle));
  for(unsigned i=0;i<3;i++)v[6*node+3+i]=factor*(composed[(i+2)%3][(i+1)%3]-composed[(i+1)%3][(i+2)%3]);
 }
 LabNonlinearShellElement before=element(u),after=element(v);double error=0;for(unsigned i=0;i<4;i++)error=fmax(error,fabs(after.energy[i]/before.energy[i]-1));printf("deformed-state superposed rigid motion energy error %.12g\n",error);CHECK(error<1e-10);
 double dir[24],plus[24],minus[24];for(unsigned i=0;i<24;i++){dir[i]=sin(i+1);plus[i]=v[i]+1e-7*dir[i];minus[i]=v[i]-1e-7*dir[i];}
 LabNonlinearShellElement rp=element(plus),rm=element(minus);double err=0,den=0;for(unsigned i=0;i<24;i++){double kv=0;for(unsigned j=0;j<24;j++)kv+=after.tangent[24*i+j]*dir[j];double fd=(rp.force[i]-rm.force[i])/2e-7;err=hypot(err,kv-fd);den=hypot(den,fd);}printf("large rotated state tangent error %.12g\n",err/den);CHECK(err/den<2e-7);
 double theta[3]={.4,-1.1,.7},delta[3]={.3,-.2,.5},plus_t[3],minus_t[3],r[3][3],rplus[3][3],rminus[3][3],spin[3][3]={{0}};
 for(unsigned i=0;i<3;i++){plus_t[i]=theta[i]+1e-7*delta[i];minus_t[i]=theta[i]-1e-7*delta[i];}matrix_rotation(theta,r);matrix_rotation(plus_t,rplus);matrix_rotation(minus_t,rminus);
 for(unsigned i=0;i<3;i++)for(unsigned j=0;j<3;j++)for(unsigned k=0;k<3;k++)spin[i][j]+=(rplus[i][k]-rminus[i][k])/2e-7*r[j][k];
 LabVec3 m=lab_nonlinear_shell_spatial_moment((LabVec3){theta[0],theta[1],theta[2]},(LabVec3){2,-3,5});double spatial=m.x*spin[2][1]+m.y*spin[0][2]+m.z*spin[1][0],general=2*delta[0]-3*delta[1]+5*delta[2];printf("rotation reaction virtual work relative %.12g\n",fabs(spatial/general-1));CHECK(fabs(spatial/general-1)<1e-8);
}
int main(void){
 deformed_objectivity();
 rigid(0,(LabVec3){1,0,0},(LabVec3){10,-3,7});rigid(acos(-1)/2,(LabVec3){0,1,0},(LabVec3){0});rigid(2.4,(LabVec3){1,2,-3},(LabVec3){0});rigid(2.4,(LabVec3){1,2,-3},(LabVec3){10,-3,7});
 double u[24]={0},linear[576],mass[576];LabVec3 frame[3];CHECK(!lab_shell_element(p,.02,2e8,.3,1,linear,mass,frame).code);LabNonlinearShellElement zero=element(u);double err=0,den=0;for(unsigned j=0;j<576;j++){err=hypot(err,zero.tangent[j]-linear[j]);den=hypot(den,linear[j]);}printf("zero-state tangent/linear %.12g\n",err/den);CHECK(err/den<1e-12);
 for(unsigned state=0;state<4;state++){
  double direction[24],plus[24],minus[24];for(unsigned j=0;j<24;j++){u[j]=state*.01*sin((j+1)*1.3);direction[j]=cos((j+1)*2.3);plus[j]=u[j]+1e-7*direction[j];minus[j]=u[j]-1e-7*direction[j];}
  LabNonlinearShellElement r=element(u),rp=element(plus),rm=element(minus);err=den=0;double ferr=0,work=0,ep=0,em=0;
  for(unsigned j=0;j<24;j++){double kv=0;for(unsigned k=0;k<24;k++)kv+=r.tangent[24*j+k]*direction[k];double fd=(rp.force[j]-rm.force[j])/2e-7;err=hypot(err,kv-fd);den=hypot(den,fd);work+=r.force[j]*direction[j];}
  for(unsigned j=0;j<4;j++){ep+=rp.energy[j];em+=rm.energy[j];}ferr=fabs(work-(ep-em)/2e-7)/fmax(1,fabs(work));printf("tangent state %u relative %.12g energy gradient %.12g\n",state,err/den,ferr);CHECK(err/den<2e-7&&ferr<2e-7);
 }
 memset(u,0,sizeof u);u[6]=-3;LabNonlinearShellElement invalid,snapshot;memset(&invalid,0x5a,sizeof invalid);snapshot=invalid;CHECK(lab_nonlinear_shell_element(p,.02,2e8,.3,u,&invalid).code==LAB_FEM_BAD_ELEMENT);CHECK(!memcmp(&invalid,&snapshot,sizeof invalid));
 puts("nonlinear shell element objectivity, linear limit, tangent, energy and distortion: PASS");return 0;
}
