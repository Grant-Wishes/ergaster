#include "lab/evaluate.h"
#include "lab/format.h"
#include "internal.h"
#include <math.h>
#include <stdio.h>
#include <string.h>

/* Phase 24B-D2. Measuring on the evaluated geometry; see evaluate.h. Cause of "19.999987 mm" on a 20 mm edge, found by reproducing the click: the Measure tool took the point where the ray
   of the pointer meets the surface, and the pointer reached it through float32 (lab_camera_project computes in float, clicks are (float) pixels): one float ulp of a pixel near 600 is 6e-5 px,
   about 25 nm of model at the default zoom, and a real click is a whole pixel (0.4 mm). The kernel evaluates its vertices in double; snapping to them removes the pointer from the number. */
static double distance_between(LabVec3 a,LabVec3 b){LabVec3 d=lab_sub(a,b);return sqrt(lab_dot(d,d));}
typedef struct {LabSnap best;double radius;} Search;
static void consider(Search *s,LabSnapKind kind,LabVec3 world,LabVec3 candidate,LabId part,LabId feature){
 double d=distance_between(world,candidate);
 if(d<=s->radius&&(s->best.kind==LAB_SNAP_NONE||d<s->best.distance))s->best=(LabSnap){kind,candidate,part,feature,d};
}
LabResult lab_cad_snap(const LabProject *p,const LabCadCache *c,LabVec3 world,double radius,LabSnap *out){
 if(!p||!c||!out)return lab_result(LAB_INVALID,0,"invalid snap arguments");
 *out=(LabSnap){.kind=LAB_SNAP_NONE,.point=world};
 if(!(radius>=0)||!isfinite(radius)||!isfinite(world.x)||!isfinite(world.y)||!isfinite(world.z))return lab_result(LAB_INVALID,0,"invalid snap radius or point");
 Search s={.best=*out,.radius=radius};
 for(size_t i=0;i<lab_cad_cache_count(c);i++){
  const LabEvaluatedFeature *f=lab_cad_cache_at(c,i);if(!f->terminal||!f->body_count||f->status.code)continue;
  const LabComponent *display=lab_component(p,f->part,LAB_DISPLAY);if(!display||!display->value.display.visible)continue;
  LabMatrix matrix=lab_entity_matrix(p,f->part);
  for(size_t j=0;j<f->body_count;j++){
   const LabBody *b=&f->bodies[j];if(!b->profile)continue;
   for(size_t l=0;l<b->profile->count;l++)for(size_t k=0;k<b->profile->loops[l].count;k++){
    const LabCurve *curve=&b->profile->loops[l].curves[k];
    bool circle=curve->arc&&fabs(curve->sweep)>=2*LAB_PI-LAB_ANGULAR_TOL;   /* a full circle has no vertex, only a seam */
    for(unsigned end=0;end<2;end++){
     double t=end;   /* start and end of the sweep */
     if(!circle){consider(&s,LAB_SNAP_VERTEX,world,lab_matrix_point(matrix,lab_body_point(b,curve->a,t)),f->part,f->id);consider(&s,LAB_SNAP_VERTEX,world,lab_matrix_point(matrix,lab_body_point(b,curve->b,t)),f->part,f->id);}
     if(curve->arc)consider(&s,LAB_SNAP_CENTER,world,lab_matrix_point(matrix,lab_body_point(b,curve->center,t)),f->part,f->id);
    }
   }
  }
 }
 *out=s.best;return lab_result(LAB_OK,0,s.best.kind==LAB_SNAP_NONE?"no kernel vertex within the radius":"snapped to the evaluated geometry");
}
/* A length the definition states: the evaluated value of a length parameter equal to the measured one within a few kernel tolerances. */
static const LabParameter *stated(const LabProject *p,double value,double *exact){
 const LabParameter *best=NULL;double gap=4*LAB_LINEAR_TOL;
 for(size_t i=0;i<lab_parameter_count(p);i++){
  const LabParameter *parameter=lab_parameter_at(p,i);LabQuantity q;
  if(lab_parameter_value(p,parameter->id,&q).code||!lab_dimension_equal(q.dimension,lab_dimension(LAB_LENGTH)))continue;
  double d=fabs(q.value-value);if(d<=gap){best=parameter;gap=d;*exact=q.value;if(d==0)break;}
 }
 return best;
}
LabResult lab_cad_measure_distance(const LabProject *p,const LabCadCache *c,LabVec3 a,LabVec3 b,double radius,LabMeasuredDistance *out){
 if(!out)return lab_result(LAB_INVALID,0,"missing output");
 *out=(LabMeasuredDistance){0};
 LabResult r=lab_cad_snap(p,c,a,radius,&out->end[0]);if(r.code)return r;
 r=lab_cad_snap(p,c,b,radius,&out->end[1]);if(r.code)return r;
 out->snapped[0]=out->end[0].kind!=LAB_SNAP_NONE;out->snapped[1]=out->end[1].kind!=LAB_SNAP_NONE;
 out->raw=distance_between(a,b);out->value=distance_between(out->end[0].point,out->end[1].point);
 out->uncertainty=(out->snapped[0]?0:radius)+(out->snapped[1]?0:radius);
 if(out->snapped[0]&&out->snapped[1]){
  out->value=lab_round_to_tolerance(out->value,LAB_LINEAR_TOL);
  double exact=0;const LabParameter *parameter=stated(p,out->value,&exact);
  if(parameter){
   out->value=exact;out->authoritative=true;out->parameter=parameter->id;
   const LabEntity *part=parameter->part?lab_entity(p,parameter->part):NULL;
   if(part)snprintf(out->source,sizeof out->source,"parameter %s (Part %s)",parameter->name,part->name);else snprintf(out->source,sizeof out->source,"parameter %s (project)",parameter->name);
  }else snprintf(out->source,sizeof out->source,"kernel vertices");
 }else if(out->snapped[0]||out->snapped[1])snprintf(out->source,sizeof out->source,"one end snapped to a kernel vertex, the other as picked");
 else snprintf(out->source,sizeof out->source,"picked points");
 return lab_result(LAB_OK,0,"distance measured");
}
