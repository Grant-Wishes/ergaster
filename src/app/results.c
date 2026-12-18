#include "results.h"
#include "lab/result_store.h"
#include "lab/variant.h"
#include <inttypes.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* The results of the project, the solves that make them and the verdicts judged from both (results.h). One LabHub per application, owned by LabApp. */
/* An entry is either the window's own (`owned`, or borrowed by a test) with its pointer, or a result of the PROJECT's store (`store`: its ID in the store of the editor, UI-4 v0.1 "C2"): the payload is
   then the store's and is asked of the store at every use (lab_results_payload: in memory, or loaded again from disk after `result.unload`), never kept here, so that an agent that unloads or deletes it
   through the API cannot leave a pointer behind. */
typedef struct { LabArchiveKind kind;LabId id,target;uint64_t hash,revision;LabId variant;unsigned sequence;bool owned;void *ptr;uint64_t store; } Entry;
typedef struct { LabId part;LabDefinitionMass mass;LabResult state; } MassCell;
typedef struct { LabId variant;uint64_t revision,hash;LabEditor *editor;LabResult state;LabCadCache *cad;MassCell masses[4];unsigned mass_count; } VariantView;
enum { VARIANT_VIEWS=4 };
struct LabHub {
    LabJobs *jobs;
    Entry entries[LAB_ARCHIVE_CAPACITY];size_t count;unsigned sequence;uint64_t generation;
    LabSolveInfo solves[LAB_SOLVE_TABLE];size_t solve_count;LabId finished,candidate[8];size_t candidates;
    uint64_t live_revision,live_hash;bool live_valid;
    LabVerdicts verdicts;VariantView views[VARIANT_VIEWS];
    /* the store of the project as last read (C2): the editor, its serial and its count; what could not be read, and why */
    const LabEditor *synced;uint64_t synced_serial;size_t synced_count;unsigned unreadable;char problem[160];
};
static struct LabHub *hub_of(const LabApp *a){return a->hub;}
bool lab_hub_init(LabApp *a){
    struct LabHub *h=calloc(1,sizeof *h);if(!h)return false;
    h->jobs=lab_jobs_create(1);   /* a solve already uses every core and its own memory budget: the others queue, as in the Engineering API */
    h->verdicts.outcomes=calloc(LAB_REQUIREMENT_LIMIT,sizeof *h->verdicts.outcomes);
    if(!h->jobs||!h->verdicts.outcomes){if(h->jobs)lab_jobs_destroy(h->jobs);free(h->verdicts.outcomes);free(h);return false;}
    a->hub=h;return true;
}
static void release(Entry *e){
    if(!e->owned||!e->ptr)return;
    if(e->kind==LAB_ARCHIVE_STRUCTURAL)lab_structural_result_destroy(e->ptr);else lab_verification_destroy(e->ptr);
    e->ptr=NULL;
}
static void drop_view(VariantView *v){lab_cad_cache_destroy(v->cad);lab_editor_destroy(v->editor);*v=(VariantView){0};}
static void drop_views(struct LabHub *h){for(unsigned i=0;i<VARIANT_VIEWS;i++)drop_view(&h->views[i]);}
void lab_hub_reset(LabApp *a){
    struct LabHub *h=hub_of(a);if(!h)return;
    lab_jobs_destroy(h->jobs);   /* cancels every job and waits for every worker */
    for(size_t i=0;i<h->count;i++)release(&h->entries[i]);
    drop_views(h);
    LabVerdicts keep=h->verdicts;memset(h->entries,0,sizeof h->entries);h->count=0;h->solve_count=0;h->finished=0;h->candidates=0;h->live_valid=false;
    h->synced=NULL;h->synced_serial=0;h->synced_count=0;h->unreadable=0;h->problem[0]=0;
    h->verdicts=(LabVerdicts){.outcomes=keep.outcomes};h->generation++;
    h->jobs=lab_jobs_create(1);
}
void lab_hub_destroy(LabApp *a){
    struct LabHub *h=hub_of(a);if(!h)return;
    lab_jobs_destroy(h->jobs);for(size_t i=0;i<h->count;i++)release(&h->entries[i]);drop_views(h);free(h->verdicts.outcomes);free(h);a->hub=NULL;
}

