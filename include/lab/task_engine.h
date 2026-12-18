#ifndef LAB_TASK_ENGINE_H
#define LAB_TASK_ENGINE_H
#include "lab/task.h"
#include "lab/requirement.h"
#include "lab/job.h"
#include "lab/compute.h"
/* Phase 24C. The deterministic engine of the core, the evaluation of one point, and what a proposal means for the model. No language model, no network, no process: a task is run by a search
   policy (task_search.h) that asks for points, and by an evaluator that turns a point into the verdict of every requirement. Specification and reasoning: docs/TASK_ENGINE.md.

   THE CONTEXT. A run freezes what it judges against: a clone of the project as it stood, the requirements (records), their hash, the model hash, the task. Every point is materialized from that clone,
   every verdict is computed by lab_requirement_evaluate against the frozen requirements, on results whose definition hash is exactly the hash of the materialized point (a result of another
   definition is stale, never used). Nothing is read from a draft, a session or the live project again: editing, undoing or deleting what the run was started from changes nothing about what the
   run means, and makes it STALE at read time (lab_task_run_stale). The local engine and the bridge for external agents both judge through this one object, so "admissible" has one definition:
   every requirement of the task MEETS, in the governing case. UNDETERMINED, FAILS, NOT_EVALUATED, a failed solve and a cancelled one are never admissible. */
typedef struct LabTaskContext LabTaskContext;
/* Freezes the task `task` of the live editor. Checks everything that can be checked before spending a solve: the template (lab_task_check), that the definition evaluates, that the mass can be
   computed when the objective needs it, that the project has room for the proposal (1 variant, 2 to promote it), that the journal has room. LAB_OK or the reason. */
LabResult lab_task_context_create(const LabEditor *live,LabId task,LabTaskContext **out);
void lab_task_context_destroy(LabTaskContext *context);
const LabTask *lab_task_context_task(const LabTaskContext *context);
const LabProject *lab_task_context_base(const LabTaskContext *context);
uint64_t lab_task_context_base_hash(const LabTaskContext *context);
uint64_t lab_task_context_requirements_hash(const LabTaskContext *context);
bool lab_task_context_base_mass(const LabTaskContext *context,double *mass);
void lab_task_context_points(const LabTaskContext *context,unsigned points[LAB_TASK_VARIABLES]);
/* The hash of a requirements list: what a run was judged against. The same function hashes the live records at read time. */
uint64_t lab_requirements_hash(const LabRequirement *requirements,size_t count);
/* The definition of a grid point (k = NULL: the baseline itself, unchanged) and its model hash: the hash a result must carry to be used for this point. */
LabResult lab_task_context_materialize(const LabTaskContext *context,const size_t *k,LabProject *out);
LabResult lab_task_context_point_hash(const LabTaskContext *context,const size_t *k,uint64_t *hash);
/* The current design in grid coordinates (the REACH base): (value - lo) / step of the first parameter of each variable; and whether every variable of the baseline is on the grid. */
void lab_task_context_base_coordinates(const LabTaskContext *context,double coordinates[LAB_TASK_VARIABLES],size_t grid[LAB_TASK_VARIABLES],bool *on_grid);

/* The mass (kg) of the Parts that own the variables at a grid point (k NULL: the baseline): the objective "mass" and the report of mass changes. false when it cannot be computed. */
bool lab_task_context_mass(const LabTaskContext *context,const size_t *k,double *mass);

/* What the solves of one point are, in the order of the task's requirements: for each requirement case the verification study that carries its evidence (the same study is listed once). */
typedef struct {LabJobKind kind;LabId id;} LabTaskNeed;
size_t lab_task_context_needs(const LabTaskContext *context,LabTaskNeed *needs,size_t capacity);
/* The verdicts of one point, one outcome per requirement of the task, from the results that `lookup` supplies (the lookup receives (study, evidence) like the one of requirement.h and must return only
   results whose definition hash is the hash of the point). `project` is the materialized point. */
