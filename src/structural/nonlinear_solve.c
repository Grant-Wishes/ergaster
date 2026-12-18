#include "nonlinear_driver.h"
#include "selection.h"
#include "internal.h"
#include "lab/general_solver.h"
#include "lab/platform.h"
#include <math.h>
#include <stdlib.h>
#include <string.h>


void lab_nonlinear_result_destroy(LabNonlinearResult *r){
    if(!r)return;
    free(r->modes);free(r->state);free(r->shell_state);free(r->plastic_field);free(r->strain);free(r->stress);free(r->yield_stress);free(r->contact_gap);free(r->contact_pressure);free(r->increments);free(r);
}
/* A shell rotation is dimensionless and its conjugate is a moment. Scale
   both with the fixed reference bounding-box length, preserving virtual work. */
static double displacement_norm(const Nonlinear *n,const double *v){
 double value=0;for(size_t i=0;i<n->matrix->n;i++)value=hypot(value,v[i]*(n->result->reduced&&i%6>=3?n->length:1));return value;
}
static double force_norm(const Nonlinear *n,const double *v){
 double value=0;for(size_t i=0;i<n->matrix->n;i++)value=hypot(value,v[i]/(n->result->reduced&&i%6>=3?n->length:1));return value;
}
static LabResult contact(Nonlinear *n){
    double started=lab_monotonic_seconds();LabStructuralResult *r=n->result;LabNonlinearResult *history=r->nonlinear;
    size_t nodes=r->mesh.node_count;history->contact_energy=0;
    if(n->contact_count)r->diagnostics.warnings|=512;
    memset(history->contact_gap,0,nodes*sizeof(double));memset(history->contact_pressure,0,nodes*sizeof(double));
    size_t slot=0;
    for(size_t c=0;c<n->project->structural_contacts_count;c++){
        const LabStructuralContact *def=n->project->structural_contacts+c;if(def->study!=r->study)continue;
        const LabStructuralRegion *region=lab_structural_region(n->project,def->region);
        const LabStructuralMaterial *mat=lab_structural_material(n->project,region->material);
        double penalty=def->penalty?def->penalty:10*mat->young/r->mesh.minimum_edge,normal[3]={def->nx,def->ny,def->nz};
        if(penalty>1e4*mat->young/r->mesh.minimum_edge)r->diagnostics.warnings|=2048;
        const double *areas=n->contact_area+slot++*nodes;
        for(size_t i=0;i<nodes;i++)if(areas[i]>0){
            LabVec3 x=r->mesh.nodes[i];double gap=def->nx*x.x+def->ny*x.y+def->nz*x.z-def->offset;
            for(unsigned a=0;a<3;a++)gap+=normal[a]*r->displacement[3*i+a];
            history->contact_gap[i]=gap;
            if(gap>=0)continue;
            history->contact_pressure[i]=-penalty*gap;
            if(-gap>.01*r->mesh.minimum_edge)r->diagnostics.warnings|=1024;
            history->contact_energy+=.5*penalty*areas[i]*gap*gap;
            for(unsigned a=0;a<3;a++){
                n->internal[3*i+a]+=penalty*areas[i]*gap*normal[a];
                for(unsigned b=0;b<3;b++)lab_sparse_add(n->matrix,3*i+a,3*i+b,penalty*areas[i]*normal[a]*normal[b]);
            }
        }
    }
    history->contact_seconds+=lab_monotonic_seconds()-started;
    return lab_result(LAB_OK,r->study,"frictionless rigid-plane contact updated");
}
/* The shell CSR pattern is node-blocked: every row of a node lists the same
   neighbour nodes, six consecutive columns each. One search per (node, neighbour)
   replaces 36 per-entry searches; a failed layout check falls back to lab_sparse_add. */
