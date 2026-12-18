#include "lab/task_engine.h"
#include "lab/cad.h"
#include "lab/evaluate.h"
#include "lab/variant.h"
#include "internal.h"
#include "text.h"
#include "task_internal.h"
#include <inttypes.h>
#include <locale.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* Phase 24C. The frozen context of a run and the judgment of one point (task_engine.h has the contract). Everything a verdict depends on is held here, by value: the project as it stood, the
   requirements, their hash, the model hash. The local engine and the bridge for external agents judge through this one object. */
struct LabTaskContext {
 LabTask task;LabProject base;bool base_ready;
 LabRequirement requirement[LAB_TASK_REQUIREMENTS];
 uint64_t base_hash,requirements_hash;
 bool mass_known;double base_mass;
 unsigned points[LAB_TASK_VARIABLES];
 double base_value[LAB_TASK_VARIABLES];bool base_on_grid;size_t base_grid[LAB_TASK_VARIABLES];
 };
uint64_t lab_requirements_hash(const LabRequirement *requirements,size_t count){
 char *text=NULL;size_t length=0;FILE *f=open_memstream(&text,&length);if(!f)return 0;
 locale_t loc=newlocale(LC_NUMERIC_MASK,"C",(locale_t)0);if(!loc){fclose(f);free(text);return 0;}
 locale_t old=uselocale(loc);for(size_t i=0;i<count;i++)lab_requirement_write_one(f,requirements+i);uselocale(old);freelocale(loc);
 if(fclose(f)){free(text);return 0;}
 uint64_t h=UINT64_C(14695981039346656037);for(size_t i=0;i<length;i++){h^=(unsigned char)text[i];h*=UINT64_C(1099511628211);}
 free(text);return h;
}
const LabTask *lab_task_context_task(const LabTaskContext *c){return &c->task;}
const LabProject *lab_task_context_base(const LabTaskContext *c){return &c->base;}
uint64_t lab_task_context_base_hash(const LabTaskContext *c){return c->base_hash;}
uint64_t lab_task_context_requirements_hash(const LabTaskContext *c){return c->requirements_hash;}
bool lab_task_context_base_mass(const LabTaskContext *c,double *mass){if(mass)*mass=c->base_mass;return c->mass_known;}
void lab_task_context_points(const LabTaskContext *c,unsigned points[LAB_TASK_VARIABLES]){memcpy(points,c->points,sizeof c->points);}
void lab_task_context_destroy(LabTaskContext *c){
 if(!c)return;
 if(c->base_ready)lab_project_free(&c->base);
 free(c);
}

