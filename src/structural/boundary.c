#include "lab/boundary.h"
#include "lab/nonlinear_shell.h"
#include "lab/submodel.h"
#include "selection.h"
#include "reduced_internal.h"
#include "internal.h"
#include "compensated.h"
#include <math.h>
#include <stdlib.h>
#include <string.h>

typedef struct {uint32_t node[6];unsigned n;LabVec3 p,offset[6];double shape[6],weight;} Point;
typedef struct {Point *p;size_t n,capacity;} Quadrature;
static double norm(LabVec3 p){return sqrt(lab_dot(p,p));}
const LabStructuralBoundary *lab_boundary_for_source(const LabProject *p,LabId id){for(size_t i=0;i<lab_structural_boundary_count(p);i++){const LabStructuralBoundary *v=lab_structural_boundary_at(p,i);if(v->source==id)return v;}return NULL;}
const char *lab_hotspot_name(LabHotspotClass v){static const char *name[]={"UNCLASSIFIED","GLOBAL_STRUCTURAL","LOAD_INTRODUCTION","SUPPORT_ZONE","GEOMETRIC_NOTCH","SUBMODEL_TRANSFER_BOUNDARY"};return (unsigned)v<6?name[v]:"UNCLASSIFIED";}
static LabStructuralLoad selection(const LabProject *p,LabId source){
 const LabStructuralLoad *l=lab_structural_load(p,source);if(l)return *l;
 const LabStructuralBC *b=lab_structural_bc(p,source);LabStructuralLoad v={0};if(!b)return v;
#define COPY(n) v.n=b->n;
 COPY(id) COPY(study) COPY(region) COPY(generator) COPY(element) COPY(selector) COPY(role) COPY(side) COPY(axis) COPY(coordinate) COPY(tolerance) COPY(px) COPY(py) COPY(pz) COPY(hx) COPY(hy) COPY(hz)
#undef COPY
 return v;
}
static bool facet_match(const LabFemMesh *m,const LabFemFacet *f,const LabStructuralLoad *l){
 if(l->selector!=4)return lab_fem_facet_selected(m,f,l->region,l->generator,l->element,l->selector,l->role,l->side,l->axis,l->coordinate,l->tolerance);
 if(f->region!=l->region)return false;
 for(unsigned j=0;j<3;j++){LabVec3 p=m->nodes[f->node[j]];if(fabs(p.x-l->px)>l->hx+1e-9||fabs(p.y-l->py)>l->hy+1e-9||fabs(p.z-l->pz)>l->hz+1e-9)return false;}return true;
}
static LabResult select_load(const LabStructuralResult *r,const LabStructuralLoad *definition,unsigned char *selected){
 const LabProject *p=lab_project(r->definition);LabStructuralLoad l=*definition;LabId source=l.id;size_t n=lab_structural_node_count(r);memset(selected,0,n);
 if(!r->reduced){
  if(l.selector==3){for(size_t i=0;i<r->mesh.element_count;i++)if(r->mesh.elements[i].region==l.region)for(unsigned j=0;j<lab_fem_nodes(&r->mesh);j++){unsigned node=r->mesh.elements[i].node[j];if(norm(lab_sub(r->mesh.nodes[node],(LabVec3){l.px,l.py,l.pz}))<=l.tolerance)selected[node]=1;}}
  else for(size_t i=0;i<r->mesh.facet_count;i++)if(facet_match(&r->mesh,r->mesh.facets+i,&l))for(unsigned j=0;j<lab_fem_face_nodes(&r->mesh);j++)selected[r->mesh.facets[i].node[j]]=1;
 }else{
  const LabStructuralIdealization *d=lab_region_idealization(p,l.region);if(!d)return lab_result(LAB_REFERENCE_MISSING,source,"boundary idealization missing");
  LabVec3 frame[3];double length;LabResult st=lab_element_frame((LabVec3){d->ax,d->ay,d->az},(LabVec3){d->yx,d->yy,d->yz},frame);if(st.code)return st;st=lab_idealization_length(p,d,&length);if(st.code)return st;
  const LabReducedMesh *m=&r->reduced->mesh;
  for(size_t i=0;i<m->element_count;i++){const LabReducedElement *e=m->elements+i;if(e->region!=l.region)continue;for(unsigned j=0;j<e->count;j++){
   LabVec3 q=m->nodes[e->node[j]];double v[3]={q.x,q.y,q.z};bool match=l.selector==2;
   if(l.selector==0){double x=lab_dot(lab_sub(q,(LabVec3){d->ox,d->oy,d->oz}),frame[0]);match=l.role<2?fabs(x-(l.role?length:0))<=l.tolerance:e->wall==l.side;}
   if(l.selector==1)match=fabs(v[l.axis]-l.coordinate)<=l.tolerance;
   if(l.selector==3)match=norm(lab_sub(q,(LabVec3){l.px,l.py,l.pz}))<=l.tolerance;
   if(l.selector==4){match=fabs(q.x-l.px)<=l.hx+1e-9&&fabs(q.y-l.py)<=l.hy+1e-9&&fabs(q.z-l.pz)<=l.hz+1e-9;
    if(m->representation==1){double lo=INFINITY,hi=-INFINITY;for(unsigned k=0;k<8;k++){LabVec3 c={l.px+(k&1?l.hx:-l.hx),l.py+(k&2?l.hy:-l.hy),l.pz+(k&4?l.hz:-l.hz)};double x=lab_dot(c,frame[0]);lo=fmin(lo,x);hi=fmax(hi,x);}double x=lab_dot(q,frame[0]);match=x>=lo-1e-9&&x<=hi+1e-9;}}
   if(match)selected[e->node[j]]=1;
  }}
 }
 size_t count=0;for(size_t i=0;i<n;i++)count+=selected[i]!=0;
 return lab_result(count?LAB_OK:LAB_REFERENCE_MISSING,source,count?"semantic boundary selection":"boundary region is empty");
}
LabResult lab_boundary_select(const LabStructuralResult *r,LabId source,unsigned char *selected){LabStructuralLoad l=selection(lab_project(r->definition),source);if(!l.id){memset(selected,0,lab_structural_node_count(r));return lab_result(LAB_NOT_FOUND,source,"boundary source missing");}return select_load(r,&l,selected);}
static bool add(Quadrature *q,Point p){if(q->n==q->capacity){size_t cap=q->capacity?q->capacity*2:128;if(cap>8000000)return false;Point *fresh=realloc(q->p,cap*sizeof *fresh);if(!fresh)return false;q->p=fresh;q->capacity=cap;}q->p[q->n++]=p;return true;}
/* Clip a real face to an engineering box, then integrate the original FE shapes.
   Node selection is not a quadrature rule; an interior pad may contain no vertices. */
