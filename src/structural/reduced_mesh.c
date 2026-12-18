#include "reduced_internal.h"
#include "internal.h"
#include <math.h>
#include <stdlib.h>
#include <string.h>

uint64_t lab_structural_mesh_hash(const LabStructuralResult *r){return r->reduced?r->reduced->mesh.hash:r->mesh.hash;}
size_t lab_structural_node_count(const LabStructuralResult *r){return r->reduced?r->reduced->mesh.node_count:r->mesh.node_count;}
size_t lab_structural_element_count(const LabStructuralResult *r){return r->reduced?r->reduced->mesh.element_count:r->mesh.element_count;}
unsigned lab_structural_components(const LabStructuralResult *r){return r->reduced?6:3;}
const LabVec3 *lab_structural_nodes(const LabStructuralResult *r){return r->reduced?r->reduced->mesh.nodes:r->mesh.nodes;}
void lab_reduced_mesh_free(LabReducedMesh *m){if(m){free(m->nodes);free(m->elements);memset(m,0,sizeof *m);}}
const LabStructuralIdealization *lab_region_idealization(const LabProject *p,LabId region){
 for(size_t i=0;i<lab_structural_idealization_count(p);i++){const LabStructuralIdealization *v=lab_structural_idealization_at(p,i);if(v->region==region)return v;}return NULL;
}
LabResult lab_idealization_length(const LabProject *p,const LabStructuralIdealization *d,double *length){
 *length=d->length;if(d->length_parameter){LabQuantity q;LabResult r=lab_parameter_value(p,d->length_parameter,&q);if(r.code)return r;if(!lab_dimension_equal(q.dimension,lab_dimension(LAB_LENGTH)))return lab_result(LAB_INVALID,d->id,"idealization length parameter requires length units");*length=q.value;}
 return lab_result(isfinite(*length)&&*length>0&&*length<=1e4?LAB_OK:LAB_INVALID,d->id,"idealization length must be finite and positive");
}
bool lab_reduced_clear_web(unsigned family,unsigned wall){return family==2&&wall==1;}
double lab_reduced_clear_web_z(const double dimensions[4],double z){return z*(dimensions[1]-2*dimensions[3])/(dimensions[1]-dimensions[3]);}
typedef LabReducedWall Wall;
typedef struct {unsigned a,b,wall;double t,oa,ob;} Edge;
/* At most five straight walls. Junctions are shared explicitly; no spatial
   all-to-all weld, and no render-mesh connectivity enters the analysis. */