/* The mass of the Parts that own the decision variables (every Part when a parameter belongs to the project): what the objective "mass" and the report of mass changes mean. */
static bool mass_of(const LabTaskContext *c,const LabProject *p,double *mass){
 LabId parts[LAB_TASK_VARIABLES*LAB_TASK_VARIABLE_PARAMETERS];size_t n=0;bool all=false;
 for(unsigned i=0;i<c->task.variable_count;i++)for(unsigned k=0;k<c->task.variable[i].count;k++){
  const LabParameter *parameter=lab_parameter(p,c->task.variable[i].parameter[k]);
  if(!parameter||!parameter->part){all=true;continue;}
  bool seen=false;for(size_t j=0;j<n;j++)seen|=parts[j]==parameter->part;
  if(!seen)parts[n++]=parameter->part;
 }
 /* a cache of its own for every project: a cache is keyed by the address and the revision of the project it was built for, and a materialized point is freed and allocated again at the same address */
 LabCadCache *cache=lab_cad_cache_create();if(!cache)return false;
 double total=0;bool ok=true;
 if(all||!n){LabDefinitionMass m;ok=!lab_definition_mass(p,cache,0,&m).code&&!m.unknown&&m.parts;total=m.mass;}
 else for(size_t j=0;j<n&&ok;j++){LabDefinitionMass m;ok=!lab_definition_mass(p,cache,parts[j],&m).code&&!m.unknown;total+=m.mass;}
 lab_cad_cache_destroy(cache);
 if(ok)*mass=total;
 return ok;
}
LabResult lab_task_context_create(const LabEditor *live,LabId task,LabTaskContext **out){
 if(!live||!out)return lab_result(LAB_INVALID,task,"invalid context request");
 *out=NULL;const LabProject *p=lab_project(live);const LabTask *t=lab_task(p,task);
 if(!t)return lab_result(LAB_NOT_FOUND,task,"task not found");
 LabResult checked=lab_task_check(p,t);if(checked.code)return checked;
 if(lab_variant_count(p)+2>LAB_VARIANT_LIMIT)return lab_result(LAB_CONFLICT,task,"the project has no room for the proposal: a task needs two free variant slots (the proposal and the former baseline when it is promoted)");
 if(!lab_task_journal_room(live,t->max_evaluations+1))return lab_result(LAB_CONFLICT,task,"the task journal is full (64 runs, 2048 attempts): purge the runs of tasks that were deleted (task.purge)");
 LabTaskContext *c=calloc(1,sizeof *c);if(!c)return lab_result(LAB_OOM,task,"context allocation");
 c->task=*t;
 for(unsigned i=0;i<t->variable_count;i++)c->points[i]=(unsigned)lab_task_points(t->variable+i);
 for(unsigned i=0;i<t->requirement_count;i++)c->requirement[i]=*lab_requirement(p,t->requirement[i]);
 c->requirements_hash=lab_requirements_hash(c->requirement,t->requirement_count);
 if(!lab_project_clone(&c->base,p)){lab_task_context_destroy(c);return lab_result(LAB_OOM,task,"context allocation");}
 c->base_ready=true;c->base_hash=lab_definition_hash(&c->base);
 c->base_on_grid=true;
 for(unsigned i=0;i<t->variable_count;i++){
  const LabTaskVariable *v=t->variable+i;
  for(unsigned k=0;k<v->count;k++){
   LabQuantity q;LabResult e=lab_parameter_value(&c->base,v->parameter[k],&q);
   if(e.code){lab_task_context_destroy(c);return lab_result(LAB_INVALID,v->parameter[k],"a parameter of the task does not evaluate in the current definition");}
   if(k==0)c->base_value[i]=q.value;else if(fabs(q.value-c->base_value[i])>1e-9*fmax(1,fabs(q.value)))c->base_on_grid=false;   /* the variable drives all its parameters to one value: a baseline that differs is not a point of the grid */
  }
  size_t index;
  if(lab_task_index(v,c->base_value[i],&index))c->base_grid[i]=index;else c->base_on_grid=false;
 }
 /* the definition must materialize: a variant of the baseline with no override is the baseline itself, and it must validate */
 c->mass_known=mass_of(c,&c->base,&c->base_mass);
 if(t->sense!=LAB_TASK_REACH&&t->target==LAB_TASK_OBJECTIVE_MASS&&!c->mass_known){
  lab_task_context_destroy(c);return lab_result(LAB_INVALID,task,"the objective is the mass but the mass of the Parts that own the variables cannot be computed (a Part without an evaluated solid, or without a material with a density)");
 }
 *out=c;return lab_result(LAB_OK,task,"context frozen");
}

bool lab_task_context_mass(const LabTaskContext *c,const size_t *k,double *mass){
 if(!k){if(mass)*mass=c->base_mass;return c->mass_known;}
 LabProject p;if(lab_task_context_materialize(c,k,&p).code)return false;
 double m=0;bool ok=mass_of(c,&p,&m);lab_project_free(&p);if(ok&&mass)*mass=m;return ok;
}
void lab_task_context_base_coordinates(const LabTaskContext *c,double coordinates[LAB_TASK_VARIABLES],size_t grid[LAB_TASK_VARIABLES],bool *on_grid){
 for(unsigned i=0;i<LAB_TASK_VARIABLES;i++){
  coordinates[i]=i<c->task.variable_count?(c->base_value[i]-c->task.variable[i].lo)/c->task.variable[i].step:0;
  if(grid)grid[i]=c->base_grid[i];
 }
 if(on_grid)*on_grid=c->base_on_grid;
}
LabResult lab_task_context_materialize(const LabTaskContext *c,const size_t *k,LabProject *out){
 LabId parameters[LAB_TASK_VARIABLES*LAB_TASK_VARIABLE_PARAMETERS];char expressions[LAB_TASK_VARIABLES*LAB_TASK_VARIABLE_PARAMETERS][LAB_EXPR_CAP];size_t n=0;
 if(k){
  for(unsigned i=0;i<c->task.variable_count;i++)if(k[i]>=c->points[i])return lab_result(LAB_INVALID,c->task.id,"a grid index is outside the range of its variable");
  n=lab_task_overrides(&c->base,&c->task,k,parameters,expressions);
  for(size_t i=0;i<n;i++)if(!expressions[i][0])return lab_result(LAB_INVALID,c->task.id,"a grid value cannot be written as an expression");
 }
 return lab_project_with_overrides(&c->base,parameters,(const char (*)[LAB_EXPR_CAP])expressions,n,out);
}
LabResult lab_task_context_point_hash(const LabTaskContext *c,const size_t *k,uint64_t *hash){
 LabProject p;LabResult r=lab_task_context_materialize(c,k,&p);if(r.code)return r;
 *hash=lab_definition_hash(&p);lab_project_free(&p);return r;
}