static void scatter_element(LabSparse *a,const uint32_t node[4],const double *tangent){
 for(unsigned an=0;an<4;an++){
  size_t first=6*(size_t)node[an],begin=a->row[first],length=a->row[first+1]-begin;bool regular=true;
  for(unsigned c=1;c<6;c++)regular=regular&&a->row[first+c+1]-a->row[first+c]==length;
  for(unsigned bn=0;bn<4;bn++){
   size_t lo=begin,hi=begin+length,column=6*(size_t)node[bn];
   while(lo<hi){size_t mid=lo+(hi-lo)/2;if(a->col[mid]<column)lo=mid+1;else hi=mid;}
   size_t offset=lo-begin;
   regular=regular&&lo<begin+length&&a->col[lo]==column&&offset+6<=length&&a->col[lo+5]==column+5;
   for(unsigned c=0;c<6;c++)for(unsigned d=0;d<6;d++){
    double v=tangent[24*(6*an+c)+6*bn+d];
    if(regular)a->value[a->row[first+c]+offset+d]+=v;else lab_sparse_add(a,first+c,column+d,v);
   }
  }
 }
}
static LabResult assemble_shell(Nonlinear *n){
 double started=lab_monotonic_seconds();LabStructuralResult *r=n->result;LabNonlinearResult *h=r->nonlinear;
 const LabReducedMesh *mesh=&r->reduced->mesh;
 if(!lab_nonlinear_shell_table_matches(n->shell,mesh))return lab_result(LAB_INVARIANT,r->study,"nonlinear shell reference cache does not match the mesh");
 memset(n->matrix->value,0,n->matrix->nnz*sizeof(double));memset(n->internal,0,n->matrix->n*sizeof(double));
 h->minimum_jacobian=INFINITY;h->membrane_energy=h->bending_energy=h->shear_energy=h->drilling_energy=0;
 h->plastic_work=h->dissipation=h->hardening_energy=h->maximum_plastic_strain=h->yield_ratio=h->maximum_total_strain=h->shear_ratio=0;
 r->diagnostics.strain_energy=r->diagnostics.maximum_stress=0;
 const size_t per_element=4*(size_t)n->layers;
 for(size_t e=0;e<mesh->element_count;e++){
  if(n->cancel&&n->cancel(n->user))return lab_result(LAB_CANCELLED,r->study,"nonlinear shell assembly cancelled");
  const LabReducedElement *element=mesh->elements+e;
  const LabStructuralMaterial *mat=lab_structural_material(n->project,lab_structural_region(n->project,element->region)->material);
  LabVec3 points[4];double u[24];for(unsigned a=0;a<4;a++){points[a]=mesh->nodes[element->node[a]];memcpy(u+6*a,r->displacement+6*element->node[a],6*sizeof(double));}
  /* An invalid reference has no table entry: the self-contained call reproduces its exact error. */
  const LabNonlinearShellReference *reference=lab_nonlinear_shell_table_element(n->shell,e);
  const bool plastic=reference&&lab_nonlinear_shell_plastic(reference);
  LabNonlinearShellElement local;
  LabResult status=plastic?lab_nonlinear_shell_evaluate_plastic(reference,u,h->shell_state+e*per_element,n->layer_trial+e*per_element,&local):
   reference?lab_nonlinear_shell_evaluate(reference,u,&local):lab_nonlinear_shell_element(points,element->thickness,mat->young,mat->poisson,u,&local);
  if(status.code){status.id=element->region;return status;}
  r->reduced->elements[e]=local.stress;h->minimum_jacobian=fmin(h->minimum_jacobian,local.minimum_area_ratio);
  h->membrane_energy+=local.energy[0];h->bending_energy+=local.energy[1];h->shear_energy+=local.energy[2];h->drilling_energy+=local.energy[3];
  for(unsigned i=0;i<4;i++)r->diagnostics.strain_energy+=local.energy[i];
  r->diagnostics.maximum_stress=fmax(r->diagnostics.maximum_stress,local.stress.maximum_stress);
  /* Shell section resultants remain authoritative; tensor slots are the local
     midsurface plane stress, not a fictitious through-thickness integration. */
  h->stress[6*e]=local.stress.mid[0];h->stress[6*e+1]=local.stress.mid[1];h->stress[6*e+3]=local.stress.mid[2];
  h->strain[6*e]=(local.stress.mid[0]-mat->poisson*local.stress.mid[1])/mat->young;
  h->strain[6*e+1]=(local.stress.mid[1]-mat->poisson*local.stress.mid[0])/mat->young;
  h->strain[6*e+3]=2*(1+mat->poisson)*local.stress.mid[2]/mat->young;
  if(plastic){
   /* Layered J2: the history lives in the layers; the tensor slots above are the mid-surface plane stress of the layers, the strain slots an elastic estimate from it (not the total strain). */
   h->plastic_work+=local.plastic_work;h->dissipation+=local.dissipation;h->hardening_energy+=local.hardening_energy;
   h->maximum_plastic_strain=fmax(h->maximum_plastic_strain,local.maximum_kappa);h->yield_ratio=fmax(h->yield_ratio,local.maximum_trial_ratio);
   h->maximum_total_strain=fmax(h->maximum_total_strain,local.maximum_total_strain);h->plastic_field[e]=local.maximum_kappa;
   /* transverse shear is elastic by declaration: its von Mises equivalent (parabolic profile, peak 3/2 Q/t) against the initial yield stress is the diagnostic of that assumption */
   h->shear_ratio=fmax(h->shear_ratio,1.5*sqrt(3.)*hypot(local.stress.shear[0],local.stress.shear[1])/(element->thickness*n->yield_reference));
   r->diagnostics.warnings|=512;
   if(local.maximum_total_strain>LAB_SHELL_STRAIN_FIELD)r->diagnostics.warnings|=128;
   if(local.maximum_kappa>n->plastic_limit)r->diagnostics.warnings|=256;
  }else
  if(fmax(fabs(h->strain[6*e]),fmax(fabs(h->strain[6*e+1]),.5*fabs(h->strain[6*e+3])))>.02)r->diagnostics.warnings|=128;
  for(unsigned a=0;a<24;a++)n->internal[6*element->node[a/6]+a%6]+=local.force[a];
  scatter_element(n->matrix,element->node,local.tangent);
 }
 h->assembly_seconds+=lab_monotonic_seconds()-started;return lab_result(LAB_OK,r->study,"nonlinear shell energy gradient/Hessian assembled");
}
/* Phase 25A. The tangent of the state the last assemble reached, for the questions that are about the STATE and not about the step: is it stable, where does the path go next. The algorithmic tangent of
   a plastic layer carries the factor 1 - 3 mu dkappa / q of the increment that produced it (about 30 % for a plastic strain increment of 1e-3), so it is softer than what an infinitesimal continuation sees,
   and a predictor or an inertia taken from it would be wrong by a finite amount however small the next step. Here every plastic element is evaluated again with the layer history the last assemble produced
   AS the committed history, at the same displacement: the layers on their yield surface return the continuum elastoplastic tangent (the on-surface rule of shell_plastic.h), the others the elastic one.
   Only the matrix is written; the forces, the totals and the trial history of the last assemble (the candidate of the next commit) are untouched. */