LabResult lab_task_context_judge(const LabTaskContext *context,const LabProject *project,LabRequirementLookup lookup,void *user,LabRequirementOutcome outcomes[LAB_TASK_REQUIREMENTS]);
/* The attempt record of a point from its outcomes (or from a failure: `failure` non-empty, outcomes ignored): admissibility, objective, mass, the reason in words. `k` NULL: the baseline. */
LabResult lab_task_context_attempt(const LabTaskContext *context,const size_t *k,const LabProject *project,const LabRequirementOutcome *outcomes,const char *failure,LabTaskAttempt *out);

/* ---- the evaluator: a point in, verdicts out. The default one runs the verification ladders as jobs; tests substitute an analytic one, and the policy cannot tell the difference ---- */
typedef struct {
 /* begin the evaluation of a point (k NULL: the baseline); `seconds_left` is the time budget that remains (0: none). LAB_OK and a handle, or the reason it cannot start. */
 LabResult (*begin)(void *user,const LabTaskContext *context,const size_t *k,double seconds_left,void **handle);
 /* true when the evaluation has ended: `outcomes` (one per requirement) when `failure` is empty, otherwise `failure` says what went wrong; `cancelled` when it was cancelled. */
 bool (*poll)(void *user,void *handle,LabRequirementOutcome outcomes[LAB_TASK_REQUIREMENTS],char *failure,size_t capacity,bool *cancelled);
 void (*cancel)(void *user,void *handle);        /* cooperative; poll keeps being called until it ends */
 void (*end)(void *user,void *handle);           /* release (after poll said it ended, or at destroy) */
 /* Phase 25A, optional: after `poll` said it ended with verdicts, hand over the verification results the evaluation holds (LabVerificationResult *; up to `capacity`). Ownership passes to the runner, which
    keeps those of the baseline and of the admissible points and gives them to the result store of the project when the run ends (the proposed variant then has its results without a solve). NULL: nothing is kept. */
 size_t (*detach)(void *user,void *handle,void **results,size_t capacity);
 void *user;
} LabTaskEvaluator;
/* The default evaluator: one job per distinct verification study of the point, on `jobs` (owned by the caller, at least `parallel` workers), each job on a snapshot of the materialized point. */
typedef struct {LabJobs *jobs;LabComputeBackend backend;double memory_budget_bytes;} LabTaskJobEvaluatorOptions;
LabTaskEvaluator lab_task_job_evaluator(const LabTaskJobEvaluatorOptions *options);   /* user = a heap object: lab_task_job_evaluator_release */
void lab_task_job_evaluator_release(LabTaskEvaluator *evaluator);

/* ---- the runner: the engine as a stepper, non-blocking, on the authoritative thread ---- */
typedef struct LabTaskRunner LabTaskRunner;
typedef struct {
 unsigned parallel;                 /* workers of the job evaluator, 1..4 (default 1) */
 LabComputeBackend backend;         /* CPU by default: the determinism gates fix it */
 double memory_budget_bytes;        /* 0: the automatic budget */
 const LabTaskEvaluator *evaluator; /* NULL: the job evaluator; otherwise used as it is (not freed) */
} LabTaskRunnerOptions;
/* Freezes the task, records the start in the journal (event RUN) and returns the runner; no solve has started yet. */
LabResult lab_task_runner_start(LabEditor *live,LabId task,const LabTaskRunnerOptions *options,LabTaskRunner **out);
typedef struct {
 bool done;LabTaskState state;                 /* DONE: the run reached a terminal or PROPOSAL_READY state */
 unsigned evaluations,attempts;bool evaluating;size_t at[LAB_TASK_VARIABLES];bool at_baseline;   /* where it is: the point being evaluated */
 double seconds;
} LabTaskProgress;
/* Advance: collects a finished evaluation, records its attempt, asks the policy for the next point, starts it; when the policy is finished (or the budget, the time, a cancel) ends the run: writes the
   summary, creates the proposal variant, moves the state. Returns without waiting. */
