# Tasks: what the Assistant is asked to do, and what it did

Phase 24C. A **task** is something a person delegates to the Assistant: *find the thinnest wall of the Box with a buckling factor of at least 3 in every load case*. It is a structured record of the
project, not a prompt, and it can be run by different engines:

1. the **deterministic engine of the core** (no model, no network, no process): this phase;
2. an **external agent** that takes the task over through the Engineering API v2 and works with the sessions and drafts of Phase 24A (the bridge): this phase;
3. a language model, local or remote, as one more kind of external agent: not in this phase.

Ergaster stays fully usable without any of them. Nothing in the core opens a socket or starts a process on behalf of a task (`tests/test_task_agent.py` checks the sources).
What the engine does is described in [TASK_ENGINE.md](TASK_ENGINE.md); the tools in [AGENT_API.md](AGENT_API.md); what the interface builder needs in [PHASE24C_HANDOFF.md](PHASE24C_HANDOFF.md).

## The record

`LabTask` (`include/lab/task_types.h`), a table of the project, edited by Command Core commands (`LAB_SET_TASK`, `LAB_DELETE_TASK`), undoable, excluded from the model hash:

| field | meaning |
|---|---|
| `name` | readable name, unique |
| `sense`, `target`, `objective_variable` | `REACH` (meet the requirements with the least change from the current design), or `MINIMIZE` / `MAXIMIZE` the **mass** of the Parts that own the variables (exact: the evaluated solids and the declared density, no solve) or the value of one **variable** |
| `variable[1..3]` | a decision variable: the parameters it drives (up to four, all take the same value: "the wall" is `tw` and `tf`), the range `lo`..`hi`, the **minimal significant step**, and `safer` |
| `requirement[1..8]` | the constraints: Phase 24B requirements. A task is admissible only where every one of them MEETS |
| `max_evaluations`, `max_seconds` | the budget: grid points evaluated (1..256), wall-clock seconds (0: none) |
| `engine` | `LOCAL` (the engine of the core) or `EXTERNAL` (an agent claims it) |

**The grid.** The search space is `lo + k * step`, `k = 0 .. N-1`, `N = (hi - lo) / step + 1`, an integer between 2 and 4096 (a range that does not hold a whole number of steps is refused). Every candidate is
a grid point, so "respect the minimal significant step" is a property of the construction, and an exhaustive scan is just all the grid points. The step is what the person says is significant: the
evidence band of a buckling study of the Box is ±1.5 % of the factor, i.e. ±0.007 mm of wall; the demo uses 0.02 mm.

**`safer` is declared, never inferred.** It is the direction in which the requirements are easier to meet (a thicker wall is safer; a shorter cantilever is lighter *and* safer, so it cannot be read from the
objective). The search assumes the requirements are monotone in that direction; every summary says so, and the engine reports when the evidence contradicts it (`monotone_violated`).

**Every non-mass requirement must link the verification study that carries its evidence.** One solve is never a verdict (Phase 24B: `UNDETERMINED`, whatever the value), so a task over such a requirement
could not find an admissible point: it is refused when it is set, with the reason, rather than burning its budget.

References are checked when the task is set and when it starts. Like a variant, a stored task may point at something that was deleted later; that is reported when it is run, it never blocks an edit of the model.

Limits: 16 tasks per project, 3 variables, 4 parameters per variable, 8 requirements.

## The run, the attempts, the journal

Running a task produces a **journal**: one **run** per task and one **attempt** per evaluated point (`LabTaskRun`, `LabTaskAttempt`).

A run records: the engine (`local`, or `external` and the identity the client **declared**, unverified), the evaluations used, a **frozen copy of the task**, the **model hash** and the **hash of the requirements**
it was judged against, why it ended, how the search ended, the summary in words, and the proposal. An attempt records the values of the variables, the **verdict of every requirement** (verdict, why, a sentence,
confidence, the value with its band, the limit, the margin, the **scope**: what was verified and what was not), the objective, the mass, whether it is admissible, and **the reason in words**
("discarded: Buckling factor at least 3, lateral tip load not met (even the optimistic end 2.9 violates the limit 3)").

### Time in the history (Phase 25A)

