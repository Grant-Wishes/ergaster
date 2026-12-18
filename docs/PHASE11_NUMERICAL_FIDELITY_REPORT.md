# Phase 11 — Numerical fidelity, solver maturity and verification

Starting baseline: `c4b20b473baf5ea559dd03814382832381a248a2`, branch `main`.
Active host: Linux ARM64 / DGX. Native macOS validation was not performed.
This phase deepens existing physics; it adds no new major domain or production
solver dependency. Numeric values below are measurements from synthetic canonical
cases, not certified material data or universal accuracy claims.

## Verification framework, convergence and NumericalEvidence

A common C17 kernel supports spatial, timestep, solver-tolerance and coupling-
interval refinement. Persistent stable-ID definitions use Command Core; runtime
execution freezes the design and solves isolated candidates. Three to eight levels
are available through the product/API, up to sixteen through the evidence kernel.
Each records effective resolution, metric/unit, residual/tolerance, measured
balance/threshold, validity warnings, definition/result hashes and model/solver
versions. The final immutable object is published only when every solve succeeds.

Absolute/relative differences, weighted field RMS/L2/max, trend and two-successive-
change acceptance are supported. Observed order, Richardson extrapolation and
absolute/relative GCI (safety factor 1.25) require regular refinement, shrinking
monotonic differences above roundoff and passing solves. Four-plus levels also
require observed-order agreement within 20%. Algebraic tolerance refinement does
not receive discretization extrapolation. Irregular/oscillatory data retain their
values and warning rather than an invented asymptotic estimate.

UNVERIFIED/POOR/FAIR/GOOD/STRONG are evidence classifications, not probabilities.
Failed solver/balance criteria imply POOR; unresolved model warnings or inadequate
refinement cap confidence at FAIR. GOOD requires passing successive changes;
STRONG additionally needs consistent extrapolation and measured balance. A single
converged metric does not verify the whole field or physical model.

Integration covers structural displacement/stress/frequency; heat maximum
Kelvin; CFD fixed-location velocity/pressure/temperature or maximum speed; and
explicit simulation channel kind/source. CFD grid studies hold a common timestep
suitable for the finest grid. Physical duration is fixed. Loose coupling studies
record actual tick-rounded thermal intervals; duplicate effective resolutions fail.
Strong coupling studies refine the macro interval. Field norms require aligned
sampling; there is no implicit comparison of unrelated node indices.

Balances normalize separate physical quantities before combining acceptance
ratios. Structural equilibrium uses its force scale; heat uses its recorded energy
balance; CFD mass and energy are separately normalized. Simulation solver evidence
uses contact velocity / 1e-5 m/s and dimensionless circuit equation residual, taking
the maximum against 1. Thermal balance divides by max(1 J, accumulated energy
magnitudes). Unmeasured conservation is explicitly marked, never called zero.

Measured orchestration examples: free-fall order 1 and extrapolated -4.903325 m;
2D channel grid order 2.05681; loose/strong motor thermal interval order
1.04386/1.0122 over the short verification case. These fits are conditional evidence.
See [NUMERICAL_VERIFICATION.md](NUMERICAL_VERIFICATION.md) and
[NUMERICAL_CONFIDENCE.md](NUMERICAL_CONFIDENCE.md).

## Structural FEM and modal maturity

T4 remains the baseline. T10 uses deterministic shared edge midpoint nodes,
quadratic barycentric shape functions, four-point stiffness integration and exact
consistent mass. Affine geometry is deliberate: edges follow planar tetra chords,
not curved isoparametric CAD fitting. Constant face/body loads use consistent
quadratic weights, including signed vertex body weights. Raw centroid and four
integration-point stress/strain data remain separate from volume-weighted nodal
visual recovery. Spatial thermal forcing uses degree-three-exact integration.

Local refinement selects a spherical region and bisects longest edges across all
incident tetra/facets, preserving conformity and semantic references. It is a
geometric indicator, not a certified adaptive error estimator. Limits are 4,096
splits, 150k nodes and 600k elements; mesh/result identity includes order/settings.

