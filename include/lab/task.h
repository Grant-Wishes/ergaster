#ifndef LAB_TASK_H
#define LAB_TASK_H
#include "lab/core.h"
#include "lab/format.h"
/* Phase 24C. Tasks: the template in the project, the state machine, the journal of runs and attempts held by the editor. The engine that runs a task is task_engine.h; the records are
   task_types.h; docs/TASKS.md is the specification and the reasoning (undo, drafts and the journal; the state machine; honest admissibility). */

/* ---- the template: a table of the project, edited by Command Core commands (LAB_SET_TASK, LAB_DELETE_TASK) ---- */
size_t lab_task_count(const LabProject *p);
const LabTask *lab_task_at(const LabProject *p,size_t index);
const LabTask *lab_task(const LabProject *p,LabId id);
/* The invariants of a stored template (fields, ranges, grid); references (parameters, requirements) are NOT part of them: like a variant, a template can be stored and refer to something that
   is gone, and the run refuses to start with the reason (lab_task_check). */
/* Field by field (a struct compare would read padding). */
bool lab_task_equal(const LabTask *a,const LabTask *b);
bool lab_task_fields_valid(const LabTask *t,char *why,size_t capacity);
/* The semantic check against the project: the parameters exist, drive one kind, no parameter is shared, the requirements exist, every requirement that is not a mass links the verification study
   that supplies its evidence (a single solve is never a verdict: such a run could not find an admissible point), every case study exists. LAB_OK or LAB_INVALID / LAB_REFERENCE_MISSING with the reason. */
LabResult lab_task_check(const LabProject *p,const LabTask *t);
/* Create (id 0) or edit a template: lab_task_check, then the command; an edit of a task that has left DRAFT is refused with INVALID_TASK_STATE (the journal is the editor's). Delete: refused while RUNNING. */
LabResult lab_task_set(LabEditor *e,const LabTask *t);
LabResult lab_task_delete(LabEditor *e,LabId id);

/* ---- the grid ---- */
size_t lab_task_points(const LabTaskVariable *v);                     /* (hi - lo) / step + 1; 0 for a range that does not hold a whole number of steps */
double lab_task_value(const LabTaskVariable *v,size_t k);             /* lo + k * step, SI: always computed from k, never by accumulation */
bool lab_task_index(const LabTaskVariable *v,double value,size_t *k); /* the grid index of an SI value, when it is on the grid to a millionth of a step */
LabUnitKind lab_task_variable_kind(const LabProject *p,const LabTaskVariable *v);
/* The expression a parameter takes at grid index k: "1.45 mm", "30 deg", "3". ONE function for the engine, the bridge, the proposal, the acceptance and the comparison of variants, so that every
   comparison is a comparison of identical strings. */
bool lab_task_expression(LabUnitKind kind,double si,char out[LAB_EXPR_CAP]);
/* The overrides of the grid point `k` (indices of the variables) on `p`'s parameters, in the order of the variables' parameters. Returns the number of overrides. */
size_t lab_task_overrides(const LabProject *p,const LabTask *t,const size_t k[LAB_TASK_VARIABLES],LabId *parameters,char (*expressions)[LAB_EXPR_CAP]);

/* ---- the state machine (docs/TASKS.md). One writer of the state: src/numerics/task_state.c ---- */
typedef enum {LAB_TASK_EVENT_EDIT,LAB_TASK_EVENT_RUN,LAB_TASK_EVENT_CLAIM,LAB_TASK_EVENT_ATTEMPT,LAB_TASK_EVENT_PROPOSE,LAB_TASK_EVENT_NO_SOLUTION,LAB_TASK_EVENT_CANCEL,LAB_TASK_EVENT_ACCEPT,LAB_TASK_EVENT_REJECT,LAB_TASK_EVENT_DELETE,LAB_TASK_EVENTS} LabTaskEvent;
/* LAB_OK when `event` is allowed in `state`; otherwise LAB_CONFLICT "INVALID_TASK_STATE: ...". A refused event changes nothing, wherever it comes from. The table has 7 x 10 pairs. */
LabResult lab_task_can(LabTaskState state,LabTaskEvent event);
/* The state a run is left in by an allowed event (the same table; the same state for an event that keeps it), or LAB_TASK_STATES for a refused one: for tests that hold an independent copy of the table. */
LabTaskState lab_task_next(LabTaskState state,LabTaskEvent event);
const char *lab_task_state_name(LabTaskState state);
const char *lab_task_event_name(LabTaskEvent event);
const char *lab_task_reason_name(LabTaskReason reason);
const char *lab_task_end_name(LabTaskEnd end);
const char *lab_task_engine_name(unsigned engine);
const char *lab_task_sense_name(unsigned sense);
bool lab_task_state_terminal(LabTaskState state);

