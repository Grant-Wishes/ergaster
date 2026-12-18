#include "lab/task.h"
#include "lab/cad.h"
#include "lab/requirement.h"
#include "lab/utf8.h"
#include "internal.h"
#include "requirement_internal.h"
#include "task_internal.h"
#include <inttypes.h>
#include <math.h>
#include <stdio.h>
#include <string.h>

/* Phase 24C. The template of a task: accessors, the grid, the invariants of a stored record, the semantic check against the project, and the Command Core mutation. The template is a plain table of
   the project (undoable, in the history); a RUN copies it (task_journal.c), so nothing here is consulted to interpret a run. Specification: docs/TASKS.md. */
size_t lab_task_count(const LabProject *p){return p?p->tasks_count:0;}
const LabTask *lab_task_at(const LabProject *p,size_t i){return p&&i<p->tasks_count?p->tasks+i:NULL;}
const LabTask *lab_task(const LabProject *p,LabId id){const LabIndexEntry *e=lab_index(p,id);return e&&e->kind==LAB_ID_TASK?p->tasks+e->index:NULL;}

/* ---- the grid ---- */
size_t lab_task_points(const LabTaskVariable *v){
 if(!v||!isfinite(v->lo)||!isfinite(v->hi)||!isfinite(v->step)||!(v->step>0)||!(v->hi>v->lo))return 0;
 double n=(v->hi-v->lo)/v->step,r=floor(n+0.5);
 if(fabs(n-r)>1e-9*fmax(1,fabs(n))||r<1||r>(double)(LAB_TASK_POINTS-1))return 0;
 return (size_t)r+1;
}
double lab_task_value(const LabTaskVariable *v,size_t k){return v->lo+(double)k*v->step;}
bool lab_task_index(const LabTaskVariable *v,double value,size_t *k){
 size_t points=lab_task_points(v);
 if(!points||!isfinite(value))return false;
 double n=(value-v->lo)/v->step,r=floor(n+0.5);
 if(fabs(n-r)>1e-6||r<0||r>=(double)points)return false;
 if(k)*k=(size_t)r;
 return true;
}
LabUnitKind lab_task_variable_kind(const LabProject *p,const LabTaskVariable *v){
 const LabParameter *parameter=v&&v->count?lab_parameter(p,v->parameter[0]):NULL;
 return parameter?parameter->kind:LAB_SCALAR;
}
bool lab_task_expression(LabUnitKind kind,double si,char out[LAB_EXPR_CAP]){
 double v=kind==LAB_LENGTH?si*1e3:kind==LAB_ANGLE?si*180.0/LAB_PI:si;if(fabs(v)<1e-12)v=0;
 int n=snprintf(out,LAB_EXPR_CAP,"%.10g%s",v,kind==LAB_LENGTH?" mm":kind==LAB_ANGLE?" deg":"");
 return n>0&&n<LAB_EXPR_CAP;
}
size_t lab_task_overrides(const LabProject *p,const LabTask *t,const size_t k[LAB_TASK_VARIABLES],LabId *parameters,char (*expressions)[LAB_EXPR_CAP]){
 size_t n=0;
 for(unsigned i=0;i<t->variable_count;i++){
  const LabTaskVariable *v=t->variable+i;char text[LAB_EXPR_CAP];
  if(!lab_task_expression(lab_task_variable_kind(p,v),lab_task_value(v,k[i]),text))text[0]=0;
  for(unsigned j=0;j<v->count;j++){parameters[n]=v->parameter[j];memcpy(expressions[n],text,LAB_EXPR_CAP);n++;}
 }
 return n;
}

