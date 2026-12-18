#include "../structural/selection.h"
#include "../numerics/compute_solve.h"
#include "lab/thermal_fem.h"
#include "lab/nonlinear.h"
#include "../structural/sparse.h"
#include "internal.h"
#include "lab/platform.h"
#include <stdlib.h>
#include <stdio.h>
#include <string.h>
#include <math.h>
static const LabThermalMaterial *material(const LabProject *p,LabId id){for(size_t i=0;i<lab_thermal_material_count(p);i++){const LabThermalMaterial *m=lab_thermal_material_at(p,i);if(m->material==id)return m;}return NULL;}
/* Phase 25B latent heat: lm[i*P+k] and volume[i*P+k] are the latent mass rho L (J) and the volume of phase k lumped on node i;
   a node takes the phase of its largest latent mass (node_lm, node_volume, node_phase), its liquid fraction is node_f. */
typedef struct {size_t count;const LabThermalPhase *phase[32];double *lm,*volume,*node_lm,*node_volume,*node_f,*node_f_old;int *node_phase;} PhaseModel;
static double fraction(const LabThermalPhase *ph,double t){return t<=ph->solidus?0:t>=ph->liquidus?1:(t-ph->solidus)/(ph->liquidus-ph->solidus);}
/* the enthalpy u(T) = c T + Lm f(T) of a node of lumped capacity c, and its capacity du/dT (the mushy one from the solidus up) */
static double node_enthalpy(const PhaseModel *m,double c,size_t i,double t){return c*t+(m->node_phase[i]<0?0:m->node_lm[i]*fraction(m->phase[m->node_phase[i]],t));}
static double node_capacity(const PhaseModel *m,double c,size_t i,double t){
 if(m->node_phase[i]<0||m->node_lm[i]<=0)return c;
 const LabThermalPhase *ph=m->phase[m->node_phase[i]];return t>=ph->solidus&&t<ph->liquidus?c+m->node_lm[i]/(ph->liquidus-ph->solidus):c;
}
/* d'R(T + lambda d) on the free nodes, with kt = K T and kd = K d */
static double line_slope(const PhaseModel *m,const double *c,const unsigned char *fixed,size_t n,const double *t,const double *d,const double *u_old,const double *kt,const double *kd,const double *source,double dt,double lambda){
 double g=0;for(size_t i=0;i<n;i++)if(!fixed[i]&&d[i]!=0)g+=d[i]*((node_enthalpy(m,c[i],i,t[i]+lambda*d[i])-u_old[i])/dt+kt[i]+lambda*kd[i]-source[i]);return g;
}
static uint32_t root(uint32_t *parent,uint32_t i){while(parent[i]!=i){parent[i]=parent[parent[i]];i=parent[i];}return i;}
void lab_thermal_fem_destroy(LabThermalFemResult *r){if(r){free(r->liquid_fraction);lab_editor_destroy(r->definition);lab_fem_mesh_free(&r->mesh);free(r->temperature);free(r->reaction);free(r);}}
static LabResult solve(const LabFemLoadField *external,const LabProject *p,LabCadCache *cad,LabId id,const LabStructuralResult *plastic,double duration,LabComputeBackend backend,LabComputeCancel cancel,void *user,LabThermalFemResult **out){
 if(!p||!cad||!out)return lab_result(LAB_INVALID,id,"invalid thermal FEM request");
 *out=NULL;const LabThermalFemStudy *study=lab_thermal_fem_study(p,id);if(!study)return lab_result(LAB_NOT_FOUND,id,"thermal FEM study missing");
 LabSparseExecution execution={0};double start=lab_monotonic_seconds();LabThermalFemResult *r=calloc(1,sizeof *r);if(!r)return lab_result(LAB_OOM,id,"thermal FEM result");r->study=id;r->revision=lab_project_revision(p);LabSparse k={0},mass={0},a={0};PhaseModel phases={0};double *base_value=NULL,*phase_scratch=NULL,*newton=NULL;size_t *diag_at=NULL;unsigned char *mushy=NULL;bool ic0=false,factored=false;double *buffer=NULL;unsigned char *fixed=NULL,*anchor=NULL;uint32_t *parent=NULL;LabResult status=lab_fem_mesh(p,cad,study->mesh_study,&r->mesh);if(status.code)goto done;
 r->mesh_seconds=lab_monotonic_seconds()-start;
 r->definition=lab_editor_create();if(!r->definition||!lab_project_clone(&r->definition->project,p)){status=lab_result(LAB_OOM,id,"frozen thermal FEM definition");goto done;}
 size_t n=r->mesh.node_count;unsigned en=lab_fem_nodes(&r->mesh);r->temperature=malloc(n*sizeof(double));r->reaction=calloc(n,sizeof(double));buffer=calloc(n*5,sizeof(double));fixed=calloc(n,1);anchor=calloc(n,1);parent=malloc(n*sizeof *parent);
 if(!r->temperature||!r->reaction||!buffer||!fixed||!anchor||!parent){status=lab_result(LAB_OOM,id,"thermal FEM fields");goto done;}
 double *source=buffer,*rhs=source+n,*previous=rhs+n,*product=previous+n,*prescribed=product+n;
 for(size_t i=0;i<n;i++){parent[i]=(uint32_t)i;r->temperature[i]=study->initial_temperature;}
 for(size_t i=0;i<lab_thermal_phase_count(p)&&study->type;i++){if(phases.count==32){status=lab_result(LAB_LIMIT,id,"at most 32 phase-change materials");goto done;}phases.phase[phases.count++]=lab_thermal_phase_at(p,i);}
 if(phases.count){phase_scratch=calloc(n,sizeof(double));if(!phase_scratch){status=lab_result(LAB_OOM,id,"lumped capacity");goto done;}phases.lm=calloc(n*phases.count,sizeof(double));phases.volume=calloc(n*phases.count,sizeof(double));phases.node_lm=calloc(n,sizeof(double));phases.node_volume=calloc(n,sizeof(double));phases.node_f=calloc(n,sizeof(double));phases.node_f_old=calloc(n,sizeof(double));phases.node_phase=malloc(n*sizeof(int));
  if(!phases.lm||!phases.volume||!phases.node_lm||!phases.node_volume||!phases.node_f||!phases.node_f_old||!phases.node_phase){status=lab_result(LAB_OOM,id,"phase-change fields");goto done;}}
 status=fem_sparse_pattern_components(&r->mesh,1,&k);if(status.code)goto done;status=fem_sparse_pattern_components(&r->mesh,1,&mass);if(status.code)goto done;status=fem_sparse_pattern_components(&r->mesh,1,&a);if(status.code)goto done;
 for(size_t e=0;e<r->mesh.element_count;e++){
  const LabFemTet *t=r->mesh.elements+e;const LabStructuralRegion *region=lab_structural_region(p,t->region);const LabStructuralMaterial *elastic=lab_structural_material(p,region->material);const LabThermalMaterial *m=material(p,elastic->material);const LabMaterial *base=lab_material(p,elastic->material);
  if(!m||m->conductivity<=0){status=lab_result(LAB_REFERENCE_MISSING,t->region,"thermal FEM region requires positive k, density and cp");goto done;}
  LabVec3 points[4];for(unsigned j=0;j<4;j++)points[j]=r->mesh.nodes[t->node[j]];for(unsigned j=1;j<en;j++)parent[root(parent,t->node[j])]=root(parent,t->node[0]);
  double element_mass[10][10]={{0}};if(en==10){double dummy_k[30][30],dummy_t[30];status=lab_fem_quadratic_element(points,1,0,dummy_k,dummy_t,element_mass);if(status.code)goto done;}else for(unsigned i=0;i<4;i++)for(unsigned j=0;j<4;j++)element_mass[i][j]=t->volume*(i==j?.1:.05);
  for(unsigned i=0;i<en;i++)for(unsigned j=0;j<en;j++)lab_sparse_add(&mass,t->node[i],t->node[j],base->density*m->specific_heat*element_mass[i][j]);
  if(phases.count){double diag=0,volume=0;for(unsigned i=0;i<en;i++){diag+=element_mass[i][i];for(unsigned j=0;j<en;j++)volume+=element_mass[i][j];}
   for(unsigned i=0;i<en;i++)phase_scratch[t->node[i]]+=base->density*m->specific_heat*(diag>0?element_mass[i][i]*volume/diag:0);}   /* HRZ lumped capacity */
  for(size_t q=0;q<phases.count;q++)if(phases.phase[q]->material==elastic->material){double diag=0,volume=0;for(unsigned i=0;i<en;i++){diag+=element_mass[i][i];for(unsigned j=0;j<en;j++)volume+=element_mass[i][j];}
   for(unsigned i=0;i<en;i++){double lumped=diag>0?element_mass[i][i]*volume/diag:0;phases.lm[t->node[i]*phases.count+q]+=base->density*phases.phase[q]->latent_heat*lumped;phases.volume[t->node[i]*phases.count+q]+=lumped;}}
  const double high=.58541019662496845446,low=.13819660112501051518;
  for(unsigned q=0;q<4;q++){double l[4]={low,low,low,low},shape[10],gradient[10][3],volume;l[q]=high;status=lab_fem_shape(points,r->mesh.order,l,shape,gradient,&volume);if(status.code)goto done;for(unsigned i=0;i<en;i++){source[t->node[i]]+=study->source*shape[i]*volume*.25;for(unsigned j=0;j<en;j++){double dot=0;for(unsigned axis=0;axis<3;axis++)dot+=gradient[i][axis]*gradient[j][axis];lab_sparse_add(&k,t->node[i],t->node[j],m->conductivity*dot*volume*.25);}}}
 }
 if(plastic){
  const LabNonlinearResult *history=plastic->nonlinear;
  if(!history||!history->complete||!isfinite(duration)||duration<=0||!study->type||fabs(study->dt*study->steps-duration)>1e-12*duration||plastic->mesh.hash!=r->mesh.hash||plastic->mesh.node_count!=n||plastic->mesh.element_count!=r->mesh.element_count){status=lab_result(LAB_INVALID,id,"plastic heat requires a complete compatible mesh and transient duration matching the explicit pulse");goto done;}
  const LabProject *frozen=lab_project(plastic->definition);
  for(size_t e=0;e<r->mesh.element_count;e++){
   const LabFemTet *tet=r->mesh.elements+e;const LabStructuralRegion *region=lab_structural_region(frozen,tet->region);double beta=0;
   for(size_t j=0;j<lab_structural_plastic_count(frozen);j++){const LabStructuralPlastic *m=lab_structural_plastic_at(frozen,j);if(m->material==region->material)beta=m->heat_fraction;}
   LabVec3 corners[4];for(unsigned j=0;j<4;j++)corners[j]=r->mesh.nodes[tet->node[j]];
   for(unsigned q=0;q<history->quadrature;q++){
    double l[4],weight,shape[10],gradient[10][3],volume;lab_nonlinear_quadrature(r->mesh.order==2?2:1,q,l,&weight);
    status=lab_fem_shape(corners,r->mesh.order,l,shape,gradient,&volume);if(status.code)goto done;
    double heat=beta*history->state[e*history->quadrature+q].dissipation*weight*volume;r->plastic_heat_j+=heat;
    for(unsigned j=0;j<en;j++)source[tet->node[j]]+=heat*shape[j]/duration;
   }
  }
  r->plastic_source=plastic->study;r->plastic_revision=plastic->revision;r->plastic_duration_s=duration;
 }
 if(external){
  if(external->mesh_hash!=r->mesh.hash||external->count!=n||!external->values){status=lab_result(LAB_CONFLICT,id,"mapped heat requires matching thermal FEM mesh");goto done;}
  for(size_t i=0;i<n;i++){if(!isfinite(external->values[i])){status=lab_result(LAB_INVALID,id,"nonfinite mapped heat");goto done;}source[i]+=external->values[i];}
 }
 for(size_t ib=0;ib<lab_thermal_fem_bc_count(p);ib++){
  const LabThermalFemBC *bc=lab_thermal_fem_bc_at(p,ib);if(bc->study!=id)continue;size_t matches=0;
  for(size_t f=0;f<r->mesh.facet_count;f++){const LabFemFacet *face=r->mesh.facets+f;if(!lab_fem_facet_selected(&r->mesh,face,bc->region,bc->generator,bc->element,bc->selector,bc->role,bc->side,bc->axis,bc->coordinate,bc->tolerance))continue;matches++;unsigned fn=lab_fem_face_nodes(&r->mesh);
   if(bc->type==0){for(unsigned j=0;j<fn;j++){size_t node=face->node[j];if(fixed[node]&&prescribed[node]!=bc->temperature){status=lab_result(LAB_CONFLICT,bc->id,"conflicting fixed temperatures");goto done;}fixed[node]=anchor[node]=1;prescribed[node]=bc->temperature;}continue;}
   LabVec3 x=r->mesh.nodes[face->node[0]],y=r->mesh.nodes[face->node[1]],z=r->mesh.nodes[face->node[2]],normal=lab_cross(lab_sub(y,x),lab_sub(z,x));double area=.5*sqrt(lab_dot(normal,normal));
   const double points[]={.1127016653792583,.5,.8872983346207417},weights[]={5./18,4./9,5./18};
   for(unsigned q=0;q<3;q++)for(unsigned v=0;v<3;v++){double x0=points[q],y0=(1-x0)*points[v],l[3]={1-x0-y0,x0,y0},shape[6]={0},weight=2*area*weights[q]*weights[v]*(1-x0);for(unsigned j=0;j<3;j++)shape[j]=fn==6?l[j]*(2*l[j]-1):l[j];if(fn==6)for(unsigned j=0;j<3;j++)shape[3+j]=4*l[j]*l[(j+1)%3];
    for(unsigned i=0;i<fn;i++){size_t node=face->node[i];source[node]+=weight*shape[i]*(bc->type==1?bc->flux:bc->coefficient*bc->temperature);if(bc->type==2&&bc->coefficient>0){anchor[node]=1;for(unsigned j=0;j<fn;j++)lab_sparse_add(&k,node,face->node[j],weight*bc->coefficient*shape[i]*shape[j]);}}
   }
  }
  if(!matches){status=lab_result(LAB_REFERENCE_MISSING,bc->id,"thermal FEM boundary selects no facets");goto done;}
 }
 if(!study->type){for(size_t i=0;i<n;i++)if(anchor[i])anchor[root(parent,(uint32_t)i)]=1;for(size_t i=0;i<n;i++)if(!anchor[root(parent,(uint32_t)i)]){status=lab_result(LAB_FEM_SINGULAR,id,"steady thermal component has no fixed temperature/convection reference");goto done;}}
 /* Phase 25B: with phase change the capacity is lumped (HRZ), as phase-change codes do: the source-based update below assumes a
    node's temperature answers its own latent term through A_ii, which a consistent mass matrix breaks, and lumping avoids the
    spurious undershoots of a consistent capacity next to a sharp front. Studies without phase change keep the consistent matrix. */
 if(phases.count)for(size_t i=0;i<n;i++)for(size_t q=mass.row[i];q<mass.row[i+1];q++)mass.value[q]=mass.col[q]==i?phase_scratch[i]:0;
 for(size_t i=0;i<a.nnz;i++)a.value[i]=k.value[i]+(study->type?mass.value[i]/study->dt:0);
 for(size_t i=0;i<n;i++)for(size_t j=a.row[i];j<a.row[i+1];j++)if(a.col[j]==i)a.diagonal[i]=a.value[j];
 if(phases.count){base_value=malloc(a.nnz*sizeof(double));diag_at=malloc(n*sizeof *diag_at);newton=malloc(4*n*sizeof(double));mushy=calloc(n,1);if(!base_value||!diag_at||!newton||!mushy){status=lab_result(LAB_OOM,id,"phase-change workspace");goto done;}
  for(size_t i=0;i<n;i++){diag_at[i]=SIZE_MAX;for(size_t j=a.row[i];j<a.row[i+1];j++)if(a.col[j]==i)diag_at[i]=j;if(diag_at[i]==SIZE_MAX){status=lab_result(LAB_INVARIANT,id,"thermal matrix without diagonal");goto done;}}}
 if(phases.count)for(size_t i=0;i<n;i++){
  phases.node_phase[i]=-1;double best=0;
  for(size_t q=0;q<phases.count;q++){double lm=phases.lm[i*phases.count+q];phases.node_lm[i]+=lm;phases.node_volume[i]+=phases.volume[i*phases.count+q];if(lm>best){best=lm;phases.node_phase[i]=(int)q;}}
  phases.node_f[i]=phases.node_phase[i]<0?0:fraction(phases.phase[phases.node_phase[i]],r->temperature[i]);
 }
 const LabStructuralStudy *mesh_study=lab_structural_study(p,study->mesh_study);if(phases.count)memcpy(base_value,a.value,a.nnz*sizeof(double));
 ic0=mesh_study->preconditioner&&backend!=LAB_COMPUTE_CUDA;
 if(!phases.count){   /* with phase change the tangent is factored inside the step loop */
  if(ic0){status=lab_sparse_ic0(&a,fixed);if(status.code)goto done;}
  status=lab_sparse_execution_init(&execution,&a,fixed,backend);if(status.code)goto done;execution.cancel=cancel;execution.cancel_user=user;
 }
 r->assembly_seconds=lab_monotonic_seconds()-start-r->mesh_seconds;
 unsigned steps=study->type?study->steps:1;
 for(unsigned step=0;step<steps;step++){
  memcpy(previous,r->temperature,n*sizeof(double));if(study->type)lab_sparse_multiply(&mass,previous,product,NULL);else memset(product,0,n*sizeof(double));
  if(phases.count){
   /* Phase 25B: backward Euler with latent heat. With the lumped capacity c and latent mass Lm of a node, its enthalpy is
      u(T) = c T + Lm f(T), and the step solves R(T) = (u(T) - u_old)/dt + K T - s = 0 on the free nodes. R is the gradient of the
      strictly convex energy Phi(T) = T'KT/2 + sum_i (U_i(T_i) - (u_old_i + s_i dt) T_i)/dt, U_i' = u_i, so the step is a
      generalized Newton iteration (K + diag(u'(T))/dt) d = -R with an exact line search on Phi along d: every iteration lowers Phi,
      whatever the kinks of f at the solidus and the liquidus, and once every node sits on its final branch the full step is taken
      and the iteration ends. Converged when no node moves by more than 1e-8 K; refused after 200 iterations.
      The linear solves are inexact while the iterate is far: relative tolerance 1e-3 x the last move (K), between the study tolerance
      and 1e-6. PCG stopped early still gives a descent direction for Phi, and the last iterations, whose moves are tiny, solve to the
      study tolerance. On the Stefan test this halves the PCG iterations with the same Newton count and the same front. */
   double *u_old=newton,*kt=u_old+n,*dT=kt+n,*kd=dT+n;
   memcpy(phases.node_f_old,phases.node_f,n*sizeof(double));
   for(size_t i=0;i<n;i++){u_old[i]=phase_scratch[i]*previous[i]+phases.node_lm[i]*phases.node_f_old[i];if(fixed[i])r->temperature[i]=prescribed[i];}
   bool converged=false;unsigned it=0;double last_move=INFINITY;
   for(;it<200&&!converged;it++){
    lab_sparse_multiply(&k,r->temperature,kt,NULL);
    for(size_t i=0;i<n;i++)rhs[i]=fixed[i]?0:-((node_enthalpy(&phases,phase_scratch[i],i,r->temperature[i])-u_old[i])/study->dt+kt[i]-source[i]);
    /* the tangent depends only on which nodes are mushy: rebuild and refactor it only when that set changes */
    bool changed=!factored;
    for(size_t i=0;i<n;i++){unsigned char m=!fixed[i]&&node_capacity(&phases,phase_scratch[i],i,r->temperature[i])>phase_scratch[i];if(m!=mushy[i]){mushy[i]=m;changed=true;}}
    if(changed){
     for(size_t q=0;q<a.nnz;q++)a.value[q]=base_value[q];
     for(size_t i=0;i<n;i++){a.value[diag_at[i]]+=(node_capacity(&phases,phase_scratch[i],i,r->temperature[i])-phase_scratch[i])/study->dt;a.diagonal[i]=a.value[diag_at[i]];}
     lab_sparse_execution_free(&execution);if(ic0){status=lab_sparse_ic0(&a,fixed);if(status.code)goto done;}
     status=lab_sparse_execution_init(&execution,&a,fixed,backend);if(status.code)goto done;execution.cancel=cancel;execution.cancel_user=user;factored=true;r->phase_factorizations++;
    }
    memset(dT,0,n*sizeof(double));
    double linear_start=lab_monotonic_seconds();unsigned iterations;double residual;status=lab_sparse_execution_solve(&execution,rhs,dT,fmax(study->tolerance,fmin(1e-6,1e-3*last_move)),study->iterations,&iterations,&residual);r->linear_seconds+=lab_monotonic_seconds()-linear_start;r->iterations+=iterations;r->residual=fmax(r->residual,residual);if(status.code)goto done;
    /* exact line search: g(lambda) = d'R(T + lambda d) is nondecreasing; take lambda = 1 when g(1) <= 0, else its root in (0,1) */
    lab_sparse_multiply(&k,dT,kd,NULL);
    double lambda=1;
    if(line_slope(&phases,phase_scratch,fixed,n,r->temperature,dT,u_old,kt,kd,source,study->dt,1)>0){
     double lo=0,hi=1;
     for(int b=0;b<60;b++){double mid=.5*(lo+hi);if(line_slope(&phases,phase_scratch,fixed,n,r->temperature,dT,u_old,kt,kd,source,study->dt,mid)>0)hi=mid;else lo=mid;}
     lambda=hi;
    }
    double move=0;
    for(size_t i=0;i<n;i++)if(!fixed[i]){r->temperature[i]+=lambda*dT[i];move=fmax(move,fabs(lambda*dT[i]));}
    converged=move<=1e-8;last_move=move;
   }
   r->phase_iterations+=it;
   if(!converged){status=lab_result(LAB_FEM_NONCONVERGENCE,id,"phase-change Newton iterations did not converge in 200 iterations: reduce dt");goto done;}
   for(size_t i=0;i<n;i++)if(phases.node_phase[i]>=0)phases.node_f[i]=fraction(phases.phase[phases.node_phase[i]],r->temperature[i]);
  }else{
  for(size_t i=0;i<n;i++){rhs[i]=source[i]+(study->type?product[i]/study->dt:0);if(fixed[i])r->temperature[i]=prescribed[i];else for(size_t j=a.row[i];j<a.row[i+1];j++)if(fixed[a.col[j]])rhs[i]-=a.value[j]*prescribed[a.col[j]];}
  double linear_start=lab_monotonic_seconds();unsigned iterations;double residual;status=lab_sparse_execution_solve(&execution,rhs,r->temperature,study->tolerance,study->iterations,&iterations,&residual);r->linear_seconds+=lab_monotonic_seconds()-linear_start;r->iterations+=iterations;r->residual=fmax(r->residual,residual);if(status.code)goto done;
  }
  if(phases.count){double *keep=a.value;a.value=base_value;lab_sparse_multiply(&a,r->temperature,r->reaction,NULL);a.value=keep;}else lab_sparse_multiply(&a,r->temperature,r->reaction,NULL);double net=0,scale=0;for(size_t i=0;i<n;i++){r->reaction[i]-=source[i]+(study->type?product[i]/study->dt:0);if(phases.count)r->reaction[i]+=phases.node_lm[i]/study->dt*(phases.node_f[i]-phases.node_f_old[i]);if(!fixed[i])net+=r->reaction[i];scale+=fabs(source[i]);if(!isfinite(r->temperature[i])||r->temperature[i]<=0){status=lab_result(LAB_EVALUATION,id,"nonphysical/nonfinite thermal FEM temperature");goto done;}}
  r->balance=fmax(r->balance,fabs(net)/fmax(scale,1));
  if(study->type){lab_sparse_multiply(&k,r->temperature,product,NULL);double input=0;for(size_t i=0;i<n;i++)input+=source[i]-product[i]+(fixed[i]?r->reaction[i]:0);r->heat_input+=study->dt*input;r->time+=study->dt;}r->steps++;
 }
 r->minimum=INFINITY;r->maximum=-INFINITY;for(size_t i=0;i<n;i++){r->minimum=fmin(r->minimum,r->temperature[i]);r->maximum=fmax(r->maximum,r->temperature[i]);previous[i]=r->temperature[i]-study->initial_temperature;}lab_sparse_multiply(&mass,previous,product,NULL);for(size_t i=0;i<n;i++)r->energy+=product[i];
 if(phases.count){r->liquid_fraction=calloc(n,sizeof(double));if(!r->liquid_fraction){status=lab_result(LAB_OOM,id,"liquid fraction field");goto done;}
  for(size_t i=0;i<n;i++){if(phases.node_phase[i]<0)continue;double f0=fraction(phases.phase[phases.node_phase[i]],study->initial_temperature);
   r->latent_energy+=phases.node_lm[i]*(phases.node_f[i]-f0);r->molten_volume+=phases.node_volume[i]*phases.node_f[i];r->liquid_fraction[i]=phases.node_f[i];}
  r->energy+=r->latent_energy;}
 for(size_t e=0;e<r->mesh.element_count;e++){const LabStructuralRegion *region=lab_structural_region(p,r->mesh.elements[e].region);const LabThermalMaterial *m=material(p,lab_structural_material(p,region->material)->material);for(unsigned j=0;j<en;j++){double t=r->temperature[r->mesh.elements[e].node[j]];if(t<m->minimum_temperature||t>m->maximum_temperature)r->warnings|=1;}}
 r->compute=execution.stats;
 r->seconds=lab_monotonic_seconds()-start;*out=r;r=NULL;status=lab_result(LAB_OK,id,"spatial thermal FEM converged");
 done:free(phases.lm);free(phases.volume);free(phases.node_lm);free(phases.node_volume);free(phases.node_f);free(phases.node_f_old);free(phases.node_phase);free(base_value);free(diag_at);free(phase_scratch);free(newton);free(mushy);lab_sparse_execution_free(&execution);lab_sparse_free(&k);lab_sparse_free(&mass);lab_sparse_free(&a);free(buffer);free(fixed);free(anchor);free(parent);lab_thermal_fem_destroy(r);return status;
}

