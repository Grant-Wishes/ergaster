# Phase 14 — Advanced structural and material physics

Status: COMPLETE for the documented regimes below. CPU release/debug, optional
CUDA, CUDA-free, full current regression, ASan/UBSan and CUDA device validation
pass. No advanced-fluid work was started.

## Nonlinear architecture

Development began on main at accepted Phase 13 commit
`896788c4b7b127e232c6a8781cf4d5ca9a68b273`. The Phase 13 architecture/debt and
scientific documents were reviewed first. No general cleanup or new physics domain
was undertaken. Persistent study type 2 is NONLINEAR_STATIC. Model, constitutive
trial, element, nonlinear runtime and result storage are separate modules in the
existing product. Stable records and edits use Command Core/API v2. Reference CAD,
render/collision/FEM representations and accepted linear solvers remain distinct.

## Load stepping and rollback

Independent path factors scale dead external forces, prescribed displacements and
local temperature rise. Up to 64 ordered target segments support loading/unloading.
Adaptive increments grow after easy solves and halve on rejection. Accepted
secant displacement predicts the next step; predictions reset at segment changes.
Committed integration-point history is never mutated by Newton or rejected trials.
Cancellation/allocation failure publishes no completed result and leaves project
and earlier immutable results intact. Rejection/attempt counters remain in evidence.

## Newton solver

Residual is external minus internal force; required criteria are normalized force
and displacement correction. Residual backtracking halves a correction at most 16
times. The tangent includes material and geometric terms where appropriate.
Symmetric-indefinite MINRES uses positive IC(0), with bounded preconditioner-only
diagonal shifts if factorization breaks down, or absolute-diagonal scaling.
The actual tangent and residual are never stabilized by artificial springs.
True unscaled residual accepts the linear solve; preconditioned Lanczos stopping
estimates use their own consistent scale. True-residual restart and cancellation
are supported. The force scale includes actual table-driven local thermal strain;
a pure thermal load does not inherit a zero scale from scalar alpha=0. GMRES remains available for general nonsymmetric MNA; CG is not
silently used for a possibly indefinite nonlinear tangent.

## Geometric nonlinearity

Total Lagrangian St Venant–Kirchhoff elasticity: F=I+Grad(u), Green strain
E=(FᵀF−I)/2, S=D:(E−Ethermal), spatial stress sigma=FSFᵀ/J. T4 and affine T10
are supported; T10 uses positive degree-four 14-point Keast quadrature.
This is finite rotation with small/moderate elastic strain, not general
finite-strain plasticity or a rubber model. Positive deformed Jacobian is checked
at integration points and reference vertices; severe distortion/strain warns, inversion fails.

## Plasticity

Small-strain associative isotropic J2 uses elastic prediction, radial return,
kappa increment (q−Y0−H kappa)/(3G+H), and a consistent algorithmic tangent.
H=0 is perfect plasticity; H is the hardening modulus, not uniaxial tangent.
Each integration point owns six engineering plastic-strain components, equivalent
plastic strain, plastic work and dissipation. Current yield stress and raw
stress/strain are stored separately from the weighted element summary.
Unloading is elastic and leaves permanent strain. Isotropic hardening does not
represent Bauschinger behavior or calibrated cyclic fatigue.

## Temperature-dependent materials

Bounded tables support E(T), yield(T), alpha(T), and nu(T). Records sort by kelvin,
reject duplicate temperatures/nonfinite/invalid properties, and interpolate
piecewise linearly. Default range behavior rejects; explicit clamp warns.
Thermal strain integrates alpha between stress-free reference and local T.
Compatible thermal FEM fields interpolate at structural integration points;
otherwise explicit region/lumped temperature applies. Synthetic test values are
not certified engineering material data.

## Thermal radiation

Lumped boundary type 3 implements epsilon sigma A(T⁴−Tambient⁴), with absolute
kelvin and emissivity in [0,1]. Backward Euler uses Newton and the current
4 epsilon sigma A T³ tangent, positive-temperature backtracking and existing PCG.
Sign-correct environmental heat enters the existing energy bookkeeping.
The equation assembly-roundoff bound is reported separately from residual,
Newton count and line-search count, including experiment channels.
Thermal FEM radiation boundaries are NOT IMPLEMENTED. General view factors,
spectral radiation and participating media are outside scope.

