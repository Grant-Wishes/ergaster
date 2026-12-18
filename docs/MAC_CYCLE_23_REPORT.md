# Mac cycle 23 — product validation of Phase 23H-close on macOS

Date: 21 October 2026. Starting point: `ec1e0f6` (Phase 23H-close, developed on the DGX Spark). This cycle brings the repository to the Mac mini, builds and tests it
with clang, compares it number by number with the DGX, validates the product (window, projects, workspaces), draws the nonlinear paths in ANALYZE, runs an agent scenario
through the Engineering API v2 against the open window, and returns the commits to the DGX. The hand checklist is [MAC_CYCLE_USER_CHECKLIST.md](MAC_CYCLE_USER_CHECKLIST.md).

**Result in one paragraph.** Everything builds with clang and `-Werror` and the whole `make test` passes on the Mac (final run at the commit that went to the DGX: exit 0 in 813 s, 102 invocations, 161 `PASS` lines). The first run found nine failing or
unbuildable targets, all in the newest (Phase 23) tests: three causes of portability (a header, a GNU-only linker flag, a memory budget), none a numerical error. A fourth finding is
numerical: Apple clang contracts `a*b+c` into fused multiply-adds by default and gcc in ISO mode does not, which moved the critical load factor of the strip by 4.9e-9 and changed
iteration counts; `-ffp-contract=off` on every host makes the two machines agree to 1e-14 on the quantities that matter. ANALYZE now draws the equilibrium paths. An agent that uses
only the API redesigned the Box wall thickness (discard 1.0 mm, commit 1.6 mm, undo, redo) while the window followed; that run exposed one UI defect, fixed.

## 0. Starting state and synchronisation

| Item | Observed |
|---|---|
| SSH | one host in `~/.ssh/config` (`dgx`), one matching entry in `known_hosts`: no ambiguity; `BatchMode` connection and read-only commands only |
| DGX `/data/lab` | HEAD `ec1e0f66529c4ff55f095dd5d560756b967e0384`, branch `main`, `git status` clean, no stash, one worktree, no build/test/python process of the project running |
| DGX toolchain | Linux 7.0 aarch64 (NVIDIA GB10), gcc 13.3.0, Python 3.12.3, GNU Make 4.3, 20 cores, 121 GB |
| Old Mac copy | `~/Desktop/lab/laboratory-phase15`: a git repository, clean, `main` at `a9af44c` ("AutoDesign external optimization harness"), 65 commits behind, `origin` = a bundle file; `build/` (1.1 GB, with the Phase 15 `Ergaster.app`) and `.local/` (81 MB) ignored; also `laboratory-phase6-ready` (older, untouched) |
| Decision (0.3) | the copy is a clean repository whose HEAD is an ancestor of `ec1e0f6`: remote `dgx` (`dgx:/data/lab`) added, `git fetch dgx main`, `merge --ff-only` to `ec1e0f6`, **in place** (no new clone). The old `build/` was renamed `build.phase15/` (locally excluded from git, so the Phase 15 app is still there) and `.local/` was left alone |
| Mac | macOS 27.0.1 (26A434), Apple M4 (10 cores), 16 GB, Apple clang 21.0.0 (clang-2100.3.34.2), Xcode Command Line Tools at `/Applications/Xcode.app/Contents/Developer`, Python 3.13.3, GNU Make 3.81, git 2.54.0 |
| Scratch | Mac: `tmp/mac_cycle/` (ignored by git). DGX: `/data/lab/tmp/mac_cycle_ref/` only (a `git archive` of `ec1e0f6`, built there with gcc, plus logs) |

Documents read: the 23H, 23G and 23D handoffs, the AutoDesign certification policy, the Engineering API v2 and structural nonlinear documents, the Phase 16 and 6B Mac reports and
the macOS validation plan (what earlier cycles verified: 62 C executables, 13 public workflows, release/debug/ASan+UBSan, eight native acceptance families in three themes, the
cross-platform table, the agent workflow against the open window).

**Warning for projects saved by the Phase 15 application:** they do not open with the current version (forward-only formats, current project format `LAB 16`, nonlinear payload
`LABNL004`; no readers, no migration). The checked-in example `examples/cfd-wall-transfer.lab` had the same problem (format 14) and was brought to `LAB 16` in this cycle (see B3).

