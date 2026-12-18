# Phase 23H — arc-length path following in the nonlinear shell

Baseline `05aff34` (Phase 23G), branch `main`. Machine: DGX Spark, aarch64 Linux, gcc 13.3.0, `-O2 -g`, single thread for every timing.
Raw data and logs: `tmp/phase23h/` (design memos, run logs, the C3 source notes). Handoff: [PHASE23H_HANDOFF.md](PHASE23H_HANDOFF.md).
Reference text of the method: [Nonlinear structural mechanics, "Arc-length path following"](NONLINEAR_STRUCTURAL.md).

> **Status: the phase is NOT complete. Gate C3 (snap-through roof of Sze, Liu & Lo 2004) is BLOCKED and the work stopped there, as the specification requires.**
> Parts A and B, gates C1, C2 and C4 (strip) and the regression C5 are done and committed; Part D (exploration of the Box 139.104 g) and the
> final C3 / C4 numbers were not run. The two reasons for the stop are in section 4.

## 1. Gates

| Gate | Measured | Threshold | Result |
|---|---|---|---|
| C1 critical point of the perfect strip, 16 / 32 / 64 elements | `SIMPLE_BIFURCATION`, P_c +0.0041 % of the linear Pcr on all three meshes (2.471299 / 2.468321 / 2.467578 N against 2.471197 / 2.468220 / 2.467476), `rho` 1e-26 .. 1e-24, `dn` 0 -> 1, tests agree, bracket width 7.6e-6 of the step | 0.1 %, `phi.F_ref` ~ 0 | PASS |
| C1 fundamental path | `n_neg = 0` below, `1` (UNSTABLE) at every point beyond the bracket, up to the target | continues with `n_neg = 1` | PASS |
| C1 secondary branch, P/Pcr_Euler = 1.1 / 1.3 / 1.6 | tip rotation error on 64 elements **-0.0322 / -0.0083 / -0.0022 %** (32 elements -0.165 / -0.040 / -0.009 %, 16 elements -0.699 / -0.169 / -0.037 %); successive changes shrink by 0.248 (order **2.01**) at every load; deflection and shortening within 0.02 / 0.05 | <= 1 % on the finest mesh, convergence observed | PASS |
| C1 stability of the secondary branch | every point `STABLE`, `n_neg = 0`; branch status OK; expected (stability exchange) and observed negative eigenvalues agree; the minus branch is the exact mirror image (alpha, w to 1e-9) | STABLE | PASS |
| C2 imperfect strip (S3, Fz = 1e-3) | no critical point, all 61 accepted points STABLE; 61 **identical** load factors compared with load control (no interpolation needed): max displacement 1.9e-13, reaction 7.8e-14, strain energy 3.7e-13, final tip fields 3.3e-16 relative | <= 1e-6 | PASS |
| C3 hinged cylindrical roof, both thicknesses | **not run** | see section 4 | **BLOCKED** |
| C4 step sensitivity, strip | maximum arc length 0.2 / 0.1 / 0.05: `lambda_c` changes 1.7e-9 and 2.8e-9; final tip rotation 2.2e-16 and 3.3e-16; the secondary-branch points of the coarse and half runs against the cubic interpolation of the finest run (21 points): 2.9e-7 and 6.8e-8 | `lambda_c` <= 1e-4, curves within a documented tolerance | PASS (strip); **C3 part open** |
| C5 load / displacement control, 23D stability, 23C validations | the full suite: exit 0, all baseline PASS lines present (section 3) | invariant | PASS |
| C5 sanitizers | ASan + UBSan (`-O1`, `detect_stack_use_after_return=1`, `halt_on_error=1`, leak detection on): no finding in `test_arc_toy`, `test_arc_length` (c1, c2, c4, storage, refusals), `test_elastica`, and `tests/test_arc_length_agent.py` against the sanitized `labctl` | clean | PASS |

Timings (strip, one thread): 16 elements 0.08-0.16 s per run (98-189 factorizations), 32 elements 0.36-0.67 s, 64 elements 1.3-2.4 s; the whole C1 matrix (9 runs plus the mirror pair) 12.4 s, C2 3.4 s, C4 1.5 s.

