# Phase 25A report: plasticity in the shell (layered J2 in the CR-MITC4), elastoplastic collapse with arc length, the collapse load factor as a requirement, and the Box question

Scope: core, API, examples and documentation; **no user interface source or test was touched**, nothing under `/data/ai` or `/data/monitoring`. Base: `89ab7d4` (24D + UI-3). The formulation is [PLASTICITY_SHELL.md](PLASTICITY_SHELL.md), the requirement
[COLLAPSE_REQUIREMENT.md](COLLAPSE_REQUIREMENT.md), what comes next [PHASE25A_HANDOFF.md](PHASE25A_HANDOFF.md), the formats [PROJECT_FORMAT.md](PROJECT_FORMAT.md) (LAB 20, LABNL005, LABVER09).

## In short

* The corotational shell now yields: layered plane-stress J2 with isotropic hardening, consistent tangent, history that follows the accepted path, arc-length continuation through plastic limit points. The gates passed in order: the point to 1e-14 and the tangent to 4.5e-10 of E (B1), the cantilever strip
  within 0.06 % elastic and 0.74 % of `M_p` with hardening (B2), the solid T10 J2 within 0.25 % elastic, 0.31 % plastic and 1.18 % at 1.4 of the first yield (B3), the plastic strut with a limit point at 0.376977 (B4), no existing assertion loosened (B5).
* The collapse load factor is a requirement like the others (ladder, band, verdict, scope, `UNDETERMINED` when the evidence does not decide).
* **The Box answer: for the lateral tip load, "buckling >= 3" is not conservative.** The 1.44 mm wall that meets it (3.1) collapses at 2.3, 24 % below 3; "collapse >= 3" needs 1.94 mm by the evidence of the ladder (the point estimate crosses 3 at about 1.83 mm), +36.5 % mass over the 1.4 mm Box.
  The collapse requirement is to be **added** to the buckling one. The vertical case is governed by plasticity (collapse 4.1 .. 4.4 against buckling 15.25).
* Part 0: times in the task journal; the proposal carries its results; the guided axial case completes the three-case task at 1.44 mm; the saved runs of the demo are re-checked (a finding about the whole-model hash).
* One thing needs a decision from the owner of the window: the Assistant test asserts that the demo has exactly two runs, so the Phase 25A demo data live in a copy of the demo (Part 0, "Where the demo data live").

## What was done

| part | result | commit |
|---|---|---|
| **A** plasticity in the shell | plane-stress J2 kernel with a consistent tangent; layered section (Gauss-Lobatto, 11 layers by default, 3 to 41); the corotational element with a layered force and tangent (the elastic path is bit-identical); history that is the committed state of the last accepted point; incremental-potential line search; stability and predictor on the continuum tangent; corners of plastic paths; LAB 20, `LABNL005` | `f5a3cc1` |
| **B** validation, hard gates in order | **B1** the point, **B2** the cantilever strip, **B3** shell against the T10 solid, **B4** large rotations with plasticity and arc length, **B5** elastic regressions | `f5a3cc1` (B1, B2, B4), `2d8217b` (B3) |
| **C** the requirement | `collapse_factor`: events, verdict logic (clean / censored series), scope, `LABVER09`, metric 12, API | `7fea197` |
| **0** follow-ups | 0.1 time in the journal, 0.2 the proposal has its results, 0.3 the axial case with the loaded end held, 0.4 the hashes of the demo runs verified | `29fa064` (0.1, 0.2, 0.4), `a556ee0` (0.3, the Phase 25A demo project) |
| **D** the Box | where it yields, when it collapses, against the linear buckling factor; the demo gets the collapse question, its results and two tasks | `tools/box_collapse_explore.py`, `a556ee0` (the demo project) |
| docs, handoff | this report, the handoff, the formulation, the requirement, the formats, the API | `a723749` and the closing commit |

## Gates (B), in order

### B1, the point (`tests/test_shell_plastic.c`, `make test-shell-plastic`)

| check | result |
|---|---|
| uniaxial, biaxial and pure shear paths against the closed forms (radial return, perfect and hardening) | **1e-14** relative |
| the consistent tangent against central differences of the stress, 3091 plastic states of random loading, with and without hardening | **4.5e-10** of E (`<= 1e-6` was the gate) |
| the tangent of a state on the yield surface (the continuum tangent of the on-surface rule) | 2e-16 |
| the fibre-by-fibre section against the exact moment of a rectangular section, layers 3, 5, 7, 9, 11, 15, 21, 41 | error of `M_p`: 3.3e-1, ..., 8.7e-4 (a kink: 11 layers 1.2 %, 21 0.15 %) |
| the shell section against the beam section in the elastoplastic transition | up to 1 % of `M_p` stiffer (lateral strain linear in z, against the free lateral strain of the beam); equal when fully plastic |

### B2, the cantilever strip (`tests/test_nonlinear_shell_plastic.c b2`)

