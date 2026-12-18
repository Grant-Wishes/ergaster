#ifndef LAB_AGENT_INTERNAL_H
#define LAB_AGENT_INTERNAL_H
#include "lab/agent.h"
#include "lab/json.h"
#include "lab/experiment.h"
#include "records.h"
#include "lab/structural.h"
#include "lab/thermal_fem.h"
#include "lab/cfd.h"
#include "lab/job.h"
#include "lab/task_engine.h"
#include "lab/result_store.h"
#include <time.h>
#define AGENT_AUDIT_BYTES 4096
typedef struct {char tool[64],arguments[AGENT_AUDIT_BYTES],result[AGENT_AUDIT_BYTES];uint64_t before,after;double time;bool failed;} AgentAudit;
/* Phase 24A: the lifecycle of a session (docs/AGENT_SESSIONS.md). Only session_state.c writes `state`, `notice`, `reason`, `status` and `cancelled`. */
typedef enum {AGENT_READY,AGENT_RUNNING,AGENT_AWAITING_REVIEW,AGENT_APPLIED,AGENT_REJECTED,AGENT_CANCELLED,AGENT_ENDED,AGENT_STATE_COUNT} AgentState;
typedef enum {AGENT_NOTICE_NONE,AGENT_NOTICE_SIMULATION_FAILED,AGENT_NOTICE_DISCONNECTED} AgentNotice;
typedef enum {AGENT_EVENT_DRAFT_CREATE,AGENT_EVENT_EDIT,AGENT_EVENT_START,AGENT_EVENT_FINAL,AGENT_EVENT_COMMIT,AGENT_EVENT_DISCARD,AGENT_EVENT_CANCEL,AGENT_EVENT_END,AGENT_EVENT_SIMULATION_FAILED,AGENT_EVENT_DISCONNECTED,AGENT_EVENT_COUNT} AgentEvent;
/* Phase 24B-E: one asynchronous solve of a session. `result` is the session-local result ID once it is published; `variant` is the variant ID plus one (0: the session's own definition). */
#define LAB_AGENT_JOBS 8
typedef struct {uint64_t job;LabJobKind kind;LabId target;unsigned levels,result;LabId variant;bool settled,published,dropped;} AgentJob;
typedef struct {
 char token[33],provider[32],model[96],goal[1024],status[64],final[2048];
 LabEditor *draft,*base;uint64_t base_revision;
 uint64_t stale_draft,stale_live,synced_draft;   /* UI-4 4e: the draft and live revisions at which lab_agent_draft_follow last found the draft stale (not looked at again until one moves); the draft's revision when it last held nothing new (draft.create, the window's apply, a follow) */
 unsigned permissions,calls,max_calls,iterations,max_iterations,max_experiments,steps,max_steps;
 bool idle_timeout,provider_owned;
 double started,last_activity,timeout,call_deadline;LabComputeBackend compute_backend;
 AgentState state;AgentNotice notice;char reason[64];bool cancelled; /* derived from state; written by session_state.c only */
 AgentAudit *audit;size_t audit_count;
 LabVerificationResult *verification_runs[LAB_AGENT_RUNS];size_t verification_count,verification_levels;
 LabThermalFemResult *thermal_fem_runs[LAB_AGENT_RUNS];size_t thermal_fem_count;
 LabCfdCache *cfd_cache;
 LabCfd *fluid_runs[LAB_AGENT_RUNS];size_t fluid_count;
 LabStructuralResult *structural_runs[LAB_AGENT_RUNS];size_t structural_count;LabFemCache *fem_cache;LabStructuralWorkspace *structural_workspace;
 AgentJob jobs[LAB_AGENT_JOBS];size_t job_count;unsigned pending_jobs,pending_levels;   /* running solves reserve an experiment (a refinement study: its levels) until they end */
 LabSimulationInstance *simulation;unsigned pending_steps;
 LabExperiment *runs[LAB_AGENT_RUNS];unsigned run_pending[LAB_AGENT_RUNS],run_stride[LAB_AGENT_RUNS];LabResult run_result[LAB_AGENT_RUNS];size_t run_count;
} AgentSession;
/* Phase 24C: an external agent's claim on a task (the frozen context of its run and the identity it declared). */
typedef struct {LabId task;LabTaskClaim claim;double started;bool active;char client[LAB_TASK_CLIENT];} AgentClaim;
/* NULL for a private host. Only the local UI may approve an edit in Ask mode. */
bool lab_agent_local_request(LabAgentHost *host,const char *request,char *response,size_t capacity);
struct LabAgentHost {const bool *window_auto_apply;LabAgentLimits limits;LabJobs *jobs;LabEditor *live;unsigned permissions;char save_directory[512];AgentSession sessions[LAB_AGENT_SESSIONS];size_t count,newest;uint64_t session_serial,saved_revision,save_serial;LabTaskRunner *task_runner;LabId task_runner_task;bool external_runner;AgentClaim claims[LAB_TASK_LIMIT];};
static inline bool agent_window_ask(const LabAgentHost *h){return h->window_auto_apply&&!*h->window_auto_apply;}
/* every experiment of the session, finished or running */
#define AGENT_EXPERIMENTS(s) ((s)->run_count+(s)->structural_count+(s)->fluid_count+(s)->thermal_fem_count+(s)->verification_levels+(s)->pending_jobs+(s)->pending_levels)
double lab_agent_now(void);
static inline bool agent_expired(const AgentSession *s,double now){
 return now-(s->idle_timeout?s->last_activity:s->started)>s->timeout;
}
size_t agent_free_slots(const LabAgentHost *h);
void agent_session_init(AgentSession *s);
/* LAB_OK when `event` is allowed in the current state; otherwise LAB_CONFLICT "INVALID_SESSION_STATE: ...". agent_session_move checks and applies in one step; a refused event changes nothing. */
LabResult agent_session_can(const AgentSession *s,AgentEvent event);
LabResult agent_session_move(AgentSession *s,AgentEvent event,const char *reason);
const char *agent_state_name(AgentState state);
bool agent_state_terminal(AgentState state);
/* Cooperative per-call deadline (timeout_s): zero when absent. Solvers poll it through the cancel callback, so the host survives. */
LabResult lab_agent_call_deadline(const LabJson *j,unsigned args,AgentSession *s,bool *armed);
LabResult lab_agent_structural(LabAgentHost *h,AgentSession *s,const LabProject *p,const char *name,const LabJson *j,unsigned a,LabJsonWriter *w);
void lab_agent_fluid_source(LabJsonWriter *w,const LabFluidTransferEvidence *e);
LabResult lab_agent_fluid(LabAgentHost *h,AgentSession *s,const LabProject *p,const char *name,const LabJson *j,unsigned a,LabJsonWriter *w);
LabResult lab_agent_jobs(LabAgentHost *h,AgentSession *s,const LabProject *p,const char *name,const LabJson *j,unsigned args,LabJsonWriter *w);
void lab_agent_jobs_tick(LabAgentHost *h);
void lab_agent_jobs_cancel(LabAgentHost *h,AgentSession *s);
LabResult lab_agent_requirement(LabAgentHost *h,AgentSession *s,const LabProject *p,const char *name,const LabJson *j,unsigned args,LabJsonWriter *w);
LabResult lab_agent_task(LabAgentHost *h,AgentSession *s,const LabProject *p,const char *name,const LabJson *j,unsigned args,LabJsonWriter *w);
/* Phase 24D: the results of the project (result.*, project.unsaved) and the copy of a session's current results into the project at draft.commit */
LabResult lab_agent_results(LabAgentHost *h,AgentSession *s,const LabProject *p,const char *name,const LabJson *j,unsigned args,LabJsonWriter *w);
size_t lab_agent_keep_session_results(LabAgentHost *h,AgentSession *s);
/* Phase 24D-E: what the results held by sessions and by the project occupy in memory, against the budget of the host. The gate is called before an experiment starts: when what is held already reaches the
   budget the experiment is refused with RESOURCE_BUDGET and the message says what holds the memory and how to give it back. */