## A. Build, tests and portability

### A1 — build
Full build of `all` with Apple clang, the project flags and `-Werror`: **0 warnings, 0 errors** (5 s on 10 cores). Nothing was silenced.

### A2 — `make test`
First clean run on the Mac (`make -k test`, 7 min 24 s): **nine targets failed or could not be built**, all in the Phase 23 family:

| # | Target | Cause | Fix (root cause, no threshold touched) |
|---|---|---|---|
| 1–6 | `test_reduced_structural`, `test_reduced_failures`, `test_shell_offsets`, `test_arc_length`, `test_nonlinear_stability`, `test_nonlinear_shell_solve` (compile) | `mkdtemp` is declared in `<unistd.h>` by Apple's SDK (glibc: `<stdlib.h>`); the tests relied on the glibc layout | `#include <unistd.h>` in `tests/reduced_fixture.h`, which all six include |
| 7 | `test_nonlinear_shell_failures` (link) | `-Wl,--wrap=malloc,...`: Apple's `ld` has no `--wrap` | it becomes a `FAULT_TEST`: allocation failures are injected by compile-time redirection of the project objects, which every other fault test already used on both linkers |
| 8 | `test_ldlt_production` (link) | `-Wl,--wrap=lab_ldlt_solve_refined` | the two driver files that call it are compiled with the call renamed to a spy defined by the test (`SPY_OBJ` in the Makefile); no linker feature |
| 9 | `test-thin-wall` (runtime, line 77) | `MEMORY_BUDGET_EXCEEDED: 5.08 GiB estimated ... budget 4.00 GiB`: the mesh-only I-beam check (306 k nodes, quadratic) exceeds the default solve budget of a 16 GB machine (outside Linux the budget is half of the physical memory). A statement about the host, not about the mesher | the check states the budget it needs (`lab_structural_set_memory_budget_mb(8192)`, reset afterwards); every assertion and tolerance is unchanged |

**The numerical finding (`-ffp-contract`).** With the first fixes the suite passed (exit 0) but its output differed from the DGX in places that should not differ: `test_ldlt` printed a
skyline profile of 3314 where the DGX prints 3324 for the same strip tangent, iteration counts of the iterative solvers differed, and so on. Building one test with
`-ffp-contract=off` made its output identical to the DGX's. Apple clang defaults to `-ffp-contract=on` (and fuses on arm64); gcc with `-std=c17` never fuses. The measurement of the critical
load factor of the perfect strip (`tools/mac_cycle_numeric.py`) shows what is at stake: 

| Mac build | EQUAL | ≤ 1e-9 | residuals / solver-tolerance evidence | outside tolerance | strip critical load factor against the DGX |
|---|---:|---:|---:|---:|---|
| `-ffp-contract=on` (clang default) | 4496 | 1732 | 883 | **26** | **4.9e-9** (1.0051685769 against 1.0051685818) |
| `-ffp-contract=off` | 6283 | 550 | 304 | **0** | **0** |

**Decision: `-ffp-contract=off` on every host** (`CFLAGS_PLATFORM` in the Makefile). Reasons: (i) the declared tolerance of the cycle (1e-9) is violated by a headline quantity
without it; (ii) the localization of a critical point amplifies last-bit differences, so the discrepancy is not a harmless round-off; (iii) the project already forbids contraction on
CUDA (`--fmad=false`); (iv) gcc in ISO mode already behaves this way, so the DGX build does not change. Cost: not benchmarked as such (the earlier Mac runs without the flag were partial and are not comparable); the complete suite takes 14 min with it, and the solves of the demo project run in seconds.

