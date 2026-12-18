#ifndef LAB_TASK_TYPES_H
#define LAB_TASK_TYPES_H
/* Phase 24C. The persistent records of the Assistant's tasks (LAB 18). A TASK is something the person delegates: an objective, the decision variables with their range, their minimal significant
   step and the direction in which the requirements are easier to meet, the requirements (24B) that must hold, a budget, and who may run it. Running it produces a JOURNAL: one RUN per task and one
   ATTEMPT per evaluated point. The two travel differently (docs/TASKS.md, "undo, drafts and the journal"):
     * the TASK (LabTask) is a table of the project: edited by Command Core commands, undoable, in the history, excluded from the model hash. It is a template: a run copies it;
     * the JOURNAL (LabTaskRun, LabTaskAttempt) belongs to the EDITOR, not to the project value: it is not cloned into snapshots, drafts or jobs, never undone, never in the history, never
       changes the revision (so no draft goes stale because a task is running). A run is self-describing: it carries a frozen copy of the task, the hash of the requirements it was judged
       against and the model hash it started from, so editing, deleting or undoing the template or a requirement afterwards cannot change what the run means; the run becomes STALE instead.
   Attempts have no ID: an attempt is (task, index). The journal is persisted in the manifest after the project records and is part of no hash. */
#define LAB_TASK_VERSION 1
#define LAB_TASK_VARIABLES 3
#define LAB_TASK_VARIABLE_PARAMETERS 4   /* parameters driven together by one variable: "the wall" is tw and tf */
#define LAB_TASK_REQUIREMENTS 8
#define LAB_TASK_LIMIT 16                /* templates in a project */
#define LAB_TASK_RUNS 64                 /* runs in a journal */
#define LAB_TASK_JOURNAL_ATTEMPTS 2048   /* attempts in a journal: with their result lines the manifest stays far below its 100000-line / 32 MiB limits */
#define LAB_TASK_MAX_EVALUATIONS 256     /* evaluations (grid points) of one run; the baseline attempt is one more */
#define LAB_TASK_ATTEMPTS (LAB_TASK_MAX_EVALUATIONS+1)
#define LAB_TASK_POINTS 4096             /* grid points per variable */
enum {LAB_TASK_REACH,LAB_TASK_MINIMIZE,LAB_TASK_MAXIMIZE};              /* sense: reach the requirements with the least change, or minimize / maximize the objective */
enum {LAB_TASK_OBJECTIVE_MASS,LAB_TASK_OBJECTIVE_VARIABLE};            /* target of MINIMIZE / MAXIMIZE: the mass of every Part (exact, no solve), or the value of one decision variable */
enum {LAB_TASK_ENGINE_LOCAL,LAB_TASK_ENGINE_EXTERNAL};                 /* the deterministic engine of the core, or an agent that claims the task through the API */
enum {LAB_TASK_SAFER_UP,LAB_TASK_SAFER_DOWN};                          /* the direction in which the requirements are easier to meet, stated by the person: a thicker wall is safer */
/* One decision variable: the parameters it drives (all take the same value; same kind: length / angle / scalar), the range [lo, hi] and the minimal significant step, in SI (m, rad, 1). The
   search space is the grid lo + k * step, k = 0 .. points-1 with points = (hi - lo) / step + 1, an integer (the range must hold a whole number of steps), at most LAB_TASK_POINTS: every
   candidate respects the step. `safer` is the assumption the search relies on, written in every summary; it is never inferred. */
typedef struct {unsigned count,safer;LabId parameter[LAB_TASK_VARIABLE_PARAMETERS];double lo,hi,step;} LabTaskVariable;
typedef struct {
 LabId id;unsigned version,sense,target,objective_variable,engine;
 unsigned variable_count,requirement_count,max_evaluations;
 LabTaskVariable variable[LAB_TASK_VARIABLES];
 LabId requirement[LAB_TASK_REQUIREMENTS];     /* the constraints: LabRequirement IDs; an attempt is admissible only when every one of them MEETS */
 double max_seconds;                           /* wall-clock budget of the run, 0: none */
 char name[96];
} LabTask;