L = 0.2, b = 0.02, t = 0.01 m, E = 70 GPa, yield 14 MPa, 11 layers.

| check | result |
|---|---|
| elastic tip deflection against Timoshenko (bending + shear) | **-0.06 %** |
| first yield, tip load, in units of the beam value `lambda (1 - a / 2L)` (the root element discretizes the moment), 20 / 40 / 80 elements | 1 - 2.4e-4, 1 - 3.1e-4, 1 - 5.2e-4 (the raw error of the step of the first accepted point 0.0254, 0.0123, 0.0058: it falls with the mesh) |
| pure bending with the cross-section free (rotation imposed at the end; the anticlastic curvature unconstrained): elastic range | exact; first yield at **0.9998** `kappa_y` |
| `M / M_p` at `10 kappa_y`, 5 / 11 / 21 / 41 layers | 0.91285 / 0.98463 / 0.99525 / 0.99759 (beam 0.99667); 41 layers at `50 kappa_y` 0.99909 |
| hardening `H = E / 50` against the bilinear beam moment | within **0.74 % of `M_p`** (the shell is the stiffer one: 0.86211 against 0.85476 `M_p` at 1.5 `kappa_y`: lateral strain linear in z, see B1) |
| increment halving | 1.75e-5; energy balance `W_ext = U_e + W_p` at most 1.7e-3 |
| the clamped strip under a tip load: the plateau | **13 % above `M_p / L`**: the clamp restrains the anticlastic curvature of the section where the hinge forms (7 % when the root section is free). Consistent with the limit of complete restraint, the plane-strain bending of a wide plate, `2 / sqrt(3) = 1.155` times `M_p`; **not validated against the solid**: the T10 solid of Phase 22 cannot follow the plateau under load control (its MINRES solve fails at the limit load, a perfectly plastic strip with L = 0.2 and 0.01 m elements fails before 1.6), so B3 compares the path up to 1.4 of the first yield (below) |

### B3, shell against the solid T10 J2 (T10 solid of Phase 22)

The same clamped strip as a **T10 solid with the existing J2 of Phase 22** (`make test-shell-solid`, `tests/test_nonlinear_shell_plastic.c b3`): L = 0.1, b = 0.02, t = 0.01 m, E = 70 GPa, yield 14 MPa, `H = 2 GPa`, nu = 0.3, a tip load as an end-face shear,
geometry linear for the solid (the J2 of the solid refuses finite rotations), the shell with 10 elements along the span and 11 layers; the load factor is in units of the load of the first yield of the beam. Compared: the tip deflection at equal load.

| solid mesh | elements | elastic (lambda <= 1) | plastic, lambda 1.1 .. 1.3 | lambda = 1.4 | time of the solid |
|---|---|---|---|---|---|
| 0.01 m | 1536 | 1.53 % | 2.24 % | 3.92 % | 101 s |
| 0.0067 m | 3072 | **0.25 %** | **0.31 %** | **1.18 %** | 261 s |

(worst `|shell / solid - 1|` of the tip deflection in the range; the shell is the *softer* one in every row: the solid is stiffer, and approaches the shell as it is refined.) **Declared tolerances** (the solid is itself discretized, so the gate is on the finer one and on the trend):
elastic range 0.5 %, plastic range up to 1.3 of the first yield 1 %, at 1.4 2 %, and the difference falls with the solid mesh. All met (`PASS B3`). In an exploration run to 1.5 (outside the gate) the 0.0067 m solid differs by 3.0 % at 1.5, where the plateau begins and the tip displacement is steep in the load. **What B3 does not cover**: the plateau. The T10 solid under load
control cannot follow a limit load (its MINRES solve fails at the minimum increment): the solid of 0.005 m fails before 1.5 with the strip of B3 (a run to 1.3 was interrupted after two hours: that mesh is not part of the gate) and a perfectly plastic strip of L = 0.2 m fails before 1.6, so the 13 % of the clamped plateau
(B2) is a property of the shell model that this comparison does not confirm. The comparison validates the elastoplastic path with a deep plastic zone at the clamp (by the beam formula the elastic core of the root section is 45 % of its depth at 1.4), the transverse shear, the clamp and the hardening of the shell against an independent element and an independent implementation of J2.

### B4, large rotations with plasticity and arc length (`tests/test_nonlinear_shell_plastic.c b4`)

A slender strut (L = 10, b = 1, t = 0.1, E = 1.2e6, yield 18, `H = E / 100`, lateral imperfection force 0.01): first yield at 0.2368, squash load 1.8, Euler load 2.467.

| check | result |
|---|---|
| the plastic limit point with unloading | **LIMIT_POINT at lambda = 0.376977** (between first yield and Euler: plastic buckling), inertia 0 -> 1, 92 unstable points on the descending branch |
| work monotone | plastic work, plastic strain and external work never decrease along the path |
| energy balance | 4.7e-4 |
| step halving | the limit load changes by 6.7e-6 and 1.2e-7 at two halvings; a load on the descending branch (tip displacement 0.04) by 3e-6 |
| mesh 16 / 24 / 32 elements | 0.376977 / 0.375447 / 0.374683 (converging, order about 1.1) |
| layers 7 / 11 / 21 | 0.3779 / 0.3770 / 0.3774 |
| inertia change | detected as a critical point and classified by the arc-length driver, located by bisection from the committed history |