unsigned lab_reduced_walls(unsigned family,const double d[4],LabReducedWall w[5]){
 double y=d[0]/2,z=(d[1]-d[3])/2,x=(d[0]-d[2])/2;
 if(family==0){w[0]=(Wall){-y,0,y,0,d[1],0};return 1;}
 if(family==1){w[0]=(Wall){x,-z,-x,-z,d[3],0};w[1]=(Wall){x,z,x,-z,d[2],1};w[2]=(Wall){-x,z,x,z,d[3],2};w[3]=(Wall){-x,-z,-x,z,d[2],3};return 4;}
 if(family==2){w[0]=(Wall){-y,-z,0,-z,d[3],0};w[1]=(Wall){0,-z,y,-z,d[3],0};w[2]=(Wall){0,-z,0,z,d[2],1};w[3]=(Wall){-y,z,0,z,d[3],2};w[4]=(Wall){0,z,y,z,d[3],2};return 5;}
 w[0]=(Wall){-x,-z,y,-z,d[3],0};w[1]=(Wall){-x,z,-x,-z,d[2],1};w[2]=(Wall){y,z,-x,z,d[3],2};return 3;
}
static LabVec3 point(const LabStructuralIdealization *d,const LabVec3 f[3],double x,double y,double z){return lab_add((LabVec3){d->ox,d->oy,d->oz},lab_add(lab_mul(f[0],x),lab_add(lab_mul(f[1],y),lab_mul(f[2],z))));}
static LabResult region_mesh(const LabProject *p,const LabStructuralRegion *region,const LabStructuralStudy *s,double h,LabReducedMesh *m){
 const LabStructuralIdealization *d=lab_region_idealization(p,region->id);if(!d)return lab_result(LAB_REFERENCE_MISSING,region->id,"explicit structural idealization required for every region");
 LabSectionProperties props;double dimensions[4],length;LabResult r=lab_structural_section_evaluate(p,d->section,&props,dimensions);if(r.code)return r;
 r=lab_idealization_length(p,d,&length);if(r.code)return r;
 LabVec3 f[3];r=lab_element_frame((LabVec3){d->ax,d->ay,d->az},(LabVec3){d->yx,d->yy,d->yz},f);if(r.code)return r;
 double nx=ceil(length/h);if(nx<1)nx=1;if(nx>10000)return lab_result(LAB_LIMIT,d->id,"idealization span subdivision limit");unsigned steps=(unsigned)nx;
 unsigned family=lab_structural_section(p,d->section)->family;Wall w[5];unsigned nw=lab_reduced_walls(family,dimensions,w),ne=0,np=0;
 double *yz=NULL;Edge *edges=NULL;
 if(s->idealization==2){
  for(unsigned i=0;i<nw;i++){double n=ceil(hypot(w[i].by-w[i].ay,w[i].bz-w[i].az)/h);if(n<1)n=1;if(n>4096)return lab_result(LAB_LIMIT,d->id,"shell wall subdivision limit");ne+=(unsigned)n;}
  yz=calloc(2*(ne+nw),sizeof(double));edges=calloc(ne,sizeof *edges);if(!yz||!edges){free(yz);free(edges);return lab_result(LAB_OOM,d->id,"shell section topology");}
  ne=0;
  for(unsigned i=0;i<nw;i++){
   unsigned n=(unsigned)fmax(1,ceil(hypot(w[i].by-w[i].ay,w[i].bz-w[i].az)/h)),previous=0;double previous_offset=0;
   for(unsigned j=0;j<=n;j++){
    double y=w[i].ay+(w[i].by-w[i].ay)*j/n,z=w[i].az+(w[i].bz-w[i].az)*j/n,offset=0;
    /* H is the outer height; flange midsurfaces are +/- (H-tf)/2.
       The physical web is +/- (H-2tf)/2. Interior DOFs lie on the
       physical web; shared endpoints retain the flange reference line. */
    if(lab_reduced_clear_web(family,w[i].wall)){double physical=lab_reduced_clear_web_z(dimensions,z);if(j==0||j==n)offset=physical-z;else z=physical;}
    unsigned id=np;
    /* Only endpoints can be shared between walls; interior nodes are direct. */
    if(j==0||j==n)for(unsigned k=0;k<np;k++)if(hypot(y-yz[2*k],z-yz[2*k+1])<1e-12*fmax(dimensions[0],dimensions[1])){id=k;break;}
    if(id==np){yz[2*np]=y;yz[2*np+1]=z;np++;}
    if(j)edges[ne++]=(Edge){previous,id,w[i].wall,w[i].t,previous_offset,offset};
    previous=id;previous_offset=offset;
   }
  }
 }else np=1;
 size_t base=m->node_count,first=m->element_count,nn=(size_t)(steps+1)*np,nt=(size_t)steps*(s->idealization==2?ne:1);
 if(base+nn>100000||first+nt>200000){r=lab_result(LAB_LIMIT,d->id,"reduced mesh budget exceeded");goto done;}
 LabVec3 *nodes=realloc(m->nodes,(base+nn)*sizeof *nodes);if(nodes)m->nodes=nodes;
 LabReducedElement *elements=realloc(m->elements,(first+nt)*sizeof *elements);if(elements)m->elements=elements;
 if(!nodes||!elements){r=lab_result(LAB_OOM,d->id,"reduced mesh buffers");goto done;}
 for(unsigned k=0;k<=steps;k++)for(unsigned j=0;j<np;j++)m->nodes[base+(size_t)k*np+j]=point(d,f,length*k/steps,s->idealization==1?props.cy:yz[2*j],s->idealization==1?props.cz:yz[2*j+1]);
 for(unsigned k=0;k<steps;k++)for(unsigned j=0;j<(s->idealization==2?ne:1);j++){
  LabReducedElement e={.region=region->id,.count=s->idealization==1?2:4,.measure=length/steps,.quality=1};memcpy(e.frame,f,sizeof f);
  if(s->idealization==1){e.node[0]=(uint32_t)(base+k);e.node[1]=e.node[0]+1;}
  else {Edge edge=edges[j];e.node[0]=(uint32_t)(base+(size_t)k*np+edge.a);e.node[1]=e.node[0]+np;e.node[3]=(uint32_t)(base+(size_t)k*np+edge.b);e.node[2]=e.node[3]+np;e.thickness=edge.t;e.wall=edge.wall;e.offset[0]=e.offset[1]=lab_mul(f[2],edge.oa);e.offset[2]=e.offset[3]=lab_mul(f[2],edge.ob);
   LabVec3 dy=lab_sub(lab_reduced_point(m,&e,3),lab_reduced_point(m,&e,0));double width=sqrt(lab_dot(dy,dy));e.frame[1]=lab_mul(dy,1/width);e.frame[2]=lab_cross(e.frame[0],e.frame[1]);e.quality=fmin(width,e.measure)/fmax(width,e.measure);m->maximum_edge=fmax(m->maximum_edge,width);e.measure*=width;
  }
  m->minimum_quality=fmin(m->minimum_quality,e.quality);m->elements[m->element_count++]=e;
 }
 m->node_count+=nn;m->maximum_edge=fmax(m->maximum_edge,length/steps);r=lab_result(LAB_OK,d->id,"explicit prismatic structural mesh");
 done:free(yz);free(edges);return r;
}
static void hash_bytes(uint64_t *h,const void *p,size_t n){const unsigned char *b=p;for(size_t i=0;i<n;i++){*h^=b[i];*h*=UINT64_C(1099511628211);}}
LabResult lab_reduced_mesh(const LabProject *p,LabCadCache *cad,LabId study,LabReducedMesh *out){
 if(!p||!cad||!out)return lab_result(LAB_INVALID,study,"invalid idealization mesh request");
 memset(out,0,sizeof *out);out->minimum_quality=1;
 const LabStructuralStudy *s=lab_structural_study(p,study);if(!s||!s->idealization||s->idealization>2)return lab_result(LAB_INVALID,study,"beam or shell study required");
 LabResult r=lab_cad_update(cad,p);if(r.code)return r;double h=ldexp(s->size,-(int)s->refinement);if(h<s->minimum_size)return lab_result(LAB_INVALID,study,"refinement below minimum mesh size");out->representation=s->idealization;
 for(size_t i=0;i<lab_structural_region_count(p);i++){
  const LabStructuralRegion *region=lab_structural_region_at(p,i);if(region->study!=study)continue;
  bool found=false;for(size_t j=0;j<lab_cad_cache_count(cad);j++){const LabEvaluatedFeature *feature=lab_cad_cache_at(cad,j);if(feature->part==region->part&&feature->terminal){if(feature->status.code){r=feature->status;goto fail;}found=true;}}
  if(!found){r=lab_result(LAB_REFERENCE_MISSING,region->id,"idealization requires an evaluated CAD Part");goto fail;}
  r=region_mesh(p,region,s,h,out);if(r.code)goto fail;
 }
 if(!out->element_count){r=lab_result(LAB_INVALID,study,"empty structural idealization");goto fail;}
 out->hash=UINT64_C(14695981039346656037);
 for(size_t i=0;i<lab_structural_region_count(p);i++){const LabStructuralRegion *region=lab_structural_region_at(p,i);if(region->study!=study)continue;const LabStructuralIdealization *d=lab_region_idealization(p,region->id);LabSectionProperties properties;double dimensions[4];r=lab_structural_section_evaluate(p,d->section,&properties,dimensions);if(r.code)goto fail;hash_bytes(&out->hash,dimensions,sizeof dimensions);unsigned family=lab_structural_section(p,d->section)->family;hash_bytes(&out->hash,&family,sizeof family);}
hash_bytes(&out->hash,&out->representation,sizeof out->representation);hash_bytes(&out->hash,out->nodes,out->node_count*sizeof *out->nodes);
 for(size_t i=0;i<out->element_count;i++){const LabReducedElement *e=out->elements+i;hash_bytes(&out->hash,e->node,e->count*sizeof(uint32_t));hash_bytes(&out->hash,&e->region,sizeof e->region);hash_bytes(&out->hash,&e->thickness,sizeof(double));hash_bytes(&out->hash,e->offset,sizeof e->offset);}
 return lab_result(LAB_OK,study,"dedicated beam/shell mesh");
 fail:lab_reduced_mesh_free(out);return r;
}