## 2. What was built and why (decisions)

The design memos are `tmp/phase23h/DESIGN_FOR_OPUS.md` (the proposal) and `tmp/phase23h/DESIGN_DECISIONS.md` (the frozen decisions after the review).

**Constraint (A1).** Riks normal plane (pseudo-arclength): linear in the correction, so no root selection, no complex roots, and no separate branch for quadratic constraints
that would never be exercised (A4 root selection therefore does not apply and was not implemented; this is a deliberate omission, not an oversight). Cylindrical Crisfield
would have needed it and gives nothing here; the updated normal plane (Ramm) loses the correction on a fixed hyperplane and the review found no advantage. The review (Opus, one consultation) kept this choice and the fixed normal, and
argued that a snap-back is an artefact of the projection on (lambda, controlled displacement): in the full space the path is a smooth curve and the plane works as long as `ds` is smaller than the radius of curvature.
The bordering uses one factorization with `nrhs = 2` (`K y_R = R`, `K y_F = F_ref`) per Newton iteration; the review's point about cancellation near a fold was adopted (bordered residual measured, one refinement step when above 1e-10).

**Scaling (A2).** Dimensionless, mesh independent: RMS over the nodes of translation / bounding-box diagonal and of the rotation in radians, plus the load factor divided by `arc_load_scale`. The alternative of weighting the load by the
linear response `||K0^-1 F||` would have calibrated `ds` on an axial shortening of 1e-5 and made the post-buckling steps tiny (review, adopted: keep `Lambda`).

**Predictor sign (A3).** Continuity with the previous secant, never the sign of the determinant (which also changes at a simple bifurcation that the path crosses in the same direction). The record stores `sign(det K) * sign(d lambda / d s)`,
constant on a regular stretch, as a per-step cross-check. A step is rejected if its secant has a negative product with the previous one, if the converged point is farther than 0.5 ds from the prediction (a forward jump, missed by the
backward test) or if the tangent turns by more than 60 degrees. Special cases documented in the method text: first step, branch change, cutback after a rejection, quasi-null pivot.

**Classification (B3).** Three tests, a disagreement is `INDETERMINATE`. The review corrected my first proposal in four blocking points, all adopted: the near-degeneracy estimate was wrong (it divided `mu_2` by the speed of `mu_1`, and at a fold `d mu / d lambda` diverges, which
would have turned every limit point into a false MULTIPLE); the eigenproblem and `rho` must use the scaled metric (`K phi = mu W phi`, dual norm of `F_ref`) so that they do not depend on units; the upper threshold of `rho` depended on the
mesh (a point load on a fine mesh has `rho` of order 1 / sqrt(N)), so there is a single threshold at 1e-4 and the geometric test (sign of `d lambda / d s`) decides the other half; `dn > 1` in the detecting step does not prove a cluster (bisection continues until it persists at the tolerance width).
Further adopted: probes never move a bracket on an unreliable inertia; a block of three vectors with Rayleigh-Ritz instead of a deflated inverse iteration; the cubic Hermite value at the root of `mu(s)` (and the stationary value) for `lambda_c`.
One more fix was found while testing and is not in the review: the slope of `mu_2` must be taken over the **whole detecting step**, not over the final bracket (1e-6 wide), where it is noise and declared every bifurcation near-degenerate.

**Branch switching (B4).** Predictor `u_c + xi d` with `d = phi - <phi, t> t` (so the recipe also works for a transcritical bifurcation: tested on a closed-form system), `xi = arc_initial` then `xi/2`, `xi/4`, the plane normal to `d` so that the modal amplitude is pinned and Newton cannot fall back on the fundamental path.
The base is the converged lower end of the bracket; the committed baseline (previous state, external force, external work) is re-based. After the review a found defect was fixed: a failed branch must roll the committed state back to the last successful one (tested). Only the first simple bifurcation of the fundamental path is switched.