/* ---------- archive ---------- */
/* The payload of an entry: the window's own pointer, or the store's payload asked for now (NULL when the store no longer has it: deleted, unreadable, or another project's). */
static const void *payload_of(const LabApp *a,const Entry *e){
    if(!e->store)return e->ptr;
    const struct LabHub *h=a->hub;if(!h||h->synced!=a->editor)return NULL;
    LabResultInfo info;if(!lab_results_find(a->editor,e->store,&info)||info.deleted||info.unreadable)return NULL;
    const void *p=NULL;return lab_results_payload(a->editor,e->store,&p).code?NULL:p;
}
size_t lab_hub_result_count(const LabApp *a){return a->hub?a->hub->count:0;}
uint64_t lab_hub_generation(const LabApp *a){return a->hub?a->hub->generation:0;}
bool lab_hub_result_at(const LabApp *a,size_t i,LabArchiveEntry *out){
    struct LabHub *h=hub_of(a);if(!h||i>=h->count)return false;const Entry *e=&h->entries[i];
    const void *ptr=payload_of(a,e);
    *out=(LabArchiveEntry){.kind=e->kind,.id=e->id,.target=e->target,.hash=e->hash,.revision=e->revision,.variant=e->variant,.sequence=e->sequence,
        .structural=e->kind==LAB_ARCHIVE_STRUCTURAL?ptr:NULL,.verification=e->kind==LAB_ARCHIVE_VERIFICATION?ptr:NULL};
    return true;
}
static uint64_t structural_hash(const LabStructuralResult *r){return r->definition?lab_definition_hash(lab_project(r->definition)):r->definition_hash;}
/* Room for one more: the oldest entry that is not the answer for the definition on screen goes first, then the oldest of all. */
static void make_room(LabApp *a,struct LabHub *h){
    if(h->count<LAB_ARCHIVE_CAPACITY)return;
    uint64_t live=lab_hub_live_hash(a);size_t victim=0;bool found=false;
    for(size_t i=0;i<h->count;i++)if(h->entries[i].hash!=live&&(!found||h->entries[i].sequence<h->entries[victim].sequence)){victim=i;found=true;}
    if(!found)for(size_t i=1;i<h->count;i++)if(h->entries[i].sequence<h->entries[victim].sequence)victim=i;
    release(&h->entries[victim]);memmove(h->entries+victim,h->entries+victim+1,(h->count-victim-1)*sizeof *h->entries);h->count--;
}
static LabResult file_entry(LabApp *a,Entry e){
    struct LabHub *h=hub_of(a);if(!h)return (LabResult){.code=LAB_OOM,.message="results archive unavailable"};
    for(size_t i=0;i<h->count;i++)if(h->entries[i].kind==e.kind&&h->entries[i].id==e.id&&h->entries[i].hash==e.hash){
        Entry *old=&h->entries[i];
        release(old);e.sequence=++h->sequence;h->entries[i]=e;h->generation++;return (LabResult){.code=LAB_OK,.message="result replaced"};}
    make_room(a,h);e.sequence=++h->sequence;h->entries[h->count++]=e;h->generation++;return (LabResult){.code=LAB_OK,.message="result filed"};
}
LabResult lab_hub_adopt_structural(LabApp *a,LabStructuralResult *r,LabId variant){
    if(!r)return (LabResult){.code=LAB_INVALID,.message="no result"};
    return file_entry(a,(Entry){.kind=LAB_ARCHIVE_STRUCTURAL,.id=r->study,.target=r->study,.hash=structural_hash(r),.revision=r->revision,.variant=variant,.owned=true,.ptr=r});
}
LabResult lab_hub_adopt_verification(LabApp *a,LabVerificationResult *r,LabId variant){
    if(!r)return (LabResult){.code=LAB_INVALID,.message="no result"};
    return file_entry(a,(Entry){.kind=LAB_ARCHIVE_VERIFICATION,.id=r->id,.target=r->study.target,.hash=r->definition_hash,.revision=r->revision,.variant=variant,.owned=true,.ptr=r});
}
LabResult lab_hub_adopt_borrowed_structural(LabApp *a,const LabStructuralResult *r,LabId variant){
    return file_entry(a,(Entry){.kind=LAB_ARCHIVE_STRUCTURAL,.id=r->study,.target=r->study,.hash=structural_hash(r),.revision=r->revision,.variant=variant,.owned=false,.ptr=(void *)r});
}
LabResult lab_hub_adopt_borrowed_verification(LabApp *a,const LabVerificationResult *r,LabId variant){
    return file_entry(a,(Entry){.kind=LAB_ARCHIVE_VERIFICATION,.id=r->id,.target=r->study.target,.hash=r->definition_hash,.revision=r->revision,.variant=variant,.owned=false,.ptr=(void *)r});
}
const LabStructuralResult *lab_hub_structural(const LabApp *a,LabId study,uint64_t hash){
    struct LabHub *h=hub_of(a);if(!h)return NULL;const LabStructuralResult *best=NULL;unsigned seq=0;
    for(size_t i=0;i<h->count;i++){const Entry *e=&h->entries[i];const void *p;if(e->kind==LAB_ARCHIVE_STRUCTURAL&&e->id==study&&e->hash==hash&&e->sequence>=seq&&(p=payload_of(a,e))){best=p;seq=e->sequence;}}
    return best;
}
const LabStructuralResult *lab_hub_structural_any(const LabApp *a,LabId study,uint64_t *hash){
    struct LabHub *h=hub_of(a);if(!h)return NULL;const LabStructuralResult *best=NULL;unsigned seq=0;
    for(size_t i=0;i<h->count;i++){const Entry *e=&h->entries[i];const void *p;if(e->kind==LAB_ARCHIVE_STRUCTURAL&&e->id==study&&e->sequence>=seq&&(p=payload_of(a,e))){best=p;seq=e->sequence;if(hash)*hash=e->hash;}}
    return best;
}
const LabVerificationResult *lab_hub_evidence(const LabApp *a,LabId evidence,uint64_t hash){
    struct LabHub *h=hub_of(a);if(!h)return NULL;const LabVerificationResult *best=NULL;unsigned seq=0;
    for(size_t i=0;i<h->count;i++){const Entry *e=&h->entries[i];const void *p;if(e->kind==LAB_ARCHIVE_VERIFICATION&&e->id==evidence&&e->hash==hash&&e->sequence>=seq&&(p=payload_of(a,e))){best=p;seq=e->sequence;}}
    return best;
}

