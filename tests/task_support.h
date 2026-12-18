#ifndef LAB_TASK_SUPPORT_H
#define LAB_TASK_SUPPORT_H
/* Phase 24C test support: the strip fixture (tests/fixtures/task/make_strip.py), tasks over it, and an ANALYTIC evaluator for the engine: the buckling factor of the strip is
   (b t^3) / (20 mm * (2 mm)^3) (the exact law the beam FEM reproduces to 3e-5), the mass is the real one of the Part. The policy and the runner cannot tell it from the job evaluator, which is the point:
   hundreds of runs, cancellation at every step and failures at chosen evaluations cost nothing, and the FEM is used where it is the subject (test_task_gate.c). */
#include "lab/task_engine.h"
#include "lab/cad.h"
#include "lab/requirement.h"
#include "lab/variant.h"
#include "internal.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#define SUPPORT static __attribute__((unused))

SUPPORT LabId support_parameter(const LabProject *p,const char *name){for(size_t i=0;i<lab_parameter_count(p);i++)if(!strcmp(lab_parameter_at(p,i)->name,name))return lab_parameter_at(p,i)->id;fprintf(stderr,"no parameter %s\n",name);exit(1);}
SUPPORT LabId support_requirement(const LabProject *p,const char *name){for(size_t i=0;i<lab_requirement_count(p);i++)if(!strcmp(lab_requirement_at(p,i)->name,name))return lab_requirement_at(p,i)->id;fprintf(stderr,"no requirement %s\n",name);exit(1);}
/* the thickness t of the strip, minimizing the mass subject to the buckling factor at least 2 and the mass at most 1 kg, on the grid 1.5 .. 4 mm step 0.05 mm */
SUPPORT LabTask support_task(const LabProject *p,const char *name){
 LabTask t={.version=LAB_TASK_VERSION,.sense=LAB_TASK_MINIMIZE,.target=LAB_TASK_OBJECTIVE_MASS,.engine=LAB_TASK_ENGINE_LOCAL,.variable_count=1,.requirement_count=2,.max_evaluations=64};
 t.variable[0]=(LabTaskVariable){.count=1,.safer=LAB_TASK_SAFER_UP,.parameter={support_parameter(p,"t")},.lo=0.0015,.hi=0.004,.step=0.00005};
 t.requirement[0]=support_requirement(p,"Buckling factor at least 2");t.requirement[1]=support_requirement(p,"Mass at most 1 kg");
 snprintf(t.name,sizeof t.name,"%s",name);return t;
}
/* Phase 25A: the journal stamps its events with a clock; the editors of these tests use a fixed one, so that two runs of the same task have the same manifest text whatever the time of the machine
   (test_task.c has the tests of the stamps themselves, with a clock that moves). */