**API and storage (B5).** `structural.nonlinear.control` is **0 `structural.path` / 1 `arc_length`** (see deviations); fourteen new persistent fields, project format `LAB 16`, payload `LABNL004` with the critical points, the stored modes, the branch reports and the per-step diagnostics;
`structural.result.nonlinear.arc_length`, extended `structural.curve`, `structural.result.critical_mode`; verification study kind 4 on an arc-length study with the new structural metric 11 (the load factor of critical point `axis`). Formats, fields and examples are in
[PROJECT_FORMAT.md](PROJECT_FORMAT.md) and [AGENT_API.md](AGENT_API.md).

**Additions beyond the specification** (all tested): `ARC_*` partial-path endings (a valid partial path is published instead of an error with no result, because losing a long path at its last step is the worst outcome for an exploration); stagnation detection (a residual that hovers within 100 times the tolerance
ends the run with "the tolerance is below the numerical noise floor of this model" instead of crawling through the 1000-increment capacity; it was found with a thin 1 m strip at `force_tolerance = 1e-9`); the second-order coefficient of the branching equation for simple bifurcations; a bitwise determinism check of two complete runs.

**Tests.** `tests/test_arc_length.c` (strip: C1, C2, C4, storage, refusals), `tests/test_arc_toy.c` (the real driver on closed-form systems: von Mises truss with snap-through, the same truss behind a soft spring with snap-back, a symmetric pitchfork, a transcritical bifurcation, a double eigenvalue, every requested termination,
the capacity, a quasi-null pivot injected at an iterate, a failed branch), `tests/test_arc_length_agent.py` (API, store, critical mode, verification study, refusals), `tests/elastica_exact.h` (the exact elastica of 23D, shared). The toy systems give: limit loads to 4e-11 of the closed form, snap-back through a soft spring
with the controlled displacement decreasing at 16 steps, the pitchfork load to 1e-16 and both secondary branches to 2e-16 of `lambda = k_theta theta / (L sin theta)`, the transcritical branches to 3e-16, MULTIPLE declared for `dn = 2` and never switched.
These test the **algorithm**; they are not a substitute for C3, which needs the shell element and the published data.

## 3. Regression (C5)

Baseline at `05aff34` (untouched copy of the tree): `make test` exit 0, 90 test invocations, 15 minutes (`tmp/phase23h/baseline_make_test.log`).
After the change (final tree, `make -k test` on a copy): **exit 0, 96 test invocations (90 + the five modes of `test_arc_length` and `test_arc_toy`) and 3 Python API tests, 15.4 minutes; every PASS line of the baseline is still present** (83 PASS lines against 82: the new API test). Native UI acceptance
(`tools/run_acceptance.py build/release/lab --structural-acceptance`): 96 checks PASS, as in 23D. ASan + UBSan on the final tree: no finding (table above), including the three Python API tests against the sanitized `labctl`.
Two defects were found by the suite on the way and fixed before the final run: the new payload validation rejected every ordinary (path-controlled) result because it compared the `complete` word wrongly (`test_nonlinear`), and `test_shell_verification` asserts that the first invalid
verification metric is 11, which is now valid (metric 11 is the critical load factor): the test now checks 12; this moves the boundary of a range by design, no threshold was lowered.

Existing tests that had to change, and why: the stored-payload magic `LABNL003 -> LABNL004` in the two Python agent tests (`test_nonlinear_shell_agent.py`, `test_nonlinear_stability_agent.py`), the project version `LAB 15 -> LAB 16` in `test_core.c`, `test_failures.c`, `test_autodesign.py` (a literal manifest line of a fixture) and
`tests/fixtures/portable/arm.lab/manifest`, `examples/nonlinear-bar.labscript` (the record has fourteen more fields, all zero), and `tests/test_elastica.c` (the elliptic-integral functions moved verbatim to `tests/elastica_exact.h`; its output is identical). No threshold of any test was changed. AutoDesign code was not touched.

## 4. Gate C3: why the work stopped

Two independent blockers. Neither is a numerical failure of the driver.