LabTaskProgress lab_task_runner_step(LabTaskRunner *runner);
/* Cooperative: the evaluation in progress is cancelled and DROPPED (no attempt), the run ends CANCELLED; the attempts recorded before are exactly a prefix of the attempts of a run that was not cancelled. */
/* For the rest of this run, record the evidence and proposal only. No project variant or stored results. */
void lab_task_runner_journal_only(LabTaskRunner *runner);
void lab_task_runner_cancel(LabTaskRunner *runner);
bool lab_task_runner_done(const LabTaskRunner *runner);
/* Cancels what is running (CANCELLED, reason CANCELLED_BY_USER) when the run is not over, waits for the evaluation to stop, frees everything. */
void lab_task_runner_destroy(LabTaskRunner *runner);
/* Blocking helper for tests and tools: steps until done (polling every millisecond). */
LabTaskProgress lab_task_runner_run(LabTaskRunner *runner);

/* ---- the bridge: an external agent claims a task and reports its attempts through the same context ---- */
typedef struct {
 LabTaskContext *context;
 bool journal_only; /* defer variant creation to Accept, including proposals at budget expiry */
} LabTaskClaim;
/* Claim: freezes the task, records the start (event CLAIM) with the declared identity. The caller keeps `claim->context` for the attempts and releases it with lab_task_claim_release. */
LabResult lab_task_claim_start(LabEditor *live,LabId task,const char *client,const char *provider,const char *model,LabTaskClaim *claim);
void lab_task_claim_release(LabTaskClaim *claim);
/* Record the attempt at grid indices `k` (NULL: the baseline) judged from the results `lookup` supplies for the point's definition. The core judges; the client supplies results, never a verdict.
   Refused when nothing can be judged (every requirement NOT_EVALUATED), when `k` is outside the grid, or when the budget is used up. */
LabResult lab_task_claim_attempt(LabEditor *live,LabId task,LabTaskClaim *claim,const size_t *k,LabRequirementLookup lookup,void *user,LabTaskAttempt *recorded);
/* End an external run: PROPOSE an admissible attempt (creating the variant, or linking `variant`, which the caller has checked against the attempt), or NO_SOLUTION or CANCEL (client closed). Also what the budget or the time does when the client has gone. */
LabResult lab_task_claim_finish(LabEditor *live,LabId task,LabTaskClaim *claim,bool propose,unsigned attempt,LabId variant,LabTaskReason reason,const char *note);

/* The budget of an external run is the core's, not the client's: when the evaluations are used up or the time has passed (`elapsed`: seconds since the claim) the run ends by itself, proposing the best
   admissible attempt or saying there is none. `ended` tells whether it did. */
LabResult lab_task_claim_expire(LabEditor *live,LabId task,LabTaskClaim *claim,double elapsed,bool *ended);

/* ---- what a proposal means for the model ---- */
/* The proposal of a finished run as a project variant (created by the engine at the end of the run, one ordinary undoable command). Returns the variant ID, or 0 and the reason in `message`. */
LabId lab_task_create_proposal_variant(LabEditor *live,const LabTaskRun *run,unsigned attempt,char *message,size_t capacity);
/* Is the run still about the project that is on screen? false with the reason when the model hash or one of the requirements has moved on since the run started. */
bool lab_task_run_stale(const LabEditor *e,const LabTaskRun *run,char *reason,size_t capacity);
/* Does the baseline of the project hold the values of the proposal (derived from the expressions of the parameters of the task, not from the hash)? */
bool lab_task_proposal_in_baseline(const LabEditor *e,const LabTaskRun *run);
/* ACCEPT: refused when the run is stale, when no proposal is ready, or when the variant was edited; ONE Command Core transaction (the variant is recreated when it was undone, then promoted; the
   former baseline stays as a variant), then the state moves. A proposal that changes nothing only moves the state. REJECT: the state moves; the variant stays in the project, archived: the person deletes it. */
LabResult lab_task_accept(LabEditor *e,LabId task);
LabResult lab_task_reject(LabEditor *e,LabId task);
/* The summary of a run in words, generated from the recorded attempts and never from more than their scope. Used when the run ends; exported for the bridge and the tests. */
void lab_task_summary(const LabEditor *e,LabId task,const LabTaskFinish *finish,char *out,size_t capacity);
#endif
