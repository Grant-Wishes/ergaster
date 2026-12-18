#include "agent_internal.h"
#include "lab/dependency.h"
#include "lab/result_store.h"
#include "lab/requirement.h"
#include "lab/variant.h"
#include "internal.h"
#include <inttypes.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* Phase 24B. Engineering API v2: requirements, verdicts and variants. The record tools (requirement.set / list / inspect, variant.set / list / inspect) come from the record catalog; this file
   is the rest: delete, promote, parse_limit, evaluate, attention, compare. Results are session-scoped, as everywhere in the API: a verdict is computed from the runs of THIS session
   against the definition the session sees (the draft, else the live project, else a materialized variant). Nothing here solves, so nothing here consumes the experiment budget.
   Every number is returned in full SI together with its suggested display string (lab_format_value): the client may draw the string, or format the number itself. docs/REQUIREMENTS.md. */
static LabResult res(LabCode code,LabId id,const char *message){LabResult r={.code=code,.id=id};snprintf(r.message,sizeof r.message,"%s",message);return r;}
static bool id_arg(const LabJson *j,unsigned a,const char *key,LabId *out){return lab_json_id(j,lab_json_get(j,a,key),out);}

/* ---- display ---- */
static void formatted(LabJsonWriter *w,double value,const LabFormatted *f);
static void number(LabJsonWriter *w,LabFormatKind kind,double value,double band){
 if(!isfinite(value)){lab_json_write(w,"{\"value\":null,\"display\":\"%s\"}",value>0?"unbounded":"n/a");return;}
 LabFormatted f;lab_format_value(kind,value,band,&f);formatted(w,value,&f);
}
/* a number judged against a limit (a value, an end of its band, a margin against 1 or 0): its display has the digits that keep it on its side (lab_format_against) */
static void number_against(LabJsonWriter *w,LabFormatKind kind,double value,double band,double limit){
 if(!isfinite(value)){lab_json_write(w,"{\"value\":null,\"display\":\"%s\"}",value>0?"unbounded":"n/a");return;}
 LabFormatted f;lab_format_against(kind,value,band,limit,&f,NULL);formatted(w,value,&f);
}
static void formatted(LabJsonWriter *w,double value,const LabFormatted *f){
 lab_json_write(w,"{\"value\":%.17g,\"display\":",value);lab_json_quote(w,f->text);lab_json_write(w,",\"number\":");lab_json_quote(w,f->number);lab_json_write(w,",\"unit\":");lab_json_quote(w,f->unit);lab_json_write(w,",\"significant\":%u}",f->significant);
}
static void band_of(LabJsonWriter *w,LabFormatKind kind,double band,double reference){
 LabFormatted f;lab_format_value(kind,band,-1,&f);   /* the band is shown with the digits of the kind: it is an error size, not a result */
 char text[80];snprintf(text,sizeof text,"\xC2\xB1%s",f.text);
 lab_json_write(w,"{\"value\":%.17g,\"display\":",band);lab_json_quote(w,text);lab_json_write(w,",\"relative\":");
 if(reference!=0&&isfinite(reference))lab_json_write(w,"%.17g}",band/fabs(reference));else lab_json_write(w,"null}");
}
static void margin_json(LabJsonWriter *w,const LabRequirementCheck *c,LabFormatKind quantity){
 if(!c->margin_ok){lab_json_write(w,"null");return;}
 LabFormatKind kind=c->margin_difference?quantity:LAB_FQ_FACTOR;
 double spread=isfinite(c->margin_high)?(c->margin_high-c->margin_low)/2:0,even=c->margin_difference?0:1;   /* a ratio holds above 1, a difference above 0 */
 lab_json_write(w,"{\"kind\":\"%s\",\"value\":",c->margin_difference?"difference":"ratio");number_against(w,kind,c->margin,spread>0?spread:-1,even);
 lab_json_write(w,",\"low\":");number_against(w,kind,c->margin_low,spread>0?spread:-1,even);lab_json_write(w,",\"high\":");number_against(w,kind,c->margin_high,spread>0?spread:-1,even);
 lab_json_write(w,",\"holds_with_reserve\":%s}",c->margin_difference?(c->margin>0?"true":"false"):(c->margin>1?"true":"false"));
}
static void scope_json(LabJsonWriter *w,const LabScope *s){
 lab_json_write(w,"{\"verified\":[");
 for(unsigned i=0;i<s->verified_count;i++){lab_json_write(w,"%s{\"code\":",i?",":"");lab_json_quote(w,lab_scope_name(s->verified[i]));lab_json_write(w,",\"text\":");lab_json_quote(w,lab_scope_item_text(s,true,i));lab_json_write(w,"}");}
 lab_json_write(w,"],\"not_verified\":[");
 for(unsigned i=0;i<s->not_verified_count;i++){lab_json_write(w,"%s{\"code\":",i?",":"");lab_json_quote(w,lab_scope_name(s->not_verified[i]));lab_json_write(w,",\"text\":");lab_json_quote(w,lab_scope_item_text(s,false,i));lab_json_write(w,"}");}
 lab_json_write(w,"]");
 if(s->idealization.present){const LabIdealizationReport *d=&s->idealization;lab_json_write(w,",\"idealization\":{\"kind\":");lab_json_quote(w,lab_idealization_kind_name(d->kind));lab_json_write(w,",\"rule\":");lab_json_quote(w,lab_idealization_rule_name(d->rule));
  lab_json_write(w,",\"in_range\":%s,\"advisory\":%s,\"text\":",d->in_range?"true":"false",d->advisory?"true":"false");lab_json_quote(w,d->text);lab_json_write(w,",\"warning\":");lab_json_quote(w,d->warning);
  if(d->measured)lab_json_write(w,",\"member\":{\"length\":%.17g,\"cross_section\":%.17g,\"ratio\":%.17g,\"slender_above\":%g}",d->length,d->cross,d->ratio,LAB_IDEAL_SLENDER_RATIO);
  lab_json_write(w,"}");}
 lab_json_write(w,"}");
}
static void limit_json(LabJsonWriter *w,const LabProject *p,const LabRequirement *r){
 double limit;LabResult l=lab_requirement_limit(p,r,&limit);LabFormatKind kind=lab_requirement_format_kind(r->quantity);
 lab_json_write(w,"{\"available\":%s,\"basis\":",l.code?"false":"true");
 if(r->limit_source==LAB_REQ_LIMIT_MATERIAL){char basis[96];snprintf(basis,sizeof basis,"yield stress / %.3g",r->safety_factor);lab_json_quote(w,basis);}else lab_json_quote(w,"stated");
 lab_json_write(w,",\"unit\":");lab_json_quote(w,r->unit);
 if(!l.code){lab_json_write(w,",\"limit\":");number(w,kind,limit,-1);}else{lab_json_write(w,",\"reason\":");lab_json_quote(w,l.message);}
 lab_json_write(w,"}");
}
static void check_json(LabJsonWriter *w,const LabProject *p,const LabRequirement *r,const LabRequirementCheck *c){
 LabFormatKind kind=lab_requirement_format_kind(r->quantity);
 lab_json_write(w,"{\"study\":\"%" PRIu64 "\",\"evidence\":\"%" PRIu64 "\",\"verdict\":",c->study,c->evidence);lab_json_quote(w,lab_verdict_name(c->verdict));
 lab_json_write(w,",\"why\":");lab_json_quote(w,lab_why_name(c->why));lab_json_write(w,",\"why_text\":");lab_json_quote(w,c->why_text);lab_json_write(w,",\"title\":");lab_json_quote(w,c->title);
 /* the value and the ends of its band are shown against the limit they are judged against: 1.99982 and 2.000001 never both read "2.000" next to a limit of 2 */
 double limit=c->limit_ok?c->limit:NAN;
 lab_json_write(w,",\"value\":");if(c->has_value)number_against(w,kind,c->value,c->has_band?c->band:-1,limit);else lab_json_write(w,"null");
 lab_json_write(w,",\"band\":");if(c->has_band)band_of(w,kind,c->band,c->value);else lab_json_write(w,"null");
 lab_json_write(w,",\"conservative\":");if(c->has_band)number_against(w,kind,c->conservative,c->band,limit);else lab_json_write(w,"null");
 lab_json_write(w,",\"optimistic\":");if(c->has_band)number_against(w,kind,c->optimistic,c->band,limit);else lab_json_write(w,"null");
 lab_json_write(w,",\"value_vs_limit\":");
 if(c->has_value&&c->limit_ok)lab_json_write(w,"{\"within\":%s,\"is_a_verdict\":false}",c->within?"true":"false");else lab_json_write(w,"null");
 lab_json_write(w,",\"margin\":");margin_json(w,c,kind);
 lab_json_write(w,",\"confidence\":{\"level\":");lab_json_quote(w,lab_confidence_name(c->confidence));lab_json_write(w,",\"text\":");lab_json_quote(w,c->confidence_text);
 lab_json_write(w,"},\"levels\":%u,\"stale\":%s,\"scope\":",c->levels,c->stale?"true":"false");scope_json(w,&c->scope);lab_json_write(w,"}");
 (void)p;
}
static void outcome_json(LabJsonWriter *w,const LabProject *p,const LabRequirement *r,const LabRequirementOutcome *o){
 lab_json_write(w,"{\"id\":\"%" PRIu64 "\",\"name\":",r->id);lab_json_quote(w,r->name);
 lab_json_write(w,",\"quantity\":");lab_json_quote(w,lab_requirement_quantity_name(r->quantity));
 lab_json_write(w,",\"sense\":\"%s\",\"limit\":",r->sense==LAB_REQ_AT_MOST?"at_most":"at_least");limit_json(w,p,r);
 lab_json_write(w,",\"verdict\":");lab_json_quote(w,lab_verdict_name(o->verdict));lab_json_write(w,",\"title\":");lab_json_quote(w,o->title);
 lab_json_write(w,",\"confidence\":{\"level\":");lab_json_quote(w,lab_confidence_name(o->confidence));
 /* the sentence of the case that sets the level (the lowest): the aggregate is only as trusted as its least trusted case */
 for(unsigned k=0;k<o->count;k++)if(o->cases[k].confidence==o->confidence){lab_json_write(w,",\"text\":");lab_json_quote(w,o->cases[k].confidence_text);lab_json_write(w,",\"case\":%u",k);break;}
 lab_json_write(w,"},\"governing_case\":%u,\"margin\":",o->governing);
 if(o->count&&o->cases[o->governing].margin_ok)margin_json(w,o->cases+o->governing,lab_requirement_format_kind(r->quantity));else lab_json_write(w,"null");
 lab_json_write(w,",\"cases\":[");
 for(unsigned i=0;i<o->count;i++){if(i)lab_json_write(w,",");check_json(w,p,r,o->cases+i);}
 lab_json_write(w,"]}");
}

