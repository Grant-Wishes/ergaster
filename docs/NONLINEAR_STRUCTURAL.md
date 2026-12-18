# Nonlinear structural mechanics

`NONLINEAR_STATIC` (study type 2) is separate from linear static (0) and
unprestressed modal analysis (1). The current nonlinear execution path uses
CPU FP64 assembly. Solid studies use the shared symmetric-indefinite MINRES solver; shell studies use a free-DOF skyline
`LDL^T` with inertia (see *Nonlinear shell solver and stability* below) and fall back to MINRES when the direct factor does not fit its
memory budget. For MINRES, positive IC(0) is used as a
preconditioner, trying diagonal shifts 0, 0.001, 0.01, 0.1, 1 and 10 of diagonal magnitude if incomplete factorization breaks down. Only the preconditioner is shifted; K and the residual are unchanged. Otherwise positive diagonal
scaling is used. The tangent itself is not assumed positive definite.
[Paige–Saunders MINRES](https://web.stanford.edu/group/SOL/software/minres/)
permits symmetric indefinite matrices with an SPD preconditioner. True unscaled
residual controls acceptance. The initial restarted GMRES path failed to
converge on the bending system within its iteration budget; it remains the
general nonsymmetric solver for electrical MNA. Explicit CUDA
requests are rejected for nonlinear studies; linear CUDA execution is unchanged.

## Formulations

Small-strain geometry uses engineering strains in order xx, yy, zz, xy, yz, xz.
It supports isotropic elasticity and associative J2 plasticity. Total Lagrangian
elasticity uses F = I + Grad(u), E = (F^T F - I)/2, second Piola stress
S = D:(E - E_thermal), and internal force integral B(F)^T S dV. The tangent
contains both B^T D B and the initial-stress/geometric term. Reported spatial
stress is sigma = F S F^T / det(F). This St Venant–Kirchhoff elastic model is
for finite rotations with small/moderate elastic strain; it is not a general
large-strain material model.

T4 uses one integration point. Affine T10 uses Keast's positive 14-point,
degree-four tetrahedral rule, sufficient for the polynomial elastic tangent.
Material history has one independent state per integration point. Plastic
integration is not polynomial; quadrature and mesh sensitivity still matter.
The quadrature coordinates/weights are mathematical data from
[Keast, 1986](https://doi.org/10.1016/0045-7825(86)90059-9), also tabulated in
[FEniCS FIAT](https://github.com/FEniCS/fiat/blob/master/FIAT/quadrature_schemes.py).
No external FEM implementation is linked.

## Increment lifecycle

The ordered `structural.path` records specify target factors for dead force,
prescribed displacement and temperature rise. Each segment interpolates from
the previous target; no records means one target (1,1,1). Reference pressure
is a dead load, not a follower pressure. Thermal factor zero means each
material's stress-free reference temperature.

An accepted-displacement secant predicts the next increment within each load-path
segment. Predictions are discarded on rejection and reset at segment changes.
Every Newton trial starts from the last accepted material history. Acceptance
requires both normalized free force residual and displacement correction to
pass. Backtracking halves the Newton correction until the residual decreases
or meets tolerance. Failed increments restore accepted displacement, leave
committed material history unchanged, halve the path increment and retry.
Easy accepted increments grow by 1.5, bounded by configured maximum. Attempted
increments and line searches remain in result evidence. Cancellation and
allocation errors publish no completed study.

Force normalization uses a physical scale from external, prescribed and thermal
loading, including local E(T) times integrated thermal strain even when scalar
alpha is zero. It is fixed within a Newton increment and retains the maximum
physical scale encountered along the load path; it never follows the residual. Correction is normalized
by displacement norm with a floor of 1e-6 times reference bounding diagonal.
The solver monitors positive deformed Jacobians at integration points and reference vertices.

## Supported combinations

| Geometry | Material | Contact |
|---|---|---|
| Small strain | Elastic, including local temperature properties | Frictionless fixed plane |
| Small strain | J2 perfect plastic / isotropic hardening | None |
| Total Lagrangian | Elastic, including thermal strain | None |
| Corotational shell (large rotations, small strains) | Layered J2, perfect plastic / isotropic hardening (Phase 25A, [PLASTICITY_SHELL.md](PLASTICITY_SHELL.md)) | None |

Geometric nonlinearity plus J2 for beams or solids (the shell does it since Phase 25A), geometric nonlinearity plus contact, plastic contact, follower loads, arbitrary
finite-strain plasticity, self-contact and friction are not supported. Definitions
reject plastic contact, geometric contact and geometric J2 combinations. A nonlinear study is
required for temperature-property tables; existing linear studies retain their
constant-property semantics.

## Results and limits

Immutable structural results retain reference geometry, final displacement,
reactions and a dedicated nonlinear payload: raw quadrature strain/Cauchy stress,
plastic history, attempted/accepted increments, contact gap/pressure and work.
The ordinary element summary is a quadrature-weighted average; it is not a
replacement for raw integration-point values. External work uses trapezoidal
integration along the accepted path. Its discrepancy from stored elastic energy,
plastic work and penalty energy is numerical evidence, not exact conservation.
Thermal loading additionally requires thermal-work accounting before claiming a
closed mechanical balance.

Current bounds: 64 load-path segments, 32 contact planes, 10,000 attempted
increments, 2,000,000 integration points. Large results can consume substantial
memory. Newton scratch never belongs to Project Definition. Raw field sizes and solver diagnostics must be inspected before increasing resolution.

## Nonlinear shell solver and stability (Phase 23D)

**Element.** The corotational MITC4 element evaluates its exact internal force and consistent tangent (geometric
term included) in `double`, by second-order forward AD over the quantities each local coordinate depends on, not
over all 24 DOFs. No differencing, no first-order approximation and no `long double`. The Phase 23C long-double
implementation is kept as a test-only oracle; the production element agrees with it to 3.1e-12 (force) and 8e-16
(tangent, Frobenius) over 78 states. Details and cost: [the Phase 23D report](PHASE23D_NONLINEAR_SHELL_PERFORMANCE_STABILITY_REPORT.md).

**Direct solver.** `solver = auto` (default) factors the free-DOF tangent with a skyline `LDL^T` without pivoting
(reverse Cuthill-McKee order, envelope profile, memory estimated before allocation against `direct_memory_mb`).
A pivot is classified against `1e-12` times the largest entry of its row; a quasi-null pivot, a nonfinite pivot or an
element growth above 1e3 is reported explicitly and never hidden. Inside Newton a quasi-null pivot is a recoverable
failure of the increment (cutback). The zero-load tangent must be positive definite: a mechanism or bad supports is an
explicit error. `solver = direct` fails if the estimate exceeds the budget; `solver = iterative` keeps MINRES+IC(0).
Every direct Newton system is solved with two steps of iterative refinement against the true tangent (double-double
residual; `tests/test_ldlt_production.c` observes every production solve): on the strip tangents of the stability tests the
refined residual is about 2.5 to 3 times below the unrefined one and never above it (S1 5.5e-12 vs 1.8e-11 at most, S2 1.3e-13
vs 2.2e-13; the unrefined worst case of the LDLT unit tests, 1.4e-12, is the 13x13 Laplacian shifted by 1.19, 2-norm condition
number 1.0e4 because 1.19 is close to an eigenvalue, smallest |eigenvalue| 6.4e-4).

**Stability.** For every accepted increment the inertia of the **reduced tangent** (constrained and prescribed DOFs
held) classifies the equilibrium: `STABLE` (no negative pivot), `UNSTABLE` (at least one), `UNKNOWN` (no inertia:
iterative solver, solids, quasi-null pivot or growth). Stability depends on the control: an equilibrium that is
unstable under load control can be stable under displacement control, and the inertia recorded in a displacement- or
thermally-controlled segment is that of the tangent with the prescribed DOFs held.

**Critical points (load control).** When the number of negative eigenvalues changes between two accepted states of
a segment whose load factor varies, the change is bracketed by bisection of the load factor. Each probe restarts from the
last accepted state; a probe that converges with the same inertia is a normal accepted stable increment; a probe with
another inertia only moves the upper side; a Newton failure ends the search and reports `tolerance_met = false`.
`stop_at_critical` (default) publishes the last stable equilibrium with `termination = CRITICAL_POINT` and
`complete = false`; `continue_flagged` resumes from the last stable state and marks every increment with a negative
eigenvalue `UNSTABLE`. The nature of the critical point (limit point or bifurcation) is not determined; a limit
point of a load-controlled path produces no stable state beyond it and ends as `NONLINEAR_STEP_TOO_SMALL`.

**How a run ends (`termination`).** `COMPLETE`: the whole requested path was solved. `CRITICAL_POINT`: the path stopped at
the last stable equilibrium before an inertia change; the solve returns `LAB_OK` with a result, but the fields are **not**
the state at the requested load, `complete` is `false`, and no field of the result, the summary or the evidence means
converged, complete or verified (`stable_path` is false, `evidence_verified` is false, the evidence carries
`termination = CRITICAL_POINT`, `path_complete = false` and the warning `CRITICAL_POINT`). Every other ending is an error
with **no result**: `STEP_TOO_SMALL` (`NONLINEAR_STEP_TOO_SMALL`), `MAX_ITERATIONS`, `NO_CONVERGENCE`; the error data names the
`termination`, says `complete = false` and `result = null`. **`STEP_TOO_SMALL` is not an estimate of the capacity**: in load
control a limit point leaves no equilibrium beyond it, so the step is cut until it is below the minimum, but so does any
model whose Newton iteration fails for another reason (tolerance too tight, bad conditioning, a stiff transition). The last
accepted load factor of such a run is not published. A capacity needs a path that can pass the limit point (displacement
control, or arc-length control, see the next section).

An exactly symmetric perfect structure converges, beyond its critical load, to the unstable fundamental branch;
that is now reported (`UNSTABLE`, one negative eigenvalue) instead of passing as a converged path.

## Arc-length path following (Phase 23H)

`structural.nonlinear.control` selects how the path is driven: `0` **path** (the historical load / displacement /
thermal control by `structural.path`; unchanged, bit for bit) or `1` **arc_length**: the load factor `lambda` is an
unknown and the path of equilibria is followed through limit points, snap-back and bifurcations. Scope: nonlinear
**shell** studies with the direct LDLT solver (the inertia classifies the critical points), dead reference loads, no
`structural.path` (use `arc_lambda_target`), no prescribed non-zero displacement; each of these is refused with a clear error
when the settings or the study are applied, and the iterative solver or a direct factor that does not fit the memory budget
refuses the run. Everything else of the element is unchanged (planar rectangular quads, CPU; elastic in Phase 23H, layered J2 since Phase 25A, see [PLASTICITY_SHELL.md](PLASTICITY_SHELL.md)).

**Constraint.** Riks normal plane (pseudo-arclength): the correction of every Newton iteration satisfies a *linear* equation, the
plane through the predicted point normal to the unit tangent of the last converged point, so there is no root selection and no
complex root. Each iteration factors the tangent once and solves two right-hand sides, `K y_R = R` and `K y_F = F_ref`
(`nrhs = 2` of the existing LDLT, with the two refinement steps of the load-controlled driver), then eliminates `d lambda` through the
1 x 1 Schur complement; the bordered residual is checked and refined once when it exceeds 1e-10. There is no line search
(the energy Armijo test of the load-controlled driver has no meaning with `lambda` unknown). Convergence needs the force residual and
the relative correction (displacement and load factor) below `force_tolerance` and `displacement_tolerance`; a residual that grows on two
consecutive iterations ends the attempt (`STAGNATION` when it is within 100 times the tolerance: the tolerance is below the noise floor of the model).

**Scaling.** The arc length is dimensionless and mesh independent: `<a,b>_s = (1/N_nodes) sum w a b` with `w = 1/L^2` on the translations
(`L` is the bounding-box diagonal, the length the existing norms use) and `1` on the rotations, plus `lambda^2 / Lambda^2` for the load, `Lambda = arc_load_scale`
(default `arc_lambda_target`, else 1). `arc_initial`, `arc_minimum` and `arc_maximum` (defaults 0.05, 1e-6, 0.25) are in this norm: in the almost linear regime
0.05 is a load step of 5 % of `Lambda`, in the displacement-dominated regime a change of 5 % of the box diagonal in RMS. The step follows the
Newton count (`arc_iterations`, default 5): `ds *= clamp(sqrt(target / iterations), 1/2, 2)` inside `[arc_minimum, arc_maximum]`.

**Predictor and sign.** Tangent predictor `t = +-(K^-1 F_ref, 1)` normalised in the scaled norm (the factor of the converged state is already needed
for its inertia). The sign comes from **continuity with the previous secant** (`<t, dx_prev> > 0`), never from the sign of the determinant, which also changes at a
bifurcation where the path goes on in the same direction; the first step increases the load factor. At a fold the vector `(K^-1 F_ref, 1)` turns over because the
smallest eigenvalue changes sign and the secant rule turns the tangent with it; at a symmetric bifurcation `F_ref` is orthogonal to the null mode, `K^-1 F_ref` stays
finite and the orientation is kept. A converged step is **rejected** and the step halved from the last accepted state when: the iteration does not converge, the bordered system is
singular, a pivot is quasi-null (the step is shortened by 10 % and counted in `pivot_step_changes`, never silent), the converged point is more than 0.5 ds from the
prediction (a jump to another branch), its secant has a negative product with the previous secant or the tangent, or the tangent turns by more than 60 degrees.
Below `arc_minimum` the run ends with `ARC_STEP_TOO_SMALL` or `ARC_NO_CONVERGENCE` and the **partial path is published** (`complete = false`) with the cause.

**Termination (`termination`, always reported).** `LAMBDA_TARGET` (`arc_lambda_target`; the last state is exactly at the target, found by a Newton at fixed load from the
interpolated state when the segment is monotone in `lambda`, otherwise the overshoot is reported in `target_error`), `MAX_DISPLACEMENT`
(`arc_max_displacement`, m), `MAX_STEPS` (accepted steps of a branch), `MAX_PATH_LENGTH` (`arc_max_path`), `LAMBDA_NONPOSITIVE`
(the load factor returns to zero or below, unless `arc_allow_negative`), `MAX_CRITICAL_POINTS` (`arc_max_critical`) are the requested stops and the run is `complete`.
`ARC_STEP_TOO_SMALL`, `ARC_NO_CONVERGENCE` and `ARC_CAPACITY` (the attempted-increment capacity `increments`) leave a valid partial path with `complete = false`. At least one
criterion is mandatory.

**Critical points.** A change of the number of negative eigenvalues between two consecutive *reliable* converged points (an `UNKNOWN` inertia never triggers or moves anything)
is bracketed by bisection of the arc length from the last reliable point (probes are not path points; each probe is a corrector on the plane normal to the **chord** of the bracket, because close to a singular tangent the tangent of the lower end turns over), down to `arc_localization` (default 1e-5) of the detecting step. A step may cross several critical points: after a crossing is located the search goes on from its upper end until the inertia is that of the new point, and every crossing is recorded. The eigenpairs
of `K phi = mu W phi` (`W` the diagonal of the scaled norm) nearest to zero come from a subspace inverse iteration with three vectors and a 3 x 3 Rayleigh-Ritz on the live factorization.
`lambda_c` is the cubic Hermite value of `lambda(s)` at the root of the interpolated `mu(s)`; for a limit point the stationary value of the same cubic is reported too (their
difference is an error indicator). Three tests, and a disagreement is `INDETERMINATE`, never a forced classification:

| test | definition |
|---|---|
| inertia | `dn` = change of the number of negative eigenvalues across the final bracket |
| geometry | `d lambda / ds` changes sign across the bracket (limit point) or not (bifurcation of the fundamental path) |
| algebra | `rho = abs(phi . F_ref) / (norm_W(phi) norm_{W^-1}(F_ref))`, threshold `1e-4` |

`LIMIT_POINT`: `dn = 1`, the sign flips, `rho > 1e-4`. `SIMPLE_BIFURCATION`: `dn = 1`, no flip, `rho <= 1e-4`, not near-degenerate and the eigenpairs converged. `MULTIPLE_BIFURCATION`: `dn > 1` that persists at the
tolerance width, or the second eigenvalue is predicted to cross within two detecting steps (`mu_2` extrapolated linearly in the arc length over the whole detecting step; a veto for bifurcations, never applied to limit points).
Multiple bifurcations are **only declared**: no branch switching. The mode (unit in the scaled metric, sign fixed by the lowest DOF index among the largest scaled components)
is stored for the first 16 critical points and served by `structural.result.critical_mode`; the second-order coefficient of the branching equation is recorded for simple bifurcations (about 0 for a symmetric pitchfork).

**Branch switching** (`arc_branch_switch`: 1 along `+phi`, 2 along `-phi`, 3 both; first simple bifurcation of the fundamental path only). After the fundamental branch has ended, the converged lower end of the
bracket is re-based (previous state, external force and work) and the corrector starts from `u_c + xi d`, `d = phi - <phi, t> t` normalised, `xi = arc_initial` (then `xi/2`, `xi/4`), with the plane normal to `d` through the predictor: the
modal amplitude is pinned, so Newton cannot fall back on the fundamental path. The branch is checked and reported as `OK`, `SUSPECT` or `FAILED`: the inertia must be one of the two sides of the bracket, the observed number of negative eigenvalues is compared with the
prediction of the stability exchange (`n` of the lower side when the secondary branch lies on the unstable side of the fundamental path, `n` of the upper side otherwise), and the second point must be at least `xi / 4` from the linearised fundamental path. The
published displacement, reaction and stress fields are those of the **last branch followed** (`final_branch`); the curve carries every branch (`branch`, `arc_length`).

**Validation (Phase 23H).** Perfect cantilever strip: a `SIMPLE_BIFURCATION` at +0.0041 % of the linear Pcr on 16, 32 and 64 elements, `rho` about 1e-25, the fundamental path continues with one negative eigenvalue, the secondary branch is `STABLE` and its tip rotation
agrees with the exact elastica to 0.032, 0.008 and 0.002 % at P/Pcr = 1.1, 1.3, 1.6 on the finest mesh (observed order 2.01), the minus branch is the exact mirror image; imperfect strip: no critical point and the same equilibria as load control at 61 identical load factors (1e-13);
halving the maximum arc length changes `lambda_c` by 3e-9. Closed-form systems (von Mises truss, the same truss behind a soft spring with snap-back, a symmetric pitchfork, a double eigenvalue) validate limit points to 4e-11, the snap-back, the secondary branch to 2e-16 and the
declaration of a multiple bifurcation (`tests/test_arc_toy.c`). The literature gate of the snap-through roof (Sze, Liu and Lo 2004) is reported separately in [the Phase 23H report](PHASE23H_ARC_LENGTH_REPORT.md).

**Validation status of the arc-length driver (Phase 23H-close).** Stated here because the three kinds of evidence are different and must not be mixed.

| What | Status | Why |
|---|---|---|
| Algorithm: limit points, snap-back, simple / transcritical / multiple bifurcations, sign of the tangent, localization, branch switching, terminations, fault handling | **Validated** | `tests/test_arc_toy.c` runs the real driver on closed-form systems (von Mises truss, the same truss behind a soft spring, a pitchfork, a transcritical bifurcation, a double eigenvalue, two close modes in one step and in two steps, injected faults): limit loads to 4e-11, branches to 2e-16 of the closed form |
| Shell, bifurcation and post-buckling | **Validated** | the cantilever strip against the exact elastica on 16 / 32 / 64 elements (error 0.002-0.03 % at 64, order 2.01), the imperfect strip against load control at 61 identical load factors (1e-13), step sensitivity |
| Shell, local plate buckling of a thin-walled box | **Exercised, not benchmarked** | the axial control case of the Box 139.104 g reproduces the linear factor to 0.95 % and 0.81 % with the first two critical points; there is no published nonlinear reference for it |
| **Snap-through and snap-back of CURVED shells** | **NOT validated against any published benchmark** | gate C3 (hinged cylindrical roof, Sze, Liu and Lo 2004) is **deferred** to the phase that introduces general quadrilaterals and imperfections: the project model cannot represent a curved panel today (the section families are rectangle, box, I and channel) and the published reference could not be checked at its source; the closed-form tests exercise the same driver logic, but the shell element at a fold (large rotations, the inertia of a thin shell near a limit point, the element growth of the unpivoted LDLT there) has not been seen |

The candidate reference data for that gate are kept in `tests/fixtures/candidates/` with their provenance; **no test uses them** and they are not verified against the paper (the two transcriptions disagree on one of eight comparable rows).
For the phase that picks this up: (a) read from the paper whether the reference is a quarter model with symmetry conditions or the whole panel (on the whole thin panel an asymmetric bifurcation can appear before the first limit point); (b) compare sampled reference curves by
the distance between the computed curve and the reference points in the load-displacement plane, normalised by the ranges of the reference, together with the displacement at the sampled loads on the same branch, not by the maximum of the samples (a sampled maximum is a lower bound of the maximum of the curve).

**Observed limits of the eigenpair estimate on shells.** The eigenproblem is `K phi = mu W phi` with the scaled metric; the drilling rotations of the shell have an artificial stiffness far below any buckling stiffness, so the lowest eigenvalues of a shell model are a cluster of drilling modes (mu about 0.079 on the Box 139.104 g, constant along the path) and the 3-vector Ritz block cannot see a buckling mode that is not yet near zero. The eigenpairs that classify a critical point are
taken at the final ends of the bracket, where the critical mode is by construction the nearest to zero, so the classification is not affected; the estimate of the second eigenvalue is, and a close neighbour that is not in the same step is therefore recognised by the rule on consecutive critical points instead: two bifurcation-type points of the fundamental path within 5 % of the load factor are a cluster (`MULTIPLE_BIFURCATION`, `near_degenerate`) whatever their individual tests said, and a branch switch at one of them is withdrawn.

**Not covered.** Geometric imperfections (the element still requires a rectangular planar reference), offsets, applied couples, follower pressure, branch switching with a plastic material (plastic arc-length runs are supported since Phase 25A), CUDA, branch switching at a multiple bifurcation, a second switch on a secondary branch, prescribed displacements, solids.
