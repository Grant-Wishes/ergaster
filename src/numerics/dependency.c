#include "lab/dependency.h"
#include "lab/structural.h"
#include "lab/verification.h"
#include "lab/thermal_fem.h"
#include "internal.h"
#include "text.h"
#include <inttypes.h>
#include <locale.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* Phase 24D-B. The dependency of a result: see include/lab/dependency.h for the contract. The closure of a structural study is cut out of the project as a VIEW (a project value that owns copies
   of the records in the closure and nothing else), the labels of the copies are blanked, and the view is written by the persistence writers: the text is canonical (%.17g, the C locale) and
   complete by construction, because a field of a record that its writer forgot would already be lost by a save. */
bool lab_dependency_equal(LabDependency a,LabDependency b){return a.known&&b.known&&a.hash==b.hash;}

typedef struct {LabId *v;size_t n,capacity;} Ids;
static bool ids_add(Ids *s,LabId id){
 for(size_t i=0;i<s->n;i++)if(s->v[i]==id)return true;
 if(s->n==s->capacity){size_t c=s->capacity?s->capacity*2:16;LabId *g=realloc(s->v,c*sizeof *g);if(!g)return false;s->v=g;s->capacity=c;}
 s->v[s->n++]=id;return true;
}
static bool ids_has(const Ids *s,LabId id){for(size_t i=0;i<s->n;i++)if(s->v[i]==id)return true;return false;}
static void ids_free(Ids *s){free(s->v);*s=(Ids){0};}

static uint64_t fnv(uint64_t h,const void *data,size_t n){const unsigned char *b=data;for(size_t i=0;i<n;i++){h^=b[i];h*=UINT64_C(1099511628211);}return h;}
#define FNV_BASIS UINT64_C(14695981039346656037)

typedef struct {unsigned kind;LabId id;LabDependency dependency;} Cached;
struct LabDependencyContext {const LabProject *project;LabCadCache *cad;bool cad_ready;Cached *cache;size_t cache_count,cache_capacity;LabDependency whole;bool whole_done;};

LabDependencyContext *lab_dependency_context_create(const LabProject *project){
 if(!project)return NULL;
 LabDependencyContext *c=calloc(1,sizeof *c);if(!c)return NULL;
 c->project=project;return c;
}
void lab_dependency_context_destroy(LabDependencyContext *c){if(!c)return;lab_cad_cache_destroy(c->cad);free(c->cache);free(c);}
static bool context_cad(LabDependencyContext *c){
 if(c->cad_ready)return true;
 if(!c->cad){c->cad=lab_cad_cache_create();if(!c->cad)return false;}
 LabResult r=lab_cad_update(c->cad,c->project);
 if(r.code==LAB_OOM)return false;
 c->cad_ready=true;return true;   /* a feature that does not evaluate is part of the signature (its status), not a failure of the dependency */
}
static const LabDependency *cached(const LabDependencyContext *c,unsigned kind,LabId id){for(size_t i=0;i<c->cache_count;i++)if(c->cache[i].kind==kind&&c->cache[i].id==id)return &c->cache[i].dependency;return NULL;}
static LabDependency remember(LabDependencyContext *c,unsigned kind,LabId id,LabDependency d){
 if(c->cache_count==c->cache_capacity){size_t n=c->cache_capacity?c->cache_capacity*2:16;Cached *g=realloc(c->cache,n*sizeof *g);if(!g)return d;c->cache=g;c->cache_capacity=n;}
 c->cache[c->cache_count++]=(Cached){kind,id,d};return d;
}

/* ---- the text of a view ---- */
static FILE *text_open(char **text,size_t *length,locale_t *old,locale_t *loc){
 FILE *f=open_memstream(text,length);if(!f)return NULL;
 *loc=newlocale(LC_NUMERIC_MASK,"C",(locale_t)0);if(!*loc){fclose(f);free(*text);*text=NULL;return NULL;}
 *old=uselocale(*loc);return f;
}
static bool text_close(FILE *f,locale_t old,locale_t loc){uselocale(old);freelocale(loc);return fclose(f)==0;}

