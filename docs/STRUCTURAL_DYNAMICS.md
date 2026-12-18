# Transient structural dynamics

Phase 25B adds linear transient dynamics to the structural studies (`src/structural/dynamics.c`). A study of type 4 is solved
in time on the model of a static study: the same mesh, materials, supports and loads, for solids (T4 with lumped mass, T10 with
consistent mass), beams and shells (consistent mass).

## Model

- **Method:** Newmark average acceleration (gamma 1/2, beta 1/4). It is unconditionally stable and has no numerical damping,
  with second-order accuracy. The effective stiffness K_eff = (1 + a1 beta) K + (a0 + a1 alpha) M is SPD for every dt > 0 and is
  factored once (AUTO: the direct Cholesky when it fits); each step is one solve.
- **Damping:** Rayleigh, C = alpha M + beta K (`mass_damping`, `stiffness_damping`). For a damping ratio zeta at the circular
  frequencies w1 and w2: alpha = 2 zeta w1 w2 / (w1 + w2), beta = 2 zeta / (w1 + w2).
- **Load:** the static loads of the study scaled by a time function f(t):
  - 0: a step, constant from t = 0;
  - 1: a ramp to 1 at `duration`, then constant;
  - 2: a half-sine pulse sin(pi t / duration) for t < `duration`, then 0;
  - 3: a rectangular pulse of length `duration`;
  - 4: a harmonic sin(2 pi t / `period`).
- **Initial state:** at rest. The initial acceleration solves M a(0) = f(0) F. Supports must be homogeneous, as for modal analysis.

The settings are a `structural.dynamic` record (one per study): `steps` (1-100000), `dt`, `function`, `duration`, `period` and
the two damping coefficients. A type-4 study without one runs 1000 steps of 1e-4 s of a step load, undamped.

## Result

- **Fields:** the displacement, reactions and stresses of the result are those of the **peak step**, the step of the largest
  nodal displacement. The reported load is the load of that instant, so the equilibrium residual of a dynamic result measures the
  inertia and damping forces.
- **History:** one entry per step from t = 0, in `LabDynamicResult` and in the result directory as `dynamic.bin` (checksummed). It
  holds the time, the load factor, the largest nodal displacement, the kinetic and strain energy, the external work and the damping
  dissipation.
- **Energy check:** work and dissipation accumulate with the midpoint rule. For Newmark average acceleration that makes the balance
  work = kinetic + strain + dissipated an identity of the scheme, so `energy_residual` (the largest gap over the steps, relative to the
  largest energy) measures the linear solves: about 1e-10 with the direct factor, up to the solve tolerance with an iterative one.
- **API:** `structural.result.summary` gains a `dynamic` block (steps, dt, function, damping, peak step, time and displacement,
  energy residual, final work and dissipation, solver iterations, times). `structural.result.dynamic {id, offset, limit}` pages
  the history.

## Project format

A project with `structural.dynamic` records is written as **LAB 21**: LAB 20 plus `STRUCTURAL_DYNAMIC` lines. Every other project
stays LAB 20, with unchanged files and hashes. Both formats are read.

## Validation

`tests/test_structural_dynamics.c` (`make test-structural-dynamics`) uses closed-form behaviour of a linear system:

| case | expected | measured |
|---|---|---|
| step load on a clamped beam (1 m, 20 x 40 mm, along the first mode), undamped | first peak 2 x static at T/2 | 1.964 x static at 0.52 T; largest 1.995 x |
| the same with Rayleigh mass damping, zeta 0.2 at the first mode | settles on the static deflection; overshoot of a 1-DOF system 1.53; dissipation half the work | 1.00001 x static; peak 1.513 x; 0.3126 J of 0.6252 J |
| half-sine pulse of T/20, undamped | constant energy after the pulse | 0.0239458 J after the pulse and at the end |
| solid T10 cantilever (9963 DOFs, consistent mass, direct factor) | peak about 2 x static | 1.961 x; energy residual 3e-11 |

It also checks the record validation (type-4 study, dt, pulse duration, one record per study), the LAB 21 and LAB 20
project roundtrip, and the `dynamic.bin` result roundtrip. `tests/test_structural_dynamics_agent.py`, a `validate.py`
workflow, drives a transient study of the bracket example through API v2 and checks the energy balance at every step.

## Limits

Linear only: no plasticity, contact or geometric nonlinearity in time, and no prescribed motions or initial conditions other
than rest. Harmonic steady state is not a separate study: a long harmonic transient with damping reaches it.