The core stamps every event it writes into the journal with the system clock: the start of a run (`started_at`; for an external agent, the claim), each attempt (`at`), the end of the run (`finished_at`) and the decision
(`decided_at`: accept or reject). Rules:

* An event is stamped with the **later of the clock and the latest stamp of its run**: along a run the stamps never decrease, whatever the clock does (a clock that steps back leaves equal stamps, never an earlier one).
  A clock that gives nothing usable leaves 0, which reads "not recorded"; the API then reports `null`. The time of a run that was in progress at the save and is closed at load as `INTERRUPTED` is the load.
* The times are **metadata of the journal**: they do not enter the model hash, the hash of the requirements or any snapshot, and they never move the revision. They are persisted (LAB 20, [PROJECT_FORMAT.md](PROJECT_FORMAT.md))
  to the last bit, and the loader refuses a manifest whose times go backwards. The API gives `times: {started, finished, decided}` for a run and `at` for an attempt, each as `{epoch_s, utc}` (ISO 8601, UTC).
* `lab_task_set_clock(editor, clock, user)` replaces the clock of an editor (the tests give it a fixed one, so that two runs of the same task produce the same manifest text; the engine and its determinism do not read the clock).
* A window shows "when" from these times; it should never compute them: the sequence of attempts and their elapsed times are in the record.

### The proposal has its results (Phase 25A)

An external `task.run` in Ask records the attempt evidence in the journal and skips the publication
of results described below. A run started locally by the person uses the usual result store.

The engine keeps the verification results of the baseline and of every admissible point it evaluates (at most eight sets: the baseline and the admissible points with the best value of the objective the search minimizes) until the run ends. When the run proposes a variant, the results of the
attempt that generated it, and those of the baseline, go to the **result store of the project** ([RESULT_STORE.md](RESULT_STORE.md)) with the **same rule as every result** (`lab_results_keep_verification`): a copy that is
accepted only if it is a function of the definition it is kept for and is current for the baseline or for the variant by the 24D dependency (the variant of the proposal is the baseline with the overrides of the attempt, by the one
function that builds both). Consequences: the proposed variant can be compared with the baseline, requirement by requirement, **without solving again** (`requirement.evaluate` with the variant); editing anything the dependency covers makes
them not current like any other result; and a run that was cancelled, or whose evaluation failed or timed out, stores nothing. What is **not** done: the attempts of an external agent (the bridge) are not stored, because their results
belong to the agent's session until it commits them; the producer attributes of the results (mesher, solver, model) are not compared with those of the run; and past eight admissible points the sets with the worst objective are dropped. The proposal is the best admissible point of the search, so its set is among the kept ones; if it were not, it is simply not stored, and the note of the run says how many results were stored.

### Undo, drafts and the journal

A run writes many records over minutes, possibly while the person edits and while an agent holds a draft. The rules that follow are the result of reviewing that situation (the alternatives that were rejected are at the end).

* The **template** is an ordinary table of the project: undoable, in the history, bumps the revision. A task that has left DRAFT cannot be edited (the API refuses with `INVALID_TASK_STATE`; to run it again,
  copy it: `task.clone`).
* The **journal belongs to the editor**, not to the project value (`LabTaskJournal` in the `LabEditor`). It is not cloned into snapshots, drafts or jobs, never enters the history, **never changes the revision**,
  and is not part of any hash. A draft opened before a run, or while it runs, is not made stale by the attempts. Undo, redo, rollback and the publication of a draft do not touch it.
* A run is **self-describing**: it holds the frozen task, the hash of the model it started from and the hash of its requirements. Editing, deleting or undoing the template or a requirement afterwards changes nothing
  about what the run means; the run becomes **stale** at read time (`stale: true` with the reason) instead. Editing the model back makes it valid again, like every result of Phase 24B.
* The journal is **persisted** in the manifest (since LAB 18; LAB 19 adds the index of the results of the project after it, [RESULT_STORE.md](RESULT_STORE.md)): `TASK`, then `TASK_RUN_DEFINITION`, `TASK_RUN`, `TASK_RUN_TEXT`, `TASK_ATTEMPT`, `TASK_RESULT`), after the project records. It is bounded so that a saved project
  always loads: 64 runs, 2048 attempts (at most 257 per run) and the manifest limits are never reached; a run that would not fit is refused at the start with the reason. A run outlives its template (it is
  self-describing): `task.list` shows it with `template_present: false`, it can still be accepted or rejected, and **`task.purge`** (`lab_task_run_purge`) removes the run and attempts of a task whose template is gone
  (never while it runs): the only way the journal gives room back, because a saved journal is loaded as it was.