static bool patch_quadrature(Quadrature *q,const LabVec3 *nodes,const uint32_t *index,unsigned count,const LabStructuralLoad *l){
 LabVec3 poly[16],next[16];unsigned n=count==6?3:count;for(unsigned i=0;i<n;i++)poly[i]=nodes[index[i]];
 if(l->selector==4){double center[3]={l->px,l->py,l->pz},half[3]={l->hx,l->hy,l->hz};for(unsigned axis=0;axis<3;axis++)for(unsigned side=0;side<2;side++){
  unsigned used=0;double plane=center[axis]+(side?half[axis]:-half[axis]);for(unsigned i=0;i<n;i++){LabVec3 a=poly[i],b=poly[(i+1)%n];double av[3]={a.x,a.y,a.z},bv[3]={b.x,b.y,b.z},da=(side?1:-1)*(av[axis]-plane),db=(side?1:-1)*(bv[axis]-plane);bool ina=da<=1e-14,inb=db<=1e-14;if(ina){if(used==16)return false;next[used++]=a;}if(ina!=inb){if(used==16)return false;next[used++]=lab_add(a,lab_mul(lab_sub(b,a),da/(da-db)));}}
  n=used;memcpy(poly,next,n*sizeof *poly);if(n<3)return true;
 }}
 const double bary[4][3]={{1./3,1./3,1./3},{.6,.2,.2},{.2,.6,.2},{.2,.2,.6}},w[4]={-27./48,25./48,25./48,25./48};
 LabVec3 origin=nodes[index[0]],u=lab_sub(nodes[index[1]],origin),v=lab_sub(nodes[index[count==4?3:2]],origin);double uu=lab_dot(u,u),vv=lab_dot(v,v),uv=lab_dot(u,v),det=uu*vv-uv*uv;
 for(unsigned t=1;t+1<n;t++){LabVec3 a=poly[0],b=lab_sub(poly[t],a),c=lab_sub(poly[t+1],a);double area=.5*norm(lab_cross(b,c));if(area<=1e-30)continue;
  for(unsigned k=0;k<4;k++){Point pt={.n=count,.weight=area*w[k],.p=lab_add(a,lab_add(lab_mul(b,bary[k][1]),lab_mul(c,bary[k][2])))};memcpy(pt.node,index,count*sizeof *index);LabVec3 d=lab_sub(pt.p,origin);double du=lab_dot(d,u),dv=lab_dot(d,v),x=(du*vv-dv*uv)/det,y=(dv*uu-du*uv)/det;
   if(count==4){pt.shape[0]=(1-x)*(1-y);pt.shape[1]=x*(1-y);pt.shape[2]=x*y;pt.shape[3]=(1-x)*y;}
   else{double z=1-x-y;pt.shape[0]=count==6?z*(2*z-1):z;pt.shape[1]=count==6?x*(2*x-1):x;pt.shape[2]=count==6?y*(2*y-1):y;if(count==6){pt.shape[3]=4*z*x;pt.shape[4]=4*x*y;pt.shape[5]=4*z*y;}}
   if(!add(q,pt))return false;
  }
 }return true;
}
static bool shell_patch(Quadrature *q,const LabReducedMesh *m,const LabReducedElement *e,const LabStructuralLoad *l){
 LabVec3 physical[4];const uint32_t index[4]={0,1,2,3};for(unsigned n=0;n<4;n++)physical[n]=lab_reduced_point(m,e,n);size_t begin=q->n;
 if(!patch_quadrature(q,physical,index,4,l))return false;
 for(size_t i=begin;i<q->n;i++)for(unsigned n=0;n<4;n++){q->p[i].node[n]=e->node[n];q->p[i].offset[n]=e->offset[n];}
 return true;
}
typedef struct {uint32_t a,b;LabVec3 oa,ob;} Edge;
static int edge_cmp(const void *a,const void *b){const Edge *x=a,*y=b;return x->a!=y->a?(x->a<y->a?-1:1):x->b<y->b?-1:x->b>y->b;}
static LabResult quadrature(const LabStructuralResult *r,const LabStructuralLoad *l,const LabStructuralBoundary *b,const unsigned char *selected,Quadrature *q){
 const LabVec3 *nodes=lab_structural_nodes(r);const double g=1/sqrt(3.0);
 if(!r->reduced){
  for(size_t i=0;i<r->mesh.facet_count;i++){const LabFemFacet *f=r->mesh.facets+i;if(l->selector==4?f->region!=l->region:!facet_match(&r->mesh,f,l))continue;size_t before=q->n;if(!patch_quadrature(q,nodes,f->node,lab_fem_face_nodes(&r->mesh),l))return lab_result(LAB_OOM,l->id,"clipped facet quadrature");if(b->kind==2&&q->n>before&&lab_dot((LabVec3){l->x,l->y,l->z},lab_cross(lab_sub(nodes[f->node[1]],nodes[f->node[0]]),lab_sub(nodes[f->node[2]],nodes[f->node[0]])))>=0)return lab_result(LAB_INVALID,l->id,"LOAD_TRANSFER_INVALID: bearing must compress outward face");}
 }else if(r->reduced->mesh.representation==2){
  const LabReducedMesh *m=&r->reduced->mesh;
  if(b->surface){for(size_t i=0;i<m->element_count;i++){const LabReducedElement *e=m->elements+i;bool all=e->region==l->region;if(l->selector!=4)for(unsigned j=0;j<4;j++)all=all&&selected[e->node[j]];if(!all)continue;size_t before=q->n;if(!shell_patch(q,m,e,l))return lab_result(LAB_OOM,l->id,"clipped shell face quadrature");if(b->kind==2&&q->n>before&&lab_dot((LabVec3){l->x,l->y,l->z},e->frame[2])>=0)return lab_result(LAB_INVALID,l->id,"LOAD_TRANSFER_INVALID: bearing must compress shell normal");}}else{
   Edge *edges=malloc(4*m->element_count*sizeof *edges);if(!edges)return lab_result(LAB_OOM,l->id,"boundary edges");size_t used=0;
   for(size_t i=0;i<m->element_count;i++){const LabReducedElement *e=m->elements+i;if(e->region!=l->region)continue;for(unsigned j=0;j<4;j++){uint32_t a=e->node[j],c=e->node[(j+1)%4];if(l->selector==4||(selected[a]&&selected[c]))edges[used++]=(Edge){a<c?a:c,a<c?c:a,e->offset[a<c?j:(j+1)%4],e->offset[a<c?(j+1)%4:j]};}}
   qsort(edges,used,sizeof *edges,edge_cmp);
   for(size_t i=0;i<used;){size_t j=i+1;while(j<used&&!edge_cmp(edges+i,edges+j))j++;if(j==i+1){Edge e=edges[i];double begin=0,end=1;LabVec3 pa=lab_add(nodes[e.a],e.oa),pb=lab_add(nodes[e.b],e.ob),delta=lab_sub(pb,pa);if(l->selector==4){double a[3]={pa.x,pa.y,pa.z},d[3]={delta.x,delta.y,delta.z},center[3]={l->px,l->py,l->pz},half[3]={l->hx,l->hy,l->hz};for(unsigned axis=0;axis<3;axis++){double lo=center[axis]-half[axis],hi=center[axis]+half[axis];if(fabs(d[axis])<1e-30){if(a[axis]<lo-1e-14||a[axis]>hi+1e-14)end=-1;}else{double u=(lo-a[axis])/d[axis],v=(hi-a[axis])/d[axis];begin=fmax(begin,fmin(u,v));end=fmin(end,fmax(u,v));}}}double len=norm(delta)*(end-begin);for(unsigned k=0;k<2&&end>begin;k++){double t=begin+(end-begin)*.5*(1+(k?g:-g));Point pt={.n=2,.node={e.a,e.b},.weight=len/2,.shape={1-t,t},.p=lab_add(lab_mul(pa,1-t),lab_mul(pb,t)),.offset={e.oa,e.ob}};if(!add(q,pt)){free(edges);return lab_result(LAB_OOM,l->id,"edge quadrature");}}}i=j;}free(edges);
  }
 }
 return lab_result(q->n?LAB_OK:LAB_REFERENCE_MISSING,l->id,q->n?"consistent integration region":"LOAD_TRANSFER_INVALID: empty application measure");
}
LabResultant lab_resultant(const LabVec3 *nodes,size_t n,unsigned components,const double *v,const unsigned char *selected,LabVec3 reference){
 LabResultant out={0};for(size_t i=0;i<n;i++)if(!selected||selected[i]){LabVec3 f={v[components*i],v[components*i+1],v[components*i+2]};out.force=lab_add(out.force,f);out.moment=lab_add(out.moment,lab_cross(lab_sub(nodes[i],reference),f));if(components==6)out.moment=lab_add(out.moment,(LabVec3){v[6*i+3],v[6*i+4],v[6*i+5]});}return out;
}
/* Symmetric 3x3 pseudoinverse, null directions accepted only with zero demand. */
static bool inertia_solve(double a[3][3],LabVec3 rhs,LabVec3 *out,LabVec3 *null_moment){
 if(null_moment)*null_moment=(LabVec3){0};
 double v[3][3]={{1,0,0},{0,1,0},{0,0,1}},b[3]={rhs.x,rhs.y,rhs.z},x[3]={0};
 for(unsigned it=0;it<24;it++){unsigned p=0,q=1;if(fabs(a[0][2])>fabs(a[p][q])){p=0;q=2;}if(fabs(a[1][2])>fabs(a[p][q])){p=1;q=2;}double scale=fmax(fabs(a[0][0]),fmax(fabs(a[1][1]),fabs(a[2][2])));if(fabs(a[p][q])<=1e-15*fmax(scale,1e-300))break;double ang=.5*atan2(2*a[p][q],a[q][q]-a[p][p]),c=cos(ang),s=sin(ang),ap=a[p][p],aq=a[q][q],off=a[p][q];a[p][p]=c*c*ap-2*c*s*off+s*s*aq;a[q][q]=s*s*ap+2*c*s*off+c*c*aq;a[p][q]=a[q][p]=0;for(unsigned j=0;j<3;j++){if(j!=p&&j!=q){double t=a[j][p],u=a[j][q];a[j][p]=a[p][j]=c*t-s*u;a[j][q]=a[q][j]=s*t+c*u;}double t=v[j][p],u=v[j][q];v[j][p]=c*t-s*u;v[j][q]=s*t+c*u;}}
 double largest=fmax(a[0][0],fmax(a[1][1],a[2][2]));for(unsigned j=0;j<3;j++){double z=0;for(unsigned k=0;k<3;k++)z+=v[k][j]*b[k];if(a[j][j]<largest*1e-12){if(fabs(z)>1e-10*fmax(norm(rhs),1e-20)){if(!null_moment)return false;*null_moment=lab_add(*null_moment,lab_mul((LabVec3){v[0][j],v[1][j],v[2][j]},z));}}else for(unsigned k=0;k<3;k++)x[k]+=v[k][j]*z/a[j][j];}*out=(LabVec3){x[0],x[1],x[2]};return largest>0||norm(rhs)==0;
}
LabResult lab_boundary_load(const LabStructuralResult *r,const LabStructuralLoad *l,const LabStructuralBoundary *b,double *force,LabBoundaryEvidence *out){
 size_t n=lab_structural_node_count(r);unsigned c=lab_structural_components(r);unsigned char *selected=calloc(n,1);double *added=calloc(n*c,sizeof(double));Quadrature q={0};LabBoundaryEvidence e={0};LabResult st=lab_result(LAB_OOM,l->id,"load transfer buffers");if(!selected||!added)goto done;
 st=select_load(r,l,selected);if(st.code&&!(l->selector==4&&(!r->reduced||r->reduced->mesh.representation==2)))goto done;for(size_t i=0;i<n;i++)e.nodes+=selected[i]!=0;
 const LabVec3 *nodes=lab_structural_nodes(r);LabVec3 ref={b->ox,b->oy,b->oz},F={l->x,l->y,l->z},M={b->mx,b->my,b->mz};e.requested=(LabResultant){F,M};
 if(r->reduced&&r->reduced->mesh.representation==1){
  if(e.nodes!=1||b->kind==2){st=lab_result(LAB_INVALID,l->id,"LOAD_TRANSFER_INVALID: beam coupling requires one section station");goto done;}
  for(size_t i=0;i<n;i++)if(selected[i]){LabVec3 moment=lab_add(M,lab_cross(lab_sub(ref,nodes[i]),F));added[6*i]=F.x;added[6*i+1]=F.y;added[6*i+2]=F.z;added[6*i+3]=moment.x;added[6*i+4]=moment.y;added[6*i+5]=moment.z;}
  e.measure=1;
 }else{
  st=quadrature(r,l,b,selected,&q);if(st.code)goto done;memset(selected,0,n);for(size_t k=0;k<q.n;k++)for(unsigned j=0;j<q.p[k].n;j++)selected[q.p[k].node[j]]=1;e.nodes=0;for(size_t i=0;i<n;i++)e.nodes+=selected[i]!=0;LabVec3 anchor=q.p[0].p;LabSum area={0,0},first[3]={{0,0},{0,0},{0,0}};for(size_t k=0;k<q.n;k++){LabVec3 delta=lab_sub(q.p[k].p,anchor);lab_sum_add(&area,q.p[k].weight);lab_sum_add_product(first,q.p[k].weight,delta.x);lab_sum_add_product(first+1,q.p[k].weight,delta.y);lab_sum_add_product(first+2,q.p[k].weight,delta.z);}e.measure=lab_sum_value(&area);if(!(e.measure>0)){st=lab_result(LAB_INVALID,l->id,"LOAD_TRANSFER_INVALID: zero measure");goto done;}LabVec3 center=lab_add(anchor,(LabVec3){lab_sum_ratio(first,&area),lab_sum_ratio(first+1,&area),lab_sum_ratio(first+2,&area)});
  LabVec3 omega={0},couple={0};if(b->kind==1){double J[3][3]={{0}};for(size_t k=0;k<q.n;k++){LabVec3 d=lab_sub(q.p[k].p,center);double a[3]={d.x,d.y,d.z},d2=lab_dot(d,d);for(unsigned i=0;i<3;i++)for(unsigned j=0;j<3;j++)J[i][j]+=q.p[k].weight*((i==j?d2:0)-a[i]*a[j]);}
   LabVec3 torque=lab_sub(M,lab_cross(lab_sub(center,ref),F));if(!inertia_solve(J,torque,&omega,r->reduced?&couple:NULL)){st=lab_result(LAB_INVALID,l->id,"LOAD_TRANSFER_INVALID: selected region cannot carry requested moment");goto done;}
  }else e.requested.moment=lab_cross(lab_sub(center,ref),F);
  if(b->kind==2){/* A uniform compressive bearing traction on a plane; no contact inference. */
   LabVec3 normal=lab_mul(F,1/fmax(norm(F),1e-300));double extent=0;for(size_t k=0;k<q.n;k++)extent=fmax(extent,fabs(lab_dot(lab_sub(q.p[k].p,center),normal)));if(norm(F)==0||extent>l->tolerance){st=lab_result(LAB_INVALID,l->id,"LOAD_TRANSFER_INVALID: bearing requires a plane normal to its nonzero resultant");goto done;}
   bool inward=true;
   if(!r->reduced){for(size_t i=0;i<r->mesh.facet_count;i++){const LabFemFacet *f=r->mesh.facets+i;if(facet_match(&r->mesh,f,l)){LabVec3 nrm=lab_cross(lab_sub(nodes[f->node[1]],nodes[f->node[0]]),lab_sub(nodes[f->node[2]],nodes[f->node[0]]));inward=inward&&lab_dot(F,nrm)<0;}}}
   else{if(!b->surface)inward=false;for(size_t i=0;i<r->reduced->mesh.element_count;i++){const LabReducedElement *e=r->reduced->mesh.elements+i;bool all=e->region==l->region;for(unsigned j=0;j<4;j++)all=all&&selected[e->node[j]];if(all)inward=inward&&lab_dot(F,e->frame[2])<0;}}
   if(!inward){st=lab_result(LAB_INVALID,l->id,"LOAD_TRANSFER_INVALID: bearing must compress the declared outward face");goto done;}
  }
  for(size_t k=0;k<q.n;k++){Point *pt=q.p+k;LabVec3 t=lab_add(lab_mul(F,1/e.measure),lab_cross(omega,lab_sub(pt->p,center)));double a[3]={t.x,t.y,t.z};for(unsigned j=0;j<pt->n;j++)for(unsigned z=0;z<3;z++)added[c*pt->node[j]+z]+=pt->weight*pt->shape[j]*a[z];if(c==6)for(unsigned j=0;j<pt->n;j++){LabVec3 arm=lab_add(lab_mul(couple,1/e.measure),lab_cross(pt->offset[j],t));double moment[3]={arm.x,arm.y,arm.z};for(unsigned z=0;z<3;z++)added[c*pt->node[j]+3+z]+=pt->weight*pt->shape[j]*moment[z];}}
 }
 if(r->reaction)e.reaction=lab_resultant(nodes,n,c,r->reaction,selected,ref);
 e.applied=lab_resultant(nodes,n,c,added,NULL,ref);e.force_error=norm(lab_sub(e.applied.force,e.requested.force))/fmax(norm(F),1);e.moment_error=norm(lab_sub(e.applied.moment,e.requested.moment))/fmax(norm(e.requested.moment),1);
 if(!isfinite(e.force_error)||!isfinite(e.moment_error)||e.force_error>1e-10||e.moment_error>1e-10){st=lab_result(LAB_INVALID,l->id,"LOAD_TRANSFER_INVALID: force/moment conservation failed");snprintf(st.message,sizeof st.message,"LOAD_TRANSFER_INVALID: force error %.9g moment error %.9g",e.force_error,e.moment_error);goto done;}
 for(size_t i=0;i<n*c;i++)force[i]+=added[i];
 if(out)*out=e;
 st=lab_result(LAB_OK,l->id,"force and moment conserved by boundary integration");
 done:free(q.p);free(selected);free(added);return st;
}
LabResult lab_boundary_support(const LabStructuralBoundary *v,const LabStructuralBC *b,const LabVec3 *nodes,size_t n,unsigned c,const unsigned char *selected,unsigned char *fixed,double *u){
 unsigned mask=v->kind==3||v->kind==6?(c==6?63:7):v->kind==4?7:1u<<b->axis;
 for(size_t i=0;i<n;i++)if(selected[i]){LabVec3 move={b->x,b->y,b->z};if(v->kind==6)move=lab_add(move,lab_cross((LabVec3){b->rx,b->ry,b->rz},lab_sub(nodes[i],(LabVec3){v->ox,v->oy,v->oz})));double values[6]={move.x,move.y,move.z,b->rx,b->ry,b->rz};for(unsigned j=0;j<c;j++)if(mask&(1u<<j)){size_t k=c*i+j;if(fixed[k]&&fabs(u[k]-values[j])>1e-14)return lab_result(LAB_CONFLICT,b->id,"SUPPORT_TRANSFER_INVALID: conflicting prescribed motion");fixed[k]=1;u[k]=values[j];}}
 return lab_result(LAB_OK,b->id,"engineering support applied");
}
/* Nonlinear shell rotational reactions are conjugate to total rotation-vector
   coordinates. Spatial equilibrium uses J_l(theta)^(-T) Q and current arms. */
