# Phase 24A — integrity: session state machine, `validate.py` in the definition of done, the intermittent test

Base `d45b172` (Mac cycle 23, DGX). Scope as specified: no UI change (the one harness file under `src/app` is the native acceptance driver, see A), no new numerics, no AutoDesign change.
Roles (CLAUDE.md): the whole phase was done by the coordinator; no `opus-architect` consultation (no architectural block: the host serves one authoritative thread, so the concurrency question had a
closed answer) and no `haiku-worker` delegation (the mechanical steps were shorter to do and verify directly).

## A. Session state machine

**Rule and table:** [AGENT_SESSIONS.md](AGENT_SESSIONS.md). A session reviews one candidate; READY / RUNNING / AWAITING_REVIEW are open; APPLIED, REJECTED, CANCELLED and ENDED (budget, audit limit,
provider failure) are terminal. `src/agent/session_state.c` is the only writer of the state (a source check in `tests/test_agent_sessions.py` keeps it so); the API, the provider runtime, the timer and
the disconnect handler ask it for an event; a refused event is `INVALID_SESSION_STATE` and leaves the session byte-identical. The window runs the same host and only reads `status`.

**Audit (A3).** Method: one fresh session per (state, lifecycle tool) pair against the **Phase 23 binary**, then the same on the new one (`tests/test_agent_sessions.py --observe`; 36 pairs, 6 states ×
6 tools, plus the timer, the race, undo/redo and two-client scenarios). Violations of "the history says what happened", all corrected:

| State | Call | Phase 23 | Now |
|---|---|---|---|
| APPLIED | `session.cancel` | accepted, **APPLIED→CANCELLED** (the defect of the Mac cycle) | refused `INVALID_SESSION_STATE`, APPLIED |
| REJECTED | `session.cancel` | accepted, **REJECTED→CANCELLED** | refused, REJECTED |
| ENDED (budget) | `session.cancel` | accepted, **BUDGET_EXHAUSTED→CANCELLED** | refused, unchanged |
| APPLIED | `draft.discard` | accepted, **APPLIED→REJECTED** | refused, APPLIED |
| CANCELLED | `draft.discard` | accepted, **CANCELLED→REJECTED** (and the frozen draft destroyed) | refused, CANCELLED |
| APPLIED / REJECTED | `draft.create` | accepted, **→READY**: a finished session re-armed | refused |
| READY, no draft | `draft.discard` | accepted, **READY→REJECTED**: nothing had been rejected | refused `CONFLICT` (no draft), READY |
| any finished | the **session timer** (`lab_agent_tick`) | after the timeout (default 600 s) **APPLIED and REJECTED became BUDGET_EXHAUSTED** | unchanged |
| REJECTED, CANCELLED, ENDED | `draft.discard` / `session.cancel` | accepted as no-ops | refused |
| APPLIED | `session.permissions` | accepted, permissions 63→1 on the finished session (measured) | refused |
| APPLIED (runtime) | the AGENT window's **Cancel** (`lab_agent_runtime_cancel`) and `finish()` | wrote CANCELLED / the failure over APPLIED (read in the code, not run on the old build; `test_agent_sessions.c` covers it on the new one) | refused, runtime keeps its own outcome |

Not violations, found clean and now covered by tests: apply twice (refused, `CONFLICT` "no draft" before, `INVALID_SESSION_STATE` now), edit after apply (refused before, by accident of having no draft),
commit on a cancelled session (refused `CANCELLED`), stale commit after a human edit, after undo and after redo (`PROJECT_REVISION_CONFLICT`, session stays READY with its draft, can still be rejected),
two clients on two sessions from one base (first commit wins), two clients on one token (first decision stands, second gets an explicit refusal), undo and redo across sessions (the session that made the
change keeps saying APPLIED; the revision only moves forward). There is no data race to fix: the host has one authoritative thread and a request runs to completion.

**Contract change you should know about.** "A session reviews one candidate" makes `draft.create` after `draft.commit` / `draft.discard` an error. Three places did that and were changed:
`tests/test_agent.c` and `tests/test_fluid_agent.py` (a second session for the second candidate), and the native acceptance driver `src/app/agent_acceptance.c` (stage 11 opens a session for its second
review draft; harness code, the window is unchanged and its pane already follows the newest session). Eight workflows and the external-client fixture ended with a polite `session.cancel` after commit/discard: removed.
`tools/autodesign/labclient.py` already swallowed the refusal. The API schema digest changed (the error catalog gains `INVALID_SESSION_STATE`, four descriptions) and was re-frozen.