Sharper cases (a lateral force of 1e-4 .. 5e-4) stall at the corner where the whole section yields at once (`ARC_NO_CONVERGENCE`): the path before it is a **lower bound** and says so; an 8-element strut is `UNCLASSIFIED`. See the open items.

### B5, the elastic regressions

The elastic path of the shell is **untouched**: a shell without a plastic material runs the Phase 23 code and gives bit-identical results, and the layered elastic response agrees with the elastic element to 5e-16 (E1, `tests/test_nonlinear_shell_plastic.c element`).
No assertion of an existing test was loosened. The existing assertions that changed are version numbers (`LAB 19` -> `LAB 20`, `LABNL004` -> `LABNL005`, `document_version` 19 -> 20) and the two that said "J2 on the shell is refused" (`tests/test_nonlinear_shell_failures.c` and
`tests/test_nonlinear_shell_agent.py`), which Phase 25A supersedes: what stays refused (arc-length branch switching with a plastic material) is tested in their place. The complete `make test` (the C suites and the workflows of `make test`, CUDA build included) and the 50 fast steps of `tools/validate.py` pass: **`make verify-fast` PASS in 1 683 s** on the DGX. Four defects of mine that the existing checks found on the way, all fixed: the Python check that J2 on the shell is refused (`verify-fast`), a generated-source check (the doc string of the metric field had been edited in the generated file instead of its generator, `verify-fast`), and, in the first
full `make verify` (at `77401be`: tsan, release-all, release-stress, debug-core, sanitize-stress and sanitize-rest passed; the other two lanes failed and the run was stopped before the last lane ended), a test that clang refuses with `-Werror` (`-Wunsequenced`: a macro that modifies the seed several times in an
initializer list; gcc, which my sanitizer pre-checks had used, does not see it) and the 120 s timeout of the API client for the three-level collapse ladder in a debug build (143 s at `-O0`). Both fixed (`6815c44`, `d0154f0`); the lane and the step that had failed were re-run alone and passed (sanitize-core 21 min, the debug step 143 s)
and then the complete `make verify` was run again. The second run passed eight lanes of nine (`release-all` failed on the pre-existing `test_hub` flake of open item 13, and passed alone on the same commit); the third, at `084173a` with a clean tree, **passed: 157 steps in 9 lanes, 93.2 min wall (5 589 s)**. The documentation commits that follow change no code. [DEVELOPMENT.md](DEVELOPMENT.md) has the time. One more thing the full run showed, that is not from this phase: `tests/test_hub.c:111` fails intermittently under load (27 of 150 runs at the base commit, 15 of 151 at this tree; open item 13).

## The collapse requirement (C) in numbers (`tests/test_collapse.c`, `tests/test_plastic_shell_agent.py`)

* A ladder of the strut (16, 24, 36 elements, ratio 1.5): limit loads 0.376979 / 0.375441 / 0.374429, band half-width 2.4e-3. Verdicts of "collapse load factor at least X": **MEETS** at 0.30, **FAILS** at 0.50, **UNDETERMINED** at 0.3752
  (inside the band). Lower bounds (censored series) meet only with the 5 % margin; a series that disagrees on the event is `UNDETERMINED`. The container round-trips through disk.
* Through the API (`tests/test_plastic_shell_agent.py`): a shell strut ladder 0.675921 / 0.67392 / 0.672709, the plastic field paged, the layers of an element probed, the requirement judged, the scope in words.

## Cost (A7)

| | per call |
|---|---|
| elastic CR-MITC4 element, force + tangent | 10.3 us |
| layered J2 element, elastic range, 5 / 11 / 21 / 41 layers | 15.9 / 18.1 / 21.7 / 29.0 us (1.5 to 2.8 x) |
| layered J2 element, every layer yielded, 5 / 11 / 21 / 41 layers | 18.3 / 23.4 / 31.8 / 48.9 us (1.8 to 4.8 x) |
| a whole arc-length path of the Box lateral case at 5 mm (1500 shell elements, 27 accepted increments): elastic, to lambda = 2.3 | 7.7 s |
| the same, elastoplastic, to the limit point at lambda = 2.23 (11 layers, includes locating the critical point) | 38 s (**5 x**) |

(`tests/test_nonlinear_shell_plastic.c bench`, release build, one core of the DGX Spark.) The history takes 4 x layers x 48 bytes per element: the Box at 2.5 mm (6000 elements, 11 layers) holds 12.7 MB.

## Part 0

