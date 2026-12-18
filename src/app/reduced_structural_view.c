#include "reduced_structural_view.h"
#include <math.h>
static LabVec3 position(const LabReducedMesh *m,const LabStructuralResult *r,const LabReducedView *v,const LabReducedElement *e,unsigned n){
 unsigned node=e->node[n];
 LabVec3 p=lab_reduced_point(m,e,n);if(!r||!v->deformed)return p;const double *u=r->mode_count?r->modes+6*m->node_count*(v->mode%r->mode_count):r->displacement;return lab_add(p,lab_mul(lab_reduced_translation(e,n,u+6*node),v->scale));
}
static double vm(const double *s){return sqrt(fmax(0,s[0]*s[0]+s[1]*s[1]-s[0]*s[1]+3*s[2]*s[2]));}
double lab_reduced_view_value(const LabReducedMesh *m,const LabStructuralResult *r,const LabReducedView *v,size_t element){
 const LabReducedElement *e=m->elements+element;if(!r)return e->quality;const LabReducedElementResult *q=r->reduced->elements+element;
 if(!v->map||r->mode_count){double value=0;const double *u=r->mode_count?r->modes+6*m->node_count*(v->mode%r->mode_count):r->displacement;for(unsigned j=0;j<e->count;j++){const double *p=u+6*e->node[j];LabVec3 move=lab_reduced_translation(e,j,p);value+=sqrt(lab_dot(move,move));}return value/e->count;}
 if(m->representation==1){if(v->map==1)return q->maximum_stress;return q->end_force[v->map==2?6:v->map==3?10:v->map==4?11:9];}
 switch(v->map){case 1:return vm(q->top);case 2:return vm(q->bottom);case 3:return q->membrane[0];case 4:return q->bending[0];default:return e->quality;}
}
const char *lab_reduced_view_quantity(unsigned representation,unsigned map){const char *beam[]={"Displacement (element mean)","Axial + bending stress estimate","Axial force N","Bending My","Bending Mz","Torsion T"},*shell[]={"Displacement (element mean)","Top surface von Mises","Bottom surface von Mises","Membrane Nxx","Bending Mxx","Element quality"};return representation==1?beam[map%6]:shell[map%6];}
const char *lab_reduced_view_unit(unsigned representation,unsigned map){return map==0?"m":map==1|| (representation==2&&map==2)?"Pa":representation==1?(map==2?"N":"Nm"):map==3?"N/m":map==4?"N":"";}
void lab_reduced_view_draw(LabApp *a,LabRect viewport,const LabReducedMesh *m,const LabStructuralResult *r,const LabReducedView *v){
 double lo=INFINITY,hi=-INFINITY;for(size_t i=0;i<m->element_count;i++){double q=lab_reduced_view_value(m,r,v,i);lo=fmin(lo,q);hi=fmax(hi,q);}if(v->manual){lo=v->minimum;hi=v->maximum;}if(!(hi>lo))hi=lo+1;
 for(size_t i=0;i<m->element_count;i++){
  const LabReducedElement *e=m->elements+i;LabVec3 points[4],center={0};for(unsigned j=0;j<e->count;j++){points[j]=position(m,r,v,e,j);center=lab_add(center,lab_mul(points[j],1.0/e->count));}
  double f=fmax(0,fmin(1,(lab_reduced_view_value(m,r,v,i)-lo)/(hi-lo)));LabColor color={.12+.8*f,.2+.67*f,.43-.2*f,1};
  if(e->count==2)lab_render_line(&a->canvas,&a->camera,viewport,points[0],points[1],color,4);
  else {lab_render_triangle(&a->canvas,&a->camera,viewport,points[0],points[1],points[2],color);lab_render_triangle(&a->canvas,&a->camera,viewport,points[0],points[2],points[3],color);if(v->edges)for(unsigned j=0;j<4;j++)lab_render_line(&a->canvas,&a->camera,viewport,points[j],points[(j+1)%4],lab_design()->border,1);}
  if(v->overlay)for(unsigned j=0;j<(e->count==2?1:4);j++)lab_render_line(&a->canvas,&a->camera,viewport,lab_reduced_point(m,e,j),lab_reduced_point(m,e,(j+1)%e->count),lab_design()->muted,1);
  if(v->normals){LabVec3 normal=e->frame[2];if(r&&r->nonlinear&&e->count==4){normal=lab_cross(lab_sub(points[1],points[3]),lab_sub(points[2],points[0]));double n=sqrt(lab_dot(normal,normal));if(n>0)normal=lab_mul(normal,1/n);}double length=.2*(e->count==2?e->measure:sqrt(e->measure));lab_render_line(&a->canvas,&a->camera,viewport,center,lab_add(center,lab_mul(normal,length)),lab_design()->warning,1);if(e->count==2)lab_render_line(&a->canvas,&a->camera,viewport,center,lab_add(center,lab_mul(e->frame[1],length)),lab_design()->accent,1);}
 }
 a->canvas.world_count=a->canvas.count;
}
bool lab_reduced_view_pick(LabApp *a,LabRect viewport,const LabReducedMesh *m,const LabStructuralResult *r,const LabReducedView *v,double x,double y,size_t *element){
 LabVec3 origin,direction;lab_camera_ray(&a->camera,viewport,x,y,&origin,&direction);double nearest=INFINITY;bool found=false;
 for(size_t i=0;i<m->element_count;i++){
  const LabReducedElement *e=m->elements+i;LabVec3 p[4];for(unsigned j=0;j<e->count;j++)p[j]=position(m,r,v,e,j);
  if(e->count==2){double ax,ay,bx,by;if(!lab_camera_project(&a->camera,viewport,p[0],&ax,&ay)||!lab_camera_project(&a->camera,viewport,p[1],&bx,&by))continue;double dx=bx-ax,dy=by-ay,t=fmax(0,fmin(1,((x-ax)*dx+(y-ay)*dy)/fmax(dx*dx+dy*dy,1e-20))),distance=hypot(x-ax-t*dx,y-ay-t*dy);if(distance<10&&distance<nearest){nearest=distance;*element=i;found=true;}continue;}
  for(unsigned tri=0;tri<2;tri++){LabVec3 e1=lab_sub(p[tri+1],p[0]),e2=lab_sub(p[tri+2],p[0]),h=lab_cross(direction,e2);double det=lab_dot(e1,h);if(fabs(det)<1e-20)continue;LabVec3 delta=lab_sub(origin,p[0]);double u=lab_dot(delta,h)/det;if(u<0||u>1)continue;LabVec3 q=lab_cross(delta,e1);double w=lab_dot(direction,q)/det,depth=lab_dot(e2,q)/det;if(w<0||u+w>1||depth<0||depth>=nearest)continue;nearest=depth;*element=i;found=true;}
 }
 return found;
}
