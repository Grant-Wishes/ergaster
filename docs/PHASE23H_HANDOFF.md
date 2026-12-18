# Phase 23H handoff — arc-length path following, critical points, branch switching

Baseline `05aff34`. Numbers, decisions and deviations: [the Phase 23H report](PHASE23H_ARC_LENGTH_REPORT.md). Method text: [Nonlinear structural mechanics](NONLINEAR_STRUCTURAL.md). **Gate C3 is open (data and geometry), see the report.**

## What the code does now

* `src/structural/nonlinear_arc.c` is the whole driver: corrector (Riks normal plane, one factorization with two right-hand sides per iteration), tangent with continuity of the sign, rejection tests, step control, termination criteria, detection of an inertia change
  against the last reliable point, bisection of the arc length, eigenpairs of `K phi = mu W phi` (three vectors, Rayleigh-Ritz), classification, branch switching with rollback. `src/structural/nonlinear_driver.h` is the shared internal state (`Nonlinear`) and the six `lab_nl_*` hooks that
  `nonlinear_solve.c` defines; `tests/test_arc_toy.c` defines the same hooks for closed-form systems and links the real driver without the shell.
* `lab_nonlinear_run` dispatches to `lab_nl_arc_run` when `structural.nonlinear.control = 1`; the path-controlled loop is untouched.
* Result: `LabNonlinearResult` gains the arc fields, the 64 critical points (`LabNonlinearCriticalPoint`), the three branch reports and up to 16 stored modes (`modes`, `mode_size = 6 * nodes`); each `LabNonlinearIncrement` gains the branch, the arc length and the per-step evidence.
  The first critical point is mirrored into the legacy `critical` record so that the stability summary and the verification evidence see it.
* Formats: project `LAB 16`, payload `LABNL004`, evidence container `LABVER08` (unchanged). Forward-only, no readers for older files.

## Validation status (updated by Phase 23H-close)

* **Validated:** the algorithm (limit points, snap-back, simple, transcritical and multiple bifurcations, branch switching and its failure, terminations, injected faults) on closed-form systems; the strip against the exact elastica, load control and step sensitivity; the API, the storage and the sanitizers.
* **Exercised, not benchmarked:** local plate buckling of the Box 139.104 g (axial control case: the first two critical points are 0.95 % and 0.81 % above the linear factors at 5 mm, 0.28 % / 0.27 % at 2.5 mm and 0.11 % / 0.14 % at 1.25 mm).
* **Not validated against a published result: snap-through and snap-back of curved shells.** Gate C3 (Sze, Liu and Lo 2004, hinged cylindrical roof) was **deferred by the planner** to the phase that brings general quadrilaterals and imperfections, where curved geometries become representable; no section family or mesh import was added. The candidate data (Table 9d as transcribed by Dolfiny and COMSOL, thickness 6.35 mm only, disagreeing on one row of eight) are in `tests/fixtures/candidates/` with their provenance and **no test reads them**. Read the quarter/whole-model choice from the paper and compare curves by the normalised curve-to-curve distance, not by the sampled maximum (see [NONLINEAR_STRUCTURAL.md](NONLINEAR_STRUCTURAL.md)).

## What the exploration of the Box 139.104 g added (Phase 23H-close)

Two defects of the driver were found by running a real model and are fixed (with tests in `tests/test_arc_toy.c`, cases H and I): a step that crossed two critical points lost the second one, and the probes of the localization used the tangent of the lower end as the plane normal, which turns over close to a singular tangent. The probes now use the chord of the bracket, every crossing of a step is located and recorded, and two bifurcation-type points within 5 % of the load factor are declared a cluster after the fact (the second eigenvalue cannot see a neighbour behind the soft drilling modes of a shell). See the report for the numbers.

## Validated, and what is not (as of the end of Phase 23H)

Validated: the strip (bifurcation, secondary branch against the exact elastica, imperfect path against load control, step sensitivity), closed-form systems (limit points, snap-back, pitchfork, transcritical, double eigenvalue, terminations, injected faults), API, storage, sanitizers.
**Not validated against any published result**: limit points and snap-back in the shell element (C3). The driver logic for them is exercised on the closed-form systems; what the shell adds (large rotations at a fold, the inertia of a thin shell near a limit point, element growth of the unpivoted LDLT there) has not been seen.
Not supported: geometric imperfections, a second switch on a secondary branch, branch switching at a multiple bifurcation (it is only declared), prescribed displacements, `structural.path` together with arc length, the iterative solver, solids, CUDA, offsets, applied couples, follower loads.

## Behaviour worth knowing