LabResult lab_thermal_fem_solve(const LabProject *p,LabCadCache *cad,LabId id,LabThermalFemResult **out){return lab_thermal_fem_solve_compute(p,cad,id,LAB_COMPUTE_CPU,out);}

LabResult lab_thermal_fem_solve_compute(const LabProject *p,LabCadCache *cad,LabId study,LabComputeBackend backend,LabThermalFemResult **out){return lab_thermal_fem_solve_controlled(p,cad,study,backend,NULL,NULL,out);}

LabResult lab_thermal_fem_solve_controlled(const LabProject *p,LabCadCache *cad,LabId study,LabComputeBackend backend,LabComputeCancel cancel,void *user,LabThermalFemResult **out){return solve(NULL,p,cad,study,NULL,0,backend,cancel,user,out);}
LabResult lab_thermal_fem_solve_plastic_heat(const LabProject *p,LabCadCache *cad,LabId study,const LabStructuralResult *plastic,double duration,LabComputeBackend backend,LabComputeCancel cancel,void *user,LabThermalFemResult **out){if(!plastic)return lab_result(LAB_INVALID,study,"plastic source result required");return solve(NULL,p,cad,study,plastic,duration,backend,cancel,user,out);}

LabResult lab_thermal_fem_solve_heat_field(const LabProject *p,LabCadCache *cad,LabId study,const LabFemLoadField *load,LabComputeBackend backend,LabThermalFemResult **out){
 if(!load)return lab_result(LAB_INVALID,study,"mapped heat field required");
 return solve(load,p,cad,study,NULL,0,backend,NULL,NULL,out);
}