Shared CSR/CG now offers IC(0) for structure alongside Jacobi. No artificial pivot
regularization is hidden. At 8,505 T10 DOFs, iterations fell 2,376→636; at 59,823,
4,833→1,342 in the comparison fixture. Inverse iteration uses two-pass M-
orthogonalization, warm Rayleigh guesses and explicit eigen residual <1e-6 and
orthogonality <1e-8. Failed modes are not published. T4 retains lumped mass;
T10 uses the consistent operator (positive HRZ weights are display quantities).

| Canonical elastic cantilever | DOFs | Displacement error vs beam theory | First frequency error |
|---|---:|---:|---:|
| T4 coarse/reference | 8,505 | 17.4759% | 14.6662% |
| T10 same DOFs | 8,505 | 0.220753% | 0.418241% |
| T4 refined | 58,956 | 5.31156% | — |
| T10 refined | 59,823 | 0.113336% | 0.183275% |

Reference displacement 3 μm, first frequency 363.551080 Hz. Beam theory neglects
three-dimensional clamp/shear effects; refinement does not make it exact continuum
truth. T10 patch error 4.44e-16 strain; axial displacement error 3.70e-18 m; local
refinement 96→897 tetra preserves axial displacement to 1.41e-17 m. Phase 9 pressure,
gravity, reaction, holes/revolves/patterns and singular-reference checks are retained.
Material warnings include near incompressibility, strain above 1%, poor quality,
large displacement relative to whole-body extent and stress-singularity risk.

## Spatial thermal FEM and thermoelastic mapping

Dedicated T4/T10 FEM meshes solve steady `K T=f` or backward-Euler transient
`(M/dt+K)Tnext=f+M Told/dt`, with constant k, rho, cp and consistent capacity.
Fixed Kelvin, inward flux, convection and uniform volumetric source are supported.
Steady disconnected components require a temperature/convection reference.
CG residual, iterations, heat input, storage and balance are returned. Failed
solves/nonpositive Kelvin are rejected. Lumped thermal networks remain available.

Compatible temperature fields transfer to structure only with matching mesh hash
and node count. Shape functions evaluate spatial strain; no gradient is invented
from a lumped temperature. Frozen input fields remain in structural results.

| Validation | Measured error |
|---|---:|
| Steady 300→400 K bar, T4 | 6.33e-10 K maximum |
| Same, T10 | 4.46e-9 K maximum |
| T4 source spatial refinement | RMS .163941 → .0409638 → .0102487 K |
| Slab BE time refinement (.01/.005/.0025 s), fixed mesh | max 2.16850 → 1.12426 → .575870 K |
| Transient heat balance | <1.6e-10 J |
| Free spatial-gradient expansion | 4.41e-13 m; stress 5.29e-6 Pa |
| Free thermal bending | 3.14e-12 m; stress 2.96e-6 Pa |
| Axially restrained gradient, nu=0 | stress error 2.02e-6 Pa |

The convection case reproduces the analytic linear gradient. Initial fields are
uniform; time-dependent BCs and varying conductivity remain unsupported.

## Electrical maturity and ngspice oracle

General MNA uses project-owned CSR restarted right-preconditioned GMRES/ILU(0),
iterative structural row matching and row/column max scaling. Two-pass MGS/Givens
and the true scaled residual govern the linear solve. Newton still checks physical
device equations. Dense pivoted LU remains default below 512 unknowns and an
explicit reference backend. Circuit bound is 8,192 unknowns; generic sparse bound
is 16,384 / 24M nonzeros. ILU breakdown fails, without hidden dense fallback.

Potential-reference connectivity now accounts for DC-open capacitors, ideal-open
switches and branch semantics. Existing damped Armijo Newton is retained. For tiny
reactive steps, requested KCL precision can exceed binary64 assembly resolution:
the explicit floor `64*epsilon*sum |Jij*xj|` then applies and sets warning bit 8.
This is a reported backward-error limit, not silent GMIN. No source/GMIN stepping
was added without evidence. Optional explicit voltage/current absolute tolerances
are exposed by `e.configure`; BE/trapezoidal/BDF2 retain adaptive history/breakpoints.