double lab_agent_retained_bytes(const AgentSession *s);
double lab_agent_host_retained_bytes(const LabAgentHost *h);
LabResult lab_agent_resource_gate(const LabAgentHost *h,LabId id);
LabResult lab_agent_resources(LabAgentHost *h,AgentSession *s,const char *name,const LabJson *j,unsigned args,LabJsonWriter *w);
/* Phase 24D-D: the idealization of a study and what a study assumes */
LabResult lab_agent_material_library(LabEditor *editor,const char *name,const LabJson *j,unsigned args,LabJsonWriter *w);
LabResult lab_agent_assumptions(LabAgentHost *h,AgentSession *s,const LabProject *p,const char *name,const LabJson *j,unsigned args,LabJsonWriter *w);
void lab_agent_study_idealization(LabJsonWriter *w,const LabProject *p,LabId study);
struct LabUnsaved;
void lab_agent_unsaved_json(LabJsonWriter *w,const LabEditor *live);
void lab_agent_task_write(LabJsonWriter *w,const LabProject *p,const LabTask *t);   /* the definition of a task as JSON (draft.diff, task.set, task.inspect) */
void lab_agent_tasks_tick(LabAgentHost *h);
void lab_agent_tasks_close(LabAgentHost *h);
LabResult lab_agent_thermal_fem(LabAgentHost *h,AgentSession *s,const LabProject *p,const char *name,const LabJson *j,unsigned args,LabJsonWriter *w);
LabResult lab_agent_verification(LabAgentHost *h,AgentSession *s,const LabProject *p,const char *name,const LabJson *j,unsigned args,LabJsonWriter *w);
bool lab_agent_compute_cancel(void *user);
LabResult lab_agent_compute_backend(const AgentSession *s,const LabJson *j,unsigned args,LabComputeBackend *out);
void lab_agent_spd_evidence(LabJsonWriter *writer,const LabSpdEvidence *evidence);
void lab_agent_compute_metadata(LabJsonWriter *w,const LabComputeStats *stats);
LabResult lab_agent_compute(AgentSession *s,const char *name,const LabJson *j,unsigned args,LabJsonWriter *w);
void lab_agent_redact(char *text);
void lab_agent_diff(LabJsonWriter *w,const AgentSession *s);
void lab_agent_diff_page(LabJsonWriter *w,const AgentSession *s,unsigned offset,unsigned limit);
#endif