* The tolerances must be above the **noise floor** of the model: a thin 1 m strip (t = 2 mm, E = 2e11) cannot go below a force residual of about 2e-9 relative; the run then stops with a message that names the floor. Use the defaults (1e-7 / 1e-8) unless the model is well conditioned (the 10 m strip works at 1e-9 / 1e-10, not at 1e-11).
* Published fields (displacement, reaction, stress) are those of the **last successful branch**; the curve carries all of them. A branch that cannot start is reported `FAILED` and the fundamental end state is published.
* A valid partial path is published when the run ends in `ARC_*`; anything that reads `complete` must keep reading it.
* The eigenpairs are recomputed at the final ends of every bracket (two re-assemblies and factorizations) and the bisection runs to 1e-5 of the detecting step: about 17 probes per critical point. An optimisation that was not needed for the strip but will matter for a model with 142 k DOF (7 s per factorization): a secant on the interpolated `mu(s)` between the bracket ends would reach the same `lambda_c` in about six probes; keep the bisection as the safeguard.
* `critical_tolerance` keeps its load-control meaning; the arc-length bracket tolerance is the new `arc_localization`.

## For the imperfection phase

* The element still requires a planar rectangular reference (`geometry()` in `shell.c`, 1e-9). An imperfection needs quadrilaterals that are not rectangles, or an initial-state input (a displacement field added to the reference). The arc-length driver needs nothing else from the geometry: it works on `r->displacement` and the table of reference forms built from `mesh->nodes`.
* Source and amplitude: use the **stored critical modes** (`structural.result.critical_mode`, unit in the scaled metric, sign fixed by the lowest DOF index among the largest scaled components) scaled to a fraction of the thickness; the mode is available per critical point, together with its eigenvalue, so the imperfection can be defined from the first mode or from a combination of the modes of a cluster.
* A cluster (`MULTIPLE_BIFURCATION`, or `near_degenerate`) is declared, never followed: for imperfections the modes of the cluster are the relevant ones. The Ritz block holds three vectors; a cluster of more than three modes would need a larger block (the constant is `EIGEN_VECTORS`). The stored mode is the vector nearest to zero only.
* Sensitivity studies (about 25 paths) are `kind = 4` verification studies on the arc length plus the imperfection amplitude as a second control; the arc-length study already runs through `verification.study.run` with metric 11.
* The path of an imperfect structure has no critical point to find (a smooth path with a knee: C2 shows the 61 points); the quantity of interest is the **limit load** of the imperfect path (`LIMIT_POINT` with `rho` of order 1) or the load at a given displacement.

## For the UI in the Mac cycle

> **Done in the Mac cycle 23 (part C):** the chart of ANALYZE implements the content below, except the stored critical mode as a deformed shape and the choice of a node/DOF for the abscissa (only the final displacement field of the last branch is stored, not one per increment); see [the Mac cycle report](MAC_CYCLE_23_REPORT.md) and [the demo project](NONLINEAR_ARC_LENGTH_DEMO.md).

The API already returns everything needed to draw the curves; nothing in `src/app` was changed in Phase 23H. Suggested content:
* the control selector (`path` / `arc_length`) and the arc-length settings with their dimensionless units explained (a step of 0.05 is 5 % of `arc_load_scale` in the linear regime and 5 % of the box diagonal in RMS in the displacement regime);
* the equilibrium curve `lambda` against a chosen control displacement (`maximum_displacement_m` or a probe), one colour per `branch`, dashed where `stability = UNSTABLE`, markers at the critical points with their `type`, the `load_factor` and the `tests_agree` flag, a rejected attempt shown as a small cross (`accepted = false`, `rejection_reason`);
* per critical point: the three tests with their values (`rho`, sign change of `dlambda_ds`, inertia change), the bracket and its width, `near_degenerate`, `degeneracy_unknown`, the stored mode as a deformed shape (`structural.result.critical_mode`), the branch report (`OK` / `SUSPECT` / `FAILED`, expected and observed negative eigenvalues);
* the termination as a sentence (`LAMBDA_TARGET`, `ARC_NO_CONVERGENCE`, ... and the message), and the warning that a path with `complete = false` is a partial path;
* the path-following evidence: the step-sensitivity study (metric 11) next to the curve.

## Things not to change

* The rule that the sign of the tangent comes from the secant, never from the determinant, and the three tests that must agree in the classification (`INDETERMINATE` is a result).
* The order "classify, bracket, then commit": a point whose inertia differs from the reliable anchor must be bracketed before it enters the history; probes are never path points.
* The pivot rule and the absence of any shift of the tangent (23D): a shifted matrix changes the inertia silently.
