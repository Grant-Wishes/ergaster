#include "mesh_internal.h"
#include "internal.h"
#include "lab/submodel.h"
#include <math.h>
#include <stdlib.h>
#include <string.h>
#include <float.h>
#define FEM_MAX_NODES LAB_FEM_SANITY_NODES
#define FEM_MAX_TETS LAB_FEM_SANITY_TETS
typedef struct {uint32_t key[3],node[3],element;} Face;
static void sort3(uint32_t a[3]){for(unsigned i=0;i<3;i++)for(unsigned j=i+1;j<3;j++)if(a[i]>a[j]){uint32_t t=a[i];a[i]=a[j];a[j]=t;}}
static int face_compare(const void *a,const void *b){const Face *x=a,*y=b;for(unsigned i=0;i<3;i++)if(x->key[i]!=y->key[i])return x->key[i]<y->key[i]?-1:1;return 0;}
static double signed_volume(LabVec3 a,LabVec3 b,LabVec3 c,LabVec3 d){return lab_dot(lab_sub(b,a),lab_cross(lab_sub(c,a),lab_sub(d,a)))/6;}
void lab_fem_mesh_free(LabFemMesh *m){if(m){free(m->nodes);free(m->elements);free(m->facets);memset(m,0,sizeof *m);}}
static LabVec3 position(const LabBody *b,LabVec2 p,double t){return b->type==LAB_FEATURE_EXTRUDE?lab_plane_point(b->profile->plane,b->profile->offset,p.x,p.y,b->start+b->extent*t):lab_plane_point(b->profile->plane,0,p.x*cos(b->extent*t),p.y,-p.x*sin(b->extent*t));}
/* Native axis-aligned extrusion supports must retain their physical axial
   boundary as h changes. Insert selected support planes, snapping only within
   the declared selection tolerance. This is geometry, not a stress exclusion. */
static LabResult support_stations(const LabProject *project,const LabBody *body,LabMatrix world,LabId region,double station[4097],unsigned *steps){
 if(body->type!=LAB_FEATURE_EXTRUDE)return lab_result(LAB_OK,region,"ordinary swept stations");
 LabVec3 a=lab_matrix_point(world,position(body,(LabVec2){0},0)),b=lab_matrix_point(world,position(body,(LabVec2){0},1)),delta=lab_sub(b,a);double d[3]={delta.x,delta.y,delta.z},base[3]={a.x,a.y,a.z},length=sqrt(lab_dot(delta,delta));unsigned axis=0;
 if(!(length>0)||!isfinite(length))return lab_result(LAB_FEM_BAD_ELEMENT,region,"FEM_BAD_ELEMENT: invalid extrusion axis");
 while(axis<3&&fabs(d[axis])<length*(1-1e-12))axis++;
 if(axis==3)return lab_result(LAB_OK,region,"oblique extrusion: no axis-aligned support station insertion");
 for(size_t i=0;i<lab_structural_bc_count(project);i++){
  const LabStructuralBC *bc=lab_structural_bc_at(project,i);if(bc->region!=region||!(bc->selector==4||bc->selector==3||(bc->selector==1&&bc->axis==axis)))continue;
  /* 3 Dec 2026: a point support (selector 3) also gets a station at its axial position, so a graded sweep keeps a node there */
  double center[3]={bc->px,bc->py,bc->pz},half[3]={bc->selector==4?bc->hx:0,bc->selector==4?bc->hy:0,bc->selector==4?bc->hz:0};unsigned count=bc->selector==4?2:1;
  for(unsigned side=0;side<count;side++){
   double x=bc->selector==4?center[axis]+(side?1:-1)*half[axis]:bc->selector==3?center[axis]:bc->coordinate,t=(x-base[axis])/d[axis],tol=fmax(bc->tolerance/length,1e-12);
   if(t<=tol||t>=1-tol)continue;
   unsigned at=0;while(at<=*steps&&station[at]<t)at++;
   bool snap=false;for(unsigned which=0;which<2;which++){if((!which&&!at)||(which&&at>*steps))continue;unsigned k=which?at:at-1;double xk=base[axis]+d[axis]*station[k];if(fabs(station[k]-t)<=tol&&(bc->selector==1||fabs(xk-center[axis])<=half[axis]+1e-9))snap=true;}
   if(snap)continue;
   if(*steps>=4096)return lab_result(LAB_FEM_MESH_FAILED,region,"FEM_MESH_FAILED: support station budget exceeded");
   memmove(station+at+1,station+at,(*steps+1-at)*sizeof(double));station[at]=t;(*steps)++;
  }
 }
 return lab_result(LAB_OK,region,"support-conforming swept stations");
}
/* Phase 23F: positions (along the extrusion, native length) of the planes where the response has a discontinuity: the faces of the box supports and loads of the
   region and their plane selectors. A box support has the sleeve on its inside (ThinSource.sleeve); a load and a plane are symmetric. */