/* The closure of `study` (with the edit of one ladder level when `level` is given) written to `f`. False when the study is missing or an allocation failed. */
typedef struct {bool apply;const LabVerificationDefinition *ladder;double resolution;} Level;
static bool copy_records(void **dst,size_t *count,const void *src,size_t n,size_t size,const bool *keep){
 size_t used=0;for(size_t i=0;i<n;i++)if(keep[i])used++;
 *dst=NULL;*count=0;if(!used)return true;
 unsigned char *out=malloc((used+1)*size);if(!out)return false;
 size_t k=0;for(size_t i=0;i<n;i++)if(keep[i]){memcpy(out+k*size,(const unsigned char *)src+i*size,size);k++;}
 *dst=out;*count=used;return true;
}
static bool structural_closure(LabDependencyContext *c,LabId study,const Level *level,FILE *f){
 const LabProject *p=c->project;
 if(!lab_structural_study(p,study))return false;
 if(!context_cad(c))return false;
 bool ok=false;Ids studies={0},regions={0},sources={0},parts={0},smaterials={0},materials={0},sections={0},nodes={0};bool *keep=NULL;LabProject view={0};
 /* studies: S and, through a submodel, the global study it is cut from (recursively) */
 if(!ids_add(&studies,study))goto done;
 for(size_t k=0;k<studies.n;k++)for(size_t i=0;i<p->structural_submodels_count;i++){const LabStructuralSubmodel *m=p->structural_submodels+i;if(m->study==studies.v[k]&&m->global_study&&!ids_add(&studies,m->global_study))goto done;}
 for(size_t i=0;i<p->structural_regions_count;i++){const LabStructuralRegion *r=p->structural_regions+i;if(!ids_has(&studies,r->study))continue;
  if(!ids_add(&regions,r->id)||!ids_add(&parts,r->part)||!ids_add(&smaterials,r->material))goto done;
  if(r->thermal_node&&!ids_add(&nodes,r->thermal_node))goto done;
  const LabStructuralMaterial *m=lab_structural_material(p,r->material);if(m&&m->material&&!ids_add(&materials,m->material))goto done;}
 for(size_t i=0;i<p->structural_bcs_count;i++)if(ids_has(&studies,p->structural_bcs[i].study)&&!ids_add(&sources,p->structural_bcs[i].id))goto done;
 for(size_t i=0;i<p->structural_loads_count;i++)if(ids_has(&studies,p->structural_loads[i].study)&&!ids_add(&sources,p->structural_loads[i].id))goto done;
 for(size_t i=0;i<p->structural_idealizations_count;i++)if(ids_has(&regions,p->structural_idealizations[i].region)&&!ids_add(&sections,p->structural_idealizations[i].section))goto done;
 size_t most=0;
#define MOST(table) if(p->table##_count>most)most=p->table##_count;
 MOST(structural_studies) MOST(structural_regions) MOST(structural_bcs) MOST(structural_loads) MOST(structural_boundaries) MOST(structural_sections) MOST(structural_idealizations) MOST(structural_materials)
 MOST(materials) MOST(structural_plastics) MOST(structural_properties) MOST(structural_nonlinears) MOST(structural_dynamics) MOST(structural_paths) MOST(structural_contacts) MOST(structural_submodels) MOST(thermal_nodes)
#undef MOST
 keep=calloc(most+1,sizeof *keep);if(!keep)goto done;
#define VIEW(table,type,condition) do{memset(keep,0,(most+1)*sizeof *keep);for(size_t i=0;i<p->table##_count;i++){const type *it=p->table+i;keep[i]=(condition);}\
  if(!copy_records((void **)&view.table,&view.table##_count,p->table,p->table##_count,sizeof(type),keep))goto done;}while(0)
 VIEW(structural_studies,LabStructuralStudy,ids_has(&studies,it->id));
 VIEW(structural_regions,LabStructuralRegion,ids_has(&studies,it->study));
 VIEW(structural_bcs,LabStructuralBC,ids_has(&studies,it->study));
 VIEW(structural_loads,LabStructuralLoad,ids_has(&studies,it->study));
 VIEW(structural_boundaries,LabStructuralBoundary,ids_has(&sources,it->source));
 VIEW(structural_sections,LabStructuralSection,ids_has(&sections,it->id));
 VIEW(structural_idealizations,LabStructuralIdealization,ids_has(&regions,it->region));
 VIEW(structural_materials,LabStructuralMaterial,ids_has(&smaterials,it->id));
 VIEW(materials,LabMaterial,ids_has(&materials,it->id));
 VIEW(structural_plastics,LabStructuralPlastic,ids_has(&smaterials,it->material)||ids_has(&materials,it->material));
 VIEW(structural_properties,LabStructuralProperty,ids_has(&smaterials,it->material)||ids_has(&materials,it->material));
 VIEW(structural_nonlinears,LabStructuralNonlinear,ids_has(&studies,it->study));
 VIEW(structural_dynamics,LabStructuralDynamic,ids_has(&studies,it->study));
 VIEW(structural_paths,LabStructuralPath,ids_has(&studies,it->study));
 VIEW(structural_contacts,LabStructuralContact,ids_has(&studies,it->study));
 VIEW(structural_submodels,LabStructuralSubmodel,ids_has(&studies,it->study));
 VIEW(thermal_nodes,LabThermalNode,ids_has(&nodes,it->id));
#undef VIEW
 /* labels: what a person reads, never what a solve reads */
 for(size_t i=0;i<view.structural_studies_count;i++){memset(view.structural_studies[i].name,0,sizeof view.structural_studies[i].name);view.structural_studies[i].idealization_rule=0;}   /* why an idealization was chosen does not change what is solved */
 for(size_t i=0;i<view.structural_sections_count;i++)memset(view.structural_sections[i].name,0,sizeof view.structural_sections[i].name);
 for(size_t i=0;i<view.structural_materials_count;i++)memset(view.structural_materials[i].provenance,0,sizeof view.structural_materials[i].provenance);
 for(size_t i=0;i<view.structural_boundaries_count;i++)memset(view.structural_boundaries[i].provenance,0,sizeof view.structural_boundaries[i].provenance);
 for(size_t i=0;i<view.structural_submodels_count;i++)memset(view.structural_submodels[i].name,0,sizeof view.structural_submodels[i].name);
 for(size_t i=0;i<view.materials_count;i++){memset(view.materials[i].name,0,sizeof view.materials[i].name);memset(view.materials[i].color,0,sizeof view.materials[i].color);}
 for(size_t i=0;i<view.thermal_nodes_count;i++)memset(view.thermal_nodes[i].name,0,sizeof view.thermal_nodes[i].name);
 /* one ladder level: the same edit the run makes of the study it solves */
 if(level&&level->apply){
  for(size_t i=0;i<view.structural_studies_count;i++)if(view.structural_studies[i].id==study){
   LabStructuralStudy s=view.structural_studies[i];LabStructuralNonlinear n=lab_structural_nonlinear_defaults(study);size_t at=SIZE_MAX;
   for(size_t j=0;j<view.structural_nonlinears_count;j++)if(view.structural_nonlinears[j].study==study){n=view.structural_nonlinears[j];at=j;}
   if(lab_verification_level_apply(&s,&n,level->ladder,level->resolution,0)){
    if(at!=SIZE_MAX)view.structural_nonlinears[at]=n;
    else{LabStructuralNonlinear *g=realloc(view.structural_nonlinears,(view.structural_nonlinears_count+1)*sizeof *g);if(!g)goto done;view.structural_nonlinears=g;view.structural_nonlinears[view.structural_nonlinears_count++]=n;}
   }else view.structural_studies[i]=s;
  }
 }
 fprintf(f,"DEPENDENCY %u\n",LAB_DEPENDENCY_SCHEME);
 lab_structural_write(f,&view);lab_mechanics_write(f,&view);lab_thermal_write(f,&view);
 /* the value of every CAD parameter the idealizations refer to: the reference stays the same text while the number behind it changes */
 for(size_t i=0;i<view.structural_sections_count;i++){const LabStructuralSection *v=view.structural_sections+i;const LabId refs[4]={v->width_parameter,v->height_parameter,v->web_parameter,v->flange_parameter};
  for(unsigned k=0;k<4;k++)if(refs[k]){LabQuantity q;LabResult r=lab_parameter_value(p,refs[k],&q);if(r.code)fprintf(f,"PARAMETER %" PRIu64 " unavailable\n",refs[k]);else fprintf(f,"PARAMETER %" PRIu64 " %.17g\n",refs[k],q.value);}}
 for(size_t i=0;i<view.structural_idealizations_count;i++){LabId ref=view.structural_idealizations[i].length_parameter;
  if(ref){LabQuantity q;LabResult r=lab_parameter_value(p,ref,&q);if(r.code)fprintf(f,"PARAMETER %" PRIu64 " unavailable\n",ref);else fprintf(f,"PARAMETER %" PRIu64 " %.17g\n",ref,q.value);}}
 /* the evaluated geometry of each Part, in the order of the IDs */
 for(size_t i=0;i<parts.n;i++)for(size_t j=i+1;j<parts.n;j++)if(parts.v[j]<parts.v[i]){LabId t=parts.v[i];parts.v[i]=parts.v[j];parts.v[j]=t;}
 for(size_t i=0;i<parts.n;i++)fprintf(f,"GEOMETRY %" PRIu64 " %016" PRIx64 "\n",parts.v[i],lab_cad_part_signature(p,c->cad,parts.v[i]));
 ok=true;
done:
 lab_project_free(&view);free(keep);ids_free(&studies);ids_free(&regions);ids_free(&sources);ids_free(&parts);ids_free(&smaterials);ids_free(&materials);ids_free(&sections);ids_free(&nodes);
 return ok;
}

static LabDependency unknown(void){return (LabDependency){0,false,false};}
/* the hash of the closure text of one study with one level edit */
static bool closure_hash(LabDependencyContext *c,LabId study,const Level *level,uint64_t *out,char **keep_text,size_t *keep_length){
 char *text=NULL;size_t length=0;locale_t old,loc;FILE *f=text_open(&text,&length,&old,&loc);if(!f)return false;
 bool ok=structural_closure(c,study,level,f);
 if(!text_close(f,old,loc))ok=false;
 if(ok)*out=fnv(FNV_BASIS,text,length);
 if(keep_text){*keep_text=text;*keep_length=length;}else free(text);
 return ok;
}
LabDependency lab_dependency_structural(LabDependencyContext *c,LabId study){
 if(!c)return unknown();
 const LabDependency *hit=cached(c,1,study);if(hit)return *hit;
 uint64_t h;if(!closure_hash(c,study,NULL,&h,NULL,NULL))return unknown();
 return remember(c,1,study,(LabDependency){h,true,true});
}
static LabDependency whole_model(LabDependencyContext *c){
 if(c->whole_done)return c->whole;
 uint64_t h=lab_definition_hash(c->project);   /* 0 is the hash of a failure */
 c->whole=h?(LabDependency){fnv(fnv(FNV_BASIS,"WHOLE",5),&h,sizeof h),true,false}:unknown();c->whole_done=true;return c->whole;
}
LabDependency lab_dependency_thermal_fem(LabDependencyContext *c,LabId study){
 if(!c||!lab_thermal_fem_study(c->project,study))return unknown();
 LabDependency w=whole_model(c);if(!w.known)return w;
 uint64_t h=fnv(w.hash,&study,sizeof study);return (LabDependency){h,true,false};
}
LabDependency lab_dependency_verification(LabDependencyContext *c,LabId verification){
 if(!c)return unknown();
 const LabDependency *hit=cached(c,2,verification);if(hit)return *hit;
 const LabVerificationDefinition *v=lab_verification_study(c->project,verification);if(!v)return unknown();
 /* the record of the ladder, name blanked */
 LabProject view={0};LabVerificationDefinition record=*v;memset(record.name,0,sizeof record.name);view.verification_studys=&record;view.verification_studys_count=1;
 char *text=NULL;size_t length=0;locale_t old,loc;FILE *f=text_open(&text,&length,&old,&loc);if(!f)return unknown();
 fprintf(f,"DEPENDENCY %u\n",LAB_DEPENDENCY_SCHEME);lab_verification_write(f,&view);
 if(!text_close(f,old,loc)){free(text);return unknown();}
 uint64_t h=fnv(FNV_BASIS,text,length);free(text);
 LabDependency out;
 if(v->domain==0){
  if(!lab_structural_study(c->project,v->target))return unknown();
  if(v->levels<1||v->levels>LAB_VERIFICATION_LEVELS||!(v->ratio>1)||!(v->initial>0))return unknown();
  for(unsigned k=0;k<v->levels;k++){
   Level level={true,v,v->initial/pow(v->ratio,k)};uint64_t part;
   if(!closure_hash(c,v->target,&level,&part,NULL,NULL))return unknown();
   h=fnv(h,&part,sizeof part);
  }
  out=(LabDependency){h,true,true};
 }else{
  LabDependency w=whole_model(c);if(!w.known)return unknown();
  h=fnv(h,&w.hash,sizeof w.hash);out=(LabDependency){h,true,false};
 }
 return remember(c,2,verification,out);
}
LabDependency lab_study_dependency(const LabProject *project,LabId study){
 LabDependencyContext *c=lab_dependency_context_create(project);if(!c)return unknown();
 LabDependency d=lab_dependency_structural(c,study);lab_dependency_context_destroy(c);return d;
}
LabDependency lab_verification_dependency(const LabProject *project,LabId verification){
 LabDependencyContext *c=lab_dependency_context_create(project);if(!c)return unknown();
 LabDependency d=lab_dependency_verification(c,verification);lab_dependency_context_destroy(c);return d;
}
size_t lab_dependency_text(const LabProject *project,LabId study,char *out,size_t capacity){
 LabDependencyContext *c=lab_dependency_context_create(project);if(!c)return 0;
 char *text=NULL;size_t length=0;uint64_t h;size_t n=0;
 if(closure_hash(c,study,NULL,&h,&text,&length)&&out&&capacity){n=length<capacity-1?length:capacity-1;memcpy(out,text,n);out[n]=0;}
 free(text);lab_dependency_context_destroy(c);return n;
}

/* ---- the book ---- */
struct LabDependencyBook {const LabProject *project;LabDependencyContext *now;struct {const LabEditor *definition;LabDependencyContext *context;} *held;size_t held_count,held_capacity;uint64_t whole;bool whole_done;};
LabDependencyBook *lab_dependency_book_create(const LabProject *judged){
 if(!judged)return NULL;
 LabDependencyBook *b=calloc(1,sizeof *b);if(!b)return NULL;
 b->project=judged;b->now=lab_dependency_context_create(judged);if(!b->now){free(b);return NULL;}return b;
}
void lab_dependency_book_destroy(LabDependencyBook *b){
 if(!b)return;
 for(size_t i=0;i<b->held_count;i++)lab_dependency_context_destroy(b->held[i].context);
 free(b->held);lab_dependency_context_destroy(b->now);free(b);
}
const LabCadCache *lab_dependency_cad(LabDependencyContext *c){return c&&context_cad(c)?c->cad:NULL;}
LabDependencyContext *lab_dependency_book_judged(LabDependencyBook *b){return b?b->now:NULL;}
static LabDependencyContext *book_held(LabDependencyBook *b,const LabEditor *definition){
 for(size_t i=0;i<b->held_count;i++)if(b->held[i].definition==definition)return b->held[i].context;
 if(b->held_count==b->held_capacity){size_t n=b->held_capacity?b->held_capacity*2:8;void *g=realloc(b->held,n*sizeof *b->held);if(!g)return NULL;b->held=g;b->held_capacity=n;}
 LabDependencyContext *c=lab_dependency_context_create(lab_project(definition));if(!c)return NULL;
 b->held[b->held_count].definition=definition;b->held[b->held_count++].context=c;return c;
}
bool lab_dependency_book_verification(LabDependencyBook *b,const LabVerificationResult *r,LabId evidence){
 if(!b||!r)return false;
 if(!r->definition){if(!b->whole_done){b->whole=lab_definition_hash(b->project);b->whole_done=true;}return b->whole&&r->definition_hash==b->whole;}
 LabDependencyContext *held=book_held(b,r->definition);
 return held&&lab_dependency_equal(lab_dependency_verification(held,r->id),lab_dependency_verification(b->now,evidence));
}
bool lab_dependency_book_structural(LabDependencyBook *b,const LabStructuralResult *r,LabId study){
 if(!b||!r)return false;
 if(!r->definition)return true;   /* nothing frozen to compare: such a result was never stale before this phase either */
 LabDependencyContext *held=book_held(b,r->definition);
 return held&&lab_dependency_equal(lab_dependency_structural(held,r->study),lab_dependency_structural(b->now,study));
}
bool lab_dependency_book_thermal_fem(LabDependencyBook *b,const LabThermalFemResult *r,LabId study){
 if(!b||!r)return false;
 if(!r->definition)return true;
 LabDependencyContext *held=book_held(b,r->definition);
 return held&&lab_dependency_equal(lab_dependency_thermal_fem(held,r->study),lab_dependency_thermal_fem(b->now,study));
}