**Suite counts.** Final run on the Mac: `make -k test` at the final commit: **exit 0, 813.4 s, 102 invocations, 161 `PASS` lines, 1 `SKIP` line** (the first Mac run, 443.9 s, ended with exit 2 and 73 invocations). DGX at `ec1e0f6` (gcc, scratch copy): exit 0, 995 s, 100 invocations, 158 `PASS` lines. The Mac at the final commit has
two more invocations and three more `PASS` lines: `test_nonlinear_curves` (part C, 2 lines) and `tests/test_agent_scenario.py` (part D, 1 line). DGX at the final commit (part E): exit 0, 982 s, **102 invocations, 161 `PASS` lines**, the same as the Mac. Every `PASS` line of the DGX is present on the Mac (`tools/compare_test_logs.py` pairs every invocation and
finds no structural difference). The five CUDA-only tests (`test_compute --require-cuda`, `test_compute_domains` in CUDA mode, `test_cuda_launch`, `test_sst_cuda`, `tools/validate_cuda.py`)
are **skipped and counted**: `make test` prints `SKIP CUDA: 5 CUDA-only tests not run on this build`, and `make CUDA=1` on macOS stops with an explicit message instead of failing at `nvcc`.

The 24 Python public-interface workflows of `tools/validate.py` (outside `make test`), Mac and DGX: Mac after the fixes of the cycle **21 of 24 pass** (before them 14: three tests asserted `document_version == 15`, `test_fluid_transfer_agent` used a stale example, three AutoDesign tools read `/proc`);
DGX scratch copy, same commit, no fix: **17 of 24 pass**. The three that still fail on the Mac: `test_agent_schema` (the frozen schema digest was not refreshed after Phase 23H — an API-owner decision, not taken here),
`test_open_section_agent` (stale expectation of a +3.08 % shell-over-beam inertia difference: since the clear-web shell offsets the shell agrees with the beam to 1.5e-14; fails identically on the DGX) and `test_local_stress`
(its solve needs 10.4 GiB against the 4 GiB budget of a 16 GB Mac: `MEMORY_BUDGET_EXCEEDED`, a resource limit; it passes on the DGX in 1 226 s). One further DGX-only observation: `test_nonlinear_agent` failed on the DGX in the
matrix and in 1 of 3 reruns (`structural.result.summary` against the stored solve data) and passed 4 of 4 times on the Mac; the cause was not found in six debug repetitions.

### A3 — sanitizers
`-O1 -fsanitize=address,undefined`, `detect_stack_use_after_return=1`, `halt_on_error=1` (macOS has no LeakSanitizer): 28 invocations — `test_ldlt`, `test_ldlt_production`, `test_thin_wall`,
`test_nonlinear_curves` (both modes), `test_nonlinear_shell`, `test_nonlinear_shell_accuracy`, `test_nonlinear_shell_solve` (benchmark, plate, limit, determinism), `test_nonlinear_stability`,
`test_elastica`, `test_nonlinear_shell_failures`, `test_arc_toy`, `test_arc_length` (c1, c2, c4, storage, refusals), `test_reduced_structural`, `test_nonlinear`, `test_structural` and the five Python API tests (`nonlinear_shell_agent`,
`nonlinear_stability_agent`, `arc_length_agent`, `arc_length_demo`, `agent_scenario`) against the sanitized `labctl`: **28 of 28 pass, 0 sanitizer diagnostics**.

### A4 — Mac against DGX
Two instruments. (1) `tools/compare_test_logs.py` pairs the output lines of the two `make test` logs and compares every number: the two final `make test` logs, 102 invocations paired with no structural difference: 4 912 numbers compared, **3 820 identical**, 1 within 1e-9, 35 equal
to the last printed digit (the log cannot tell them apart), 532 round-off diagnostics (residuals, errors against an exact value of zero, force imbalance of a rigid motion: digits that no two compilers
share), 48 iteration-like counts, 435 timings ignored, and **41 others**, all explained below (37 + 1 in the two element tests, one displacement *difference* of 7.5e-7 that differs by 1.4e-12 absolute, one count of refined solves, one count of factorizations). (2) `tools/mac_cycle_numeric.py measure` writes the Box gates, the nine demo studies and the arc-length curves at
full precision on each machine (7 137 quantities); `compare` classifies them. Tolerance 1e-9 relative on physical quantities, exact on integers and strings (inertia, counts, DOF, hashes).