static LabResult thin_sources(const LabProject *project,const LabBody *body,LabMatrix world,LabId region,double length,ThinSource *out,size_t *count){
 *count=0;
 if(body->type!=LAB_FEATURE_EXTRUDE)return lab_result(LAB_OK,region,"thin-wall sources");
 LabVec3 a=lab_matrix_point(world,position(body,(LabVec2){0},0)),b=lab_matrix_point(world,position(body,(LabVec2){0},1)),delta=lab_sub(b,a);
 double d[3]={delta.x,delta.y,delta.z},base[3]={a.x,a.y,a.z},extent=sqrt(lab_dot(delta,delta));unsigned axis=0;
 if(!(extent>0)||!isfinite(extent))return lab_result(LAB_FEM_BAD_ELEMENT,region,"FEM_BAD_ELEMENT: invalid extrusion axis");
 while(axis<3&&fabs(d[axis])<extent*(1-1e-12))axis++;
 if(axis==3)return lab_result(LAB_OK,region,"thin-wall sources");
 for(unsigned kind=0;kind<2;kind++){
  size_t total=kind?lab_structural_load_count(project):lab_structural_bc_count(project);
  for(size_t i=0;i<total;i++){
   unsigned selector,sel_axis;LabId sel_region;double coordinate,tolerance,px,py,pz,hx,hy,hz;
   if(kind){const LabStructuralLoad *v=lab_structural_load_at(project,i);selector=v->selector;sel_axis=v->axis;sel_region=v->region;coordinate=v->coordinate;tolerance=v->tolerance;px=v->px;py=v->py;pz=v->pz;hx=v->hx;hy=v->hy;hz=v->hz;}
   else{const LabStructuralBC *v=lab_structural_bc_at(project,i);selector=v->selector;sel_axis=v->axis;sel_region=v->region;coordinate=v->coordinate;tolerance=v->tolerance;px=v->px;py=v->py;pz=v->pz;hx=v->hx;hy=v->hy;hz=v->hz;}
   if(sel_region!=region||!(selector==4||(selector==1&&sel_axis==axis)))continue;
   double center[3]={px,py,pz},half[3]={hx,hy,hz};unsigned faces=selector==4?2:1;
   for(unsigned side=0;side<faces;side++){
    double x=selector==4?center[axis]+(side?1:-1)*half[axis]:coordinate,t=(x-base[axis])/d[axis],tol=fmax(tolerance/extent,1e-9);
    if(t<-tol||t>1+tol)continue;
    int sleeve=0;if(selector==4&&!kind){sleeve=side?-1:1;if(d[axis]<0)sleeve=-sleeve;}   /* the box (sleeve) lies on the inside of its faces */
    if(*count<64)out[(*count)++]=(ThinSource){fmin(fmax(t,0),1)*length,sleeve};
   }
  }
 }
 return lab_result(LAB_OK,region,"thin-wall sources");
}
/* 3 Dec 2026: a local refinement sphere on a native (non thin-wall) extrusion grades the sweep itself instead of bisecting the
   finished tetrahedra: the profile by longest-edge bisection to a size field (fem_profile_graded), the stations along the extrusion
   by the same field. The size is the sphere's within it and grows by LAB_FEM_GRADING per unit distance outside, up to the study
   size h. The bisection of finished tetrahedra (lab_fem_local_refine) left slivers of quality 0.003 around the NAFEMS LE10 point. */
