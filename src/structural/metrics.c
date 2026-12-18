#include "lab/structural_metrics.h"
#include "lab/boundary.h"
#include "internal.h"
#include "compensated.h"
#include <math.h>
#include <stdlib.h>
#include <string.h>
typedef struct {double value,weight;} Sample;
static int by_value(const void *a,const void *b){double x=((const Sample*)a)->value,y=((const Sample*)b)->value;return x<y?-1:x>y;}
static bool inside(LabVec3 p,const double lo[3],const double hi[3]){return p.x>=lo[0]-1e-12&&p.x<=hi[0]+1e-12&&p.y>=lo[1]-1e-12&&p.y<=hi[1]+1e-12&&p.z>=lo[2]-1e-12&&p.z<=hi[2]+1e-12;}
static LabVec3 centroid(const LabStructuralResult *r,size_t i,double *measure){
 LabVec3 c={0,0,0};
 if(r->reduced){const LabReducedElement *e=r->reduced->mesh.elements+i;for(unsigned a=0;a<e->count;a++)c=lab_add(c,lab_mul(lab_reduced_point(&r->reduced->mesh,e,a),1.0/e->count));*measure=e->measure;}
 else{const LabFemTet *t=r->mesh.elements+i;for(unsigned a=0;a<4;a++)c=lab_add(c,lab_mul(r->mesh.nodes[t->node[a]],.25));*measure=t->volume;}
 return c;
}
/* Shell plane stress xx,yy,xy lives in the element frame; project onto a global axis. */
static double normal_stress(const double s[3],const LabVec3 f[3],unsigned axis){
 double n0=axis==0?f[0].x:axis==1?f[0].y:f[0].z,n1=axis==0?f[1].x:axis==1?f[1].y:f[1].z;
 return s[0]*n0*n0+s[1]*n1*n1+2*s[2]*n0*n1;
}
static double element_value(const LabStructuralResult *r,size_t i,unsigned component){
 if(r->reduced){
  const LabReducedElement *e=r->reduced->mesh.elements+i;const LabReducedElementResult *q=r->reduced->elements+i;
  if(component==3)return q->maximum_stress;
  if(r->reduced->mesh.representation==1){double along=component==0?e->frame[0].x:component==1?e->frame[0].y:e->frame[0].z;return fabs(along)>=.5?q->maximum_stress:0;}
  return fmax(fabs(normal_stress(q->top,e->frame,component)),fabs(normal_stress(q->bottom,e->frame,component)));
 }
 const LabFemElementResult *q=r->elements+i;
 if(component==3)return q->von_mises;
 return fabs(q->stress[component]);
}
/* Where the global raw maximum sits: near a supported or loaded node (within three element
   edges), or elsewhere. This informs, never overrides, the convergence classification. */
