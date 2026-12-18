#include "cfd_internal.h"
#include "text.h"
#include <stdlib.h>
#include <math.h>
#include <string.h>
/* Manifest hash is content-based, never a cache-local generation counter.
   Conservative invalidation includes unrelated edits; avoids stale fork reuse. */
uint64_t lab_cfd_definition_hash(const LabProject *p){return lab_definition_hash(p);}

LabResult lab_cfd_classify(LabCfd *c){
 LabCadCache *cad=lab_cad_cache_create();if(!cad)return lab_result(LAB_OOM,c->s.id,"CFD CAD cache");
 LabResult r=lab_cad_update(cad,&c->definition);if(r.code)goto done;
 bool found=!c->s.obstacle;
 for(size_t k=0;k<lab_cad_cache_count(cad);k++){
  const LabEvaluatedFeature *f=lab_cad_cache_at(cad,k);if(f->part!=c->s.obstacle||!f->terminal)continue;if(f->status.code){r=f->status;goto done;}
  for(size_t bi=0;bi<f->body_count;bi++){
   const LabBody *b=f->bodies+bi;LabMatrix m=lab_matrix_product(lab_entity_matrix(&c->definition,c->s.obstacle),b->placement),inv;
   if(b->type!=LAB_FEATURE_EXTRUDE||b->profile->plane!=LAB_XY||fabs(m.v[2])+fabs(m.v[6])+fabs(m.v[8])+fabs(m.v[9])>1e-12||!lab_matrix_inverse(m,&inv)){r=lab_result(LAB_MESH_UNSUPPORTED,c->s.obstacle,"CFD classifier supports Z-aligned XY extrusions only; no render-mesh substitution");goto done;}
   found=true;
   for(unsigned j=0;j<c->s.ny;j++)for(unsigned i=0;i<c->s.nx;i++){
    LabVec3 p=lab_matrix_point(inv,lab_vec(c->s.x+(i+.5)*c->grid.dx,c->s.y+(j+.5)*c->grid.dy,c->s.z));double low=b->profile->offset+fmin(b->start,b->start+b->extent),high=b->profile->offset+fmax(b->start,b->start+b->extent);
    if(p.z>=low&&p.z<=high&&lab_profile_contains(b->profile,(LabVec2){p.x,p.y}))c->grid.solid[j*c->s.nx+i]=1;
   }
  }
 }
 if(!found)r=lab_result(LAB_MESH_UNSUPPORTED,c->s.obstacle,"CFD obstacle requires evaluated extrusion geometry");
 c->grid.hash=c->definition_hash;for(size_t i=0;i<c->cells;i++){c->grid.hash^=c->grid.solid[i];c->grid.hash*=UINT64_C(1099511628211);}
 done:lab_cad_cache_destroy(cad);return r;
}
