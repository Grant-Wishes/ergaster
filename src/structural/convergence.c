#include "internal.h"
#include "lab/reduced_structural.h"
#include "lab/submodel.h"
#include "lab/structural_metrics.h"
#include <math.h>
#include <string.h>
/* Compare definitions with only the studied mesh density controls normalized.
   Conservative byte comparison may reject semantically equivalent encodings;
   it must never label different loads/designs a mesh convergence sequence. */
static bool compatible(const LabStructuralResult *a,const LabStructuralResult *b){
 if(!a||!b||a->study!=b->study||!a->definition||!b->definition)return false;
 if((a->submodel!=NULL)!=(b->submodel!=NULL))return false;
 if(a->submodel&&(a->submodel->global_definition_hash!=b->submodel->global_definition_hash||a->submodel->global_mesh_hash!=b->submodel->global_mesh_hash||a->submodel->global_revision!=b->submodel->global_revision))return false;
 const LabProject *x=lab_project(a->definition),*y=lab_project(b->definition);
#define SAME(table,type) if(x->table##_count!=y->table##_count)return false;for(size_t i=0;i<x->table##_count;i++){type u=x->table[i],v=y->table[i];if(sizeof(type)==sizeof(LabStructuralStudy)&&!strcmp(#table,"structural_studies")){LabStructuralStudy *p=(LabStructuralStudy*)&u,*q=(LabStructuralStudy*)&v;if(p->id==a->study){p->size=q->size;p->minimum_size=q->minimum_size;p->refinement=q->refinement;p->thin_layers=q->thin_layers;}}if(memcmp(&u,&v,sizeof u))return false;}
 LAB_TABLES(SAME)
#undef SAME
 for(size_t i=0;i<lab_structural_region_count(x);i++){LabId region=lab_structural_region_at(x,i)->id;double ta=NAN,tb=NAN;for(size_t j=0;j<a->mesh.element_count;j++)if(a->mesh.elements[j].region==region){ta=a->elements[j].temperature;break;}for(size_t j=0;j<b->mesh.element_count;j++)if(b->mesh.elements[j].region==region){tb=b->elements[j].temperature;break;}if(isfinite(ta)!=isfinite(tb)||(isfinite(ta)&&ta!=tb))return false;}
 return true;
}
LabResult lab_structural_convergence(const LabStructuralResult *const *results,size_t count,double tolerance,LabFemConvergence *out){
 if(!results||!out||count<2||count>16||!isfinite(tolerance)||tolerance<=0||tolerance>=1)return lab_result(LAB_INVALID,0,"convergence needs 2..16 results and relative tolerance (0,1)");
 memset(out,0,sizeof *out);out->count=count;out->threshold=tolerance;
 for(size_t i=0;i<count;i++){const LabStructuralResult *r=results[i];if(!r||r->mode_count)return lab_result(LAB_INVALID,0,"static displacement convergence results required");if(i&&(!compatible(results[0],r)||lab_structural_element_count(r)<=lab_structural_element_count(results[i-1])))return lab_result(LAB_CONFLICT,r->study,"convergence requires identical design/material/loads/temperature with increasing mesh density");out->elements[i]=lab_structural_element_count(r);out->dofs[i]=r->diagnostics.dofs;out->displacement[i]=r->diagnostics.maximum_displacement;out->stress[i]=r->diagnostics.maximum_stress;if(i)out->relative_change[i]=fabs(out->displacement[i]-out->displacement[i-1])/fmax(fabs(out->displacement[i]),1e-30);}
 LabVerificationStudy study={.version=1,.target=results[0]->study,.kind=LAB_REFINE_SPACE,.count=count,.metric="maximum displacement",.unit="m",.relative_tolerance=tolerance};
 for(size_t i=0;i<count;i++){const LabStructuralResult *r=results[i];const LabStructuralStudy *settings=lab_structural_study(lab_project(r->definition),r->study);study.levels[i]=(LabVerificationLevel){.resolution=settings->thin_layers?lab_structural_mean_wall_thickness(r)/settings->thin_layers:ldexp(settings->size,-(int)settings->refinement),.value=r->diagnostics.maximum_displacement,.residual=r->diagnostics.residual,.solver_tolerance=settings->tolerance,.balance=r->diagnostics.equilibrium,.balance_tolerance=1e-6,.converged=true,.balance_measured=true,.solver_version=LAB_FEM_SOLVER_VERSION,.model_version=LAB_STRUCTURAL_MODEL_VERSION,.warnings=r->diagnostics.warnings&~16u};}
 LabResult evaluated=lab_verification_evaluate(&study,&out->evidence);if(evaluated.code)return evaluated;
 out->converged=out->evidence.criterion_met&&!(out->evidence.warnings&(LAB_VERIFY_FAILED_SOLVER|LAB_VERIFY_BALANCE_FAILED));return lab_result(LAB_OK,results[0]->study,out->converged?"displacement criterion met over two refinements; not a peak stress claim":"mesh convergence criterion not yet met");
}