static unsigned origin_of(const LabStructuralResult *r,LabVec3 peak){
 LabHotspotClass cls=lab_boundary_classify(r,0,peak,NULL);
 if(cls==LAB_HOTSPOT_CUT)return LAB_PEAK_OTHER; /* explicit transfer provenance, not a physical support */
 if(cls==LAB_HOTSPOT_LOAD||cls==LAB_HOTSPOT_SUPPORT||cls==LAB_HOTSPOT_GLOBAL)return cls==LAB_HOTSPOT_LOAD?LAB_PEAK_LOAD:cls==LAB_HOTSPOT_SUPPORT?LAB_PEAK_SUPPORT:LAB_PEAK_OTHER;
 unsigned c=lab_structural_components(r);size_t n=lab_structural_node_count(r);const LabVec3 *nodes=lab_structural_nodes(r);
 double reaction=0,force=0;
 for(size_t i=0;i<n;i++){reaction=fmax(reaction,hypot(hypot(r->reaction[c*i],r->reaction[c*i+1]),r->reaction[c*i+2]));force=fmax(force,hypot(hypot(r->force[c*i],r->force[c*i+1]),r->force[c*i+2]));}
 double near_support=INFINITY,near_load=INFINITY;
 for(size_t i=0;i<n;i++){
  LabVec3 d=lab_sub(nodes[i],peak);double distance=sqrt(lab_dot(d,d));
  if(reaction>0&&hypot(hypot(r->reaction[c*i],r->reaction[c*i+1]),r->reaction[c*i+2])>1e-6*reaction)near_support=fmin(near_support,distance);
  if(force>0&&hypot(hypot(r->force[c*i],r->force[c*i+1]),r->force[c*i+2])>1e-6*force)near_load=fmin(near_load,distance);
 }
 double edge=r->reduced?r->reduced->mesh.maximum_edge:r->mesh.maximum_edge,reach=3*edge;
 if(near_support>reach&&near_load>reach)return LAB_PEAK_OTHER;
 return near_support<=near_load?LAB_PEAK_SUPPORT:LAB_PEAK_LOAD;
}
LabResult lab_structural_stress_region(const LabStructuralResult *r,unsigned component,unsigned statistic,double percentile,const double lo[3],const double hi[3],LabStressRegion *out){
 if(!r||!out||!lo||!hi||component>3||statistic>3||(statistic==3&&component>2)||r->nonlinear||(!r->reduced&&!r->elements)||(r->reduced&&!r->reduced->elements))return lab_result(LAB_INVALID,0,"region stress requires a linear static structural result");
 size_t count=lab_structural_element_count(r);Sample *samples=malloc(count*sizeof *samples);double *station=statistic==3?malloc(count*sizeof *station):NULL;if(!samples||(statistic==3&&!station)){free(samples);free(station);return lab_result(LAB_OOM,0,"region stress samples");}
 LabStressRegion v={0};size_t used=0;double weighted=0;
 for(size_t i=0;i<count;i++){
  double measure;LabVec3 c=centroid(r,i,&measure);double value=element_value(r,i,component);
  if(value>v.raw_peak){v.raw_peak=value;v.raw_peak_position=c;}
  if(!inside(c,lo,hi))continue;
  if(station)station[used]=component==0?c.x:component==1?c.y:c.z;
  samples[used++]=(Sample){value,measure};v.measure+=measure;weighted+=value*measure;
  if(value>v.maximum||used==1){v.maximum=value;v.peak=c;}
 }
 if(!r->reduced&&component==3){const double high=.58541019662496845446,low=.13819660112501051518;for(size_t i=0;i<r->mesh.element_count;i++)for(unsigned ip=0;ip<4;ip++){const double *q=r->elements[i].integration_stress[ip];double vm=sqrt(.5*(pow(q[0]-q[1],2)+pow(q[1]-q[2],2)+pow(q[2]-q[0],2))+3*(q[3]*q[3]+q[4]*q[4]+q[5]*q[5]));if(vm>v.raw_peak){v.raw_peak=vm;v.raw_peak_position=(LabVec3){0};for(unsigned j=0;j<4;j++)v.raw_peak_position=lab_add(v.raw_peak_position,lab_mul(r->mesh.nodes[r->mesh.elements[i].node[j]],j==ip?high:low));}}}
 v.elements=used;
 double extrapolated=NAN;LabResult fit=lab_result(LAB_OK,0,"stress region");
 if(statistic==3&&used){
  /* Slab envelope: bin the centroid coordinate along the stress axis; the envelope is the maximum stress of each bin. */
  double width=.5*(r->reduced?r->reduced->mesh.maximum_edge:r->mesh.maximum_edge);if(!(width>0))width=1e-9;
  double low=INFINITY,high=-INFINITY;for(size_t i=0;i<used;i++){low=fmin(low,station[i]);high=fmax(high,station[i]);}
  size_t bins=(size_t)floor((high-low)/width)+2;if(bins>1000000)bins=1000000;
  double *envelope=calloc(bins,sizeof *envelope),*sum=calloc(bins,sizeof *sum);size_t *members=calloc(bins,sizeof *members);
  if(!envelope||!sum||!members){free(envelope);free(sum);free(members);free(samples);free(station);return lab_result(LAB_OOM,0,"stress extrapolation bins");}
  for(size_t i=0;i<used;i++){size_t b=(size_t)floor((station[i]-low)/width);if(b>=bins)b=bins-1;envelope[b]=fmax(envelope[b],samples[i].value);sum[b]+=station[i];members[b]++;}
  double sx=0,sy=0,sxx=0,sxy=0;unsigned n=0;
  for(size_t b=0;b<bins;b++)if(members[b]){double x=sum[b]/members[b],y=envelope[b];sx+=x;sy+=y;sxx+=x*x;sxy+=x*y;n++;}
  double station_support=NAN;
  {unsigned c=lab_structural_components(r);size_t nodes=lab_structural_node_count(r);const LabVec3 *p=lab_structural_nodes(r);double peak=0,mid=.5*(lo[component]+hi[component]),best=INFINITY;
   for(size_t i=0;i<nodes;i++)peak=fmax(peak,hypot(hypot(r->reaction[c*i],r->reaction[c*i+1]),r->reaction[c*i+2]));
   for(size_t i=0;i<nodes;i++)if(peak>0&&hypot(hypot(r->reaction[c*i],r->reaction[c*i+1]),r->reaction[c*i+2])>1e-6*peak){double x=component==0?p[i].x:component==1?p[i].y:p[i].z;if(fabs(x-mid)<best){best=fabs(x-mid);station_support=x;}}}
  double denominator=n*sxx-sx*sx;
  if(n<4||!(denominator>0)||!isfinite(station_support))fit=lab_result(LAB_REFERENCE_MISSING,0,"support extrapolation needs a support reaction and at least four slabs in the region");
  else{
   double slope=(n*sxy-sx*sy)/denominator,intercept=(sy-slope*sx)/n,misfit=0,scale=0;
   for(size_t b=0;b<bins;b++)if(members[b]){double x=sum[b]/members[b],e=intercept+slope*x-envelope[b];misfit+=e*e;scale+=envelope[b]*envelope[b];}
   extrapolated=fmax(0,intercept+slope*station_support);v.extrapolation_station=station_support;v.fit_residual=scale>0?sqrt(misfit/scale):0;v.fit_slabs=n;
  }
  free(envelope);free(sum);free(members);
 }
 free(station);
 if(fit.code){free(samples);v.elements=used;*out=v;return fit;}
 if(used){
  v.mean=weighted/v.measure;qsort(samples,used,sizeof *samples,by_value);
  double p95=0,p=statistic==2?percentile:95;
  for(unsigned pass=0;pass<2;pass++){double target=(pass?p:95)/100*v.measure,sum=0,found=samples[used-1].value;for(size_t i=0;i<used;i++){sum+=samples[i].weight;if(sum>=target){found=samples[i].value;break;}}if(pass)v.value=found;else p95=found;}
  v.percentile95=p95;if(statistic==0)v.value=v.maximum;else if(statistic==1)v.value=v.mean;else if(statistic==3)v.value=extrapolated;
 }
 v.raw_peak_origin=origin_of(r,v.raw_peak_position);
 free(samples);*out=v;
 return used?lab_result(LAB_OK,0,"raw region stress statistic"):lab_result(LAB_REFERENCE_MISSING,0,"stress region contains no element centroid");
}
LabResult lab_structural_region_displacement(const LabStructuralResult *r,unsigned axis,const double lo[3],const double hi[3],double *value,uint64_t *nodes){
 if(!r||!value||axis>2||r->nonlinear||!r->mass)return lab_result(LAB_INVALID,0,"region displacement requires a static result");
 unsigned c=lab_structural_components(r);size_t n=lab_structural_node_count(r);const LabVec3 *p=lab_structural_nodes(r);double sum=0,mass=0;uint64_t used=0;
 for(size_t i=0;i<n;i++)if(inside(p[i],lo,hi)){double m=r->mass[c*i+axis];sum+=m*r->displacement[c*i+axis];mass+=m;used++;}
 if(nodes)*nodes=used;
 if(!used||!(mass>0))return lab_result(LAB_REFERENCE_MISSING,0,"displacement region contains no massive node");
 *value=sum/mass;return lab_result(LAB_OK,0,"mass-weighted mean displacement over an explicit region");
}
LabResult lab_structural_reaction(const LabStructuralResult *r,unsigned axis,double *value){
 if(!r||!value||axis>2||!r->reaction)return lab_result(LAB_INVALID,0,"reaction requires a static result");
 unsigned c=lab_structural_components(r);size_t n=lab_structural_node_count(r);LabSum sum={0,0};
 for(size_t i=0;i<n;i++)lab_sum_add(&sum,r->reaction[c*i+axis]);
 *value=lab_sum_value(&sum);return lab_result(LAB_OK,0,"sum of nodal reaction");
}
double lab_structural_mean_wall_thickness(const LabStructuralResult *r){
 if(!r||r->reduced||!r->mesh.element_count)return 0;
 double volume=0,surface=0;for(size_t i=0;i<r->mesh.element_count;i++)volume+=r->mesh.elements[i].volume;
 for(size_t i=0;i<r->mesh.facet_count;i++){const LabFemFacet *f=r->mesh.facets+i;LabVec3 a=r->mesh.nodes[f->node[0]],b=r->mesh.nodes[f->node[1]],c=r->mesh.nodes[f->node[2]],cr=lab_cross(lab_sub(b,a),lab_sub(c,a));surface+=.5*sqrt(lab_dot(cr,cr));}
 return surface>0?2*volume/surface:0;
}
