# Structural modal analysis

Phase 11 retains T4 lumped mass and adds T10 consistent mass, two-pass mass orthogonalization and explicit eigenpair residual/orthogonality acceptance. See [T10_FEM.md](T10_FEM.md) for measured before/after errors. The original mode-shape amplitude convention remains arbitrary.

A MODAL study solves `K phi = lambda M phi`, reporting `sqrt(lambda)/(2*pi)` Hz.
K is the same constrained elastic stiffness used by static studies. T4 keeps
**lumped** mass: each tetra contributes density*volume/4 to each of its four
nodes, independently on X/Y/Z translational DOFs. T10 uses consistent mass.
Neither is rigid-body inertia.

The current project-owned eigensolver is block inverse subspace iteration with
Rayleigh–Ritz extraction; since Phase 25B its inner solves may use the direct
Cholesky factor. See [MODAL_SOLVER.md](MODAL_SOLVER.md). History: version 1 used
deflated inverse iteration with two passes of M-orthogonalization against previously
converged modes, sparse Jacobi-PCG for each inverse operation, deterministic
sinusoidal starting vectors, a 240-iteration outer cap and normalized eigen residual
below 1e-6. One to twelve lowest modes are supported. Failure of an inner solve or outer
residual test returns `FEM_NONCONVERGENCE`; no partial successful mode set is
published. Modes are M-normalized. UI amplitude is arbitrary (20 mm component
peak) and explicitly labeled; animation is presentation time, not dynamics.

Supports must be homogeneous. Free-free modes, prestress/geometric stiffness,
damping, forced response, modal superposition dynamics and rotor gyroscopic
terms are not included in a modal study. Damped transient response is a separate
study type ([STRUCTURAL_DYNAMICS.md](STRUCTURAL_DYNAMICS.md)). Static loads and thermal eigenstrain do not enter this
unprestressed eigenproblem (warning bit 64); static displacement/stress/reaction
outputs for a modal result remain zero rather than pretending to be physical
modal amplitudes.

Validation history (T4, version 1): the beam is 150 × 10 × 15 mm, E=200 GPa, nu=0.3,
rho=7800 kg/m³. Euler–Bernoulli first frequency uses
`1.8751040687²/(2*pi*L²) * sqrt(E I/(rho A))` = 363.551080 Hz.
At 1,350 and 8,505 DOFs the first frequencies are 531.470516 and 416.870296 Hz
(errors 46.19% and 14.67%). This demonstrates the expected direction of T4
refinement, **not** mesh-independent engineering accuracy. Second computed modes
are 741.309364 and 600.853335 Hz. Bending/locking and lumped mass errors matter.

Reference equation: [TU Graz cantilever derivation](https://lampz.tugraz.at/~hadley/memm/mechanics/cbeam.php).
The implementation is project-owned; no external eigensolver is linked.

Modal diagnostics report the maximum accepted relative eigen residual across
requested modes and the sum of inner-solve iterations. Static diagnostics instead
report the true linear-system relative residual and its PCG iteration count.