**(1) The reference data cannot be verified at the precision the gate needs.**
* The primary source is K.Y. Sze, X.H. Liu, S.H. Lo, *Popular benchmark problems for geometric nonlinear analysis of shells*, Finite Elements in Analysis and Design 40(11) (2004) 1551-1569, DOI 10.1016/j.finel.2003.11.001. The publisher page is paywalled.
  Semantic Scholar lists a green open-access copy, `http://hub.hku.hk/bitstream/10722/54269/2/92945.pdf` (HKU Scholars Hub 10722/54269, CC BY-NC-ND), but the record and the PDF both answer a Cloudflare challenge (HTTP 403, "Just a moment...") to every non-browser client.
  I did not try to get around it. **If the PDF is placed in `tmp/phase23h/c3src/`, the data entry takes minutes.**
* What exists is third hand. COMSOL 6.4 ("Postbuckling Analysis Using an Incremental Arc Length Method") prints 8 load / displacement pairs for **t = 6.35 mm** as "target data from Ref. 1" (Sze et al.). The Dolfiny demo repository (`demo/continuation/tdc_shell_naghdi_cylindrical_roof_sze2004.csv`)
  holds 36 rows labelled "Sze (2004) Table 9d reference data (S4R, 24x24 mesh, P_max = 3000)", geometry "Fig. 9a", R = 2540, axial half-length 254, half angle 0.1 rad, h = 6.35, E = 3102.75, nu = 0.3, straight edges hinged; seven of the eight COMSOL pairs are rows of that file and the eighth differs (COMSOL 485.1 N, Dolfiny 501.3 N at w = 15.501 mm), so the two transcriptions agree on seven of eight rows and one of them has an error that only the primary source can resolve (this paragraph said "all 8" in the first version of this report; that was wrong and is corrected in the close-out, see the addendum).
  The Kratos wiki shows the h = 12.7 variant (same geometry and material) only as a plot. **For t = 12.7 mm no tabulated value was found.**
* The reference is a **numerical S4R 24x24 solution tabulated at sampled loads**, not an analytic limit load. For t = 6.35 the samples give a maximum of 585.9 N at w = 12.892 mm and a minimum of -386.4 N at w = 15.778 mm (and a displacement that goes back from 17.008 to 14.451 mm while the load falls from 24.9 to -342.6 N: the snap-back); the true extrema lie between
  samples. "Limit loads within 2 % of the references" therefore needs a decision on how a limit load is read from sampled data. I did not use any remembered or digitised value.

**(2) The project model cannot express the panel.** The shell mesh of a structural study is built from the section families (`rectangle`, `box`, `I`, `channel`: at most five straight walls, `lab_reduced_walls`). A cylindrical roof panel discretised by rectangular flat facets is compatible with the element (each facet of
a faceted cylinder is a rectangle: axial length x chord; the 4-node element and the nonlinear driver need nothing else), but there is no way to create it today. Options, with the affected places: (a) a new section family "arc panel" (radius, angle, thickness; a `radius` in the wall record so that the nodes of a wall lie on the circle; `lab_section_properties`, `lab_reduced_walls`,
`reduced_mesh.c`, cross-fidelity, junction, mode tracking and boundary code that switch on the family; shell idealization only); (b) a generic faceted-shell input (mesh nodes and quads) for the nonlinear shell, which is a larger API. I did not start either, because both change the product surface (UI section list, API, documentation) and the choice is not mine.

Also note (review): the published reference uses symmetric boundary conditions on a quarter or a half model in many implementations; on the **full** panel a thin shell can show asymmetric bifurcations before the first limit point, which would make the gate "only limit points" false by construction. Which model Sze et al. use for each thickness has to be read from the paper before the gate is fixed.

What would unblock it: the paper (or an explicit approval to use the two concordant transcriptions for t = 6.35 and to treat t = 12.7 separately), the rule for reading a limit load from the sampled table, the model (quarter / full) and the choice between (a) and (b).

## 5. Part D (exploration of Box 139.104 g)

