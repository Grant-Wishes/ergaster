# Agent sessions: lifecycle and integrity

Phase 24A. One rule, one place: **a session reviews one candidate, and once its outcome is recorded the outcome never changes.** The history a client reads (`session.inspect`, the AGENT list of the
window, an exported audit package) must say what happened. Before this phase `session.cancel`, `draft.discard`, `draft.create` and the budget timer rewrote the status of a session that was already
applied or rejected (the audit table is in [PHASE24A_INTEGRITY_REPORT.md](PHASE24A_INTEGRITY_REPORT.md)).

The table below is the specification. It is implemented once, in `src/agent/session_state.c`; the API (`api.c`), the provider runtime (`provider.c`), the timer (`lab_agent_tick`) and the connection
handler all ask it for an event and never write a status themselves. The Assistant chapter uses the same host and the same calls (Apply is `draft.commit`, Reject is `draft.discard`, Cancel is
`session.cancel`) and only reads `status` and `cancelled`. A refused event is an explicit error, `INVALID_SESSION_STATE`, and leaves the session byte for byte as it was.

## States

| State | `status` on the wire | Kind | Meaning |
|---|---|---|---|
| READY | `READY` | open | created; with or without a draft |
| RUNNING | `RUNNING` | open | a provider runtime (local or cloud adapter) is working on it |
| AWAITING_REVIEW | `AWAITING_REVIEW` | open | the provider finished with a summary; a human decides |
| APPLIED | `APPLIED` | **terminal** | the draft was committed to the live project (`draft.commit`, one undoable history entry) |
| REJECTED | `REJECTED` | **terminal** | `draft.discard` discarded pending edits. Earlier approvals stand |
| CANCELLED | `CANCELLED` | **terminal** | `session.cancel`: work stopped, the draft (if any) is kept **frozen** for inspection |
| ENDED | the reason: `BUDGET_EXHAUSTED`, `AUDIT_LIMIT`, `DRAFT_FAILED`, `PROVIDER_SPAWN_FAILED`, `PROVIDER_ERROR: <code>`, `MALFORMED_PROVIDER_OUTPUT`, `ITERATION_BUDGET_EXHAUSTED`, `TOOL_BUDGET_EXHAUSTED`, `PROVIDER_TIMEOUT`, `PROVIDER_DISCONNECTED`, `UNSOLICITED_PROVIDER_OUTPUT`, `PROVIDER_MESSAGE_LIMIT`, `PROVIDER_IO_ERROR`, `CONTEXT_LIMIT` | **terminal** | the session or its provider ended by itself; the draft (if any) is frozen as for CANCELLED |

Two advisory **notices** are not states: `SIMULATION_FAILED` (a simulation of the session failed during a tick) and `DISCONNECTED_TRANSACTION_ROLLED_BACK` (the connection that owned an open
transaction dropped; the transaction was rolled back and the draft remains reviewable). A notice replaces the text of `status` while the session is open and READY or RUNNING, is never recorded on
AWAITING_REVIEW or on a finished session, and disappears at the next transition.

After APPLIED or REJECTED a new candidate needs a new session. The window has [64 slots](AGENTS_QUICKSTART.md).
The default for labctl is eight. Clients such as `tools/agent_scenario_box.py` and AutoDesign open one session per candidate.

## Transitions

Rows are the state, columns the event. `=` allowed, nothing changes (the event is a precondition check, the call has its own effect); a state name is the result; `-` refused with
`INVALID_SESSION_STATE`, nothing changes.

| State \ event | `draft.create` | edit¹ | provider start | provider final | `draft.commit` | `draft.discard` | `session.cancel` | session ends² | sim. failure | disconnect |
|---|---|---|---|---|---|---|---|---|---|---|
| READY | = | = | RUNNING | - | APPLIED | REJECTED | CANCELLED | ENDED | = (notice) | = (notice) |
| RUNNING | = | = | - | AWAITING_REVIEW | APPLIED | REJECTED | CANCELLED | ENDED | = (notice) | = (notice) |
| AWAITING_REVIEW | = | = | - | - | APPLIED | REJECTED | CANCELLED | ENDED | - | - |
| APPLIED | - | - | - | - | - | - | - | - | - | - |
| REJECTED | - | - | - | - | - | - | - | - | - | - |
| CANCELLED | - | - | - | - | - | - | - | - | - | - |
| ENDED | - | - | - | - | - | - | - | - | - | - |

