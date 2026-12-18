#include "lab/structural.h"
#include "internal.h"
#include <stdlib.h>
#include <math.h>
#include <float.h>
#include <string.h>
/* Edge splits of one refinement sphere (3 Dec 2026: 4096 since Phase 10). Each split scans the elements once, so the cost is
   splits x elements: 65,536 splits of a 50,000-tetrahedron base mesh take a few seconds. The old bound stopped a 0.3 m sphere
   of 0.05 m elements around the NAFEMS LE1 point D. */
#define LAB_FEM_LOCAL_SPLITS 65536
#define LAB_FEM_LOCAL_SPLITS_TEXT "65536"
/* Split a selected edge in EVERY incident tetra and boundary face. This is a
   conforming bisection, with inherited CAD provenance and no hanging nodes. */
static bool contains(const uint32_t *v,unsigned n,uint32_t x){for(unsigned i=0;i<n;i++)if(v[i]==x)return true;return false;}
static void replace(uint32_t *v,unsigned n,uint32_t from,uint32_t to){for(unsigned i=0;i<n;i++)if(v[i]==from)v[i]=to;}
LabResult lab_fem_local_refine(LabFemMesh *m,LabVec3 center,double radius,double size){
 if(!m||m->order==2||radius<=0||size<=0||!isfinite(radius)||!isfinite(size))return lab_result(LAB_INVALID,0,"invalid local refinement sphere");
 unsigned splits=0;
 for(;;){uint32_t a=0,b=0;double longest=size;
  for(size_t i=0;i<m->element_count;i++){const LabFemTet *t=m->elements+i;LabVec3 centroid={0};for(unsigned j=0;j<4;j++)centroid=lab_add(centroid,lab_mul(m->nodes[t->node[j]],.25));LabVec3 distance=lab_sub(centroid,center);if(lab_dot(distance,distance)>radius*radius)continue;
   for(unsigned j=0;j<4;j++)for(unsigned k=j+1;k<4;k++){LabVec3 d=lab_sub(m->nodes[t->node[j]],m->nodes[t->node[k]]);double length=sqrt(lab_dot(d,d));if(length>longest*(1+1e-12)){longest=length;a=t->node[j];b=t->node[k];}}
  }
  if(longest==size)break;
  if(splits++==LAB_FEM_LOCAL_SPLITS||m->node_count>=LAB_FEM_SANITY_NODES)return lab_result(LAB_FEM_MESH_FAILED,0,"local refinement budget exceeded (" LAB_FEM_LOCAL_SPLITS_TEXT " edge splits)");
  size_t added=0,faces=0;for(size_t i=0;i<m->element_count;i++)if(contains(m->elements[i].node,4,a)&&contains(m->elements[i].node,4,b))added++;
  for(size_t i=0;i<m->facet_count;i++)if(contains(m->facets[i].node,3,a)&&contains(m->facets[i].node,3,b))faces++;
  if(added>LAB_FEM_SANITY_TETS-m->element_count)return lab_result(LAB_FEM_MESH_FAILED,0,"local refinement element budget exceeded");
  LabVec3 *nodes=realloc(m->nodes,(m->node_count+1)*sizeof *nodes);if(!nodes)return lab_result(LAB_OOM,0,"local refinement node");m->nodes=nodes;
  LabFemTet *tets=realloc(m->elements,(m->element_count+added)*sizeof *tets);if(!tets)return lab_result(LAB_OOM,0,"local refinement elements");m->elements=tets;
  LabFemFacet *facets=realloc(m->facets,(m->facet_count+faces)*sizeof *facets);if(!facets)return lab_result(LAB_OOM,0,"local refinement boundaries");m->facets=facets;
  uint32_t mid=(uint32_t)m->node_count++;m->nodes[mid]=lab_mul(lab_add(m->nodes[a],m->nodes[b]),.5);size_t old_count=m->element_count,old_faces=m->facet_count;
  for(size_t i=0;i<old_count;i++)if(contains(m->elements[i].node,4,a)&&contains(m->elements[i].node,4,b)){
   uint32_t child=(uint32_t)m->element_count++;m->elements[child]=m->elements[i];replace(m->elements[i].node,4,b,mid);replace(m->elements[child].node,4,a,mid);
   for(size_t f=0;f<old_faces;f++)if(m->facets[f].element==i){bool has_a=contains(m->facets[f].node,3,a),has_b=contains(m->facets[f].node,3,b);if(has_a&&has_b){LabFemFacet second=m->facets[f];replace(m->facets[f].node,3,b,mid);replace(second.node,3,a,mid);second.element=child;m->facets[m->facet_count++]=second;}else if(has_b)m->facets[f].element=child;}
  }
 }
 m->minimum_volume=m->minimum_quality=m->minimum_edge=INFINITY;m->maximum_quality=m->maximum_edge=0;
 for(size_t i=0;i<m->element_count;i++){LabFemTet *t=m->elements+i;LabVec3 a=m->nodes[t->node[0]],b=m->nodes[t->node[1]],c=m->nodes[t->node[2]],d=m->nodes[t->node[3]];t->volume=lab_dot(lab_sub(b,a),lab_cross(lab_sub(c,a),lab_sub(d,a)))/6;double sum=0;for(unsigned j=0;j<4;j++)for(unsigned k=j+1;k<4;k++){LabVec3 v=lab_sub(m->nodes[t->node[j]],m->nodes[t->node[k]]);double length=sqrt(lab_dot(v,v));sum+=length*length;m->minimum_edge=fmin(m->minimum_edge,length);m->maximum_edge=fmax(m->maximum_edge,length);}t->quality=12*pow(3*t->volume,2.0/3)/sum;if(!isfinite(t->quality)||t->volume<=DBL_MIN||t->quality<1e-8)return lab_result(LAB_FEM_BAD_ELEMENT,t->region,"bad locally refined tetra");m->minimum_volume=fmin(m->minimum_volume,t->volume);m->minimum_quality=fmin(m->minimum_quality,t->quality);m->maximum_quality=fmax(m->maximum_quality,t->quality);}
 return lab_result(LAB_OK,0,"conforming local edge refinement complete");
}