/* ---------- judging ---------- */
/* The same rules as the API's session lookup (src/agent/requirement.c): an exact definition wins; otherwise, unless `strict`, the newest result of the study, which the core judges STALE. */
bool lab_hub_lookup(void *user,LabId study,LabId evidence,LabRequirementSource *out){
    const LabHubSource *src=user;struct LabHub *h=hub_of(src->app);memset(out,0,sizeof *out);if(!h)return false;
    bool found=false;unsigned newest=0;
    if(evidence){
        for(size_t i=0;i<h->count;i++){const Entry *e=&h->entries[i];const void *p;if(e->kind!=LAB_ARCHIVE_VERIFICATION||e->id!=evidence||e->target!=study||!(p=payload_of(src->app,e)))continue;
            if(e->hash==src->hash){if(!out->evidence||e->sequence>newest){out->evidence=p;newest=e->sequence;}found=true;}}
        if(found)return true;
        if(src->strict)return false;
        /* ▶ runs only the raw modes on a solid. Use them as an indicative
           result when no current ladder exists, never as tracked evidence. */
        const LabStructuralStudy *s=lab_structural_study(lab_project(src->app->editor),study);
        if(s&&s->type==1&&!s->idealization){
            out->result=lab_hub_structural(src->app,study,src->hash);
            if(out->result)return true;
        }
        for(size_t i=0;i<h->count;i++){const Entry *e=&h->entries[i];const void *p;if(e->kind==LAB_ARCHIVE_VERIFICATION&&e->id==evidence&&e->target==study&&e->sequence>=newest&&(p=payload_of(src->app,e))){out->evidence=p;newest=e->sequence;found=true;}}
        return found;
    }
    for(size_t i=0;i<h->count;i++){const Entry *e=&h->entries[i];const void *p;if(e->kind!=LAB_ARCHIVE_STRUCTURAL||e->id!=study||!(p=payload_of(src->app,e)))continue;
        if(e->hash==src->hash){if(!out->result||e->sequence>newest){out->result=p;newest=e->sequence;}found=true;}}
    if(found)return true;
    if(src->strict)return false;
    for(size_t i=0;i<h->count;i++){const Entry *e=&h->entries[i];const void *p;if(e->kind==LAB_ARCHIVE_STRUCTURAL&&e->id==study&&e->sequence>=newest&&(p=payload_of(src->app,e))){out->result=p;newest=e->sequence;found=true;}}
    return found;
}
uint64_t lab_hub_live_hash(LabApp *a){
    struct LabHub *h=hub_of(a);const LabProject *p=lab_project(a->editor);if(!h)return lab_definition_hash(p);
    uint64_t revision=lab_project_revision(p);
    if(!h->live_valid||h->live_revision!=revision){h->live_hash=lab_definition_hash(p);h->live_revision=revision;h->live_valid=true;}
    return h->live_hash;
}
const LabVerdicts *lab_hub_verdicts(LabApp *a){
    struct LabHub *h=hub_of(a);static const LabVerdicts none={0};if(!h)return &none;
    lab_hub_sync(a);
    const LabProject *p=lab_project(a->editor);uint64_t revision=lab_project_revision(p);LabVerdicts *v=&h->verdicts;
    if(v->valid&&v->revision==revision&&v->generation==h->generation)return v;
    LabHubSource src={a,lab_hub_live_hash(a),false};size_t total=lab_requirement_count(p);v->count=0;memset(&v->attention,0,sizeof v->attention);
    if(total&&total<=LAB_REQUIREMENT_LIMIT&&!lab_requirements_evaluate_all(p,lab_hub_lookup,&src,v->outcomes,total,&v->attention).code)v->count=total;
    v->revision=revision;v->generation=h->generation;v->valid=true;return v;
}
static VariantView *view_of(LabApp *a,LabId variant){
    struct LabHub *h=hub_of(a);uint64_t revision=lab_project_revision(lab_project(a->editor));VariantView *free_slot=NULL,*oldest=NULL;
    for(unsigned i=0;i<VARIANT_VIEWS;i++){VariantView *v=&h->views[i];
        if(v->editor&&v->variant==variant&&v->revision==revision)return v;
        if(!v->editor&&!free_slot){free_slot=v;}if(!oldest||v->revision<oldest->revision)oldest=v;}
    VariantView *slot=free_slot?free_slot:oldest;drop_view(slot);*slot=(VariantView){.variant=variant,.revision=revision};
    LabEditor *materialized=NULL;slot->state=lab_variant_materialize(lab_project(a->editor),variant,&materialized);
    if(slot->state.code){lab_editor_destroy(materialized);slot->editor=NULL;return slot;}
    slot->editor=materialized;slot->hash=lab_definition_hash(lab_project(materialized));return slot;
}
LabResult lab_hub_variant_view(LabApp *a,LabId variant,const LabProject **project,uint64_t *hash){
    if(!a->hub)return (LabResult){.code=LAB_OOM,.message="results unavailable"};
    if(!variant){*project=lab_project(a->editor);*hash=lab_hub_live_hash(a);return (LabResult){.code=LAB_OK,.message="ok"};}
    VariantView *v=view_of(a,variant);
    if(v->state.code||!v->editor)return v->state.code?v->state:(LabResult){.code=LAB_INVALID,.message="variant unavailable"};
    *project=lab_project(v->editor);*hash=v->hash;return (LabResult){.code=LAB_OK,.message="ok"};
}
LabResult lab_hub_evaluate(LabApp *a,const LabRequirement *rq,LabId variant,bool strict,LabRequirementOutcome *out){
    const LabProject *judged;uint64_t hash;LabResult r=lab_hub_variant_view(a,variant,&judged,&hash);if(r.code)return r;
    LabHubSource src={a,hash,strict};return lab_requirement_evaluate(judged,rq,lab_hub_lookup,&src,out);
}
LabResult lab_hub_mass(LabApp *a,LabId variant,LabId part,LabDefinitionMass *out){
    if(!variant)return lab_definition_mass(lab_project(a->editor),a->cad,part,out);
    VariantView *v=view_of(a,variant);if(v->state.code||!v->editor)return v->state.code?v->state:(LabResult){.code=LAB_INVALID,.message="variant unavailable"};
    for(unsigned i=0;i<v->mass_count;i++)if(v->masses[i].part==part){*out=v->masses[i].mass;return v->masses[i].state;}
    MassCell cell={.part=part,.state={.code=LAB_OOM,.message="allocation"}};
    if(!v->cad)v->cad=lab_cad_cache_create();
    if(v->cad){cell.state=lab_cad_update(v->cad,lab_project(v->editor));if(!cell.state.code)cell.state=lab_definition_mass(lab_project(v->editor),v->cad,part,&cell.mass);}
    if(v->mass_count<4)v->masses[v->mass_count++]=cell;
    *out=cell.mass;return cell.state;
}