Not run in Phase 23H (stopped at C3). Run in Phase 23H-close: see section 7.4.

## 6. Deviations from the specification

1. **`control` has two values, not three.** `0 = structural.path` (the historical load or displacement control, selected by the factors of the path records) and `1 = arc_length`. A separate "load" / "displacement" value would have been a label that contradicts the path
   (a path can mix load, displacement and thermal factors in successive segments), or a new validation that rejects existing projects. The wording of the specification ("load | displacement | arc_length") is kept in the documentation as two uses of `path`.
2. **No quadratic-constraint root selection (A4)**: the constraint is linear, see section 2.
3. **Project format `LAB 16` and payload `LABNL004`** (the verification container is unchanged); `structural.path` is refused under `arc_length` (option 1 of A7 was chosen for the prescribed displacements, option 1 also for the path).
4. **A failing arc-length run publishes a valid partial path** (`ARC_STEP_TOO_SMALL`, `ARC_NO_CONVERGENCE`, `ARC_CAPACITY`, `complete = false`) instead of an error without result, unlike the load-controlled driver whose errors publish nothing.
5. **Subagents**: Opus was consulted once, before implementing, on the four points the specification names (see section 2 for what was adopted, changed and added). Haiku was **not used**: the benchmark matrices of C3 do not exist and the documentation edits were short and tied to code I had just written;
   delegating them would have cost more than doing them.
6. The elastica stations of C1 are reached **exactly** (a final Newton at fixed load factor from the interpolated state) instead of interpolating between path points, and C2 compares at identical load factors (no interpolation), which is stricter than the specification.
7. **Not done:** C3, the C3 part of C4, Part D, and the final commit title of the specification (the work is committed under a title that says it is partial).

## 7. Close-out (Phase 23H-close)

Decision of the planner: gate C3 is **deferred** to the phase that brings general quadrilaterals and imperfections (curved geometries become representable there); no arc-shaped section family and no mesh import were added. The algorithm counts as validated for limit points, snap-back and simple bifurcations by the closed-form tests, the elastica and C1 / C2 / C4;
snap-through of **curved shells** is **not** validated against a published benchmark. The validation status is written in [NONLINEAR_STRUCTURAL.md](NONLINEAR_STRUCTURAL.md) and in the [handoff](PHASE23H_HANDOFF.md).

### 7.1 Candidate data and a correction

The two transcriptions of the Sze et al. table (thickness 6.35 mm) are kept in `tests/fixtures/candidates/` with URL, commit, checksum and access date (2026-10-21), as candidates that no test reads. **Correction of section 4 and of the first summary:** the two transcriptions do not fully agree. Seven of the eight
pairs of the COMSOL table are rows of the Dolfiny file; the eighth is 485.1 N at 15.501 mm in COMSOL and 501.3 N at 15.501 mm in Dolfiny. The statement "all 8 pairs are rows of that file" was wrong (it had not been checked row by row); only the primary source can say which value is right.

### 7.2 Partial paths: what was missing (23E-0 rules) and what was fixed

