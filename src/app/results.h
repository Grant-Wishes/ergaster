#ifndef LAB_RESULTS_H
#define LAB_RESULTS_H
/* UI-2. The project's results as the native window keeps them (docs/UI2_REPORT.md, "The results archive"): the archive, the solves that run in the background, and the verdicts judged from both.

   WHY IT EXISTS. Evidence belongs to the session that computed it (PHASE24B_HANDOFF.md, "Limits"): the core judges a requirement from the results somebody hands it, through a lookup callback, and
   a session admits eight experiments. The native window has no session, so it owns its results itself and hands them to lab_requirement_evaluate: one archive per open project, filled by the jobs
   of the window, read by every surface. A result is filed under the HASH OF THE DEFINITION it was computed on (not under a variant): the baseline, a variant equal to it and the promoted variant
   all find the same results, an edit that changes the definition makes a result stale at the moment somebody judges it (never earlier), and editing it back makes it valid again.

   THREADS. Everything here runs on the authoritative thread (the one that owns the editor and draws the window). The jobs are the core's (include/lab/job.h): lab_job_start clones the definition before it
   returns, the worker touches nothing else, the window may edit, undo, save and start other jobs while one runs. A result is taken once, here, and is immutable from then on. */
#include "app.h"
#include "lab/job.h"
#include "lab/requirement.h"
#include "lab/variant.h"

/* The exported symbol of the core that decides whether a result is stale (src/core/persistence.c, declared in src/core/internal.h, which the window must not include): the hash of what the model IS,
   not of what the person WANTS (requirements and variants are outside it). */
uint64_t lab_definition_hash(const LabProject *project);

typedef enum { LAB_ARCHIVE_STRUCTURAL,LAB_ARCHIVE_VERIFICATION } LabArchiveKind;
typedef struct {
    LabArchiveKind kind;LabId id,target;   /* id: the structural study or the verification study; target: the structural study a verification measures */
    uint64_t hash,revision;LabId variant;unsigned sequence;   /* hash: the definition the result was computed on; variant: 0 the baseline, else the variant it was solved for (informative) */
    const LabStructuralResult *structural;const LabVerificationResult *verification;
} LabArchiveEntry;

#define LAB_ARCHIVE_CAPACITY 48
#define LAB_SOLVE_TABLE 24

/* One solve of the window, as the progress surfaces show it. */
typedef struct {
    uint64_t job;LabJobKind kind;LabId target,question,variant;   /* question: the structural study the person asked about */
    LabJobState state;LabProgressPhase phase;double fraction,elapsed;unsigned level,levels;
    bool stale,cancel_requested,settled;
    LabResult result;                     /* FAILED / CANCELLED: why */
    char variant_name[LAB_NAME_CAP];
} LabSolveInfo;

/* The verdicts of the live definition, judged now from the archive. */
typedef struct { LabRequirementOutcome *outcomes;size_t count;LabAttention attention;uint64_t revision,generation;bool valid; } LabVerdicts;

bool lab_hub_init(LabApp *app);
void lab_hub_destroy(LabApp *app);
/* A project was opened or reloaded: running jobs are cancelled and awaited, every result is released. */
void lab_hub_reset(LabApp *app);
/* Every frame, authoritative thread: collects finished jobs into the archive. */
void lab_hub_tick(LabApp *app);
/* UI-4 v0.1 ("C2"): the results of the window belong to the PROJECT. A finished solve goes into the store of the editor (include/lab/result_store.h), which saves it with the project; the
   archive refers to it there. lab_hub_sync reads the store into the archive when it changed or another project was opened (every tick calls it): per study and convergence study the newest
   result, and the newest one current for the model and for each variant, so that a reopened project shows its verdicts and its field without a solve and an edited one says "out of date".
   A result the store refuses (its cap, a result that depends on something outside the project) stays in memory as before. */
void lab_hub_sync(LabApp *app);
void lab_hub_project_reloaded(LabApp *app);   /* "Reload saved project": the store of the editor is a new one */
/* Results of the store that could not be read at the last sync (their directory missing or corrupt: the store flags them and keeps them), and the last reason; or why the last solve was kept in
   memory only. */
unsigned lab_hub_unreadable(const LabApp *app,char *why,size_t capacity);
/* Whether the archive's result for (kind, id, definition hash) is the project's (saved with it), not only in memory. */
bool lab_hub_kept(const LabApp *app,LabArchiveKind kind,LabId id,uint64_t hash);