/* ---------- the project's store (UI-4 v0.1, "C2": results that survive a save and a reopen) ---------- */
/* A result of the window's solve belongs to the project (docs/RESULT_STORE.md, A1): it goes into the store of the editor, which saves it with the project, and the archive refers to it there.
   When the store refuses it (512 results, or a result that depends on something outside the project) it stays in memory, as before, and the reason is kept for the person. */
static LabResult keep_in_project(LabApp *a,struct LabHub *h,LabArchiveKind kind,void *result,LabId variant){
    uint64_t id=0;uint64_t hash=kind==LAB_ARCHIVE_STRUCTURAL?structural_hash(result):((LabVerificationResult *)result)->definition_hash;
    Entry e=kind==LAB_ARCHIVE_STRUCTURAL?(Entry){.kind=kind,.id=((LabStructuralResult *)result)->study,.target=((LabStructuralResult *)result)->study,.hash=hash,.revision=((LabStructuralResult *)result)->revision,.variant=variant}
                                       :(Entry){.kind=kind,.id=((LabVerificationResult *)result)->id,.target=((LabVerificationResult *)result)->study.target,.hash=hash,.revision=((LabVerificationResult *)result)->revision,.variant=variant};
    lab_hub_sync(a);   /* the archive knows the store as it is before this result */
    LabResult kept=h->synced==a->editor?(kind==LAB_ARCHIVE_STRUCTURAL?lab_results_adopt_structural(a->editor,result,variant,&id):lab_results_adopt_verification(a->editor,result,variant,&id)):(LabResult){.code=LAB_INVALID,.message="the store of another project"};
    if(kept.code){snprintf(h->problem,sizeof h->problem,"kept in memory only, not saved with the project: %.110s",kept.message);e.owned=true;e.ptr=result;return file_entry(a,e);}
    /* a newer solve of the same definition replaces the older one in the archive, as it always did; in the store the older one goes too when it was never saved (the same definition, kept
       twice for nothing). A saved result is never removed by the window (docs/RESULT_STORE.md, "Retention"). */
    for(size_t i=0;i<h->count;i++){const Entry *o=&h->entries[i];LabResultInfo info;
        if(o->store&&o->store!=id&&o->kind==e.kind&&o->id==e.id&&o->hash==e.hash&&lab_results_find(a->editor,o->store,&info)&&!info.saved&&!info.deleted)(void)lab_results_delete(a->editor,o->store);}
    e.store=id;LabResult filed=file_entry(a,e);
    h->synced_serial=lab_results_serial(a->editor);h->synced_count=lab_results_count(a->editor);   /* the store holds what the archive knows */
    return filed;
}
static bool current_for(const LabResultValidity *v,LabId definition){for(size_t i=0;i<v->current_for_count;i++)if(v->current_for[i]==definition)return true;return false;}
static bool in_archive(const struct LabHub *h,uint64_t store){for(size_t i=0;i<h->count;i++)if(h->entries[i].store==store)return true;return false;}
/* The archive follows the store of the live editor: when another project was opened, or the store changed (a save that removed what was deleted, a result an agent's change brought in, a
   `result.delete`). Of the structural and verification results of the store it takes, per study (or convergence study), the newest one of all (so that an edited model says "out of date") and the
   newest one current for each definition it is current for (the model now, a variant). A payload is read when it is taken; one that cannot be read is left out, counted, and the store keeps it
   flagged (docs/RESULT_STORE.md, "On disk"): the window then says that a saved result could not be read, and ▶ solves again. */