**0.1, time in the history of the tasks** (`29fa064`). A run has `started_at`, `finished_at`, `decided_at`; an attempt has `at`. One clock for the engine (`lab_task_set_clock`; the tests install a fixed one, `support_fixed_clock` in `tests/task_support.h`), and a stamp is
`max(clock, the last stamp of the run)`: the journal is monotone even if the wall clock steps back. Persisted in **LAB 20** (the manifest of a task run); through the API `task.inspect` -> `times.{started, finished, decided}` and `task.attempts` -> `at`, each `{epoch_s, utc}`
(`null` = not recorded). Tested in `tests/test_task.c` (`run_times`: order, monotonicity under a clock that steps back, round trip) and through the API in `tests/test_task_agent.py`. Runs 97 and 98 of the demo report `null` (zero in the manifest: they were produced before the clock existed); runs 128 and 131 of the Phase 25A tasks carry real times (the collapse task: started 20:16:36, finished 21:01:50 UTC, 45 min; the guided task: 2 h 00 min).

**0.2, the proposed variant has its results** (`29fa064`). At the end of a run the engine keeps, in the result store of the project, the verification results of the attempts that matter: the baseline and the attempt that generated the proposal (`LabTaskEvaluator.detach` hands the
evaluation to the store; at most `KEPT_SETS` = 8 sets are held while the run lasts, and the baseline and the proposal are written by `store_kept`). So `requirement.evaluate` with `variant` and `variant.compare` answer from the store, without any solve, for the requirements the task judged. Tested in `tests/test_task_gate.c` (gate A: the stored
result is the one the engine used, the dependency hash matches, the comparison needs no solve). **Not stored**: the attempts of an external agent (`task.attempt.record`): their evaluation is the agent's own and the engine did not run it (open item).

**0.3, the axial case with the loaded section held** (the Phase 25A demo project). The diagnosis of Phase 24D (`docs/AXIAL_COMPRESSION_DIAGNOSIS.md`, section 4) was an inference from coarse ladders: with the loaded section held in `y` and `z` the axial case has a factor near 52 and a tracked mode, so the task "in every load case" would complete
with the proposal of the two-tip-load task. Phase 25A made it a run of the engine. The project `examples/nonlinear-arc-length-demo-25a.lab` (a copy of the demo with the additions; see "Where the demo data live" below) carries the study "Box 139.104 g axial compression (loaded end guided), linear buckling" (the plane `x = L` with `y` and `z` held, `x` free for the load), its four-level mesh
study, the requirement "Buckling factor at least 3, axial compression (loaded end guided)" (baseline: 52, conservative end 50.94, `MEETS`, `CONVERGED`) and the task "...in every load case, guided end". **Result: `PROPOSAL_READY`, 1.44 mm** (from 1.40 mm, mass +2.7 %), 9 attempts, 8 evaluations of 51
points in 2 h 00 min (a run with real times); lateral 2.8 -> 3.1, vertical 14 -> 15, axial with the guided end 52 -> 56, all `CONVERGED`; the neighbour 1.42 mm does not qualify (lateral 3.0, the optimistic end does not exceed 3). The same wall as the two-tip-load task, as predicted. The free-end
requirement and the first task are **untouched** (`NO_SOLUTION` at every thickness: the model of the load stays as it was and the guided one sits beside it); the guided end is an assumption of the study, stated in its name (§5 of the diagnosis: a rigid end plate is the right model and is not available).

**0.4, the dependency hashes of the saved demo runs** (`tests/test_demo_hashes.c`, `29fa064`). Two runs are saved in the Phase 24 demo (97: `NO_SOLUTION`, 98: `PROPOSAL_READY`); the Phase 25A project has four. Checked: the stored `base_hash` and `requirements_hash` against the ones recomputed from the project, and
the 24D dependency hash of every study and ladder their requirements read. In the Phase 24 demo both runs match (`base_hash` 13854467189568754274 = the model hash recomputed; the LAB 20 change of this phase moved it once and the manifest was re-stamped in `29fa064`). On the Phase 25A project, with the studies, the material and the requirements added, the recomputed model hash is **2737051803510070056**, and runs 97 and 98 carried over from the demo reported *stale: the model changed since the run started* until they were re-stamped (`tests/test_demo_hashes.c` failed, as designed). The finding: `lab_definition_hash` hashes the **whole model**, so a field added to every nonlinear study (`shell_layers`, LAB 20) and a few studies, a material and requirements added to the project invalidate a run, while the
`requirements_hash` of each run (8566551327904407241 and 183547900340983344) and the 24D **dependency hashes** of every study and ladder that its requirements read are **identical to the values recorded before the phase** (study 62 `2147573925272960208`, ladder 85 `9165805280008660651`;
study 68 `4210958191263250996`, ladder 86 `2320623198277114802`; study 74 `13963934290061286397`, ladder 87 `17061427304436013913`, all `known` and `precise`). Nothing the two runs depend on changed; their staleness is the rule of the whole model, not a dependency. **The rule was not changed**
(a run is a statement about the model at the moment it started; the dependency hash is the finer instrument for results, not for the journal). The `base_hash` of the two `TASK_RUN` lines of the Phase 25A project was **re-stamped** to the recomputed model hash, on the evidence above, and the test checks both projects, every saved run (97 and 98; 128 and 131 were stamped by the engine) and passes. The next change of the demo that touches the model will fail it again until it is re-stamped on the same evidence: that is the point of the test.

