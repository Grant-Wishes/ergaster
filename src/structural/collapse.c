#include "lab/collapse.h"
#include "lab/structural.h"
#include "internal.h"
#include <limits.h>
#include <math.h>
#include <string.h>

const char *lab_collapse_event_name(LabCollapseEvent event){
 static const char *const names[LAB_COLLAPSE_EVENTS]={"NO_EVENT","LIMIT_POINT","BIFURCATION","UNCLASSIFIED","DUCTILITY"};
 return (unsigned)event<LAB_COLLAPSE_EVENTS?names[event]:"UNKNOWN";
}
static double between(double a,double b,double fa,double fb,double f){return fb==fa?b:a+(f-fa)/(fb-fa)*(b-a);}   /* the abscissa where a linear interpolant of (a, fa) (b, fb) takes the value f */
LabResult lab_collapse_summary(const LabNonlinearResult *h,double plastic_limit,LabCollapse *out){
 if(!h||!out||h->formulation!=1||!h->increment_count)return lab_result(LAB_INVALID,0,"collapse needs a nonlinear shell path");
 LabCollapse c;memset(&c,0,sizeof c);c.available=true;c.plastic=h->shell_layers>0;c.plastic_limit=c.plastic&&plastic_limit>0?plastic_limit:0;
 c.path_complete=h->complete;c.termination=h->termination;c.critical_points=h->critical_point_count;c.corner_points=h->plastic_corner_points;
 c.stalled=h->termination==LAB_NONLINEAR_TERMINATION_ARC_STEP_TOO_SMALL||h->termination==LAB_NONLINEAR_TERMINATION_ARC_NO_CONVERGENCE||h->termination==LAB_NONLINEAR_TERMINATION_STEP_TOO_SMALL||h->termination==LAB_NONLINEAR_TERMINATION_NO_CONVERGENCE||h->termination==LAB_NONLINEAR_TERMINATION_MAX_ITERATIONS;
 c.plastic_work=h->plastic_work;c.dissipation=h->dissipation;c.external_work=h->external_work;c.energy_residual=h->energy_residual;
 const LabNonlinearIncrement *last=h->increments+h->increment_count-1;c.elastic_energy=last->elastic_energy;
 { const double scale=fmax(fabs(c.external_work),fabs(c.elastic_energy+c.plastic_work));c.energy_balance=scale>0?fabs(c.energy_residual)/scale:0; }
 /* the first critical point of the fundamental path decides the event of the path; the load-controlled driver stops at its bracket */
 const LabNonlinearCriticalPoint *first=NULL;
 for(unsigned k=0;k<h->critical_point_count;k++)if(h->critical_points[k].branch==0){first=h->critical_points+k;break;}
 size_t event_index=SIZE_MAX;   /* index (in the record list) of the first accepted point at or after the critical event */
 if(first){
  event_index=first->index_hi==UINT_MAX?SIZE_MAX:first->index_hi;
  c.event_confirmed=first->tolerance_met&&first->tests_agree;
  c.event_low=first->lambda_lo;c.event_high=first->lambda_hi;
  switch(first->kind){
   case LAB_CRITICAL_LIMIT_POINT:c.event=LAB_COLLAPSE_LIMIT_POINT;c.event_load=first->lambda_extremum;break;
   case LAB_CRITICAL_SIMPLE_BIFURCATION:case LAB_CRITICAL_MULTIPLE_BIFURCATION:c.event=LAB_COLLAPSE_BIFURCATION;c.event_load=first->lambda_critical;break;
   default:c.event=LAB_COLLAPSE_UNCLASSIFIED;c.event_load=first->lambda_lo;c.event_confirmed=false;break;   /* the stable end of the bracket: the largest load at which stability is established */
  }
 }else if(h->critical_found&&h->control!=LAB_NONLINEAR_CONTROL_ARC_LENGTH){   /* load control stopped at an inertia change: nothing is claimed about its nature */
  c.event=LAB_COLLAPSE_UNCLASSIFIED;c.event_low=h->critical.load_lo;c.event_high=h->critical.load_hi;c.event_load=h->critical.load_lo;c.event_confirmed=false;
 }
 /* walk the accepted points of the fundamental path in order */
 double previous_load=0,previous_kappa=0,previous_ratio=0;bool have_previous=false;size_t ductility_index=SIZE_MAX;
 for(size_t i=0;i<h->increment_count;i++){
  const LabNonlinearIncrement *v=h->increments+i;if(!v->accepted||v->branch!=0)continue;
  c.load_reached=fmax(c.load_reached,v->load);c.maximum_kappa=fmax(c.maximum_kappa,v->maximum_plastic_strain);
  if(!c.yielded&&(v->yield_ratio>=1||v->maximum_plastic_strain>0)){
   c.yielded=true;const double ratio_before=have_previous?previous_ratio:0,load_before=have_previous?previous_load:0;
   c.yield_load_low=load_before;c.yield_load_high=v->load;
   c.yield_load=v->yield_ratio>ratio_before&&ratio_before<1&&v->yield_ratio>=1?between(load_before,v->load,ratio_before,v->yield_ratio,1):v->load;
  }
  if(c.plastic_limit>0&&!c.ductility_reached&&v->maximum_plastic_strain>=c.plastic_limit){
   c.ductility_reached=true;ductility_index=i;
   c.ductility_load=have_previous&&v->maximum_plastic_strain>previous_kappa?between(previous_load,v->load,previous_kappa,v->maximum_plastic_strain,c.plastic_limit):v->load;
  }
  previous_load=v->load;previous_kappa=v->maximum_plastic_strain;previous_ratio=v->yield_ratio;have_previous=true;
 }
 /* the first event along the path: a critical point or the ductility, whichever has the smaller record index */
 if(c.ductility_reached&&(c.event==LAB_COLLAPSE_NO_EVENT||ductility_index<event_index)){
  c.event=LAB_COLLAPSE_DUCTILITY;c.event_load=c.ductility_load;c.event_low=c.event_high=c.ductility_load;c.event_confirmed=true;
 }
 /* stability up to the event, and the largest load reached while stable */
 for(size_t i=0;i<h->increment_count;i++){
  const LabNonlinearIncrement *v=h->increments+i;if(!v->accepted||v->branch!=0)continue;
  if(c.event==LAB_COLLAPSE_DUCTILITY?i>=ductility_index:(event_index!=SIZE_MAX&&i>=event_index))break;
  if(v->stability==LAB_STABILITY_UNKNOWN)c.stability_unknown=true;
  if(v->stability==LAB_STABILITY_STABLE)c.load_stable=fmax(c.load_stable,v->load);
 }
 if(c.event==LAB_COLLAPSE_NO_EVENT){c.lower_bound=true;c.collapse_load=c.load_stable;}
 else c.collapse_load=c.event_load;
 /* the strains and the shear on the way to the event: the accepted points before it, in path order */
 for(size_t i=0;i<h->increment_count;i++){
  const LabNonlinearIncrement *v=h->increments+i;if(!v->accepted||v->branch!=0)continue;
  if(c.event==LAB_COLLAPSE_DUCTILITY?i>ductility_index:(event_index!=SIZE_MAX&&i>=event_index))break;
  c.kappa_at_collapse=fmax(c.kappa_at_collapse,v->maximum_plastic_strain);c.strain_at_collapse=fmax(c.strain_at_collapse,v->maximum_total_strain);c.shear_ratio_at_collapse=fmax(c.shear_ratio_at_collapse,v->shear_ratio);
 }
 *out=c;return lab_result(LAB_OK,0,"collapse summary");
}
LabResult lab_collapse_of(const LabStructuralResult *r,LabCollapse *out){
 if(!r||!r->nonlinear||!r->definition)return lab_result(LAB_INVALID,0,"collapse needs a nonlinear shell result with its definition");
 const LabProject *p=lab_project(r->definition);double limit=0;
 for(size_t i=0;i<lab_structural_region_count(p);i++){
  const LabStructuralRegion *region=lab_structural_region_at(p,i);if(region->study!=r->study)continue;
  const LabStructuralMaterial *material=lab_structural_material(p,region->material);if(!material)continue;
  for(size_t k=0;k<lab_structural_plastic_count(p);k++){const LabStructuralPlastic *pl=lab_structural_plastic_at(p,k);if(pl->material==material->id)limit=limit>0?fmin(limit,pl->plastic_limit):pl->plastic_limit;}
 }
 return lab_collapse_summary(r->nonlinear,limit,out);
}
