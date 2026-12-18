# Phase 25A handoff: what the window should show, and what the next step (imperfections, GMNIA) needs

Written for whoever builds the next layer: the interface (UI-3 and after) and the nonlinear analysis that follows this one. Everything here is in the core and in Engineering API v2; nothing of the user interface was touched in Phase 25A
([PHASE25A_REPORT.md](PHASE25A_REPORT.md) has the numbers, [PLASTICITY_SHELL.md](PLASTICITY_SHELL.md) the formulation, [COLLAPSE_REQUIREMENT.md](COLLAPSE_REQUIREMENT.md) the requirement).

## 1. What the interface should show

### The collapse requirement and its verdict

* The verdict card of a `collapse_factor` requirement is the card of every requirement ([REQUIREMENTS.md](REQUIREMENTS.md)): verdict, margin with its band, confidence, **scope** (verified / not verified, in the core's words), the reason when it is `UNDETERMINED`.
  What is new is the **kind of evidence**: a collapse series is *clean* (a limit point or the exhaustion of the plastic strain at every level: a band and a conservative end) or *censored* (a lower bound only, flagged `lower_bound` and with the scope
  code `collapse_lower_bound`). Show a lower bound as "at least X", never as "X". A censored series never says `FAILS`.
* Next to a buckling factor requirement of the same member, show **both numbers** when both exist: the linear buckling factor says where the perfect elastic structure bifurcates, the collapse load factor where the elastoplastic
  one ends. For the Box (report, section D) the second is lower than the first in the lateral case; a person who sees only "buckling 2.94" reads a capacity that is not there.
* The reasons the judgement returns in words are final texts (`why_text`): "the refinement levels disagree on what ends the path...", "the plastic strain grows more than 1.5 times per refinement and would reach its allowable at the next level: it
  localizes", "the perfect-geometry path loses stability at load factor ...; imperfections are needed". Show them as they are.

### The path and the plastic zone

* `structural.curve` (load factor against displacement per accepted increment) now has `dissipation_J` and `yield_ratio`, and the plastic work and strain. Mark on the curve: the **first yield** (`collapse.first_yield_load_factor`), the
  **collapse** (`collapse.collapse_load_factor` with its `event`), the stable end, and the unstable branch after a limit point (dashed: it is the path the structure cannot follow under load control).
* **The plastic zone**: `structural.result.plastic` pages the largest equivalent plastic strain through the thickness of every element with its centroid (m). Colour the shell by it, with the scale **fixed to 0 .. the material's
  allowable** (`collapse.ductility.allowable_plastic_strain`) so that two results can be compared; an element above the allowable is outside the validity of the formulation and should be marked, not clipped. The same call at two
  load factors is not possible (the result is the end of the path): use `structural.result.probe` of an element for the history of its layers (equivalent plastic strain, dissipation, plastic work per Gauss point and layer).
* Warnings the result raises: **128** total strain above 5 % (`total_strain_field`), **256** equivalent plastic strain above the allowable of the material, the transverse-shear ratio (`transverse_shear_ratio_at_collapse`: when it
  approaches 1 the elastic transverse shear is no longer a good assumption), `energy_balance` above 1 %. Show them next to the number, not in a log.
* `path_complete = false` / `stalled = true` means the continuation could not cross a corner of the plastic path: the number is a **lower bound** even when an event was found before. Say so.

### Time in the history of the tasks

`task.inspect` → `run.times.{started, finished, decided}` and `task.attempts` → `at`, each `{epoch_s, utc}` or `null`. Show "started 14:03, finished 16:41, accepted yesterday 09:12" in the Assistant's history, ordered by these times; an attempt's
elapsed time is the difference of consecutive `at` (the first attempt, the baseline, is measured from `started`). `null` means "not recorded" (a project written before LAB 20 cannot be opened, so only a run whose clock was unusable has it).

### The proposal carries its results

After a run that proposes a variant, the verification results of the baseline and of the proposal are in the result store of the project: **compare** the baseline and the variant requirement by requirement from the store (`requirement.evaluate` with
`variant`) without any solve; the comparison cell is "missing" only for requirements the task did not judge. This is the place to put the before/after table of a proposal.

### Still open from Phase 24D: the interface must adopt the project's result store and `lab_editor_unsaved`

UI-3 still compares the revision to decide whether the project is dirty; a run that ended, a result that was kept or a journal that changed is lost without a warning when the window closes. [PHASE24D_HANDOFF.md](PHASE24D_HANDOFF.md) lists the places.

## 2. What GMNIA (geometrically and materially nonlinear analysis with imperfections) needs

The verdict says `not_imperfections`, and it is the most important sentence of a collapse verdict: **a perfect structure that collapses at load factor X is an upper estimate of the real structure**. The pieces that exist and the ones that do not:

| need | state | what to do |
|---|---|---|
| a geometric imperfection as an initial shape | **missing**: the shell study starts from the nodal mesh as meshed | add an *imperfection* record to the nonlinear study: a list of (mode source, amplitude), the mode source being a stored linear buckling mode (`structural.mode.list`) or an explicit field. The reference geometry of the shell table (`lab_nonlinear_shell_table_create`) is built from the mesh nodes; the perturbed nodes feed the same table. The corotational frame makes a non-flat initial element legal, but the **flat rectangular element** is what is validated: with imperfections of the order of t/10 .. t the element warps (the check "corner Jacobian or severe element warping" fires); decide whether to validate warped elements or to limit the amplitude |
| the shape of the imperfection | the modes of the linear buckling study (`structural.mode.list`) and the critical modes stored with an arc-length result are available | the standard first choice is the lowest buckling mode, scaled so that the largest normal displacement is `a` (t/2, L/1000, a tolerance of the fabrication class) and swept over several amplitudes; the *worst* amplitude is not necessarily the largest |
| a requirement with imperfections | the quantity exists; its scope flips `not_imperfections` to a statement that depends on the amplitude | record the amplitude and shape in the scope sentence; a ladder over amplitudes is a *different* kind of study than the mesh ladder (kind 0 refines the mesh; do not mix) |
| snap-back and corners | partial: the path-following crosses corners (inertia change under a finite turn) and uses a displacement-only constraint plane; a path that turns back on itself in displacement stalls (`ARC_NO_CONVERGENCE`, reported as a lower bound) | a local control of the path (a dissipation- or energy-release-controlled step) is the standard answer for snap-back of a plastic structure; imperfections make sharper snap-backs than the perfect geometry does, so this will bind first |
| residual stresses, welds, cold work | missing | an initial stress field per layer is a history initialisation: the layer state array is already per Gauss point and per layer (`LabShellLayerState`), so an initial state is one array; the equilibrium of that field has to be established first |
| kinematic hardening, cyclic loading | missing and declared (`not_fracture`) | the return mapping is isotropic hardening; a back stress adds a state per layer and a different consistent tangent; the shell kernel is isolated in `src/structural/shell_plastic.c` |
| follower loads, pressure | missing (dead loads only) | the loads of the shell driver are constant vectors (dead loads); a pressure that follows the normal needs the load stiffness in the tangent |
| the number of layers in the evidence | not covered by the ladder | add a `kind` of refinement for the layers (the section integral converges as a kink: 11 layers give M_p within 1.2 %, 21 within 0.15 %), or run the ladder at two layer counts and compare |

## 3. Things that will surprise a new reader of the code

* **History is the committed state of the last accepted point.** The trial history of every assembly is written to a scratch array; only `commit` copies it. A function that reads the history after an assembly without having committed reads the
  *candidate*. `assemble_continuum` deliberately treats the candidate as committed (so that the tangent is the one an infinitesimal continuation sees): that is why it is used by `classify`, the predictor and the eigenpairs and by nothing else.
* **Two tangents.** The Newton iteration uses the algorithmic (consistent) tangent, the exact derivative of the residual; stability, inertia and the predictor use the continuum tangent. They differ by about 30 % at a plastic strain
  increment of 1e-3. Mixing them reproduces the symptom "the inertia change is found 3 steps late".
* **The merit function of the load-controlled line search is the incremental potential** (elastic energy plus the plastic work since the last accepted point). The elastic energy alone is not a potential once a layer yields.
* **First yield is not a converged quantity at a clamp.** The load factor of the first yield falls with the mesh at a clamped box (1.81, 1.56, 1.32 at 10, 5, 2.5 mm): the stress at the clamped edge of a shell is singular for the model. The collapse
  load factor converges (2.335, 2.228, 2.195). Do not put the first-yield factor into a requirement without a stress concentration treatment.
* **A shell clamp restrains the anticlastic curvature** and makes the collapse load of a clamped strip about 13 % higher than the beam's `M_p / L` (the limit of complete restraint, plane-strain bending, is `2 / sqrt(3) = 1.155`). This is shell behaviour and it is physical in kind, but the 13 % was **not** validated against the solid: the solid of Phase 22 cannot follow a plateau under load control ([PHASE25A_REPORT.md](PHASE25A_REPORT.md), B2 and B3).
* **Branch switching is refused with a plastic material**: the secondary path of an elastoplastic structure is not the one of the elastic tangent.

## 4. Where things are

| what | where |
|---|---|
| the J2 plane-stress kernel | `src/structural/shell_plastic.c`, `include/lab/shell_plastic.h` |
| the layered corotational element | `src/structural/nonlinear_shell.c` (`layered_response`, `lab_nonlinear_shell_evaluate_plastic`) |
| the driver: history, line search, continuum assembly, corners | `src/structural/nonlinear_solve.c`, `src/structural/nonlinear_arc.c` |
| the collapse of a path | `src/structural/collapse.c`, `include/lab/collapse.h` |
| the verdict | `src/numerics/requirement_verdict.c` (`collapse_judge`), the metric in `src/numerics/verification_run.c` (metric 12), the scope in `requirement_scope.c` |
| the API | `src/agent/structural.c` (`plasticity`, `structural.result.plastic`), `src/agent/task.c` (times) |
| the journal times and the kept results | `src/numerics/task_journal.c` (`stamp`), `src/numerics/task_engine.c` (`keep_attempt`, `store_kept`) |
| tests | `tests/test_shell_plastic.c` (B1), `tests/test_nonlinear_shell_plastic.c` (element, b2, b4, bench, explorations), `tests/test_collapse.c`, `tests/test_plastic_shell_agent.py`, `tests/test_demo_hashes.c`, `tests/test_task.c` (`run_times`), `tests/test_task_gate.c` (stored results) |

## 5. The demo project, for whoever opens it in the window

`examples/nonlinear-arc-length-demo-25a.lab` (LAB 20) is a copy of the Phase 24 demo with the Phase 25A additions; `examples/nonlinear-arc-length-demo.lab` is untouched, because `tests/test_ui_assistant.c` asserts that the demo has exactly two runs and the window was not
to be touched in this phase. **To merge the two projects, that test must accept more runs** (`persisted()`, `n==2` and the order of the rows), and the Mac-side checks of the window must be run against the merged project. The copy carries, besides the Phase 24 content: the guided axial study, ladder, requirement and task; a plastic material record; two elastoplastic arc-length studies (lateral, vertical) with their mesh studies and the
"Collapse load factor at least 3" requirements; a task for the lateral collapse (1.94 mm); and **stored results** (a `results/` directory: the mesh studies of the buckling and collapse requirements on the baseline, on the 1.6 mm variant, on the proposal of Phase 24C and the two results the
engine wrote for each of its proposals). Runs: 97 and 98 (re-stamped, see the report, Part 0.4), 128 (collapse, lateral) and 131 (guided end), with real times. The cards the window can fill from the store without a solve: the table of the report (section D, "In the demo"):
at 1.44 mm "buckling >= 3" **meets** and "collapse >= 3" **fails**. The Assistant's history shows the times of runs 128 and 131; those of 97 and 98 are `null` (recorded before the clock existed).
Regenerating the additions: `python3 examples/nonlinear-arc-length-demo.py --phase25a` (it copies the Phase 24 project first), then `--resume --only collapse-lateral,axial-guided`, then `--keep-proposal` (hours; [NONLINEAR_ARC_LENGTH_DEMO.md](NONLINEAR_ARC_LENGTH_DEMO.md)).

## 6. A known intermittent failure in the window's hub test (not from this phase)

`tests/test_hub.c:111` (`lab_hub_take_finished(a) == 0` after cancelling a question) fails intermittently when the host is loaded: 27 of 150 runs at `89ab7d4` and 15 of 151 at the end of Phase 25A, with six runs of `build/release/test_hub` in parallel (`for w in 1..6; loop 25 runs`). It passes alone. Neither the hub
nor its test was changed in this phase. It can fail a lane of `make verify` (it did once); the lane passes when run again. Whoever owns the window should decide whether a finished event survives the cancellation or the test races a worker that finishes just before the cancel is seen.