static LabResult assemble_continuum(Nonlinear *n){
 LabStructuralResult *r=n->result;const LabReducedMesh *mesh=&r->reduced->mesh;
 memset(n->matrix->value,0,n->matrix->nnz*sizeof(double));
 const size_t per_element=4*(size_t)n->layers;
 for(size_t e=0;e<mesh->element_count;e++){
  if(n->cancel&&n->cancel(n->user))return lab_result(LAB_CANCELLED,r->study,"nonlinear shell assembly cancelled");
  const LabReducedElement *element=mesh->elements+e;
  LabVec3 points[4];double u[24];for(unsigned a=0;a<4;a++){points[a]=mesh->nodes[element->node[a]];memcpy(u+6*a,r->displacement+6*element->node[a],6*sizeof(double));}
  const LabNonlinearShellReference *reference=lab_nonlinear_shell_table_element(n->shell,e);
  const LabStructuralMaterial *mat=lab_structural_material(n->project,lab_structural_region(n->project,element->region)->material);
  LabNonlinearShellElement local;
  LabResult status=reference&&lab_nonlinear_shell_plastic(reference)?lab_nonlinear_shell_evaluate_plastic(reference,u,n->layer_trial+e*per_element,n->layer_scratch+e*per_element,&local):
   reference?lab_nonlinear_shell_evaluate(reference,u,&local):lab_nonlinear_shell_element(points,element->thickness,mat->young,mat->poisson,u,&local);
  if(status.code){status.id=element->region;return status;}
  scatter_element(n->matrix,element->node,local.tangent);
 }
 return lab_result(LAB_OK,r->study,"continuum tangent of the reached state");
}
static LabResult assemble(Nonlinear *n,double thermal);
static LabResult assemble_stability(Nonlinear *n,double thermal){
 LabResult status=assemble(n,thermal);if(status.code||!n->plastic)return status;
 return assemble_continuum(n);
}
static LabResult assemble(Nonlinear *n,double thermal){
    if(n->result->reduced)return assemble_shell(n);
    double started=lab_monotonic_seconds();LabStructuralResult *r=n->result;LabNonlinearResult *h=r->nonlinear;
    const LabFemMesh *mesh=&r->mesh;unsigned nodes=lab_fem_nodes(mesh),points=h->quadrature;
    memset(n->matrix->value,0,n->matrix->nnz*sizeof(double));memset(n->internal,0,n->matrix->n*sizeof(double));
    h->maximum_plastic_strain=h->plastic_work=h->dissipation=h->plastic_heat=h->hardening_energy=0;h->minimum_jacobian=INFINITY;
    r->diagnostics.strain_energy=r->diagnostics.maximum_stress=0;
    for(size_t e=0;e<mesh->element_count;e++){
        if(n->cancel&&n->cancel(n->user))return lab_result(LAB_CANCELLED,r->study,"nonlinear assembly cancelled; accepted material history unchanged");
        const LabFemTet *t=mesh->elements+e;const LabStructuralRegion *region=lab_structural_region(n->project,t->region);
        const LabStructuralMaterial *m=lab_structural_material(n->project,region->material);
        const LabStructuralPlastic *plastic=lab_nonlinear_plastic(n->project,region->material);
        LabVec3 corners[4];double u[30]={0};LabConstitutiveProperties properties[14];
        for(unsigned a=0;a<4;a++)corners[a]=mesh->nodes[t->node[a]];
        for(unsigned a=0;a<nodes;a++)for(unsigned b=0;b<3;b++)u[3*a+b]=r->displacement[3*t->node[a]+b];
        double temp_average=0;
        for(unsigned q=0;q<points;q++){
            double l[4],weight,shape[10],g[10][3],volume;lab_nonlinear_quadrature(mesh->order==2?2:1,q,l,&weight);
            double temperature=n->temperatures[e];
            if(r->temperature_field){
                LabResult status=lab_fem_shape(corners,mesh->order,l,shape,g,&volume);if(status.code)return status;
                temperature=0;for(unsigned a=0;a<nodes;a++)temperature+=shape[a]*r->temperature_field[t->node[a]];
            }
            temperature=m->reference_temperature+thermal*(temperature-m->reference_temperature);
            bool clamped;LabResult status=lab_nonlinear_properties(n->project,m->id,temperature,properties+q,&clamped);if(status.code)return status;
            /* Include actual local/table-driven thermal loading even when the
               scalar alpha is zero. This scale depends on prescribed physics,
               never on the Newton residual or trial displacement. */
            n->force_scale=fmax(n->force_scale,fabs(properties[q].young*properties[q].thermal_strain)*n->length*n->length);
            if(clamped)r->diagnostics.warnings|=32;
            if(properties[q].poisson>.45)r->diagnostics.warnings|=1;
            temp_average+=weight*temperature;
        }
        LabNonlinearElement element;double material_started=lab_monotonic_seconds();
        LabResult status=lab_nonlinear_element(corners,mesh->order==2?2:1,n->settings.geometric!=0,u,properties,h->state+e*points,&element);
        h->constitutive_seconds+=lab_monotonic_seconds()-material_started;if(status.code){status.id=t->region;return status;}
        h->minimum_jacobian=fmin(h->minimum_jacobian,element.minimum_jacobian);
        if(element.maximum_strain>(n->settings.geometric?.1:.02))r->diagnostics.warnings|=128;
        if(element.minimum_jacobian<.2)r->diagnostics.warnings|=2;
        LabFemElementResult *out=r->elements+e;memset(out,0,sizeof *out);out->temperature=temp_average;
        for(unsigned q=0;q<points;q++){
            double l[4],weight;lab_nonlinear_quadrature(mesh->order==2?2:1,q,l,&weight);
            const LabMaterialTrial *ip=element.integration+q;size_t at=e*points+q;n->trial[at]=ip->state;h->yield_stress[at]=ip->yield_stress;
            memcpy(h->strain+6*at,element.strain[q],6*sizeof(double));memcpy(h->stress+6*at,element.cauchy[q],6*sizeof(double));
            h->maximum_plastic_strain=fmax(h->maximum_plastic_strain,ip->state.equivalent_plastic_strain);
            h->plastic_work+=weight*element.volume*ip->state.plastic_work;h->dissipation+=weight*element.volume*ip->state.dissipation;
            h->hardening_energy+=weight*element.volume*ip->hardening_energy;
            if(plastic)r->diagnostics.warnings|=512;
            if(plastic)h->plastic_heat+=plastic->heat_fraction*weight*element.volume*ip->state.dissipation;
            r->diagnostics.strain_energy+=weight*element.volume*ip->elastic_energy;
            if(ip->validity_warning)r->diagnostics.warnings|=256;
            for(unsigned k=0;k<6;k++){out->strain[k]+=weight*element.strain[q][k];out->stress[k]+=weight*element.cauchy[q][k];}
            if(q<4){memcpy(out->integration_strain[q],element.strain[q],6*sizeof(double));memcpy(out->integration_stress[q],element.cauchy[q],6*sizeof(double));}
        }
        double *s=out->stress;out->von_mises=sqrt(.5*((s[0]-s[1])*(s[0]-s[1])+(s[1]-s[2])*(s[1]-s[2])+(s[2]-s[0])*(s[2]-s[0]))+3*(s[3]*s[3]+s[4]*s[4]+s[5]*s[5]));
        lab_fem_principal(out->stress,out->principal);
        r->diagnostics.maximum_stress=fmax(r->diagnostics.maximum_stress,out->von_mises);
        for(unsigned a=0;a<3*nodes;a++){
            size_t row=3*t->node[a/3]+a%3;n->internal[row]+=element.force[a];
            for(unsigned b=0;b<3*nodes;b++)lab_sparse_add(n->matrix,row,3*t->node[b/3]+b%3,element.tangent[a][b]);
        }
    }
    LabResult status=contact(n);h->assembly_seconds+=lab_monotonic_seconds()-started;return status;
}
static double residual(Nonlinear *n,double load){
    size_t count=n->matrix->n;double value=0;
    for(size_t i=0;i<count;i++){
        n->rhs[i]=n->fixed[i]?0:load*n->result->force[i]-n->internal[i];value=hypot(value,n->rhs[i]/(n->result->reduced&&i%6>=3?n->length:1));
    }
    return value/fmax(n->force_scale,1e-20);
}
/* The energy of the line-search merit. Elastic: the strain energy. Plastic shell: the INCREMENTAL potential of the backward Euler update, elastic energy + the plastic work done since the last accepted point (the
   work of a layer is the integral of the yield stress over the equivalent plastic strain, which is exactly what the return mapping dissipates and stores): its gradient is the internal force and its Hessian the
   algorithmic tangent, so the Armijo test stays valid. The elastic energy alone is not a potential once a layer yields. */
