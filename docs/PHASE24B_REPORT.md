# Phase 24B report: verification levels, section correction, the product model for verdicts

Scope: no change to the user interface sources. The phase builds the model and the API that UI-2 will use ([PHASE24B_HANDOFF.md](PHASE24B_HANDOFF.md)). Base: `6e107f3` (the Mac -> DGX synchronization that contains the final 24A commit `0f4a87c` and the UI-1 commits).

## What was done

| part | result | commit |
|---|---|---|
| 0.2 inertia of the section at the old value (3.08 %) | corrected; no certification state and no global gate changed | `8fca902` |
| D formatting, measurement of geometry | one C formatting library, measures snapped to the kernel; cause of "19.999987 mm" found and fixed | `7cc5936` |
| 0.1 verification levels | `make verify-fast`, `make verify` in parallel lanes, definition of "done" documented | `4c8f49b` |
| A, B, C requirements, verdict / margin / confidence / scope, variants, LAB 17 | records, Command Core, API v2, B5 against AutoDesign, B6 canonical cases | `c219af2` |
| E solves in worker threads | job module, `solve.start|status|cancel`, ThreadSanitizer gate | `963cf24` |
| closing | `draft.save_as_variant`, demo project, thread audit as a test, factorizations that can be cancelled, docs, handoff | see the list at the end |

## 0.2 The inertia fix: impact measured before the change

The cross-fidelity comparison declared the second moment of area with the web at its **old** value (the nominal `tw`), not at the physical clear web, so a shell idealization of an I section was compared with a
beam whose inertia was 3.08 % different (reported in 24A). The rule of the phase: measure the impact on the four designs audited in 23E to 23G first; stop if a certification state or a global gate changes.

Measured on box-291f30f1, box-85b1431c, ibeam-22be8333 and ibeam-f77f7cc9, both load cases, Beam F1 / Shell F3 / T10 F4, **276 comparison pairs**, the old and the new binary on the same designs:

| | before | after |
|---|---|---|
| classification of a pair | AGREEMENT / ... | **0 pairs change** |
| preconditions and flags | | **0 change** |
| measured relative difference of every row | | identical (to the digit) |
| box sections (291f30f1, 85b1431c) | | **no row changes at all** |
| I sections: `allowance_model` of mass and of the second moments (24 values) | 1.3 % (mass), 1.6 to 1.8 % (second moment about y), 3.5e-5 to 4.8e-5 (about z) | 1e-9 (mass), 1e-6 (second moments) |

So the fix tightens the **declared model allowance** of the I sections to what the measurement actually shows (the measured differences were already 1e-14 to 1e-13: the old allowance was hiding nothing, it was
just wide) and changes nothing that a certification decision rests on. Reference values updated with the reason in the test (`tests/test_open_section_agent.py` asserts the tight allowances) and
[CROSS_FIDELITY_VERIFICATION.md](CROSS_FIDELITY_VERIFICATION.md). The measurement files are in `tmp/phase24b/inertia-measure/` (ignored) and are reproduced by `compare.py` there.

## 0.1 Verification levels: measured

`make verify` used to be `make test` followed by the sequential matrix of `tools/validate.py` (release, debug, sanitize): 5 h 04 min. It is now two levels ([DEVELOPMENT.md](DEVELOPMENT.md), "Definition of done").

**Components, before.** Measured in Phase 24A on the DGX (three consecutive runs, 18 298 / 18 263 / 18 245 s): release 2 012 s (34 min), debug 8 834 s (147 min), sanitize 6 408 s (107 min). The longest steps:
`local_stress` (debug 5 465 s, sanitize 3 625 s, release 1 230 s), the C suites (`core`: debug 1 946 s, sanitize 1 405 s), `autodesign_driver` (204 s release, 915 s debug, 909 s sanitize). `make test` alone takes about
7 minutes on a quiet machine. The per-step times of every run are the `TIMES` line and the ledger `build/current-validation.json`; a matched re-measurement of the base commit `6e107f3` (the same matrix, run in an isolated copy while this phase was being developed) was stopped after its release and debug modes so as to leave the machine to the
closing run. What it measured agrees with 24A to within 2 %: release 2 017 s (24A: 2 012), debug-core 1 967 s (1 946), release `local_stress` 1 234 s (1 230), debug `autodesign_driver` 927 s (915).