/* ---- the results of the session as a lookup ---- */
/* Phase 24D-B: a session result is the result of a study when its dependency (the inputs that influence it) equals that of the definition judged - not when the whole project is the same text. */
typedef struct {AgentSession *session;LabEditor *live;LabDependencyBook *book;bool strict;} Source;
/* the results of the SESSION first, then the ones of the PROJECT (the store of the live editor): a result that answers the definition judged wins over any that does not, wherever it is kept */
static bool session_pick(Source *src,LabId study,LabId evidence,LabRequirementSource *out,bool strict){
 AgentSession *s=src->session;memset(out,0,sizeof *out);
 if(evidence){
  for(size_t k=s->verification_count;k-->0;){
   LabVerificationResult *v=s->verification_runs[k];if(!v||v->id!=evidence||v->study.target!=study)continue;
   if(lab_dependency_book_verification(src->book,v,evidence)){out->evidence=v;return true;}
   if(!strict&&!out->evidence)out->evidence=v;
  }
  return out->evidence!=NULL;
 }
 for(size_t k=s->structural_count;k-->0;){
  LabStructuralResult *r=s->structural_runs[k];if(!r||r->study!=study)continue;
  if(lab_dependency_book_structural(src->book,r,study)){out->result=r;return true;}
  if(!strict&&!out->result)out->result=r;
 }
 for(size_t k=s->thermal_fem_count;k-->0;){
  LabThermalFemResult *r=s->thermal_fem_runs[k];if(!r||r->study!=study)continue;
  if(lab_dependency_book_thermal_fem(src->book,r,study)){out->thermal=r;return true;}
  if(!strict&&!out->thermal)out->thermal=r;
 }
 return out->result||out->thermal;
}
static bool session_lookup(void *user,LabId study,LabId evidence,LabRequirementSource *out){
 Source *src=user;
 if(session_pick(src,study,evidence,out,true))return true;
 if(src->live){LabResultsLookup l={src->live,src->book,true};if(lab_results_lookup(&l,study,evidence,out))return true;}
 if(src->strict)return false;
 if(session_pick(src,study,evidence,out,false))return true;
 if(src->live){LabResultsLookup l={src->live,src->book,false};if(lab_results_lookup(&l,study,evidence,out))return true;}
 return false;
}