static double merit_energy(const Nonlinear *n){
    const LabStructuralResult *r=n->result;return r->diagnostics.strain_energy+(n->plastic?r->nonlinear->plastic_work-n->work_committed:0);
}
static LabResult increment(Nonlinear *n,LabNonlinearIncrement *record){
    LabStructuralResult *r=n->result;size_t count=n->matrix->n;double correction=1;
    /* The accepted line-search trial was assembled at exactly the state the next iteration
       starts from; its internal forces, tangent and diagnostics are reused, not recomputed. */
    bool assembled=false;
    for(size_t i=0;i<count;i++)if(n->fixed[i])r->displacement[i]=record->displacement*n->prescribed[i];
    for(unsigned it=0;it<n->settings.iterations;it++){
        LabResult status=lab_result(LAB_OK,r->study,"state assembled by the accepted trial");
        if(!assembled)status=assemble(n,record->thermal);
        if(status.code)return status;
        double force_residual=residual(n,record->load);record->iterations=it+1;record->residual=force_residual;
        /* An exactly equilibrated initial iterate needs no artificial correction. */
        if(it==0&&force_residual<=n->settings.force_tolerance)correction=0;
        record->correction=correction;
        if(force_residual<=n->settings.force_tolerance&&correction<=n->settings.displacement_tolerance)return lab_result(LAB_OK,r->study,"force and displacement criteria satisfied");
        double potential=merit_energy(n);for(size_t i=0;i<count;i++)potential-=record->load*r->force[i]*r->displacement[i];
        memcpy(n->base,r->displacement,count*sizeof(double));memset(n->correction,0,count*sizeof(double));
        double started=lab_monotonic_seconds();
        if(n->direct){
            /* Free-DOF skyline LDLT of the pristine tangent: prescribed/constrained rows are not part of the factor and
               the correction is homogeneous there. A quasi-null pivot is a recoverable failure of this increment. */
            LabLdltInertia pivots;status=lab_ldlt_factor(n->factor,n->matrix,0,&pivots);if(status.code)return status;
            if(pivots.state==LAB_LDLT_QUASI_NULL_PIVOT||pivots.state==LAB_LDLT_NONFINITE){
                char cause[192];snprintf(cause,sizeof cause,"tangent %s at DOF %zu (pivot %.3g, row scale %.3g)",pivots.state==LAB_LDLT_NONFINITE?"nonfinite":"quasi-singular",pivots.index,pivots.value,pivots.scale);
                r->nonlinear->linear_seconds+=lab_monotonic_seconds()-started;return lab_result(LAB_NONLINEAR_NONCONVERGENCE,r->study,cause);
            }
            double relative=0;status=lab_ldlt_solve_refined(n->factor,n->matrix,1,n->rhs,n->correction,2,&relative);
            r->nonlinear->linear_seconds+=lab_monotonic_seconds()-started;record->linear_residual=isfinite(relative)?relative:1;
            if(status.code)return status;
        }else{
        /* Homogeneous Newton correction at prescribed DOFs. General tangent may
           be indefinite; do not silently apply SPD-only CG. */
        for(size_t i=0;i<count;i++)for(size_t k=n->matrix->row[i];k<n->matrix->row[i+1];k++){
            size_t j=n->matrix->col[k];if(n->fixed[i]||n->fixed[j])n->matrix->value[k]=i==j?1:0;
            if(i==j)n->matrix->diagonal[i]=n->matrix->value[k];
        }
        LabGeneralDiagnostics linear={0};
        const LabStructuralStudy *s=lab_structural_study(n->project,r->study);
        free(n->matrix->factor);n->matrix->factor=NULL;
        /* A shift is applied ONLY to the preconditioner diagonal, never K or R.
           Incomplete factorization can break down even for an SPD FEM matrix. */
        memcpy(n->base,n->matrix->diagonal,count*sizeof(double));
        const double shifts[]={0,.001,.01,.1,1,10};
        for(unsigned attempt=0;attempt<sizeof shifts/sizeof *shifts;attempt++){
            for(size_t i=0;i<count;i++)n->matrix->diagonal[i]=n->base[i]+shifts[attempt]*fmax(fabs(n->base[i]),1);
            status=lab_sparse_ic0(n->matrix,NULL);
            if(!status.code||status.code==LAB_OOM)break;
        }
        memcpy(n->matrix->diagonal,n->base,count*sizeof(double));
        memcpy(n->base,r->displacement,count*sizeof(double));
        if(status.code==LAB_OOM)return status;
        status=lab_sparse_minres_controlled(n->matrix,n->rhs,n->correction,fmin(s->tolerance,n->settings.force_tolerance*.01),s->iterations,n->cancel,n->user,&linear);
        r->nonlinear->linear_seconds+=lab_monotonic_seconds()-started;r->diagnostics.iterations+=linear.iterations;record->linear_iterations+=linear.iterations;record->linear_residual=isfinite(linear.residual)?linear.residual:1;
        if(status.code)return status;
        }
        double directional=0;for(size_t i=0;i<count;i++)directional-=n->rhs[i]*n->correction[i];
        double factor=1;bool accepted=false;
        for(unsigned search=0;search<(n->settings.line_search?16u:1u);search++){
            for(size_t i=0;i<count;i++)r->displacement[i]=n->base[i]+factor*n->correction[i];
            status=assemble(n,record->thermal);
            if(status.code==LAB_CANCELLED||status.code==LAB_OOM)return status;
            double next=status.code?INFINITY:residual(n,record->load);
            double trial_potential=merit_energy(n);for(size_t i=0;i<count;i++)trial_potential-=record->load*r->force[i]*r->displacement[i];
            /* Conservative elastic shell: potential-energy Armijo avoids the
               membrane/bending unit and stiffness bias of a residual merit.
               Same driver, rollback and acceptance residual/correction gates.
               Indefinite non-descent steps retain the residual merit. */
            bool decrease=r->reduced&&directional<0?trial_potential<=potential+1e-4*factor*directional:next<=force_residual*(1-1e-4*factor);
            if(!status.code&&(decrease||next<=n->settings.force_tolerance||!n->settings.line_search)){accepted=true;break;}
            factor*=.5;record->line_searches++;
        }
        if(!accepted)return lab_result(LAB_NONLINEAR_NONCONVERGENCE,r->study,"Newton residual backtracking failed");
        assembled=true;
        correction=factor*displacement_norm(n,n->correction)/fmax(n->length*1e-6,displacement_norm(n,r->displacement));
    }
    return lab_result(LAB_NONLINEAR_MAX_ITERATIONS,r->study,"Newton iteration limit; increment not committed");
}
/* Inertia of the pristine converged tangent (the matrix of the last assembly, before any solve modified it). */
static void classify(Nonlinear *n,LabNonlinearIncrement *record,LabLdltInertia *inertia){
    *inertia=(LabLdltInertia){.state=LAB_LDLT_OK,.index=SIZE_MAX};
    record->stability=LAB_STABILITY_UNKNOWN;record->negative=record->quasi_null=0;record->minimum_scaled_pivot=0;
    if(!n->direct)return;
    double started=lab_monotonic_seconds();
    if(n->plastic){LabResult c=assemble_continuum(n);if(c.code){inertia->state=LAB_LDLT_NONFINITE;return;}}   /* the stability of a plastic state is that of its continuum tangent */
    LabResult status=lab_ldlt_factor(n->factor,n->matrix,0,inertia);
    n->result->nonlinear->linear_seconds+=lab_monotonic_seconds()-started;
    if(status.code){inertia->state=LAB_LDLT_NONFINITE;return;}
    record->negative=(unsigned)inertia->negative;record->quasi_null=(unsigned)inertia->quasi_null;
    record->minimum_scaled_pivot=isfinite(inertia->minimum_scaled_pivot)?inertia->minimum_scaled_pivot:0;
    if(inertia->state==LAB_LDLT_OK)record->stability=inertia->negative?LAB_STABILITY_UNSTABLE:LAB_STABILITY_STABLE;
}
/* Everything that belongs to an accepted equilibrium: external work, reactions, secant slope, history and
   committed fields. Rejected or probed trial fields never enter the committed history. */