**Where the demo data live.** `tests/test_ui_assistant.c` (`persisted()`) opens the demo project and asserts that the Assistant lists **exactly two runs**, in a given order. The brief for this phase forbids touching the window and its tests, and the verification (`make verify`) runs that test, so
the Phase 25A additions could not go into `examples/nonlinear-arc-length-demo.lab`: the first attempt (in place) failed `test-ui-assistant` at `n==2`. They live in a copy, `examples/nonlinear-arc-length-demo-25a.lab`, built from the demo by the same script (`--phase25a`, header of the script), and checked by
`tests/test_demo_25a.py` and `test_demo_hashes`. The demo of Phase 24 is **untouched**. To make them one project, that UI test must accept more than two runs: a decision for the owner of the window (one assertion and the order of the rows), listed in the handoff.

## D: the Box 139.104 g, buckling or plasticity?

The question of the brief: *the Box of 139.104 g (1.4 mm walls) fails "buckling factor >= 3" in the lateral tip-load case (2.94 linear, 2.83 as the ladder judges it); the thinnest wall that meets it is 1.44 mm. Does buckling govern, or plasticity?
Is "buckling >= 3" the right requirement, or must a "collapse >= X" be added?*

**Model.** The shell model of the demo (CR-MITC4, large rotations), Al 6061-T6: yield 276 MPa (Fty), isotropic bilinear hardening `H = 0.72 GPa` (`(Ftu - Fty) / eps_u` with Ftu = 310 MPa and a total strain of 4.7 %; the source is in the `provenance` of the structural material:
"Al 6061-T6: Fty 276 MPa, bilinear H 0.72 GPa from Ftu 310 MPa at 4.7 %; typical, synthetic"), ductility limit `plastic_limit` 5 %, 11 layers, tip load of the demo as reference (load factor 1 = the reference), perfect geometry. Meshes of 10, 5 and 2.5 mm. Every event was confirmed
(located by bisection from the committed history), every energy balance `W_ext = U_e + W_p` is below 7.8e-3. The program: `tools/box_collapse_explore.py CASE WALL_MM SIZE_MM [HARDENING_GPA] [TARGET] [LAYERS]` (it copies the demo project, sets the wall, adds the plastic record and solves one case).

### Collapse load factor (and first yield) of the lateral case

| wall | 10 mm | 5 mm | 2.5 mm | event |
|---|---|---|---|---|
| 1.40 mm | 2.335 | 2.228 | 2.195 | `LIMIT_POINT` |
| 1.44 mm | 2.416 | 2.311 | 2.282 | `LIMIT_POINT` |
| 1.50 mm | 2.532 | 2.435 | | `LIMIT_POINT` |
| 1.60 mm | 2.721 | 2.622 | | `LIMIT_POINT` |
| 1.70 mm | 2.900 | 2.801 | | `LIMIT_POINT` |
| 1.80 mm | 3.075 | 2.975 | | `LIMIT_POINT` |
| 2.00 mm | 3.420 | 3.313 | | `LIMIT_POINT` |
| first yield, 1.40 mm | 1.81 | 1.56 | 1.32 | (not converged: the singularity at the clamp) |

The collapse factor converges with the mesh (-4.6 % from 10 to 5 mm, -1.5 % from 5 to 2.5 mm); the first-yield factor does not. With the linear buckling factor of 2.94 at 1.40 mm: **collapse / linear buckling = 0.76 .. 0.79**.

### And of the vertical case (1.40 mm)

| | 10 mm | 5 mm | 2.5 mm |
|---|---|---|---|
| collapse load factor | 4.386 (`DUCTILITY`) | 4.200 (`LIMIT_POINT`) | 4.125 (`DUCTILITY`) |
| first yield | 2.99 | 2.62 | 2.20 |
| transverse shear ratio at the collapse | | | 0.398 |

(1.44 mm, 5 mm: 4.304.) The linear buckling factor of this case is 15.25. At 10 mm the limit point (4.3976) follows the ductility (4.386) by 0.3 %: the two events are the same event within the mesh, and the series is `UNDETERMINED` by the rule that asks the levels to agree.

### Where it yields, and what happens

* **Lateral: plastic local buckling of the compression web.** The plastic zone is in the compression-side web, 2.5 to 28 mm from the root: the same region where the softest *elastic* buckling mode lives. Plasticity cuts the elastic mode off before it can form: the load factor of the
  limit point is 0.76 .. 0.79 of the linear one. It is a **limit point** (inertia 0 -> 1, the load falls after it): the structure cannot be loaded beyond it.
  The transverse shear ratio is 0.11 (5 mm) to 0.21 (2.5 mm): the elastic shear is not the limit here.