static LabResultant current_resultant(const LabStructuralResult *r,const double *values,const unsigned char *selected,LabVec3 reference){
 if(!r->nonlinear||!r->reduced)return lab_resultant(lab_structural_nodes(r),lab_structural_node_count(r),lab_structural_components(r),values,selected,reference);
 LabResultant sum={0};for(size_t i=0;i<lab_structural_node_count(r);i++)if(!selected||selected[i]){
  const double *u=r->displacement+6*i,*v=values+6*i;
  LabVec3 point=lab_add(r->reduced->mesh.nodes[i],(LabVec3){u[0],u[1],u[2]}),force={v[0],v[1],v[2]};
  LabVec3 moment=lab_nonlinear_shell_spatial_moment((LabVec3){u[3],u[4],u[5]},(LabVec3){v[3],v[4],v[5]});
  sum.force=lab_add(sum.force,force);sum.moment=lab_add(sum.moment,lab_add(moment,lab_cross(lab_sub(point,reference),force)));
 }
 return sum;
}
LabResult lab_boundary_inspect(const LabStructuralResult *r,LabId id,LabBoundaryEvidence *out){
 if(!r||!out)return lab_result(LAB_INVALID,id,"boundary result required");
 const LabProject *p=lab_project(r->definition);const LabStructuralBoundary *b=lab_structural_boundary(p,id);if(!b)return lab_result(LAB_NOT_FOUND,id,"boundary definition missing");size_t n=lab_structural_node_count(r);unsigned c=lab_structural_components(r);unsigned char *selected=calloc(n,1);if(!selected)return lab_result(LAB_OOM,id,"boundary inspection");LabResult st=lab_boundary_select(r,b->source,selected);LabBoundaryEvidence e={0};
 if(!st.code||lab_structural_load(p,b->source)){const LabStructuralLoad *l=lab_structural_load(p,b->source);if(l){double *f=calloc(n*c,sizeof(double));if(!f)st=lab_result(LAB_OOM,id,"load inspection");else{st=lab_boundary_load(r,l,b,f,&e);free(f);}}else{for(size_t i=0;i<n;i++)e.nodes+=selected[i]!=0;const LabStructuralBC *bc=lab_structural_bc(p,b->source);unsigned mask=b->kind==3||b->kind==6?(c==6?63:7):b->kind==4?7:1u<<bc->axis;double *component=calloc(n*c,sizeof(double));if(!component)st=lab_result(LAB_OOM,id,"reaction components");else{for(size_t i=0;i<n;i++)if(selected[i])for(unsigned k=0;k<c;k++)if(mask&(1u<<k))component[c*i+k]=r->reaction[c*i+k];e.reaction=current_resultant(r,component,selected,(LabVec3){b->ox,b->oy,b->oz});free(component);}}}
 if(!st.code){LabVec3 reference={b->ox,b->oy,b->oz};if(r->nonlinear&&r->reduced&&lab_structural_load(p,b->source))e.reaction=current_resultant(r,r->reaction,selected,reference);LabResultant applied=current_resultant(r,r->force,NULL,reference),reaction=current_resultant(r,r->reaction,NULL,reference);e.equilibrium_force=norm(lab_add(applied.force,reaction.force))/fmax(norm(applied.force),1);e.equilibrium_moment=norm(lab_add(applied.moment,reaction.moment))/fmax(norm(applied.moment),1);}
 free(selected);if(!st.code)*out=e;return st;
}
/* Selection-derived box plus physical reach: provenance is required, never mesh edges.
   A disjoint patch uses its actual selected-node bounds. Overlap remains local (support first). */