bool lab_task_equal(const LabTask *a,const LabTask *b){
 if(a->id!=b->id||a->version!=b->version||a->sense!=b->sense||a->target!=b->target||a->objective_variable!=b->objective_variable||a->engine!=b->engine)return false;
 if(a->variable_count!=b->variable_count||a->requirement_count!=b->requirement_count||a->max_evaluations!=b->max_evaluations||a->max_seconds!=b->max_seconds||strcmp(a->name,b->name))return false;
 for(unsigned i=0;i<LAB_TASK_VARIABLES;i++){
  const LabTaskVariable *x=a->variable+i,*y=b->variable+i;
  if(x->count!=y->count||x->safer!=y->safer||x->lo!=y->lo||x->hi!=y->hi||x->step!=y->step)return false;
  for(unsigned k=0;k<LAB_TASK_VARIABLE_PARAMETERS;k++)if(x->parameter[k]!=y->parameter[k])return false;
 }
 for(unsigned i=0;i<LAB_TASK_REQUIREMENTS;i++)if(a->requirement[i]!=b->requirement[i])return false;
 return true;
}
/* ---- the invariants of a stored template ---- */
bool lab_task_fields_valid(const LabTask *t,char *why,size_t capacity){
#define BAD(text) do{snprintf(why,capacity,"task \"%.60s\": %s",t->name,text);return false;}while(0)
 if(t->version!=LAB_TASK_VERSION||!lab_name_valid(t->name))BAD("invalid version or name");
 if(t->sense>LAB_TASK_MAXIMIZE||t->engine>LAB_TASK_ENGINE_EXTERNAL||t->target>LAB_TASK_OBJECTIVE_VARIABLE)BAD("invalid sense, engine or objective");
 if(t->variable_count<1||t->variable_count>LAB_TASK_VARIABLES)BAD("one to three decision variables are required");
 if(t->sense==LAB_TASK_REACH?(t->target!=LAB_TASK_OBJECTIVE_MASS||t->objective_variable):(t->target==LAB_TASK_OBJECTIVE_VARIABLE?t->objective_variable>=t->variable_count:t->objective_variable!=0))BAD("the objective does not fit the sense");
 if(t->requirement_count<1||t->requirement_count>LAB_TASK_REQUIREMENTS)BAD("one to eight requirements are required");
 if(t->max_evaluations<1||t->max_evaluations>LAB_TASK_MAX_EVALUATIONS)BAD("the evaluation budget is 1 to 256");
 if(!isfinite(t->max_seconds)||t->max_seconds<0||t->max_seconds>86400)BAD("the time budget is 0 (none) to 86400 seconds");
 for(unsigned i=0;i<LAB_TASK_VARIABLES;i++){
  const LabTaskVariable *v=t->variable+i;
  if(i>=t->variable_count){LabTaskVariable zero={0};if(memcmp(v,&zero,sizeof zero))BAD("unused variable slot is not empty");continue;}
  if(v->count<1||v->count>LAB_TASK_VARIABLE_PARAMETERS||v->safer>LAB_TASK_SAFER_DOWN)BAD("a variable drives one to four parameters and declares which direction is safer");
  for(unsigned k=0;k<LAB_TASK_VARIABLE_PARAMETERS;k++){
   if(k>=v->count){if(v->parameter[k])BAD("unused parameter slot is not empty");continue;}
   if(!v->parameter[k])BAD("a variable names a parameter that is not set");
   for(unsigned j=0;j<i;j++)for(unsigned m=0;m<t->variable[j].count;m++)if(t->variable[j].parameter[m]==v->parameter[k])BAD("a parameter is driven by two variables");
   for(unsigned m=0;m<k;m++)if(v->parameter[m]==v->parameter[k])BAD("a parameter is listed twice");
  }
  if(!isfinite(v->lo)||!isfinite(v->hi)||!isfinite(v->step)||fabs(v->lo)>1e9||fabs(v->hi)>1e9||!(v->step>0)||!(v->hi>v->lo))BAD("a variable needs a finite range lo < hi and a step > 0");
  if(!lab_task_points(v))BAD("the range of a variable must hold a whole number of steps, 2 to 4096 grid points");
 }
 for(unsigned i=0;i<LAB_TASK_REQUIREMENTS;i++){
  if(i>=t->requirement_count){if(t->requirement[i])BAD("unused requirement slot is not empty");continue;}
  if(!t->requirement[i])BAD("a requirement is not set");
  for(unsigned j=0;j<i;j++)if(t->requirement[j]==t->requirement[i])BAD("a requirement is listed twice");
 }
#undef BAD
 return true;
}
LabResult lab_task_validate(const LabProject *p){
 if(p->tasks_count>LAB_TASK_LIMIT)return lab_result(LAB_INVALID,0,"task limit 16");
 char why[192];
 for(size_t i=0;i<p->tasks_count;i++){
  const LabTask *t=p->tasks+i;
  if(!lab_task_fields_valid(t,why,sizeof why))return lab_result(LAB_INVALID,t->id,why);
  for(size_t j=0;j<i;j++)if(!strcmp(p->tasks[j].name,t->name))return lab_result(LAB_INVALID,t->id,"task names must be unique");
 }
 return lab_result(LAB_OK,0,"tasks valid");
}