## Thermo-mechanical coupling

Spatial/region temperature affects elastic modulus, yield and integrated thermal
strain. Explicit beta (default zero) maps committed plastic dissipation to a
one-way thermal-FEM pulse on the identical reference mesh. The caller supplies a
physical duration matching the thermal transient; static load factor is not time.
Consistent shape/quadrature projection conserves total heat. Hardening storage is
excluded from dissipative heat. Source study/revision/heat/duration are result
provenance. Strong spatial thermo-plastic iteration is NOT IMPLEMENTED; existing
strong electrical/fluid/lumped-thermal coupling is retained and regression tested.

## Contact

Frictionless deformable source nodes against a fixed construction plane use
p=k max(0,−gap), positive boundary-area lumping and a consistent normal tangent.
Default k=10E/minimum_edge; explicit override has units Pa/m. Contact contributes
penalty energy, gap, pressure and accepted-step resultant force. Open nodes exert
no tensile force. Semantic source selection is persistent; mesh indices are not.
Overlapping source selections are rejected. This bounded formulation requires
supports to remove rigid modes, small/moderate sliding and a fixed planar target.
No arbitrary body-to-body, frictional, self-contact or plastic-contact claim.

## Supported combinations and limits

| Geometry | Material | Contact | Evidence |
|---|---|---|---|
| Small strain | Elastic | None / fixed frictionless plane | Axial, closure, compression, opening |
| Small strain | J2 perfect / isotropic hardening | None | Uniaxial, multiaxial, bracket, unloading |
| Total Lagrangian | Elastic | None | Objectivity, axial stretch, elastica |
| Small strain | Temperature-dependent elastic/J2 | None | Cold/hot capacity and thermal mapping |

Geometric J2 and plastic contact are explicitly rejected. Geometric elastic contact is also explicitly rejected pending combined-regime validation.
Peak plastic strain/contact stress remain mesh-sensitive; displacement convergence
alone does not establish their convergence. No arc-length or unstable post-buckling
path tracking, finite plasticity, fracture, damage or advanced fluids was added.

## Numerical evidence

Immutable results include attempted/accepted/rejected increments, load factors,
Newton/backtracking/linear iterations, force/correction/linear residuals, work,
plastic dissipation, minimum J and contact fields. Existing VerificationStudy now
supports load-step refinement (kind 4), mesh refinement and nonlinear tolerance
refinement. Metrics include displacement, plastic strain, reaction and plastic work.
No independent nonlinear verification framework or universal accuracy percentage.
External work is trapezoidal along accepted paths. Thermal mechanical work is not
fully closed; an energy discrepancy is reported rather than hidden.

## UI and visualization

Existing SIMULATE Inspector adds nonlinear, J2, property, path and contact records.
ANALYZE retains Phase 7 typography/themes/icons and adds plastic strain, yielded
history, plastic work, contact gap/pressure maps with units. Raw quadrature data
remain separate from visualization summaries. Accepted-path plots select reaction
vs displacement, plastic strain/iterations/work vs load, and contact force vs
displacement. Newton evidence is visible after solve; native acceptance exercises
the controls and map selections. No broad UI redesign.

## Engineering API and Agent

API v2 persistent records use Command Core; nonlinear inspection, paged curves,
contact inspection and raw quadrature probes are available. Bounded candidate
workflow edits bracket thickness, inspects convergence/plastic thresholds, runs
load-step verification, compares immutable results, evaluates hot property tables,
unloads, and discards the draft. Separate bounded sessions also run plastic-zone
mesh and nonlinear-tolerance refinement without raising the existing session budget.
Peak plastic strain .000122826/.000140554/.000146477 does not meet the configured
mesh criterion; confidence remains FAIR. The displacement tolerance study passes.
Provisional candidates are discarded rather than promoted to GOOD. A converged solve is necessary but not physical
certification. Thermal FEM accepts explicit plastic-result/duration heat transfer.

## Validation measurements