The existing locally contained **ngspice 42** development oracle passes 85 circuits/
time samples: 32 seeded linear networks, analytic baseline circuits, 100/520-node
DC, 80-diode network and 45 samples spanning stiff RC (10,000:1 timescales), RLC and
pulsed switching with all three integrators. No new download/runtime dependency.

| Oracle case | BE max / RMS V | Trapezoidal max / RMS V | BDF2 max / RMS V |
|---|---:|---:|---:|
| Stiff RC | 1.21844e-4 / 5.72394e-5 | 7.21270e-7 / 3.82266e-7 | 2.96870e-6 / 1.55109e-6 |
| RLC | 2.77960e-4 / 1.34726e-4 | 6.33006e-5 / 2.87770e-5 | 2.12048e-4 / 9.61325e-5 |
| Pulse | 1.07012e-4 / 6.88039e-5 | 4.51867e-6 / 2.50316e-6 | 1.38991e-5 / 8.90434e-6 |

RMS here is across sampled maximum node discrepancies. RLC BE uses tighter settings
because dissipative error matters; exact commands/tolerances are in the oracle
script/output. Large linear DC maximum 3.334e-13 V, diode network 1.877e-7 V.
A timestep floor/nonconvergence/execution budget remains failure, not a PASS.
An independent forced-backend diode/capacitor network compares dense and sparse
DC/transients under all three methods, maximum sampled difference 6.11e-16 V.

## Rigid-body integration and contacts

`sim.preset fidelity` adds four substeps and smooth integration eligibility.
Unconstrained/no-collider simulations can use exact held-force/damped translation
and midpoint angular quaternion integration. Contact/joint systems retain sequential
impulse semi-implicit stepping. This is not RK integration of discontinuous impact.
Configured/high-angular-speed substeps are deterministic, capped at 128 and recorded.
Electrical/controller clocks advance once per macro step. Warm starts scale with
changed step duration; normal complementarity velocity and friction impulse-change
residuals have separate diagnostics and experiment channels.

Free-fall dt=.02, 1/2/4 substeps: position errors .0980665/.04903325/.024516625 m;
smooth held-force result <4e-15 m. Pendulum period errors fall
4.66e-5→1.15e-5→2.82e-6 s, joint drift 2.95e-7→2.73e-8→3.04e-9 m. A falling
four-body stack (10:1 mass ratio) has max penetration .01546/.00598/.00139 m.
Impact complementarity residuals .609/.430/.0925 m/s remain appreciable: refinement
helps, but these impacts are not labeled universally converged or energy-conserving.

## CFD 3D, transport, pressure and convergence

The production solver now has three face velocities on a 3D staggered MAC grid,
cell pressure/temperature, conservative momentum/scalar transport and central
diffusion. Six faces support walls, moving wall, velocity inlet, pressure outlet,
slip and paired periodic boundaries. Bounded Z-extruded CAD classification is
supported; grids remain separate from render/collision/FEM representations.
The shared CSR/CG/IC(0) pressure path reuses factors and warm-start pressure.
Incompatible flux/disconnected pockets and failed projection are errors. A finite-
height obstacle preserves the fluid slices above it, projects below 3e-11 /s
divergence, and regenerates classification on CAD width edits.

Minmod limited linear reconstruction is selectable alongside first-order upwind.
Explicit temporal order remains one; slope flattening preserves bounded scalar
steps in tested cases. CFL control includes advection, viscous/thermal diffusion
and interface heat transfer. Requested/actual dt and limiting rate are recorded;
direct step rejects excessive dt, run can halve within bounded retries. Steady
classification requires field change, divergence, pressure and mass criteria.

| CFD evidence | Result |
|---|---|
| Plane duct on X/Y/Z, n=4/8 | max error .0077752/.00195313 m/s; divergence zero |
| True square duct, 4²/8² section | RMS .00527583/.00143259 m/s against double sine series |
| 3D heated channel, 4³/8³ | outlet error 1.13e-6/6.11e-9 K; mass imbalance zero |
| Same channel energy | <3e-13 J |
| Periodic half-domain scalar translation, 32 cells | RMS upwind .171407; minmod .0466264 K |
| Same minmod, 64 cells | .0176866 K; transported unit step remains bounded |
| Unified fixed-time channel grid evidence | observed order 2.05681 |
| Ghia Re=100 cavity, 16²/32² centerline RMS | upwind .0287066/.0144679; minmod .0142180/.00254444 m/s |