static void commit(Nonlinear *n,LabNonlinearIncrement *record,double advance){
    LabStructuralResult *r=n->result;LabNonlinearResult *h=r->nonlinear;size_t count=n->matrix->n,nodes=n->nodes;unsigned components=n->components;const unsigned char *fixed=n->fixed;
    double maximum=0,reaction=0,rotation_reaction=0,support[3]={0};bool prescribed_control=false,prescribed_rotation=false;
    for(size_t i=0;i<count;i++){
        double external=fixed[i]?n->internal[i]:record->load*r->force[i];
        h->external_work+=.5*(external+n->old_force[i])*(r->displacement[i]-n->previous[i]);n->old_force[i]=external;
        r->reaction[i]=n->internal[i]-record->load*r->force[i];
        if(fixed[i]&&i%components<3)support[i%components]+=r->reaction[i];
        if(fixed[i]&&n->prescribed[i]!=0&&i%components<3){reaction+=r->reaction[i]*copysign(1,n->prescribed[i]);prescribed_control=true;}
        else if(fixed[i]&&n->prescribed[i]!=0){rotation_reaction+=r->reaction[i]*copysign(1,n->prescribed[i]);prescribed_rotation=true;}
    }
    /* the controlled reaction: the force on the prescribed translations, else the moment on the prescribed rotations (Phase 25A: pure bending is driven by end rotations), else the resultant of the supports */
    if(!prescribed_control)reaction=prescribed_rotation?rotation_reaction:hypot(hypot(support[0],support[1]),support[2]);
    for(size_t i=0;i<nodes;i++)maximum=fmax(maximum,hypot(hypot(r->displacement[components*i],r->displacement[components*i+1]),r->displacement[components*i+2]));
    for(size_t i=0;i<count;i++)n->slope[i]=(r->displacement[i]-n->previous[i])/advance;
    memcpy(h->state,n->trial,h->point_count*sizeof *h->state);memcpy(n->previous,r->displacement,count*sizeof(double));
    if(n->plastic){   /* the history of the layers advances with the accepted point and only with it */
        memcpy(h->shell_state,n->layer_trial,h->point_count*4*n->layers*sizeof *h->shell_state);n->work_committed=h->plastic_work;
        record->yield_ratio=h->yield_ratio;record->dissipation=h->dissipation;record->maximum_total_strain=h->maximum_total_strain;record->shear_ratio=h->shear_ratio;
    }
    for(size_t plane=0;plane<n->contact_count;plane++)for(size_t node=0;node<nodes;node++)record->contact_force+=n->contact_area[plane*nodes+node]*h->contact_pressure[node];
    record->accepted=1;h->accepted++;record->maximum_displacement=maximum;record->maximum_plastic_strain=h->maximum_plastic_strain;record->reaction=reaction;
    record->elastic_energy=r->diagnostics.strain_energy;record->plastic_work=h->plastic_work;record->external_work=h->external_work;
    r->diagnostics.maximum_displacement=maximum;r->diagnostics.residual=record->residual;
    n->committed_load=record->load;n->committed_thermal=record->thermal;
    if(record->stability==LAB_STABILITY_UNSTABLE)h->unstable_increments++;else if(record->stability==LAB_STABILITY_UNKNOWN)h->unknown_increments++;
    if(record->stability!=LAB_STABILITY_UNKNOWN){if(record->negative!=n->accepted_negative)h->inertia_changes++;n->accepted_negative=record->negative;}
}
/* Fields of the last committed equilibrium (a probe or a failed trial may have overwritten the assembly). */
static LabResult restore_committed(Nonlinear *n){
    LabStructuralResult *r=n->result;size_t count=n->matrix->n;
    memcpy(r->displacement,n->previous,count*sizeof(double));
    LabResult status=assemble(n,n->committed_thermal);if(status.code)return status;
    for(size_t i=0;i<count;i++)r->reaction[i]=n->internal[i]-n->committed_load*r->force[i];
    return status;
}
static double along(double from,double to,double progress){return from+progress*(to-from);}
/* Bisection of an inertia change inside one load-controlled segment, between the last accepted state (stable, inertia
   accepted_negative) and the first state whose inertia differs or could not be established. Every probe restarts from the
   last accepted state with a forced step. A probe that converges with the same inertia is a genuine stable equilibrium and is
   committed; a probe that converges with another inertia only moves the upper side of the bracket; a Newton failure proves
   nothing about stability and ends the search with the tolerance reported as not met. The nature of the critical point
   (limit or bifurcation) is deliberately not claimed. */