/* ---- tools ---- */
static LabResult evaluate_tool(LabAgentHost *h,AgentSession *s,const LabProject *p,const LabJson *j,unsigned a,LabJsonWriter *w,bool attention_only){
 LabId variant=0,only=0;bool has_variant=lab_json_get(j,a,"variant")!=0;
 if(has_variant&&!id_arg(j,a,"variant",&variant))return res(LAB_INVALID,0,"variant must be an ID string (\"0\" is the baseline)");
 if(lab_json_get(j,a,"id")&&!id_arg(j,a,"id",&only))return res(LAB_INVALID,0,"id must be an ID string");
 double offset_d=0,limit_d=16;unsigned n=lab_json_get(j,a,"offset");if(n&&(!lab_json_number(j,n,&offset_d)||offset_d<0))return res(LAB_INVALID,0,"invalid offset");
 n=lab_json_get(j,a,"limit");if(n&&(!lab_json_number(j,n,&limit_d)||limit_d<1||limit_d>32))return res(LAB_INVALID,0,"limit 1..32");
 LabEditor *materialized=NULL;const LabProject *judged=p;
 if(variant){LabResult m=lab_variant_materialize(p,variant,&materialized);if(m.code)return m;judged=lab_project(materialized);}
 LabDependencyBook *book=lab_dependency_book_create(judged);if(!book){lab_editor_destroy(materialized);return res(LAB_OOM,0,"dependency context");}
 Source src={s,h->live,book,false};size_t total=lab_requirement_count(p);
 LabRequirementOutcome *outcomes=calloc(total?total:1,sizeof *outcomes);if(!outcomes){lab_editor_destroy(materialized);return res(LAB_OOM,0,"allocation failed");}
 /* the requirements live in the definition the session sees; the results are judged against `judged` */
 LabProject view=*judged;view.requirements=p->requirements;view.requirements_count=p->requirements_count;
 LabAttention att;LabResult r=lab_requirements_evaluate_all(&view,session_lookup,&src,outcomes,total,&att);
 if(r.code){free(outcomes);lab_dependency_book_destroy(book);lab_editor_destroy(materialized);return r;}
 lab_json_write(w,"{\"variant\":\"%" PRIu64 "\",\"definition_hash\":\"%" PRIu64 "\",\"counts\":{\"requirements\":%zu,\"meets\":%zu,\"fails\":%zu,\"undetermined\":%zu,\"not_evaluated\":%zu},",variant,lab_definition_hash(judged),total,att.meeting,att.failing,att.undetermined,att.not_evaluated);
 if(attention_only){
  lab_json_write(w,"\"attention\":[");
  for(size_t i=0;i<att.attention;i++){
   const LabRequirement *rq=p->requirements+att.order[i];const LabRequirementOutcome *o=outcomes+att.order[i];
   lab_json_write(w,"%s{\"rank\":%zu,\"id\":\"%" PRIu64 "\",\"name\":",i?",":"",i+1,rq->id);lab_json_quote(w,rq->name);lab_json_write(w,",\"verdict\":");lab_json_quote(w,lab_verdict_name(o->verdict));
   lab_json_write(w,",\"title\":");lab_json_quote(w,o->title);lab_json_write(w,",\"why\":");lab_json_quote(w,o->count?lab_why_name(o->cases[o->governing].why):"NONE");
   lab_json_write(w,",\"why_text\":");lab_json_quote(w,o->count?o->cases[o->governing].why_text:"");
   lab_json_write(w,",\"confidence\":");lab_json_quote(w,lab_confidence_name(o->confidence));lab_json_write(w,",\"margin\":");
   if(o->count&&o->cases[o->governing].margin_ok)margin_json(w,o->cases+o->governing,lab_requirement_format_kind(rq->quantity));else lab_json_write(w,"null");
   lab_json_write(w,"}");
  }
  lab_json_write(w,"],\"not_evaluated\":[");
  bool first=true;
  for(size_t i=0;i<total;i++)if(outcomes[i].verdict==LAB_VERDICT_NOT_EVALUATED){
   lab_json_write(w,"%s{\"id\":\"%" PRIu64 "\",\"name\":",first?"":",",p->requirements[i].id);lab_json_quote(w,p->requirements[i].name);first=false;
   lab_json_write(w,",\"why\":");lab_json_quote(w,outcomes[i].count?lab_why_name(outcomes[i].cases[outcomes[i].governing].why):"NO_RESULT");lab_json_write(w,"}");
  }
  lab_json_write(w,"],\"statement\":\"A requirement that is met is not listed; a requirement that is not evaluated has nothing to judge yet. Neither is a safety statement beyond its scope.\"}");
 }else{
  lab_json_write(w,"\"items\":[");size_t emitted=0,seen=0;
  for(size_t i=0;i<total;i++){
   if(only&&p->requirements[i].id!=only)continue;
   if(seen++<(size_t)offset_d)continue;
   if(emitted>=(size_t)limit_d)continue;
   lab_json_write(w,"%s",emitted?",":"");outcome_json(w,judged,p->requirements+i,outcomes+i);emitted++;
  }
  size_t matching=only?(lab_requirement(p,only)?1:0):total;
  lab_json_write(w,"],\"total\":%zu,\"next_offset\":%zu}",matching,(size_t)offset_d+emitted<matching?(size_t)offset_d+emitted:0);
  if(only&&!matching){free(outcomes);lab_dependency_book_destroy(book);lab_editor_destroy(materialized);return res(LAB_NOT_FOUND,only,"requirement not found");}
 }
 free(outcomes);lab_dependency_book_destroy(book);lab_editor_destroy(materialized);return res(LAB_OK,0,"ok");
}

