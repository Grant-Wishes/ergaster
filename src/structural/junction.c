#include "lab/submodel.h"
#include "reduced_internal.h"
#include "internal.h"
#include <math.h>
#include <string.h>

static double length(LabVec3 v){return sqrt(lab_dot(v,v));}
static LabVec3 value(const LabStructuralResult *g,uint32_t node,unsigned offset){const double *v=g->displacement+6*node+offset;return (LabVec3){v[0],v[1],v[2]};}
/* One shared axial edge, evaluated from the retained half-open axial interval.
   The transverse derivative is the adjacent Q4 one-sided derivative. */
static bool branch(const LabStructuralResult *g,LabId region,LabVec3 origin,LabVec3 axis,LabVec3 crosspoint,LabVec3 outward,double station,double span,LabVec3 *u,LabVec3 *theta,LabVec3 *gradient,uint32_t *anchor){
 const LabReducedMesh *m=&g->reduced->mesh;
 for(size_t i=0;i<m->element_count;i++){
  const LabReducedElement *e=m->elements+i;if(e->region!=region||e->count!=4)continue;
  LabVec3 p=m->nodes[e->node[0]];double x=lab_dot(lab_sub(p,origin),axis),dx=length(lab_sub(m->nodes[e->node[1]],p));
  if(station<x-1e-12||station>x+dx+1e-12||(station>=x+dx-1e-12&&x+dx<span-1e-12))continue;
  for(unsigned side=0;side<2;side++){
   unsigned a=side?3:0,b=side?2:1,c=side?0:3,d=side?1:2;
   LabVec3 edge=lab_sub(m->nodes[e->node[a]],lab_mul(axis,x)),across=lab_sub(m->nodes[e->node[c]],m->nodes[e->node[a]]);double width=length(across);
   if(length(lab_sub(edge,crosspoint))>1e-10||lab_dot(across,outward)<width*(1-1e-10))continue;
   double t=fmax(0,fmin(1,(station-x)/dx));
   *u=lab_add(lab_mul(value(g,e->node[a],0),1-t),lab_mul(value(g,e->node[b],0),t));
   *theta=lab_add(lab_mul(value(g,e->node[a],3),1-t),lab_mul(value(g,e->node[b],3),t));
   LabVec3 far=lab_add(lab_mul(value(g,e->node[c],0),1-t),lab_mul(value(g,e->node[d],0),t));
   *gradient=lab_mul(lab_sub(far,*u),1/width);*anchor=e->node[a];return true;
  }
 }
 return false;
}
LabResult lab_submodel_junction(const LabStructuralResult *g,LabId region,LabVec3 point,LabVec3 original,LabVec3 *out,LabJunctionEvidence *evidence){
 if(!g||!g->definition||!g->reduced||!g->displacement||!out||!evidence)return lab_result(LAB_INVALID,region,"JUNCTION_AMBIGUOUS: missing field/output");
 *out=original;memset(evidence,0,sizeof *evidence);
 if(g->reduced->mesh.representation!=2)return lab_result(LAB_OK,region,"beam transfer");
 const LabProject *p=lab_project(g->definition);const LabStructuralIdealization *d=lab_region_idealization(p,region);if(!d)return lab_result(LAB_REFERENCE_MISSING,region,"JUNCTION_AMBIGUOUS: missing idealization");
 LabVec3 f[3],origin={d->ox,d->oy,d->oz};double span,dimensions[4];LabSectionProperties properties;LabResult st=lab_element_frame((LabVec3){d->ax,d->ay,d->az},(LabVec3){d->yx,d->yy,d->yz},f);if(st.code)return st;
 st=lab_idealization_length(p,d,&span);if(st.code)return st;st=lab_structural_section_evaluate(p,d->section,&properties,dimensions);if(st.code)return st;
 LabReducedWall walls[5];unsigned nw=lab_reduced_walls(lab_structural_section(p,d->section)->family,dimensions,walls);double jy[10],jz[10];unsigned nj=0;
 for(unsigned w=0;w<nw;w++)for(unsigned end=0;end<2;end++){
  double y=end?walls[w].by:walls[w].ay,z=end?walls[w].bz:walls[w].az;bool seen=false;
  for(unsigned j=0;j<nj;j++)seen=seen||(hypot(y-jy[j],z-jz[j])<1e-12);
  if(!seen){jy[nj]=y;jz[nj++]=z;}
 }
 double station=lab_dot(lab_sub(point,origin),f[0]);unsigned active=0;
 for(unsigned j=0;j<nj;j++){
  unsigned incident[5],count=0;double vy[5],vz[5],thickness=0,min_sine=1;
  for(unsigned w=0;w<nw;w++)for(unsigned end=0;end<2;end++){
   double y=end?walls[w].by:walls[w].ay,z=end?walls[w].bz:walls[w].az;
   if(hypot(y-jy[j],z-jz[j])>=1e-12)continue;
   double dy=(end?walls[w].ay:walls[w].by)-y,dz=(end?walls[w].az:walls[w].bz)-z,h=hypot(dy,dz);
   incident[count]=w;vy[count]=dy/h;vz[count++]=dz/h;thickness=fmax(thickness,walls[w].t);
  }
  bool nonparallel=false;for(unsigned a=0;a<count;a++)for(unsigned b=0;b<a;b++){double sine=fabs(vy[a]*vz[b]-vz[a]*vy[b]);if(sine>1e-8){nonparallel=true;min_sine=fmin(min_sine,sine);}}
  if(!nonparallel)continue;
  LabVec3 base=lab_add(origin,lab_add(lab_mul(f[1],jy[j]),lab_mul(f[2],jz[j]))),line=lab_add(base,lab_mul(f[0],station)),r=lab_sub(point,line);
  double distance=length(r),core=thickness/min_sine,outer=2*core;
  if(distance>=outer)continue;
  if(++active>1)return lab_result(LAB_CONFLICT,region,"JUNCTION_AMBIGUOUS: overlapping junction transition regions");
  double m00=0,m01=0,m11=0,total=0;LabVec3 b0={0},b1={0},uj={0},tj={0},grad[5],directions[5];uint32_t anchor=UINT32_MAX;
  for(unsigned a=0;a<count;a++){
   unsigned w=incident[a];LabVec3 u,theta;uint32_t node;directions[a]=lab_add(lab_mul(f[1],vy[a]),lab_mul(f[2],vz[a]));
   if(!branch(g,region,origin,f[0],base,directions[a],station,span,&u,&theta,grad+a,&node))return lab_result(LAB_REFERENCE_MISSING,region,"JUNCTION_AMBIGUOUS: incident shared edge missing");
   if(a&&node!=anchor)return lab_result(LAB_CONFLICT,region,"JUNCTION_AMBIGUOUS: incident walls do not share DOFs");
   anchor=node;uj=u;tj=theta;
   double weight=walls[w].t;LabVec3 target=lab_sub(grad[a],lab_cross(theta,directions[a]));
   m00+=weight*vy[a]*vy[a];m01+=weight*vy[a]*vz[a];m11+=weight*vz[a]*vz[a];total+=weight;
   b0=lab_add(b0,lab_mul(target,weight*vy[a]));b1=lab_add(b1,lab_mul(target,weight*vz[a]));
  }
  double det=m00*m11-m01*m01;if(!(det>1e-12*total*total))return lab_result(LAB_CONFLICT,region,"JUNCTION_AMBIGUOUS: rank deficient transverse projection");
  LabVec3 cy=lab_mul(lab_sub(lab_mul(b0,m11),lab_mul(b1,m01)),1/det),cz=lab_mul(lab_sub(lab_mul(b1,m00),lab_mul(b0,m01)),1/det);
  double residual=0;for(unsigned a=0;a<count;a++){
   LabVec3 predicted=lab_add(lab_cross(tj,directions[a]),lab_add(lab_mul(cy,vy[a]),lab_mul(cz,vz[a]))),error=lab_sub(predicted,grad[a]);
   residual+=walls[incident[a]].t*lab_dot(error,error);
  }
  LabVec3 common=lab_add(uj,lab_add(lab_cross(tj,r),lab_add(lab_mul(cy,lab_dot(r,f[1])),lab_mul(cz,lab_dot(r,f[2])))));
  double t=fmax(0,fmin(1,(distance-core)/core)),weight=1-t*t*(3-2*t);
  *out=lab_add(original,lab_mul(lab_sub(common,original),weight));
  *evidence=(LabJunctionEvidence){.incident_branches=count,.projection_residual=sqrt(residual/total),.correction=length(lab_sub(*out,original)),.core_radius=core,.weight=weight};
 }
 return lab_result(LAB_OK,region,active?"JUNCTION_PROJECTED: common line anchored transverse jet":"single wall transfer");
}