typedef enum {LAB_TASK_DRAFT,LAB_TASK_RUNNING,LAB_TASK_PROPOSAL_READY,LAB_TASK_NO_SOLUTION,LAB_TASK_CANCELLED,LAB_TASK_ACCEPTED,LAB_TASK_REJECTED,LAB_TASK_STATES} LabTaskState;
/* Why a run ended, stable codes (the text is generated). */
typedef enum {
 LAB_TASK_REASON_NONE,
 LAB_TASK_SEARCH_COMPLETE,       /* the search finished by itself (an optimum, a bracket, a frontier or a local optimum: `end` says which) */
 LAB_TASK_BUDGET_EXHAUSTED,      /* the evaluation budget ended the run */
 LAB_TASK_TIME_EXHAUSTED,        /* the time budget ended the run */
 LAB_TASK_NO_ADMISSIBLE_POINT,   /* every point that was needed was judged and none meets every requirement */
 LAB_TASK_NOT_DETERMINABLE,      /* none meets every requirement and some could not be judged (evidence insufficient, solve failed) */
 LAB_TASK_CANCELLED_BY_USER,
 LAB_TASK_INTERRUPTED,           /* the project was reopened while the run was in progress */
 LAB_TASK_CLIENT_CLOSED,         /* an external agent finished without a proposal */
 LAB_TASK_BASELINE_ADMISSIBLE,   /* the current design already meets every requirement and nothing better is asked: nothing to change */
 LAB_TASK_REASONS
} LabTaskReason;
/* How the search ended (LabSearchStatus of task_search.h, kept here so that the record does not depend on the header of the policy). */
typedef enum {LAB_TASK_END_NONE,LAB_TASK_END_OPTIMUM,LAB_TASK_END_BRACKETED,LAB_TASK_END_FRONTIER,LAB_TASK_END_LOCAL,LAB_TASK_ENDS} LabTaskEnd;
#define LAB_TASK_CLIENT 96
#define LAB_TASK_SUMMARY 1400
typedef struct {
 LabTask definition;                      /* the frozen copy of the template this run executes; definition.id is the template's ID */
 uint64_t base_hash,requirements_hash;    /* the model hash and the hash of the requirements (their records) the run was judged against; the run is stale when either moved on */
 unsigned state,reason,end,engine;
 char client[LAB_TASK_CLIENT];            /* EXTERNAL: the identity the client declared; LOCAL: "local-deterministic-v1". Never verified: it is what the client said. */
 char session_provider[32],session_model[96];   /* the provider and model the session of the claim declared */
 unsigned evaluations,attempts;           /* grid points evaluated by the search; rows of the journal (the baseline attempt is a row but not an evaluation of the search) */
 unsigned points[LAB_TASK_VARIABLES];     /* grid points per variable, frozen with the definition */
 bool monotone_violated;                  /* a point that failed is at least as safe as one that met: the assumption `safer` does not hold for this problem */
 double seconds;                          /* compute time of the run, informative */
 bool base_mass_known;double base_mass;   /* kg, every Part, of the definition at the start */
 bool has_proposal;LabId proposal_variant;unsigned proposal_attempt;unsigned proposal_index[LAB_TASK_VARIABLES];   /* grid indices: the source of truth; the variant is recreated at accept when it was undone */
 double started_at,finished_at,decided_at;  /* Phase 25A: seconds since the epoch (UTC) of the events of the run - start (run or claim), end (proposal, no solution or cancel; for an interrupted run, the moment the project
                                               was reopened), decision (accept or reject). 0: not recorded (a run of an older project, or an event that has not happened). Never decreasing along the run: docs/TASKS.md, "time" */
 char summary[LAB_TASK_SUMMARY];          /* generated by the core from the recorded attempts, never from more than their scope */
 char note[200];                          /* what ended the run, in words */
} LabTaskRun;

typedef struct {
 LabId requirement;unsigned quantity,sense,verdict,why,confidence;
 bool has_value,has_band,margin_ok,margin_difference;
 double value,band,limit,margin,margin_low;         /* SI; the governing case of the requirement */
 unsigned verified_scope,not_verified_scope;        /* bit sets of LabScopeCode */
 char why_text[120];
} LabTaskResult;
typedef struct {
 LabId task;unsigned index;
 bool baseline,admissible,failed;                   /* baseline: the current design as it stands (it can be off the grid); failed: a solve of the attempt failed */
 unsigned grid[LAB_TASK_VARIABLES];                 /* grid indices (not meaningful for an off-grid baseline) */
 double value[LAB_TASK_VARIABLES];                  /* SI */
 double at;                                         /* Phase 25A: seconds since the epoch (UTC) at which the attempt was recorded; never earlier than the event before it in the run */
 bool has_objective;double objective;               /* the quantity the task optimizes, in its own unit (kg, or the variable's SI value) */
 bool mass_known;double mass;                       /* kg of every Part, always recorded */
 unsigned count;LabTaskResult result[LAB_TASK_REQUIREMENTS];
 char reason[200];                                  /* "discarded: ...", "admissible: ..." */
} LabTaskAttempt;
#endif