The cavity comparison holds Reynolds number, physical duration (30 s), grid and
reference samples fixed. Both schemes/grids use the same asserted actual
timestep .0025 s, avoiding spatial/temporal comparison confounding. Both
refine, with fine minmod RMS 17.59% of upwind, maximum error .00604 m/s and
divergence below 2e-9 /s. This is a measured case, not universal second-order
convergence near walls/discontinuities.

Phase 10 Couette/Poiseuille/cavity/literature/obstacle/thermal checks remain in the
matrix. 3D vorticity is a central-difference magnitude. 3D force integration and
volumetric/3D-streamline rendering are not implemented; the UI labels central XY
slices and projected vectors, and API marks wall force unavailable. Existing 2D
force/streamline paths remain. No turbulence, compressibility, moving grid or GPU.

## Strong multiphysics exchange and balance

Optional strong coupling restores electrical/controller/fluid/solid checkpoints
for each trial, integrates to the same macro endpoint with guessed temperatures,
exchanges conservative joules, solves the thermal trial and iterates temperature
residual. Fixed relaxation or clipped vector Aitken is available. Accepted states
swap atomically. Failure leaves accepted states intact, marks failure and requires
reset; no silent loose fallback. Mechanics/sensors remain held during the trial.

A synthetic heated resistor's analytic relation is
`theta + alpha*theta^2/2 = V^2*t/(Rref*C)`. At dt=.01 s loose/strong errors are
2.28028/1.14619 K; strong at .005/.0025 gives .600581/.309264 K. Aitken requires
53 trials vs fixed relaxation 232 at .01. Strong exchange does not eliminate BE
time error. Two-capacity fluid/solid exchange reproduces the implicit solution
with energy mismatch 3.41e-13 J. At .5 s, motor/controller/cooling winding values
are 299.48405 K loose and 299.59254 K strong; both execute 501 controller ticks,
with fluid balances below 1.3e-10 J. Full trial replay does not double count PWM,
ADC, heat or events. This mode is about ten times slower in the small motor case.

Existing mechanical energy, electrical KCL/power and heat/fluid accounting remain
available. The common balance API explicitly accepts model sinks; it does not
claim missing dissipative contact energy became heat. Strong coupling is for
lumped electro-thermal/network exchange, not monolithic FEM/CFD/mechanical FSI.

## UI and Agent integration

Existing themes/fonts/icons/layouts are preserved. Structural setup selects T4/T10
and IC(0), local refinement uses record inspector controls, and quadratic boundary
triangles display deformation/scalars. Heat study/BC tabs, heat solve and explicit
thermal-stress transfer use the existing workspaces. CFD3 views are labeled slices.
Verify study/Verify CFD expose a Numerical Quality panel with per-level values,
residuals, changes, conditional extrapolation and warnings; revision staleness is
visible. Advanced definition fields remain in the shared Inspector/API.

The canonical API has 219 tools including verification definition/run/inspect/
compare/store/refine/warnings/balance and spatial heat solve/probe/store. All
persistent edits use Command Core and drafts. Results consume session budgets;
failed solves do not publish partial confidence. Comparison separately reports
same engineering design, changed numerical settings and unequal qualification.

Public convergence-aware Agent acceptance rejects coarse T4 evidence, switches to
T10, reduces bracket thickness 15→13 mm, reruns three mesh levels and accepts only
qualified displacement <6 μm. It preserves old evidence, compares, stores, commits,
undoes/redoes and saves through JSON-RPC. There is no model requirement. Scientific
warnings remain attached; no hidden model reasoning is logged.

## Performance (Linux ARM64, release, CPU)

Times are representative single-host measurements, not throughput promises.