* A run that was **in progress when the project was saved** cannot continue after it is reopened: the state machine closes it at load, `CANCELLED` with the reason `INTERRUPTED`, the attempts kept.
* **Unsaved changes.** The journal is part of "something changed since the last save", but it does not move the revision. Since Phase 24D there is **one contract** for the whole editor: `lab_editor_unsaved(editor)`
  (and the API tool `project.unsaved`) says whether the model, the journal or the results of the project changed since the last save or load, and which ([RESULT_STORE.md](RESULT_STORE.md), "Unsaved changes").
  `lab_editor_content_serial` (the revision plus the writes of the journal plus the writes of the result store) remains its counter. The window must ask `lab_editor_unsaved` wherever it compared the revision to decide
  whether the project is dirty: [PHASE24C_HANDOFF.md](PHASE24C_HANDOFF.md) lists the places and [PHASE24D_HANDOFF.md](PHASE24D_HANDOFF.md) shows the calls. Until it does, a run that ended and was not saved is lost without a warning.

### Where the runs and the attempts live (the question of Phase 24D-C)

In two places, on purpose, and in neither of them is it the undo history: **in memory, in the `LabEditor`** (`LabTaskJournal`: it is what the engine, the API and the window read, and it is not part of the project value, so
no snapshot, draft, fork or job carries it), and **on disk, in the `manifest` of the project directory** (`TASK_RUN_DEFINITION`, `TASK_RUN`, `TASK_RUN_TEXT`, `TASK_ATTEMPT`, `TASK_RESULT`, written by `lab_save` after the
project records and read back by `lab_load`). Saving and reopening a project therefore brings the runs and the attempts back, byte for byte (`tests/test_task.c`, `tests/test_task_agent.py`: persistence), together with the
template; undo and redo never touch them; and the one thing that does not survive a reopening is a run that was still *in progress* (closed at load as `INTERRUPTED`, attempts kept). What 24C left open was only that the
window did not yet know the journal could be unsaved; `lab_editor_unsaved` is the answer.

Rejected alternatives: journal rows as ordinary Command Core commands (twenty attempts would flood the 64-entry undo stack, Ctrl+Z would undo an attempt, every attempt would make every open draft stale);
journal tables inside `LabProject` carried across undo (the review found an ID collision with drafts, the history memory limit, a guard that would block Ctrl+Z for good, and requirements that were not frozen);
a second file next to the manifest (two files that must stay consistent; the demo project is one manifest).

## The state machine

Seven states, ten events, one writer (`src/numerics/task_state.c`; a source test enforces it), the style of the sessions of Phase 24A ([AGENT_SESSIONS.md](AGENT_SESSIONS.md)). A refused event answers
`INVALID_TASK_STATE` and changes nothing: the manifest, the journal and the revision are identical before and after (`tests/test_task_state.c` fires all 70 pairs against an independent copy of this table and
compares the manifest byte for byte).

| State | Kind | Meaning |
|---|---|---|
| `DRAFT` | open | the template; no run yet (no journal row) |
| `RUNNING` | open | the engine, or the external agent that claimed it, is working |
| `PROPOSAL_READY` | open | the run ended with a proposal waiting for a decision |
| `NO_SOLUTION` | terminal | the run ended without an admissible point; the summary says whether that is a conclusion or only a limit of the run |
| `CANCELLED` | terminal | stopped by the person, by the client that closed it, or interrupted by a reopened project |
| `ACCEPTED` | terminal | the proposal was promoted to the baseline |
| `REJECTED` | terminal | the proposal was refused. Any existing variant stays in the project |

| state \ event | edit | run | claim | attempt | propose | no solution | cancel | accept | reject | delete |
|---|---|---|---|---|---|---|---|---|---|---|
| DRAFT | = | RUNNING | RUNNING | - | - | - | - | - | - | = |
| RUNNING | - | - | - | = | PROPOSAL_READY | NO_SOLUTION | CANCELLED | - | - | - |
| PROPOSAL_READY | - | - | - | - | - | - | - | ACCEPTED | REJECTED | = |
| NO_SOLUTION, CANCELLED, ACCEPTED, REJECTED | - | - | - | - | - | - | - | - | - | = |

