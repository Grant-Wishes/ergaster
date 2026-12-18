#ifndef LAB_RESULT_STORE_H
#define LAB_RESULT_STORE_H
#include "lab/core.h"
#include "lab/dependency.h"
#include "lab/requirement.h"
#include "lab/task.h"
/* Phase 24D-A. The results of a project belong to the project.

   OWNERSHIP. A result produced by a solve of the person (the window, the Engineering API outside an agent draft) belongs to the PROJECT: it is kept in the store of the editor, saved with the
   project and found again when the project is reopened. The experiments of an agent session belong to the SESSION until the session's change is applied (`draft.commit`) or saved as a variant
   (`draft.save_as_variant`); at those two events the ones that are current for the new live definition are COPIED into the store. A result that depends on something outside the project
   (a thermal runtime or field, a mapped fluid load) is not a function of the definition and is never adopted.

   THE STORE belongs to the EDITOR, exactly like the task journal of Phase 24C (docs/TASKS.md): it is not part of the project value, is not cloned into snapshots, drafts, forks or jobs, never
   enters the undo history and never moves the revision. Its own serial counts the writes (adopt, delete, restore) and feeds `lab_editor_content_serial`, so "unsaved" covers it.

   ON DISK. `<project>/results/<token>/` holds one result in the immutable directory format that already existed (lab_structural_store, lab_verification_store, lab_thermal_fem_store: the frozen
   definition, the payload, a checksum); the manifest holds the index (RESULTS, RESULT: LAB 19). A save writes the results that are not on disk yet BEFORE the manifest is renamed, never touches
   a directory it did not write, and removes the directories of deleted results only after the manifest is safe. Opening a project reads the index only; a payload is loaded when it is asked
   for, and an entry whose directory is missing or does not match its index entry is flagged UNREADABLE and kept: nothing is dropped silently.

   VALIDITY is not retention. An entry is CURRENT for the baseline, and for each variant, whose dependency (include/lab/dependency.h) equals the one stored in the entry and whose producer
   (mesher, solver, model version) is that of this build; undoing an edit makes an old result current again. An entry is SUPERSEDED when a newer entry for the same quantity exists and it is current
   for nothing, or the newer one answers the same dependency. Nothing is ever removed automatically: `lab_results_delete` is explicit, takes effect on disk at the next save and can be undone
   with `lab_results_restore` until then. docs/RESULT_STORE.md has the reasoning.

   Everything here runs on the authoritative thread (the one that owns the editor). Pointers to payloads are valid until the entry is removed by a save (after a delete) or the editor is
   destroyed; a lazy load or an adoption never moves a payload already handed out. */
#define LAB_RESULT_LIMIT 512
typedef enum {LAB_RESULT_STRUCTURAL,LAB_RESULT_VERIFICATION,LAB_RESULT_THERMAL_FEM,LAB_RESULT_KINDS} LabResultKind;
const char *lab_result_kind_name(LabResultKind kind);
typedef struct {
 uint64_t id;LabResultKind kind;
 LabId target;              /* the structural or thermal FEM study; for a verification result the study the ladder measures */
 LabId evidence;            /* the verification study (kind VERIFICATION), else 0 */
 LabId variant;             /* informative: the variant it was solved for, 0 the baseline. Never part of the identity */
 uint64_t dependency;bool precise;          /* lab_dependency of the study (or ladder) when the result was adopted */
 uint64_t sequence;         /* order of adoption */
 unsigned mesher_version,solver_version,model_version;
 uint64_t bytes;            /* on disk once saved; an estimate of the memory it takes until then */
 double created;            /* seconds since the epoch (UTC) when it was adopted */
 char token[32];            /* the name of its directory under results/ */
 bool loaded,saved,deleted,unreadable;char problem[96];
} LabResultInfo;
size_t lab_results_count(const LabEditor *e);                          /* entries, deleted ones included (a deleted entry stays visible until the next save, so that it can be restored) */
bool lab_results_at(const LabEditor *e,size_t index,LabResultInfo *out);
bool lab_results_find(const LabEditor *e,uint64_t id,LabResultInfo *out);
uint64_t lab_results_serial(const LabEditor *e);

/* ---- adoption ---- */
/* Takes ownership of `result` on success (the caller keeps it on any error). The result must carry its frozen definition and depend on nothing outside the project. LAB_CONFLICT when the store
   holds LAB_RESULT_LIMIT entries or the result is not a function of the definition. `variant` is informative. */