* **Vertical: yield governs.** The plastic zone is in the root flange (z = -25 mm, x from 2.5 to 37.5 mm). Buckling (15.25) is not near; the structure ends by exhausting the ductility of the material or at a limit point that follows it by 0.3 %, at 4.1 .. 4.4 times the reference, 1.5 to 1.9 times
  the first yield (2.2 .. 3.0). The ratio of the transverse shear is 0.4 at the finest mesh.

### Sensitivity (5 mm)

| | lateral | vertical |
|---|---|---|
| hardening H = 0 / 0.72 / 1.5 GPa | 2.2221 / 2.2279 / 2.2357 (0.6 %) | 3.9945 / 4.200 / 4.434 (11 %) |
| 11 or 21 layers | 2.2279 / 2.2278 | 4.200 / 4.2002 |

The lateral answer hardly depends on the hardening (a perfectly plastic material gives a limit 0.3 % lower). The vertical one depends on it at about 11 % over the range of the hardening of aluminium alloys: the
source of the number, stated in the provenance, is part of the answer.

### The answer

1. **"Buckling >= 3" is not conservative for this member in the lateral case.** The proposal of the demo task (1.44 mm, the thinnest wall with a linear buckling factor of at least 3) **collapses at 2.28 .. 2.42**, 24 % below 3. A person who reads "buckling 3.08, requirement met" reads a capacity that is not there.
2. **A collapse requirement is the right one, and it must be added, not substituted.** "Collapse load factor >= 3" in the lateral case: the point estimate crosses 3 at about **1.83 mm** (5 mm mesh: 2.975 at 1.8 mm and 3.313 at 2.0 mm; the 2.5 mm mesh lowers the factor by a further 1.5 %), but the evidence of the ladder
   supports a verdict only from **1.94 mm** (the task of the demo, below: 1.86 mm has a band that straddles 3, 1.92 mm has levels that disagree on what ends the path, 1.94 mm meets with the conservative end 3.126). That is **35 % more wall than the 1.44 mm** of the linear requirement and **+36.5 % mass** over the 1.4 mm
   Box (190 g against 139 g; the 1.44 mm proposal weighs 143 g). The linear buckling requirement stays: it is the cheaper necessary condition, and the one a perfectly elastic design would be held to.
3. **The vertical case is governed by plasticity, not by buckling**: the buckling requirement of 3 is far from active (15.25), the collapse load factor (4.1 .. 4.4) is what limits the member. By the numbers a collapse requirement of 3 is met with margin by the 1.4 mm walls (4.1 .. 4.4); the verdict
   of the ladder is **`UNDETERMINED`** because the levels disagree on the event (the rule is stated in the open items): the number is not in doubt, the rule is.
4. **The scope stays** (`not_imperfections`): these are the collapse loads of the *perfect* shell. A real member buckles earlier; the next step (GMNIA, [PHASE25A_HANDOFF.md](PHASE25A_HANDOFF.md)) is what turns "at most" into a design value.

### Cost

A path of the lateral case at 5 mm (1500 shell elements, 27 accepted increments) takes 7.7 s elastic and **38 s elastoplastic (5x)**: more iterations per increment and 2.3x the cost of an element at the yielded state. At 2.5 mm (6000 elements, 11 layers) the history is 12.7 MB. A collapse ladder
of three levels (10, 5, 2.5 mm) of the lateral case takes about 5½ minutes on the DGX (the 8 evaluations of the collapse task of the demo took 45 minutes).

### In the demo

The Phase 25A demo project (`examples/nonlinear-arc-length-demo-25a.lab`) carries the collapse question ([NONLINEAR_ARC_LENGTH_DEMO.md](NONLINEAR_ARC_LENGTH_DEMO.md)): the plastic record, two elastoplastic arc-length studies, their mesh studies (10, 5, 2.5 mm), the requirements "Collapse load factor at least 3" (lateral, vertical), a task for the
lateral one, and the results of the mesh studies **kept in the project** for the baseline and the variants. What the window can show from the store, without a solve (`requirement.evaluate` with `variant`):

| wall | buckling >= 3, lateral | **collapse >= 3, lateral** | mass <= 150 g |
|---|---|---|---|
| 1.40 mm (baseline) | FAILS, 2.8 (the optimistic end 2.878) | FAILS, 2.2 (2.26) | MEETS, 139.1 g |
| **1.44 mm** (the proposal of the two buckling tasks) | MEETS, 3.1 (conservative end 3.03) | **FAILS, 2.3 (the optimistic end 2.34)** | MEETS, 142.9 g |
| 1.60 mm (variant of Phase 24B) | MEETS, 4.2 (4.112) | FAILS, 2.6 (2.648) | FAILS, 158.1 g |
| 1.94 mm (the proposal of the collapse task) | | MEETS, 3.2 (3.126) | FAILS, 189.9 g |