`=` allowed, nothing changes (the call has its own effect); `-` refused. 15 pairs allowed, 55 refused. A draft is not cancelled, it is deleted; a proposal is not cancelled, it is rejected; a finished task is
never reopened: *run again* is a copy of the template.

Preconditions of the call itself are separate and keep their own errors: `run` needs a task for the local engine and `claim` one for an external agent; a run does not start inside an open transaction of the
person (its variant would enter the gesture and vanish with its rollback), without room in the journal or the project (a proposal needs two free variant slots), or with a reference that is gone; `accept` needs
a proposal that is not stale and a variant that is still what was proposed.

The state records **what happened**, like the status of a session: undoing the promotion of an accepted proposal leaves the task `ACCEPTED`, and the proposal reports `in_baseline: false` (derived from the
parameters, not from the hash) so that an interface can show "accepted, later undone".

## Honest admissibility, honest words

An attempt is **admissible only if every requirement of the task MEETS**: the governing case of each requirement is `MEETS`, that is, the conservative end of its evidence band satisfies the limit
(Phase 24B, [REQUIREMENTS.md](REQUIREMENTS.md)). `UNDETERMINED` (one solve, a band that straddles the limit, unusable evidence, a mode that is not identified) is **never** admissible and is never rounded up; neither is
`FAILS`, `NOT_EVALUATED`, a solve that failed, or an evaluation that was cancelled. The reason is stored and shown: *undetermined: Buckling factor ... cannot be judged (the band 1.895..2.012 straddles the limit 2)*.

The core writes the summary (`task.inspect` → `run.summary`) from the recorded attempts, in the style of the verdict titles, English, and never says more than the scope of the verdicts covers:

> t 2 mm → 2.55 mm. Buckling factor at least 2: 1.000 → 2.073 (margin ×1.036, CONVERGED); Mass at most 1 kg: 314.000 g → 400.350 g (margin ×2.498, VERIFIED); mass +27.5 %; meets all 2
> requirements judged (lowest confidence CONVERGED). Scope verified: linear (eigenvalue) instability; perfect geometry; elastic material; mass from the evaluated solids and the declared
> density; discretization error bounded by a mesh refinement study; only the load cases listed in the requirement. NOT verified: yielding and plasticity; geometric and load imperfections;
> post-buckling behaviour and collapse load; fatigue and 3 more. Best point of the grid found by bisection (8 evaluations of 51 points). The neighbouring point (2.5 mm) was evaluated and
> does not qualify: Buckling factor at least 2 not met (even the optimistic end 1.953 violates the limit 2). Assumes the requirements do not get harder to meet when t increases.

A run without a proposal says why, and whether "no solution" is a **conclusion** (*every point of the grid was judged*) or a **deduction** from the declared assumption (*the safest point of the range was judged and fails;
under the assumption nothing in the range is safer*) or only a limit (*the budget ended the search; this does not mean none exists*), and `NOT_DETERMINABLE` says the engine could not judge what it needed: *this is NOT
evidence that no solution exists*.

## The proposal

A proposal identifies an admissible attempt in the task journal. It does not change the baseline.
For a run started by the person, a private host or an external agent in **Apply automatically**, the
core normally creates a variant named `Proposal: <task>` when a change is proposed. A proposal that
already matches the baseline needs no variant.

**Ask before applying.** An external agent can work on a task without publishing a new variant or stored
results. `task.propose` with an attempt index leaves the proposal in the journal. This also applies
when a claim expires with an admissible attempt or the agent calls `task.run` for a local-engine task.
The card shows the proposed values and the evidence. **Compare** requires an existing project variant.
A proposal may reference a matching variant already in the project. Rejecting the working draft and
deciding the task are separate actions.

* **Accept** is one Command Core transaction, one undo entry: if the variant was deferred or undone it is created from the values the run kept, then promoted (`variant.promote`, the former baseline stays as the variant
  "Baseline r<revision>"); then the state moves. It is refused when the run is **stale** (the model hash or one of the requirements has changed since: the evidence is about another definition) and when the variant was
  **edited** after the run (promoting it would apply something nobody judged). Undoing it reverts the model; the task keeps saying `ACCEPTED`.