A failed arc-length run publishes its partial path. The 23E-0 rules for the critical point (termination at the top level of the summary, of `result.nonlinear` and of the evidence; nothing that means converged / complete / ok / verified) held on `structural.solve`, the summary and `result.nonlinear` (`complete = false`, `termination` named), but the **evidence** did not:
`NumericalEvidence` named a path that was not complete `CRITICAL_POINT` unconditionally, and my first version stored a partial arc-length level as "1" (a critical point). Fixed, with C and Python tests:
* the level carries the real termination code (0 COMPLETE, 1 CRITICAL_POINT, 5-10 the requested arc-length stops, 11-13 `ARC_*`; 2-4 and anything above 13 are invalid); a requested stop is a complete path, a critical point and a partial arc-length path are not, with two distinct warnings (`CRITICAL_POINT` as before, new `PARTIAL_PATH`, bit 32768) and distinct counters (`critical_point_levels`, `partial_path_levels`);
* `numerical_evidence.termination` names the first level that did not end by a requested stop (it was the constant `CRITICAL_POINT`), `path_complete` is false, `evidence_verified` is false and the confidence is capped at POOR for both kinds;
* `stability.stable_path` was false for **every** arc-length run (it required `COMPLETE`); it is now true for a stable run that ended by a requested stop and false otherwise, and `stability.summary` says `PARTIAL_PATH` for a partial path (it said `ALL_ACCEPTED_INCREMENTS_STABLE` for a partial path whose accepted increments were stable);
* a run whose requested secondary branch failed is `complete = false` and is a partial path in the evidence whatever its last stop was;
* the native application shows `arc length: <termination> (PARTIAL path) · n critical point(s)` for an arc-length result instead of a stability line that could read as "fine" (one text line; the evidence callouts loop knows the new warning bit); no other interface change.
Tests: `tests/test_verification.c` (codes, counters, warnings, invalid codes), `tests/test_arc_length_agent.py` (every surface of a stable complete run and of an `ARC_CAPACITY` partial path, the claims scan of 23E, the evidence of three partial levels).

### 7.3 Defects of the driver found by exploring a real model

Running the Box 139.104 g in axial compression (local buckling of the webs, two linear factors 4 % apart) exposed three weaknesses that the closed-form and strip tests could not (all fixed, tests added):
1. **A step that crossed two critical points lost the second one.** The inertia went 0 -> 2 in the detecting step, the bisection closed the first crossing (0 -> 1) and the second (1 -> 2) was never recorded. Now the search goes on from the upper end of each located crossing until the inertia is that of the new point and every crossing is recorded (`tests/test_arc_toy.c` case H: two modes 4 % apart in one step, both located at the closed-form loads 2 and 2.08).
2. **The probes used the tangent of the lower bracket end as plane normal.** Close to a singular tangent the tangent follows the null mode and can have a negative product with the chord, which ended the search with the bracket not narrowed. Probes now use the plane normal to the chord of the bracket (the strip, the toy systems and the step sensitivity are unchanged).
3. **The second eigenvalue cannot see a neighbour on a shell.** The drilling rotations have an artificial stiffness that makes them the lowest eigenvalues of the generalised problem (mu about 0.079 on the box, constant along the path), so the 3-vector Ritz block holds drilling modes and a second buckling mode is hidden. The eigenpairs at the final ends of a bracket are not affected (the critical mode is by then the nearest to zero) but the near-degeneracy estimate is. A rule on consecutive critical points was added: two bifurcation-type points of the fundamental path within 5 % of the load factor are a cluster (`MULTIPLE_BIFURCATION`, `near_degenerate`) whatever their individual tests said, and a branch switch at one of them is withdrawn (case I: a close mode behind soft modes, met in another step).

### 7.4 Exploration of the Box 139.104 g (Part D, exploration only: no verdict, nothing to AutoDesign)

Model: the AutoDesign design `box-85b1431c` (W 25, H 51.4, tw = tf = 1.4 mm, L 250 mm, aluminium 69 GPa / 0.33, clamped at x = 0 with all six DOF fixed, tip load 1000 N introduced through the shear-carrying walls; vertical = webs, lateral = flanges), rectangular MITC4 shell, no offsets and no couples (admissible in the nonlinear shell). The **F3 level (5 mm)** is the "refined" shell level of the fidelity ladder; 2.5 mm
is the finest static level (`REF`) and 1.25 mm the finest buckling level of this design. Driver: `tmp/phase23h/box139/explore_box.c` (direct C driver with an observer for time and resident set), logs `tmp/phase23h/box139/*.log`. The reference load of the paths is the 1000 N tip load (load factor 1 = 1000 N).

**Linear factors** (this exploration, same meshes): lateral 2.935984 (5 mm), 2.856692 (2.5 mm), ladder 2.834993 (1.25 mm); vertical 15.254463 (5 mm), ladder 14.273529 (2.5 mm), 13.997970 (1.25 mm); second factors 3.138 (6.9 % above) and 15.465 (1.4 % above). A third load case was added as a control, axial compression of the whole end section (it is not a design load case):
29.493 and 30.718 (4.2 % apart) at 5 mm, 28.731 and 29.877 at 2.5 mm, 28.337 and 29.524 at 1.25 mm (the linear solve at 142 k DOF took 638 s).

