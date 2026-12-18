#include "lab/variant.h"
#include "lab/cad.h"
#include "lab/mechanics.h"
#include "lab/structural.h"
#include "lab/utf8.h"
#include "internal.h"
#include <inttypes.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* Phase 24B-C. The variant record: accessors, invariants, the Command Core mutation (set, delete, promote) and the materialization. Specification and the reasons for each rule: docs/VARIANTS.md.
   Invariants are referential only (the parameters exist, no duplicates, names unique): whether the overrides EVALUATE is a property of baseline and variant together, checked once when a variant is
   set and reported as a state afterwards, so that a baseline edit is never blocked by a variant, and a variant never silently disappears. */
size_t lab_variant_count(const LabProject *p){return p?p->variants_count:0;}
const LabVariant *lab_variant_at(const LabProject *p,size_t i){return p&&i<p->variants_count?p->variants+i:NULL;}
const LabVariant *lab_variant(const LabProject *p,LabId id){const LabIndexEntry *e=lab_index(p,id);return e&&e->kind==LAB_ID_VARIANT?p->variants+e->index:NULL;}

static bool bad_variant(const LabProject *p,const LabVariant *v,char *why,size_t capacity){
#define BAD(text) do{snprintf(why,capacity,"variant \"%.60s\": %s",v->name,text);return true;}while(0)
 if(v->version!=LAB_VARIANT_VERSION||!lab_name_valid(v->name))BAD("invalid version or name");
 if(!memchr(v->note,0,sizeof v->note)||!lab_utf8_valid(v->note,strlen(v->note),true))BAD("invalid note");
 if(v->count<1||v->count>LAB_VARIANT_OVERRIDES)BAD("an override list of 1 to 16 parameters is required");
 for(unsigned k=0;k<LAB_VARIANT_OVERRIDES;k++){
  if(k>=v->count){if(v->parameter[k]||v->expression[k][0])BAD("unused override slot is not empty");continue;}
  const LabParameter *parameter=lab_parameter(p,v->parameter[k]);
  if(!parameter)BAD("overrides a parameter that does not exist");
  if(!memchr(v->expression[k],0,LAB_EXPR_CAP)||!v->expression[k][0])BAD("an override expression is empty or unterminated");
  for(unsigned j=0;j<k;j++)if(v->parameter[j]==v->parameter[k])BAD("overrides one parameter twice");
 }
#undef BAD
 return false;
}
LabResult lab_variant_validate(const LabProject *p){
 if(p->variants_count>LAB_VARIANT_LIMIT)return lab_result(LAB_INVALID,0,"variant limit 32");
 char why[192];
 for(size_t i=0;i<p->variants_count;i++){
  const LabVariant *v=p->variants+i;
  if(bad_variant(p,v,why,sizeof why))return lab_result(LAB_INVALID,v->id,why);
  for(size_t j=0;j<i;j++)if(!strcmp(p->variants[j].name,v->name))return lab_result(LAB_INVALID,v->id,"variant names must be unique");
 }
 return lab_result(LAB_OK,0,"variants valid");
}

LabResult lab_project_with_overrides(const LabProject *src,const LabId *parameters,const char (*expressions)[LAB_EXPR_CAP],size_t count,LabProject *out){
 if(!src||!out||(count&&(!parameters||!expressions)))return lab_result(LAB_INVALID,0,"invalid override request");
 if(!lab_project_clone(out,src))return lab_result(LAB_OOM,0,"variant materialization allocation failed");
 for(size_t k=0;k<count;k++){
  const LabIndexEntry *e=lab_index(out,parameters[k]);
  if(!e||e->kind!=LAB_ID_PARAMETER||!memchr(expressions[k],0,LAB_EXPR_CAP)){LabId id=parameters[k];lab_project_free(out);return lab_result(LAB_REFERENCE_MISSING,id,"override of a parameter that does not exist");}
  memcpy(out->parameters[e->index].expression,expressions[k],LAB_EXPR_CAP);
 }
 LabResult v=lab_validate(out);
 if(v.code){lab_project_free(out);if(v.code==LAB_INVARIANT)v.code=LAB_INVALID;return v;}
 return lab_result(LAB_OK,0,"overrides applied");
}
LabResult lab_variant_materialize(const LabProject *base,LabId variant,LabEditor **out){
 if(!base||!out)return lab_result(LAB_INVALID,0,"invalid materialization request");
 *out=NULL;const LabVariant *v=NULL;
 if(variant&&!(v=lab_variant(base,variant)))return lab_result(LAB_NOT_FOUND,variant,"variant not found");
 LabProject m;LabResult r=lab_project_with_overrides(base,v?v->parameter:NULL,v?(const char (*)[LAB_EXPR_CAP])v->expression:NULL,v?v->count:0,&m);
 if(r.code){if(v){char message[320];snprintf(message,sizeof message,"variant \"%.60s\" does not evaluate on this baseline: %.100s",v->name,r.message);r=lab_result(r.code,r.id,message);}return r;}
 /* the evaluated definition carries neither the alternatives nor the requirements: they are not part of what a solve sees */
 free(m.variants);m.variants=NULL;m.variants_count=0;free(m.requirements);m.requirements=NULL;m.requirements_count=0;
 r=lab_reindex(&m);if(r.code){lab_project_free(&m);return r;}
 LabEditor *e=lab_editor_create();if(!e){lab_project_free(&m);return lab_result(LAB_OOM,0,"editor allocation failed");}
 lab_project_free(&e->project);e->project=m;e->revision=m.revision;
 *out=e;return lab_result(LAB_OK,variant,variant?"variant materialized":"baseline");
}