* **Reject** records the decision. It creates no variant and keeps any existing one.
* The proposal reports `stale`, `stale_reason`, `can_accept`, `in_baseline`, the changes parameter by parameter (current value, proposed value, the expression), and the evidence: the attempt with its verdicts.

## The bridge for external agents

An external agent works with the contract of Phase 24A and gets the same honesty and the same words:

1. `task.claim {id, client, version?}` takes the task over: `DRAFT → RUNNING`, engine `external`. The **declared identity** (and the provider and model of the session that claimed it) is recorded and shown as *declared by the
   client and not verified*. The project and the requirements are **frozen** for the run (a clone, the hashes).
2. For each point it wants to try, the agent asks `task.point {id, index}` for the **expressions** to set and the definition hash, sets them in its own draft (or a variant), and solves the verification studies in its
   own session (`verification.study.run`). The default eight experiments cover two four-level studies. It then calls
   `task.attempt.record {id, client, index}`. **The core judges**: it materializes the point from the frozen project, takes the results of the session whose definition hash is exactly that of the point (a result of any
   other definition is never used), and evaluates every requirement **frozen at the claim** with `lab_requirement_evaluate`. The client supplies results, never a verdict, and editing the limit in its own draft changes
   nothing. Nothing is recorded when nothing could be judged, for a point twice, off the grid, or past the budget.
3. Use `task.propose {id, client, attempt}` with the index of a recorded admissible attempt.
   Alternatively, `task.propose {id, client, variant}` can reference an existing project variant.
   Its overrides must match exactly the task variables at the values of an admissible attempt.
   In Ask a variant created with `draft.save_as_variant` must first be published locally.
   To finish a claim without proposing, use `task.finish {id, client, outcome}` with `no_solution` or `closed`.
4. The budget is the **core's**: when the evaluations are used up or the time has passed the run ends by itself (the best admissible attempt is proposed, or there is no solution), so a client that has gone does not leave
   a run open for ever.

Recording attempts leaves the model revision unchanged. In Ask, leave the proposal at `PROPOSAL_READY`
for the person. External `draft.commit` and `task.accept` return `PERMISSION_DENIED`. Publishing a variant
or applying the proposal changes the model revision and can make older drafts stale.

The identity is **coordination, not authentication**: the claim stores the declared string, and later writes (`attempt.record`, `propose`, `finish`) must repeat it so that a second client cannot write into a claimed
task by accident. A session with the EDIT permission is already trusted to edit the project; no token is created (a bearer token in a project file, or in the audit trail, would be a leak). A host restart
interrupts the run (see above).

## Resources and limits worth knowing

* A **local run is billed to the task budget, not to the experiment allowance of the calling session**, and needs the EDIT and EXPERIMENT permissions; **one local run at a time per host**. `parallel` (1..4,
  default 1) is the number of solves of one point that run side by side; it does not change any decision.
* The **mass** of the objective and of the reports is the mass of the Parts that own the decision variables.
* One variable is solved exactly (bracketing and bisection); two variables **exactly** under the monotone assumption (a pattern search, then a walk of the whole frontier of the admissible set); three variables, and
  `REACH` with several variables, are a **local optimum of the grid** and say so ([TASK_ENGINE.md](TASK_ENGINE.md)).
* The requirements are assumed **monotone in the declared direction**. A requirement that gets *harder* as the variable moves in the safer direction (a mass limit, for a task that makes the walls thicker) breaks the
  assumption; do not put it in a task whose objective is that same direction. The engine detects a contradiction between points it evaluated (`monotone_violated`, written in the summary, no result called optimal);
  it cannot detect one between points it did not evaluate.
* An engine failure is never a verdict: a solve that fails or a definition that does not evaluate at a point is an attempt that was **not judged**, never admissible; the run goes on.
* The Assistant chapter of Phase UI-3 shows and runs tasks in the window ([UI3_REPORT.md](UI3_REPORT.md)): the local engine is the host's one local run; the journal makes the project unsaved (`lab_editor_content_serial`) and closing the window with a run or an attempt unsaved asks first.