70 pairs: 24 allowed, 46 refused. ¹ edit: every mutating tool (`part.create`, `parameter.set`, every record `.set`, ...) `transaction.begin|commit|rollback` and `session.permissions` (the mask of a finished session is part of its record).
² ends: the session timeout or step budget (`lab_agent_tick`), the audit capacity, or a provider failure (timeout, malformed output, disconnect, iteration or tool budget).

Preconditions of the call itself are separate and keep their own errors (`CONFLICT`): `draft.create` needs no draft yet and no live transaction, an edit needs a draft, `draft.commit` and
`draft.discard` need a draft (a `draft.discard` without a draft used to mark the session REJECTED: nothing had been rejected), `draft.commit` needs the base revision to still be the live revision
(`PROJECT_REVISION_CONFLICT`) and no open transaction. A refused precondition changes nothing either.

After resolving the session and tool and checking the arguments object, the host enforces the window's approval
policy, audit capacity and tool permissions, in that order. It then checks budgets (`CANCELLED` or
`BUDGET_EXHAUSTED`), the state machine (`INVALID_SESSION_STATE`), preconditions and the argument schema.
Control calls skip the audit capacity and budget checks. These include session inspection, audit and cancellation,
draft inspection, diff and discard, solve status and cancellation, task inspection and listing, `project.unsaved`
and `host.resources`. A refusal by the state machine costs no call budget. The host records failed calls while
audit space remains. A failed tool call rolls back any open draft transaction.

## The draft

| Draft | How | Effect |
|---|---|---|
| none | session created | edits refused (`persistent agent edits require draft.create`) |
| open | `draft.create` (one per session, from the live revision at that moment) | edits, transactions, `draft.diff`, `draft.inspect` |
| applied | `draft.commit` | published as one undoable Command Core entry; the draft is released; the session is APPLIED |
| discarded | `draft.discard` | released. The session is REJECTED and earlier approvals stand |
| frozen | `session.cancel` or the session ended | an active transaction is rolled back; the draft is kept for `draft.inspect` and `draft.diff` only: no edit, no commit, no discard (the draft is released when the host closes) |
| stale | the live revision moved (a human edit, a commit of another session, undo, redo) | not a state: `draft.commit` is refused with `PROJECT_REVISION_CONFLICT` and the draft stays reviewable and can be rejected |

## The window applies a draft, the session goes on (UI-4 step 4e)

In **Ask before applying**, even an external client with EDIT and SAVE gets `PERMISSION_DENIED` immediately
for `draft.commit` and `project.save`. The client should finish any transaction, inspect `draft.diff` and leave
the draft open for the person. The window also blocks external undo and redo, stored result changes,
`task.accept`, `task.reject`, `task.cancel` and `task.purge`. These checks precede the state table above.

An external session normally stays READY while awaiting a decision. AWAITING_REVIEW means a provider
has completed a run. In the Assistant chapter, **Apply** commits locally and ends the session as APPLIED.
**Reject** ends the session as REJECTED in either view. It discards only edits since the last approval.
The person saves separately.

In the two-pane view, **Accept** keeps the external session open. **Apply automatically** also keeps it open
when the agent pauses. Between calls the window uses `lab_agent_draft_apply` (`include/lab/agent.h`).

* The window publishes the changes listed by `draft.diff` as **one undoable entry**. It refuses to apply a stale
  draft or one with an open transaction.
* It copies the session results that are current for the published project, as `draft.commit` does (`results_kept`).
* The external session keeps its state and its draft revision counter. Its `base_revision` advances to the new live
  revision. The next `draft.diff` lists only edits since that approval.

A draft with nothing new whose base is older than the live revision (the person typed, undid, another session applied) **follows** the live project
(`lab_agent_draft_follow`): the live project is published into the draft as one edit of the draft (its `revision` moves on by one, as after any edit; an
`expected_revision` taken before that answers `PROJECT_REVISION_CONFLICT`, as for any concurrent change), and its base becomes the live revision. A draft with changes of
its own on an older model is left as it is: stale, never forced, never discarded by the host; the person rejects it (`draft.discard`) or lets the agent go on.

None of this is a tool, an event of the state machine or a field of a schema: the 70 pairs of the table, the statuses, the audit package and the frozen schema digest
are unchanged. The audit trail of the session lists the agent's calls only; the live history (undo) and the window's Recent changes list each apply. A session whose
provider said it is finished (AWAITING_REVIEW) is still committed with `draft.commit` by the window's Accept. The scripted agent in `tests/test_ui_layout.c`
gets two approvals and a rejection in Ask, and commits after two automatic approvals in Auto.
`--agent-acceptance` covers the external client's disconnect, local Apply, Save, Undo and Redo.

## What a finished session still does