#define LAB_FEM_GRADING 0.3
#define LAB_FEM_GRADING_FLOOR .25   /* stations are never closer than h/4: they run across the whole profile, so finer slices would flatten the elements far from the sphere */
typedef struct {const LabBody *body;LabMatrix world;LabVec3 center;double radius,size;} Grading;
static double graded_size(const Grading *g,double distance){return distance<=g->radius?g->size:g->size+LAB_FEM_GRADING*(distance-g->radius);}
static double profile_size(void *user,LabVec2 q){   /* distance from the centre to the swept segment of this profile point */
 const Grading *g=user;LabVec3 a=lab_matrix_point(g->world,position(g->body,q,0)),b=lab_matrix_point(g->world,position(g->body,q,1));
 LabVec3 d=lab_sub(b,a),w=lab_sub(g->center,a);double dd=lab_dot(d,d),t=dd>0?lab_dot(w,d)/dd:0;t=t<0?0:t>1?1:t;
 LabVec3 e=lab_sub(g->center,lab_add(a,lab_mul(d,t)));return graded_size(g,sqrt(lab_dot(e,e)));
}
static LabResult graded_stations(const Grading *g,double h,double station[4097],unsigned *steps){
 LabVec2 origin={0,0};LabVec3 a=lab_matrix_point(g->world,position(g->body,origin,0)),b=lab_matrix_point(g->world,position(g->body,origin,1)),d=lab_sub(b,a);
 double length=sqrt(lab_dot(d,d));if(!(length>0))return lab_result(LAB_FEM_MESH_FAILED,0,"FEM_MESH_FAILED: degenerate extrusion");
 double tc=lab_dot(lab_sub(g->center,a),d)/(length*length);unsigned n=0;station[0]=0;double t=0;
 #define AXIAL(t) (fmax(LAB_FEM_GRADING_FLOOR*h,fmin(h,graded_size(g,fabs((t)-tc)*length)))/length)
 while(t<1){double dt=AXIAL(t);dt=AXIAL(t+.5*dt);if(n>=4096)return lab_result(LAB_FEM_MESH_FAILED,0,"FEM_MESH_FAILED: graded station budget exceeded");t+=dt;station[++n]=t;}
 #undef AXIAL
 if(n>1&&1-station[n-1]<.3*(station[n-1]-station[n-2]))n--;   /* a sliver of a last slice joins the previous one */
 station[n]=1;*steps=n;return lab_result(LAB_OK,0,"graded swept stations");
}
static LabResult body_mesh(const LabProject *project,LabFemMesh *m,const LabBody *b,LabMatrix world,LabId part,LabId feature,LabId region,double h,const LabStructuralStudy *thin_study,const LabStructuralStudy *sphere,bool *graded){
 bool extrude=b->type==LAB_FEATURE_EXTRUDE,full=!extrude&&fabs(b->extent-2*LAB_PI)<LAB_ANGULAR_TOL,thin=thin_study&&thin_study->thin_layers;
 FemProfile p={0};ThinInfo thin_info={0};ThinControls thin_control={0};LabResult r;
 if(thin){if(!extrude)return lab_result(LAB_MESH_UNSUPPORTED,region,"THIN_WALL_UNSUPPORTED: only native extrusions");thin_control=thin_controls(thin_study);r=fem_profile_thin(b->profile,&thin_control,&p,&thin_info);}
 bool grade=!thin&&extrude&&sphere&&sphere->local_radius>0;
 Grading grading={b,lab_matrix_product(world,b->placement),lab_vec(sphere?sphere->local_x:0,sphere?sphere->local_y:0,sphere?sphere->local_z:0),sphere?sphere->local_radius:0,sphere?sphere->local_size:0};
 if(graded)*graded=grade;
 if(thin){}
 else if(grade)r=fem_profile_graded(b->profile,h,profile_size,&grading,&p);
 else r=fem_profile(b->profile,h,&p);
 if(r.code)return r;
 double length=extrude?fabs(b->extent):fabs(b->extent)*fmax(fabs(b->profile->minimum.x),fabs(b->profile->maximum.x));
 double station[4097];unsigned steps;
 world=lab_matrix_product(world,b->placement);
 if(thin){
  ThinSource sources[64];size_t ns=0;double growth=0;
  r=thin_sources(project,b,world,region,length,sources,&ns);if(!r.code)r=thin_stations(length,sources,ns,&thin_control,&thin_info,station,&steps,&growth);
  if(r.code){fem_profile_free(&p);return r;}
  size_t tets=p.triangle_count*steps*3,nodes=p.count*(steps+1);
  if(nodes>FEM_MAX_NODES||tets>FEM_MAX_TETS){fem_profile_free(&p);return lab_result(LAB_FEM_MESH_FAILED,region,"FEM_MESH_FAILED: thin-wall mesh beyond the sanity caps");}
  /* refuse before allocating: T10 nodes ~ vertices + 1.3 edges per tetrahedron, ~250 nonzeros per T10 node (measured on sweep meshes) */
  size_t t10=nodes+(size_t)(1.3*(double)tets);LabResult budget=lab_structural_check_budget(thin_study->element_order==2?t10:nodes,tets,thin_study->element_order==2?250*t10:120*nodes,3,NULL);
  if(budget.code){fem_profile_free(&p);return budget;}
 }else{
  double slices=ceil(length/h);if(!extrude)slices=fmax(slices,ceil(fabs(b->extent)/.2));if(slices<1)slices=1;
  /* 17 Dec 2026: a study refined `refinement` times (h = size / 2^refinement) is the mesh at `size` refined uniformly: the profile gets one more red level per
     halving (above) and a native extrusion twice the slices of the mesh at `size`, ceil(length / size) * 2^refinement, instead of ceil(length / h). The two agree
     when the extrusion holds a whole number of `size`; they differ when it does not, and most where it is thinner than `size`: a ladder of 20, 10, 5 mm on an
     8 mm plate had 1, 1, 2 layers through the thickness (and 1, 1, 1 on a 4 mm plate), so its first refinement never refined the bending direction and the
     ladder read DIVERGING, or converged to the locked one-layer answer. A mesh ladder of ratio 2 on a solid study now meshes its levels this way
     (lab_verification_level_apply). Revolutions keep ceil(length / h) with their 0.2 rad floor. */
  if(extrude&&sphere&&sphere->refinement>0&&sphere->refinement<16){double base=ceil(length/sphere->size);if(base<1)base=1;slices=ldexp(base,(int)sphere->refinement);}
  if(slices>4096||p.count*(slices+1)>FEM_MAX_NODES||p.triangle_count*slices*3>FEM_MAX_TETS){fem_profile_free(&p);return lab_result(LAB_FEM_MESH_FAILED,region,"FEM_MESH_FAILED: bounded mesh budget exceeded");}
  if(grade){r=graded_stations(&grading,h,station,&steps);if(r.code){fem_profile_free(&p);return lab_result(r.code,region,r.message);}}
  else{steps=(unsigned)slices;for(unsigned i=0;i<=steps;i++)station[i]=(double)i/steps;}
  r=support_stations(project,b,world,region,station,&steps);if(r.code){fem_profile_free(&p);return r;}
 }
 unsigned layers=full?steps:steps+1;size_t nn=p.count*layers,nt=p.triangle_count*steps*3,base=m->node_count,first=m->element_count;
 if(base+nn>FEM_MAX_NODES||first+nt>FEM_MAX_TETS){fem_profile_free(&p);return lab_result(LAB_FEM_MESH_FAILED,region,"FEM_MESH_FAILED: study mesh budget exceeded");}
 uint32_t *map=malloc(nn*sizeof *map),*profile=malloc(nn*sizeof *profile),*layer=malloc(nn*sizeof *layer);Face *faces=NULL;
 LabVec3 *nodes=realloc(m->nodes,(base+nn)*sizeof *nodes);if(nodes)m->nodes=nodes;
 LabFemTet *tets=realloc(m->elements,(first+nt)*sizeof *tets);if(tets)m->elements=tets;
 if(!map||!profile||!layer||!nodes||!tets){r=lab_result(LAB_OOM,region,"FEM mesh buffers");goto done;}
 for(unsigned k=0;k<layers;k++)for(size_t i=0;i<p.count;i++){
  size_t idx=(size_t)k*p.count+i;bool axis=!extrude&&fabs(p.points[i].x)<1e-14;
  if(axis&&k){map[idx]=map[i];continue;}
  uint32_t id=(uint32_t)m->node_count;map[idx]=id;profile[id-base]=(uint32_t)i;layer[id-base]=axis?UINT32_MAX:k;
  m->nodes[m->node_count++]=lab_matrix_point(world,position(b,p.points[i],station[k]));
 }
 for(unsigned k=0;k<steps;k++)for(size_t i=0;i<p.triangle_count;i++){
  uint32_t v[3];memcpy(v,p.triangles[i].v,sizeof v);sort3(v);uint32_t a[6];for(unsigned j=0;j<3;j++){a[j]=map[(size_t)k*p.count+v[j]];a[j+3]=map[(size_t)((k+1)%layers)*p.count+v[j]];}
  const unsigned split[3][4]={{0,1,2,5},{0,1,4,5},{0,3,4,5}};
  for(unsigned j=0;j<3;j++){
   LabFemTet t={.region=region};bool repeated=false;for(unsigned z=0;z<4;z++){t.node[z]=a[split[j][z]];for(unsigned q=0;q<z;q++)if(t.node[z]==t.node[q])repeated=true;}if(repeated)continue;
   double volume=signed_volume(m->nodes[t.node[0]],m->nodes[t.node[1]],m->nodes[t.node[2]],m->nodes[t.node[3]]);
   if(volume<0){uint32_t swap=t.node[0];t.node[0]=t.node[1];t.node[1]=swap;volume=-volume;}
   double sum=0;for(unsigned u=0;u<4;u++)for(unsigned z=u+1;z<4;z++){LabVec3 d=lab_sub(m->nodes[t.node[u]],m->nodes[t.node[z]]);double edge=sqrt(lab_dot(d,d));sum+=edge*edge;m->minimum_edge=fmin(m->minimum_edge,edge);m->maximum_edge=fmax(m->maximum_edge,edge);}
   t.volume=volume;t.quality=12*pow(3*volume,2.0/3)/sum;
   if(!isfinite(t.quality)||t.quality<1e-8||volume<=DBL_MIN){m->bad_elements++;r=lab_result(LAB_FEM_BAD_ELEMENT,region,"FEM_BAD_ELEMENT: degenerate Jacobian/shape");goto done;}
   m->minimum_volume=fmin(m->minimum_volume,volume);m->minimum_quality=fmin(m->minimum_quality,t.quality);m->maximum_quality=fmax(m->maximum_quality,t.quality);m->elements[m->element_count++]=t;
  }
 }
 size_t nf=(m->element_count-first)*4;faces=malloc(nf*sizeof *faces);if(!faces){r=lab_result(LAB_OOM,region,"FEM boundary extraction");goto done;}
 const unsigned face[4][3]={{1,2,3},{0,3,2},{0,1,3},{0,2,1}};
 for(size_t i=first;i<m->element_count;i++)for(unsigned j=0;j<4;j++){
  Face *f=faces+4*(i-first)+j;f->element=(uint32_t)i;for(unsigned q=0;q<3;q++)f->key[q]=f->node[q]=m->elements[i].node[face[j][q]];sort3(f->key);
 }
 qsort(faces,nf,sizeof *faces,face_compare);size_t boundary=0;
 for(size_t i=0;i<nf;){size_t j=i+1;while(j<nf&&!face_compare(faces+i,faces+j))j++;if(j-i==1)boundary++;else if(j-i!=2){r=lab_result(LAB_FEM_BAD_ELEMENT,region,"FEM_BAD_ELEMENT: nonmanifold face");goto done;}i=j;}
 LabFemFacet *facets=realloc(m->facets,(m->facet_count+boundary)*sizeof *facets);if(!facets){r=lab_result(LAB_OOM,region,"FEM facets");goto done;}m->facets=facets;
 for(size_t i=0;i<nf;){size_t j=i+1;while(j<nf&&!face_compare(faces+i,faces+j))j++;if(j==i+1){
  Face *f=faces+i;LabFemFacet facet={.element=f->element,.region=region,.reference={.part=part,.feature=feature,.generator=b->generator,.path=b->path,.role=LAB_SURFACE_SIDE}};memcpy(facet.node,f->node,sizeof f->node);
  bool start=!full,end=!full;uint32_t pv[3];for(unsigned q=0;q<3;q++){uint32_t l=layer[f->node[q]-base];pv[q]=profile[f->node[q]-base];start=start&&(l==0||l==UINT32_MAX);end=end&&(l==steps||l==UINT32_MAX);}
  if(start)facet.reference.role=LAB_SURFACE_START;else if(end)facet.reference.role=LAB_SURFACE_END;
  else {bool found=false;for(size_t z=0;z<p.edge_count;z++){FemEdge e=p.edges[z];if((pv[0]==e.a||pv[0]==e.b)&&(pv[1]==e.a||pv[1]==e.b)&&(pv[2]==e.a||pv[2]==e.b)){facet.reference.element=e.element;facet.reference.side=e.side;found=true;break;}}if(!found){r=lab_result(LAB_FEM_MESH_FAILED,region,"FEM_MESH_FAILED: interior crack in swept subdivision");goto done;}}
  m->facets[m->facet_count++]=facet;
 }i=j;}
 r=lab_result(LAB_OK,region,"conforming swept tetrahedra");
done:free(map);free(profile);free(layer);free(faces);fem_profile_free(&p);return r;
}
static void hash_word(uint64_t *h,uint64_t v){for(unsigned i=0;i<8;i++){*h^=(v>>(8*i))&255;*h*=UINT64_C(1099511628211);}}
LabResult lab_fem_mesh(const LabProject *p,LabCadCache *cad,LabId study,LabFemMesh *out){
 if(!p||!cad||!out)return lab_result(LAB_INVALID,study,"invalid FEM meshing request");
 memset(out,0,sizeof *out);out->minimum_volume=out->minimum_quality=out->minimum_edge=INFINITY;
 const LabStructuralStudy *s=lab_structural_study(p,study);if(!s)return lab_result(LAB_NOT_FOUND,study,"structural study missing");
 LabResult r=lab_cad_update(cad,p);if(r.code)return r;
 const LabStructuralSubmodel *subdefinition=lab_submodel_for_study(p,study);if(subdefinition){size_t regions=0;for(size_t i=0;i<lab_structural_region_count(p);i++)regions+=lab_structural_region_at(p,i)->study==study;if(regions!=1)return lab_result(LAB_INVALID,study,"submodel requires exactly one local region");}
 double h=ldexp(s->size,-(int)s->refinement);if(h<s->minimum_size)return lab_result(LAB_INVALID,study,"refinement below minimum mesh size");
 bool all_graded=true;
 for(size_t i=0;i<lab_structural_region_count(p);i++){
  const LabStructuralRegion *region=lab_structural_region_at(p,i);if(region->study!=study)continue;bool found=false;
  for(size_t j=0;j<lab_cad_cache_count(cad);j++){
   const LabEvaluatedFeature *f=lab_cad_cache_at(cad,j);if(f->part!=region->part||!f->terminal)continue;if(f->status.code){r=f->status;goto fail;}
   for(size_t b=0;b<f->body_count;b++){
    const LabBody *body=f->bodies+b;if(body->type!=LAB_FEATURE_EXTRUDE&&body->type!=LAB_FEATURE_REVOLVE){r=lab_result(LAB_MESH_UNSUPPORTED,region->id,"MESH_UNSUPPORTED_GEOMETRY");goto fail;}
    LabBody local=*body;const LabStructuralSubmodel *sub=lab_submodel_for_study(p,study);
    if(sub){if(body->type!=LAB_FEATURE_EXTRUDE||f->body_count!=1||region->id!=sub->region){r=lab_result(LAB_MESH_UNSUPPORTED,study,"SUBMODEL_MAPPING_FAILED: one native extrusion and one region required");goto fail;}local.start=body->start+body->extent*sub->begin;local.extent=body->extent*(sub->end-sub->begin);body=&local;}
    bool graded=false;r=body_mesh(p,out,body,lab_entity_matrix(p,region->part),f->part,f->id,region->id,h,s->thin_layers?s:NULL,s,&graded);if(r.code)goto fail;found=true;all_graded=all_graded&&graded;
   }
  }
  if(!found){r=lab_result(LAB_MESH_UNSUPPORTED,region->id,"MESH_UNSUPPORTED_GEOMETRY: requires native evaluated Extrude/Revolve");goto fail;}
 }
 if(!out->element_count){r=lab_result(LAB_INVALID,study,"study has no solid regions");goto fail;}
 if(s->local_radius>0&&!all_graded){r=lab_fem_local_refine(out,lab_vec(s->local_x,s->local_y,s->local_z),s->local_radius,s->local_size);if(r.code)goto fail;}   /* revolutions and thin-wall sweeps still bisect */
 if(s->element_order==2){r=lab_fem_quadratic_mesh(out);if(r.code)goto fail;}
 out->hash=UINT64_C(14695981039346656037);hash_word(&out->hash,s->element_order);hash_word(&out->hash,LAB_FEM_MESHER_VERSION);
 for(size_t i=0;i<out->node_count;i++){double v[3]={out->nodes[i].x,out->nodes[i].y,out->nodes[i].z};for(unsigned j=0;j<3;j++){uint64_t u;memcpy(&u,v+j,8);hash_word(&out->hash,u);}}
 for(size_t i=0;i<out->element_count;i++){for(unsigned j=0;j<lab_fem_nodes(out);j++)hash_word(&out->hash,out->elements[i].node[j]);hash_word(&out->hash,out->elements[i].region);}
 return lab_result(LAB_OK,study,"dedicated FEM mesh generated");
fail:lab_fem_mesh_free(out);return r;
}