SUPPORT double support_fixed_clock(void *unused){(void)unused;return 1.7e9;}
SUPPORT LabEditor *support_editor(void){
 LabEditor *e=lab_editor_create();LabResult r=lab_load(e,"tests/fixtures/task/strip.lab");
 if(r.code){fprintf(stderr,"cannot load the fixture: %s\n",r.message);exit(1);}lab_task_set_clock(e,support_fixed_clock,NULL);return e;
}
typedef struct {
 double band;                 /* relative half-width of the evidence band the analytic evaluator reports */
 unsigned delay;              /* polls before an evaluation ends (a long solve) */
 unsigned fail_begin,fail_poll;   /* 1-based number of the begin / of the evaluation that fails (0: none) */
 double slow_seconds;         /* an evaluation does not end before this much time has passed; with a time budget it ends as TIME_EXHAUSTED */
 unsigned begins,ends,cancels,evaluations;
 double lambda_scale;         /* multiplies the factor (a design that is stronger than it looks) */
} Analytic;
typedef struct {size_t k[3];bool baseline;unsigned polls,number;double started,seconds_left;bool cancelled;} AnalyticHandle;
SUPPORT double analytic_now(void){struct timespec t;clock_gettime(CLOCK_MONOTONIC,&t);return t.tv_sec+t.tv_nsec*1e-9;}
SUPPORT LabResult analytic_begin(void *user,const LabTaskContext *context,const size_t *k,double seconds_left,void **handle){
 Analytic *a=user;a->begins++;
 if(a->fail_begin&&a->begins==a->fail_begin)return lab_result(LAB_INVALID,0,"the analytic evaluator was told to fail here");
 AnalyticHandle *h=calloc(1,sizeof *h);h->baseline=k==NULL;if(k)memcpy(h->k,k,sizeof h->k);h->number=a->begins;h->started=analytic_now();h->seconds_left=seconds_left;
 (void)context;*handle=h;return lab_result(LAB_OK,0,"started");
}
SUPPORT void fill_outcome(LabRequirementOutcome *o,const LabRequirement *r,LabVerdict verdict,LabVerdictWhy why,double value,double band,double limit,const char *text){
 memset(o,0,sizeof *o);o->requirement=r->id;o->verdict=verdict;o->count=1;o->governing=0;o->confidence=LAB_CONFIDENCE_CONVERGED;
 LabRequirementCheck *c=o->cases;c->study=r->study[0];c->evidence=r->evidence[0];c->verdict=verdict;c->why=why;snprintf(c->why_text,sizeof c->why_text,"%s",text);
 c->has_value=true;c->value=value;c->has_band=true;c->band=band;c->limit_ok=true;c->limit=limit;c->margin_ok=true;c->margin=r->sense==LAB_REQ_AT_LEAST?value/limit:limit/value;c->margin_low=r->sense==LAB_REQ_AT_LEAST?(value-band)/limit:limit/(value+band);c->margin_high=r->sense==LAB_REQ_AT_LEAST?(value+band)/limit:limit/(value-band);
 c->confidence=LAB_CONFIDENCE_CONVERGED;snprintf(c->confidence_text,sizeof c->confidence_text,"CONVERGED (analytic)");
 c->scope.verified_count=2;c->scope.verified[0]=LAB_SCOPE_LINEAR_STABILITY;c->scope.verified[1]=LAB_SCOPE_PERFECT_GEOMETRY;c->scope.not_verified_count=1;c->scope.not_verified[0]=LAB_SCOPE_NOT_YIELD;
 snprintf(c->title,sizeof c->title,"%s: analytic",r->name);snprintf(o->title,sizeof o->title,"%s",c->title);
}
SUPPORT bool analytic_poll(void *user,void *handle,LabRequirementOutcome outcomes[LAB_TASK_REQUIREMENTS],char *failure,size_t capacity,bool *cancelled){
 Analytic *a=user;AnalyticHandle *h=handle;*cancelled=false;failure[0]=0;(void)outcomes;
 if(h->cancelled){*cancelled=true;a->cancels++;return true;}
 if(h->seconds_left>0&&analytic_now()-h->started>h->seconds_left){snprintf(failure,capacity,"TIME_EXHAUSTED");return true;}
 if(a->slow_seconds>0&&analytic_now()-h->started<a->slow_seconds)return false;
 if(++h->polls<=a->delay)return false;
 if(a->fail_poll&&h->number==a->fail_poll){snprintf(failure,capacity,"the analytic solve diverged");return true;}
 return true;
}
SUPPORT void analytic_cancel(void *user,void *handle){(void)user;((AnalyticHandle*)handle)->cancelled=true;}
SUPPORT void analytic_end(void *user,void *handle){Analytic *a=user;a->ends++;free(handle);}
/* the verdicts of a point, computed from its definition: filled in by the caller through this function once the runner asks (see support_judge) */
SUPPORT void support_judge(const LabTaskContext *context,const size_t *k,const Analytic *a,LabRequirementOutcome outcomes[LAB_TASK_REQUIREMENTS]){
 const LabTask *t=lab_task_context_task(context);const LabProject *base=lab_task_context_base(context);
 LabProject point;if(lab_task_context_materialize(context,k,&point).code){fprintf(stderr,"materialize failed\n");exit(1);}
 double width=0,thickness=0;LabQuantity q;
 if(!lab_parameter_value(&point,support_parameter(&point,"b"),&q).code)width=q.value;
 if(!lab_parameter_value(&point,support_parameter(&point,"t"),&q).code)thickness=q.value;
 double lambda=a->lambda_scale*(width*thickness*thickness*thickness)/(0.02*0.002*0.002*0.002);
 for(unsigned i=0;i<t->requirement_count;i++){
  const LabRequirement *r=lab_requirement(base,t->requirement[i]);double limit=0;lab_requirement_limit(base,r,&limit);
  if(r->quantity==LAB_REQ_MASS){double mass=0;lab_task_context_mass(context,k,&mass);fill_outcome(outcomes+i,r,mass<=limit?LAB_VERDICT_MEETS:LAB_VERDICT_FAILS,LAB_WHY_NONE,mass,0,limit,"the mass");continue;}
  double band=a->band*lambda;LabVerdict v;LabVerdictWhy why=LAB_WHY_NONE;char text[100];
  if(lambda-band>=limit){v=LAB_VERDICT_MEETS;snprintf(text,sizeof text,"the conservative end %.4g meets the limit %.4g",lambda-band,limit);}
  else if(lambda+band<limit){v=LAB_VERDICT_FAILS;snprintf(text,sizeof text,"even the optimistic end %.4g violates the limit %.4g",lambda+band,limit);}
  else{v=LAB_VERDICT_UNDETERMINED;why=LAB_WHY_BAND_STRADDLES;snprintf(text,sizeof text,"the band %.4g..%.4g straddles the limit %.4g",lambda-band,lambda+band,limit);}
  fill_outcome(outcomes+i,r,v,why,lambda,band,limit,text);
 }
 lab_project_free(&point);
}
/* the evaluator the runner is given: its poll fills the outcomes through support_judge, so it needs the context of the handle: kept in the handle at begin */
typedef struct {const LabTaskContext *context;Analytic *analytic;} AnalyticBinding;
SUPPORT LabResult bound_begin(void *user,const LabTaskContext *context,const size_t *k,double seconds_left,void **handle){
 AnalyticBinding *b=user;b->context=context;return analytic_begin(b->analytic,context,k,seconds_left,handle);
}
SUPPORT bool bound_poll(void *user,void *handle,LabRequirementOutcome outcomes[LAB_TASK_REQUIREMENTS],char *failure,size_t capacity,bool *cancelled){
 AnalyticBinding *b=user;AnalyticHandle *h=handle;
 if(!analytic_poll(b->analytic,handle,outcomes,failure,capacity,cancelled))return false;
 if(!failure[0]&&!*cancelled){b->analytic->evaluations++;support_judge(b->context,h->baseline?NULL:h->k,b->analytic,outcomes);}
 return true;
}
SUPPORT void bound_cancel(void *user,void *handle){analytic_cancel(((AnalyticBinding*)user)->analytic,handle);}
SUPPORT void bound_end(void *user,void *handle){analytic_end(((AnalyticBinding*)user)->analytic,handle);}
SUPPORT LabTaskEvaluator support_evaluator(Analytic *a,AnalyticBinding *binding){
 binding->analytic=a;binding->context=NULL;
 return (LabTaskEvaluator){.begin=bound_begin,.poll=bound_poll,.cancel=bound_cancel,.end=bound_end,.user=binding};
}
/* run a task to its end with the analytic evaluator */
SUPPORT LabTaskProgress support_run(LabEditor *e,LabId task,Analytic *a){
 AnalyticBinding binding;LabTaskEvaluator ev=support_evaluator(a,&binding);
 LabTaskRunnerOptions options={.parallel=1,.evaluator=&ev};LabTaskRunner *runner=NULL;
 LabResult r=lab_task_runner_start(e,task,&options,&runner);if(r.code){fprintf(stderr,"start: %s\n",r.message);exit(1);}
 LabTaskProgress p=lab_task_runner_run(runner);lab_task_runner_destroy(runner);return p;
}
#endif