| Load case | Mesh | Path | Result |
|---|---|---|---|
| lateral tip load | 5 mm | to 4.0 x the linear factor (load factor 11.74) | **no critical point**, n_neg = 0 at all 64 points; max tip displacement 68 mm |
| lateral tip load | 2.5 mm | to 1.5 x | no critical point (34 points) |
| lateral tip load | 1.25 mm | to 1.3 x | no critical point (31 points) |
| vertical tip load | 5 mm | to 1.6 x (load factor 24.4) | no critical point (40 points); tip displacement 32 mm |
| axial compression (control) | 5 mm | to 1.5 x | 2 critical points, `MULTIPLE_BIFURCATION` (cluster): 29.7725 (linear + 0.95 %) and 30.9672 (+ 0.81 %) |
| axial compression (control) | 2.5 mm | to 1.15 x | 2 critical points, cluster: 28.8102 (+ 0.28 %) and 29.9593 (+ 0.28 %) |
| axial compression (control) | 1.25 mm | to 1.1 x of a guessed 29.0 (31.9) | 2 critical points, cluster: 28.3680 (linear 28.3373, + 0.11 %) and 29.5656 (linear 29.5239, + 0.14 %) |

**The design load cases have no critical point.** The smallest eigenvalue of the tangent relative to the initial tangent (`K0^-1 K_T`) falls from 1 to 0.37 at load factor 0.97, 0.07 at 2.08 and **0.006 at 2.87 (the linear factor is 2.936)**, then keeps decaying (7e-4 at 3.65, 1e-5 at 6.7, 1e-7 at 11.8) without ever reaching zero (vertical case: 0.08 at 11, 1e-4 at 16.9 against the factor 15.25, 2.6e-5 at 22.6).
The tangent stays positive definite: this is a smooth path through a near-neutral plateau of the local wall mode, the behaviour of an imperfect structure (the clamp, the load introduction and the shear make the pre-buckling state of the walls not exactly planar) and not a bifurcation. The linear factor is where the stiffness of that mode almost vanishes, not a load where the elastic path ends or branches.
It is a property of the elastic model; material yielding is not modelled.
**Mode of the softest tangent** (where the stiffness is lost; not a critical mode, there is none): lateral load, early the loaded end of the +y web (last tenth of the span), then from load factor 1.4 on the **-y web (93 %, the compression side) between 0.1 and 0.4 L from the clamp** (peak at 0.2-0.3 L), which is the mode of the linear factor 2.936; vertical load, early both flanges at the loaded end, then from about 10 the **compression flange (-z, 55-58 %) with both webs (22 % each) at 0.1-0.3 L from the clamp**.

**The first critical point of the model**, in axial compression: a **cluster of two** critical points, 4 % apart at every mesh (28.37 / 29.57 at 1.25 mm, ratio 1.042), both declared `MULTIPLE_BIFURCATION` (the second eigenvalue sees the drilling cluster, the rule of consecutive points declares the pair); **no secondary branch is followed** (a cluster is only declared) and no
simple bifurcation exists in any of the cases examined, so no branch was followed on the box. The critical mode lies **in the last tenth of the span (96-97 % of its weight at 5, 2.5 and 1.25 mm) on the two webs (91 %, 93 % and 94 %)**, i.e. in the load-introduction zone at the loaded end, which the AutoDesign certification excludes by its policy. The pair has `rho` 7e-7 and 4e-16: the first point is not an exactly symmetric bifurcation (a very small component of the load along the mode), the second is.
The nonlinear critical loads exceed the linear factors by 0.95 % (5 mm), 0.28 % (2.5 mm) and 0.11 % (1.25 mm): the nonlinear model converges towards the linear factor with the mesh.

