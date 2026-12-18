# Asynchronous solves (Phase 24B)

A solve that takes minutes no longer blocks the host. `solve.start` returns at once with a job; `solve.status` reports where the job is and, when it ends, publishes its result into the session;
`solve.cancel` stops it. Everything below is the contract that makes that safe, how it is enforced, and what it costs.

The core had no threads before this phase. It still has none outside `src/numerics/job.c`.

## The contract

(`include/lab/job.h` carries the same text next to the declarations.)

1. **One authoritative thread** owns the live editor, serves the socket and ticks the host. It is the only thread that starts, cancels, takes, polls or destroys jobs. `lab_job_status` reads atomics only.
2. **A job works on a snapshot.** `lab_job_start` clones the definition on the calling thread before it returns. From then on the worker reads that snapshot and nothing else of the project: no
   editor, no session, no cache of the host, no environment variable. The authoritative thread may edit, undo, redo, save, load, start other jobs or destroy the editor; the job does not see it.
3. **A job owns everything it uses**: its CAD cache, its FEM cache, its workspace, the result it is building. The memory budget is read once, on the calling thread, and handed over as a number
   (`budget_override_mb` is atomic; a worker reads a frozen thread-local number and never `getenv`). The budget is **per job**: two jobs do not share one, so a caller that starts several large
   jobs states `memory_budget_mb` for each.
4. **One immutable result, or none.** Nothing of a result is visible until the job state is `SUCCEEDED` (a release store); then `lab_job_take` hands it over exactly once. A failed or cancelled job
   publishes nothing and leaves nothing behind.
5. **Staleness is decided when a result is read**, by comparing the hash of the definition the result carries with the hash of the definition the reader sees, never when the job ends. Edit
   the parameter back and the same result is valid again (`tests/test_jobs_agent.py` does exactly that).
6. **Cancellation is cooperative.** `lab_job_cancel` raises a flag; the solvers poll it at their own points (below). A job also has a deadline (`timeout_s`), counted from the moment its worker
   starts; reaching it ends the job `FAILED` with a message that says so, not `CANCELLED`.
7. **Workers are joinable, never detached**, created with every signal blocked (SIGTERM and SIGINT reach the thread that polls the socket). `max_running` workers exist at once (the host uses 1: the
   others are `QUEUED` and start in order); a thread that cannot be created fails the job at once with `LAB_OOM`, synchronously, holding nothing. `lab_jobs_destroy` cancels every job and waits
   for every worker.

The factorizations, which have no callback of their own, poll `lab_stop_requested()` (`include/lab/stop.h`, a thread-local function a worker installs at entry; always false elsewhere, so the synchronous paths are untouched).

Progress is reported through one thread-local pointer set at worker entry, so the forty solver signatures stay as they were: a solver calls `lab_progress_report(phase, done, total)`, which does nothing on a
thread that is not a worker. Phases: `mesh`, `assemble`, `solve`, `recover`, and `level k of n` for a refinement study; a nonlinear path reports its increments. The `fraction` is monotone and a rough guide (a
phase has no known length unless it says so: inside the finest level of a refinement study it does not move).

## In the Engineering API

`solve.start`, `solve.status`, `solve.cancel` ([AGENT_API.md](AGENT_API.md)). The integration with the sessions of [AGENT_SESSIONS.md](AGENT_SESSIONS.md):

* Starting a solve is **not a transition** of the state machine. `solve.status` and `solve.cancel` are **control calls**: they answer on a CANCELLED or ended session, and a poll is not written to the audit trail.
* A running job **reserves** an experiment (a refinement study: its levels) so that concurrent starts cannot exceed `max_experiments`; a failed or cancelled job gives the reservation back. At most 8 jobs per session (a finished one stays readable until the session closes).
* The result joins the session's results when `solve.status` (or the host tick) finds the job `SUCCEEDED`, in one step on the authoritative thread: a reader sees all of it or none of it. Result ids follow the order of completion.
* `session.cancel` raises the flag of the session's jobs. A CANCELLED or ended session drops them. An APPLIED or REJECTED session lets them finish and keeps their results (the precedent is the running experiment).
* A job started with `variant` runs on the materialized variant; its result carries that definition's hash, and `requirement.evaluate` finds it by hash.

## Cancellation points and measured latency

Polls: between the stages of a solve (mesh, assemble, solve, recover), every iteration of PCG and MINRES, every increment of a nonlinear path, every level of a refinement study, and, since the measurements
below, every 64 rows of the direct (LDLT) factorization and every 128 rows of the incomplete factorization that builds the preconditioner. A request is honoured at the next poll; the latency is the time to it.

Measured with `solve.cancel` issued the moment a poll of `solve.status` sees the job enter the phase (the worst place to ask for a phase whose polls are inside it), Release build, aarch64 DGX, 3 or 4 repeats each:

| solve | mesh | assemble | solve |
|---|---|---|---|
| Box 139.104 g, linear static, 5 mm | 3 ms | 1 ms | 57 ms |
| Box 139.104 g, linear static, 1.25 mm | 27 to 35 ms | 1.3 ms | **19 ms** (3 680 ms before the factorizations polled) |
| Box 139.104 g, linear buckling, 2.5 mm | 6 ms | 1 ms | 6 ms |
| lateral buckling ladder of the Box, **inside the finest level** (1.25 mm shells), cancelled 3 s, 20 s and 70 s after the level began | | | 23 ms, 30 ms, 43 ms (whole job, request to `CANCELLED`) |
| bracket, 60 random instants over a 1 s solve (`tests/test_job.c`) | median 2 ms, worst 4 to 22 ms (machine-load dependent) | | |

The `recover` phase is too short to be hit with this method. The first measurement of the fine static solve is the reason the factorizations poll: a cancel that waits for a factorization of a large matrix waits
seconds. What still has no poll: the inside of one assembled-matrix product and of one back-substitution (both far below a second at the sizes the memory budget admits), and the Richardson/GCI post-processing of
a finished study. A cancelled job stops at the next poll; the memory it held is freed by the worker before it ends.

## The audit behind the contract

The solvers a worker reaches are in `src/structural`, `src/numerics`, `src/thermal`, `src/cad`, `src/geometry`, `src/core` and `src/compute`. Their shared mutable state, found by reading the 93 files and kept
as a test (`tests/test_thread_audit.py`, in `make test-job`):

| state | verdict |
|---|---|
| `structural/budget.c` `budget_override_mb` | written by the API on the authoritative thread, read at solve start: now `_Atomic`; a worker reads the frozen `thread_budget_bytes` (thread-local) |
| `core/ownership.c` `owned[32]` | the registry of writer locks; touched only by editor open / save / close on the authoritative thread; a worker owns no editor handle |
| `platform/posix.c` `state`, `resources` | lazily initialized path cache; reachable only from the app and the provider, never from a solver |
| `getenv` | `budget.c` only, on the calling thread; a worker has a frozen number |
| `rand`, `strtok`, `localtime`, `strerror`, `setlocale`, `signal`, ... | none in those directories |

The test fails when a new mutable `static` or one of these calls appears in the solver directories, unless the change adds it to the allowlist with its reason. It is a guard; the proof is below.

## The ThreadSanitizer gate (`make tsan`, a step of `make verify`)

HARD GATE of the phase. `tools/tsan.py`:

1. probes the host: a tiny program with a deliberate race must be **reported** by `gcc -fsanitize=thread` (a silent sanitizer proves nothing); on aarch64 Linux gcc 13 needs the address space randomization off,
   so everything runs under `setarch <arch> -R`. The clang runtime available on the DGX has no ThreadSanitizer library, hence gcc. If the host cannot run ThreadSanitizer the step **fails** on Linux (it is a
   counted, explicit skip only on a platform where the sanitizer does not exist, such as the Mac cycle);
2. builds `build/tsan` and runs the canary (`tests/test_job_canary.c`, a deliberate race that must be reported);
3. runs `tests/test_job.c --quick` and `tests/test_jobs_agent.py` against a ThreadSanitizer `labctl`, `halt_on_error=1`; since Phase 24C also `tests/test_task_gate.c --quick` (the task engine on real solves: the workers of one point side by side, cancellation at random instants, determinism) and `tests/test_task_agent.py` (a task run and an external agent through the API) ([TASK_ENGINE.md](TASK_ENGINE.md)).

What the tests force, not hope for: a hook on the worker (`lab_job_set_hook`) holds it mid-solve while the authoritative thread edits, undoes, redoes, saves, loads and starts other jobs (a real overlap, not a
lucky one); cancellation at every stage and at random instants; a deadline; a queue longer than the workers; a storm of three workers; refinement-study jobs and thermal FEM jobs; the isolation check (the
project hash on the authoritative thread is unchanged by anything a worker did, and the job's snapshot is unchanged by anything the editor did). Result: **clean**, no suppressions, about two minutes. The same C
test passes under AddressSanitizer + UndefinedBehaviorSanitizer (gcc), and `make verify` runs it in release, debug and sanitize.

## Limits

* The host runs one solve at a time (`max_running = 1`); the others queue. The module supports more (the tests use three), the host does not use them because a solve already uses all the cores and the memory budget is per job.
* The native window still has its own solve path; it does not use this module in this phase (no UI change was allowed).
* Progress inside the finest level of a refinement study does not move; `polls` does, as a liveness signal.
* A thermal FEM job is covered by the tests of the module and the isolation checks; its API path is exercised by `tests/test_jobs_agent.py` only for structural and verification jobs.