| Workload | Assembly/setup | Solve/step | Other evidence |
|---|---:|---:|---|
| T10 8,505 DOF / 1,632 elements | .0258 s | .860 s | 637 CG; 9.36 MB estimated buffers |
| T10 59,823 / 13,056 | .208 s | 16.98 s | 1,403 CG; 70.51 MB |
| T10 94,503 / 20,736 | .330 s | 27.82 s | 1,427 CG; 111.72 MB |
| Thermal T10 4,131 nodes / 2,400 elements | included | 20 steps in .0785 s | 255 steps/s including assembly |
| 128² CFD startup | .00104 s | .0763 s/step | 227 pressure iterations; 3.67 MB |
| 256² CFD startup | .00399 s | .637 s/step | 454 iterations; 14.60 MB |
| 32³ CFD startup | .00397 s | .0787 s/step | 88 iterations; 9.47 MB |
| 64³ CFD startup | .0320 s | 1.237 s/step | 182 iterations; 74.23 MB |

Largest structural benchmark is approximately 100k DOFs (94,503), not a claimed
million-DOF solve. Process peak RSS for the structural/thermal benchmark was
196,248 KiB (~191.6 MiB); reported buffer estimates omit allocator/program overhead.
CFD startup benchmarks are five steps, not converged cavity solutions.

Seven-run median dense/sparse DC microseconds at 4/16/32/64/100 nodes are
.976/2.976, 2.976/5.648, 8.016/9.504, 30.144/17.568 and 75.312/26.672.
The measured crossover for this star-divider family lies between 32 and 64 nodes;
it is not a universal circuit threshold.

Earlier single-run dense/sparse DC at 100 nodes: .0832/.0319 ms; 500: 2.919/.145 ms; 1,000:
12.409/.302 ms; 2,000 sparse: .616 ms. The favorable star-divider sparsity makes
ILU exact (one iteration); this is not a universal crossover. Auto threshold 512
is conservative, dense retained. These circuit timings exclude persistent model
construction through Command Core, which can dominate large synthetic fixtures.
At 1,000 nodes recorded buffers are 17.15 MB dense
and 1.15 MB sparse; circuit benchmark peak 22,440 KiB. Existing 100/500-component
networks take .394/11.13 ms steady solve. Two 50-s motor cooling runs take ~2.08 s
each, with thermal/fluid energy residuals ~1e-10 J.

A three-level T10 verification workflow (clones, meshes, solves and evidence)
took 1.903 s; evidence evaluation averaged .0551 microseconds over 100,000 calls.
The benchmark deliberately retained its nodal-force validity warning and reports
FAIR, demonstrating that timing does not bypass qualification. The log is
`build/phase11-bench-verification.log`.

## Persistence, caches and failure paths

Document/operations 8 (`LAB 8 8 4`), Engineering API 1. v1–v7 load with legacy
numerical defaults; explicit migration and populated portable fixtures pass.
FEM mesh/solver 2, CFD solver/classifier 2, spatial heat/evidence/strong exchange 1.
Experiment metadata 5 adds numerical settings and channels 400–407; old experiment
versions 1–4 and LABTS001 series remain readable. T10 results LABFEM02, CFD
LABCFD02, heat LABHTF01 and evidence LABVER01 use explicit LE uint64/binary64,
bounded dimensions, finite checks, frozen definitions and checksums. Old FEM/CFD
format readers retain their original frozen-manifest identity. An original 20 KiB
Phase 10 CFD01 fixture and a 513 KiB original FEM01 modal archive are retained
byte-for-byte and load-tested. Legacy warnings preserve solver-1 provenance;
missing eigenpair residuals are unavailable and old CFD steady flags are not
promoted to current criteria. Re-export as solver-2 evidence requires a new solve.
Generated meshes/
fields do not enter the project manifest. Three-dimensional classification is
regenerated, not reused from a 2D cache.

Failure tests include T10 mesh/sparse assembly, thermal fields, GMRES/ILU, 3D CFD,
verification candidates and strong trial buffers. The new numerical harness
injects 492 allocation failures, including result loaders. All require intact
accepted state or no published result. New binary mutation cases cover 128 each
of evidence, heat fields and 3D fields, plus truncation, version/identity/reference
checks and existing manifest/T10 mutation suites. Failed stores may leave a partial
immutable directory; finite/length/checksum validation rejects incomplete results.
Checksums detect corruption, not adversarial authentication.