/* Native parametric sharp re-entrant corners, not a mesh-distance guess.
   This is provenance classification only: it never establishes a singularity or waives a gate. */
static bool geometric_notch(const LabStructuralResult *r,LabId region,LabVec3 point){
 if(r->reduced&&r->reduced->mesh.representation==1)return false;
 const LabProject *p=lab_project(r->definition);
 for(size_t i=0;i<lab_structural_region_count(p);i++){
  const LabStructuralRegion *v=lab_structural_region_at(p,i);if(v->study!=r->study||(region&&v->id!=region))continue;
  const LabStructuralIdealization *d=lab_region_idealization(p,v->id);
  if(!d)for(size_t j=0;j<lab_structural_submodel_count(p);j++){const LabStructuralSubmodel *sub=lab_structural_submodel_at(p,j);if(sub->region==v->id)d=lab_region_idealization(p,sub->global_region);}
  if(!d)continue;
  const LabStructuralSection *section=lab_structural_section(p,d->section);LabSectionProperties props;double dim[4],length;LabVec3 f[3];if(!section||!section->family||lab_structural_section_evaluate(p,section->id,&props,dim).code||lab_idealization_length(p,d,&length).code||lab_element_frame((LabVec3){d->ax,d->ay,d->az},(LabVec3){d->yx,d->yy,d->yz},f).code)continue;
  LabVec3 q=lab_sub(point,(LabVec3){d->ox,d->oy,d->oz});double x=lab_dot(q,f[0]),y=lab_dot(q,f[1]),z=lab_dot(q,f[2]),reach=.75*fmax(dim[2],dim[3]);if(x<0||x>length)continue;
  double corner_y=section->family==1?dim[0]/2-dim[2]:section->family==2?dim[2]/2:dim[2]-dim[0]/2;
  double dy=section->family==3?fabs(y-corner_y):fabs(fabs(y)-corner_y),dz=fabs(fabs(z)-(dim[1]/2-dim[3]));if(hypot(dy,dz)<=reach)return true;
 }return false;
}
/* A transfer-adjacent hotspot is owned by a tetrahedron with an actual
   node on an interior submodel cut. This is topology + definition provenance,
   not a distance exclusion band. Its raw peak and convergence gate remain. */
