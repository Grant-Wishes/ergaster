# Phase 11 solver additions

## General electrical linear algebra

MNA now assembles directly into sorted CSR for systems with at least 512 unknowns.
Smaller systems retain pivoted dense LU. `lab_circuit_create_backend` permits
explicit dense/iterative comparison. The iterative backend is restarted right-
preconditioned GMRES with two-pass modified Gram-Schmidt, Givens rotations and
ILU(0). Structural row matching supplies a usable diagonal for MNA voltage-source
rows. Row-max followed by column-max scaling equilibrates equations/variables.
The true **scaled** residual must pass the requested tolerance; Newton still
checks its physical device residual. Pivot breakdown and exhausted iterations
fail explicitly; no hidden stabilizing conductance or dense fallback is added.

The general sparse routine caps dimension at 16384 and nonzeros at 24 million;
the circuit frontend caps unknowns at 8192. Devices retain their independent
stamping API. Reference: [Netlib Templates](https://www.netlib.org/templates/templates.html).
Dense LU remains the small-system reference. Local ngspice 42 is validation only.

## Rigid-body integration

Simulation definitions add `integration`, `substeps`, and `maximum_rotation`.
Zero values preserve the existing semi-implicit path. Integration 1 selects exact
held-force translational integration (including linear damping) and an explicit
midpoint angular update using exponential quaternion rotation **only when the
whole simulation has no colliders or joints**. This is a smooth-force mode, not
a higher-order impact method. Applied forces are held over each macro interval.

Constrained/contact configurations continue sequential impulses at the configured
substeps. Electrical/controller/thermal clocks still advance once per mechanical
macro step; these are mechanics-only substeps. An optional maximum estimated
angular increment raises the deterministic count (cap 128; excess fails). Actual
substeps and selected smooth mode are recorded. Contact warm-start impulses scale
with changed step duration. Diagnostics add a post-solve normal complementarity
velocity residual and the final friction impulse increment, avoiding conflation
of their units with the older mixed row statistic.

Free fall at macro dt .02 s, for one second, has semi-implicit position errors
0.0980665, 0.04903325, 0.024516625 m at 1/2/4 substeps. Smooth mode gives errors
below 4e-15 m for this constant-force case. That exact case alone does not imply
similar accuracy for nonlinear rotation or contact; refinement remains necessary.

Potential-reference connectivity is checked for each analysis (DC capacitors and
ideal-open switches do not anchor potential). General structural matching is
iterative, avoiding recursion depth on large circuits. GMRES failures preserve
output buffers. ILU(0) does not constitute a proof of arbitrary matrix rank.

Newton retains damped Armijo search. Very small reactive timesteps can make the
requested absolute KCL precision smaller than binary64 assembly resolution.
The residual check then uses a documented componentwise floor of
`64*epsilon*sum_j |Jij*xj|`; electrical warning bit 8 exposes that precision limit.
Nonfinite scaling fails. This is a backward-error floor, not added GMIN or acceptance
of an arbitrary non-converged residual. `e.configure` optionally accepts explicit
voltage/current absolute tolerances after relative tolerance.

The expanded ngspice 42 oracle covers 85 circuits/time samples. Methods and absolute
tolerances are recorded in generated scripts. BE's dissipative error in oscillatory
RLC requires tighter settings than trapezoidal; stiff RC, RLC and pulse sampled
errors and RMS summaries are recorded in the Phase 11 report. A timestep floor or
execution budget failure remains an error, never a silently accepted result.

`sim.preset fidelity` adds four mechanical substeps, smooth-mode eligibility and
maximum angular increment .1 rad. Existing presets retain their semantics. A
small-angle pendulum period error decreases 4.66e-5 → 1.15e-5 → 2.82e-6 s over
1/2/4 substeps. A falling four-body stack with 10:1 mass ratio gives maximum
penetration .01546 → .00598 → .00139 m; impact contact residuals remain appreciable
and are reported rather than labeled converged. Persistent contacts retain scaled
warm starts; no claim of exact conservation is made for dissipative contact.

Seven-run median star-divider DC timings put the measured dense/sparse crossover
between 32 and 64 nodes (32: 8.02/9.50 μs; 64: 30.14/17.57 μs). This favorable
ILU-exact topology does not justify a universal cutoff; automatic 512-unknown
selection remains conservative and explicit backend selection is available.