**`make verify-fast`**, measured on the clean tree at the commit that closes the code of the phase, 20 cores, another five-hour matrix running in a different tree: **1 210 s (20 min 10 s)**, target 30 min.
The C suites in the CUDA build (`make CUDA=1 test test-cuda`) 1 054 s; the 44 fast steps of `tools/validate.py --fast` in release 156 s. No test was removed to get there: what the fast level leaves out is listed (the three
slow workflows, debug and sanitize, the light theme of the native acceptance, the ThreadSanitizer gate) and all of it is in `make verify`.

**The cut of `make verify`** (`tools/verify.py`): the sequential matrix is split into nine lanes (three `local_stress`, two C-suite lanes, two lanes for the rest in debug and sanitize, one for all of release, one for the
ThreadSanitizer gate), each in its own copy of the commit, scheduled by the memory they declare, and checked against `tools/validate.py --dry-run`: a step that no lane ran fails the run. The longest single step
of the matrix (debug `local_stress`, 91 min) bounds the wall time from below. Evidence from the development: the release lane alone took 12.5 min in parallel against 33.5 min in sequence.

**The closing run** of `make verify`, **5 533 s (92 min)** against 18 300 s, is below ("The closing run of `make verify`"). The commit that adds it follows the verified commit `c18ec66` and changes nothing but documentation.


## Gates

| gate | result |
|---|---|
| B5 core against AutoDesign on the six global gates of the Box `box-85b1431c` | **6 of 6 agree number for number** (verdict, value, band, conservative end); table in [REQUIREMENTS.md](REQUIREMENTS.md); `tests/test_requirement_autodesign.py`, report `build/requirement-autodesign.json` |
| golden vectors | 41 vectors generated from `tools/autodesign/certification.py`, read by the C test and checked by Python (`tests/test_requirement_golden.py`) |
| B6 canonical cases (HARD GATE) | stress on an analytic case, buckling factor on the strip, displacement, insufficient evidence -> UNDETERMINED, band that straddles the limit -> UNDETERMINED never MEETS: `tests/test_requirement.c` (B6a to B6e) and `tests/test_requirement_agent.py` (the same rules against `certification.py` on a real refinement study) |
| ThreadSanitizer (HARD GATE) | **clean** with gcc 13 on aarch64 (`setarch -R`), canary reported, `tests/test_job.c --quick` and `tests/test_jobs_agent.py`; no suppressions; `make tsan` |
| AddressSanitizer + UndefinedBehaviorSanitizer on the new C tests | clean (`test_format`, `test_variant`, `test_requirement`, `test_job`) |
| cancellation at random instants, project always consistent | 60 random instants over a 1 s solve: cancelled or finished, never anything else; hash of the live project unchanged; median latency 2 ms |
| thread-safety audit | `tests/test_thread_audit.py`: two shared mutable objects in the whole solver tree, both handled; a guard against new ones |
| hosted-UI and layout gates | read the demo project and do not get worse (75 states, 575 audited states) |

## Decisions of the model, and why

The three subjects Opus was asked to review before implementation (requirement and verdict, variants against drafts and sessions, the thread-safety contract) each produced decisions that changed the design; the
coordinator kept responsibility for every choice below.

1. **The model hash stops covering what the user *wants*.** `lab_definition_hash` hashed the whole manifest, including `LAB`, `NEXT`, the verification studies and, now, requirements and variants: creating a requirement or a
   variant would have staled every result. It is now the hash of the *model*. A verification result is made stale by its own verification record, compared when the evidence is read. Staleness is decided when a result is
   read, never when it arrives; results are found by (study, hash of the definition), not by variant name.
2. **The verdict is the conservative logic of AutoDesign, ported, not reinvented.** `MEETS` only if the conservative end of the band satisfies the limit, `FAILS` only if even the optimistic end violates it, else `UNDETERMINED`; a single
   solve is never a verdict. Two implementations of one rule are kept equal by golden vectors generated from the Python one, and a plan to delete the Python port is in the handoff.
3. **Confidence is its own axis**, `CONVERGED` defined as "evidence good enough for a verdict" (not the `GOOD` of `LabNumericalConfidence`, which asks more), `VERIFIED` = `CONVERGED` + the validity checks. Each level comes with a
   sentence generated from the data.
4. **Scope is generated by the core, not supplied**, and the title is built from it: the title cannot claim more than the experiment covered. A bug found by the first real recording is the proof that this is worth a test: a stress
   title was cut mid-phrase and lost "shear excluded"; now every phrase of a title is checked to be whole.
5. **Margin is a ratio with a band** (limit/value for <=, value/limit for >=); temperature, which has no natural zero in kelvin, is a difference.
6. **A variant is a set of parameter overrides**, by parameter ID, nothing else; loads and supports are shared and the response says so. Materialization is one function (clone, write, re-evaluate once) used by compare, solve and promote.
   `variant.compare` never solves. Promotion is one undoable command with the former baseline kept as a variant.