| Check | Measured result |
|---|---|
| Uniaxial elastic/yield/hardening/unload | normalized errors about 1.2e−15 |
| Perfect / H=3 GPa permanent material strain | 0.00875 / 0.00862068966 |
| Multiaxial return consistency / yield | 3.97e−16 |
| J2 tangent finite difference / E | 6.35e−11 |
| T4/T10 rigid rotation strain | 5.55e−17 / 2.22e−16 |
| Geometric tangent finite difference / E | order 1e−10 |
| Integrated J2 bar permanent displacement | below 6e−18 m |
| Integrated T10 perfect-plastic displacement control | 25,000 N; reaction relative error 4.0e−15 |
| E(T) loaded displacement ratio | 1.99999999999 vs expected 2 |
| Integrated alpha(T) + E(T), thermal + axial load | nodal displacement error 8.67e−19 m |
| Pure table-driven thermal expansion, scalar alpha=0 | displacement error 6.51e−19 m; residual 4.50e−15 |
| Geometric axial analytic stretch | 1.08803391; displacement error below 2e−18 m |
| Small-load nonlinear/linear displacement difference | 7.505e−7 relative |
| Refined nonlinear arm | 0.0410427848 m vs elastica 0.0414311623 m; 0.9374% |
| Same arm linear Euler–Bernoulli reference | 0.045 m |
| Arm increment 0.1 → 0.05 | relative final tip change 2.22e−16 |
| Prescribed contact pressure | 2e9 Pa; three increment levels agree below 1e−9 relative |
| Contact free-DOF equilibrium | order 1e−12 normalized |
| Global contact/support/applied force balance | −3.64e−12 N |
| Contact closure then unloading/separation | zero final contact pressure and force |
| Radiation steady / mixed steady | 1.15e−8 K / 7.96e−13 K |
| Radiation transient dt .2/.1/.05 s | .292997/.146618/.073339 K vs refined RK4 |
| Spatial thermal field → J2 | cold kappa .0025; hot .00358173084 vs analytic .00358173077 |
| Plastic heat pulse T4/T10 | 2.25 J; temperature error below 6e−8 K; balance below 3e−12 J |
| Existing finest linear T10 cantilever | 0.113336413% error, unchanged |
| Existing refined modal | 0.183275275% error, unchanged |

The elastica reference is independent shooting/RK4 for theta''=−lambda cos(theta),
clamped angle and free-tip curvature, with lambda=0.9. Three-dimensional clamp and
shear effects differ from inextensible beam theory. Canonical test assertions and
model cards record the reference equations and tolerances. Compact values and
valid regimes are archived in `tests/fixtures/numerics/phase14-reference.json`.

## Performance and GPU decision

Release FP64, structured T10 J2 axial path; six accepted increments/no rejections.
Each row is one measured end-to-end solve, not a speedup statistic:

| DOF | Elements | Assembly s | Tangent solves s | Total s | Estimated numerical memory |
|---:|---:|---:|---:|---:|---:|
| 16,335 | 3,072 | 2.165 | 7.257 | 9.482 | 41.9 MB |
| 22,869 | 4,608 | 3.236 | 10.996 | 14.323 | 61.1 MB |
| 114,075 | 24,576 | 17.264 | 233.795 | 251.560 | 317.8 MB |
| 190,125 | 43,008 | 30.468 | 406.129 | 437.507 | 546.1 MB |

Largest process high-water resident memory (`time -v`) was 516,388 KiB
(about 504 MiB). Combined quadrature/constitutive/element-tangent evaluation cost
was 24.989 s in that case; the material-only microbenchmark below isolates return
mapping. The bounded closure case spent 37.9 microseconds updating contact over
the solve, within 67.1 ms total assembly. Memory
estimates cover numerical arrays, not every allocator/UI/frozen-project overhead.
Material radial return: 1,000,000 updates in .1414 s (~141 ns/update), no inner-loop
allocation. Element constitutive/quadrature/tangent work is separately timed.
These are bounded axial cases, not claims for arbitrary nonlinear geometry.
CPU MINRES dominates large cases. Existing CUDA CG requires SPD; it was not
misapplied to nonlinear tangents. Nonlinear CPU retained by design; no nonlinear
GPU speedup claimed. NVIDIA GB10 / driver 580.178.04 detected; optional linear
CUDA FP64 paths retained.