size_t lab_variant_changes(const LabProject *base,const LabVariant *v,LabVariantChange *out,size_t capacity){
 if(!base||!v||!out)return 0;
 LabEditor *materialized=NULL;bool ok=!lab_variant_materialize(base,v->id,&materialized).code;
 size_t n=0;
 for(unsigned k=0;k<v->count&&n<capacity;k++){
  const LabParameter *parameter=lab_parameter(base,v->parameter[k]);if(!parameter)continue;
  LabVariantChange *c=out+n++;memset(c,0,sizeof *c);
  c->parameter=parameter->id;c->part=parameter->part;c->kind=parameter->kind;
  snprintf(c->name,sizeof c->name,"%s",parameter->name);snprintf(c->baseline,sizeof c->baseline,"%s",parameter->expression);snprintf(c->variant,sizeof c->variant,"%s",v->expression[k]);
  LabQuantity q;
  if(!lab_parameter_value(base,parameter->id,&q).code)c->baseline_si=q.value;
  if(ok&&!lab_parameter_value(lab_project(materialized),parameter->id,&q).code){c->variant_si=q.value;c->evaluated=true;}
 }
 lab_editor_destroy(materialized);
 return n;
}

/* ---- mass of the definition ---- */
static double density_of(const LabProject *p,LabId part){
 double density=0;
 for(size_t i=0;i<lab_structural_region_count(p);i++){
  const LabStructuralRegion *region=lab_structural_region_at(p,i);
  if(region->part!=part)continue;
  const LabStructuralMaterial *m=lab_structural_material(p,region->material);const LabMaterial *base=m?lab_material(p,m->material):NULL;
  if(base&&base->density>0){
   if(density>0&&density!=base->density)return -1;
   density=base->density;
  }
 }
 if(density>0)return density;
 const LabMaterial *linked=lab_material(p,lab_entity_material(p,part));
 return linked&&linked->density>0?linked->density:0;
}
LabResult lab_definition_mass(const LabProject *p,LabCadCache *cache,LabId part,LabDefinitionMass *out){
 if(!p||!cache||!out)return lab_result(LAB_INVALID,0,"invalid mass request");
 memset(out,0,sizeof *out);out->exact=true;
 LabResult r=lab_cad_update(cache,p);if(r.code)return r;
 for(size_t i=0;i<lab_entity_count(p);i++){
  const LabEntity *e=lab_entity_at(p,i);if(e->type!=LAB_PART||(part&&e->id!=part))continue;
  LabMeasurements m;double density=density_of(p,e->id);
  if(density<0)return lab_result(LAB_CONFLICT,e->id,"conflicting material densities across studies of this part");
  if(lab_cad_measure(cache,e->id,&m).code||!m.bodies||!(density>0)){out->unknown++;continue;}
  out->mass+=m.volume*density;out->parts++;
 }
 out->tolerance=LAB_RELATIVE_TOL*out->mass;
 if(part&&!out->parts)return lab_result(LAB_NOT_FOUND,part,"the Part has no evaluated solid or no material with a density");
 return lab_result(LAB_OK,part,"mass of the definition");
}