**Left for the UI phase (not touched, as specified).** (1) `agent_editor.c finished()` lists `DISCARDED` and `FAILED`, which the core never produces, and misses `REJECTED` and every ended reason, so
the pane does not follow the next session after a Reject or a provider failure; (2) `reviewable` requires READY / AWAITING_REVIEW, so a session that shows the disconnect notice (documented as "the draft remains
reviewable") cannot be applied from the window; (3) an AWAITING_REVIEW session ends with `BUDGET_EXHAUSTED` when the session timeout (default 600 s) passes, so an unreviewed draft cannot be applied
afterwards from the API or the window: the review should not expire.

**Tests (A4).** `tests/test_agent_sessions.c` (in `make test`): the 70 (state, event) pairs against an independent copy of the table (24 allowed, 46 refused, each refusal checked with `memcmp`), terminal
immutability under every event, notices, the public API on every finished state, two candidates, undo/redo across sessions, timer, audit limit, disconnect, the provider runtime, and the recorded outcome of
every session written to a file and compared byte for byte before and after. `tests/test_agent_sessions.py` (in `make test` and the matrix): the 36-call matrix, two sockets, and the audit package of
an APPLIED, a REJECTED and a CANCELLED session exported to disk before and after a storm of refused calls (the session record is identical, `actions` is append-only). Both were mutation-checked
(a table entry opened, the gate removed, a status written outside the module: each fails).

## B. `validate.py` and the definition of "done"

### B1 — status of `tools/validate.py` at `d45b172` on the DGX

Run with `--keep-going` (new: a red run lists every failing step instead of stopping at the first), the same tests, a worktree of `d45b172`. **Four** workflows fail, in every mode, not two:

| Workflow | Cause | Fix |
|---|---|---|
| `agent_schema` | the frozen API schema digest was not refreshed after Phase 23H | B2 |
| `open_section_agent` | stale expectation (+3.08 % shell-over-beam inertia) | B3 |
| `structural_agent`, `nonlinear_agent` | the intermittent failure (C): `structural.result.summary` against the solve data | C |

| Mode | Steps | Failing | Wall time |
|---|---|---|---|
| release | 41 | the four | 34 min |
| debug | 33 | the four | 147 min |
| sanitize, **Clang 18** (the documented configuration) | 33 | the four | 106 min |
| sanitize, GCC 13 (what `validate.py` used by default) | stopped | the four, **and `fluid_transfer_agent`: `CFD session timeout` after 3706 s** | n/a |

Everything else passes in all three modes, including `test_local_stress` (1236 s release, 5462 s debug, 3577 s sanitize). The GCC sanitizer result is a finding of its own: under GCC 13's ASan
(stack-use-after-return on, the default) one CFD step of the driven-duct workflow takes 12.6 s instead of 31 ms (`FakeStack::Allocate`; measured, the same 12.6 s at five commits from `0879ad8`, 18 Oct 10:40, which is before the old 124 s record: that record was a Clang run),
so the workflow cannot finish inside its own 3600 s session budget. `docs/DEVELOPMENT.md` already named Clang 18 with its matching runtime as the sanitizer configuration, but as an environment recipe;
`tools/validate.py` now selects it itself (clang if it links the sanitizers, else clang with the extracted runtime of `tmp/clang-runtime`, else GCC with a loud warning; documented `ASAN_OPTIONS` /
`UBSAN_OPTIONS`) and prints what it used. The sanitize workflow that took 3706 s to fail takes 126 s. A second trap of the same kind showed at the first sanitize stage of `make verify`: `build/sanitize` still held GCC objects of an earlier `make sanitize`, `make` saw them up to date and the Clang link took them (6.8 s per CFD step). `validate.py` now records the toolchain of every build directory (`build/<mode>/.toolchain`) and rebuilds from scratch when it differs, and always for an unmarked `build/sanitize`.

### B2 — schema digest

Regenerated with the documented procedure after reviewing `git diff 9d0b0cf..HEAD` of `src/agent` (exactly the 23H surface: `structural.result.critical_mode`, the arc-length text of `structural.curve`, the
14 `arc_*` / `control` fields, the kind-4 text of the verification study; commit `4ee1380`). It was frozen again with Part A (error catalog and four descriptions). **`make test` now fails when the digest
does not match** (`test-agent-contract`: `test_agent_schema.py` and `test_agent_sessions.py`, with the freeze command in the message); the check used to live only in the matrix.

### B3 — `test_open_section_agent`

The new behaviour is correct, the expectation was stale. Commit `14cad5a` gave the shell the physical clear web `H-2tf` with full flanges at `±(H-tf)/2` (`docs/STRUCTURAL_IDEALIZATION.md`), which is exactly
the sharp-corner I section: the shell now agrees with the beam record to rounding (1.5e-14). Derived in the test from the dimensions: sharp-corner `Iy` = 92 146 mm⁴ (= the beam record), the old
web-between-flange-midlines drawing = +3.08 % (the web-flange overlap counted twice). The test now asserts `AGREEMENT` with those two numbers and says why. **Open item, not changed:** the section rows still
carry `allowance_model` = 3.08 %, because `cross_fidelity.c declared()` builds the declared walls from `lab_reduced_walls` without the offsets of `14cad5a`; a 2–3 % shell/beam inertia difference would still be
classified as an expected model difference. Correcting it changes cross-fidelity classifications (AutoDesign certification input), so it needs its own decision.

### B4 — `test_local_stress` and memory

It passes on the DGX (1244 s in release with the new check; 3577 s sanitize, 5462 s debug). Requirement: **a solve memory budget of 10.5 GiB** (finest local T10 level: 10.4 GiB), about 21 GiB of free memory
with the default budget (half of the available memory); the 16 GB Mac has 4 GiB and cannot pass it. The test now asks the host (`compute.inspect` reports `host_memory`: available, solve budget, source) and fails
at once, before any solve, with the budget it found, the requirement and `LAB_SOLVE_MEMORY_MB`; a final assertion keeps the declared figure honest. Under a 2 GiB budget it used to fail after 88 s with a
`MEMORY_BUDGET_EXCEEDED` from a middle level; it now fails in 0.06 s. Documented in `docs/DEVELOPMENT.md`.

### B5 — `make verify`

`make verify` = `make test` and then the complete `tools/validate.py --keep-going`; the definition of "done" is in `docs/DEVELOPMENT.md` (with the host requirements and the rule that a stale expectation is
updated with a written reason, never retried). Measured: `make test` 7 min, then `validate.py` complete 4 h 58 min; **5 h 05 min** per run (release 34 min, debug 147 min, sanitize 107 min). Results: **three consecutive green runs on `a7bcf61`**, one after the other, 207 `PASS` lines and 0 `FAIL` each, 18 298 s, 18 263 s and 18 245 s (`tmp/phase24a/verify/`; the sanitize part with Clang 18). Two earlier attempts were stopped by me, not counted: the sanitize stage had found the GCC problem (B1) and then the stale objects (below).


## C. The intermittent `test_nonlinear_agent`

**C1 — reproduction.** 50 consecutive runs of `tests/test_nonlinear_agent.py` with the Phase 23 binary under load: **47 failed** (`tmp/phase24a/c1/`, every log kept; all at the same assertion,
`structural.result.summary == solve data`). A variant that prints the difference: 29 of 50 failed, and **the only differing key was `memory_budget_bytes` in every failure**. The same test with the budget fixed
(`LAB_SOLVE_MEMORY_MB=4096`): **50 of 50 passed**. The baseline matrix failed `test_structural_agent` the same way in all three modes (it was not on the list).

**C2 — cause.** `summary()` in `src/agent/structural.c` wrote `lab_structural_memory_budget(NULL)`, half of `MemAvailable` *at the moment of the call*, so the summary of an immutable result differed from the
solve response of a moment before whenever the page cache moved. On the Mac the budget is half of the physical memory (constant), which is why it passed 4 of 4 there. No race, no timing dependence, no
shared file or port; no retry or sleep.

**C3 — fix and evidence.** The result records the budget in force when the solve started (`LabStructuralResult.memory_budget_bytes`, in memory; a loaded result reports 0) and the summary reports that.
`test_thin_wall` checks it against an environment budget and an API override that change after the solve. Under a deliberate memory churn (24 GiB allocated and freed every second, `tmp/phase24a/churn.py`):
Phase 23 binary 0 of 20 pass, fixed binary **200 of 200 pass**; without churn **200 of 200 pass**. `make verify`: **three consecutive green runs on `a7bcf61`**, one after the other, 207 `PASS` lines and 0 `FAIL` each, 18 298 s, 18 263 s and 18 245 s (`tmp/phase24a/verify/`; the sanitize part with Clang 18). Two earlier attempts were stopped by me, not counted: the sanitize stage had found the GCC problem (B1) and then the stale objects (below).

**C4 — product impact.** Yes, in the integrity of the audit trail, not in any number: any client that compares `structural.result.summary` (or the items of `structural.result.list`, which the agent scenario
calls) with the response of the solve, or diffs two audit exports, saw an immutable result change from one call to the next. Nothing numerical (no hash, no evidence, no admission decision uses the
reported field; the admission check itself stays live on purpose) and AutoDesign reads the field only from the solve response.


## Findings not fixed

* `cross_fidelity.c declared()`: stale declared walls, `allowance_model` 3.08 % (B3).
* UI (A): `finished()` list, `reviewable` and the disconnect notice, review expiry.
* `build/` collects PID-named files that no test removes (6 125 entries in the DGX tree at the start: `cfd-fault-result-*`, `*-agent-<pid>.lab`); harmless, noted.
* A host admits eight sessions for its life and a session now reviews one candidate: a client that iterates over candidates must restart the host after eight (AutoDesign's pool already does).


## Closing

* **XKB.** `/data/lab/.x/` is empty (the Xvfb binary writes its XKB files there; the harness removes them) and is ignored by `.gitignore` (`/.x/`, line 34). `tmp/mac_cycle_ref/` was not touched.
* **Scratch and worktrees.** `tmp/phase24a/` (ignored): logs of every run, the measurements, `SUMMARY.md`. The scratch git worktrees were removed.
* **Commits.** `4ee1380` digest of 23H (B2); `673c269` budget frozen with the result (C); `d09b95a` state machine (A); `6c1d244` `make verify`, open-section, local-stress (B); `d28e103` timer margins of the new tests; `0e1dd11` sanitize mode uses Clang;
  `a7bcf61` toolchain stamp of the build directories. All forward-only on `main`, no threshold lowered. The three `make verify` runs are on `a7bcf61`; the commit of this report that follows changes only `docs/` and one comment of the `Makefile`.

