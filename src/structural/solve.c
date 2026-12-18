#include "lab/job.h"
#include "selection.h"
#include "reduced_internal.h"
#include "nonlinear_internal.h"
#include "../numerics/compute_solve.h"
#include "sparse.h"
#include "modal.h"
#include "dynamics.h"
#include "workspace.h"
#include "internal.h"
#include "compensated.h"
#include "lab/boundary.h"
#include "lab/submodel.h"
#include "lab/platform.h"
#include "lab/cad.h"
#include "lab/structural_metrics.h"
#include <stdlib.h>
#include <string.h>
#include <math.h>
static bool facet_selected(const LabFemMesh *m,const LabFemFacet *f,LabId region,LabId generator,LabId element,unsigned selector,unsigned role,unsigned side,unsigned axis,double coordinate,double tolerance,double px,double py,double pz,double hx,double hy,double hz){
 if(selector!=4)return lab_fem_facet_selected(m,f,region,generator,element,selector,role,side,axis,coordinate,tolerance);
 if(f->region!=region)return false;
 for(unsigned i=0;i<3;i++){LabVec3 q=m->nodes[f->node[i]];if(fabs(q.x-px)>hx+1e-9||fabs(q.y-py)>hy+1e-9||fabs(q.z-pz)>hz+1e-9)return false;}
 return true;
}
static size_t select_nodes(const LabFemMesh *m,unsigned char *selected,LabId region,LabId generator,LabId element,unsigned selector,unsigned role,unsigned side,unsigned axis,double coordinate,double tolerance,double px,double py,double pz,double hx,double hy,double hz){
 memset(selected,0,m->node_count);
 if(selector==3){
  for(size_t i=0;i<m->element_count;i++)if(m->elements[i].region==region)for(unsigned j=0;j<lab_fem_nodes(m);j++){uint32_t node=m->elements[i].node[j];LabVec3 p=m->nodes[node];if(hypot(hypot(p.x-px,p.y-py),p.z-pz)<=tolerance)selected[node]=1;}
 }else for(size_t i=0;i<m->facet_count;i++)if(facet_selected(m,m->facets+i,region,generator,element,selector,role,side,axis,coordinate,tolerance,px,py,pz,hx,hy,hz))for(unsigned j=0;j<lab_fem_face_nodes(m);j++)selected[m->facets[i].node[j]]=1;
 size_t n=0;for(size_t i=0;i<m->node_count;i++)n+=selected[i]!=0;return selector==3&&n>1?SIZE_MAX:n;
}
void lab_fem_principal(const double s[6],double out[3]){
 double a[3][3]={{s[0],s[3],s[5]},{s[3],s[1],s[4]},{s[5],s[4],s[2]}};
 for(unsigned k=0;k<24;k++){unsigned p=0,q=1;if(fabs(a[0][2])>fabs(a[p][q])){p=0;q=2;}if(fabs(a[1][2])>fabs(a[p][q])){p=1;q=2;}if(fabs(a[p][q])<1e-14)break;double theta=.5*atan2(2*a[p][q],a[q][q]-a[p][p]),c=cos(theta),d=sin(theta),app=a[p][p],aqq=a[q][q],apq=a[p][q];a[p][p]=c*c*app-2*c*d*apq+d*d*aqq;a[q][q]=d*d*app+2*c*d*apq+c*c*aqq;a[p][q]=a[q][p]=0;for(unsigned j=0;j<3;j++)if(j!=p&&j!=q){double x=a[j][p],y=a[j][q];a[j][p]=a[p][j]=c*x-d*y;a[j][q]=a[q][j]=d*x+c*y;}}
 for(unsigned i=0;i<3;i++)out[i]=a[i][i];
 for(unsigned i=0;i<3;i++)for(unsigned j=i+1;j<3;j++)if(out[j]>out[i]){double t=out[i];out[i]=out[j];out[j]=t;}
}
static double temperature(const LabProject *p,const LabStructuralRegion *region,const LabThermalRuntime *thermal){const LabThermalState *s=thermal&&region->thermal_node?lab_thermal_state(thermal,region->thermal_node):NULL;return s?s->temperature:region->thermal_node?lab_thermal_node(p,region->thermal_node)->initial_temperature:region->temperature;}
size_t lab_structural_result_bytes(const LabStructuralResult *r){
 if(!r)return 0;
 size_t nodes=lab_structural_node_count((LabStructuralResult *)r),elements=lab_structural_element_count((LabStructuralResult *)r),components=lab_structural_components((LabStructuralResult *)r);if(!components)components=3;
 size_t bytes=sizeof *r+nodes*sizeof(LabVec3)+elements*sizeof(LabFemTet)+r->mesh.facet_count*sizeof(LabFemFacet)+4*nodes*components*sizeof(double)+elements*sizeof(LabFemElementResult);
 if(r->temperature_field)bytes+=nodes*sizeof(double);
 if(r->modes)bytes+=(size_t)r->mode_count*nodes*components*sizeof(double);
 if(r->reduced)bytes+=sizeof *r->reduced;
 if(r->nonlinear){const LabNonlinearResult *n=r->nonlinear;bytes+=sizeof *n+n->increment_count*sizeof *n->increments+n->point_count*(sizeof *n->state+4*sizeof(double))+n->mode_count*n->mode_size*sizeof(double);}
 return bytes;
}
void lab_structural_result_destroy(LabStructuralResult *r){if(r){lab_dynamic_result_destroy(r->dynamic);if(r->reduced){lab_reduced_mesh_free(&r->reduced->mesh);free(r->reduced->elements);free(r->reduced->factors);free(r->reduced);}free(r->submodel);lab_nonlinear_result_destroy(r->nonlinear);lab_editor_destroy(r->definition);lab_fem_mesh_free(&r->mesh);free(r->displacement);free(r->reaction);free(r->force);free(r->mass);free(r->temperature_field);free(r->elements);free(r->frequencies);free(r->modes);free(r);}}
static LabResult assemble_elements(const LabProject *p,LabStructuralResult *r,const LabThermalRuntime *thermal,const LabFemTemperatureField *field,LabSparse *k,LabSparse *mass_matrix,double *thermal_force,double *thermal_self_energy){
 LabResult status;
 for(size_t i=0;i<r->mesh.element_count;i++){
  LabFemTet *t=r->mesh.elements+i;const LabStructuralRegion *region=lab_structural_region(p,t->region);const LabStructuralMaterial *mat=lab_structural_material(p,region->material);const LabMaterial *base=lab_material(p,mat->material);double b[6][12],ke[12][12],d[6][6],volume;LabVec3 points[4];for(unsigned j=0;j<4;j++)points[j]=r->mesh.nodes[t->node[j]];
  status=lab_fem_element(points,mat->young,mat->poisson,b,ke,&volume);if(status.code)return status;lab_fem_constitutive(mat->young,mat->poisson,d);
  if(thermal&&region->thermal_node&&!lab_thermal_state(thermal,region->thermal_node)){status=lab_result(LAB_REFERENCE_MISSING,region->thermal_node,"thermal snapshot node missing");return status;}
  double temp=temperature(p,region,thermal);if(field){temp=0;double shape[10],g[10][3],v;lab_fem_shape(points,r->mesh.order,(double[4]){.25,.25,.25,.25},shape,g,&v);for(unsigned j=0;j<lab_fem_nodes(&r->mesh);j++)temp+=shape[j]*field->temperature[t->node[j]];}double expansion=mat->expansion*(temp-mat->reference_temperature),stress[6]={0};r->elements[i].temperature=temp;
  for(size_t tm=0;tm<lab_thermal_material_count(p);tm++){const LabThermalMaterial *validity=lab_thermal_material_at(p,tm);if(validity->material==mat->material&&(temp<validity->minimum_temperature||temp>validity->maximum_temperature))r->diagnostics.warnings|=32;}
  for(unsigned j=0;j<6;j++)for(unsigned z=0;z<3;z++)stress[j]+=d[j][z]*expansion;
  if(r->mesh.order==2){double qk[30][30],qt[30],qm[10][10];status=lab_fem_quadratic_element(points,mat->young,mat->poisson,qk,qt,qm);if(status.code)return status;double diagonal_sum=0;for(unsigned j=0;j<10;j++)diagonal_sum+=qm[j][j];
   for(unsigned j=0;j<30;j++){size_t row=3*t->node[j/3]+j%3;for(unsigned z=0;z<30;z++)lab_sparse_add(k,row,3*t->node[z/3]+z%3,qk[j][z]);if(!field)thermal_force[row]+=qt[j]*expansion;r->mass[row]+=base->density*volume*qm[j/3][j/3]/diagonal_sum;if(mass_matrix->n)for(unsigned z=0;z<10;z++)lab_sparse_add(mass_matrix,row,3*t->node[z]+j%3,base->density*qm[j/3][z]);}
  }else for(unsigned j=0;j<12;j++){size_t row=t->node[j/3]*3+j%3;for(unsigned z=0;z<12;z++)lab_sparse_add(k,row,t->node[z/3]*3+z%3,ke[j][z]);if(!field)for(unsigned z=0;z<6;z++)thermal_force[row]+=b[z][j]*stress[z]*volume;r->mass[row]+=base->density*volume/4;}
  if(field){double temperatures[10],load[30],self;for(unsigned j=0;j<lab_fem_nodes(&r->mesh);j++)temperatures[j]=field->temperature[t->node[j]];status=lab_fem_thermal_load(points,r->mesh.order,mat->young,mat->poisson,mat->expansion,mat->reference_temperature,temperatures,load,&self);if(status.code)return status;*thermal_self_energy+=self;for(unsigned j=0;j<3*lab_fem_nodes(&r->mesh);j++)thermal_force[3*t->node[j/3]+j%3]+=load[j];}
  r->diagnostics.mass+=base->density*volume;if(mat->poisson>.45)r->diagnostics.warnings|=1;if(t->quality<.05)r->diagnostics.warnings|=2;
 }
 return lab_result(LAB_OK,r->study,"elements assembled");
}
static void recover_elements(const LabProject *p,LabStructuralResult *r,const LabFemTemperatureField *field){
 for(size_t i=0;i<r->mesh.element_count;i++){
  const LabFemTet *t=r->mesh.elements+i;const LabStructuralRegion *region=lab_structural_region(p,t->region);const LabStructuralMaterial *mat=lab_structural_material(p,region->material);LabFemElementResult *result=r->elements+i;LabVec3 points[4];double b[6][12],ke[12][12],d[6][6],vol;for(unsigned j=0;j<4;j++)points[j]=r->mesh.nodes[t->node[j]];lab_fem_element(points,mat->young,mat->poisson,b,ke,&vol);lab_fem_constitutive(mat->young,mat->poisson,d);
  double elastic[6];
  if(r->mesh.order==2){double shape[10],g[10][3];lab_fem_shape(points,2,(double[4]){.25,.25,.25,.25},shape,g,&vol);for(unsigned q=0;q<10;q++){const double *u=r->displacement+3*t->node[q];result->strain[0]+=g[q][0]*u[0];result->strain[1]+=g[q][1]*u[1];result->strain[2]+=g[q][2]*u[2];result->strain[3]+=g[q][1]*u[0]+g[q][0]*u[1];result->strain[4]+=g[q][2]*u[1]+g[q][1]*u[2];result->strain[5]+=g[q][2]*u[0]+g[q][0]*u[2];}}
  else for(unsigned j=0;j<6;j++)for(unsigned q=0;q<12;q++)result->strain[j]+=b[j][q]*r->displacement[3*t->node[q/3]+q%3];
  for(unsigned j=0;j<6;j++)elastic[j]=result->strain[j]-(j<3?mat->expansion*(result->temperature-mat->reference_temperature):0);
  for(unsigned j=0;j<6;j++)for(unsigned q=0;q<6;q++)result->stress[j]+=d[j][q]*elastic[q];
  double *v=result->stress;result->von_mises=sqrt(.5*((v[0]-v[1])*(v[0]-v[1])+(v[1]-v[2])*(v[1]-v[2])+(v[2]-v[0])*(v[2]-v[0]))+3*(v[3]*v[3]+v[4]*v[4]+v[5]*v[5]));lab_fem_principal(v,result->principal);
  r->diagnostics.maximum_stress=fmax(r->diagnostics.maximum_stress,result->von_mises);
  if(r->mesh.order==2||field){
   const double high=.58541019662496845446,low=.13819660112501051518;
   for(unsigned ip=0;ip<4;ip++){double l[4]={low,low,low,low},shape[10],g[10][3];l[ip]=high;lab_fem_shape(points,r->mesh.order,l,shape,g,&vol);double *strain=result->integration_strain[ip],*stress=result->integration_stress[ip];
    for(unsigned q=0;q<lab_fem_nodes(&r->mesh);q++){const double *u=r->displacement+3*t->node[q];strain[0]+=g[q][0]*u[0];strain[1]+=g[q][1]*u[1];strain[2]+=g[q][2]*u[2];strain[3]+=g[q][1]*u[0]+g[q][0]*u[1];strain[4]+=g[q][2]*u[1]+g[q][1]*u[2];strain[5]+=g[q][2]*u[0]+g[q][0]*u[2];}
    double ip_temperature=result->temperature;if(field){ip_temperature=0;for(unsigned j=0;j<lab_fem_nodes(&r->mesh);j++)ip_temperature+=shape[j]*field->temperature[t->node[j]];}double mechanical[6];for(unsigned j=0;j<6;j++)mechanical[j]=strain[j]-(j<3?mat->expansion*(ip_temperature-mat->reference_temperature):0);
    for(unsigned j=0;j<6;j++)for(unsigned q=0;q<6;q++)stress[j]+=d[j][q]*mechanical[q];
    for(unsigned j=0;j<6;j++)r->diagnostics.strain_energy+=.125*mechanical[j]*stress[j]*vol;
    double vm=sqrt(.5*(pow(stress[0]-stress[1],2)+pow(stress[1]-stress[2],2)+pow(stress[2]-stress[0],2))+3*(stress[3]*stress[3]+stress[4]*stress[4]+stress[5]*stress[5]));r->diagnostics.maximum_stress=fmax(r->diagnostics.maximum_stress,vm);
   }
  }else{for(unsigned j=0;j<6;j++)r->diagnostics.strain_energy+=.5*elastic[j]*result->stress[j]*vol;for(unsigned ip=0;ip<4;ip++){memcpy(result->integration_strain[ip],result->strain,sizeof result->strain);memcpy(result->integration_stress[ip],result->stress,sizeof result->stress);}}
 }
}
static void key_bytes(uint64_t *key,const void *data,size_t size){const unsigned char *p=data;for(size_t i=0;i<size;i++){*key^=p[i];*key*=UINT64_C(1099511628211);}}
static uint64_t assembly_key(const LabProject *p,const LabStructuralResult *r,const LabThermalRuntime *thermal,const LabFemTemperatureField *field){
 uint64_t key=UINT64_C(14695981039346656037);key_bytes(&key,&r->mesh.order,sizeof r->mesh.order);key_bytes(&key,&r->mesh.node_count,sizeof(size_t));key_bytes(&key,&r->mesh.element_count,sizeof(size_t));
 for(size_t i=0;i<lab_thermal_material_count(p);i++){const LabThermalMaterial *m=lab_thermal_material_at(p,i);double range[]={m->minimum_temperature,m->maximum_temperature};key_bytes(&key,&m->material,sizeof m->material);key_bytes(&key,range,sizeof range);}
 for(size_t i=0;i<r->mesh.node_count;i++){double v[]={r->mesh.nodes[i].x,r->mesh.nodes[i].y,r->mesh.nodes[i].z};key_bytes(&key,v,sizeof v);}
 for(size_t i=0;i<r->mesh.element_count;i++){
  const LabFemTet *t=r->mesh.elements+i;const LabStructuralRegion *region=lab_structural_region(p,t->region);const LabStructuralMaterial *m=lab_structural_material(p,region->material);
  double v[]={m->young,m->poisson,m->expansion,m->reference_temperature,lab_material(p,m->material)->density,temperature(p,region,thermal)};
  key_bytes(&key,t->node,lab_fem_nodes(&r->mesh)*sizeof(uint32_t));key_bytes(&key,v,sizeof v);
 }
 bool spatial=field!=NULL;key_bytes(&key,&spatial,sizeof spatial);if(field)key_bytes(&key,field->temperature,field->count*sizeof(double));
 return key?key:1;
}
/* Phase 24B-E. The boundary between two stages of a solve: report where the worker is (no effect outside a job) and honour a stop that arrived while the previous stage had no poll of its own. */
#define STAGE(phase) do{lab_progress_report(phase,0,1);if(cancel&&cancel(user)){status=lab_result(LAB_CANCELLED,study,"cancelled between the stages of a solve");goto done;}}while(0)
static LabResult solve_impl(const LabStructuralResult *global,const LabFemLoadField *external,LabStructuralWorkspace *workspace,const LabProject *p,LabCadCache *cad,LabFemCache *cache,LabId study,const LabThermalRuntime *thermal,const LabFemTemperatureField *field,LabComputeBackend backend,LabComputeCancel cancel,void *user,LabNonlinearProgress progress,void *progress_user,LabStructuralResult **out){
 if(!out)return lab_result(LAB_INVALID,study,"missing result output");
 *out=NULL;
 const LabStructuralStudy *s=lab_structural_study(p,study);if(!s)return lab_result(LAB_NOT_FOUND,study,"study not found");
 if(s->idealization){if(external||thermal||field)return lab_result(LAB_MESH_UNSUPPORTED,study,"solid field transfer is not a beam/shell field");return lab_reduced_solve(workspace,p,cad,study,backend,cancel,user,progress,progress_user,out);}
 LabStructuralResult *r=calloc(1,sizeof *r);if(!r)return lab_result(LAB_OOM,study,"structural result");r->study=study;r->revision=p->revision;r->input_sources=(thermal?1u:0u)|(field?2u:0u)|(external?4u:0u);r->diagnostics.warnings=16;r->memory_budget_bytes=lab_structural_memory_budget(NULL);
 if(s->type!=0)workspace=NULL;
 LabSparseExecution local_execution={0},*execution=workspace?&workspace->execution:&local_execution;double thermal_self_energy=0;LabSparse local_k={0},mass_matrix={0},*k=workspace?&workspace->stiffness:&local_k;unsigned char *fixed=NULL,*selected=NULL;double *rhs=NULL,*thermal_force=NULL;double start=lab_monotonic_seconds();LabResult status;
 STAGE(LAB_PHASE_MESH);
 if(cache){const LabFemMesh *mesh;status=lab_fem_cached_mesh(cache,p,cad,study,&mesh);if(!status.code)status=lab_fem_mesh_clone(mesh,&r->mesh);}else status=lab_fem_mesh(p,cad,study,&r->mesh);if(status.code)goto done;
 /* Thin-wall validity: for a plate-like solid the mean wall thickness is 2 V / S. Elements much larger than that
    cannot represent bending through the wall; response and stress are unresolved. */
 {double thickness=lab_structural_mean_wall_thickness(r);if(thickness>0&&r->mesh.maximum_edge>2.5*thickness)r->diagnostics.warnings|=4096;}
 r->diagnostics.mesh_seconds=lab_monotonic_seconds()-start;start=lab_monotonic_seconds();
 if(field&&(field->mesh_hash!=r->mesh.hash||field->count!=r->mesh.node_count||!field->temperature)){status=lab_result(LAB_CONFLICT,study,"FEM_RESULT_STALE: temperature mesh identity differs");goto done;}
 if(field)for(size_t i=0;i<field->count;i++)if(!isfinite(field->temperature[i])||field->temperature[i]<=0){status=lab_result(LAB_INVALID,study,"invalid spatial temperature field");goto done;}
 r->definition=lab_editor_create();if(!r->definition||!lab_project_clone(&r->definition->project,p)){status=lab_result(LAB_OOM,study,"frozen structural definition");goto done;}
 size_t n=r->mesh.node_count*3;r->diagnostics.dofs=n;
 if(field){r->temperature_field=malloc(field->count*sizeof(double));if(!r->temperature_field){status=lab_result(LAB_OOM,study,"frozen thermal field");goto done;}memcpy(r->temperature_field,field->temperature,field->count*sizeof(double));}
 r->displacement=calloc(n,sizeof(double));r->reaction=calloc(n,sizeof(double));r->force=calloc(n,sizeof(double));r->mass=calloc(n,sizeof(double));r->elements=calloc(r->mesh.element_count,sizeof *r->elements);fixed=calloc(n,1);selected=calloc(r->mesh.node_count,1);rhs=calloc(n,sizeof(double));thermal_force=calloc(n,sizeof(double));
 if(!r->displacement||!r->reaction||!r->force||!r->mass||!r->elements||!fixed||!selected||!rhs||!thermal_force){status=lab_result(LAB_OOM,study,"FEM solve buffers");goto done;}
 if(external){
  if(s->type!=0||external->mesh_hash!=r->mesh.hash||external->count!=r->mesh.node_count||!external->values){status=lab_result(LAB_CONFLICT,study,"mapped load requires matching linear-static mesh");goto done;}
  for(size_t i=0;i<n;i++){if(!isfinite(external->values[i])){status=lab_result(LAB_INVALID,study,"nonfinite mapped force");goto done;}r->force[i]=external->values[i];}
 }
 if(thermal)for(size_t i=0;i<lab_structural_region_count(p);i++){const LabStructuralRegion *region=lab_structural_region_at(p,i);if(region->study==study&&region->thermal_node&&!lab_thermal_state(thermal,region->thermal_node)){status=lab_result(LAB_REFERENCE_MISSING,region->thermal_node,"thermal snapshot node missing");goto done;}}
 STAGE(LAB_PHASE_ASSEMBLE);
 uint64_t key=workspace?assembly_key(p,r,thermal,field):0;
 bool assembly_reused=workspace&&workspace->assembly_key==key&&workspace->mass;
 if(assembly_reused){
  memcpy(r->mass,workspace->mass,n*sizeof(double));memcpy(thermal_force,workspace->thermal_force,n*sizeof(double));thermal_self_energy=workspace->thermal_self_energy;r->diagnostics.mass=workspace->total_mass;r->diagnostics.warnings|=workspace->warnings;
  for(size_t i=0;i<r->mesh.element_count;i++)r->elements[i].temperature=workspace->temperature[i];
 }else{
  if(workspace)lab_structural_workspace_reset(workspace);
  status=fem_sparse_pattern_components(&r->mesh,3,k);if(status.code)goto done;
  if(r->mesh.order==2&&(s->type==1||s->type==4)){status=fem_sparse_pattern_components(&r->mesh,3,&mass_matrix);if(status.code)goto done;}
  status=assemble_elements(p,r,thermal,field,k,&mass_matrix,thermal_force,&thermal_self_energy);if(status.code)goto done;
  for(size_t i=0;i<n;i++)for(size_t j=k->row[i];j<k->row[i+1];j++)if(k->col[j]==i)k->diagonal[i]=k->value[j];
  if(workspace){
   workspace->mass=malloc(n*sizeof(double));workspace->thermal_force=malloc(n*sizeof(double));workspace->temperature=malloc(r->mesh.element_count*sizeof(double));
   if(!workspace->mass||!workspace->thermal_force||!workspace->temperature){status=lab_result(LAB_OOM,study,"structural assembly snapshot");goto done;}
   memcpy(workspace->mass,r->mass,n*sizeof(double));memcpy(workspace->thermal_force,thermal_force,n*sizeof(double));for(size_t i=0;i<r->mesh.element_count;i++)workspace->temperature[i]=r->elements[i].temperature;
   workspace->total_mass=r->diagnostics.mass;workspace->thermal_self_energy=thermal_self_energy;workspace->warnings=r->diagnostics.warnings;workspace->assembly_key=key;
  }
 }
 for(size_t i=0;i<lab_structural_bc_count(p);i++){
  const LabStructuralBC *bc=lab_structural_bc_at(p,i);if(bc->study!=study)continue;
  size_t count=select_nodes(&r->mesh,selected,bc->region,bc->generator,bc->element,bc->selector,bc->role,bc->side,bc->axis,bc->coordinate,bc->tolerance,bc->px,bc->py,bc->pz,bc->hx,bc->hy,bc->hz);
  if(count==SIZE_MAX){status=lab_result(LAB_REFERENCE_AMBIGUOUS,bc->id,"construction point matches multiple mesh nodes");goto done;}
  if(!count){status=lab_result(LAB_REFERENCE_MISSING,bc->id,"FEM_REFERENCE_MISSING: support selects no boundary nodes");goto done;}
  const LabStructuralBoundary *boundary=lab_boundary_for_source(p,bc->id);
  if(boundary){status=lab_boundary_support(boundary,bc,r->mesh.nodes,r->mesh.node_count,3,selected,fixed,r->displacement);if(status.code)goto done;continue;}
  double value[3]={bc->x,bc->y,bc->z};for(size_t j=0;j<r->mesh.node_count;j++)if(selected[j])for(unsigned axis=0;axis<3;axis++)if(bc->mask&(1u<<axis)){size_t dof=3*j+axis;if(fixed[dof]&&r->displacement[dof]!=value[axis]){status=lab_result(LAB_CONFLICT,bc->id,"conflicting prescribed displacements");goto done;}if(!fixed[dof])r->diagnostics.constrained++;fixed[dof]=1;r->displacement[dof]=value[axis];}
 }
 if(s->type==1||s->type==4)for(size_t i=0;i<n;i++)if(fixed[i]&&r->displacement[i]!=0){status=lab_result(LAB_INVALID,study,s->type==4?"transient dynamics requires homogeneous displacement supports":"modal analysis requires homogeneous displacement supports");goto done;}
 status=lab_submodel_apply(p,global,r,fixed);if(status.code)goto done;
 r->diagnostics.constrained=0;for(size_t i=0;i<n;i++)r->diagnostics.constrained+=fixed[i]!=0;
 status=fem_check_supports(r->mesh.node_count,r->mesh.nodes,r->mesh.element_count,lab_fem_nodes(&r->mesh),r->mesh.elements,sizeof *r->mesh.elements,3,fixed);if(status.code)goto done;
 for(size_t i=0;i<lab_structural_load_count(p);i++){
  const LabStructuralLoad *load=lab_structural_load_at(p,i);if(load->study!=study)continue;double value[3]={load->x,load->y,load->z};
  const LabStructuralBoundary *boundary=lab_boundary_for_source(p,load->id);
  if(boundary){status=lab_boundary_load(r,load,boundary,r->force,NULL);if(status.code)goto done;continue;}
  if(load->type==3){for(size_t j=0;j<r->mesh.element_count;j++){const LabFemTet *t=r->mesh.elements+j;if(t->region!=load->region)continue;const LabStructuralRegion *region=lab_structural_region(p,t->region);double mass=lab_material(p,lab_structural_material(p,region->material)->material)->density*t->volume;for(unsigned q=0;q<lab_fem_nodes(&r->mesh);q++)for(unsigned z=0;z<3;z++)r->force[3*t->node[q]+z]+=mass*value[z]*(r->mesh.order==2?(q<4?-.05:.2):.25);}continue;}
  size_t count=select_nodes(&r->mesh,selected,load->region,load->generator,load->element,load->selector,load->role,load->side,load->axis,load->coordinate,load->tolerance,load->px,load->py,load->pz,load->hx,load->hy,load->hz);
  if(count==SIZE_MAX){status=lab_result(LAB_REFERENCE_AMBIGUOUS,load->id,"construction point matches multiple mesh nodes");goto done;}
  if(load->selector==3&&load->type!=0){status=lab_result(LAB_INVALID,load->id,"point selection requires nodal force");goto done;}
  if(!count){status=lab_result(LAB_REFERENCE_MISSING,load->id,"FEM_REFERENCE_MISSING: load selects no boundary");goto done;}
  if(load->type==0){for(size_t j=0;j<r->mesh.node_count;j++)if(selected[j])for(unsigned z=0;z<3;z++)r->force[j*3+z]+=value[z]/count;r->diagnostics.warnings|=4;}
  else{
   /* Type 6 spreads the stated resultant uniformly over the selected facet area (a traction). */
   double total_area=0;
   if(load->type==6){
    for(size_t j=0;j<r->mesh.facet_count;j++){const LabFemFacet *f=r->mesh.facets+j;if(!facet_selected(&r->mesh,f,load->region,load->generator,load->element,load->selector,load->role,load->side,load->axis,load->coordinate,load->tolerance,load->px,load->py,load->pz,load->hx,load->hy,load->hz))continue;LabVec3 a=r->mesh.nodes[f->node[0]],b=r->mesh.nodes[f->node[1]],c=r->mesh.nodes[f->node[2]],normal=lab_mul(lab_cross(lab_sub(b,a),lab_sub(c,a)),.5);total_area+=sqrt(lab_dot(normal,normal));}
    if(!(total_area>0)){status=lab_result(LAB_REFERENCE_MISSING,load->id,"FEM_REFERENCE_MISSING: resultant load selects no boundary area");goto done;}
   }
   for(size_t j=0;j<r->mesh.facet_count;j++){
    const LabFemFacet *f=r->mesh.facets+j;if(!facet_selected(&r->mesh,f,load->region,load->generator,load->element,load->selector,load->role,load->side,load->axis,load->coordinate,load->tolerance,load->px,load->py,load->pz,load->hx,load->hy,load->hz))continue;
    LabVec3 a=r->mesh.nodes[f->node[0]],b=r->mesh.nodes[f->node[1]],c=r->mesh.nodes[f->node[2]],normal=lab_mul(lab_cross(lab_sub(b,a),lab_sub(c,a)),.5);double area=sqrt(lab_dot(normal,normal)),nv[3]={normal.x,normal.y,normal.z};
    for(unsigned q=r->mesh.order==2?3:0;q<lab_fem_face_nodes(&r->mesh);q++)for(unsigned z=0;z<3;z++)r->force[3*f->node[q]+z]+=(load->type==6?value[z]*area/total_area:load->type==1?value[z]*area:-load->pressure*nv[z])/3;
   }
  }
 }
 if(s->type==2){
  STAGE(LAB_PHASE_SOLVE);
  if(backend==LAB_COMPUTE_CUDA){status=lab_result(LAB_GPU_UNSUPPORTED_OPERATION,study,"nonlinear tangent uses the CPU MINRES+IC(0) solver; the CUDA SPD path is not valid for general (possibly indefinite) tangents");goto done;}
  status=lab_nonlinear_run(p,r,fixed,k,cancel,user,progress,progress_user);if(status.code)goto done;
  execution->stats=r->compute;goto measured;
 }
 STAGE(LAB_PHASE_SOLVE);
 for(size_t i=0;i<n;i++){rhs[i]=r->force[i]+thermal_force[i];if(!fixed[i])for(size_t j=k->row[i];j<k->row[i+1];j++)if(fixed[k->col[j]])rhs[i]-=k->value[j]*r->displacement[k->col[j]];}
 r->diagnostics.assembly_seconds=lab_monotonic_seconds()-start;start=lab_monotonic_seconds();
 /* Phase 25B: AUTO solves on the CPU when the direct Cholesky applies (AUTO policy, 1000 DOFs or more); the device keeps explicit requests. */
 if(backend==LAB_COMPUTE_AUTO&&s->preconditioner==LAB_SPD_AUTO&&n>=1000)backend=LAB_COMPUTE_CPU;
 backend=lab_compute_select_structural(backend,n,k->nnz,r->mesh.order,s->preconditioner,s->type==1);
 bool solver_reused=workspace&&workspace->fixed&&workspace->backend==backend&&workspace->policy==s->preconditioner&&!memcmp(workspace->fixed,fixed,n);
 if(!solver_reused){
  lab_sparse_execution_free(execution);free(k->factor);k->factor=NULL;
 status=lab_sparse_execution_init(execution,k,fixed,backend);if(status.code)goto done;execution->factor_limit=lab_structural_factor_limit(n,k->nnz);execution->direct_bytes=lab_structural_solver_bytes(n,k->nnz);execution->cancel=cancel;execution->cancel_user=user;
 status=s->type==4?lab_result(LAB_OK,study,"transient: the dynamic solve factors K_eff"):lab_sparse_execution_strategy(execution,s->preconditioner);if(status.code)goto done;
  if(workspace){free(workspace->fixed);workspace->fixed=malloc(n);if(!workspace->fixed){status=lab_result(LAB_OOM,study,"structural constraint snapshot");goto done;}memcpy(workspace->fixed,fixed,n);workspace->backend=backend;workspace->policy=s->preconditioner;execution->fixed=workspace->fixed;}
 }
 execution->cancel=cancel;execution->cancel_user=user;
 LabStructuralDynamic dynamic=lab_structural_dynamic_for(p,study);
 if(s->type==1)status=lab_modal_solve(r,k,mass_matrix.n?&mass_matrix:NULL,fixed,s,execution);
 else if(s->type==4)status=lab_dynamic_solve(r,k,mass_matrix.n?&mass_matrix:NULL,r->mass,fixed,rhs,s,&dynamic,3,cancel,user);
 else status=lab_sparse_execution_solve(execution,rhs,r->displacement,s->tolerance,s->iterations,&r->diagnostics.iterations,&r->diagnostics.residual);
 if(status.code)goto done;
 r->diagnostics.linear_seconds=lab_monotonic_seconds()-start;
 if(s->type==1){memset(r->force,0,n*sizeof(double));memset(r->displacement,0,n*sizeof(double));r->diagnostics.warnings|=64;goto measured;}
 lab_sparse_multiply(k,r->displacement,r->reaction,NULL);double balance[3]={0},force_scale=0;
 for(size_t i=0;i<n;i++){r->reaction[i]-=r->force[i]+thermal_force[i];balance[i%3]+=r->force[i]+(fixed[i]?r->reaction[i]:0);force_scale+=fabs(r->force[i])+fabs(thermal_force[i]);r->diagnostics.external_work+=r->displacement[i]*r->force[i];}
 r->diagnostics.equilibrium=hypot(hypot(balance[0],balance[1]),balance[2])/fmax(force_scale,1);
 for(size_t i=0;i<r->mesh.node_count;i++)r->diagnostics.maximum_displacement=fmax(r->diagnostics.maximum_displacement,hypot(hypot(r->displacement[3*i],r->displacement[3*i+1]),r->displacement[3*i+2]));
 STAGE(LAB_PHASE_RECOVER);
 recover_elements(p,r,field);
 status=lab_submodel_equilibrium(global,r);if(status.code)goto done;
 if(field){lab_sparse_multiply(k,r->displacement,rhs,NULL);LabSum strain_energy={0,0};lab_sum_add(&strain_energy,thermal_self_energy);double scale=fabs(thermal_self_energy);for(size_t i=0;i<n;i++){double work=.5*r->displacement[i]*rhs[i]-r->displacement[i]*thermal_force[i];lab_sum_add(&strain_energy,work);scale+=fabs(work);}if(lab_sum_value(&strain_energy)< -1e-8*fmax(scale,1e-30)){status=lab_result(LAB_EVALUATION,study,"negative spatial thermoelastic strain energy");goto done;}r->diagnostics.strain_energy=fmax(0,lab_sum_value(&strain_energy));}
 LabVec3 low=r->mesh.nodes[0],high=low;for(size_t i=1;i<r->mesh.node_count;i++){LabVec3 p=r->mesh.nodes[i];low.x=fmin(low.x,p.x);low.y=fmin(low.y,p.y);low.z=fmin(low.z,p.z);high.x=fmax(high.x,p.x);high.y=fmax(high.y,p.y);high.z=fmax(high.z,p.z);}double extent=hypot(hypot(high.x-low.x,high.y-low.y),high.z-low.z);if(r->diagnostics.maximum_displacement>.05*extent)r->diagnostics.warnings|=8;
 for(size_t i=0;i<r->mesh.element_count;i++)for(unsigned ip=0;ip<4;ip++)for(unsigned k=0;k<6;k++)if(fabs(r->elements[i].integration_strain[ip][k])>.01)r->diagnostics.warnings|=128;
 measured:
 r->compute=execution->stats;if(s->type!=4)r->solver=execution->evidence;r->solver.assembly_reused=workspace&&assembly_reused;
 for(size_t i=0;i<n;i++)if(!isfinite(r->displacement[i])||!isfinite(r->reaction[i])||!isfinite(r->mass[i])){status=lab_result(LAB_FEM_NONCONVERGENCE,study,"nonfinite structural state");goto done;}
 if(!isfinite(r->diagnostics.strain_energy)||!isfinite(r->diagnostics.maximum_stress)){status=lab_result(LAB_FEM_NONCONVERGENCE,study,"nonfinite structural energy/stress");goto done;}
 r->diagnostics.solve_seconds=lab_monotonic_seconds()-start;r->diagnostics.recovery_seconds=r->diagnostics.solve_seconds-r->diagnostics.linear_seconds;r->diagnostics.nonzeros=k->nnz;r->diagnostics.memory=n*(9*sizeof(double)+1)+r->mesh.node_count*sizeof(LabVec3)+r->mesh.element_count*(sizeof(LabFemTet)+sizeof(LabFemElementResult))+r->mesh.facet_count*sizeof(LabFemFacet)+k->nnz*(sizeof(double)+sizeof(uint32_t))+(n+1)*sizeof(size_t);
 if(r->nonlinear){const LabNonlinearResult *h=r->nonlinear;r->diagnostics.memory+=h->point_count*(2*sizeof(LabMaterialState)+13*sizeof(double))+h->increment_count*sizeof(LabNonlinearIncrement)+n*18*sizeof(double)+r->mesh.node_count*34*sizeof(double)+k->nnz*sizeof(double);}
 *out=r;r=NULL;
 done:if(workspace){if(status.code)lab_structural_workspace_reset(workspace);else{execution->cancel=NULL;execution->cancel_user=NULL;}}else{lab_sparse_execution_free(execution);lab_sparse_free(k);}lab_sparse_free(&mass_matrix);free(fixed);free(selected);free(rhs);free(thermal_force);lab_structural_result_destroy(r);return status;
}

