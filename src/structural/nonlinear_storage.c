#include "nonlinear_internal.h"
#include "lab/reduced_structural.h"
#include "lab/shell_plastic.h"
#include "binary_stream.h"
#include "lab/platform.h"
#include "internal.h"
#include <math.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <fcntl.h>
#include <unistd.h>

static void bounded_word(LabBinaryStream *s,uint64_t *value,uint64_t limit){lab_binary_word(s,value);if(*value>limit)s->ok=false;}
static void real_fields(LabBinaryStream *s,double **values,size_t count){for(size_t i=0;i<count;i++)lab_binary_real(s,values[i]);}
static void payload(LabBinaryStream *s,LabStructuralResult *result){
    LabNonlinearResult *h=result->nonlinear;uint64_t version=h?h->version:0,geometric=h?h->geometric:0,quadrature=h?h->quadrature:0;
    uint64_t formulation=h?h->formulation:0;
    uint64_t points=h?h->point_count:0,increments=h?h->increment_count:0,accepted=h?h->accepted:0,rejected=h?h->rejected:0;
    bounded_word(s,&version,5);bounded_word(s,&formulation,1);bounded_word(s,&geometric,1);bounded_word(s,&quadrature,14);bounded_word(s,&points,2000000);bounded_word(s,&increments,10000);bounded_word(s,&accepted,10000);bounded_word(s,&rejected,10000);
    /* Phase 23D-B solver / stability evidence. */
    uint64_t solver=h?h->solver:0,requested=h?h->solver_requested:0,policy=h?h->stability_policy:0,termination=h?h->termination:0,changes=h?h->inertia_changes:0,unstable=h?h->unstable_increments:0,unknown=h?h->unknown_increments:0,available=h?h->inertia_available:0,found=h?h->critical_found:0;
    uint64_t profile=h?h->direct_profile_entries:0,direct_bytes=h?h->direct_bytes:0,height=h?h->direct_height:0;
    LabNonlinearCritical none={0},*c=h?&h->critical:&none;uint64_t segment=c->segment,nlo=c->negative_lo,nhi=c->negative_hi,qhi=c->quasi_null_hi,probes=c->probes,unconverged=c->unconverged_probes,met=c->tolerance_met,exhausted=c->capacity_exhausted;
    bounded_word(s,&solver,2);bounded_word(s,&requested,2);bounded_word(s,&policy,1);bounded_word(s,&termination,LAB_NONLINEAR_TERMINATION_ARC_CAPACITY);bounded_word(s,&changes,10000);bounded_word(s,&unstable,10000);bounded_word(s,&unknown,10000);bounded_word(s,&available,1);bounded_word(s,&found,1);
    bounded_word(s,&profile,UINT64_C(1)<<42);bounded_word(s,&direct_bytes,UINT64_C(1)<<46);bounded_word(s,&height,UINT64_C(1)<<32);
    bounded_word(s,&segment,63);bounded_word(s,&nlo,10000000);bounded_word(s,&nhi,10000000);bounded_word(s,&qhi,10000000);bounded_word(s,&probes,64);bounded_word(s,&unconverged,64);bounded_word(s,&met,1);bounded_word(s,&exhausted,1);
    /* Phase 23H arc-length block header: counts that size the rest of the payload. */
    uint64_t control=h?h->control:0,complete=h?h->complete:0,cp_count=h?h->critical_point_count:0,mode_count=h?h->mode_count:0,mode_size=h?h->mode_size:0,final_branch=h?h->final_branch:0,branch_count=h?h->branch_count:0;
    uint64_t counters[9]={h?h->arc_factorizations:0,h?h->arc_cutbacks:0,h?h->arc_pivot_step_changes:0,h?h->arc_direction_rejections:0,h?h->arc_jump_rejections:0,h?h->arc_turn_rejections:0,h?h->arc_unknown_points:0,h?h->arc_probes:0,h?h->arc_target_probes:0};
    bounded_word(s,&control,1);bounded_word(s,&complete,1);bounded_word(s,&cp_count,LAB_CRITICAL_POINT_LIMIT);bounded_word(s,&mode_count,LAB_CRITICAL_MODE_LIMIT);bounded_word(s,&mode_size,UINT64_C(1)<<26);bounded_word(s,&final_branch,LAB_ARC_BRANCH_LIMIT-1);bounded_word(s,&branch_count,LAB_ARC_BRANCH_LIMIT);
    for(unsigned k=0;k<9;k++)bounded_word(s,counters+k,UINT64_C(1)<<32);
    /* Phase 25A: the layers of a plastic shell and the counters of the corners of a plastic path */
    uint64_t layers=h?h->shell_layers:0,corners=h?h->plastic_corner_points:0,planes=h?h->plastic_displacement_planes:0;
    bounded_word(s,&layers,LAB_SHELL_LAYER_LIMIT);bounded_word(s,&corners,UINT64_C(1)<<32);bounded_word(s,&planes,UINT64_C(1)<<32);
    const uint64_t elements=lab_structural_element_count(result);
    if(layers&&(!result->reduced||layers<3))s->ok=false;
    if(version!=5||(formulation&&geometric!=1)||formulation!=(result->reduced?1u:0u)||quadrature!=(result->reduced?1u:result->mesh.order==2?14u:1u)||points!=quadrature*lab_structural_element_count(result)||!increments||!accepted||accepted+rejected!=increments)s->ok=false;
    if(control&&(!result->reduced||solver!=1||!branch_count||final_branch>=branch_count||cp_count>(control?LAB_CRITICAL_POINT_LIMIT:0)||(mode_count&&mode_size!=6*lab_structural_node_count(result))||mode_count>cp_count||(!control&&(cp_count||mode_count))))s->ok=false;
    if(!control&&(cp_count||mode_count||mode_size||branch_count||final_branch||complete!=(termination==LAB_NONLINEAR_TERMINATION_COMPLETE)))s->ok=false;
    if(solver==0||(solver==1)!=(available==1)||(solver==1&&!result->reduced)||unstable+unknown>accepted||(!control&&termination>LAB_NONLINEAR_TERMINATION_CRITICAL_POINT)||(!control&&termination&&!found)||(found&&(unconverged>probes||(!available))))s->ok=false;
    if(!s->ok)return;
    if(s->read){
        struct stat st;uint64_t bytes=8+8*(28+3+10+20+points*22+lab_structural_node_count(result)*2+increments*28+1+16+3+3*11+cp_count*39+mode_count*mode_size+increments*13+(layers?elements*4*layers*6+elements:0));
        if(fstat(fileno(s->file),&st)||st.st_size<0||(uint64_t)st.st_size!=bytes){s->ok=false;return;}
        h=calloc(1,sizeof *h);if(!h){s->ok=false;s->oom=true;return;}result->nonlinear=h;
        h->version=5;h->shell_layers=(unsigned)layers;h->plastic_corner_points=(unsigned)corners;h->plastic_displacement_planes=(unsigned)planes;h->control=(unsigned)control;h->critical_point_count=(unsigned)cp_count;h->mode_count=(size_t)mode_count;h->mode_size=(size_t)mode_size;h->final_branch=(unsigned)final_branch;h->branch_count=(unsigned)branch_count;
        h->arc_factorizations=(unsigned)counters[0];h->arc_cutbacks=(unsigned)counters[1];h->arc_pivot_step_changes=(unsigned)counters[2];h->arc_direction_rejections=(unsigned)counters[3];h->arc_jump_rejections=(unsigned)counters[4];h->arc_turn_rejections=(unsigned)counters[5];h->arc_unknown_points=(unsigned)counters[6];h->arc_probes=(unsigned)counters[7];h->arc_target_probes=(unsigned)counters[8];
        if(mode_count){h->modes=calloc((size_t)(mode_count*mode_size),sizeof(double));if(!h->modes){s->ok=false;s->oom=true;return;}}
        h->formulation=(unsigned)formulation;h->solver=(unsigned)solver;h->solver_requested=(unsigned)requested;h->stability_policy=(unsigned)policy;h->termination=(unsigned)termination;h->inertia_changes=(unsigned)changes;h->unstable_increments=(unsigned)unstable;h->unknown_increments=(unsigned)unknown;h->inertia_available=available!=0;h->critical_found=found!=0;
        h->direct_profile_entries=(size_t)profile;h->direct_bytes=(size_t)direct_bytes;h->direct_height=(size_t)height;
        h->critical.segment=(unsigned)segment;h->critical.negative_lo=(unsigned)nlo;h->critical.negative_hi=(unsigned)nhi;h->critical.quasi_null_hi=(unsigned)qhi;h->critical.probes=(unsigned)probes;h->critical.unconverged_probes=(unsigned)unconverged;h->critical.tolerance_met=met!=0;h->critical.capacity_exhausted=exhausted!=0;
        if(!available)snprintf(h->solver_note,sizeof h->solver_note,"iterative MINRES+IC(0): inertia and stability not available");
        c=&h->critical;h->geometric=(unsigned)geometric;h->quadrature=(unsigned)quadrature;h->point_count=(size_t)points;h->increment_count=(size_t)increments;h->accepted=(unsigned)accepted;h->rejected=(unsigned)rejected;
        h->state=calloc(points,sizeof *h->state);h->strain=calloc(points*6,sizeof(double));h->stress=calloc(points*6,sizeof(double));h->yield_stress=calloc(points,sizeof(double));
        h->contact_gap=calloc(lab_structural_node_count(result),sizeof(double));h->contact_pressure=calloc(lab_structural_node_count(result),sizeof(double));h->increments=calloc(increments,sizeof *h->increments);
        if(layers){h->shell_state=calloc((size_t)(elements*4*layers),sizeof *h->shell_state);h->plastic_field=calloc((size_t)elements,sizeof(double));if(!h->shell_state||!h->plastic_field){s->ok=false;s->oom=true;return;}}
        if(!h->state||!h->strain||!h->stress||!h->yield_stress||!h->contact_gap||!h->contact_pressure||!h->increments){s->ok=false;s->oom=true;return;}
    }
    double *totals[]={&h->maximum_plastic_strain,&h->plastic_work,&h->dissipation,&h->plastic_heat,&h->hardening_energy,&h->external_work,&h->contact_energy,&h->energy_residual,&h->minimum_jacobian,&h->assembly_seconds,&h->linear_seconds,&h->constitutive_seconds,&h->contact_seconds,&h->membrane_energy,&h->bending_energy,&h->shear_energy,&h->drilling_energy,&h->yield_ratio,&h->maximum_total_strain,&h->shear_ratio};
    real_fields(s,totals,sizeof totals/sizeof *totals);
    double *critical_fields[]={&c->progress_lo,&c->progress_hi,&c->load_lo,&c->load_hi,&c->displacement_lo,&c->displacement_hi,&c->thermal_lo,&c->thermal_hi,&c->relative_width,&c->tolerance};
    real_fields(s,critical_fields,sizeof critical_fields/sizeof *critical_fields);
    if(found&&!control&&(!(c->tolerance>0)||c->relative_width<0||c->progress_lo<0||c->progress_hi<c->progress_lo||c->progress_hi>1+1e-12))s->ok=false;
    /* Phase 23H arc-length block: scale, branches, critical points, stored modes. */
    {double *scalars[]={&h->arc_load_scale,&h->arc_length_total,&h->arc_target_error};real_fields(s,scalars,3);
     if(control&&!(h->arc_load_scale>0))s->ok=false;
     for(unsigned b=0;b<LAB_ARC_BRANCH_LIMIT&&s->ok;b++){
      LabNonlinearBranch *br=h->branches+b;uint64_t w[6]={br->status,br->attempts,br->negative_expected,br->negative_observed,br->points,br->termination};
      bounded_word(s,w+0,3);bounded_word(s,w+1,16);bounded_word(s,w+2,UINT32_MAX);bounded_word(s,w+3,UINT32_MAX);bounded_word(s,w+4,10000);bounded_word(s,w+5,LAB_NONLINEAR_TERMINATION_ARC_CAPACITY);
      if(s->read){br->status=(unsigned)w[0];br->attempts=(unsigned)w[1];br->negative_expected=(unsigned)w[2];br->negative_observed=(unsigned)w[3];br->points=(unsigned)w[4];br->termination=(unsigned)w[5];}
      double *r5[]={&br->xi,&br->distance,&br->amplitude,&br->lambda_start,&br->arc_length};real_fields(s,r5,5);
      if(!control&&(br->status||br->points))s->ok=false;
     }
     for(unsigned k=0;k<cp_count&&s->ok;k++){
      LabNonlinearCriticalPoint *cp=h->critical_points+k;
      uint64_t w[16]={cp->branch,cp->kind,cp->negative_lo,cp->negative_hi,cp->probes,cp->unconverged_probes,cp->unknown_probes,cp->index_lo,cp->index_hi,cp->tolerance_met,cp->near_degenerate,cp->degeneracy_unknown,cp->mode_stored,cp->tests_agree,(uint64_t)(cp->flip+1),cp->mode_index};
      const uint64_t limits[16]={LAB_ARC_BRANCH_LIMIT-1,LAB_CRITICAL_INDETERMINATE,10000000,10000000,100,100,100,UINT32_MAX,UINT32_MAX,1,1,1,1,1,2,UINT32_MAX};
      for(unsigned q=0;q<16;q++)bounded_word(s,w+q,limits[q]);
      if(s->read){cp->branch=(unsigned)w[0];cp->kind=(unsigned)w[1];cp->negative_lo=(unsigned)w[2];cp->negative_hi=(unsigned)w[3];cp->probes=(unsigned)w[4];cp->unconverged_probes=(unsigned)w[5];cp->unknown_probes=(unsigned)w[6];cp->index_lo=(unsigned)w[7];cp->index_hi=(unsigned)w[8];
       cp->tolerance_met=w[9]!=0;cp->near_degenerate=w[10]!=0;cp->degeneracy_unknown=w[11]!=0;cp->mode_stored=w[12]!=0;cp->tests_agree=w[13]!=0;cp->flip=(int)w[14]-1;cp->mode_index=(unsigned)w[15];}
      double *cr[]={&cp->s_lo,&cp->s_hi,&cp->s_critical,&cp->lambda_lo,&cp->lambda_hi,&cp->lambda_critical,&cp->lambda_extremum,&cp->mu_lo,&cp->mu_hi,&cp->mu_second_lo,&cp->mu_second_hi,&cp->ritz_residual,&cp->rho_lo,&cp->rho_hi,&cp->tangent_load_lo,&cp->tangent_load_hi,&cp->s_second,&cp->step_arc,&cp->relative_width,&cp->quadratic_coefficient,&cp->growth_lo,&cp->growth_hi,&cp->predicted_distance};
      real_fields(s,cr,sizeof cr/sizeof *cr);
      if(cp->mode_stored&&cp->mode_index>=mode_count)s->ok=false;
      if(!cp->mode_stored&&cp->mode_index!=UINT_MAX)s->ok=false;
     }
     for(size_t m=0;m<(size_t)mode_count*(size_t)mode_size&&s->ok;m++)lab_binary_real(s,h->modes+m);}
    if(h->maximum_plastic_strain<0||h->plastic_work<0||h->dissipation<0||h->plastic_heat<0||h->hardening_energy<0||h->minimum_jacobian<=0)s->ok=false;
    for(size_t i=0;i<points&&s->ok;i++){
        lab_binary_real(s,h->yield_stress+i);if(h->yield_stress[i]<0)s->ok=false;
        LabMaterialState *state=h->state+i;for(unsigned j=0;j<6;j++)lab_binary_real(s,state->plastic_strain+j);
        lab_binary_real(s,&state->equivalent_plastic_strain);lab_binary_real(s,&state->plastic_work);lab_binary_real(s,&state->dissipation);
        if(state->equivalent_plastic_strain<0||state->plastic_work<0||state->dissipation<0||fabs(state->plastic_strain[0]+state->plastic_strain[1]+state->plastic_strain[2])>1e-8)s->ok=false;
        for(unsigned j=0;j<6;j++){lab_binary_real(s,h->strain+6*i+j);lab_binary_real(s,h->stress+6*i+j);}
    }
    if(layers){
        /* the committed history of every layer at every Gauss point of every element, and the largest plastic strain of each element (a field to draw) */
        for(size_t i=0;i<(size_t)(elements*4*layers)&&s->ok;i++){
            LabShellLayerState *state=h->shell_state+i;
            for(unsigned j=0;j<3;j++)lab_binary_real(s,state->ep+j);
            lab_binary_real(s,&state->kappa);lab_binary_real(s,&state->dissipation);lab_binary_real(s,&state->work);
            if(!(state->kappa>=0)||!(state->dissipation>=0)||!(state->work>=0)||!isfinite(state->ep[0])||!isfinite(state->ep[1])||!isfinite(state->ep[2]))s->ok=false;
        }
        for(size_t i=0;i<(size_t)elements&&s->ok;i++){lab_binary_real(s,h->plastic_field+i);if(!(h->plastic_field[i]>=0))s->ok=false;}
    }
    for(size_t i=0;i<lab_structural_node_count(result)&&s->ok;i++){lab_binary_real(s,h->contact_gap+i);lab_binary_real(s,h->contact_pressure+i);if(h->contact_pressure[i]<0)s->ok=false;}
    unsigned observed_accepted=0,observed_unstable=0,observed_unknown=0;
    for(size_t i=0;i<increments&&s->ok;i++){
        LabNonlinearIncrement *v=h->increments+i;uint64_t segment=v->segment,iterations=v->iterations,searches=v->line_searches,ok=v->accepted,linear_iterations=v->linear_iterations;
        uint64_t stability=v->stability,negative=v->negative,quasi_null=v->quasi_null;
        bounded_word(s,&segment,63);bounded_word(s,&iterations,100);bounded_word(s,&searches,1600);bounded_word(s,&ok,1);bounded_word(s,&linear_iterations,10000000);
        bounded_word(s,&stability,2);bounded_word(s,&negative,10000000);bounded_word(s,&quasi_null,10000000);
        if(s->read){v->segment=(unsigned)segment;v->iterations=(unsigned)iterations;v->line_searches=(unsigned)searches;v->accepted=(unsigned)ok;v->linear_iterations=(unsigned)linear_iterations;v->stability=(unsigned)stability;v->negative=(unsigned)negative;v->quasi_null=(unsigned)quasi_null;}
        double *fields[]={&v->progress,&v->increment,&v->load,&v->displacement,&v->thermal,&v->residual,&v->correction,&v->linear_residual,&v->maximum_displacement,&v->maximum_plastic_strain,&v->reaction,&v->contact_force,&v->elastic_energy,&v->plastic_work,&v->external_work,&v->minimum_scaled_pivot,&v->dissipation,&v->yield_ratio,&v->maximum_total_strain,&v->shear_ratio};real_fields(s,fields,sizeof fields/sizeof *fields);
        {uint64_t arc_words[4]={v->branch,v->reason,(uint64_t)(v->determinant_sign+1),(uint64_t)(v->bordered_sign+1)};
         bounded_word(s,arc_words+0,LAB_ARC_BRANCH_LIMIT-1);bounded_word(s,arc_words+1,64);bounded_word(s,arc_words+2,2);bounded_word(s,arc_words+3,2);
         if(s->read){v->branch=(unsigned)arc_words[0];v->reason=(unsigned)arc_words[1];v->determinant_sign=(int)arc_words[2]-1;v->bordered_sign=(int)arc_words[3]-1;}
         double *arc_reals[]={&v->arc_length,&v->arc_step,&v->tangent_load,&v->schur,&v->jump,&v->turn_cosine,&v->growth,&v->constraint_residual,&v->bordered_residual};real_fields(s,arc_reals,sizeof arc_reals/sizeof *arc_reals);
         if(!control&&(v->branch||v->reason||v->arc_length||v->arc_step))s->ok=false;}
        if((!available&&stability!=LAB_STABILITY_UNKNOWN)||(stability==LAB_STABILITY_STABLE&&(negative||quasi_null))||(stability==LAB_STABILITY_UNSTABLE&&!negative)||!(v->minimum_scaled_pivot>=0))s->ok=false;
        if(ok&&stability==LAB_STABILITY_UNSTABLE)observed_unstable++;
        if(ok&&stability==LAB_STABILITY_UNKNOWN)observed_unknown++;
        if(control?(v->progress<0||!(v->increment>0)||v->increment>10||!(v->arc_length>=0)):(v->progress<0||v->progress>1+1e-12||v->increment<=0||v->increment>1)||v->residual<0||v->correction<0||v->contact_force<0)s->ok=false;
        observed_accepted+=v->accepted;
    }
    if(observed_accepted!=accepted||!h->increments[increments-1].accepted||observed_unstable!=unstable||observed_unknown!=unknown)s->ok=false;
    if(s->ok)h->complete=control?complete!=0:termination==LAB_NONLINEAR_TERMINATION_COMPLETE;
}
LabResult lab_nonlinear_store(const LabStructuralResult *r,const char *directory){
    if(!r->nonlinear)return lab_result(LAB_OK,r->study,"linear result has no nonlinear payload");
    if(!r->nonlinear->complete&&r->nonlinear->termination!=LAB_NONLINEAR_TERMINATION_CRITICAL_POINT&&r->nonlinear->control!=LAB_NONLINEAR_CONTROL_ARC_LENGTH)return lab_result(LAB_NONLINEAR_INVALID_STATE,r->study,"cannot publish incomplete nonlinear result");
    char path[LAB_PATH_CAP];if(!lab_path_join(path,sizeof path,directory,"nonlinear.bin"))return lab_result(LAB_INVALID,r->study,"nonlinear result path too long");
    int fd=open(path,O_WRONLY|O_CREAT|O_EXCL|O_NOFOLLOW,0600);if(fd<0)return lab_result(LAB_IO,r->study,"nonlinear payload creation failed");
    FILE *file=fdopen(fd,"wb");if(!file){close(fd);return lab_result(LAB_IO,r->study,"nonlinear payload stream failed");}
    LabBinaryStream s={file,false,true,UINT64_C(14695981039346656037),false};if(fwrite("LABNL005",1,8,file)!=8)s.ok=false;
    LabStructuralResult copy=*r;payload(&s,&copy);uint64_t checksum=s.hash;lab_binary_word(&s,&checksum);
    if(fflush(file)||lab_sync_file(fd))s.ok=false;
    if(fclose(file))s.ok=false;
    return lab_result(s.ok?LAB_OK:LAB_IO,r->study,s.ok?"nonlinear current payload stored":"nonlinear payload write failed");
}
LabResult lab_nonlinear_load(LabStructuralResult *r,const char *directory){
    const LabStructuralStudy *study=lab_structural_study(lab_project(r->definition),r->study);
    if(study->type!=2)return lab_result(LAB_OK,r->study,"linear result");
    char path[LAB_PATH_CAP];if(!lab_path_join(path,sizeof path,directory,"nonlinear.bin"))return lab_result(LAB_INVALID,r->study,"nonlinear result path too long");
    FILE *file=fopen(path,"rb");if(!file)return lab_result(LAB_IO,r->study,"missing nonlinear history payload");
    char magic[8];bool ok=fread(magic,1,8,file)==8&&!memcmp(magic,"LABNL005",8);
    if(!ok){fclose(file);return lab_result(LAB_RESULT_FORMAT_UNSUPPORTED,r->study,"supported nonlinear payload: LABNL005");}
    LabBinaryStream s={file,true,true,UINT64_C(14695981039346656037),false};payload(&s,r);uint64_t expected=s.hash,checksum=0;
    if(s.ok){lab_binary_word(&s,&checksum);if(checksum!=expected)s.ok=false;}
    if(fgetc(file)!=EOF||ferror(file))s.ok=false;
    fclose(file);
    return lab_result(s.ok?LAB_OK:s.oom?LAB_OOM:LAB_MALFORMED,r->study,s.ok?"nonlinear history loaded":"corrupt nonlinear history, dimensions or evidence");
}