7. **A proposal of an agent becomes a variant by an *edit of the draft*** (`draft.save_as_variant`), not by a new session state: the candidate the session reviews is "add this variant". The 24A machine (70 transition pairs) is untouched.
8. **Solves in threads, but only on a snapshot**: the worker never sees the editor or a session; the memory budget is a number read on the calling thread; the result is published by a release store and taken once; staleness is
   read, not marked; `solve.status` is a control call. The only shared mutable state in the solver tree was one budget override (now atomic) and a registry that only the authoritative thread touches.
9. **One authoritative thread stays the rule of the host**: the session state machine and its audit are unchanged; a running job reserves an experiment of the session's budget, a failed or cancelled one gives it back.
10. **The levels of verification keep the coverage**: `make verify` is the old matrix cut into lanes, checked against the list of steps, with a private copy of the tree per lane.

## Found along the way

* The cause of "19.999987 mm": the Measure tool read a ray/surface hit through the float32 camera projection; the snap to the kernel's vertices and the rounding to the kernel tolerance are now in the core.
* The first latency measurement of a cancel (3.7 s in the solve of the fine Box) showed that the incomplete and the direct factorizations had no poll; they have one now (19 ms; 23 to 43 ms inside the finest buckling level).
* The first recording of a refinement study showed a progress bar stuck at 35 %: the inner solver stages overwrote the level. Progress is now (levels finished + stage) / levels with the level in progress.
* gcc `-Werror` at `-O1` finds format-truncation warnings that `-O2` does not; new code is compiled at `-O0`, `-O1` with sanitizers and with clang before a commit.

## Open items

* The native window has its own synchronous solve path; moving it to `lab_job_*`, and the Mac cycle for the verification tooling, are outside this phase (no UI change was allowed).
* AutoDesign still has its own Python port of the verdict rules (plan in the handoff).
* Evidence belongs to the session that computed it, and a session admits 8 experiments: a screen that shows all requirements of a design needs its own result lookup (`lab_requirement_evaluate` takes a callback) or several sessions.
* Linearized stress requirements are accepted and report `SOURCE_UNAVAILABLE` until a stress classification source is attached to the study.

## The closing run of `make verify`

Commit `c18ec66` (clean tree), the DGX (20 cores), run once at the end of the phase: **PASS, 138 steps in 9 lanes, 5533 s wall (92.2 min)**, against 18 300 s (5 h 04 min) for the sequential matrix of Phase 24A, with the machine otherwise idle. No step missing from any lane (`missing: []`: every step the sequential matrix lists was run and passed).

| lane | mode | steps | seconds |
|---|---|---|---|
| `debug-stress` | debug | `local_stress` | 5530 |
| `sanitize-stress` | sanitize | `local_stress` | 3696 |
| `debug-core` | debug | `core` | 2129 |
| `sanitize-core` | sanitize | `core` | 1617 |
| `release-stress` | release | `local_stress,requirement_autodesign` | 2307 |
| `debug-rest` | debug | `quick-workflows,autodesign_driver,native` | 1737 |
| `sanitize-rest` | sanitize | `quick-workflows,autodesign_driver,native` | 1923 |
| `release-all` | release | `core,quick-workflows,autodesign_driver,native,generators` | 1208 |
| `tsan` | release | `tsan` | 156 |

The lane that bounds the wall time is the one the design expected: debug `local_stress` (92 min). The lanes ran side by side; the sum of the steps is larger than the wall time because they overlap.

Explicit skips, said by the steps themselves (the same as in the sequential matrix, which builds without CUDA): the five CUDA-only tests and the optional CUDA beam/shell equivalence in the release, debug and sanitize C suites. The CUDA tests ran in `make verify-fast` (CUDA build) in this phase. Nothing else was skipped.

### Duration of every component

Seconds of each step, measured in the closing run (steps of the three modes overlapped in time, so a step can be slower than alone: the numbers are conservative).