| Group (requested) | Source | Result |
|---|---|---|
| 23C validations: objectivity, linear limit, plate, cantilever strip | `test_nonlinear_shell`, `_accuracy`, `_solve benchmark/plate/limit/determinism` | 870 numbers: 438 identical, 1 within 1e-9, 12 equal to the printed digit, 381 round-off diagnostics, 38 others (37 in `_accuracy`: the "raw" force of the rigid-motion and small-rotation cases, whose exact value is zero — 4e-1 against 8e-9 are both round-off of a quantity that must vanish, and the scaled criterion, marked `*`, passes everywhere; 1 in `test_nonlinear_shell`: the stress of a rigid rotation, 3.6e-8 against 4.8e-8, exact value zero) |
| 23D elastica | `test_elastica` | 129 numbers, **129 identical** |
| 23D S1/S2/S3 critical bracket, inertia, stability | `test_nonlinear_stability` | 669 numbers, **669 identical** |
| 23H C1, C2, C4 | `test_arc_length c1/c2/c4` (printed) and the `%.17g` curves of `test_arc_length` (6 118 values) | printed: 283 identical, 1 at print resolution, 3 diagnostics. Curves (437 increments of C1, C2 and C4, 435 accepted): largest relative difference per column **load factor 9.6e-12, largest displacement 9.1e-12, reaction 9.6e-12, arc length 1.25e-11**; `dλ/ds` 5.7e-9 (it carries the Newton tolerance); the residual column differs at its noise floor (1e-11 against 2e-10) |
| 23H closed-form systems | `test_arc_toy` | 267 of 268 identical; one count: 531 against 530 factorizations of a path with 83 increments (78 accepted, 5 rejected, same termination) |
| LDLT inertia | `test_ldlt`, `test_ldlt_production`, and 463 `negative_eigenvalues` values of the measurements | **inertia identical everywhere**; profiles identical (3324 / 3322); one count in `test_ldlt_production` (refined solves 604 against 605) |
| Structural modal, T10 | `test_t10` (365.071601 Hz, tip 3.00340009e-06 m) | all physical values identical; the relative error against the analytic value differs in its 9th digit |
| Shell strip, linear buckling, open section | `test_reduced_structural`, `test_open_section`, `test_shell_offsets`, ... | 409 of 426 identical; 1 at print resolution; 16 diagnostics |
| Global gates of the Box box-85b1431c (W 25, H 51.4, tw = tf = 1.4 mm, 139.104 g) | `mac_cycle_numeric` through the AutoDesign `Evaluator`, shell levels F2 (10 mm) and F3 (5 mm) | table below |

| Quantity (F3, 5 mm shell) | Mac | DGX | relative difference |
|---|---:|---:|---:|
| mass | 0.139104 kg | 0.139104 kg | 0 |
| vertical section displacement | 1.13701058081 mm | 1.13701058081 mm | 0 |
| lateral section displacement | 3.51618514625 mm | 3.51618514625 mm | 0 |
| nominal support stress, vertical / lateral | 90.976598 / 138.017686 MPa | identical | 0 |
| first modal frequency | 449.754905505 Hz | 449.754905505 Hz | 0 |
| linear buckling factor, vertical / lateral load | 15.2544627633 / 2.93598357529 | identical | 1.3e-15 / 8.3e-15 |
| axial compression, linear buckling factor | 29.4930579792 | 29.4930579792 | 6.1e-15 |
| perfect strip, critical point 1 (SIMPLE_BIFURCATION), λ_c | 1.00516858178 | 1.00516858178 | 0 |
| Box 5 mm axial, critical points 1 and 2 (MULTIPLE_BIFURCATION, cluster) | 29.7725349467 / 30.9672043838 | identical | 0 |
| Box 5 mm axial, final largest displacement | 0.77610686435 mm | 0.77610686435 mm | 1.4e-16 |

(F2 values likewise: every row identical to 4e-15 or exactly.) The full table of 7 137 quantities: 6 283 identical, 550 within 1e-9, 173 residuals (all below 1e-6, bounded by the solver tolerances) and 131
`step_jump` / `dλ/ds` evidences of the last converged increment (differences up to 8.6e-7, which carry the Newton tolerance of that increment: force 1e-7, displacement 1e-8), **0 outside tolerance**.
What still differs between the two machines is therefore only what a solver tolerance or a library function defines: the trigonometric functions of Apple's libm and glibc differ in the last bit and are
the source of the "raw" diagnostics of `test_nonlinear_shell_accuracy`.

