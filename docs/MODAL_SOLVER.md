# Lowest structural modes

The current generalized symmetric eigensolver uses block inverse subspace iteration with Rayleigh–Ritz extraction. It carries the requested modes plus up to three extra vectors (maximum subspace 15), uses two-pass M-orthogonalization and a small project-owned symmetric Jacobi eigensolve. T10 retains consistent mass; T4 retains its reference lumped mass.

K, constraints, scaling/factorization, CUDA CSR and work buffers are retained across inner solves. Early inner systems use tolerance `max(study_tolerance, min(1e-3, 0.05 × Ritz_residual))`. This avoids fully converging inaccurate early eigenvectors. Each final eigenpair independently must satisfy `||Kφ − λMφ||₂ / ||Kφ||₂ < 1e-6`; M-orthogonality must be below 1e-8. No unconverged frequency is published. Static loads remain ignored; these are unprestressed linear modes.

Results expose per-mode residuals, outer iterations and accumulated inner iterations, plus total inner solves/iterations including the extra subspace vectors. The solver evidence's final linear residual belongs to the last **inner solve**; eigen residuals govern modal acceptance.

Phase 17 solid B workload (then named F2; current AutoDesign F2 means shell), repeated median: 112.48 s / 869,871 inner iterations before; 3.463 s / 7,476 after (3.707 s including first-use CUDA discovery). Three frequencies differ by less than 4e-11 relative. With only the stronger preconditioner and the old scalar modal algorithm, B took 8.06 s / 18,639 iterations. Thus both changes contribute. Repeat ranges and canonical validation appear in the Phase 17 report.

## Beam/shell and initial-stress eigenproblems

Beam and shell supply consistent mass to the same engine. Beam mass uses linear
translation interpolation plus section rotary inertia; shell mass uses bilinear
translations and bending rotary inertia, with explicitly documented drilling stabilization.
Buckling uses K-normalization, G=-KG and positive Ritz values of K^-1 G. Its subspace is
up to 15 vectors. Near-null geometric directions are deflated; an adaptive shift of the
iteration operator, based on the most negative current Ritz value, keeps negative-load
modes from dominating positive-factor extraction. Physical K, KG and reported factors
are never shifted. Acceptance uses `||G phi-mu K phi||/||G phi|| < 1e-6`, K-orthogonality
below 1e-8, and lambda=1/mu. Nonconvergence returns no valid factor. Mesh refinement is
still mandatory for buckling certification. This bounded iteration is not a complete
sparse spectral decomposition.

## Solid modal timeout diagnosis (Phase 19)

The Phase 18 timeout was candidate C (25 × 51.4 mm, 1.4 mm walls) as a 15 mm T10 modal solve. Measurements: the static
solve of the same mesh is cheap (843 iterations, 7.7 s), but the modal solve needs more than 60 inner solves of
130–740 iterations at about 8.8 ms (30,240 DOFs, elements 10.7 wall thicknesses wide); it had not converged after 10
minutes on the CPU and a 15 minute run ended in `STAGNATED`. It is **not** the preconditioner choice (AUTO selected the robust
factor), the AUTO threshold, repeated setup (the factor is reused for all solves) or the convergence target
(unchanged physical 1e-6 residual): a 100× smaller drop tolerance changed the 20 mm case from 10:57 to 8:56 minutes, and a
smooth deterministic start changed inner iterations by −5 % to +38 %, so neither was adopted. The cause is the model:
a solid with elements much larger than its walls is an unresolved, ill-conditioned thin-wall model. Ergaster now says so
(`SOLID_THIN_WALL_UNRESOLVED`, edge > 2.5 × 2V/S), and AutoDesign does not depend on T10 modal for thin walls: the tracked
shell/beam modes govern the frequency gate. The cooperative `timeout_s` (clean `CANCELLED`) and the `MODAL_TIMEOUT`,
`MODAL_SOLVER_FAILED`, `MODAL_UNVERIFIED` classes keep such a failure from being read as infeasibility.

Phase 25B: with the direct Cholesky (AUTO, `selected` 5) every inner solve is a factor application refined against the physical true residual. On an ill-conditioned shell the last inner solves, which ask for the study tolerance, can stop at the attainable double-precision residual just above it (Box F2, 166,464 DOFs: 1.42e-8 for a tolerance of 1e-8). The modal driver then accepts that inner solve when its residual is below 1e-6 and sets warning bit 16384 `INNER_SOLVE_PRECISION_FLOOR`. The eigenpairs are still accepted only by their own physical 1e-6 residual and the 1e-8 orthogonality check. Static solves keep the study tolerance as a hard requirement. The Box F2 modal study runs in 30 s; on the iterative path it was cancelled at the 1800 s limit.

Phase 20: a **buckling** solve whose iteration budget (160 outer iterations of the 15-vector block) is spent returns the leading eigenpairs that did reach the physical residual 1e-6 (warning bit 8192 `PARTIAL_SPECTRUM`, `mode_count` below the request) instead of failing; a modal (frequency) solve is unchanged and still fails if any requested mode does not converge. A returned mode is always converged, and tracking treats a partial spectrum whose modes all lie inside the cluster window as incomplete (`CLUSTER_TRUNCATED`).
