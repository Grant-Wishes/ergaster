#include "../app/app.h"
#include "lab/thermal_fem.h"
#include "lab/cfd.h"
#include "../agent/records.h"
#include <stdio.h>
#include <math.h>
#include "engineering_fields.h"
LabResult lab_app_verify(LabApp *a,unsigned domain,LabId target){const LabProject *p=lab_project(a->editor);const LabVerificationDefinition *existing=NULL;for(size_t i=0;i<lab_verification_study_count(p);i++){const LabVerificationDefinition *v=lab_verification_study_at(p,i);if(v->domain==domain&&v->target==target){existing=v;break;}}LabId id=existing?existing->id:0;if(!id){LabVerificationDefinition v={.version=1,.domain=domain,.target=target,.levels=3,.ratio=2,.duration=1,.absolute_tolerance=1e-12,.relative_tolerance=.02,.name="Numerical verification"};if(domain==0){const LabStructuralStudy *s=lab_structural_study(p,target);if(!s)return (LabResult){.code=LAB_NOT_FOUND,.message="Select a structural study"};v.initial=s->size;v.metric=s->type==1?2:s->type==3?6:0;}else if(domain==1){const LabThermalFemStudy *s=lab_thermal_fem_study(p,target);if(!s)return (LabResult){.code=LAB_NOT_FOUND,.message="Select a thermal FEM study"};v.kind=s->type?1:0;v.initial=s->type?s->dt:lab_structural_study(p,s->mesh_study)->size;v.duration=s->dt*s->steps;}else{const LabFluidStudy *s=lab_fluid_study(p,target);if(!s)return (LabResult){.code=LAB_NOT_FOUND,.message="Select a CFD study"};v.initial=fmax(s->width/s->nx,s->height/s->ny);v.duration=s->dt*100;v.metric=1;}LabResult status=lab_apply(a->editor,&(LabCommand){.kind=LAB_SET_VERIFICATION,.verification=v});if(status.code)return status;id=status.id;}LabVerificationResult *r=NULL;LabResult status=lab_verification_execute_compute(lab_project(a->editor),id,NULL,NULL,1000000,a->compute_backend,&r);if(!status.code){lab_verification_destroy(a->numerical);a->numerical=r;a->numerical_visible=true;a->numerical_scroll=0;}return status;}
void lab_numerical_panel(LabApp *a){
 if(!a->numerical_visible||!a->numerical)return;
 const LabVerificationResult *r=a->numerical;const LabNumericalEvidence *e=&r->evidence;
 LabRect panel={a->viewport.x+12,a->viewport.y+140,a->viewport.w-24,a->viewport.h-152};
 lab_round_rect(&a->canvas,panel,6,lab_design()->surface);LabRect old=a->canvas.clip;a->canvas.clip=panel;
 float x=panel.x+14,y=panel.y+14;char text[240];
 snprintf(text,sizeof text,"Numerical Quality · %s",lab_numerical_confidence_name(e->confidence));lab_text_fit(&a->canvas,(LabRect){x,y,panel.w-100,24},text,lab_design()->text,16,LAB_FONT_UI);
 if(lab_ui_button(&a->ui,&a->canvas,(LabRect){panel.x+panel.w-72,y-3,60,27},"Close",false))a->numerical_visible=false;
 y+=31;float content_top=y;a->canvas.clip=(LabRect){panel.x,y,panel.w,panel.y+panel.h-y-10};y-=a->numerical_scroll;snprintf(text,sizeof text,"%s · %s / FP%u · %s",lab_convergence_trend_name(e->trend),lab_compute_backend_name(r->compute.backend),r->compute.precision_bits,e->criterion_met?"Criterion met":"Criterion not met");lab_text_fit(&a->canvas,(LabRect){x,y,panel.w-28,22},text,lab_design()->muted,13,LAB_FONT_UI);y+=31;
 const char *titles[]={"Resolution","Metric","Change","Residual"};LabRect row={x,y,panel.w-28,24};
 for(unsigned k=0;k<4;k++)lab_text_fit(&a->canvas,lab_layout_cell(row,k,4,8),titles[k],lab_design()->muted,13,LAB_FONT_UI);
 y+=28;
 for(size_t i=0;i<r->study.count;i++){
  const LabVerificationLevel *v=r->study.levels+i;char cells[4][96];
  lab_format_quantity(cells[0],sizeof cells[0],v->resolution,r->study.kind==LAB_REFINE_SPACE?"m":r->study.kind==LAB_REFINE_TIME||r->study.kind==LAB_REFINE_COUPLING?"s":"");
  lab_format_quantity(cells[1],sizeof cells[1],v->value,r->study.unit);
  if(i)lab_format_percent_change(cells[2],sizeof cells[2],r->study.levels[i-1].value,v->value);else snprintf(cells[2],sizeof cells[2],"Baseline");
  lab_format_quantity(cells[3],sizeof cells[3],v->residual,"");row.y=y;
  for(unsigned k=0;k<4;k++)lab_text_fit(&a->canvas,lab_layout_cell(row,k,4,8),cells[k],lab_design()->text,13,LAB_FONT_MONO);
  y+=27;
 }
 if(e->extrapolation_available){char value[64],gci[64];lab_format_quantity(value,sizeof value,e->extrapolated_value,r->study.unit);lab_format_quantity(gci,sizeof gci,e->gci_absolute,r->study.unit);snprintf(text,sizeof text,"Order %.3g · Richardson %s · GCI %s",e->observed_order,value,gci);lab_text_fit(&a->canvas,(LabRect){x,y,panel.w-28,24},text,lab_design()->accent,13,LAB_FONT_UI);y+=30;}
 else lab_warning_callout(&a->canvas,(LabRect){x,0,panel.w-28,0},&y,"Order / extrapolation not justified by these levels");
 if(r->study.quantity==LAB_QUANTITY_STRESS_PEAK||r->study.quantity==LAB_QUANTITY_STRESS_REGION||r->study.quantity==LAB_QUANTITY_STRESS_LINEARIZED){
  const LabVerificationLevel *fine=r->study.levels+r->study.count-1;char peak[64];lab_format_quantity(peak,sizeof peak,fine->raw_peak,"Pa");
  snprintf(text,sizeof text,"Stress metric · %s · raw peak %s (%s) · increment ratio %.2f",lab_stress_status_name(e->stress_status),peak,lab_peak_origin_name(e->stress_origin),e->stress_ratio);lab_text_fit(&a->canvas,(LabRect){x,y,panel.w-28,22},text,e->stress_status==LAB_STRESS_CONVERGED?lab_design()->text:lab_design()->warning,13,LAB_FONT_UI);y+=24;
  lab_text_fit(&a->canvas,(LabRect){x,y,panel.w-28,22},"RAW element-centroid values; recovered smoothing is never used for evidence",lab_design()->muted,12,LAB_FONT_UI);y+=26;
 }
 if(r->study.quantity==LAB_QUANTITY_TRACKED_MODE){
  snprintf(text,sizeof text,"Tracked physical mode · %s · min match %.3f · %u order change%s%s",lab_mode_status_name(e->mode_status),e->mode_minimum_mac,e->mode_switches,e->mode_switches==1?"":"s",r->study.dropped_levels?" · coarse levels trimmed":"");
  lab_text_fit(&a->canvas,(LabRect){x,y,panel.w-28,22},text,lab_mode_status_accepted(e->mode_status)?lab_design()->text:lab_design()->warning,13,LAB_FONT_UI);y+=24;
  if(e->cluster_members>1||e->cluster_splits||e->cluster_merges){snprintf(text,sizeof text,"Cluster of %u modes within %.1f %% · subspace match %.3f · %u split%s · %u merge%s%s",e->cluster_members,100*r->study.cluster_window,e->subspace_minimum,e->cluster_splits,e->cluster_splits==1?"":"s",e->cluster_merges,e->cluster_merges==1?"":"s",e->mode_status==LAB_MODE_CLUSTER_TRUNCATED?" · INCOMPLETE":"");lab_text_fit(&a->canvas,(LabRect){x,y,panel.w-28,22},text,lab_design()->muted,12,LAB_FONT_UI);y+=22;}
  for(size_t i=0;i<r->study.count;i++){const LabVerificationLevel *v=r->study.levels+i;snprintf(text,sizeof text,"Level %zu · mode #%u in sorted order · match to previous %.3f%s%s",i,v->mode_rank+1,v->mac_previous,(v->mode_flags&LAB_MODE_FLAG_SWITCHED)?" · order switch":"",(v->mode_flags&LAB_MODE_FLAG_CLUSTER)?" · cluster":"");lab_text_fit(&a->canvas,(LabRect){x,y,panel.w-28,20},text,lab_design()->muted,12,LAB_FONT_MONO);y+=21;}
  y+=4;
 }
 for(unsigned bit=1;bit<=32768;bit<<=1)if(e->warnings&bit)lab_warning_callout(&a->canvas,(LabRect){x,0,panel.w-28,0},&y,lab_verification_warning(bit));
 if(r->revision!=lab_project_revision(lab_project(a->editor)))lab_warning_callout(&a->canvas,(LabRect){x,0,panel.w-28,0},&y,"Frozen evidence: current project revision differs");
 a->numerical_overflow=fmaxf(0,y+a->numerical_scroll-(panel.y+panel.h-12));
 if(a->numerical_overflow>0){float track=panel.y+panel.h-content_top-12,thumb=track*track/(track+a->numerical_overflow);lab_round_rect(&a->canvas,(LabRect){panel.x+panel.w-6,content_top+(track-thumb)*a->numerical_scroll/a->numerical_overflow,3,thumb},1,lab_design()->muted);}
 a->canvas.clip=old;
}

void lab_compute_ui(LabApp *a,float x,float y){
 char label[64];snprintf(label,sizeof label,"Compute: %s",lab_compute_backend_name(a->compute_backend));
 if(lab_ui_button(&a->ui,&a->canvas,(LabRect){x,y,142,25},label,false))a->compute_backend=(LabComputeBackend)(((unsigned)a->compute_backend+1)%3);
}