/* ---- archive ---- */
size_t lab_hub_result_count(const LabApp *app);
bool lab_hub_result_at(const LabApp *app,size_t index,LabArchiveEntry *out);
uint64_t lab_hub_generation(const LabApp *app);   /* changes whenever the archive does */
/* Takes ownership on success; on failure the caller keeps it. A result for the same (study, hash) replaces the older one. */
LabResult lab_hub_adopt_structural(LabApp *app,LabStructuralResult *result,LabId variant);
LabResult lab_hub_adopt_verification(LabApp *app,LabVerificationResult *result,LabId variant);
const LabStructuralResult *lab_hub_structural(const LabApp *app,LabId study,uint64_t hash);          /* exactly that definition, or NULL */
const LabStructuralResult *lab_hub_structural_any(const LabApp *app,LabId study,uint64_t *hash);      /* the latest one, whatever its definition */
const LabVerificationResult *lab_hub_evidence(const LabApp *app,LabId evidence,uint64_t hash);
/* Tests and tools: a result the archive does not own (never destroyed by it). */
LabResult lab_hub_adopt_borrowed_structural(LabApp *app,const LabStructuralResult *result,LabId variant);
LabResult lab_hub_adopt_borrowed_verification(LabApp *app,const LabVerificationResult *result,LabId variant);

/* ---- judging ---- */
typedef struct { const LabApp *app;uint64_t hash;bool strict; } LabHubSource;
/* The LabRequirementLookup of the window. strict: only a result of exactly `hash` (a cell of a comparison says "missing" otherwise); not strict: the newest one of any definition, which the core then
   judges STALE, so that an edited model never shows a verdict computed on another. */
bool lab_hub_lookup(void *user,LabId study,LabId evidence,LabRequirementSource *out);
uint64_t lab_hub_live_hash(LabApp *app);
const LabVerdicts *lab_hub_verdicts(LabApp *app);
/* A requirement of the live project judged on the baseline (variant 0) or on a variant (materialized, cached per revision). */
LabResult lab_hub_evaluate(LabApp *app,const LabRequirement *requirement,LabId variant,bool strict,LabRequirementOutcome *out);
/* The definition of a variant as the solves see it: its hash and its project (valid until the next edit), or the reason it is invalid. */
LabResult lab_hub_variant_view(LabApp *app,LabId variant,const LabProject **project,uint64_t *hash);
/* The mass of every Part of a definition (exact, no solve): the baseline or a variant. */
LabResult lab_hub_mass(LabApp *app,LabId variant,LabId part,LabDefinitionMass *out);   /* part 0: every Part */

/* ---- solves in the background ---- */
/* Starts what the question needs: the solve of the study (the field to look at) and the convergence studies that carry the evidence of its requirements. Returns at once. */
LabResult lab_hub_solve_question(LabApp *app,LabId study,LabId variant);
LabResult lab_hub_solve_one(LabApp *app,LabJobKind kind,LabId target,LabId question,LabId variant);
void lab_hub_cancel_question(LabApp *app,LabId question);
void lab_hub_cancel_all(LabApp *app);
size_t lab_hub_solves(const LabApp *app,LabSolveInfo *out,size_t capacity);
/* Unfinished jobs of a question (QUEUED or RUNNING); 0 asks about all questions. */
unsigned lab_hub_active(const LabApp *app,LabId question);
/* One-shot: the question whose jobs have all ended since the last call (SUCCEEDED at least once), or 0. */
LabId lab_hub_take_finished(LabApp *app);
/* The last time a job ended without a result (FAILED or CANCELLED), for the banner of the study: cleared when the question runs again. */
bool lab_hub_last_failure(const LabApp *app,LabId question,LabSolveInfo *out);

/* ---- numbers: the one place a number becomes text (R5) ---- */
void lab_ui_number(char *out,size_t capacity,LabFormatKind kind,double value,double band);
/* A number judged against `limit` (a verdict's value against its limit, a margin against 1 or 0): the digits that keep it on its side (lab_format_against). */
void lab_ui_number_against(char *out,size_t capacity,LabFormatKind kind,double value,double band,double limit);
void lab_ui_count(char *out,size_t capacity,unsigned long value);
LabFormatKind lab_ui_kind_of_unit(const char *unit);
#endif