## B. Product validation

### B1 — the native application (Cocoa / Metal)
* **Native acceptance** (`tools/run_native_macos.py`, the real Cocoa/Metal harness): the eight families in the three themes, **24 runs, 24 pass, 0 `FAIL` lines**: foundation 31, CAD 46, mechanics 58,
  electrical 109, agent 16, thermal 22, **structural 144** (96 on the DGX before this cycle: +48 for the chart, the list scrolling and the project opening), fluid 47 checks, Dark, Light and System (1 419 checks in total).
* **Themes and fonts:** Dark, Light and System are exercised by the acceptance and visible in the screenshots (`tmp/mac_cycle/screens/`: Inter for text, Roboto Mono for numbers; System follows the macOS appearance, light on this Mac).
* **Projects:** `examples/nonlinear-arc-length-demo.lab` opens in the application (acceptance and the live runs of part D) and with `labctl` (9 studies, 9 regions, 13 loads, 6 nonlinear records); all 18 `examples/*.labscript` run
  and save. `examples/cfd-wall-transfer.lab` did **not** open (format 14): fixed, see B3.
* **Workspaces:** BUILD (both parts rendered, "Unsaved changes" after the agent's commit), SIMULATE (structural workflow, nine studies), ANALYZE (chart, results list, Numerical Quality), AGENT (sessions, review pane) were
  all driven and photographed; WIRE and CODE are covered by the electrical and mechanics acceptance. No mouse automation was used by me; the hand checklist covers what only hands can do (physical mouse, trackpad,
  Retina — **no 2× display is available**, so Retina remains unvalidated, as in Phase 16).

### B2 — capabilities since Phase 15 and how the UI shows them

| Capability | State in the UI | Where / what |
|---|---|---|
| Improved structural solver (direct LDLT, PCG preconditioners, T10, AUTO) | visible and usable | study fields in the Inspector (element order, preconditioner, tolerance); the result panel prints the solver (LDLT / PCG), its iterations and residual |
| Beam / shell / linear buckling | visible and usable | study idealization + section / frame records in the Inspector; ANALYZE shows reduced-model fields, mode shapes and the buckling factor with its critical resultant |
| AutoDesign | **not visible** | external Python harness (`tools/autodesign`); nothing in `src/app` |
| NumericalEvidence | visible and usable | Verify study / Verify results / Numerical Quality panel (trend, levels, GCI, stress and mode status, every warning bit up to PARTIAL_PATH). The arc-length sensitivity study (kind 4, metric 11) is reachable by the API only |
| Load / support zones | visible and usable | ANALYZE views Load zone / Support zone (zone mean and maximum stress, "local stress remains unverified"); the zone record is in Advanced → Boundary region |
| Submodelling | visible and usable | "Local verification / Submodel", the Local submodel view with its interface-balance text, the record in Advanced |
| Certification states (`GLOBAL_PASS_LOCAL_UNVERIFIED`, ...) | **not visible** | they are produced by AutoDesign; the window shows only the generic "unverified" texts and warnings |
| Nonlinear stability | **visible and usable (new)** | before: one text line; now the chart with STABLE / UNSTABLE styled stretches and the termination banner |
| Arc length | **visible and usable (new)** | settings: Advanced → Nonlinear record in the Inspector (the arc-length fields are generated from the record catalogue like the others; "More fields" pages through them); results: the chart |

### B3 — defects

Fixed in this cycle (each with a test or an acceptance check):

| # | Defect | Fix |
|---|---|---|
| F1 | six Phase 23 tests did not compile on macOS (`mkdtemp`) | include |
| F2 | two tests used the GNU linker's `--wrap` | compile-time redirection |
| F3 | `test_thin_wall` I-beam mesh refused by the 4 GiB default budget of a 16 GB Mac | explicit budget in the test |
| F4 | clang's default FMA contraction moved a critical load by 4.9e-9 and changed profiles and counts | `-ffp-contract=off` everywhere |
| F5 | the navigation list of SIMULATE / ANALYZE (nine studies in the demo) was longer than the window: its last rows were squeezed together and the **Nonlinear record was unreachable** | it scrolls with the wheel; a row that does not fit is not drawn (acceptance steps scroll and open the record) |
| F6 | a session opened by an external agent stayed invisible in the AGENT review pane while a finished one was shown (found by part D) | the pane follows the newest session when the shown one is finished |
| F7 | `examples/cfd-wall-transfer.lab` was still `LAB 14`: `tests/test_fluid_transfer_agent.py` failed **on the DGX too** | the manifest was brought to `LAB 16` (the six thin-wall fields appended); the test passes on the Mac. It is part of `tools/validate.py` and not of `make test`, which is why it went unnoticed |
| F8 | `make CUDA=1` on macOS failed at `nvcc`; CUDA-only tests were silently absent from `make test` | explicit error on Darwin; `SKIP CUDA: 5 ...` line |
| F9 | the first push to the DGX failed to build there: **gcc 13 `-Werror` rejected what clang accepted** in the new code — `-Wmisleading-indentation` (four places), `-Wformat-truncation` (a 16-byte buffer for a `%zu`), and `usleep`, which glibc does not declare under `_POSIX_C_SOURCE=200809L` — the other direction of portability | fixed (`nanosleep`, a 24-byte buffer, one statement per line); the DGX build and all 90 test binaries then compile with `-Werror`. This is the reason for step E4 |

Open, by priority:

| Priority | Defect | Note |
|---|---|---|
| P2 | **no node / DOF choice for the abscissa of the chart** (asked for in the specification, "nodo/DOF, o il controllo usato dallo studio"): the result keeps one displacement field (the final state of the last branch), not one per increment, so only the largest displacement, the arc length and the prescribed-displacement factor can be drawn | needs a new payload (`LABNL005`) that records a probe per increment; a numerical-capability change, outside this cycle. Consequence: the `+mode` and `−mode` branches, mirror images, coincide on the abscissa `|u|` |
| P2 | solves run on the main thread: a 12 s Box solve freezes the window (no progress, no cancel in the structural UI) | known since Phase 16; the observer callback and `LabComputeCancel` already exist in the solver |
| P2 | `session.cancel` on a session whose draft was applied rewrites its status to `Cancelled` (the AGENT list showed "Applied" until the scenario closed the session, then "Cancelled") | a polite client erases the outcome in the list; the project history keeps the commit |
| P3 | the memory budget outside Linux is half of the physical memory, not the available memory (4 GiB here): quadratic thin-wall meshes of 306 k nodes are refused on a 16 GB Mac | `host_statistics64` would give a better figure; `LAB_SOLVE_MEMORY_MB` overrides |
| P3 | long study names are cut in the left list (`Strip perfect, arc length, bot...`); the tooltip shows the full name only on hover | wrap or tooltip on every cut name |
| P3 | Retina 2× untested (no such display); IME composition untested | as in Phase 16 |
| P3 | AutoDesign and the certification states have no presence in the window | by design so far; an inventory item for the next UI cycle |

## C. Nonlinear paths in ANALYZE

A nonlinear shell result opens on the **equilibrium-path chart** (the older plots of the result — reaction, plastic strain, iterations, work, contact — are one click away, "Other views" / "Equilibrium path").

* **Axes:** load factor λ (or the reaction) against the largest displacement, the arc length, or the prescribed-displacement factor of a path-controlled result (the abscissa the study uses by default).
* **Stability:** STABLE solid green, UNSTABLE dashed red, UNKNOWN dotted grey — colour *and* line style; legend in the panel; the class of every increment decides the style of the stretch it belongs to.
* **Critical points:** one marker per kind (circle limit point, diamond simple bifurcation, square multiple bifurcation / cluster, ring with "?" indeterminate, vertical bar for the inertia change that stopped a load-controlled path),
  numbered; click one, or choose it in the list, for its type, λ_c, bracket and localization, the three tests (ρ, sign change of dλ/ds, inertia change) and whether they agree, the eigenvalues and near-degeneracy, the stored mode.
* **Branches:** fundamental and secondary chosen with chips (the others are dimmed, never hidden), labelled `F`, `+`, `−` at their ends, the start of a secondary branch marked; rejected attempts as small crosses on request.
* **How the path ended:** a banner coloured by the ending — **COMPLETE — LAMBDA_TARGET** (green, only for a requested stop with `complete = true`), **STOPPED at a critical point — the path is NOT complete** (orange, with the load-factor bracket),
  **PARTIAL path — the capacity of attempted increments was reached / arc length fell below its minimum / Newton did not converge** (red, with the cause), plus the unstable stretches and the failed or suspect branches in the text.
  `complete = false` never carries the green banner whatever the termination name says.
* **Design system:** the project's canvas, Inter / Roboto Mono, the Dark / Light tokens, the existing `lab_scientific_axes`, buttons and toggles; no new dependency. Code: `src/app/nonlinear_curves.c` (data and rules, no drawing),
  `nonlinear_curves_view.c` (drawing), the hook in `structural_editor.c`.
* **Tests:** `tests/test_nonlinear_curves.c` (synthetic: run splitting, rejected attempts, markers inside their bracket, COMPLETE / PARTIAL / STOPPED never confused; demo project solved in process: perfect strip with branch switch — 3 branches, one simple bifurcation at
  λ_c = 1.0051686, the fundamental unstable only above it, the secondary branches stable and mirror images; imperfect strip — no marker, all stable, λ reaches 1.3; partial path; load control stopped at the inertia change, bracket [1.004707, 1.005342];
  Box 5 mm axial — two critical points 29.7725 and 30.9672, both MULTIPLE_BIFURCATION, near-degenerate) and 48 native acceptance checks (chart state, controls, a click on a marker, axis switching, themes, the way back).
* **Screenshots** (window only, `tools/mac_window_shots.py`): `tmp/mac_cycle/screens/strip-perfect.png`, `strip-branch.png`, `strip-imperfect.png`, `partial-path.png`, `critical-stop.png`, `box-5mm.png`, `box-5mm-light.png`, `nonlinear-record.png`, `simulate-structural.png`.

## D. Agent scenario (Engineering API v2 only)

`tools/agent_scenario_box.py` (instructions in its docstring and in [EXTERNAL_AGENTS.md](EXTERNAL_AGENTS.md)); non-UI test `tests/test_agent_scenario.py` (coarse mesh, 10 s, part of `make test`). The real run (5 mm shell mesh, headless, 108 s):

| Step | What the agent did | Numbers |
|---|---|---|
| inspect | `project.inspect`, parts, parameters, section properties, studies, results, evidence | revision 2, 9 studies, Box wall 1.4 / 1.4 mm, section area 206.1 mm², 0 results, 0 evidence studies |
| baseline | linear buckling + arc length of the Box in axial compression on the committed design | linear factor **29.493**, arc length COMPLETE (LAMBDA_TARGET), first critical point **MULTIPLE_BIFURCATION at 29.773** (0.95 % above the linear factor), mass 139.10 g |
| draft 1 | `draft.create`, `parameter.set tw = tf = 1 mm`, `draft.diff`, the two solves, the load-factor target moved to 1.5 × the linear factor | linear **10.776** (0.365 ×), first critical point SIMPLE_BIFURCATION at **10.861**, mass 100.44 g (−27.8 %), arc length complete |
| compare / decide | baseline against draft; rule: first critical load ≥ 1.15 × baseline, mass ≤ +20 %, path complete | 0.365 × < 1.15: **`draft.discard`**; the live wall is still 1.4 mm |
| draft 2 | the same with 1.6 mm | linear **43.343** (1.470 ×), first critical point MULTIPLE_BIFURCATION at **43.676** (1.467 ×), mass 158.11 g (+13.7 %), arc length complete |
| evidence | `verification.study` kind 4, metric 11, three arc lengths (0.1, 0.05, 0.025) on the surviving candidate | first critical load 43.6764 at the three arc lengths, `path_complete` true, confidence FAIR, **`evidence_verified` false** (the decision says it is the rule, not a certification) |
| decide | rule passed | **`draft.commit`** (live revision 3) |
| undo / redo | `project.undo` and `project.redo` with `expected_revision` | the wall reads 1.4 mm, then 1.6 mm again |

**The window followed** (coarse-mesh live runs against the open application, one screenshot per step, `tmp/mac_cycle/screens/agent-live-*.png`): the session list gained "2 external / Ready" and the review pane showed the
structured diff (`tw` 1.4 mm → 1 mm, `tf`, the mesh sizes), Apply / Reject enabled and "The live project is unchanged by this draft"; after the discard "Rejected", live revision unchanged, status bar **Saved**; the next draft
likewise; after the commit "Applied", the live revision grew and the status bar read **Unsaved changes**; undo and redo advanced the revision twice. The first run showed one defect (F6): the pane kept showing the finished first session, so
the draft was only in the list; fixed and re-photographed. The concurrency model of [AGENT_ARCHITECTURE.md](AGENT_ARCHITECTURE.md) held: the agent worked on its own candidate, the project and the window changed only at `draft.commit`,
and a concurrent human edit would have been refused by the base-revision check (not exercised: no second writer was used).

## E. Return to the DGX

Procedure (no force, no history rewrite, nothing changed on the DGX outside the places the specification names):

1. **Recheck** of `/data/lab` before pushing: still `ec1e0f6`, `main`, `git status` clean, no build or test process.
2. **Push** of the Mac commits to the temporary reference `refs/sync/mac-main` (not a branch) of the DGX repository.
3. **Verification copy**: `git worktree add --detach /data/lab/tmp/mac_sync_check refs/sync/mac-main`; build and tests there with gcc 13:
   * **first attempt (`986a8d7`): it failed, and `main` was not touched.** gcc `-Werror` rejected four pieces of the new code that clang had accepted (finding F9 above); the Mac fixed them (`40d3104`), the reference was pushed again, the DGX built `all` and all 90 test binaries.
   * **second attempt (`40d3104`)**: `make -k test` **exit 0, 982 s, 102 invocations, 161 `PASS` lines**, the same counts as the Mac; compared with the Mac log number by number: 102 invocations paired, no structural difference, the 41 explained differences of A4 and nothing else.
   * **CUDA**: `tools/validate_cuda.py` on the GB10 GPU: **34 stages pass** (CUDA build, the eleven solver suites with `LAB_TEST_COMPUTE=cuda`, SST equivalence, invalid launch, refinement, the agent test, `compute-sanitizer` memcheck / racecheck / initcheck / synccheck on four binaries each, the debug build and its agent test). The script then stopped at its first native-acceptance stage because the fresh copy has no Xvfb sysroot; with the sysroot copied into the verification copy (the user agreed that the harness may write its temporary XKB files in the existing `/data/lab/.x`), the **four native CUDA acceptance stages pass**: structural Dark and Light 145 checks, fluid Dark and Light 41 checks (these include the new chart cases on Linux).
4. **Fast-forward**: `git merge --ff-only refs/sync/mac-main`: `main` moved from `ec1e0f6` to `40d3104`; a second, documentation-only increment (this file and the summary) followed the same way, after checking that it changes nothing but `docs/`.
5. **Cleanup**: the verification worktree and the reference were removed; `/data/lab/tmp/mac_cycle_ref/` (738 MB: the gcc build of `ec1e0f6` used for the references, the logs and measurements) is left in place for inspection and can be deleted.

## Deviations from the specification

* **0.3 in place.** The Phase 15 copy qualified for the fast-forward path, so no new clone was made; its old build was renamed, not deleted.
* **A4 "global gates of the Box"** are the gate quantities of the 23G audit evaluated at the shell levels F2 and F3 on both machines, not the multi-hour GPU audit (12 531 s per design) itself.
* **The control displacement of the chart** is the one recorded per increment; a node/DOF choice is not possible with the stored results (P2 above).
* **The 24 Python workflows** and the hand-only gates (physical mouse and trackpad, Retina) are reported where run; no mouse automation was used.
* **Roles used (CLAUDE.md):** the whole cycle was done by the coordinator; no `opus-architect` consultation (no architectural block) and no `haiku-worker` delegation (the mechanical steps were shorter to do and verify directly).