/* ---- the command ---- */
static bool name_taken(const LabProject *p,const char *name,LabId except){
 for(size_t i=0;i<p->variants_count;i++)if(p->variants[i].id!=except&&!strcmp(p->variants[i].name,name))return true;
 return false;
}
static LabResult checked(LabProject *p,const LabVariant *v){
 char why[192];
 if(bad_variant(p,v,why,sizeof why))return lab_result(LAB_INVALID,v->id,why);
 if(name_taken(p,v->name,v->id))return lab_result(LAB_CONFLICT,v->id,"a variant of this name exists");
 LabProject m;LabResult r=lab_project_with_overrides(p,v->parameter,(const char (*)[LAB_EXPR_CAP])v->expression,v->count,&m);
 if(r.code){char message[320];snprintf(message,sizeof message,"the overrides of \"%.60s\" do not evaluate on this baseline: %.100s",v->name,r.message);return lab_result(r.code,r.id,message);}
 lab_project_free(&m);return lab_result(LAB_OK,v->id,"variant evaluates");
}
LabResult lab_variant_mutate(LabProject *p,const LabCommand *c){
 size_t at=SIZE_MAX;for(size_t i=0;i<p->variants_count;i++)if(p->variants[i].id==c->id)at=i;
 if(c->kind==LAB_DELETE_VARIANT){
  if(at==SIZE_MAX)return lab_result(LAB_NOT_FOUND,c->id,"variant missing");
  memmove(p->variants+at,p->variants+at+1,(p->variants_count-at-1)*sizeof *p->variants);p->variants_count--;return lab_result(LAB_OK,c->id,"variant deleted");
 }
 if(c->kind==LAB_SET_VARIANT){
  LabVariant v=c->variant;v.id=c->id;if(!v.version)v.version=LAB_VARIANT_VERSION;
  if(at!=SIZE_MAX){LabResult r=checked(p,&v);if(r.code)return r;p->variants[at]=v;return lab_result(LAB_OK,c->id,"variant edited");}
  if(c->id)return lab_result(LAB_NOT_FOUND,c->id,"variant missing");
  if(p->next_id==UINT64_MAX)return lab_result(LAB_CONFLICT,0,"ID space exhausted");
  if(p->variants_count>=LAB_VARIANT_LIMIT)return lab_result(LAB_CONFLICT,0,"variant limit 32");
  LabResult r=checked(p,&v);if(r.code)return r;
  v.id=p->next_id++;r=lab_append_variants(p,&v);r.id=v.id;return r;
 }
 /* LAB_PROMOTE_VARIANT: the variant becomes the baseline. The baseline expressions of the overridden parameters take the variant's, the variant is deleted, and (c->other == 1) the
    former baseline is kept as the variant "Baseline r<revision>" holding the expressions it replaced: one history entry, undo restores baseline and variant byte for byte. */
 if(at==SIZE_MAX)return lab_result(LAB_NOT_FOUND,c->id,"variant missing");
 LabVariant promoted=p->variants[at],former={.version=LAB_VARIANT_VERSION,.count=promoted.count};
 for(unsigned k=0;k<promoted.count;k++){
  const LabIndexEntry *e=lab_index(p,promoted.parameter[k]);if(!e||e->kind!=LAB_ID_PARAMETER)return lab_result(LAB_REFERENCE_MISSING,promoted.parameter[k],"override of a parameter that does not exist");
  former.parameter[k]=promoted.parameter[k];memcpy(former.expression[k],p->parameters[e->index].expression,LAB_EXPR_CAP);
  memcpy(p->parameters[e->index].expression,promoted.expression[k],LAB_EXPR_CAP);
 }
 memmove(p->variants+at,p->variants+at+1,(p->variants_count-at-1)*sizeof *p->variants);p->variants_count--;
 if(c->other==1){
  if(p->next_id==UINT64_MAX)return lab_result(LAB_CONFLICT,0,"ID space exhausted");
  snprintf(former.name,sizeof former.name,"Baseline r%" PRIu64,p->revision);
  for(unsigned n=2;name_taken(p,former.name,0)&&n<100;n++)snprintf(former.name,sizeof former.name,"Baseline r%" PRIu64 " (%u)",p->revision,n);
  snprintf(former.note,sizeof former.note,"the baseline before \"%.60s\" was promoted",promoted.name);
  former.id=p->next_id++;LabResult r=lab_append_variants(p,&former);if(r.code)return r;
 }
 return lab_result(LAB_OK,c->id,"variant promoted to baseline");
}