| step | release | debug | sanitize |
|---|---|---|---|
| `local_stress` | 1298 | 5523 | 3660 |
| `core` | 542 | 2128 | 1615 |
| `autodesign_driver` | 371 | 1163 | 1263 |
| `requirement_autodesign` | 986 |  |  |
| `fluid_transfer_agent` | 63 | 151 | 216 |
| `tsan` |  |  |  |
| `native-dark-structural-` | 34 | 95 | 82 |
| `autodesign_pool` | 33 | 84 | 80 |
| `boundary_agent` | 23 | 45 | 42 |
| `fidelity_agent` | 23 | 30 | 41 |
| `build` | 22 | 6.9 | 34 |
| `native-light-structural-` | 30 |  |  |
| `nonlinear_agent` | 7.1 | 23 | 29 |
| `fluid_agent` | 12 | 24 | 18 |
| `compute_agent` | 7.7 | 19 | 21 |
| `jobs_agent` | 8.0 | 21 | 15 |
| `verification_agent` | 4.3 | 11 | 19 |
| `open_section_agent` | 7.7 | 19 | 19 |
| `agent_sessions` | 7.1 | 7.5 | 7.3 |
| `autodesign` | 1.8 | 6.0 | 7.3 |
| `reduced_agent` | 2.9 | 6.6 | 6.8 |
| `thermal_agent` | 3.1 | 6.2 | 4.1 |
| `native-dark-fluid-` | 4.2 | 3.3 | 3.7 |
| `native-light-fluid-` | 3.2 |  |  |
| `native-dark-cad-` | 1.3 | 2.0 | 1.5 |
| `requirement_agent` | 0.8 | 1.7 | 1.3 |
| `structural_agent` | 0.5 | 1.5 | 1.6 |
| `native-light-cad-` | 1.4 |  |  |
| `native-dark-agent-` | 1.3 | 1.0 | 1.1 |
| `agent_providers` | 1.0 | 1.2 | 1.0 |
| `native-light-agent-` | 1.2 |  |  |
| `native-dark-electrical-` | 1.0 | 1.1 | 1.1 |
| `native-light-electrical-` | 1.0 |  |  |
| `native-dark-thermal-` | 0.9 | 1.0 | 0.9 |
| `native-light-thermal-` | 0.9 |  |  |
| `native-dark-mechanics-` | 0.8 | 0.8 | 0.8 |
| `native-light-shell-` | 0.8 |  |  |
| `native-dark-foundation` | 0.7 | 0.7 | 0.8 |
| `native-light-foundation` | 0.8 |  |  |
| `native-light-mechanics-` | 0.8 |  |  |
| `native-dark-shell-` | 0.7 | 0.7 | 0.8 |
| `autodesign_campaign` | 0.6 | 0.6 | 0.6 |
| `agent_protocol` | 0.3 | 0.3 | 0.4 |
| `thermal_fem_agent` | 0.1 | 0.1 | 0.2 |
| `portable_golden` | 0.1 | 0.2 | 0.2 |
| `advanced_fluid_agent` | 0.1 | 0.1 | 0.1 |
| `agent_schema` | 0.1 | 0.1 | 0.1 |
| `requirement_golden` | 0.1 | 0.1 | 0.0 |
| `check_portability` |  |  |  |
| `local_verification` | 0.0 | 0.0 | 0.0 |
| `submodel_validation` | 0.0 | 0.0 | 0.0 |
| `generate_fluid_records` |  |  |  |
| `generate_verification_records` |  |  |  |
| `generate_thermal_fem_records` |  |  |  |
| `verify_vendor` |  |  |  |
| `generate_structural_records` |  |  |  |
| `generate_thermal_records` |  |  |  |
| `generate_shaders` |  |  |  |
| **sum over steps** | **3512** (49) | **9393** (40) | **7230** (40) |

Other steps: 155 s (9).

## Commits

* `8fca902` Phase 24B-0.2: the cross-fidelity comparison declares the I section with its physical clear web
* `7cc5936` Phase 24B-D: one display library for the interface and the API; measuring snaps to the kernel's vertices
* `4c8f49b` Phase 24B-0.1: verification levels - verify-fast during the work, verify in parallel lanes once per phase
* `c219af2` Phase 24B-A/B/C: requirements, verdict / margin / confidence / scope, variants, LAB 17
* `963cf24` Phase 24B-E: solves in worker threads - job module, API v2 solve.start / solve.status / solve.cancel, ThreadSanitizer gate
* `a9dcd78` Phase 24B: draft.save_as_variant, demo project with requirements / evidence / variant, thread-safety audit as a test
* `6c44d77` Phase 24B: the factorizations poll the job's stop request; docs for requirements, variants, asynchronous solves, LAB 17
* `386e64e` Phase 24B: honest progress of a refinement study, verdict titles never cut, confidence sentence at the requirement
* `f140f88` Phase 24B: the stop poll of the factorizations is a thread-local hook (lab/stop.h), not a link to the job module