struct LabFemCache {LabFemMesh mesh;uint64_t signature;size_t builds;};
LabFemCache *lab_fem_cache_create(void){return calloc(1,sizeof(LabFemCache));}
void lab_fem_cache_destroy(LabFemCache *c){if(c){lab_fem_mesh_free(&c->mesh);free(c);}}
size_t lab_fem_cache_builds(const LabFemCache *c){return c?c->builds:0;}
static void hash_double(uint64_t *hash,double d){uint64_t bits;memcpy(&bits,&d,8);hash_word(hash,bits);}
/* Phase 24D. The identity of the EVALUATED geometry of a Part: its world transform and, for every terminal feature, the bodies and profiles the CAD kernel produced (type, generator, extent, placement,
   copy path, loops and curves in double precision, the semantic ids selectors refer to) and the feature status. Used by the FEM mesh cache and by the dependency of a result
   (lab_study_dependency): one definition, so the two cannot disagree about what "the geometry changed" means. `cad` must have been updated with `p`. */
uint64_t lab_cad_part_signature(const LabProject *p,const LabCadCache *cad,LabId part){
 uint64_t key=UINT64_C(14695981039346656037);hash_word(&key,part);
 LabMatrix matrix=lab_entity_matrix(p,part);for(unsigned j=0;j<16;j++)hash_double(&key,matrix.v[j]);
 for(size_t j=0;j<lab_cad_cache_count(cad);j++){const LabEvaluatedFeature *f=lab_cad_cache_at(cad,j);if(f->part==part&&f->terminal){hash_word(&key,f->id);for(size_t bi=0;bi<f->body_count;bi++){
 const LabBody *body=f->bodies+bi;hash_word(&key,body->type);hash_word(&key,body->generator);hash_double(&key,body->extent);hash_double(&key,body->start);for(unsigned mi=0;mi<16;mi++)hash_double(&key,body->placement.v[mi]);hash_word(&key,body->path.depth);for(unsigned pi=0;pi<body->path.depth;pi++){hash_word(&key,body->path.feature[pi]);hash_word(&key,body->path.copy[pi]);}
 const LabProfile *profile=body->profile;hash_word(&key,profile->plane);hash_double(&key,profile->offset);hash_word(&key,profile->count);for(size_t li=0;li<profile->count;li++){const LabLoop *loop=profile->loops+li;hash_word(&key,(uint64_t)(loop->parent+1));hash_word(&key,(uint64_t)loop->depth);hash_word(&key,loop->count);for(size_t ci=0;ci<loop->count;ci++){const LabCurve *curve=loop->curves+ci;hash_word(&key,curve->element);hash_word(&key,curve->side);hash_word(&key,curve->arc);const double values[]={curve->a.x,curve->a.y,curve->b.x,curve->b.y,curve->center.x,curve->center.y,curve->radius,curve->start,curve->sweep};for(unsigned vi=0;vi<9;vi++)hash_double(&key,values[vi]);}}
 }hash_word(&key,f->status.code);}}
 return key;
}
LabResult lab_fem_cached_mesh(LabFemCache *cache,const LabProject *p,LabCadCache *cad,LabId study,const LabFemMesh **out){
 if(!cache||!out)return lab_result(LAB_INVALID,study,"invalid mesh cache");
 *out=NULL;const LabStructuralStudy *s=lab_structural_study(p,study);if(!s)return lab_result(LAB_NOT_FOUND,study,"study missing");LabResult r=lab_cad_update(cad,p);if(r.code)return r;
 uint64_t key=UINT64_C(14695981039346656037);hash_word(&key,LAB_FEM_MESHER_VERSION);hash_word(&key,study);hash_word(&key,s->refinement);hash_word(&key,s->element_order);hash_double(&key,s->local_x);hash_double(&key,s->local_y);hash_double(&key,s->local_z);hash_double(&key,s->local_radius);hash_double(&key,s->local_size);hash_double(&key,s->size);hash_double(&key,s->minimum_size);hash_word(&key,s->thin_layers);hash_double(&key,s->thin_growth);hash_double(&key,s->thin_min);hash_double(&key,s->thin_max);hash_double(&key,s->thin_flat_axial);hash_double(&key,s->thin_flat_plane);
 for(size_t i=0;i<lab_structural_region_count(p);i++){const LabStructuralRegion *region=lab_structural_region_at(p,i);if(region->study!=study)continue;hash_word(&key,region->id);hash_word(&key,region->part);hash_word(&key,lab_cad_part_signature(p,cad,region->part));}
 for(size_t i=0;i<lab_structural_bc_count(p);i++){const LabStructuralBC *bc=lab_structural_bc_at(p,i);if(bc->study!=study||(bc->selector!=1&&bc->selector!=4))continue;hash_word(&key,bc->id);hash_word(&key,bc->region);hash_word(&key,bc->selector);hash_word(&key,bc->axis);hash_double(&key,bc->coordinate);hash_double(&key,bc->tolerance);hash_double(&key,bc->px);hash_double(&key,bc->py);hash_double(&key,bc->pz);hash_double(&key,bc->hx);hash_double(&key,bc->hy);hash_double(&key,bc->hz);}
 const LabStructuralSubmodel *sub=lab_submodel_for_study(p,study);if(sub){hash_word(&key,sub->id);hash_double(&key,sub->begin);hash_double(&key,sub->end);}
 if(cache->signature!=key||!cache->mesh.node_count){LabFemMesh fresh={0};r=lab_fem_mesh(p,cad,study,&fresh);if(r.code)return r;lab_fem_mesh_free(&cache->mesh);cache->mesh=fresh;cache->signature=key;cache->builds++;}
 *out=&cache->mesh;return lab_result(LAB_OK,study,"FEM mesh cache valid");
}
LabResult lab_fem_mesh_clone(const LabFemMesh *source,LabFemMesh *out){
 *out=*source;out->nodes=NULL;out->elements=NULL;out->facets=NULL;
 out->nodes=malloc(source->node_count*sizeof *out->nodes);out->elements=malloc(source->element_count*sizeof *out->elements);out->facets=malloc(source->facet_count*sizeof *out->facets);
 if(!out->nodes||!out->elements||!out->facets){lab_fem_mesh_free(out);return lab_result(LAB_OOM,0,"frozen FEM mesh allocation");}
 memcpy(out->nodes,source->nodes,source->node_count*sizeof *out->nodes);memcpy(out->elements,source->elements,source->element_count*sizeof *out->elements);memcpy(out->facets,source->facets,source->facet_count*sizeof *out->facets);return lab_result(LAB_OK,0,"frozen FEM mesh");
}