LabResult lab_structural_solve(const LabProject *p,LabCadCache *cad,LabId study,const LabThermalRuntime *thermal,LabStructuralResult **out){return lab_structural_solve_cached(p,cad,NULL,study,thermal,out);}

LabResult lab_structural_solve_cached(const LabProject *p,LabCadCache *cad,LabFemCache *cache,LabId study,const LabThermalRuntime *thermal,LabStructuralResult **out){return solve_impl(NULL,NULL,NULL,p,cad,cache,study,thermal,NULL,LAB_COMPUTE_CPU,NULL,NULL,NULL,NULL,out);}
LabResult lab_structural_solve_field(const LabProject *p,LabCadCache *cad,LabId study,const LabFemTemperatureField *field,LabStructuralResult **out){if(!field)return lab_result(LAB_INVALID,study,"temperature field required");return solve_impl(NULL,NULL,NULL,p,cad,NULL,study,NULL,field,LAB_COMPUTE_CPU,NULL,NULL,NULL,NULL,out);}

LabResult lab_structural_solve_compute(const LabProject *p,LabCadCache *cad,LabId study,const LabThermalRuntime *thermal,const LabFemTemperatureField *field,LabComputeBackend backend,LabStructuralResult **out){return solve_impl(NULL,NULL,NULL,p,cad,NULL,study,thermal,field,backend,NULL,NULL,NULL,NULL,out);}