static LabResult bracket(Nonlinear *n,const LabStructuralPath *previous,const LabStructuralPath *target,unsigned segment,double *progress,const LabNonlinearIncrement *failing,LabNonlinearProgress callback,void *callback_user){
    LabStructuralResult *r=n->result;LabNonlinearResult *h=r->nonlinear;size_t count=n->matrix->n;LabNonlinearCritical *c=&h->critical;
    *c=(LabNonlinearCritical){.segment=segment,.negative_lo=n->accepted_negative,.negative_hi=failing->negative,.quasi_null_hi=failing->quasi_null,.tolerance=n->settings.critical_tolerance,
        .progress_lo=*progress,.progress_hi=failing->progress,.load_lo=n->committed_load,.load_hi=failing->load,
        .displacement_lo=along(previous->displacement,target->displacement,*progress),.displacement_hi=failing->displacement,.thermal_lo=n->committed_thermal,.thermal_hi=failing->thermal};
    h->critical_found=true;
    LabResult status=lab_result(LAB_OK,r->study,"critical point bracket");
    for(;;){
        double scale=fmax(fabs(c->load_lo),fabs(c->load_hi));if(!(scale>0))scale=fmax(fabs(previous->load),fabs(target->load));
        if(fabs(c->load_hi-c->load_lo)<=c->tolerance*scale||c->probes>=64||c->progress_hi-c->progress_lo<1e-14)break;
        if(n->cancel&&n->cancel(n->user)){status=lab_result(LAB_CANCELLED,r->study,"critical point search cancelled");break;}
        double mid=.5*(c->progress_lo+c->progress_hi),advance=mid-c->progress_lo;
        LabNonlinearIncrement probe={.segment=segment,.progress=mid,.increment=advance,.load=along(previous->load,target->load,mid),.displacement=along(previous->displacement,target->displacement,mid),.thermal=along(previous->thermal,target->thermal,mid)};
        for(size_t i=0;i<count;i++)r->displacement[i]=n->previous[i]+advance*n->slope[i];
        c->probes++;
        status=increment(n,&probe);
        if(status.code){
            if(status.code==LAB_OOM||status.code==LAB_CANCELLED||status.code==LAB_UNSUPPORTED_NONLINEAR_COMBINATION||status.code==LAB_FEM_INVALID_MATERIAL)break;
            c->unconverged_probes++;status=lab_result(LAB_OK,r->study,"critical point bracket");break;
        }
        LabLdltInertia inertia;classify(n,&probe,&inertia);
        if(probe.stability!=LAB_STABILITY_UNKNOWN&&probe.negative==n->accepted_negative){
            if(h->increment_count==n->settings.increments){c->capacity_exhausted=true;break;}
            LabNonlinearIncrement *record=h->increments+h->increment_count++;*record=probe;
            commit(n,record,advance);if(callback)callback(callback_user,record);
            c->progress_lo=mid;c->load_lo=probe.load;c->displacement_lo=probe.displacement;c->thermal_lo=probe.thermal;*progress=mid;
        }else{
            c->progress_hi=mid;c->load_hi=probe.load;c->displacement_hi=probe.displacement;c->thermal_hi=probe.thermal;c->negative_hi=probe.negative;c->quasi_null_hi=probe.quasi_null;
        }
    }
    double scale=fmax(fabs(c->load_lo),fabs(c->load_hi));if(!(scale>0))scale=fmax(fabs(previous->load),fabs(target->load));
    c->relative_width=scale>0?fabs(c->load_hi-c->load_lo)/scale:0;c->tolerance_met=c->relative_width<=c->tolerance;
    LabResult restored=restore_committed(n);
    return status.code?status:restored;
}
LabResult lab_nl_assemble(Nonlinear *n,double thermal){return assemble(n,thermal);}
LabResult lab_nl_assemble_stability(Nonlinear *n,double thermal){return assemble_stability(n,thermal);}
double lab_nl_residual(Nonlinear *n,double load){return residual(n,load);}
void lab_nl_classify(Nonlinear *n,LabNonlinearIncrement *record,LabLdltInertia *inertia){classify(n,record,inertia);}
void lab_nl_commit(Nonlinear *n,LabNonlinearIncrement *record,double advance){commit(n,record,advance);}
LabResult lab_nl_restore(Nonlinear *n){return restore_committed(n);}
double lab_nl_displacement_norm(const Nonlinear *n,const double *v){return displacement_norm(n,v);}
static int path_order(const void *a,const void *b){unsigned x=((const LabStructuralPath*)a)->sequence,y=((const LabStructuralPath*)b)->sequence;return (x>y)-(x<y);}
LabResult lab_nonlinear_run(const LabProject *p,LabStructuralResult *r,const unsigned char *fixed,LabSparse *matrix,LabComputeCancel cancel,void *user,LabNonlinearProgress progress_callback,void *progress_user){
    Nonlinear n={.project=p,.result=r,.matrix=matrix,.fixed=fixed,.cancel=cancel,.user=user};
    const LabStructuralNonlinear *cfg=lab_nonlinear_settings(p,r->study);n.settings=cfg?*cfg:lab_structural_nonlinear_defaults(r->study);
    size_t count=matrix->n,nodes=lab_structural_node_count(r),elements=lab_structural_element_count(r);unsigned components=r->reduced?6:3,points=r->reduced?1:r->mesh.order==2?14:1;
    if(r->reduced)n.settings.geometric=1;
    /* Zero fields (older clients, unset wire values) select the documented defaults. */
    if(!(n.settings.critical_tolerance>0))n.settings.critical_tolerance=1e-3;
    if(!n.settings.direct_memory_mb)n.settings.direct_memory_mb=1024;
    if(elements>2000000/points)return lab_result(LAB_INVALID,r->study,"nonlinear integration point limit 2000000");
    LabResult status=lab_result(LAB_OOM,r->study,"nonlinear runtime allocation");
    LabNonlinearResult *h=calloc(1,sizeof *h);if(!h)return status;r->nonlinear=h;
    h->version=5;h->formulation=r->reduced?1:0;h->geometric=n.settings.geometric;h->quadrature=points;h->point_count=elements*points;
    h->state=calloc(h->point_count,sizeof *h->state);n.trial=calloc(h->point_count,sizeof *n.trial);
    h->strain=calloc(h->point_count*6,sizeof(double));h->stress=calloc(h->point_count*6,sizeof(double));h->yield_stress=calloc(h->point_count,sizeof(double));
    h->contact_gap=calloc(nodes,sizeof(double));h->contact_pressure=calloc(nodes,sizeof(double));
    h->increments=calloc(n.settings.increments,sizeof *h->increments);
    n.prescribed=calloc(count*8,sizeof(double));n.temperatures=calloc(elements,sizeof(double));
    if(!h->state||!n.trial||!h->strain||!h->stress||!h->yield_stress||!h->contact_gap||!h->contact_pressure||!h->increments||!n.prescribed||!n.temperatures)goto done;
    n.previous=n.prescribed+count;n.internal=n.previous+count;n.rhs=n.internal+count;n.correction=n.rhs+count;n.base=n.correction+count;n.old_force=n.base+count;
    memcpy(n.prescribed,r->displacement,count*sizeof(double));memset(r->displacement,0,count*sizeof(double));
    if(!r->reduced)for(size_t e=0;e<elements;e++)n.temperatures[e]=r->elements[e].temperature;
    for(size_t i=0;i<p->structural_contacts_count;i++)if(p->structural_contacts[i].study==r->study)n.contact_count++;
    if(n.contact_count>32){status=lab_result(LAB_INVALID,r->study,"bounded contact limit 32 planes");goto done;}
    n.contact_area=calloc(nodes*(n.contact_count?n.contact_count:1),sizeof(double));if(!n.contact_area)goto done;
    size_t slot=0;
    for(size_t c=0;c<p->structural_contacts_count;c++){
        const LabStructuralContact *def=p->structural_contacts+c;if(def->study!=r->study)continue;double area=0;
        for(size_t f=0;f<r->mesh.facet_count;f++){
            const LabFemFacet *facet=r->mesh.facets+f;if(!lab_fem_facet_selected(&r->mesh,facet,def->region,def->generator,def->element,def->selector,def->role,def->side,def->axis,def->coordinate,def->tolerance))continue;
            LabVec3 a=r->mesh.nodes[facet->node[0]],b=r->mesh.nodes[facet->node[1]],c0=r->mesh.nodes[facet->node[2]],cross=lab_cross(lab_sub(b,a),lab_sub(c0,a));double value=.5*sqrt(lab_dot(cross,cross));area+=value;
            for(unsigned j=0;j<lab_fem_face_nodes(&r->mesh);j++)n.contact_area[slot*nodes+facet->node[j]]+=value/lab_fem_face_nodes(&r->mesh);
        }
        for(size_t node=0;node<nodes;node++)if(n.contact_area[slot*nodes+node]>0)for(size_t previous=0;previous<slot;previous++)if(n.contact_area[previous*nodes+node]>0){status=lab_result(LAB_UNSUPPORTED_NONLINEAR_COMBINATION,def->id,"overlapping contact source nodes are not supported");goto done;}
        if(area<=0){status=lab_result(LAB_REFERENCE_MISSING,def->id,"contact source selects no boundary facets");goto done;}slot++;
    }
    const LabVec3 *coordinates=r->reduced?r->reduced->mesh.nodes:r->mesh.nodes;
    LabVec3 lo=coordinates[0],hi=lo;for(size_t i=1;i<nodes;i++){LabVec3 x=coordinates[i];lo.x=fmin(lo.x,x.x);hi.x=fmax(hi.x,x.x);lo.y=fmin(lo.y,x.y);hi.y=fmax(hi.y,x.y);lo.z=fmin(lo.z,x.z);hi.z=fmax(hi.z,x.z);}
    if(r->reduced){
        /* Reference frames and separated reference forms are per run: the mesh and the
           material records cannot change inside a run, and the table remembers the mesh hash. */
        const LabReducedMesh *mesh=&r->reduced->mesh;double *young=malloc(2*elements*sizeof(double));
        if(!young)goto done;
        for(size_t e=0;e<elements;e++){const LabStructuralMaterial *m=lab_structural_material(p,lab_structural_region(p,mesh->elements[e].region)->material);young[e]=m->young;young[elements+e]=m->poisson;}
        status=lab_nonlinear_shell_table_create(mesh,young,young+elements,&n.shell);free(young);if(status.code)goto done;
        status=lab_result(LAB_OOM,r->study,"nonlinear runtime allocation");
        /* Phase 25A: a region whose material has a plastic record is a layered J2 shell */
        n.plastic_limit=INFINITY;n.yield_reference=INFINITY;
        for(size_t e=0;e<elements;e++){const LabStructuralMaterial *m=lab_structural_material(p,lab_structural_region(p,mesh->elements[e].region)->material);const LabStructuralPlastic *pl=lab_nonlinear_plastic(p,m->id);
            if(pl){n.plastic=true;n.plastic_limit=fmin(n.plastic_limit,pl->plastic_limit);n.yield_reference=fmin(n.yield_reference,pl->yield);}}
        if(n.plastic){
            n.layers=n.settings.shell_layers?n.settings.shell_layers:LAB_SHELL_LAYERS_DEFAULT;h->shell_layers=n.layers;
            status=lab_nonlinear_shell_table_set_layers(n.shell,n.layers);if(status.code)goto done;
            for(size_t e=0;e<elements;e++){
                const LabStructuralMaterial *m=lab_structural_material(p,lab_structural_region(p,mesh->elements[e].region)->material);
                if(!lab_nonlinear_plastic(p,m->id))continue;
                LabConstitutiveProperties properties;bool clamped;status=lab_nonlinear_properties(p,m->id,m->reference_temperature,&properties,&clamped);if(status.code)goto done;
                status=lab_nonlinear_shell_table_set_plastic(n.shell,e,&properties);if(status.code)goto done;
            }
            h->shell_state=calloc(elements*4*n.layers,sizeof *h->shell_state);n.layer_trial=calloc(elements*4*n.layers,sizeof *n.layer_trial);n.layer_scratch=calloc(elements*4*n.layers,sizeof *n.layer_scratch);h->plastic_field=calloc(elements,sizeof(double));
            status=lab_result(LAB_OOM,r->study,"nonlinear runtime allocation");
            if(!h->shell_state||!n.layer_trial||!n.layer_scratch||!h->plastic_field)goto done;
        }
    }
    n.length=sqrt(lab_dot(lab_sub(hi,lo),lab_sub(hi,lo)));n.force_scale=fmax(force_norm(&n,r->force),1e-20);
    /* A fixed physical force scale includes prescribed and thermal loading;
       it does not shrink as Newton approaches equilibrium. */
    for(size_t i=0;i<count;i++)n.force_scale=fmax(n.force_scale,fabs(matrix->diagonal[i]*n.prescribed[i])/(r->reduced&&i%6>=3?n.length:1));
    if(!r->reduced)for(size_t e=0;e<elements;e++){const LabStructuralMaterial *m=lab_structural_material(p,lab_structural_region(p,r->mesh.elements[e].region)->material);n.force_scale=fmax(n.force_scale,fabs(m->young*m->expansion*(n.temperatures[e]-m->reference_temperature))*n.length*n.length);}
    LabStructuralPath paths[64];size_t path_count=0;
    for(size_t i=0;i<p->structural_paths_count;i++)if(p->structural_paths[i].study==r->study){if(path_count==64){status=lab_result(LAB_INVALID,r->study,"load path limit");goto done;}paths[path_count++]=p->structural_paths[i];}
    if(!path_count)paths[path_count++]=(LabStructuralPath){.load=1,.displacement=1,.thermal=1};
    qsort(paths,path_count,sizeof *paths,path_order);
    /* Tangent solver. Shell studies use the free-DOF skyline LDLT (exact inertia) whenever its memory estimate fits the
       budget; otherwise, or when asked, MINRES+IC(0) without inertia (every equilibrium is then UNKNOWN). */
    h->solver_requested=n.settings.solver;h->stability_policy=n.settings.stability_policy;h->solver=LAB_NONLINEAR_SOLVER_ITERATIVE;
    if(r->reduced&&n.settings.solver!=LAB_NONLINEAR_SOLVER_ITERATIVE){
        LabLdltEstimate estimate;LabResult symbolic=lab_ldlt_symbolic(matrix,fixed,(size_t)n.settings.direct_memory_mb<<20,&n.symbolic,&estimate);
        h->direct_profile_entries=estimate.profile_entries;h->direct_bytes=estimate.bytes;h->direct_height=estimate.maximum_height;
        if(!symbolic.code){status=lab_ldlt_create(n.symbolic,&n.factor);if(status.code)goto done;n.direct=true;h->solver=LAB_NONLINEAR_SOLVER_DIRECT;h->inertia_available=true;}
        else if(!estimate.refused||n.settings.solver==LAB_NONLINEAR_SOLVER_DIRECT){status=symbolic;goto done;}
        else snprintf(h->solver_note,sizeof h->solver_note,"direct LDLT unavailable (%.110s); iterative MINRES+IC(0): inertia and stability not available",symbolic.message);
        status=lab_result(LAB_OOM,r->study,"nonlinear runtime allocation");
    }else if(n.settings.solver==LAB_NONLINEAR_SOLVER_DIRECT){status=lab_result(LAB_UNSUPPORTED_NONLINEAR_COMBINATION,r->study,"direct LDLT with inertia is available for nonlinear shell studies only");goto done;}
    else if(r->reduced)snprintf(h->solver_note,sizeof h->solver_note,"iterative MINRES+IC(0) requested: inertia and stability not available");
    else snprintf(h->solver_note,sizeof h->solver_note,"solid study: iterative MINRES+IC(0); inertia and stability not available");
    n.nodes=nodes;n.components=components;
    if(n.direct){
        /* The reference state must be a stable, well-constrained equilibrium: a mechanism or an under-constrained model has a
           singular or indefinite tangent at zero load and no stability statement about the path would mean anything. */
        status=assemble(&n,0);if(status.code)goto done;
        double asymmetry=lab_ldlt_asymmetry(matrix,fixed);
        if(!(asymmetry<=1e-9)){status=lab_result(LAB_FEM_SINGULAR,r->study,"nonlinear initial tangent is not symmetric; the LDLT inertia would be meaningless");goto done;}
        LabLdltInertia start;status=lab_ldlt_factor(n.factor,matrix,0,&start);if(status.code)goto done;
        if(start.state!=LAB_LDLT_OK||start.negative){
            char cause[192];snprintf(cause,sizeof cause,"initial tangent is not positive definite (%zu negative, %zu quasi-null pivots, first offending DOF %zd): the model is a mechanism or is badly constrained",start.negative,start.quasi_null,start.index==SIZE_MAX?(ssize_t)-1:(ssize_t)start.index);
            status=lab_result(LAB_FEM_SINGULAR,r->study,cause);goto done;
        }
        memset(r->displacement,0,count*sizeof(double));
    }
    LabStructuralPath previous={0};double step=n.settings.initial_step;bool critical_stop=false;
    /* Phase 23H: the load factor is an unknown of the path (arc-length control); the incremental loop below is the structural.path control. */
    const bool arc_mode=n.settings.control==LAB_NONLINEAR_CONTROL_ARC_LENGTH;LabArcOutcome arc={0};
    if(arc_mode){status=lab_nl_arc_run(&n,progress_callback,progress_user,&arc);if(status.code)goto done;previous.load=arc.final_load;}
    for(size_t segment=0;segment<path_count&&!critical_stop&&!arc_mode;segment++){
        double progress=0;const LabStructuralPath *target=paths+segment;
        n.slope=n.old_force+count;memset(n.slope,0,count*sizeof(double));
        /* The critical-point policy bisects the LOAD factor: it applies where the load factor varies. In displacement- or
           thermally-controlled segments the inertia is recorded per increment but never bisected or stopped on. */
        bool load_control=target->load!=previous.load;
        while(progress<1-1e-14){
            if(h->increment_count==n.settings.increments){status=lab_result(LAB_NONLINEAR_NONCONVERGENCE,r->study,"maximum attempted load increments reached");goto done;}
            double advance=fmin(step,1-progress),next=progress+advance;
            LabNonlinearIncrement *record=h->increments+h->increment_count++;
            *record=(LabNonlinearIncrement){.segment=(unsigned)segment,.progress=next,.increment=advance,.load=previous.load+next*(target->load-previous.load),.displacement=previous.displacement+next*(target->displacement-previous.displacement),.thermal=previous.thermal+next*(target->thermal-previous.thermal)};
            /* Secant continuation uses accepted displacement only; rejected
               predictions are discarded with the trial material state. */
            for(size_t i=0;i<count;i++)r->displacement[i]=n.previous[i]+advance*n.slope[i];
            status=increment(&n,record);
            if(status.code){
                memcpy(r->displacement,n.previous,count*sizeof(double));h->rejected++;
                if(progress_callback)progress_callback(progress_user,record);
                if(status.code==LAB_OOM||status.code==LAB_CANCELLED||status.code==LAB_UNSUPPORTED_NONLINEAR_COMBINATION||status.code==LAB_FEM_INVALID_MATERIAL)goto done;
                step=advance*.5;
                if(step<n.settings.minimum_step){char cause[256];snprintf(cause,sizeof cause,"minimum increment reached: %.120s%s",status.message,n.direct?" (inertia monitoring does not classify limit points of a load-controlled path)":"");status=lab_result(LAB_NONLINEAR_STEP_TOO_SMALL,r->study,cause);goto done;}continue;
            }
            LabLdltInertia inertia;classify(&n,record,&inertia);
            if(n.direct&&load_control&&!n.bracketed&&(record->stability==LAB_STABILITY_UNKNOWN||record->negative!=n.accepted_negative)){
                /* Decide BEFORE anything is committed: the state beyond the change is not part of the stable history. */
                LabNonlinearIncrement failing=*record;h->increment_count--;
                status=bracket(&n,&previous,target,(unsigned)segment,&progress,&failing,progress_callback,progress_user);
                if(status.code)goto done;
                if(n.settings.stability_policy==LAB_STABILITY_POLICY_STOP_AT_CRITICAL){critical_stop=true;h->inertia_changes++;break;}
                n.bracketed=true;step=fmax(step,failing.increment);continue;
            }
            commit(&n,record,advance);
            if(progress_callback)progress_callback(progress_user,record);
            progress=next;if(record->iterations<=5)step=fmin(n.settings.maximum_step,step*1.5);else if(record->iterations>n.settings.iterations*3/4)step=fmax(n.settings.minimum_step,step*.75);
        }
        if(!critical_stop)previous=*target;
    }
    if(critical_stop&&!h->accepted){status=lab_result(LAB_FEM_SINGULAR,r->study,"critical point before any stable equilibrium could be accepted");goto done;}
    h->termination=arc_mode?arc.termination:critical_stop?LAB_NONLINEAR_TERMINATION_CRITICAL_POINT:LAB_NONLINEAR_TERMINATION_COMPLETE;
    h->complete=arc_mode?lab_nonlinear_termination_complete(arc.termination)&&!arc.branch_failed:!critical_stop;h->energy_residual=h->external_work-r->diagnostics.strain_energy-h->plastic_work-h->contact_energy;
    r->diagnostics.external_work=h->external_work;r->diagnostics.assembly_seconds=h->assembly_seconds;r->diagnostics.linear_seconds=h->linear_seconds;
    double balance=0;for(size_t i=0;i<count;i++)if(!fixed[i])balance=hypot(balance,r->reaction[i]/(r->reduced&&i%6>=3?n.length:1));r->diagnostics.equilibrium=balance/fmax(n.force_scale,1e-20);
    double final_load=critical_stop?n.committed_load:previous.load;
    for(size_t i=0;i<count;i++)r->force[i]*=final_load;
    r->compute=(LabComputeStats){.backend=LAB_COMPUTE_CPU,.version=LAB_COMPUTE_VERSION,.precision_bits=64};
    if(critical_stop){
        const LabNonlinearCritical *c=&h->critical;char message[320];
        snprintf(message,sizeof message,"critical point: inertia of the reduced tangent changed (%u -> %u negative eigenvalues) between load factors %.9g and %.9g (relative width %.3g, tolerance %s); stopped at the last stable equilibrium",c->negative_lo,c->negative_hi,c->load_lo,c->load_hi,c->relative_width,c->tolerance_met?"met":"NOT met");
        status=lab_result(LAB_OK,r->study,message);
    }else if(arc_mode){
        char message[640];snprintf(message,sizeof message,"arc-length path %s: %s (%u critical points, %u accepted points%s)",h->complete?"followed":"stopped",arc.message,h->critical_point_count,h->accepted,arc.branch_failed?"; a requested secondary branch FAILED":"");
        status=lab_result(LAB_OK,r->study,message);
    }else status=lab_result(LAB_OK,r->study,"nonlinear load path converged; material history committed");
 done:lab_ldlt_destroy(n.factor);lab_ldlt_symbolic_destroy(n.symbolic);lab_nonlinear_shell_table_destroy(n.shell);free(n.trial);free(n.layer_trial);free(n.layer_scratch);free(n.prescribed);free(n.temperatures);free(n.contact_area);return status;
}
