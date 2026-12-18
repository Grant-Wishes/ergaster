# Phase 23D handoff — nonlinear shell: fast exact element, direct LDLT, stability

Baseline `af3d4ad39742c639498596fd743ae2b5cef33180`, branch `main`. Measurements, gates and deviations are in
[the Phase 23D report](PHASE23D_NONLINEAR_SHELL_PERFORMANCE_STABILITY_REPORT.md). This file says what the code
does now, what is validated, what is not, and where the next phases attach.

## Current state

* **Element** (`src/structural/nonlinear_shell.c`, `nonlinear_shell_jet.h`). CR-MITC4 v1, all `double`, exact
  energy gradient and exact consistent tangent (geometric term included). Second-order forward AD over the few
  quantities each local coordinate depends on (frame 6 variables, nodal rotation 3, linear chain to the 24 DOFs);
  `K` is applied in its in-plane/out-of-plane blocks. About 10 us per call, 30–45 KB of stack, bitwise
  deterministic. The Phase 23C long-double element survives verbatim as the **test-only oracle**
  (`tests/oracle_nonlinear_shell.c`), never in `liblab`.
* **Driver** (`src/structural/nonlinear_solve.c`). Same Newton/secant/line-search/rollback loop. Per-run reference
  table (frames, separated reference forms shared by identical `(a,b,t,E,nu)`; mesh hash checked at every
  assembly), block CSR scatter, and the accepted line-search trial is reused instead of reassembled.
* **Solver** (`src/numerics/ldlt.c`, `include/lab/ldlt.h`). Symmetric indefinite skyline `LDL^T` without pivoting
  on the free DOFs, ordered by the existing RCM (`lab_sparse_reorder`). Symbolic phase with an exact memory/flop
  estimate before any numeric storage; numeric phase with inertia, `log|det|`, scaled-pivot and element-growth
  evidence; multi-RHS solve; refinement helper. States are explicit: `OK`, `QUASI_NULL_PIVOT`, `NONFINITE`,
  `GROWTH`.
* **Stability.** Every accepted shell increment carries the inertia of the reduced tangent
  (`negative`, `quasi_null`, `minimum_scaled_pivot`) and a class `STABLE / UNSTABLE / UNKNOWN`.
  Zero-load tangent is checked first (negative or quasi-null pivot, or asymmetry, is an explicit error:
  mechanism or bad supports). In **load-controlled** segments an inertia change between accepted states is
  bracketed by bisection of the load factor, always restarting from the last accepted state; the bracket, the
  change of the number of negative eigenvalues and the probe counts are published. `stop_at_critical` (default)
  stops at the last stable equilibrium with `termination = critical_point`, `complete = false` and the message
  "critical point: ..."; the solve itself returns `LAB_OK` and a result. `continue_flagged` resumes and marks every
  increment with `negative > 0` as `UNSTABLE`; the path then reports `stable_path = false`.
* **Settings** (`structural.nonlinear`): `solver` (0 auto, 1 direct, 2 iterative), `stability_policy`
  (0 stop_at_critical, 1 continue_flagged), `critical_tolerance` (relative load-factor width, 0 = 1e-3),
  `direct_memory_mb` (0 = 1024). `auto` picks the direct solver when its estimate fits the budget, otherwise
  MINRES+IC(0) and every equilibrium is `UNKNOWN` (stated in `solver_note`).
* **Formats.** Project `LAB 14` (new nonlinear fields), nonlinear payload `LABNL003`, evidence container
  `LABVER06`. Forward-only: no readers for older files.
* **API v2.** `structural.result.nonlinear.stability`, `structural.curve` (`negative_eigenvalues`, `stability`,
  `minimum_scaled_pivot`), `structural.solve` summary (`complete`, `termination`), verification evidence
  (`stability_evidence`, warnings 4096/8192).

## Supported and validated

* Load-controlled shell paths with the direct solver: S1/S2/S3 strip (`tests/test_nonlinear_stability.c`,
  `tests/test_nonlinear_stability_agent.py`), the Phase 23C validations unchanged
  (`test_nonlinear_shell_solve`), exact Euler elastica to 0.2 % in tip rotation
  (`tests/test_elastica.c`), inertia against dense Jacobi eigenvalues (`tests/test_ldlt.c`), production against the
  long-double oracle (`tests/test_nonlinear_shell_accuracy.c`).
* The scope of the element is unchanged: rectangular planar quads, isotropic elastic, dead reference loads,
  zero offsets, no applied couples, no J2/contact, CPU only.

## Not supported (unchanged or new limits)

* Arc length / Riks; geometric imperfections (the element still rejects a non-rectangular reference); follower
  pressure; offsets; couples; CUDA in the nonlinear path; multithreaded assembly.