## Persistence and current format

Project format 10 only; API v2 only. No v9 migration or legacy chain. Current
fixtures updated directly. FEM result 3 / LABFEM03 carries a required LABNL001
payload for nonlinear studies. Thermal LABHTF02 adds plastic pulse provenance.
Explicit portable encoding, dimensions/finite values/checksum validation; no raw
struct dumps, no Newton scratch in project manifests. Incompatible caches rebuild.

## Failure testing

A constructed T10 corner fold that leaves the interior quadrature admissible is
rejected by the extra vertex check. Sampling is not a global positivity proof for
every point of an arbitrarily distorted quadratic cell.

Allocation injection covers 127 nonlinear setup/assembly/history and reader
allocation sites, with 128 deterministic binary mutations;
cancellation and rejected-step tests preserve accepted material/project state and
completed experiments. Binary mutations reject corrupt plastic histories. Property
and material tests reject duplicate/invalid tables, NaN/Inf, invalid yield/hardening,
unsupported combinations and inverted elements. Current-format round-trip and
obsolete-version rejection remain required. No suppressions added.

## Regression and sanitizers

The optional local ngspice 42 development oracle passed 85 circuit/time-sample
comparisons; maximum recorded voltage discrepancy was 0.000277960104 V within
unchanged case-specific tolerances. No production oracle dependency.

CPU release and debug C suites, Python workflows and native acceptance pass.
CPU-only build with nvcc unavailable passes. The full combined ASan/UBSan C
matrix passed in 3861.8 s; all 11 sanitized Python workflows and eight native
acceptance scenarios also passed. No new sanitizer suppressions were added.
The final nonlinear/material/failure rerun after the thermal-scale fix also passes.
The fine 3D heated channel reproduced 6.11e−9 K outlet error, zero mass imbalance
and 1.60e−14 J energy discrepancy under sanitizers.
The final native CUDA matrix passed all 25 checks (774 s), including equivalence,
debug build, Agent/native UI, and compute-sanitizer
memcheck/racecheck/initcheck/synccheck. Final contact-warning display changes also
passed native structural acceptance on CPU debug and CPU/CUDA release Dark/Light.
CUDA device checks are separate from CPU ASan/UBSan.

| Validation gate | Status |
|---|---|
| CPU release: 58 C executables, 11 Python workflows, 16 native scenarios | PASS |
| CPU debug: 58 C executables, 11 Python workflows, 8 native scenarios | PASS |
| CPU ASan + UBSan: 58 C executables | PASS |
| CPU ASan + UBSan: 11 Python workflows and 8 native scenarios | PASS |
| Final nonlinear ASan + UBSan rerun, including pure alpha(T) loading | PASS |
| CUDA: 25 canonical/build/API/native/device-checker gates | PASS |
| CPU-only build with unavailable nvcc | PASS |
| ngspice development oracle: 85 comparisons | PASS |

Final changes were checked with focused release/debug/native runs and a full
nonlinear sanitizer rerun; unrelated long-running reference suites continued
unchanged. Logs are retained in ignored `build/current-final-*.log`,
`build/current-cuda-*.log` and `tmp/phase14-*.log`.

## Dependencies and Git

No new production dependency. C17 core and macOS source boundaries retained;
CUDA remains optional. No Mac transfer/native validation. All project changes
are under /data/lab; /data/ai and /data/monitoring were not modified.

Milestones on main, without history rewriting:

- `197da27`: nonlinear T4/T10 studies, J2 state, radiation and bounded contact.
- `1531e7e`: evidence, thermal heat transfer and current API integration.
- `Complete Phase 14 nonlinear verification and documented engineering limits`:
  final normalization/distortion/warning checks, reference archive, Agent
  mesh/tolerance studies and this completed report.

The last milestone contains this report; obtain its exact hash with
`git log -1 --format=%H -- docs/PHASE14_ADVANCED_STRUCTURAL_PHYSICS_REPORT.md`.
The final terminal summary records the hash and post-commit clean-tree check.

## Next recommendation

Advanced fluid physics is the expected next major direction. It was not started.