/* variant.compare: baseline and variants side by side. READ ONLY: a cell is a result the session already has for exactly that definition, or it says it has none. */
static void change_json(LabJsonWriter *w,const LabVariantChange *c,const LabProject *p){
 const LabEntity *part=c->part?lab_entity(p,c->part):NULL;
 lab_json_write(w,"{\"parameter\":\"%" PRIu64 "\",\"name\":",c->parameter);lab_json_quote(w,c->name);lab_json_write(w,",\"part\":");lab_json_quote(w,part?part->name:"(project)");
 lab_json_write(w,",\"baseline\":");lab_json_quote(w,c->baseline);lab_json_write(w,",\"variant\":");lab_json_quote(w,c->variant);
 LabFormatKind kind=c->kind==LAB_ANGLE?LAB_FQ_ANGLE:LAB_FQ_LENGTH;
 lab_json_write(w,",\"evaluated\":%s",c->evaluated?"true":"false");
 if(c->kind!=LAB_SCALAR){lab_json_write(w,",\"baseline_value\":");number(w,kind,c->baseline_si,-1);if(c->evaluated){lab_json_write(w,",\"variant_value\":");number(w,kind,c->variant_si,-1);}}
 lab_json_write(w,"}");
}
static LabResult compare_tool(LabAgentHost *h,AgentSession *s,const LabProject *p,const LabJson *j,unsigned a,LabJsonWriter *w){
 LabId subjects[LAB_VARIANT_LIMIT+1];size_t count=0;subjects[count++]=0;unsigned list=lab_json_get(j,a,"variants");
 if(list){
  if(j->nodes[list].type!=LJ_ARRAY)return res(LAB_INVALID,0,"variants must be an array of ID strings");
  for(unsigned v=j->nodes[list].child;v;v=j->nodes[v].next){LabId id;if(count>=8||!lab_json_id(j,v,&id)||!lab_variant(p,id))return res(LAB_INVALID,0,"at most 8 existing variant IDs");subjects[count++]=id;}
 }else for(size_t i=0;i<lab_variant_count(p)&&count<8;i++)subjects[count++]=lab_variant_at(p,i)->id;
 LabEditor *editors[9]={0};LabResult states[9];uint64_t hashes[9];LabDependencyBook *books[9]={0};
 for(size_t i=0;i<count;i++){states[i]=lab_variant_materialize(p,subjects[i],&editors[i]);hashes[i]=editors[i]?lab_definition_hash(lab_project(editors[i])):0;books[i]=editors[i]?lab_dependency_book_create(lab_project(editors[i])):NULL;}
 lab_json_write(w,"{\"baseline\":{\"definition_hash\":\"%" PRIu64 "\"},\"subjects\":[",hashes[0]);
 LabCadCache *cache=lab_cad_cache_create();LabDefinitionMass base_mass={0};bool base_mass_ok=cache&&editors[0]&&!lab_definition_mass(lab_project(editors[0]),cache,0,&base_mass).code;
 for(size_t i=0;i<count;i++){
  const LabVariant *v=subjects[i]?lab_variant(p,subjects[i]):NULL;
  lab_json_write(w,"%s{\"id\":\"%" PRIu64 "\",\"name\":",i?",":"",subjects[i]);lab_json_quote(w,v?v->name:"Baseline");
  lab_json_write(w,",\"state\":\"%s\"",states[i].code?"invalid":"ok");
  if(states[i].code){lab_json_write(w,",\"message\":");lab_json_quote(w,states[i].message);}
  else{
   lab_json_write(w,",\"definition_hash\":\"%" PRIu64 "\"",hashes[i]);
   LabDefinitionMass mass;
   if(cache&&!lab_definition_mass(lab_project(editors[i]),cache,0,&mass).code){
    lab_json_write(w,",\"mass\":");number(w,LAB_FQ_MASS,mass.mass,mass.tolerance>0?mass.tolerance:-1);
    lab_json_write(w,",\"mass_scope\":\"every Part of the project; the mass of one Part is the value of a mass requirement\"");
    if(i&&base_mass_ok){lab_json_write(w,",\"mass_change\":{\"delta\":");number(w,LAB_FQ_MASS,mass.mass-base_mass.mass,-1);lab_json_write(w,",\"relative\":%.17g}",base_mass.mass>0?(mass.mass-base_mass.mass)/base_mass.mass:0.0);}
   }
   if(v){LabVariantChange changes[LAB_VARIANT_OVERRIDES];size_t n=lab_variant_changes(p,v,changes,LAB_VARIANT_OVERRIDES);lab_json_write(w,",\"changes\":[");for(size_t k=0;k<n;k++){if(k)lab_json_write(w,",");change_json(w,changes+k,p);}lab_json_write(w,"]");}
  }
  lab_json_write(w,"}");
 }
 lab_json_write(w,"],\"requirements\":[");
 size_t total=lab_requirement_count(p);LabId only=0;bool filter=lab_json_get(j,a,"id")!=0;if(filter&&!id_arg(j,a,"id",&only)){
  for(size_t i=0;i<count;i++){lab_dependency_book_destroy(books[i]);lab_editor_destroy(editors[i]);};
  lab_cad_cache_destroy(cache);
  return res(LAB_INVALID,0,"id must be an ID string");
 }
 bool first=true;
 for(size_t q=0;q<total;q++){
  const LabRequirement *rq=p->requirements+q;if(filter&&rq->id!=only)continue;
  lab_json_write(w,"%s{\"id\":\"%" PRIu64 "\",\"name\":",first?"":",",rq->id);first=false;lab_json_quote(w,rq->name);
  lab_json_write(w,",\"quantity\":");lab_json_quote(w,lab_requirement_quantity_name(rq->quantity));lab_json_write(w,",\"sense\":\"%s\",\"limit\":",rq->sense==LAB_REQ_AT_MOST?"at_most":"at_least");limit_json(w,p,rq);
  lab_json_write(w,",\"rows\":[");
  for(size_t i=0;i<count;i++){
   lab_json_write(w,"%s{\"subject\":\"%" PRIu64 "\"",i?",":"",subjects[i]);
   if(states[i].code){lab_json_write(w,",\"state\":\"invalid\"}");continue;}
   Source src={s,h->live,books[i],true};if(!books[i]){lab_json_write(w,",\"state\":\"invalid\"}");continue;}LabProject view=*lab_project(editors[i]);view.requirements=p->requirements;view.requirements_count=p->requirements_count;
   LabRequirementOutcome o;LabResult r=lab_requirement_evaluate(&view,rq,session_lookup,&src,&o);
   if(r.code){lab_json_write(w,",\"state\":\"invalid\"}");continue;}
   const LabRequirementCheck *g=o.count?o.cases+o.governing:NULL;
   const char *state=o.verdict!=LAB_VERDICT_NOT_EVALUATED?"ok":g&&g->why==LAB_WHY_NO_RESULT?"missing":"unavailable";
   lab_json_write(w,",\"state\":\"%s\",\"verdict\":",state);lab_json_quote(w,lab_verdict_name(o.verdict));lab_json_write(w,",\"title\":");lab_json_quote(w,o.title);
   lab_json_write(w,",\"confidence\":");lab_json_quote(w,lab_confidence_name(o.confidence));
   if(g&&g->has_value){lab_json_write(w,",\"value\":");number(w,lab_requirement_format_kind(rq->quantity),g->value,g->has_band?g->band:-1);}
   if(g&&g->margin_ok){lab_json_write(w,",\"margin\":");margin_json(w,g,lab_requirement_format_kind(rq->quantity));}
   if(g){lab_json_write(w,",\"why\":");lab_json_quote(w,lab_why_name(g->why));}
   lab_json_write(w,"}");
  }
  lab_json_write(w,"]}");
 }
 lab_json_write(w,"],\"statement\":\"Read only: a cell is a result this session already holds for exactly that definition, or it says missing. Nothing was solved. A variant shares loads, supports, mesh and study settings with the baseline; only CAD parameters differ.\"}");
 for(size_t i=0;i<count;i++){lab_dependency_book_destroy(books[i]);lab_editor_destroy(editors[i]);};
 lab_cad_cache_destroy(cache);
 return res(LAB_OK,0,"ok");
}