* The nature of a critical point. Only "the number of negative eigenvalues changed inside the bracket" is
  reported. A limit point of a load-controlled path is **not** detected as an inertia change: no stable converged
  state exists beyond it, so the run ends with `LAB_NONLINEAR_STEP_TOO_SMALL` (its message now says so). A pair
  of eigenvalues that crosses and returns inside one step, or a Newton jump to another branch with the same
  inertia, are invisible to inertia monitoring.
* Stability is a property of the **control**. The inertia is that of the tangent with constrained and prescribed
  DOFs held. Displacement- and thermally-controlled segments record the inertia per increment but are never
  bisected or stopped on.
* Solids and `solver = iterative` carry no inertia: increments are `UNKNOWN`, the stability summary is
  `UNVERIFIED`.
* Newton from the fundamental branch with a tiny imperfection and large load steps can land on the unstable
  branch beyond the knee; the driver then reports it (inertia change), it does not hide it, but following the
  imperfect path needs steps small compared with the knee width (see the elastica test).
* Factorization is not cancellable and a very large model can take seconds (Box 1.25 mm, 142 k DOF: 7 s).

## Hooks for Phase 23E (certification)

> **Done in [Phase 23E](PHASE23E_HANDOFF.md):** the stale solver messages and docs, the untested FAIL branch (corrected), `certify()` reaching `COMPLETE_PASS` through a local gate on linearized stress, one vocabulary of states, and the audit of the historical certificates. The buckling gate is still the linear eigenvalue of the perfect geometry (declared in every certificate); raw peaks still do not enter a verdict.

* The result now says whether a nonlinear equilibrium is verified stable: `stability.stability_verified`,
  `stable_path`, `summary` (`ALL_ACCEPTED_INCREMENTS_STABLE`, `STOPPED_AT_CRITICAL_POINT`,
  `UNSTABLE_INCREMENTS_PRESENT`, `UNVERIFIED`) and the bracket `[load_factor_lower, load_factor_upper]`.
  `LabVerificationLevel/LabNumericalEvidence` expose `stability`, `negative_eigenvalues`, `termination`,
  `critical_lower/upper`; an unstable level caps confidence at POOR and blocks `lab_evidence_verified`.
* The AutoDesign gates were **not** touched. The Section F inconsistencies of the 23D-0 investigation
  (linear-eigenvalue buckling gate without knock-down, raw peaks outside the verdict, untested FAIL branch for a
  singularity-suspected nominal stress, `certify()` unable to reach `COMPLETE_PASS`, stale docs) are still open.
* A nonlinear buckling knock-down can now be defined against a stability-classified load path: the load factor
  at the last stable equilibrium (`critical.load_lo`) is a conservative bound, the bracket is the uncertainty.

## Hooks for Phase 23F (arc length)

* `increment()` is the Newton loop at fixed `record->load`; the unknown `lambda` and the constraint equation enter
  here. The residual is `lambda * F_ref - f_int` (`residual()`); `n->slope` is the secant predictor already kept
  per segment; `commit()` and `restore_committed()` are the only places that publish an equilibrium.
* **Bordering with the multi-RHS solve.** `lab_ldlt_solve(factor, 2, rhs, solution)` solves `K du_F = F_ref` and
  `K du_r = r` with one factorization; the arc-length correction is then the 1x1 Schur complement of the bordered
  system. The factor of the *pristine* tangent exists for free: `increment()` factors it on every iteration, and
  its inertia is the stability signal along the path (`classify()` factors the converged tangent). Near a limit
  point the factorization reports a small scaled pivot, not a failure, until the pivot becomes quasi-null; there
  the bordered system must be solved instead of reporting the iteration as failed (today a quasi-null pivot is a
  recoverable cutback).
* `bracket()` is the place to switch from bisection to a continuation step once an inertia change is seen; the
  fields of `LabNonlinearCritical` already carry the segment, progress, load/displacement/thermal factors and
  inertia of both sides. Distinguishing a limit point from a bifurcation (sign of `K^-1 F_ref . phi` against the
  null vector) belongs there.
* Imperfections: the element requires a rectangular planar reference (`geometry()` in `shell.c`, tolerance 1e-9);
  a geometric imperfection needs either an initial-state input to the driver or relaxing that check. The
  reference table (`LabNonlinearShellTable`) is built from `mesh->nodes`, so an imperfect reference would be
  picked up automatically once `geometry()` accepts it.

## Things not to change

* The long-double oracle and its tolerances (`test_nonlinear_shell_accuracy.c`): they are the definition of
  "exact" for any future element optimization.
* The ordering "classify, then decide, then commit" in `lab_nonlinear_run`: an unstable state must never reach
  `commit()` under `stop_at_critical`; rolling back after the commit would corrupt the work and history.
* `LAB_LDLT_GROWTH_LIMIT`, the pivot rule (`tolerance * row scale`, 1e-12) and the absence of any perturbation of
  the matrix: shifting the tangent changes the inertia silently.