static bool transfer_face_owner(const LabStructuralResult *r,LabId region,LabVec3 point,LabId *source){
 if(!r->submodel||r->reduced)return false;
 const LabProject *p=lab_project(r->definition);const LabStructuralSubmodel *sub=lab_submodel_for_study(p,r->study);
 const LabStructuralIdealization *d=sub?lab_region_idealization(p,sub->global_region):NULL;if(!d)return false;
 LabVec3 frame[3];double length;if(lab_element_frame((LabVec3){d->ax,d->ay,d->az},(LabVec3){d->yx,d->yy,d->yz},frame).code||lab_idealization_length(p,d,&length).code)return false;
 LabVec3 origin={d->ox,d->oy,d->oz};double cuts[2]={sub->begin*length,sub->end*length};
 for(size_t i=0;i<r->mesh.element_count;i++){
  const LabFemTet *tet=r->mesh.elements+i;if(region&&tet->region!=region)continue;LabVec3 v[4];for(unsigned k=0;k<4;k++)v[k]=r->mesh.nodes[tet->node[k]];
  bool face=false;for(unsigned cut=0;cut<2;cut++)if(cut?sub->end<1:sub->begin>0){unsigned on=0;for(unsigned k=0;k<4;k++)on+=fabs(lab_dot(lab_sub(v[k],origin),frame[0])-cuts[cut])<=sub->mapping_tolerance;face=face||on>0;}
  if(!face)continue;
  LabVec3 a=lab_sub(v[1],v[0]),b=lab_sub(v[2],v[0]),c=lab_sub(v[3],v[0]),q=lab_sub(point,v[0]);double det=lab_dot(a,lab_cross(b,c));if(!(det>0))continue;
  double bary[4];bary[1]=lab_dot(q,lab_cross(b,c))/det;bary[2]=lab_dot(a,lab_cross(q,c))/det;bary[3]=lab_dot(a,lab_cross(b,q))/det;bary[0]=1-bary[1]-bary[2]-bary[3];bool inside=true;for(unsigned k=0;k<4;k++)inside=inside&&bary[k]>=-1e-9&&bary[k]<=1+1e-9;
  if(inside){if(source)*source=sub->id;return true;}
 }
 return false;
}
/* True when the point lies in a tetrahedron that carries a node of the artificial boundary of a submodel (its stress is a transfer artifact). */
bool lab_boundary_cut_owner(const LabStructuralResult *r,LabId region,LabVec3 point){return transfer_face_owner(r,region,point,NULL);}
LabHotspotClass lab_boundary_classify(const LabStructuralResult *r,LabId region,LabVec3 point,LabId *source){
 if(source)*source=0;
 if(transfer_face_owner(r,region,point,source))return LAB_HOTSPOT_CUT;
 const LabProject *p=lab_project(r->definition);if(!lab_structural_boundary_count(p))return geometric_notch(r,region,point)?LAB_HOTSPOT_NOTCH:LAB_HOTSPOT_UNCLASSIFIED;size_t n=lab_structural_node_count(r);unsigned char *selected=calloc(n,1);if(!selected)return LAB_HOTSPOT_UNCLASSIFIED;LabHotspotClass cls=LAB_HOTSPOT_UNCLASSIFIED;bool declared=false;
 for(size_t i=0;i<lab_structural_boundary_count(p);i++){const LabStructuralBoundary *b=lab_structural_boundary_at(p,i);LabStructuralLoad l=selection(p,b->source);if(l.study!=r->study||(region&&l.region!=region))continue;declared=true;bool box=l.selector==4&&b->kind<3;if(!box&&lab_boundary_select(r,b->source,selected).code)continue;LabVec3 lo={INFINITY,INFINITY,INFINITY},hi={-INFINITY,-INFINITY,-INFINITY};const LabVec3 *nodes=lab_structural_nodes(r);for(size_t j=0;!box&&j<n;j++)if(selected[j]){LabVec3 q=nodes[j];lo.x=fmin(lo.x,q.x);lo.y=fmin(lo.y,q.y);lo.z=fmin(lo.z,q.z);hi.x=fmax(hi.x,q.x);hi.y=fmax(hi.y,q.y);hi.z=fmax(hi.z,q.z);}
  if(box){lo=(LabVec3){l.px-l.hx,l.py-l.hy,l.pz-l.hz};hi=(LabVec3){l.px+l.hx,l.py+l.hy,l.pz+l.hz};}
  if(point.x>=lo.x-b->zone&&point.x<=hi.x+b->zone&&point.y>=lo.y-b->zone&&point.y<=hi.y+b->zone&&point.z>=lo.z-b->zone&&point.z<=hi.z+b->zone){cls=b->kind>=3?LAB_HOTSPOT_SUPPORT:LAB_HOTSPOT_LOAD;if(source)*source=b->source;if(cls==LAB_HOTSPOT_SUPPORT)break;}
 }free(selected);if(cls==LAB_HOTSPOT_UNCLASSIFIED&&geometric_notch(r,region,point))return LAB_HOTSPOT_NOTCH;return cls==LAB_HOTSPOT_UNCLASSIFIED&&declared?LAB_HOTSPOT_GLOBAL:cls;
}
LabResult lab_boundary_mode_participation(const LabStructuralResult *r,unsigned mode,double *load,double *support,double *structural){
 if(!r||mode>=r->mode_count||!r->modes)return lab_result(LAB_INVALID,0,"mode result required");
 size_t n=lab_structural_node_count(r);unsigned c=lab_structural_components(r);const double *u=r->modes+mode*n*c;LabSum total={0,0},l={0,0},s={0,0};const LabProject *p=lab_project(r->definition);
 /* Tag each node once per boundary; avoid repeating selector work for every node. */
 unsigned char *tag=calloc(n,1),*selected=calloc(n,1);if(!tag||!selected){free(tag);free(selected);return lab_result(LAB_OOM,0,"mode region tags");}
 bool declared=false;const LabVec3 *nodes=lab_structural_nodes(r);
 for(size_t k=0;k<lab_structural_boundary_count(p);k++){const LabStructuralBoundary *b=lab_structural_boundary_at(p,k);LabStructuralLoad def=selection(p,b->source);if(def.study!=r->study)continue;declared=true;LabResult st=lab_boundary_select(r,b->source,selected);if(st.code){free(tag);free(selected);return st;}
  double lo[3]={INFINITY,INFINITY,INFINITY},hi[3]={-INFINITY,-INFINITY,-INFINITY};for(size_t j=0;j<n;j++)if(selected[j]){double q[3]={nodes[j].x,nodes[j].y,nodes[j].z};for(unsigned z=0;z<3;z++){lo[z]=fmin(lo[z],q[z]);hi[z]=fmax(hi[z],q[z]);}}
  for(size_t j=0;j<n;j++){double q[3]={nodes[j].x,nodes[j].y,nodes[j].z};bool inside=true;for(unsigned z=0;z<3;z++)inside=inside&&q[z]>=lo[z]-b->zone&&q[z]<=hi[z]+b->zone;if(inside&&(b->kind>=3||!tag[j]))tag[j]=b->kind>=3?2:1;}
 }
 for(size_t j=0;j<n;j++){double a=0;for(unsigned z=0;z<3;z++)a+=u[c*j+z]*u[c*j+z];a*=r->mass[c*j];lab_sum_add(&total,a);if(tag[j]==1)lab_sum_add(&l,a);else if(tag[j]==2)lab_sum_add(&s,a);}
 free(tag);free(selected);if(!declared||!(lab_sum_value(&total)>0))return lab_result(LAB_INVALID,0,"mode regions or translational modal norm unavailable");*load=lab_sum_ratio(&l,&total);*support=lab_sum_ratio(&s,&total);*structural=1-*load-*support;return lab_result(LAB_OK,0,"mass-weighted translational modal norm fractions; not strain energy");
}