void lab_hub_sync(LabApp *a){
    struct LabHub *h=hub_of(a);LabEditor *ed=a->editor;if(!h||!ed)return;
    uint64_t serial=lab_results_serial(ed);size_t n=lab_results_count(ed);
    if(h->synced==ed&&h->synced_serial==serial&&h->synced_count==n)return;
    bool other=h->synced!=ed;h->synced=ed;h->synced_serial=serial;h->synced_count=n;
    if(other){h->unreadable=0;h->problem[0]=0;}
    for(size_t i=0;i<h->count;){Entry *e=&h->entries[i];LabResultInfo info;
        if(e->store&&(other||!lab_results_find(ed,e->store,&info)||info.deleted||info.unreadable)){memmove(h->entries+i,h->entries+i+1,(h->count-i-1)*sizeof *h->entries);h->count--;h->generation++;}else i++;}
    if(!n)return;
    LabResultValidity *v=calloc(n,sizeof *v);LabResultInfo *info=calloc(n,sizeof *info);
    if(!v||!info||lab_results_validity(ed,v,n).code){free(v);free(info);return;}
    for(size_t i=0;i<n;i++)if(!lab_results_at(ed,i,&info[i]))info[i].deleted=true;
    #define USABLE(k) (!info[k].deleted&&!info[k].unreadable&&info[k].kind!=LAB_RESULT_THERMAL_FEM&&v[k].producer_current)
    #define SAME(j,i) (info[j].kind==info[i].kind&&info[j].target==info[i].target&&info[j].evidence==info[i].evidence)
    for(size_t i=0;i<n;i++){
        if(!USABLE(i)||in_archive(h,info[i].id))continue;
        bool newest=true;for(size_t j=0;j<n&&newest;j++)if(j!=i&&USABLE(j)&&SAME(j,i)&&info[j].sequence>info[i].sequence)newest=false;
        bool want=newest;
        for(size_t c=0;c<v[i].current_for_count&&!want;c++){LabId d=v[i].current_for[c];bool best=true;for(size_t j=0;j<n&&best;j++)if(j!=i&&USABLE(j)&&SAME(j,i)&&info[j].sequence>info[i].sequence&&current_for(&v[j],d))best=false;want=best;}
        if(!want)continue;
        const void *p=NULL;LabResult got=lab_results_payload(ed,info[i].id,&p);
        if(got.code||!p){h->unreadable++;snprintf(h->problem,sizeof h->problem,"%.150s",got.message);continue;}
        Entry e={.kind=info[i].kind==LAB_RESULT_STRUCTURAL?LAB_ARCHIVE_STRUCTURAL:LAB_ARCHIVE_VERIFICATION,.variant=info[i].variant,.store=info[i].id};
        if(e.kind==LAB_ARCHIVE_STRUCTURAL){const LabStructuralResult *r=p;e.id=e.target=r->study;e.hash=structural_hash(r);e.revision=r->revision;}
        else{const LabVerificationResult *r=p;e.id=r->id;e.target=r->study.target;e.hash=r->definition_hash;e.revision=r->revision;}
        (void)file_entry(a,e);
    }
    #undef USABLE
    #undef SAME
    free(v);free(info);
}
/* "Reload saved project" reads the project again into the same editor: its store is a new one, whose IDs may name other results. */
void lab_hub_project_reloaded(LabApp *a){
    struct LabHub *h=hub_of(a);if(!h)return;
    for(size_t i=0;i<h->count;){if(h->entries[i].store){memmove(h->entries+i,h->entries+i+1,(h->count-i-1)*sizeof *h->entries);h->count--;}else i++;}
    h->synced=NULL;h->generation++;h->live_valid=false;lab_hub_sync(a);
}
unsigned lab_hub_unreadable(const LabApp *a,char *why,size_t capacity){
    const struct LabHub *h=hub_of(a);if(why&&capacity)snprintf(why,capacity,"%s",h?h->problem:"");return h?h->unreadable:0;
}
bool lab_hub_kept(const LabApp *a,LabArchiveKind kind,LabId id,uint64_t hash){
    const struct LabHub *h=hub_of(a);if(!h)return false;
    for(size_t i=0;i<h->count;i++){const Entry *e=&h->entries[i];if(e->kind==kind&&e->id==id&&e->hash==hash&&e->store)return true;}
    return false;
}