The vertical collapse requirement on the baseline is `UNDETERMINED` (4.125; the levels disagree on the event, see the open items). The task "the thinnest wall of the Box with a collapse load factor of at least 3 in the lateral tip-load case" ends `PROPOSAL_READY` at **1.94 mm**, 9 attempts, 45 minutes:

| wall | verdict of "collapse >= 3" | value | |
|---|---|---|---|
| 1.00 mm | FAILS | 1.32 | optimistic end 1.379 |
| 1.40 mm | FAILS | 2.195 | 2.26 |
| 1.50 mm | FAILS | 2.405 | 2.465 |
| 1.74 mm | FAILS | 2.842 | 2.901 |
| 1.86 mm | UNDETERMINED | 3.047 | the band [2.993, 3.101] crosses 3 |
| 1.92 mm | UNDETERMINED | 3.140 | the levels disagree on what ends the path (a limit point at some, the plastic strain limit at others) |
| 1.94 mm | **MEETS** | 3.182 | conservative end 3.126 |
| 1.96 mm | MEETS | 3.209 | 3.139 |
| 2.00 mm | MEETS | 3.278 | 3.209 |

The two tasks of the buckling requirement (two tip-load cases, and all three cases with the guided end) both end at 1.44 mm, which the collapse requirement rejects: **a design process that asks only for "buckling >= 3" arrives at a wall whose collapse load is 24 % below the same factor.**

## Decisions, and what the architect changed

The architect (Opus) was consulted **once, before implementing**, on the return mapping, the history with arc length and the definition of the collapse requirement. It found the design sound and changed it in the places below; the coordinator
(Sonnet) kept the responsibility for each choice and for the implementation; Haiku was not used (no mechanical delegation was worth its explanation).

Adopted as the architect proposed:

* **The merit of the load-controlled line search is the incremental potential** (the elastic energy of every layer, the transverse shear and drilling energy, and the plastic work since the last accepted point, minus the work of the load), not the residual norm: the residual
  merit brings back the membrane / bending unit bias that the potential had removed for the elastic shell. The elastic energy alone is *not* a potential once a layer yields; the gate is the central difference of the potential against the residual in plastic states (E3, 3e-7,
  `tests/test_nonlinear_shell_plastic.c element`).