LabResult lab_boundary_zones(const LabStructuralResult *r,LabBoundaryZone *zones,size_t capacity,size_t *count){
 const LabProject *p=lab_project(r->definition);size_t n=lab_structural_node_count(r);unsigned char *selected=calloc(n,1);if(!selected)return lab_result(LAB_OOM,0,"zone selection");*count=0;const LabVec3 *nodes=lab_structural_nodes(r);
 for(size_t k=0;k<lab_structural_boundary_count(p);k++){const LabStructuralBoundary *b=lab_structural_boundary_at(p,k);LabStructuralLoad l=selection(p,b->source);if(l.study!=r->study)continue;if(*count==capacity){free(selected);return lab_result(LAB_LIMIT,0,"zone capacity");}bool box=l.selector==4&&b->kind<3;LabResult st=box?lab_result(LAB_OK,0,"box region"):lab_boundary_select(r,b->source,selected);if(st.code){free(selected);return st;}LabBoundaryZone z={.region=l.region,.source=b->source,.support=b->kind>=3,.lo={INFINITY,INFINITY,INFINITY},.hi={-INFINITY,-INFINITY,-INFINITY}};
  if(box){double center[3]={l.px,l.py,l.pz},half[3]={l.hx,l.hy,l.hz};for(unsigned j=0;j<3;j++){z.lo[j]=center[j]-half[j];z.hi[j]=center[j]+half[j];}}else for(size_t i=0;i<n;i++)if(selected[i]){double q[3]={nodes[i].x,nodes[i].y,nodes[i].z};for(unsigned j=0;j<3;j++){z.lo[j]=fmin(z.lo[j],q[j]);z.hi[j]=fmax(z.hi[j],q[j]);}}
  for(unsigned j=0;j<3;j++){z.lo[j]-=b->zone;z.hi[j]+=b->zone;}zones[(*count)++]=z;
 }free(selected);return lab_result(LAB_OK,r->study,"explicit source-derived engineering zones");
}
unsigned lab_boundary_zone_at(const LabBoundaryZone *zones,size_t n,LabId region,LabVec3 point){
 unsigned tag=0;double q[3]={point.x,point.y,point.z};for(size_t i=0;i<n;i++){const LabBoundaryZone *z=zones+i;if(region&&z->region!=region)continue;bool inside=true;for(unsigned j=0;j<3;j++)inside=inside&&q[j]>=z->lo[j]&&q[j]<=z->hi[j];if(inside){if(z->support)return 2;tag=1;}}return tag;
}
double lab_boundary_rigid_residual(const LabVec3 *points,const double *weights,const double *u,size_t n){
 double w=0;LabVec3 center={0},mean={0};for(size_t i=0;i<n;i++){w+=weights[i];center=lab_add(center,lab_mul(points[i],weights[i]));mean=lab_add(mean,lab_mul((LabVec3){u[3*i],u[3*i+1],u[3*i+2]},weights[i]));}if(!(w>0))return 0;center=lab_mul(center,1/w);mean=lab_mul(mean,1/w);double J[3][3]={{0}};LabVec3 torque={0};
 for(size_t i=0;i<n;i++){LabVec3 d=lab_sub(points[i],center),v=lab_sub((LabVec3){u[3*i],u[3*i+1],u[3*i+2]},mean);double a[3]={d.x,d.y,d.z};torque=lab_add(torque,lab_mul(lab_cross(d,v),weights[i]));for(unsigned j=0;j<3;j++)for(unsigned k=0;k<3;k++)J[j][k]+=weights[i]*((j==k?lab_dot(d,d):0)-a[j]*a[k]);}
 LabVec3 theta={0};if(!inertia_solve(J,torque,&theta,NULL))return NAN;LabSum total={0,0},error={0,0};for(size_t i=0;i<n;i++){LabVec3 v={u[3*i],u[3*i+1],u[3*i+2]},res=lab_sub(v,lab_add(mean,lab_cross(theta,lab_sub(points[i],center))));lab_sum_add(&total,weights[i]*lab_dot(v,v));lab_sum_add(&error,weights[i]*lab_dot(res,res));}return lab_sum_value(&total)>0?fmin(1,fmax(0,lab_sum_ratio(&error,&total))):0;
}