/* ---- the journal: runs and attempts, owned by the editor (not by the project value: no snapshot, no draft, no job carries it) ---- */
size_t lab_task_run_count(const LabEditor *e);
const LabTaskRun *lab_task_run_at(const LabEditor *e,size_t index);
const LabTaskRun *lab_task_run(const LabEditor *e,LabId task);          /* NULL: the task has never left DRAFT */
LabTaskState lab_task_state(const LabEditor *e,LabId task);             /* DRAFT without a run */
size_t lab_task_attempt_count(const LabEditor *e,LabId task);
const LabTaskAttempt *lab_task_attempt(const LabEditor *e,LabId task,size_t index);
uint64_t lab_task_journal_serial(const LabEditor *e);                   /* counts the writes of the journal; never part of the revision, so no draft goes stale */
/* What "unsaved" and "something changed" must compare: the revision plus the writes of the journal. The window must use it where it compared the revision to decide whether the project is dirty
   (docs/PHASE24C_HANDOFF.md lists the places); a run of minutes lives only here until the project is saved. */
uint64_t lab_editor_content_serial(const LabEditor *e);
/* Phase 25A, time in the history of the tasks. Every event of a run is stamped by the CORE, with the system clock (seconds since the epoch, UTC), when it is written to the journal: start, each attempt, end, decision. The stamps
   of one run never decrease: an event is stamped with the later of the clock and the last stamp of its run (a clock that steps back leaves equal stamps, never an earlier one). The clock is replaceable for tests: NULL puts the
   system clock back. Times are persisted in the manifest (TASK_RUN, TASK_ATTEMPT; LAB 20); 0 means "not recorded". */
typedef double (*LabTaskClock)(void *user);
void lab_task_set_clock(LabEditor *e,LabTaskClock clock,void *user);
/* The latest stamp of the run of `task` (0: none). */
double lab_task_run_last_event(const LabEditor *e,LabId task);

/* The writers of the journal. Authoritative thread; in place on the live editor; each is one event of the state machine and returns INVALID_TASK_STATE when the table refuses it. */
typedef struct {
 LabTaskEvent event;                    /* LAB_TASK_EVENT_RUN (the local engine) or LAB_TASK_EVENT_CLAIM (an external agent) */
 const char *client,*provider,*model;   /* declared identity of the client; NULL for the local engine */
 uint64_t base_hash,requirements_hash;
 bool base_mass_known;double base_mass;
 unsigned points[LAB_TASK_VARIABLES];
} LabTaskStart;
LabResult lab_task_run_start(LabEditor *e,LabId task,const LabTaskStart *start);
LabResult lab_task_attempt_add(LabEditor *e,LabId task,const LabTaskAttempt *attempt);   /* the index is assigned; a search evaluation counts unless the attempt is the baseline */
typedef struct {
 LabTaskEvent event;                    /* LAB_TASK_EVENT_PROPOSE, LAB_TASK_EVENT_NO_SOLUTION or LAB_TASK_EVENT_CANCEL */
 LabTaskReason reason;LabTaskEnd end;
 bool monotone_violated;double seconds;
 bool has_proposal;LabId proposal_variant;unsigned proposal_attempt;unsigned proposal_index[LAB_TASK_VARIABLES];
 const char *summary,*note;
} LabTaskFinish;
LabResult lab_task_run_finish(LabEditor *e,LabId task,const LabTaskFinish *finish);
/* ACCEPT or REJECT of a proposal that is ready. This only moves the state; what accepting means for the model is lab_task_accept (task_engine.h). `variant` is the proposal variant when the
   caller had to recreate it (0: unchanged). */
LabResult lab_task_run_decide(LabEditor *e,LabId task,LabTaskEvent event,LabId variant);
/* Removes the run of a task whose TEMPLATE no longer exists (deleted, or its creation undone) and its attempts: the only way the journal gives room back, because a saved journal is loaded as it was. The event is
   `delete` of the state machine (refused while RUNNING); a task that still exists keeps its history. */
LabResult lab_task_run_purge(LabEditor *e,LabId task);
/* The journal is bounded so that a saved project always loads (the manifest has line and size limits): room for a run of `attempts` attempts. */
bool lab_task_journal_room(const LabEditor *e,unsigned attempts);
/* Reopening a project cannot continue a run that was in progress: every RUNNING run becomes CANCELLED (INTERRUPTED), by the state machine, once, at load. Returns how many. */
size_t lab_task_journal_recover(LabEditor *e);
#endif