/* ---- the semantic check ---- */
LabResult lab_task_check(const LabProject *p,const LabTask *t){
 char why[400];
 for(unsigned i=0;i<t->variable_count;i++){
  const LabTaskVariable *v=t->variable+i;LabUnitKind kind=LAB_SCALAR;
  for(unsigned k=0;k<v->count;k++){
   const LabParameter *parameter=lab_parameter(p,v->parameter[k]);
   if(!parameter)return lab_result(LAB_REFERENCE_MISSING,v->parameter[k],"a variable drives a parameter that does not exist");
   if(k==0)kind=parameter->kind;else if(parameter->kind!=kind)return lab_result(LAB_INVALID,parameter->id,"the parameters of one variable must have the same kind (length, angle or scalar)");
  }
 }
 for(unsigned i=0;i<t->requirement_count;i++){
  const LabRequirement *r=lab_requirement(p,t->requirement[i]);
  if(!r)return lab_result(LAB_REFERENCE_MISSING,t->requirement[i],"the task names a requirement that does not exist");
  if(r->quantity==LAB_REQ_MASS)continue;
  for(unsigned k=0;k<r->count;k++){
   if(!r->evidence[k]){
    snprintf(why,sizeof why,"requirement \"%.60s\" case %u links no verification study: one solve is never a verdict, so no point could be judged admissible; link the study that carries its evidence",r->name,k+1);
    return lab_result(LAB_INVALID,r->id,why);
   }
   LabResult e=lab_requirement_check_evidence(p,r,k);if(e.code)return e;
   if(!lab_requirement_study_fits(p,r,r->study[k],why,sizeof why))return lab_result(LAB_INVALID,r->study[k],why);
  }
 }
 return lab_result(LAB_OK,t->id,"task consistent with the project");
}

/* ---- the command ---- */
static bool name_taken(const LabProject *p,const char *name,LabId except){
 for(size_t i=0;i<p->tasks_count;i++)if(p->tasks[i].id!=except&&!strcmp(p->tasks[i].name,name))return true;
 return false;
}
LabResult lab_task_mutate(LabProject *p,const LabCommand *c){
 size_t at=SIZE_MAX;for(size_t i=0;i<p->tasks_count;i++)if(p->tasks[i].id==c->id)at=i;
 if(c->kind==LAB_DELETE_TASK){
  if(at==SIZE_MAX)return lab_result(LAB_NOT_FOUND,c->id,"task missing");
  memmove(p->tasks+at,p->tasks+at+1,(p->tasks_count-at-1)*sizeof *p->tasks);p->tasks_count--;return lab_result(LAB_OK,c->id,"task deleted");
 }
 LabTask t=c->task;t.id=c->id;if(!t.version)t.version=LAB_TASK_VERSION;
 char why[192];
 if(!lab_task_fields_valid(&t,why,sizeof why))return lab_result(LAB_INVALID,t.id,why);
 if(name_taken(p,t.name,t.id))return lab_result(LAB_CONFLICT,t.id,"a task of this name exists");
 LabResult s=lab_task_check(p,&t);if(s.code)return s;
 if(at!=SIZE_MAX){p->tasks[at]=t;return lab_result(LAB_OK,t.id,"task edited");}
 if(c->id)return lab_result(LAB_NOT_FOUND,c->id,"task missing");
 if(p->next_id==UINT64_MAX)return lab_result(LAB_CONFLICT,0,"ID space exhausted");
 if(p->tasks_count>=LAB_TASK_LIMIT)return lab_result(LAB_CONFLICT,0,"task limit 16");
 t.id=p->next_id++;LabResult a=lab_append_tasks(p,&t);a.id=t.id;return a;
}
/* Create or edit through the editor: the state of the task in the JOURNAL decides whether it may still be edited (the journal is not visible to the Command Core). */
LabResult lab_task_set(LabEditor *e,const LabTask *t){
 if(!e||!t)return lab_result(LAB_INVALID,0,"invalid task request");
 if(t->id){LabResult can=lab_task_can(lab_task_state(e,t->id),LAB_TASK_EVENT_EDIT);if(can.code)return can;}
 LabCommand c={.kind=LAB_SET_TASK,.id=t->id,.task=*t};return lab_apply(e,&c);
}
LabResult lab_task_delete(LabEditor *e,LabId id){
 if(!e)return lab_result(LAB_INVALID,0,"invalid task request");
 LabResult can=lab_task_can(lab_task_state(e,id),LAB_TASK_EVENT_DELETE);if(can.code)return can;
 LabCommand c={.kind=LAB_DELETE_TASK,.id=id};return lab_apply(e,&c);
}