LabResult lab_results_adopt_structural(LabEditor *e,LabStructuralResult *result,LabId variant,uint64_t *id);
LabResult lab_results_adopt_verification(LabEditor *e,LabVerificationResult *result,LabId variant,uint64_t *id);
LabResult lab_results_adopt_thermal_fem(LabEditor *e,LabThermalFemResult *result,LabId variant,uint64_t *id);
/* The same for a result somebody else keeps (a session): an independent copy is made through the stored format and adopted; the caller keeps its own. */
LabResult lab_results_adopt_copy_structural(LabEditor *e,const LabStructuralResult *result,LabId variant,uint64_t *id);
LabResult lab_results_adopt_copy_verification(LabEditor *e,const LabVerificationResult *result,LabId variant,uint64_t *id);
LabResult lab_results_adopt_copy_thermal_fem(LabEditor *e,const LabThermalFemResult *result,LabId variant,uint64_t *id);

/* A result somebody else keeps (a session) is kept by the project when it is a function of the definition AND current for the baseline or for a variant of the project (`variant` of the entry is
   the first definition it is current for, 0 for the baseline). LAB_CONFLICT with the reason otherwise; the caller keeps its own either way. */
LabResult lab_results_keep_structural(LabEditor *e,const LabStructuralResult *result,uint64_t *id);
LabResult lab_results_keep_verification(LabEditor *e,const LabVerificationResult *result,uint64_t *id);
LabResult lab_results_keep_thermal_fem(LabEditor *e,const LabThermalFemResult *result,uint64_t *id);

/* ---- payload ---- */
/* The payload of an entry (LabStructuralResult *, LabVerificationResult * or LabThermalFemResult * by kind), loaded from disk when it is not in memory. An entry whose directory is missing, corrupt
   or does not match its index entry becomes UNREADABLE and the error says why. The payload belongs to the store. */
LabResult lab_results_payload(LabEditor *e,uint64_t id,const void **payload);

/* ---- memory ---- */
uint64_t lab_results_loaded_bytes(const LabEditor *e);    /* the bytes of the payloads in memory (an estimate until saved, the size on disk after) */
/* Frees the payloads of the entries that are on disk; they are loaded again when asked for. Invalidates every pointer to such a payload handed out before: call it between uses. Returns the bytes freed.
   An entry that exists only in memory (not saved yet) is never freed: it would be lost. */
uint64_t lab_results_unload_saved(LabEditor *e);

/* ---- validity ---- */
#define LAB_RESULT_DEFINITIONS (LAB_VARIANT_LIMIT+1)
typedef struct {
 bool current;              /* current for at least one definition below */
 bool producer_current;     /* produced by the mesher, solver and model of this build */
 bool dependency_known;
 LabId current_for[LAB_RESULT_DEFINITIONS];size_t current_for_count;   /* 0 is the baseline, otherwise a variant ID */
 bool superseded;
 char reason[160];          /* when it is current for nothing: why, in words */
} LabResultValidity;
/* Validity of every entry (index order, `capacity` >= lab_results_count). Reads the index and the project: no payload is loaded. */
LabResult lab_results_validity(const LabEditor *e,LabResultValidity *out,size_t capacity);

/* ---- retention ---- */
LabResult lab_results_delete(LabEditor *e,uint64_t id);               /* soft: hidden from lookups, restorable until the next save, gone from disk after it */
LabResult lab_results_restore(LabEditor *e,uint64_t id);
typedef struct {
 size_t entries,deleted,unreadable,unsaved,current,superseded,not_current;
 uint64_t bytes[LAB_RESULT_KINDS],bytes_total,bytes_pending_deletion,bytes_not_current,bytes_in_memory;
 bool disk_known;uint64_t disk_free_bytes;   /* the volume the project is saved on, when the project has been saved or loaded */
 size_t limit;
} LabResultUsage;
LabResult lab_results_usage(const LabEditor *e,LabResultUsage *out);

/* ---- judging ---- */
/* A LabRequirementLookup over the store. `book` is the dependency book of the definition being judged; strict: only a result whose dependency equals the judged definition's (the cell of a
   comparison says "missing" otherwise), not strict: the newest one of any dependency, which the verdict then calls STALE. Entries that are deleted, unreadable or of another producer are
   never returned. */
typedef struct {LabEditor *editor;LabDependencyBook *book;bool strict;} LabResultsLookup;
bool lab_results_lookup(void *user,LabId study,LabId evidence,LabRequirementSource *out);

/* ---- unsaved changes (one contract for the project, the task journal and the results) ---- */
typedef struct {
 bool unsaved;                         /* anything below */
 bool project,journal,results;         /* the model changed (revision), a task run was recorded, a result was adopted / deleted / restored since the last save or load */
 uint64_t serial,saved_serial;         /* lab_editor_content_serial now, and when the project was last saved or loaded */
 bool saved_known;                     /* the project has been saved or loaded at least once */
} LabUnsaved;
LabUnsaved lab_editor_unsaved(const LabEditor *e);
#endif