/* ---------- jobs ---------- */
static void note_candidate(struct LabHub *h,LabId question){for(size_t i=0;i<h->candidates;i++)if(h->candidate[i]==question)return;if(h->candidates<8)h->candidate[h->candidates++]=question;}
unsigned lab_hub_active(const LabApp *a,LabId question){
    struct LabHub *h=hub_of(a);unsigned n=0;if(!h)return 0;
    for(size_t i=0;i<h->solve_count;i++){const LabSolveInfo *s=&h->solves[i];if(!s->settled&&(!question||s->question==question))n++;}
    return n;
}
static void settle(LabApp *a,struct LabHub *h,LabSolveInfo *sv){
    LabJobStatus st;if(sv->settled||!lab_job_status(h->jobs,sv->job,&st)||st.state<LAB_JOB_SUCCEEDED)return;
    sv->settled=true;sv->state=st.state;sv->fraction=st.state==LAB_JOB_SUCCEEDED?1:st.fraction;sv->elapsed=st.elapsed_seconds;sv->phase=LAB_PHASE_FINISH;sv->result=st.result;
    if(st.state!=LAB_JOB_SUCCEEDED)return;
    void *result=NULL;LabResult taken=lab_job_take(h->jobs,sv->job,&result);if(taken.code||!result){sv->state=LAB_JOB_FAILED;sv->result=taken.code?taken:(LabResult){.code=LAB_INVARIANT,.message="the job published nothing"};return;}
    LabResult adopted=keep_in_project(a,h,sv->kind==LAB_JOB_STRUCTURAL?LAB_ARCHIVE_STRUCTURAL:LAB_ARCHIVE_VERIFICATION,result,sv->variant);
    if(adopted.code){if(sv->kind==LAB_JOB_STRUCTURAL)lab_structural_result_destroy(result);else lab_verification_destroy(result);sv->state=LAB_JOB_FAILED;sv->result=adopted;return;}
    note_candidate(h,sv->question);
}
void lab_hub_tick(LabApp *a){
    struct LabHub *h=hub_of(a);if(!h)return;
    lab_hub_sync(a);
    lab_jobs_poll(h->jobs);
    for(size_t i=0;i<h->solve_count;i++){
        LabSolveInfo *sv=&h->solves[i];if(sv->settled)continue;
        LabJobStatus st;if(!lab_job_status(h->jobs,sv->job,&st))continue;
        sv->state=st.state;sv->phase=st.phase;sv->fraction=st.fraction;sv->elapsed=st.elapsed_seconds;sv->level=st.level;sv->levels=st.levels;sv->cancel_requested=st.cancel_requested;
        const LabProject *judged;uint64_t hash;sv->stale=lab_hub_variant_view(a,sv->variant,&judged,&hash).code?true:st.definition_hash!=hash;
        settle(a,h,sv);
    }
    for(size_t i=0;i<h->candidates;){
        if(!lab_hub_active(a,h->candidate[i])){if(!h->finished)h->finished=h->candidate[i];memmove(h->candidate+i,h->candidate+i+1,(h->candidates-i-1)*sizeof *h->candidate);h->candidates--;}else i++;
    }
}
size_t lab_hub_solves(const LabApp *a,LabSolveInfo *out,size_t capacity){
    struct LabHub *h=hub_of(a);size_t n=0;if(!h)return 0;
    for(size_t i=0;i<h->solve_count&&n<capacity;i++)out[n++]=h->solves[i];
    return n;
}
LabId lab_hub_take_finished(LabApp *a){struct LabHub *h=hub_of(a);if(!h)return 0;LabId q=h->finished;h->finished=0;return q;}
bool lab_hub_last_failure(const LabApp *a,LabId question,LabSolveInfo *out){
    struct LabHub *h=hub_of(a);if(!h)return false;
    for(size_t i=h->solve_count;i-->0;){const LabSolveInfo *s=&h->solves[i];if(s->question!=question)continue;
        if(!s->settled)return false;
        if(s->state==LAB_JOB_FAILED||s->state==LAB_JOB_CANCELLED){*out=*s;return true;}
        return false;}
    return false;
}
LabResult lab_hub_solve_one(LabApp *a,LabJobKind kind,LabId target,LabId question,LabId variant){
    struct LabHub *h=hub_of(a);if(!h)return (LabResult){.code=LAB_OOM,.message="results unavailable"};
    if(h->solve_count==LAB_SOLVE_TABLE){   /* the table keeps the recent past: the oldest settled job goes */
        size_t victim=LAB_SOLVE_TABLE;for(size_t i=0;i<h->solve_count;i++)if(h->solves[i].settled){victim=i;break;}
        if(victim==LAB_SOLVE_TABLE)return (LabResult){.code=LAB_CONFLICT,.message="24 solves are running or queued"};
        memmove(h->solves+victim,h->solves+victim+1,(h->solve_count-victim-1)*sizeof *h->solves);h->solve_count--;
    }
    const LabProject *judged;uint64_t hash;LabResult view=lab_hub_variant_view(a,variant,&judged,&hash);if(view.code)return view;
    lab_structural_set_memory_budget_mb(0);   /* the automatic budget; the job reads it here, on the authoritative thread, and freezes it */
    LabJobRequest request={.kind=kind,.id=target,.backend=a->compute_backend};
    uint64_t job=0;LabResult started=lab_job_start(h->jobs,judged,&request,&job);if(started.code)return started;
    LabSolveInfo *sv=&h->solves[h->solve_count++];*sv=(LabSolveInfo){.job=job,.kind=kind,.target=target,.question=question,.variant=variant,.state=LAB_JOB_QUEUED,.phase=LAB_PHASE_QUEUED};
    if(variant){const LabVariant *v=lab_variant(lab_project(a->editor),variant);snprintf(sv->variant_name,sizeof sv->variant_name,"%s",v?v->name:"Variant");}
    LabJobStatus st;if(lab_job_status(h->jobs,job,&st)){sv->state=st.state;sv->phase=st.phase;}
    return (LabResult){.code=LAB_OK,.id=job,.message="job started"};
}
LabResult lab_hub_solve_question(LabApp *a,LabId study,LabId variant){
    const LabProject *p=lab_project(a->editor);if(!lab_structural_study(p,study))return (LabResult){.code=LAB_NOT_FOUND,.id=study,.message="the study does not exist"};
    struct LabHub *h=hub_of(a);if(!h)return (LabResult){.code=LAB_OOM,.message="results unavailable"};
    if(lab_hub_active(a,study))return (LabResult){.code=LAB_CONFLICT,.id=study,.message="this question is already running"};
    LabResult first=lab_hub_solve_one(a,LAB_JOB_STRUCTURAL,study,study,variant);if(first.code)return first;
    LabId seen[LAB_REQUIREMENT_LIMIT];size_t seen_count=0;
    for(size_t i=0;i<lab_requirement_count(p);i++){const LabRequirement *r=lab_requirement_at(p,i);
        /* A solid has eigenvalues but no correlated modes for a frequency verdict. */
        if(r->quantity==LAB_REQ_FREQUENCY&&!lab_structural_study(p,study)->idealization)continue;
        for(unsigned k=0;k<r->count;k++){if(r->study[k]!=study||!r->evidence[k]||!lab_verification_study(p,r->evidence[k]))continue;
            bool dup=false;for(size_t m=0;m<seen_count;m++)dup|=seen[m]==r->evidence[k];if(dup||seen_count>=LAB_REQUIREMENT_LIMIT)continue;seen[seen_count++]=r->evidence[k];
            LabResult next=lab_hub_solve_one(a,LAB_JOB_VERIFICATION,r->evidence[k],study,variant);if(next.code){lab_hub_cancel_question(a,study);return next;}}}
    return first;
}
void lab_hub_cancel_question(LabApp *a,LabId question){
    struct LabHub *h=hub_of(a);if(!h)return;
    for(size_t i=0;i<h->solve_count;i++){LabSolveInfo *s=&h->solves[i];if(!s->settled&&(!question||s->question==question)){(void)lab_job_cancel(h->jobs,s->job);s->cancel_requested=true;}}
    lab_hub_tick(a);
}
void lab_hub_cancel_all(LabApp *a){lab_hub_cancel_question(a,0);}