Reads (`project.inspect`, `session.audit`, `*.list`, `*.inspect`), solves (`solve.start` included: starting a solve is not a transition of the session), experiments already running (they finish
on the tick of an APPLIED or REJECTED session), `project.save` and `project.undo|redo` are not transitions of the session and remain subject to the host's permission checks and the session's own budgets. A CANCELLED
session refuses everything but the control calls, as before; `solve.status` is one of them, so a client can still learn how a job it started ended.

Asynchronous solves (Phase 24B, [ASYNC_SOLVES.md](ASYNC_SOLVES.md)) follow the same rule as running experiments: `session.cancel` raises the cancel flag of the session's jobs, a CANCELLED or
ended session drops them, an APPLIED or REJECTED session lets them finish and keeps their results. A running job reserves an experiment of the session's budget, so that concurrent starts cannot
exceed `max_experiments`, and gives it back if it fails or is cancelled.

## Undo and redo across sessions

`project.undo` and `project.redo` act on the **live** project history, with `expected_revision`. They never change a session: the session that made a change keeps saying APPLIED after the change is
undone (the status records what the session did; the history shows the undo as its own entry) and again after the redo. The revision only moves forward (an undo and a redo are two revisions), so
a draft that another session created before them is stale and stays stale: it cannot be applied by mistake on top of a history it never saw. Undo and redo are refused while a live transaction is
open.

## Concurrency

The host has one authoritative thread: the socket server, `lab_agent_tick` and the window run in one event loop and a request is handled to completion before the next one is looked at. Every
transition is therefore atomic with respect to the others; there is no lock because there is nothing to interleave. Since Phase 24B a solve may run in a worker thread, but a worker
reads only a snapshot of the definition taken on this thread and publishes its result through an atomic; it never touches a session, so the statement above still holds for everything
this document describes (the contract and its proof are in [ASYNC_SOLVES.md](ASYNC_SOLVES.md)). Consequences, all covered by `tests/test_agent_sessions.py` over a real socket:

* two clients, two sessions, one project, both drafts from the same base revision: the first `draft.commit` wins, the second is refused with `PROJECT_REVISION_CONFLICT`, keeps its draft and can still
  reject it; the project holds only the first change;
* two clients holding one session token (the token is a bearer credential): whichever decision lands first stands (cancel then commit: `CANCELLED`; commit then cancel, commit then discard, discard then
  cancel: the first outcome stays and the second call gets `INVALID_SESSION_STATE`);
* a connection that owns an open transaction cannot talk to another session until it finishes or disconnects (`server.c`, unchanged).

## Clients

A client that closes its session politely should not cancel a finished one: `session.cancel` after `draft.commit` or `draft.discard` now answers `INVALID_SESSION_STATE` (and the outcome stays).
`tools/autodesign/labclient.py` swallows that answer on close. Read `status` from `session.inspect` when in doubt; APPLIED, REJECTED, CANCELLED and any reason string (see the table) mean finished.

## The recorded outcome

What survives a session is its audit package (`tools/agent_audit.py`: `audit.json`, `README.txt`). For a finished session everything in it except `elapsed`, `live_revision` and `revision` is
immutable, and `actions` is append-only: the attempts refused after the outcome are appended as failed actions and nothing else is. `tests/test_agent_sessions.py` exports the package of an APPLIED, a
REJECTED and a CANCELLED session, fires every lifecycle tool at each of them from two connections, exports it again and compares the two packages; `tests/test_agent_sessions.c` does the same
byte for byte with the recorded fields of every session written to a file.

## Tests

* `tests/test_agent_sessions.c` (in `make test`): the 70 pairs of the table against an independent copy of it, every refusal leaving the session identical (`memcmp`), terminal states immutable under
  every event, notices, and through the public API: apply twice, cancel / discard / `draft.create` / edit on finished sessions, two candidates from one base, undo and redo across sessions, the
  budget timer, the audit limit, a dropped connection, the provider runtime (Cancel after Apply, failure after Apply), the outcome compared on disk.
* `tests/test_agent_sessions.py` (in `make test` and `tools/validate.py`): the matrix of six lifecycle tools on a fresh session in each of six states (36 calls), the same over two sockets and an
  exported audit package.

## Tasks and sessions (Phase 24C)

A [task](TASKS.md) has its own lifecycle. The template tools `task.set`, `task.clone` and `task.delete`
edit a draft. The task journal records the claim, attempts, proposal and decision independently of
the working draft. Rejecting that draft does not reject the task proposal. Journal writes affect the
unsaved state without changing the model revision.