size_t lab_task_context_needs(const LabTaskContext *c,LabTaskNeed *needs,size_t capacity){
 size_t n=0;
 for(unsigned i=0;i<c->task.requirement_count;i++){
  const LabRequirement *r=c->requirement+i;
  for(unsigned k=0;k<r->count;k++){
   if(!r->evidence[k])continue;
   bool seen=false;for(size_t j=0;j<n;j++)seen|=needs[j].kind==LAB_JOB_VERIFICATION&&needs[j].id==r->evidence[k];
   if(!seen&&n<capacity)needs[n++]=(LabTaskNeed){.kind=LAB_JOB_VERIFICATION,.id=r->evidence[k]};
  }
 }
 return n;
}
LabResult lab_task_context_judge(const LabTaskContext *c,const LabProject *project,LabRequirementLookup lookup,void *user,LabRequirementOutcome outcomes[LAB_TASK_REQUIREMENTS]){
 for(unsigned i=0;i<c->task.requirement_count;i++){
  LabResult r=lab_requirement_evaluate(project,c->requirement+i,lookup,user,outcomes+i);if(r.code)return r;
 }
 return lab_result(LAB_OK,c->task.id,"point judged");
}

static unsigned scope_mask(const LabScopeCode *codes,unsigned count){unsigned m=0;for(unsigned i=0;i<count;i++)m|=1u<<codes[i];return m;}
static double sane(double v){return isfinite(v)?v:0;}
LabResult lab_task_context_attempt(const LabTaskContext *c,const size_t *k,const LabProject *project,const LabRequirementOutcome *outcomes,const char *failure,LabTaskAttempt *a){
 memset(a,0,sizeof *a);a->task=c->task.id;a->baseline=k==NULL;
 for(unsigned i=0;i<c->task.variable_count;i++){
  a->grid[i]=k?(unsigned)k[i]:(unsigned)c->base_grid[i];
  a->value[i]=k?lab_task_value(c->task.variable+i,k[i]):c->base_value[i];
 }
 a->mass_known=project&&mass_of(c,project,&a->mass);
 if(c->task.sense!=LAB_TASK_REACH){
  if(c->task.target==LAB_TASK_OBJECTIVE_MASS){a->has_objective=a->mass_known;a->objective=a->mass;}
  else{a->has_objective=true;a->objective=a->value[c->task.objective_variable];}
 }
 bool failed=failure&&failure[0];a->failed=failed;a->count=c->task.requirement_count;
 bool all=!failed;unsigned worst=0;int severity=-1;
 for(unsigned i=0;i<a->count;i++){
  LabTaskResult *x=a->result+i;const LabRequirement *r=c->requirement+i;x->requirement=r->id;x->quantity=r->quantity;x->sense=r->sense;
  if(failed){x->verdict=LAB_VERDICT_NOT_EVALUATED;x->why=LAB_WHY_NO_RESULT;snprintf(x->why_text,sizeof x->why_text,"%.119s",failure);all=false;continue;}
  const LabRequirementOutcome *o=outcomes+i;x->verdict=o->verdict;x->confidence=o->confidence;
  if(o->verdict!=LAB_VERDICT_MEETS)all=false;
  if(o->count){
   const LabRequirementCheck *g=o->cases+o->governing;x->why=g->why;snprintf(x->why_text,sizeof x->why_text,"%.119s",g->why_text);
   x->has_value=g->has_value;x->value=sane(g->value);x->has_band=g->has_band;x->band=sane(g->band);x->limit=g->limit_ok?sane(g->limit):0;
   x->margin_ok=g->margin_ok;x->margin_difference=g->margin_difference;x->margin=sane(g->margin);x->margin_low=sane(g->margin_low);
   x->verified_scope=scope_mask(g->scope.verified,g->scope.verified_count);x->not_verified_scope=scope_mask(g->scope.not_verified,g->scope.not_verified_count);
  }
  int s=o->verdict==LAB_VERDICT_FAILS?3:o->verdict==LAB_VERDICT_UNDETERMINED?2:o->verdict==LAB_VERDICT_NOT_EVALUATED?1:0;
  if(s>severity){severity=s;worst=i;}
 }
 a->admissible=all;
 if(failed)snprintf(a->reason,sizeof a->reason,"not judged: the solve did not complete (%.140s)",failure);
 else if(all)snprintf(a->reason,sizeof a->reason,"admissible: every one of the %u requirements is met",a->count);
 else{
  const LabTaskResult *x=a->result+worst;const char *words=x->verdict==LAB_VERDICT_FAILS?"discarded":x->verdict==LAB_VERDICT_UNDETERMINED?"undetermined":"not judged";
  const char *how=x->verdict==LAB_VERDICT_FAILS?"not met":x->verdict==LAB_VERDICT_UNDETERMINED?"cannot be judged":"nothing to judge";
  snprintf(a->reason,sizeof a->reason,"%s: %.60s %s (%.100s)",words,c->requirement[worst].name,how,x->why_text);
 }
 return lab_result(LAB_OK,c->task.id,"attempt built");
}