/* draft.save_as_variant. A proposal of the agent is a draft whose parameters differ from the baseline; saving it as a variant is an EDIT of that draft (AGENT_EVENT_EDIT, no new state, no new row in
   the table of AGENT_SESSIONS.md): in ONE transaction the parameter values go back to the baseline and a variant holding the differences is written, so that the candidate the session reviews becomes
   "add this variant" - committing it adds the variant to the live project and leaves the baseline alone, discarding it changes nothing. Refused (CONFLICT, the draft untouched) when the draft changes
   anything but the expression of a parameter: a variant holds nothing else, and what it cannot hold is never dropped in silence. */
static LabResult save_as_variant(bool ask,AgentSession *s,const LabJson *j,unsigned a,LabJsonWriter *w){
 const char *name=lab_json_string(j,lab_json_get(j,a,"name")),*note=lab_json_string(j,lab_json_get(j,a,"note"));
 if(!name||!lab_name_valid(name)||(note&&strlen(note)>=sizeof((LabVariant*)0)->note))return res(LAB_INVALID,0,"a valid name (1-95 bytes) and an optional note (under 160 bytes) are required");
 if(!s->draft||!s->base)return res(LAB_CONFLICT,0,"persistent agent edits require draft.create");
 if(lab_in_transaction(s->draft))return res(LAB_CONFLICT,0,"finish the open transaction first: the variant is written in a transaction of its own");
 const LabProject *base=lab_project(s->base),*draft=lab_project(s->draft);
 LabVariant v={.version=LAB_VARIANT_VERSION};snprintf(v.name,sizeof v.name,"%s",name);if(note)snprintf(v.note,sizeof v.note,"%s",note);
 for(size_t i=0;i<lab_parameter_count(base);i++)if(!lab_parameter(draft,lab_parameter_at(base,i)->id))return res(LAB_CONFLICT,lab_parameter_at(base,i)->id,"the draft deletes a parameter: a variant holds only parameter expressions");
 for(size_t i=0;i<lab_parameter_count(draft);i++){
  const LabParameter *d=lab_parameter_at(draft,i),*b=lab_parameter(base,d->id);
  if(!b)return res(LAB_CONFLICT,d->id,"the draft creates a parameter: a variant holds only parameter expressions");
  if(strcmp(b->name,d->name)||b->kind!=d->kind||b->part!=d->part)return res(LAB_CONFLICT,d->id,"the draft renames a parameter or changes its kind or Part");
  if(!strcmp(b->expression,d->expression))continue;
  if(v.count>=LAB_VARIANT_OVERRIDES)return res(LAB_CONFLICT,d->id,"more than 16 parameters differ");
  v.parameter[v.count]=d->id;snprintf(v.expression[v.count],LAB_EXPR_CAP,"%s",d->expression);v.count++;
 }
 if(!v.count)return res(LAB_CONFLICT,0,"the draft changes no parameter: there is nothing to save as a variant");
 /* anything else in the draft: with the baseline expressions put back, the model must be the baseline's */
 {LabEditor *probe=lab_editor_fork(s->draft);if(!probe)return res(LAB_OOM,0,"draft copy");bool same=true;
  for(unsigned k=0;k<v.count&&same;k++){const LabParameter *b=lab_parameter(base,v.parameter[k]);LabCommand c={.kind=LAB_SET_PARAMETER,.id=b->id,.parameter=*b};same=!lab_apply(probe,&c).code;}
  same=same&&lab_definition_hash(lab_project(probe))==lab_definition_hash(base);lab_editor_destroy(probe);
  if(!same)return res(LAB_CONFLICT,0,"the draft also changes something other than parameter expressions (an entity, a study, a record); a variant holds only parameter overrides");}
 LabResult begun=lab_begin(s->draft);if(begun.code)return begun;
 for(unsigned k=0;k<v.count;k++){
  const LabParameter *b=lab_parameter(base,v.parameter[k]);LabCommand c={.kind=LAB_SET_PARAMETER,.id=b->id,.parameter=*b};
  LabResult r=lab_apply(s->draft,&c);if(r.code){if(lab_in_transaction(s->draft))(void)lab_rollback(s->draft);return r;}   /* lab_apply rolls an open transaction back on failure itself */
 }
 LabCommand c={.kind=LAB_SET_VARIANT,.variant=v};LabResult made=lab_apply(s->draft,&c);
 if(made.code){if(lab_in_transaction(s->draft))(void)lab_rollback(s->draft);return made;}
 LabResult committed=lab_commit(s->draft);if(committed.code){(void)lab_rollback(s->draft);return committed;}
 lab_json_write(w,"{\"variant\":\"%" PRIu64 "\",\"overrides\":%u,\"parameters\":[",made.id,v.count);
 for(unsigned k=0;k<v.count;k++){lab_json_write(w,"%s{\"parameter\":\"%" PRIu64 "\",\"name\":",k?",":"",v.parameter[k]);lab_json_quote(w,lab_parameter(base,v.parameter[k])->name);lab_json_write(w,",\"baseline\":");lab_json_quote(w,lab_parameter(base,v.parameter[k])->expression);lab_json_write(w,",\"variant\":");lab_json_quote(w,v.expression[k]);lab_json_write(w,"}");}
 lab_json_write(w,"],\"candidate\":");
 lab_json_quote(w,ask?"The variant is in the draft only. In Ask, inspect draft.diff and leave the variant for local approval. The baseline is unchanged.":
                      "add this variant: the draft's parameters are back to the baseline; draft.commit publishes the variant, draft.discard changes nothing");
 lab_json_write(w,"}");
 return res(LAB_OK,made.id,"draft saved as a variant");
}
LabResult lab_agent_requirement(LabAgentHost *h,AgentSession *s,const LabProject *p,const char *name,const LabJson *j,unsigned a,LabJsonWriter *w){
 (void)h;LabEditor *e=s&&s->draft?s->draft:h->live;
 if(!strcmp(name,"requirement.evaluate"))return evaluate_tool(h,s,p,j,a,w,false);
 if(!strcmp(name,"requirement.attention"))return evaluate_tool(h,s,p,j,a,w,true);
 if(!strcmp(name,"variant.compare"))return compare_tool(h,s,p,j,a,w);
 if(!strcmp(name,"draft.save_as_variant"))return save_as_variant(agent_window_ask(h),s,j,a,w);
 if(!strcmp(name,"requirement.parse_limit")){
  double quantity;unsigned qn=lab_json_get(j,a,"quantity");const char *text=lab_json_string(j,lab_json_get(j,a,"text"));
  if(!qn||!lab_json_number(j,qn,&quantity)||quantity<0||quantity>=LAB_REQ_QUANTITIES||!text)return res(LAB_INVALID,0,"quantity (0..6) and text required");
  double si;char unit[16];LabResult r=lab_requirement_parse_limit((unsigned)quantity,text,&si,unit);if(r.code)return r;
  lab_json_write(w,"{\"limit\":%.17g,\"unit\":",si);lab_json_quote(w,unit);lab_json_write(w,",\"display\":");
  LabFormatted f;lab_format_value(lab_requirement_format_kind((unsigned)quantity),si,-1,&f);lab_json_quote(w,f.text);lab_json_write(w,"}");return res(LAB_OK,0,"ok");
 }
 LabId id;if(!id_arg(j,a,"id",&id))return res(LAB_INVALID,0,"ID required");
 if(!strcmp(name,"requirement.delete")){LabCommand c={.kind=LAB_DELETE_REQUIREMENT,.id=id};return lab_apply(e,&c);}
 if(!strcmp(name,"variant.delete")){LabCommand c={.kind=LAB_DELETE_VARIANT,.id=id};return lab_apply(e,&c);}
 if(!strcmp(name,"variant.promote")){
  bool keep=true;unsigned n=lab_json_get(j,a,"keep_previous");if(n){if(j->nodes[n].type!=LJ_BOOL)return res(LAB_INVALID,0,"keep_previous must be boolean");keep=!strcmp(j->nodes[n].text,"true");}
  /* the variants whose non-overridden parameters change meaning with the new baseline: those that do not override every parameter the promoted variant sets */
  const LabVariant *promoted=lab_variant(p,id);if(!promoted)return res(LAB_NOT_FOUND,id,"variant not found");
  LabId affected[LAB_VARIANT_LIMIT];size_t na=0;
  for(size_t i=0;i<lab_variant_count(p);i++){const LabVariant *o=lab_variant_at(p,i);if(o->id==id)continue;
   for(unsigned k=0;k<promoted->count;k++){bool covered=false;for(unsigned m=0;m<o->count;m++)covered|=o->parameter[m]==promoted->parameter[k];if(!covered){affected[na++]=o->id;break;}}}
  LabCommand c={.kind=LAB_PROMOTE_VARIANT,.id=id,.other=keep?1:0};LabResult r=lab_apply(e,&c);if(r.code)return r;
  lab_json_write(w,"{\"promoted\":\"%" PRIu64 "\",\"former_baseline_kept\":%s,\"variants_that_follow_the_new_baseline\":[",id,keep?"true":"false");
  for(size_t i=0;i<na;i++)lab_json_write(w,"%s\"%" PRIu64 "\"",i?",":"",affected[i]);
  lab_json_write(w,"],\"note\":\"Variants are relative to the baseline: the ones listed leave some parameter of the promoted variant to the baseline, so they now see the promoted value; their results are stale until they are solved again.\"}");
  return r;
 }
 return res(LAB_NOT_FOUND,0,"unknown requirement tool");
}