* **The location of a critical point bisects from the committed history** (the architect's choice (a): first-order in the step, below the first-order error of the backward-Euler history that the path already carries). **Step halving halves `arc_maximum`**, the bound that binds, not
  `arc_initial` (the step adapts to the number of iterations): the limit load of the strut changes by 6.7e-6 and 1.2e-7 at two halvings.
* **Fail closed when the anchor is not the last committed point** (a wrong-number bug, not a diagnostic): the probes would sit behind the committed history, with a spurious elastic unloading and a stiffer tangent. The crossing is `INDETERMINATE`, `tolerance_met = false`, no probes.
* **Branch switching is refused with a plastic material** (the secondary path of an elastoplastic structure is not the elastic one; the snapshot does not cover the layer history; the external work is not the strain energy once there is dissipation).
* **The collapse requirement is not "reaches X"**: each level runs to its first event (or beyond the limit by a margin), `MEETS` needs the conservative end of the band, a censored series (no event) is a lower bound that meets only with a 5 % margin and **never fails**, levels that disagree on the event are
  `UNDETERMINED`, a plastic strain that localizes with the mesh blocks `MEETS`, an energy balance above 1 % is not evidence. The check that the ductility is not vacuous (a limit on a strain nobody fills): the maximum plastic strain and the plastic work of the increments are filled from the layer states, and the energy balance and the ductility events of B2, B4 and the Box read them.
* **A diagnostic for the transverse shear** (elastic in the formulation, and unconservative near supports and hinges): the ratio `sqrt(3) |tau| / Y` is recorded per increment and reported at the collapse. In the Box it is 0.11 at 5 mm and 0.2 .. 0.4 at 2.5 mm (open item).

Not adopted, and why: the architect asked for a layer check in the evidence (one level at N layers and one at 2N - 1, the difference added to the band) or a default of 15 layers. **Not done**: the layer count is a parameter of the study (3 .. 41, default 11) and the ladder
refines the mesh only; the Box was run at 11 and 21 layers (lateral 2.2279 / 2.2278, vertical 4.200 / 4.2002 at 5 mm; the strut 0.3779 / 0.3770 / 0.3774 at 7 / 11 / 21), and the handoff says to add a refinement `kind` for the layers or to run two layer counts. It is an open item,
not a closed one.

Decisions of the coordinator:

* **The elastic path is untouched**: a shell without a plastic material runs the Phase 23 code and gives bit-identical results; the layered elastic response agrees with the elastic element to 5e-16 (E1).
* **Isotropic hardening only, associative flow, backward Euler**; plane stress with the plane-stress-projected return mapping (modal diagonalization of the compliance and of the flow matrix, no matrix inversion), consistent tangent; **transverse shear and drilling elastic** (declared; `not_fracture` in the scope).
* **The ductility limit is a model limit, not a failure**: it is the strain at which the calibrated material and the small-strain formulation stop being valid, and the requirement says so.
* **The first-yield load factor is reported, not required**: at a clamp it falls with the mesh (the singularity), and a requirement on it would be a number without a limit.
* **A censored or bifurcating perfect-geometry path is `UNDETERMINED`** with "imperfections are needed" in words, not `FAILS`.
* **The vertical case of the Box stays `UNDETERMINED` by the rule "levels must agree on what ends the path"** although the three collapse loads are within 6 % of each other (4.386 / 4.200 / 4.125): the rule was written before the numbers and not changed after them. The alternative (a rule that pools a
  ductility and a limit point when the loads are close) is future work, stated in the open items.
* **B3 is a long lane** (`make test-shell-solid`): the solid takes five minutes, three orders of magnitude more than the rest of the plastic gates.

## Open items, stated

1. **Plastic corners and snap-back stall.** A sharper strut (lateral force of 1e-4 .. 5e-4) stalls at the corner where the whole section yields at once (`ARC_NO_CONVERGENCE`) and an 8-element strut is
   `UNCLASSIFIED`. The partial path is a **lower bound** and is reported as one; a local control of the path (dissipation- or energy-controlled) is the standard remedy and the first thing GMNIA with imperfections will need.
2. **The number of layers is not in the evidence.** The ladder refines the mesh; the section integral converges as a kink (`M_p` within 1.2 % at 11 layers, 0.15 % at 21). Run two layer counts for a requirement that matters (the Box does: 11 and 21 differ by less than 1e-4 in the collapse factor).
3. **The clamp.** A shell clamp restrains the anticlastic curvature (+13 % on the plateau of the strip, B2: consistent with the plane-strain limit 1.155, but not validated against the solid, which cannot follow a plateau under load control) and the stress at a clamped edge is singular for the model: the first-yield factor of the Box falls with the mesh (1.81 / 1.56 / 1.32) and must not be
   used in a requirement; the collapse factor converges (2.335 / 2.228 / 2.195).
4. **The vertical Box case is `UNDETERMINED`** by the event-agreement rule although the numbers agree within 6 % (ductility at 10 and 2.5 mm, a limit point at 5 mm). A pooled rule is possible and was not made without evidence about when it is safe.
5. **Transverse shear.** Elastic in the formulation; the ratio at the collapse is 0.11 .. 0.21 for the lateral case and up to 0.40 at 2.5 mm for the vertical one. When it approaches 1 the result is not to be trusted; the warning is in the result, the model is not corrected.
6. **No imperfections, no residual stress, no kinematic hardening, no cyclic plasticity, no follower loads, no finite strain** (`not_imperfections`, `not_fatigue`, `not_fracture`, `large_rotations`): a collapse load of the perfect model is an upper estimate of the real structure's. [PHASE25A_HANDOFF.md](PHASE25A_HANDOFF.md) lists what each of these needs.
7. **Branch switching** is refused with a plastic material.
8. **A run is invalidated by the whole-model hash, not by the dependency of its requirements** (finding of 0.4, see Part 0): adding a study to a project makes every run of that project `base_hash`-stale although the requirements it depends on did not change. The rule was not changed.
9. **The result of an attempt of an external agent is not stored** (0.2): only the attempts of the deterministic engine are kept in the result store at the end of a run.
10. **UI-3 must still adopt the result store and `lab_editor_unsaved`** ([PHASE24D_HANDOFF.md](PHASE24D_HANDOFF.md)). The Phase 25A additions to the demo live in a **copy** of it (`examples/nonlinear-arc-length-demo-25a.lab`) because `tests/test_ui_assistant.c` asserts that the demo has exactly two runs; merging them needs that assertion to change, and the Mac-side checks of the window against the merged project.
11. **B3 is slow** (a solid of 3000 elements, about five minutes; a finer one does not reach 1.5): it is `make test-shell-solid`, a long lane, outside `make test` and `make verify`.
12. **The Box answer is for the perfect model with an Al 6061-T6 hardening of 0.72 GPa from a typical Ftu / elongation (synthetic, stated in the provenance)**; the sensitivity to the hardening is below 1 % in the lateral case (H = 0 .. 1.5 GPa) and 11 % in the vertical one (3.99 .. 4.43).
13. **An intermittent failure of `tests/test_hub.c:111` (`lab_hub_take_finished(a) == 0`, the check that a cancelled question leaves nothing finished in the window's hub) that predates this phase.** Measured with six parallel runs of the binary on a loaded host: 27 failures in 150 runs at the base commit `89ab7d4`, 15 in 151 at this phase's tree,
    always that assertion; alone and on an idle host it passes. It is in the layer of the window, which this phase was not to touch (source and test unchanged). It made the lane `release-all` of a complete `make verify` fail once (the other lanes of that run passed; the lane re-run alone on the same commit passed).
    The owner of the window should look at it: either a finished event survives the cancellation, or the test races a worker that finishes just before the cancel is seen.