### 7.5 Cost of a path (one core, `-O2`, DGX Spark) and projection

| Mesh | DOF | Factor (envelope) | Resident set | s per factorization | s per accepted point | Path without critical point (1.3-1.5 x) | Path with 2 critical points (cluster) | factorizations (path / localization) |
|---|---:|---|---:|---:|---:|---|---|---|
| 5 mm | 9 180 | 14 MiB | 30 MB | 0.05 | 0.25-0.3 | 8.7 s (31 points, 130 factorizations) | 12.5 s (22 points, 173; probes 28) | 67 / 106 |
| 2.5 mm | 36 360 | 111 MiB | 163 MB | 0.55 | 2.5-3.1 | 91.6 s (34 points, 146) | 129.5 s (22 points, 190; probes 31) | 66 / 124 |
| 1.25 mm | 142 308 | 848 MiB | 1.03 GB | 7.6-8.0 | 25-33 | 1 035 s (31 points, 130) | 1 568 s (22 points, 170; probes 28) | 66 / 104 |

Per accepted point 3-4 Newton factorizations (the pre-critical path is nearly linear: 3-4 iterations), assembly 0.27 s per call at 142 k DOF (3 % of the time); the localization is 17 probes per fully resolved crossing, each a short Newton solve (about 3.5 factorizations including the classification) plus 3 factorizations for the eigenpairs of the anchor and of the two final ends: 52-62 factorizations per crossing,
i.e. 400-500 s at 1.25 mm. The part of the time that is neither assembly nor factorization (the eigen iterations and the bookkeeping) is about 10 % of a path with two crossings: 13 s at 36 k DOF and 156 s at 142 k DOF. The runs at 1.25 mm were measured with one or two other jobs on the machine: the factorization time with the machine otherwise idle was not measured.

Projection for a study of about 25 paths (the paths of the two kinds above; "optimised" = the probe optimisation of the handoff, 17 -> about 6 probes per crossing, **not implemented, estimated** from 3.5 factorizations per probe, 56 factorizations saved on a path with two crossings):

| Mesh | 25 paths without critical point, serial | 25 paths with 2 crossings, serial | same, optimised | 20 cores, ideal | 25 x resident set |
|---|---|---|---|---|---|
| 5 mm | 3.6 min | 5.2 min | 4.1 min | 0.3-0.4 min | 0.8 GB |
| 2.5 mm | 38 min | 54 min | 41 min | 3-4.4 min | 4 GB |
| 1.25 mm | 7.2 h | 10.9 h | 7.8 h | 35-52 min (two waves of at most 20 paths; memory-bandwidth contention is not included, expect 1.2-1.5 times) | 26 GB |
A path without a critical point costs the same with and without the optimisation; the saving is 28 % of a path that crosses two points (1 568 s -> about 1 120 s at 1.25 mm). At 5 mm and 2.5 mm a whole study is minutes; at 1.25 mm it is an overnight run on one core or under an hour on the machine's cores.

### 7.6 Demo project

`examples/nonlinear-arc-length-demo.lab` with the script `examples/nonlinear-arc-length-demo.py` and the description [NONLINEAR_ARC_LENGTH_DEMO.md](NONLINEAR_ARC_LENGTH_DEMO.md): nine studies (the strip perfect with both branches, fundamental path only and imperfect; the box lateral, vertical and axial arc-length paths and their three linear buckling studies at 5 mm). It opens and solves with `labctl` on the CPU (about 75 s for all nine); `tests/test_arc_length_demo.py` is part of the suite.
The von Mises truss and the other closed-form snap-back systems are not representable as projects (they are algorithm tests; the nonlinear tools handle shells only and a panel with a limit point needs curved geometry), and the Box at 1.25 mm is not included (142 k DOF, 1 GB, 17-26 minutes): the definition is the same with a smaller `size`.

### 7.7 Limits of this exploration

* No yielding, no imperfection, perfect geometry: the "no critical point" of the design load cases says nothing about the capacity.
* The 1.25 mm paths were short (1.1-1.3 x of a factor) because of the cost.
