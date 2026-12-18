#include "../src/structural/reduced_internal.h"
#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <string.h>
static double energy(const double *k,const double *u,unsigned n){double e=0;for(unsigned i=0;i<n;i++)for(unsigned j=0;j<n;j++)e+=u[i]*k[n*i+j]*u[j];return e;}
int main(void){
 LabSectionProperties s;assert(!lab_section_properties(0,.02,.03,0,0,&s).code);assert(fabs(s.area-.0006)<1e-16);assert(fabs(s.iy-.02*pow(.03,3)/12)<1e-20);
 for(unsigned family=1;family<4;family++){assert(!lab_section_properties(family,.04,.06,.002,.003,&s).code);double area=family==1?.04*.06-.036*.054:2*.04*.003+.002*.054;assert(fabs(s.area-area)<1e-17);assert(s.iy>0&&s.iz>0&&s.j>0);}
 assert(lab_section_properties(1,.04,.03,-1,.002,&s).code);assert(lab_section_properties(0,NAN,.03,0,0,&s).code);
 LabVec3 f[3];assert(lab_element_frame((LabVec3){1,0,0},(LabVec3){1,1e-10,0},f).code);
 assert(!lab_section_properties(0,.02,.03,0,0,&s).code);double k[576],m[576],u[24]={0};assert(!lab_beam_element(.25,&s,69e9,.3,2700,k,m).code);
 u[6]=1e-4;assert(fabs(energy(k,u,12)-69e9*s.area/.25*1e-8)<1e-10);
 memset(u,0,sizeof u);u[5]=u[11]=1;u[7]=.25;assert(fabs(energy(k,u,12))<1e-6);
 LabVec3 p[4]={{0,0,0},{1,0,0},{1,1,0},{0,1,0}};assert(!lab_shell_element(p,.01,1e7,.3,1,k,m,f).code);
 memset(u,0,sizeof u);for(unsigned i=0;i<4;i++){u[6*i]=.001*p[i].x;u[6*i+1]=-.0003*p[i].y;}
 LabReducedElementResult r;assert(!lab_shell_recover(p,.01,1e7,.3,u,&r,NULL).code);assert(fabs(r.mid[0]-10000)<1e-9&&fabs(r.mid[1])<1e-9);
 memset(u,0,sizeof u);for(unsigned i=0;i<4;i++){u[6*i]=-p[i].y;u[6*i+1]=p[i].x;u[6*i+5]=1;u[6*i+2]=2*p[i].y-3*p[i].x;u[6*i+3]=2;u[6*i+4]=3;}
 assert(fabs(energy(k,u,24))<1e-8);assert(!lab_shell_recover(p,.01,1e7,.3,u,&r,NULL).code);assert(r.maximum_stress<1e-8);
 p[2].z=.01;assert(lab_shell_element(p,.01,1e7,.3,1,k,m,f).code);
 puts("PASS section properties, invalid dimensions/frames, beam rigid modes, shell membrane patch/objectivity");
}