## Regression and sanitizer status

**PASS — all 70 full-matrix checks and 21 final follow-up checks.** Release,
debug, combined ASan/UBSan, public protocols, native Linux workspaces, portability,
vendored assets and generated-source checks passed. The full logs were scanned
for sanitizer diagnostics, including recoverable UBSan errors: none were found.
The reproducible matrix ledger is `build/phase11-validation.json`.

The full C/build groups took 352.2 s (release), 1,444.6 s (debug), and 4,724.6 s
(combined ASan/UBSan at `-O1`). The 21 follow-up checks cover final legacy-result
provenance, public API/native structural and fluid views, and equal-timestep cavity
scheme comparisons across all three build modes. The extra `-O2` instrumented
transport diagnostic also passed but did not justify changing standard flags.
The matrix comprises 50 C executables, nine public Python workflows per mode,
eight native acceptance paths (release Dark/Light, debug Dark, sanitizer Dark)
and eight vendor/platform/generated-source checks. Native UI tests use the existing
contained Xvfb/software-GL harness; they do not benchmark NVIDIA rendering.
Native structural acceptance
adds T10/Verify/Numerical Quality/heat creation checks (26 total). Full scientific
references are in `tests/fixtures/numerics/phase11-reference.json`.

Compatibility and provenance checks were reviewed: additive canonical tool schemas
and the three zero-default simulation fields in the v4→v8 portable golden save.
Scalar physics references were not weakened. Legacy-result guards prevent
relabeling fields with new solver versions, and structural strain warnings now
have a readable message in UI/API. Coupling interval rounding was fixed
to report effective ticks rather than requested sub-tick intervals. No sanitizer
suppression or native-Mac claim is used. The ledger and final follow-up JSON files retain exact
run status and durations; core scientific references are tracked in the repository.

## Dependencies, Git and preservation

New production dependencies: **NONE**. Existing contained ngspice 42 remains a
development oracle only. No external FEM/CFD/sparse package, GPU solver, model
weights, cloud request or platform fork was added. `/data/ai` and
`/data/monitoring` were not modified; all project work remains under `/data/lab`.

Milestones on main:
- `f6c7872` Add numerical verification evidence and structural refinement assessment.
- `184cafc` Add quadratic FEM, spatial heat, sparse MNA and refined mechanics and CFD paths.
- `75ad3d8` Integrate strong coupling, immutable numerical evidence and verification workflows.
- Completion milestone contains this report and final validation corrections.
  Its exact immutable hash is in the final response (`git log -1 --format=%H`).
  This avoids embedding a self-referential commit hash in its own content.

The completion commit leaves a clean working tree on `main`. Ignored build logs,
validation outputs and local configuration remain outside the tracked document.
The final terminal gate checks the branch, clean tree, all validation ledgers and
sanitizer logs before printing completion.

## Limitations and recommendation

No universal accuracy percentages. T10 geometry remains affine; local refinement
is targeted geometry, stress recovery is visual averaging. Consistent-mass inverse
iteration remains CPU intensive, no block/Lanczos replacement. Heat fields have
constant coefficients/uniform initial state; only compatible meshes transfer.
GMRES/ILU can break down; no universal rank proof or undisclosed fallback. Mechanics
smooth mode excludes contacts/joints, and contact refinement still shows sensitivity.
CFD is bounded laminar Cartesian CPU flow; 3D force/streamline/volume rendering,
unstructured moving grids and turbulence are absent. Fluid properties remain
constant. Strong coupling copies full controller histories and rebuilds workspaces;
long runs incur extra cost. Mechanics remains loosely coupled. Large FEM/heat solves
block the authoritative event loop; cancellation is between solves/time steps.
Verification criteria apply to selected metrics and tested regimes, not certification.

Recommendation only: broaden independent validation and profile long-running
checkpoint/modal costs before deciding on acceleration. No GPU, turbulence,
nonlinear structure, new domain or subsequent phase is started automatically.
