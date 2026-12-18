#include "lab/job.h"
#include "lab/idealization.h"
#include "reduced_internal.h"
#include "nonlinear_internal.h"
#include "sparse.h"
#include "modal.h"
#include "dynamics.h"
#include "workspace.h"
#include "internal.h"
#include "lab/boundary.h"
#include "lab/submodel.h"
#include "lab/platform.h"
#include <math.h>
#include <stdlib.h>
#include <string.h>

static size_t select_nodes(const LabProject *p,const LabReducedMesh *m,unsigned char *selected,LabId region,unsigned selector,unsigned role,unsigned side,unsigned axis,double coordinate,double tolerance,double px,double py,double pz,double hx,double hy,double hz){
 memset(selected,0,m->node_count);const LabStructuralIdealization *d=lab_region_idealization(p,region);if(!d)return 0;
 LabVec3 f[3];double length;if(lab_element_frame((LabVec3){d->ax,d->ay,d->az},(LabVec3){d->yx,d->yy,d->yz},f).code||lab_idealization_length(p,d,&length).code)return 0;
 for(size_t i=0;i<m->element_count;i++){
  const LabReducedElement *e=m->elements+i;if(e->region!=region)continue;
  for(unsigned j=0;j<e->count;j++){
   LabVec3 q=m->nodes[e->node[j]];double position[3]={q.x,q.y,q.z};bool match=selector==2;
   if(selector==1)match=fabs(position[axis]-coordinate)<=tolerance;
   if(selector==3)match=hypot(hypot(q.x-px,q.y-py),q.z-pz)<=tolerance;
   if(selector==0){double x=lab_dot(lab_sub(q,(LabVec3){d->ox,d->oy,d->oz}),f[0]);match=role<2?fabs(x-(role?length:0))<=tolerance:e->wall==side;}
   if(selector==4){
    if(m->representation==1){
     /* A beam node stands for its whole section: only the span station is tested against the box. */
     double lo=INFINITY,hi=-INFINITY;for(unsigned c=0;c<8;c++){LabVec3 corner={px+(c&1?hx:-hx),py+(c&2?hy:-hy),pz+(c&4?hz:-hz)};double a=lab_dot(lab_sub(corner,(LabVec3){d->ox,d->oy,d->oz}),f[0]);lo=fmin(lo,a);hi=fmax(hi,a);}
     double x=lab_dot(lab_sub(q,(LabVec3){d->ox,d->oy,d->oz}),f[0]);match=x>=lo-1e-9&&x<=hi+1e-9;
    }else match=fabs(q.x-px)<=hx+1e-9&&fabs(q.y-py)<=hy+1e-9&&fabs(q.z-pz)<=hz+1e-9;
   }
   if(match)selected[e->node[j]]=1;
  }
 }
 size_t count=0;for(size_t i=0;i<m->node_count;i++)count+=selected[i]!=0;return selector==3&&count>1?SIZE_MAX:count;
}
static LabResult local_element(const LabProject *p,const LabReducedMesh *mesh,const LabReducedElement *e,double *k,double *mass,LabSectionProperties *section){
 const LabStructuralRegion *region=lab_structural_region(p,e->region);const LabStructuralMaterial *mat=lab_structural_material(p,region->material);double rho=lab_material(p,mat->material)->density;
 if(mesh->representation==1){LabResult r=lab_structural_section_evaluate(p,lab_region_idealization(p,e->region)->section,section,NULL);if(r.code)return r;return lab_beam_element(e->measure,section,mat->young,mat->poisson,rho,k,mass);}
 return lab_reduced_shell_element(mesh,e,mat->young,mat->poisson,rho,k,mass);
}
static void assemble(const LabReducedElement *e,const double *local,LabSparse *a){
 unsigned n=6*e->count;double global[576];if(e->count==2)lab_element_transform(e->count,e->frame,local,global);else memcpy(global,local,n*n*sizeof(double));
 for(unsigned i=0;i<n;i++)for(unsigned j=0;j<n;j++)lab_sparse_add(a,6*e->node[i/6]+i%6,6*e->node[j/6]+j%6,global[n*i+j]);
}
static LabResult boundary_conditions(const LabProject *p,const LabStructuralStudy *s,LabStructuralResult *r,unsigned char *fixed,unsigned char *selected){
 LabReducedMesh *m=&r->reduced->mesh;
 for(size_t i=0;i<lab_structural_bc_count(p);i++){
  const LabStructuralBC *bc=lab_structural_bc_at(p,i);if(bc->study!=s->id)continue;
  if(bc->generator||bc->element)return lab_result(LAB_MESH_UNSUPPORTED,bc->id,"reduced models select region end/wall or construction plane/point, not solid CAD facets");
  size_t count=select_nodes(p,m,selected,bc->region,bc->selector,bc->role,bc->side,bc->axis,bc->coordinate,bc->tolerance,bc->px,bc->py,bc->pz,bc->hx,bc->hy,bc->hz);
  if(!count||count==SIZE_MAX)return lab_result(count?LAB_REFERENCE_AMBIGUOUS:LAB_REFERENCE_MISSING,bc->id,"reduced support selection is empty or ambiguous");
  const LabStructuralBoundary *boundary=lab_boundary_for_source(p,bc->id);
  if(boundary){if(s->type==2&&boundary->kind==6&&(bc->rx!=0||bc->ry!=0||bc->rz!=0))return lab_result(LAB_UNSUPPORTED_NONLINEAR_COMBINATION,bc->id,"nonlinear remote support rotation requires finite reference-point kinematics");LabResult st=lab_boundary_support(boundary,bc,m->nodes,m->node_count,6,selected,fixed,r->displacement);if(st.code)return st;continue;}
  double values[6]={bc->x,bc->y,bc->z,bc->rx,bc->ry,bc->rz};
  for(size_t j=0;j<m->node_count;j++)if(selected[j])for(unsigned c=0;c<6;c++)if(bc->mask&(1u<<c)){
   size_t row=6*j+c;if(fixed[row]&&r->displacement[row]!=values[c])return lab_result(LAB_CONFLICT,bc->id,"conflicting structural constraints");
   if((s->type==1||s->type==3||s->type==4)&&values[c]!=0)return lab_result(LAB_INVALID,bc->id,"eigen and transient analyses require homogeneous supports; preload by reference force");
   fixed[row]=1;r->displacement[row]=values[c];
  }
 }
 if(s->type==1||s->type==3||s->type==4)for(size_t i=0;i<6*m->node_count;i++)if(fixed[i]&&r->displacement[i]!=0)return lab_result(LAB_INVALID,s->id,"eigen and transient analyses require homogeneous supports");
 return fem_check_supports(m->node_count,m->nodes,m->element_count,m->representation==1?2:4,m->elements,sizeof *m->elements,6,fixed);
}
typedef struct {uint32_t a,b;LabVec3 oa,ob;} LoadEdge;
static int compare_edge(const void *a,const void *b){const LoadEdge *x=a,*y=b;if(x->a!=y->a)return x->a<y->a?-1:1;return x->b<y->b?-1:x->b>y->b;}
static LabResult shell_edge_load(const LabReducedMesh *m,LabId region,const unsigned char *selected,const double force_in[3],double *rhs,bool resultant){
 LoadEdge *edges=malloc(4*m->element_count*sizeof *edges);if(!edges)return lab_result(LAB_OOM,region,"shell edge load topology");size_t count=0,matched=0;
 for(size_t i=0;i<m->element_count;i++){const LabReducedElement *e=m->elements+i;if(e->region!=region)continue;for(unsigned j=0;j<4;j++){uint32_t a=e->node[j],b=e->node[(j+1)%4];if(selected[a]&&selected[b])edges[count++]=(LoadEdge){a<b?a:b,a<b?b:a,e->offset[a<b?j:(j+1)%4],e->offset[a<b?(j+1)%4:j]};}}
 qsort(edges,count,sizeof *edges,compare_edge);
 /* A resultant (type 6) is spread uniformly over the selected free-edge length: q = F / sum(length). */
 double force[3]={force_in[0],force_in[1],force_in[2]};
 if(resultant){double total=0;for(size_t i=0;i<count;){size_t j=i+1;while(j<count&&!compare_edge(edges+i,edges+j))j++;if(j==i+1){LabVec3 d=lab_sub(lab_add(m->nodes[edges[i].a],edges[i].oa),lab_add(m->nodes[edges[i].b],edges[i].ob));total+=sqrt(lab_dot(d,d));}i=j;}
  if(!(total>0)){free(edges);return lab_result(LAB_REFERENCE_MISSING,region,"no selected shell boundary edge for resultant load");}for(unsigned c=0;c<3;c++)force[c]/=total;}
 for(size_t i=0;i<count;){size_t j=i+1;while(j<count&&!compare_edge(edges+i,edges+j))j++;if(j==i+1){LabVec3 d=lab_sub(lab_add(m->nodes[edges[i].a],edges[i].oa),lab_add(m->nodes[edges[i].b],edges[i].ob));double length=sqrt(lab_dot(d,d));for(unsigned c=0;c<3;c++){rhs[6*edges[i].a+c]+=force[c]*length/2;rhs[6*edges[i].b+c]+=force[c]*length/2;}LabVec3 f=lab_mul((LabVec3){force[0],force[1],force[2]},length/2),ma=lab_cross(edges[i].oa,f),mb=lab_cross(edges[i].ob,f);double va[3]={ma.x,ma.y,ma.z},vb[3]={mb.x,mb.y,mb.z};for(unsigned c=0;c<3;c++){rhs[6*edges[i].a+3+c]+=va[c];rhs[6*edges[i].b+3+c]+=vb[c];}matched++;}i=j;}
 free(edges);return lab_result(matched?LAB_OK:LAB_REFERENCE_MISSING,region,matched?"consistent boundary line load":"no selected shell boundary edge");
}
static LabResult loads(const LabProject *p,const LabStructuralStudy *s,LabStructuralResult *r,unsigned char *selected,double *element_load){
 LabReducedMesh *m=&r->reduced->mesh;
 for(size_t i=0;i<lab_structural_load_count(p);i++){
  const LabStructuralLoad *load=lab_structural_load_at(p,i);if(load->study!=s->id)continue;
  if(load->generator||load->element)return lab_result(LAB_MESH_UNSUPPORTED,load->id,"reduced load requires idealization end/wall or construction selection");
  if((m->representation==1&&(load->type==1||load->type==2)))return lab_result(LAB_INVALID,load->id,"beam uses N/m line loads; shell uses Pa surface traction/pressure");
  const LabStructuralBoundary *boundary=lab_boundary_for_source(p,load->id);
  if(boundary){LabResult st=lab_boundary_load(r,load,boundary,r->force,NULL);if(st.code)return st;continue;}
  size_t count=select_nodes(p,m,selected,load->region,load->type==3?2:load->selector,load->role,load->side,load->axis,load->coordinate,load->tolerance,load->px,load->py,load->pz,load->hx,load->hy,load->hz);
  if(!count||count==SIZE_MAX)return lab_result(count?LAB_REFERENCE_AMBIGUOUS:LAB_REFERENCE_MISSING,load->id,"reduced load selection is empty or ambiguous");
  double v[3]={load->x,load->y,load->z};
  if(m->representation==2&&(load->type==5||load->type==6)){LabResult st=shell_edge_load(m,load->region,selected,v,r->force,load->type==6);if(st.code)return st;continue;}
  if(load->type==0||load->type==4||load->type==6){for(size_t j=0;j<m->node_count;j++)if(selected[j])for(unsigned c=0;c<3;c++)r->force[6*j+c+(load->type==4?3:0)]+=v[c]/count;continue;}
  size_t matched=0;
  for(size_t j=0;j<m->element_count;j++){
   const LabReducedElement *e=m->elements+j;if(e->region!=load->region)continue;bool all=true;for(unsigned a=0;a<e->count;a++)all=all&&selected[e->node[a]];if(!all)continue;matched++;
   const LabStructuralRegion *region=lab_structural_region(p,e->region);double density=lab_material(p,lab_structural_material(p,region->material)->material)->density;
   LabVec3 q={v[0],v[1],v[2]};
   if(load->type==2)q=lab_mul(e->frame[2],-load->pressure);
   if(load->type==3){double area=e->thickness;if(m->representation==1){LabSectionProperties section;LabResult st=lab_structural_section_evaluate(p,lab_region_idealization(p,e->region)->section,&section,NULL);if(st.code)return st;area=section.area;}q=lab_mul(q,density*area);}
   double force[3]={q.x,q.y,q.z};
   for(unsigned a=0;a<e->count;a++)for(unsigned c=0;c<3;c++){double f=force[c]*e->measure/e->count;r->force[6*e->node[a]+c]+=f;element_load[24*j+6*a+c]+=f;}
   if(m->representation==2)for(unsigned a=0;a<4;a++){LabVec3 moment=lab_cross(e->offset[a],lab_mul(q,e->measure/4));double mv[3]={moment.x,moment.y,moment.z};for(unsigned c=0;c<3;c++){r->force[6*e->node[a]+3+c]+=mv[c];element_load[24*j+6*a+3+c]+=mv[c];}}
   if(m->representation==1){LabVec3 moment=lab_mul(lab_cross(e->frame[0],q),e->measure*e->measure/12);double mv[3]={moment.x,moment.y,moment.z};for(unsigned a=0;a<2;a++)for(unsigned c=0;c<3;c++){double f=(a?-1:1)*mv[c];r->force[6*e->node[a]+3+c]+=f;element_load[24*j+6*a+3+c]+=f;}}
  }
  if(!matched)return lab_result(LAB_REFERENCE_MISSING,load->id,"distributed load requires complete beam segments or shell faces");
 }
 return lab_result(LAB_OK,s->id,"reduced structural loads assembled");
}
static LabResult recover(const LabProject *p,LabStructuralResult *r,const double *element_load,LabSparse *kg){
 LabReducedMesh *m=&r->reduced->mesh;
 for(size_t i=0;i<m->element_count;i++){
  const LabReducedElement *e=m->elements+i;LabReducedElementResult *result=r->reduced->elements+i;
  const LabStructuralMaterial *mat=lab_structural_material(p,lab_structural_region(p,e->region)->material);
  double global[24]={0},local[24]={0},geometric[576]={0};for(unsigned a=0;a<e->count;a++)memcpy(global+6*a,r->displacement+6*e->node[a],6*sizeof(double));
  lab_element_local_vector(e->count,e->frame,global,local);
  if(m->representation==1){
   double k[144],mass[144],applied[12];LabSectionProperties section;LabResult status=local_element(p,m,e,k,mass,&section);if(status.code)return status;lab_element_local_vector(2,e->frame,element_load+24*i,applied);
   for(unsigned a=0;a<12;a++){result->end_force[a]=-applied[a];for(unsigned b=0;b<12;b++)result->end_force[a]+=k[12*a+b]*local[b];}
   for(unsigned end=0;end<2;end++)for(unsigned y=0;y<2;y++)for(unsigned z=0;z<2;z++){
    const double *f=result->end_force+6*end;double sigma=f[0]/section.area+f[4]*(z?section.zmax:section.zmin)/section.iy-f[5]*(y?section.ymax:section.ymin)/section.iz;result->maximum_stress=fmax(result->maximum_stress,fabs(sigma));
   }
   if(kg)lab_beam_geometric(e->measure,.5*(result->end_force[6]-result->end_force[0]),geometric);
  }else{
   LabVec3 points[4];for(unsigned a=0;a<4;a++)points[a]=lab_reduced_point(m,e,a);lab_shell_offset_vector(e,global,global);
   LabResult status=lab_shell_recover(points,e->thickness,mat->young,mat->poisson,global,result,kg?geometric:NULL);if(status.code)return status;if(kg)lab_shell_offset_matrix(e,geometric);
  }
  r->diagnostics.maximum_stress=fmax(r->diagnostics.maximum_stress,result->maximum_stress);if(kg)assemble(e,geometric,kg);
 }
 return lab_result(LAB_OK,r->study,"beam actions/shell section resultants recovered");
}
static void hash_operator(uint64_t *key,const void *data,size_t size){const unsigned char *bytes=data;for(size_t i=0;i<size;i++){*key^=bytes[i];*key*=UINT64_C(1099511628211);}}
static LabResult operator_key(const LabProject *p,const LabReducedMesh *m,uint64_t *out){
 uint64_t key=UINT64_C(14695981039346656037);hash_operator(&key,"beam-shell-v1",13);hash_operator(&key,&m->representation,sizeof m->representation);hash_operator(&key,m->nodes,m->node_count*sizeof *m->nodes);
 for(size_t i=0;i<m->element_count;i++){
  const LabReducedElement *e=m->elements+i;const LabStructuralRegion *region=lab_structural_region(p,e->region);const LabStructuralMaterial *mat=lab_structural_material(p,region->material);
  double dimensions[4]={0};LabSectionProperties section;LabResult status=lab_structural_section_evaluate(p,lab_region_idealization(p,e->region)->section,&section,dimensions);if(status.code)return status;
  const LabStructuralSection *definition=lab_structural_section(p,lab_region_idealization(p,e->region)->section);double values[]={mat->young,mat->poisson,lab_material(p,mat->material)->density,e->thickness,region->temperature,mat->expansion,mat->reference_temperature};
  hash_operator(&key,&definition->family,sizeof definition->family);hash_operator(&key,dimensions,sizeof dimensions);hash_operator(&key,values,sizeof values);hash_operator(&key,&region->thermal_node,sizeof region->thermal_node);hash_operator(&key,e->node,e->count*sizeof(uint32_t));hash_operator(&key,e->frame,sizeof e->frame);hash_operator(&key,e->offset,sizeof e->offset);
 }
 *out=key?key:1;return lab_result(LAB_OK,0,"reduced operator identity");
}
/* Phase 24B-E: where a job worker is (no effect outside a job), and a stop that arrived between two stages. */
#define STAGE(phase) do{lab_progress_report(phase,0,1);if(cancel&&cancel(user)){status=lab_result(LAB_CANCELLED,study,"cancelled between the stages of a solve");goto done;}}while(0)
LabResult lab_reduced_solve(LabStructuralWorkspace *workspace,const LabProject *p,LabCadCache *cad,LabId study,LabComputeBackend backend,LabComputeCancel cancel,void *user,LabNonlinearProgress progress,void *progress_user,LabStructuralResult **out){
 *out=NULL;const LabStructuralStudy *s=lab_structural_study(p,study);
 if(s->type!=0)workspace=NULL;
 LabStructuralResult *r=calloc(1,sizeof *r);if(!r)return lab_result(LAB_OOM,study,"reduced structural result");
 r->study=study;r->revision=p->revision;r->diagnostics.warnings=16;r->memory_budget_bytes=lab_structural_memory_budget(NULL);r->reduced=calloc(1,sizeof *r->reduced);
 LabSparse local_k={0},mass={0},kg={0},*k=workspace?&workspace->stiffness:&local_k;LabSparseExecution local_execution={0},*execution=workspace?&workspace->execution:&local_execution;unsigned char *fixed=NULL,*selected=NULL;double *rhs=NULL,*element_load=NULL;LabResult status=lab_result(LAB_OOM,study,"reduced structural buffers");
 if(!r->reduced)goto done;
 LabReducedMesh *m=&r->reduced->mesh;double start=lab_monotonic_seconds();
 STAGE(LAB_PHASE_MESH);
 status=lab_reduced_mesh(p,cad,study,m);if(status.code)goto done;r->diagnostics.mesh_seconds=lab_monotonic_seconds()-start;start=lab_monotonic_seconds();
 r->diagnostics.warnings|=lab_beam_section_warning(p,cad,study);
 size_t n=6*m->node_count;r->diagnostics.dofs=n;r->reduced->warnings=1;
 for(size_t i=0;i<lab_structural_region_count(p);i++){
  const LabStructuralRegion *region=lab_structural_region_at(p,i);if(region->study!=study)continue;
  const LabStructuralIdealization *d=lab_region_idealization(p,region->id);double length,dimensions[4];LabSectionProperties properties;
  status=lab_idealization_length(p,d,&length);if(status.code)goto done;status=lab_structural_section_evaluate(p,d->section,&properties,dimensions);if(status.code)goto done;
  double ratio=length/fmax(dimensions[0],dimensions[1]);r->reduced->slenderness=r->reduced->slenderness?fmin(r->reduced->slenderness,ratio):ratio;
  if(m->representation==1&&ratio<10)r->reduced->warnings|=2;
  if(lab_structural_section(p,d->section)->family==3)r->reduced->warnings|=4;
 }

 r->definition=lab_editor_create();if(!r->definition||!lab_project_clone(&r->definition->project,p)){status=lab_result(LAB_OOM,study,"frozen structural definition");goto done;}
 r->displacement=calloc(n,sizeof(double));r->reaction=calloc(n,sizeof(double));r->force=calloc(n,sizeof(double));r->mass=calloc(n,sizeof(double));r->reduced->elements=calloc(m->element_count,sizeof *r->reduced->elements);fixed=calloc(n,1);selected=calloc(m->node_count,1);rhs=calloc(n,sizeof(double));element_load=calloc(24*m->element_count,sizeof(double));
 if(!r->displacement||!r->reaction||!r->force||!r->mass||!r->reduced->elements||!fixed||!selected||!rhs||!element_load){status=lab_result(LAB_OOM,study,"reduced solve workspace");goto done;}
 uint64_t key=0;if(workspace){status=operator_key(p,m,&key);if(status.code)goto done;}bool reused=false;bool assembly_reused=workspace&&workspace->assembly_key==key&&workspace->mass;
 if(assembly_reused){memcpy(r->mass,workspace->mass,n*sizeof(double));r->diagnostics.mass=workspace->total_mass;}else{
 if(workspace)lab_structural_workspace_reset(workspace);
 status=fem_sparse_connectivity(m->node_count,m->element_count,m->representation==1?2:4,m->elements,sizeof *m->elements,6,k);if(status.code)goto done;
 if(s->type==1||s->type==4){status=fem_sparse_connectivity(m->node_count,m->element_count,m->representation==1?2:4,m->elements,sizeof *m->elements,6,&mass);if(status.code)goto done;}
 for(size_t i=0;i<m->element_count;i++){
  if(cancel&&cancel(user)){status=lab_result(LAB_CANCELLED,study,"structural assembly cancelled");goto done;}
  if((i&63)==0)lab_progress_report(LAB_PHASE_ASSEMBLE,(double)i,(double)m->element_count);
  const LabReducedElement *e=m->elements+i;const LabStructuralRegion *region=lab_structural_region(p,e->region);const LabStructuralMaterial *mat=lab_structural_material(p,region->material);double rho=lab_material(p,mat->material)->density;
  if(region->thermal_node||mat->expansion*(region->temperature-mat->reference_temperature)!=0){status=lab_result(LAB_MESH_UNSUPPORTED,region->id,"beam/shell thermal loading is not yet supported; select solid thermoelastic analysis");goto done;}
  if(s->type==2)for(unsigned a=0;a<e->count;a++)if(lab_dot(e->offset[a],e->offset[a])>0){status=lab_result(LAB_UNSUPPORTED_NONLINEAR_COMBINATION,study,"nonlinear shell v1 excludes offset junctions pending finite-rotation load-couple validation");goto done;}
  double ke[576],me[576];LabSectionProperties section={0};status=local_element(p,m,e,ke,me,&section);if(status.code)goto done;assemble(e,ke,k);if(mass.n)assemble(e,me,&mass);
  double total=rho*e->measure*(m->representation==1?section.area:e->thickness);r->diagnostics.mass+=total;
  for(unsigned a=0;a<e->count;a++)for(unsigned c=0;c<3;c++)r->mass[6*e->node[a]+c]+=total/e->count;
 }
 for(size_t i=0;i<n;i++)for(size_t j=k->row[i];j<k->row[i+1];j++)if(k->col[j]==i)k->diagonal[i]=k->value[j];
 if(workspace){workspace->mass=malloc(n*sizeof(double));if(!workspace->mass){status=lab_result(LAB_OOM,study,"reduced assembly snapshot");goto done;}memcpy(workspace->mass,r->mass,n*sizeof(double));workspace->total_mass=r->diagnostics.mass;workspace->assembly_key=key;}
 }
 status=boundary_conditions(p,s,r,fixed,selected);if(status.code)goto done;
 status=loads(p,s,r,selected,element_load);if(status.code)goto done;
 for(size_t i=0;i<n;i++){r->diagnostics.constrained+=fixed[i]!=0;rhs[i]=r->force[i];if(!fixed[i])for(size_t j=k->row[i];j<k->row[i+1];j++)if(fixed[k->col[j]])rhs[i]-=k->value[j]*r->displacement[k->col[j]];}
 r->diagnostics.assembly_seconds=lab_monotonic_seconds()-start;start=lab_monotonic_seconds();
 STAGE(LAB_PHASE_SOLVE);
 if(s->type==2){
  if(backend==LAB_COMPUTE_CUDA){status=lab_result(LAB_GPU_UNSUPPORTED_OPERATION,study,"nonlinear shell tangent uses the CPU skyline LDLT (or MINRES+IC(0)); the CUDA SPD solver is not applicable");goto done;}
  for(size_t node=0;node<m->node_count;node++)for(unsigned c=3;c<6;c++)if(r->force[6*node+c]!=0){status=lab_result(LAB_UNSUPPORTED_NONLINEAR_COMBINATION,study,"nonlinear shell v1 requires force loads; spatial applied couples need work-conjugate finite-rotation loading");goto done;}
  status=lab_nonlinear_run(p,r,fixed,k,cancel,user,progress,progress_user);if(status.code)goto done;
  execution->stats=r->compute;goto measured;
 }

 /* Measured shell crossover: 56k DOF ~1.2x and 265k ~7.8x on GB10.
    Beam and small shell systems remain CPU; do not use the T10 density heuristic. */
 /* Phase 19 clean measurements on GB10 (nothing else on the device): shell modal/buckling 1.5-1.8x faster on CUDA from
    8.5k DOFs (8.6k: 6.3 -> 4.2 s, 31k: 24.6 -> 14.7 s, 125k: 146 -> 86 s). Beams and small shells stay on the CPU. */
 /* Phase 25B: AUTO solves on the CPU when the direct Cholesky applies (AUTO policy, 1000 DOFs or more); the device keeps explicit requests. */
 if(backend==LAB_COMPUTE_AUTO&&s->preconditioner==LAB_SPD_AUTO&&n>=1000)backend=LAB_COMPUTE_CPU;
 if(backend==LAB_COMPUTE_AUTO)backend=m->representation==2?lab_compute_select(backend,LAB_COMPUTE_WORK_STRUCTURAL,s->type==0||n>=8000?(s->type==0?n:50000):0):LAB_COMPUTE_CPU;
 reused=workspace&&workspace->fixed&&workspace->backend==backend&&workspace->policy==s->preconditioner&&!memcmp(workspace->fixed,fixed,n);
 if(!reused){
 lab_sparse_execution_free(execution);free(k->factor);k->factor=NULL;
 status=lab_sparse_execution_init(execution,k,fixed,backend);if(status.code)goto done;execution->factor_limit=lab_structural_factor_limit(n,k->nnz);execution->direct_bytes=lab_structural_solver_bytes(n,k->nnz);execution->cancel=cancel;execution->cancel_user=user;
 status=s->type==4?lab_result(LAB_OK,study,"transient: the dynamic solve factors K_eff"):lab_sparse_execution_strategy(execution,s->preconditioner);if(status.code)goto done;
 if(workspace){free(workspace->fixed);workspace->fixed=malloc(n);if(!workspace->fixed){status=lab_result(LAB_OOM,study,"reduced support snapshot");goto done;}memcpy(workspace->fixed,fixed,n);workspace->backend=backend;workspace->policy=s->preconditioner;execution->fixed=workspace->fixed;}
 }
 execution->cancel=cancel;execution->cancel_user=user;
 LabStructuralDynamic dynamic=lab_structural_dynamic_for(p,study);
 if(s->type==1)status=lab_modal_solve(r,k,&mass,fixed,s,execution);
 else if(s->type==4)status=lab_dynamic_solve(r,k,&mass,NULL,fixed,rhs,s,&dynamic,6,cancel,user);
 else status=lab_sparse_execution_solve(execution,rhs,r->displacement,s->tolerance,s->iterations,&r->diagnostics.iterations,&r->diagnostics.residual);
 if(status.code)goto done;
 r->diagnostics.linear_seconds=lab_monotonic_seconds()-start;
 double recovery_start=lab_monotonic_seconds();
 if(s->type!=1){
  lab_sparse_multiply_precise(k,r->displacement,r->reaction,NULL);double free_error=0,load_norm=0;
  for(size_t i=0;i<n;i++){r->diagnostics.strain_energy+=.5*r->displacement[i]*r->reaction[i];r->reaction[i]-=r->force[i];r->diagnostics.external_work+=r->displacement[i]*(r->force[i]+(fixed[i]?r->reaction[i]:0));if(!fixed[i]){free_error+=r->reaction[i]*r->reaction[i];load_norm+=rhs[i]*rhs[i];}}
  r->diagnostics.equilibrium=sqrt(free_error/fmax(load_norm,1e-100));
  if(s->type==3){status=fem_sparse_connectivity(m->node_count,m->element_count,m->representation==1?2:4,m->elements,sizeof *m->elements,6,&kg);if(status.code)goto done;}
  status=recover(p,r,element_load,kg.n?&kg:NULL);if(status.code)goto done;
  for(size_t i=0;i<m->node_count;i++){const double *u=r->displacement+6*i;r->diagnostics.maximum_displacement=fmax(r->diagnostics.maximum_displacement,hypot(hypot(u[0],u[1]),u[2]));}
  if(m->representation==2)for(size_t i=0;i<m->element_count;i++)for(unsigned a=0;a<4;a++){const LabReducedElement *e=m->elements+i;LabVec3 move=lab_reduced_translation(e,a,r->displacement+6*e->node[a]);r->diagnostics.maximum_displacement=fmax(r->diagnostics.maximum_displacement,sqrt(lab_dot(move,move)));}
 }else memset(r->force,0,n*sizeof(double));
 r->diagnostics.recovery_seconds=lab_monotonic_seconds()-recovery_start;
 if(s->type==3){
  double eigen_start=lab_monotonic_seconds();
  r->reduced->buckling=true;r->reduced->preload_residual=r->diagnostics.residual;
  double force[3]={0};for(size_t i=0;i<m->node_count;i++)for(unsigned c=0;c<3;c++)force[c]+=r->force[6*i+c];r->reduced->reference_load=hypot(hypot(force[0],force[1]),force[2]);
  for(size_t i=0;i<kg.nnz;i++)kg.value[i]=-kg.value[i];
  status=lab_modal_solve(r,k,&kg,fixed,s,execution);if(status.code)goto done;r->diagnostics.linear_seconds+=lab_monotonic_seconds()-eigen_start;
 }
 measured:
 r->diagnostics.solve_seconds=lab_monotonic_seconds()-start;r->diagnostics.nonzeros=k->nnz;
 r->diagnostics.memory=n*(6*sizeof(double)+1)+m->node_count*sizeof(LabVec3)+m->element_count*(sizeof(LabReducedElement)+sizeof(LabReducedElementResult)+24*sizeof(double))+k->nnz*(sizeof(double)+sizeof(uint32_t))*(mass.n?2:1);
 r->compute=execution->stats;if(s->type!=4)r->solver=execution->evidence;r->solver.assembly_reused=assembly_reused;r->solver.reused=reused;*out=r;r=NULL;
 done:if(workspace){if(status.code)lab_structural_workspace_reset(workspace);else{execution->cancel=NULL;execution->cancel_user=NULL;}}else{lab_sparse_execution_free(execution);lab_sparse_free(k);}lab_sparse_free(&mass);lab_sparse_free(&kg);free(fixed);free(selected);free(rhs);free(element_load);lab_structural_result_destroy(r);return status;
}