LabResult lab_structural_solve_controlled(const LabProject *p,LabCadCache *cad,LabId study,const LabThermalRuntime *thermal,const LabFemTemperatureField *field,LabComputeBackend backend,LabComputeCancel cancel,void *user,LabStructuralResult **out){return solve_impl(NULL,NULL,NULL,p,cad,NULL,study,thermal,field,backend,cancel,user,NULL,NULL,out);}

LabResult lab_structural_solve_observed(const LabProject *p,LabCadCache *cad,LabId study,const LabThermalRuntime *thermal,const LabFemTemperatureField *field,LabComputeCancel cancel,void *cancel_user,LabNonlinearProgress progress,void *progress_user,LabStructuralResult **out){return solve_impl(NULL,NULL,NULL,p,cad,NULL,study,thermal,field,LAB_COMPUTE_CPU,cancel,cancel_user,progress,progress_user,out);}

/* Phase 24B-E: the entry a job worker uses - any backend, the cooperative stop and the progress observer of a nonlinear path. */
LabResult lab_structural_solve_job(const LabProject *p,LabCadCache *cad,LabId study,LabComputeBackend backend,LabComputeCancel cancel,void *cancel_user,LabNonlinearProgress progress,void *progress_user,LabStructuralResult **out){return solve_impl(NULL,NULL,NULL,p,cad,NULL,study,NULL,NULL,backend,cancel,cancel_user,progress,progress_user,out);}

LabResult lab_structural_solve_load_field(const LabProject *p,LabCadCache *cad,LabId study,const LabFemLoadField *load,LabComputeBackend backend,LabStructuralResult **out){
 if(!load)return lab_result(LAB_INVALID,study,"mapped force field required");
 return solve_impl(NULL,load,NULL,p,cad,NULL,study,NULL,NULL,backend,NULL,NULL,NULL,NULL,out);
}

LabResult lab_structural_solve_reusing(LabStructuralWorkspace *workspace,const LabProject *p,LabCadCache *cad,LabId study,const LabThermalRuntime *thermal,const LabFemTemperatureField *field,LabComputeBackend backend,LabComputeCancel cancel,void *user,LabStructuralResult **out){return solve_impl(NULL,NULL,workspace,p,cad,NULL,study,thermal,field,backend,cancel,user,NULL,NULL,out);}

LabResult lab_structural_solve_submodel(const LabProject *p,LabCadCache *cad,LabId study,const LabStructuralResult *global,LabComputeBackend backend,LabComputeCancel cancel,void *user,LabStructuralResult **out){return solve_impl(global,NULL,NULL,p,cad,NULL,study,NULL,NULL,backend,cancel,user,NULL,NULL,out);}
