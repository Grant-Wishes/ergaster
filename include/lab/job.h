#ifndef LAB_JOB_H
#define LAB_JOB_H
#include "lab/core.h"
#include "lab/compute.h"
/* Phase 24B-E. Solves in a worker thread. Independent of the Engineering API and of its sessions (the native window uses it too); the API wraps it in src/agent/jobs.c.
   THE CONTRACT (docs/ASYNC_SOLVES.md has the reasons and the audit behind each line):
   * The authoritative thread - the one that owns the live editor, serves the socket and ticks the host - is the only thread that calls these functions to change anything: start, cancel,
     take, poll, destroy. `lab_job_status` only reads atomics and may be called from any thread.
   * lab_job_start clones the definition ON THE CALLING THREAD, before it returns. From then on the worker reads that snapshot and nothing else of the project: no editor, no session, no cache of
     the host, no environment variable (the memory budget is read once, on the calling thread, and handed over as a number). The calling thread may edit, undo, redo, save, load, start other
     jobs, destroy the editor: the job does not see it. A result carries the snapshot and its model hash, so whether it is STALE is decided at the moment somebody reads it, by comparing
     with the definition of the moment, never when the job ends. Since Phase 24D "compared" means the DEPENDENCY of the study or ladder the job solves (include/lab/dependency.h, `LabJobStatus.dependency`):
     an edit of something the study does not read does not stale it; the whole-model hash is kept for "has anything changed".
   * The worker publishes ONE immutable result, or none. Until the state is SUCCEEDED nothing of the result is visible; after it, lab_job_take transfers ownership exactly once.
   * Cancellation is cooperative: lab_job_cancel raises a flag, the solvers poll it at their own points (every iteration of a linear solve, every increment of a nonlinear path, between the stages
     of a solve, between the levels of a refinement study). The latency is the time to the next point, measured per phase in docs/ASYNC_SOLVES.md. A cancelled job publishes nothing and
     leaves nothing behind (the worker frees its own state; lab_jobs_destroy waits for it).
   * At most `max_running` workers exist at once; the others are QUEUED and start in order when a worker has been joined. A worker is never detached. If a thread cannot be created the job
     FAILS at once with LAB_OOM, synchronously, and holds nothing. Workers run with every signal blocked, so SIGTERM reaches the thread that polls the socket. */
typedef enum {LAB_JOB_STRUCTURAL,LAB_JOB_VERIFICATION,LAB_JOB_THERMAL_FEM,LAB_JOB_KINDS} LabJobKind;
typedef enum {LAB_JOB_QUEUED,LAB_JOB_RUNNING,LAB_JOB_SUCCEEDED,LAB_JOB_FAILED,LAB_JOB_CANCELLED} LabJobState;
/* The stage a worker is in, reported by the solvers through lab_progress_report. MESH, ASSEMBLE, SOLVE, RECOVER belong to one solve; LEVEL to a refinement study (done = levels finished, total = levels). */
typedef enum {LAB_PHASE_QUEUED,LAB_PHASE_START,LAB_PHASE_MESH,LAB_PHASE_ASSEMBLE,LAB_PHASE_SOLVE,LAB_PHASE_RECOVER,LAB_PHASE_LEVEL,LAB_PHASE_FINISH,LAB_PHASE_COUNT} LabProgressPhase;
const char *lab_job_kind_name(LabJobKind kind);
const char *lab_job_state_name(LabJobState state);
const char *lab_progress_phase_name(LabProgressPhase phase);
typedef struct {
 LabJobKind kind;
 LabId id;                 /* the structural study, the verification study or the thermal FEM study */
 LabComputeBackend backend;
 double timeout_seconds;   /* 0: none. Counted from the moment the worker starts; reaching it ends the job FAILED (not CANCELLED) with LAB_CANCELLED "deadline" */
 double memory_budget_bytes; /* 0: lab_structural_memory_budget() of the calling thread, read at start; frozen */
 unsigned step_budget;     /* verification: solves allowed; 0: 1000000 */
} LabJobRequest;
typedef struct {
 uint64_t id;LabJobKind kind;LabId target;LabJobState state;
 LabProgressPhase phase;double done,total;unsigned level,levels; /* where it is: a phase with done / total; of a refinement study, the level in progress (1-based, 0 before the first) of `levels` */
 double fraction;          /* 0..1, monotone, 1 only when the job has ended; a rough guide (a phase has no known length unless it says so) */
 double elapsed_seconds;   /* since the worker started; the total once it has ended */
 bool cancel_requested,deadline_exceeded;
 LabResult result;         /* meaningful once the state is FAILED or CANCELLED; SUCCEEDED carries LAB_OK */
 uint64_t revision,definition_hash;   /* of the snapshot the job runs on */
 uint64_t dependency;bool dependency_known;   /* Phase 24D: what the result of THIS job will depend on (include/lab/dependency.h): the job is stale when the study (or ladder) it solves has another dependency in the definition of the moment, not when anything else changed */
 unsigned polls;           /* how many times the solvers have asked whether to stop: a liveness signal, it moves while the worker is inside a long phase */
} LabJobStatus;
typedef struct LabJobs LabJobs;
LabJobs *lab_jobs_create(unsigned max_running);
/* Cancels every job, waits for every worker, frees every result that was not taken. Authoritative thread. */
void lab_jobs_destroy(LabJobs *jobs);
/* Snapshot of `project` now; the job is RUNNING on return when a worker slot was free, QUEUED otherwise; a thread that cannot be created is an error (LAB_OOM) and no job. */
LabResult lab_job_start(LabJobs *jobs,const LabProject *project,const LabJobRequest *request,uint64_t *id);
bool lab_job_status(LabJobs *jobs,uint64_t id,LabJobStatus *out);
LabResult lab_job_cancel(LabJobs *jobs,uint64_t id);     /* idempotent; a job that has ended is not touched */
/* Authoritative thread, from its loop or before each status: joins the workers that have ended and starts queued jobs in order. Returns the number of jobs that ended since the last call. */
unsigned lab_jobs_poll(LabJobs *jobs);
/* SUCCEEDED -> the result (LabStructuralResult*, LabVerificationResult* or LabThermalFemResult* by kind), exactly once; the caller owns it and the frozen definition inside it. */
LabResult lab_job_take(LabJobs *jobs,uint64_t id,void **result);
size_t lab_jobs_count(const LabJobs *jobs);
size_t lab_jobs_running(const LabJobs *jobs);
/* From inside a solver (any thread): report the stage. No effect on a thread that is not a job worker. */
void lab_progress_report(LabProgressPhase phase,double done,double total);
/* The loops that have no callback of their own (the factorizations) poll lab_stop_requested() of lab/stop.h; a worker installs this job's cancel / deadline test there at entry. */
/* Test instrumentation only: called on the worker thread at every progress report, before the report returns. A test blocks the worker here to force a real overlap with the authoritative thread. */
typedef void (*LabJobHook)(void *user,uint64_t job,LabProgressPhase phase);
void lab_job_set_hook(LabJobHook hook,void *user);
#endif