In Ask the window allows `task.claim`, `task.attempt.record`, `task.propose`, `task.finish` and `task.run`
with the usual permissions. An external run records a proposal without publishing a new variant or
stored results. The person accepts or rejects it on the task card. Local acceptance can make the
working draft stale, as can creating a variant under Apply automatically or on a private host.

Task operations outside the draft are subject to host permissions and budgets even in APPLIED or REJECTED
sessions. `task.inspect` and `task.list` are control calls. They remain available after cancellation and
successful polls cost no call budget or audit entries.

## Results of a session and of the project (Phase 24D)

The experiments of a session (the `structural_runs`, `verification_runs` and `thermal_fem_runs` of the table above) belong to the **session**. The results of the **project** belong to the editor
([RESULT_STORE.md](RESULT_STORE.md)): they are saved with the project, found again when it is reopened, and do not move the revision. Two events move a result from one to the other: `result.keep` (explicit, one result)
and `draft.commit` (every result of the session that is current for the live project after the commit; the answer carries `results_kept`). Both make a **copy**: the session keeps its own, which it may use until the host
closes. A result that depends on something outside the project (a thermal runtime or field, a mapped fluid load) is never copied. `requirement.evaluate` and `variant.compare` look in the session first and then
in the project, and a result that answers the definition judged wins over one that does not, wherever it is kept. None of this is an event of the state machine above: a session in any state, including APPLIED and REJECTED, can
read the project's results, and `result.delete` / `result.restore` / `result.keep` / `result.unload` are edits of the live editor like `project.save`.

## Limits and resources (Phase 24D-E)

**Why the limits were 8 and 8.** `LAB_AGENT_SESSIONS` and `LAB_AGENT_RUNS` were the lengths of two arrays, chosen in Phase 24A when a session was the unit of audit and nothing was counted. They bounded three different things
at once: the **work** an unattended agent may start (a safety budget: every experiment is minutes of CPU), the **history** of a host (the sessions are kept for its whole life so that the history says what happened, hence they cannot
be recycled), and, by accident, the **memory** of the results that sessions keep (a structural result is a mesh and its fields: tens to hundreds of megabytes for a solid; the verification results, which are the evidence of a
verdict, are a few kilobytes, yet a four-level ladder consumed half of a session's allowance as four "experiments"). Only the third is a physical resource, and it was not accounted: eight sessions of eight large results could still
exhaust the machine. The numbers were therefore too low for the work and too blunt for the resource.

**What replaced them.** The arrays are capacities (64 sessions, 64 experiments per session). The limits are those of the host: `labctl serve --max-sessions N --max-experiments N --results-memory-mb N` (the Python client:
`LabHost(..., max_sessions=, max_experiments=, results_memory_mb=)`). **Defaults for labctl: 8 sessions for the life of the host (64 for the window), 8 experiments per session (a refinement level is one), and a memory budget of a quarter of the
memory available when the host started.** The defaults stay 8 and 8 because the first two are a *policy* (a safety budget), not a resource, and a client that wants more asks for it knowingly.

**Desktop sessions.** The window warns at four remaining slots. When all 64 are occupied it can reuse
an expired empty slot with a fresh token. Existing audits, provider sessions, drafts and results are retained.
The default window timer measures one hour since the last successful tool call. Explicit time budgets
and private host limits remain absolute. The server keeps up to eight connections. A new connection can replace
the oldest idle peer after 30 seconds if it has no pending traffic or transaction. Its session stays on the host.

**Accounting.** `host.resources` reports sessions and experiments used and allowed, the memory that the results of every session and of the project occupy (an estimate from the sizes of the results: mesh, fields, element
results, modes, nonlinear path; a verification result is counted at its size plus a copy of its definition), the budget, and the space that the stored results take on disk with the free space of the volume. `session.inspect`
reports `max_experiments` and `retained_bytes`. An experiment that would start (`structural.solve`, `verification.study.run`, `thermal_fem.solve`, a CFD transfer, `solve.start`, a submodel solve) while the results held already
reach the budget is refused with **`RESOURCE_BUDGET`**; the message says what to do. `result.unload` gives back the memory of the project's stored results that are on disk; the results of a session cannot be given back (they
are the history of the session): restarting the host with the project saved is the other way. The number of results a project may keep on disk (512) and the policy for them are in RESOURCE_STORE.md.

**An alternative, not implemented.** If the history of a host is to be kept without keeping its results, a session could be *sealed*: its audit exported and its results freed, its slot recycled. That needs the audit package to
stand alone (it already does: `tools/agent_audit.py`) and a decision about what `session.inspect` says afterwards; it changes the contract "a host admits N sessions for its life" and is left to a phase that needs it.

