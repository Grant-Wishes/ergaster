# Linear eigenvalue buckling

A beam/shell study with `type=3` solves its reference static load, assembles initial-stress geometric stiffness KG, then solves `(K + lambda KG) phi = 0`. Positive lambda multiplies the **complete reference load pattern**. It is not an ultimate-strength safety factor. Homogeneous supports are required; displacement-controlled preload is not currently supported by this eigenproblem.

Beam KG uses the axial force recovered from the preload and the conventional cubic transverse-slope geometric matrix in each bending plane. Tension contributes positive KG and compression negative KG. This is a slender-column initial-stress approximation used with the Timoshenko elastic stiffness; it is not arbitrary warping or lateral-torsional buckling theory.

Shell KG integrates the membrane preload stress against displacement gradients, with a rotary-inertia-like t²/12 factor for the two physical bending rotations. The supported foundation is membrane-stress-dominated plate/wall instability with small prebuckling deformation. Initial bending-moment coupling, nonlinear shell geometry, imperfections, and postbuckling are not modeled.

The Phase 17 block inverse-subspace engine is reused. Buckling uses `G=-KG`, a K-inner product, and the projected G operator. It solves for positive eigenvalues mu of `K^-1 G`, then lambda=1/mu. K remains the fixed SPD solve operator; no PCG is applied to indefinite KG. Positive Ritz values are ordered largest first. Requested modes must satisfy the physical residual `||G phi-mu K phi||/||G phi|| < 1e-6` and K-orthogonality <1e-8. Indefinite initial stress can make extraction harder; nonconverged modes are not published as valid factors.

Mode amplitude is arbitrary and K-normalized. A result remains unverified until mesh evidence is evaluated. Numerical verification structural metric 6 is the lowest buckling factor; metric 2 remains modal frequency. Refinement uses the existing VerificationStudy framework.

Validation includes pinned-pinned and fixed-free Euler columns (`Pcr=pi²EI/(K L)²`) and a simply supported square plate in uniaxial compression (`Ncr=4pi²D/b²`). At a 16x16 plate mesh the current factor error is about 0.47%; the 4x4 and 8x8 errors are about 9.2% and 2.1%. This quantitative trend is why a coarse factor alone cannot certify a candidate.

Classical plate benchmark: [simply supported plate buckling reference](https://abaqus.uclouvain.be/English/SIMACAEBMKRefMap/simabmk-c-buckleplate.htm). Imperfection sensitivity, material nonlinearity, local connections and nonlinear collapse require separate engineering assessment.

The iteration-only adaptive shift and null-direction deflation are described in [Modal solver](MODAL_SOLVER.md). They do not change physical stiffness or acceptance tolerances.

Phase 19 replaces "factor of eigenmode #1" by the factor of the **tracked physical mode**: modes of successive
meshes are sampled on a canonical physical grid and paired by the Modal Assurance Criterion, backwards from
the lowest mode of the finest level. See [Buckling and modal verification](BUCKLING_VERIFICATION.md). Verified
evidence needs an identified critical mode or cluster of nearly degenerate modes (`TRACKED`, `MODE_ORDER_CHANGED`, `TRACKED_CLUSTER`, `CLUSTER_SPLIT`, `CLUSTER_MERGED`); weak correlation is
`MODE_CORRELATION_UNCERTAIN` / `CLUSTER_CORRELATION_UNCERTAIN`, an incomplete cluster `CLUSTER_TRUNCATED`, never a certified factor.
The block eigensolver returns the leading eigenpairs that reached the physical residual 1e-6 when trailing modes of a dense cluster do not converge within its 160 outer iterations (warning `PARTIAL_SPECTRUM`, `mode_count` below the request); no unconverged mode is ever returned.