/* ---------- numbers ---------- */
void lab_ui_number(char *out,size_t capacity,LabFormatKind kind,double value,double band){
    LabFormatted f;if(lab_format_value(kind,value,band,&f).code){snprintf(out,capacity,"n/a");return;}snprintf(out,capacity,"%s",f.text);
}
void lab_ui_number_against(char *out,size_t capacity,LabFormatKind kind,double value,double band,double limit){
    LabFormatted f;if(lab_format_against(kind,value,band,limit,&f,NULL).code){snprintf(out,capacity,"n/a");return;}snprintf(out,capacity,"%s",f.text);
}
void lab_ui_count(char *out,size_t capacity,unsigned long value){snprintf(out,capacity,"%lu",value);}
LabFormatKind lab_ui_kind_of_unit(const char *unit){
    static const struct { const char *unit;LabFormatKind kind; } table[]={{"m",LAB_FQ_DISPLACEMENT},{"Pa",LAB_FQ_STRESS},{"Hz",LAB_FQ_FREQUENCY},{"N",LAB_FQ_FORCE},{"K",LAB_FQ_TEMPERATURE},{"kg",LAB_FQ_MASS},{"s",LAB_FQ_TIME},{"J",LAB_FQ_ENERGY},{"rad",LAB_FQ_ANGLE}};
    for(size_t i=0;unit&&i<sizeof table/sizeof *table;i++)if(!strcmp(unit,table[i].unit))return table[i].kind;
    return LAB_FQ_FACTOR;
}
