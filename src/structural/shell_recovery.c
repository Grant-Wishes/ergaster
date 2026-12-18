#include "lab/structural_metrics.h"
#include "internal.h"
#include <math.h>
#include <stdlib.h>
#include <string.h>
/* Recovery is a separate, derived presentation/error-indicator layer. RAW element-centroid
   shell stress (LabReducedElementResult) stays the only physical record; nothing here is
   written back into a result or used by a certification metric. Recovery averages the raw
   centroid values of the elements that share a node AND the same wall, area weighted.
   Elements of one wall share one local frame, so components are comparable; a junction node
   is recovered once per wall and never mixes frames of different walls. */
typedef struct {uint32_t node,wall;uint32_t element;unsigned corner;} Key;
static int by_key(const void *a,const void *b){const Key *x=a,*y=b;if(x->node!=y->node)return x->node<y->node?-1:1;if(x->wall!=y->wall)return x->wall<y->wall?-1:1;return x->element<y->element?-1:x->element>y->element;}
LabResult lab_shell_recover_corners(const LabStructuralResult *r,LabShellCornerStress (*corners)[4]){
 if(!r||!corners||!r->reduced||r->reduced->mesh.representation!=2||!r->reduced->elements)return lab_result(LAB_INVALID,0,"stress recovery requires a shell result");
 if(r->nonlinear)return lab_result(LAB_UNSUPPORTED_NONLINEAR_COMBINATION,r->study,"nonlinear shell recovery requires current-frame tensor transport");
 const LabReducedMesh *m=&r->reduced->mesh;size_t n=m->element_count;
 Key *keys=malloc(4*n*sizeof *keys);if(!keys)return lab_result(LAB_OOM,0,"shell recovery topology");
 for(size_t i=0;i<n;i++)for(unsigned a=0;a<4;a++)keys[4*i+a]=(Key){m->elements[i].node[a],m->elements[i].wall,(uint32_t)i,a};
 qsort(keys,4*n,sizeof *keys,by_key);
 for(size_t first=0;first<4*n;){
  size_t last=first+1;while(last<4*n&&keys[last].node==keys[first].node&&keys[last].wall==keys[first].wall)last++;
  double sum[9]={0},weight=0;
  for(size_t k=first;k<last;k++){
   const LabReducedElement *e=m->elements+keys[k].element;const LabReducedElementResult *q=r->reduced->elements+keys[k].element;double w=e->measure;weight+=w;
   for(unsigned c=0;c<3;c++){sum[c]+=w*q->top[c];sum[3+c]+=w*q->mid[c];sum[6+c]+=w*q->bottom[c];}
  }
  for(size_t k=first;k<last;k++){
   LabShellCornerStress *v=&corners[keys[k].element][keys[k].corner];
   for(unsigned c=0;c<3;c++){v->top[c]=sum[c]/weight;v->mid[c]=sum[3+c]/weight;v->bottom[c]=sum[6+c]/weight;}
  }
  first=last;
 }
 free(keys);return lab_result(LAB_OK,0,"recovered shell stress: per-wall area-weighted nodal average of raw centroid values");
}
LabResult lab_shell_recovery_error(const LabStructuralResult *r,double *indicator){
 if(!indicator)return lab_result(LAB_INVALID,0,"missing recovery indicator output");
 if(!r||!r->reduced||r->reduced->mesh.representation!=2)return lab_result(LAB_INVALID,0,"stress recovery requires a shell result");
 size_t n=r->reduced->mesh.element_count;LabShellCornerStress (*corners)[4]=calloc(n,sizeof *corners);if(!corners)return lab_result(LAB_OOM,0,"shell recovery corners");
 LabResult status=lab_shell_recover_corners(r,corners);if(status.code){free(corners);return status;}
 double difference=0,scale=0;
 for(size_t i=0;i<n;i++){
  const LabReducedElementResult *q=r->reduced->elements+i;double w=r->reduced->mesh.elements[i].measure;
  for(unsigned c=0;c<3;c++){
   double top=0,bottom=0;for(unsigned a=0;a<4;a++){top+=corners[i][a].top[c]/4;bottom+=corners[i][a].bottom[c]/4;}
   difference+=w*((top-q->top[c])*(top-q->top[c])+(bottom-q->bottom[c])*(bottom-q->bottom[c]));
   scale+=w*(top*top+bottom*bottom);
  }
 }
 free(corners);*indicator=scale>0?sqrt(difference/scale):0;return lab_result(LAB_OK,0,"recovery-based error indicator");
}
