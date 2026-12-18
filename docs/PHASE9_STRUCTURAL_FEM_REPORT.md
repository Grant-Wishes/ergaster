# Phase 9 — structural FEM, modal analysis and thermo-mechanics

Development host: Linux ARM64 / NVIDIA DGX Spark. Accepted starting commit:
`6c5c7a10b8416d15b7f0c23e62df29a1c36dd1a1`, branch `main`.
No dedicated native Mac validation was performed. Shared C17 and the existing
Sokol/Linux/macOS platform boundary remain intact.

## Structural model and materials

Five stable-ID definition tables extend the existing project: structural material,
study, region, boundary condition and load. They participate in indexed lookup,
validation, transactional Command Core, bounded undo/redo, agent drafts and
persistence. Scene hierarchy never defines supports or structural connectivity.
Static and modal studies request fixed, versioned output sets; modal mode count
is configurable. Derived arrays never enter project history.

Structural material extensions reference the existing Material for density and
add E, nu, alpha, stress-free temperature and provenance. Invalid values fail
atomically. UI/example values are explicitly generic or synthetic, not certified
engineering material data. The isotropic law uses engineering shear order
xx, yy, zz, xy, yz, xz. Thermal material validity ranges propagate warnings.

## FEM mesh and quality

The project-owned mesher consumes evaluated profile/sweep definitions. It does
not consume render triangles or collision shapes. Extruded profiles, holes,
full/partial revolutions (including profiles touching the axis), evaluated
pattern/mirror placements and negative extrusion are tested. Profile sampling,
ear clipping, diagonal improvement, shared refinement and globally consistent
prism-to-three-tetra decomposition form conforming T4 meshes. Periodic revolved
seams and axis nodes are shared. Unsupported evaluated bodies fail explicitly.

Facets retain Part, feature, generating sketch element, cap/side and pattern-path
provenance. Supports/loads use semantic surfaces, explicit construction planes,
region boundaries or exact construction points. Missing selections fail; a
point matching multiple nodes is ambiguous. No nearest-face/triangle retargeting.
Selecting a patterned semantic surface explicitly applies to all matching copies.

Positive Jacobians, finite volume, tetra shape quality, edge range, facet
incidence and interior cracks are checked. Regular-tetra quality is 1. The
perforated plate fixture has 5,022 nodes / 13,440 T4, minimum quality 0.02090,
and relative volume error 5.08e-5 from circular chord approximation. Low quality
is reported, not concealed. Loaded perforated caps are checked against their
integrated area and support equilibrium.

The cache key includes evaluated curves, sweep dimensions, transforms, paths,
mesher version and size settings. It deliberately does not rely on CAD cache-local
generation numbers. Material/load edits reuse mesh; CAD edits invalidate it.
Failed regeneration preserves the previous cache. Limits: 150,000 nodes,
600,000 T4, 24 million scalar matrix nonzeros and bounded profile/subdivision
work. No unbounded mesh allocation.

## Element, sparse assembly and static solver

T4 uses constant shape gradients, B, isotropic D, and Ke = V Bᵀ D B.
Sorted adjacency produces deterministic CSR. Strong Dirichlet elimination
preserves symmetry and original K for reaction recovery. Jacobi-preconditioned
CG verifies the true residual against the requested tolerance (default 1e-9),
restarting the recurrence if needed. Nonconvergence is an error, not a result.

Each disconnected mesh component undergoes a centered/scaled six-rigid-mode
rank check. Underconstraint reports FEM_SINGULAR_SYSTEM / likely rigid mode.
There are no artificial stabilizing springs. Fixed, component-wise roller and
nonzero prescribed displacements are supported. Loads include exact nodal force,
total selected-node force, distributed traction, inward normal pressure and
region acceleration/gravity.

Raw constant element strain/stress, von Mises, principal stresses, nodal
vectors and reactions are retained. Elastic energy, applied work, force
balance, DOFs, constrained count, nonzeros, iterations, residual, quality,
timing and estimated memory are exposed. Reaction work is validated against
2U for prescribed-displacement loading. No stress smoothing is applied.

## Convergence and modal analysis

The convergence helper compares 2–16 immutable results, requiring identical
CAD/material/load/temperature definitions and increasing mesh density. At least
three results with two successive displacement changes below the configured
threshold are needed for its displacement criterion. It does not certify
peak stress or accept design-change experiments as mesh convergence.

Modal analysis uses lumped nodal mass and M-orthogonal deflated inverse
iteration, up to 12 lowest modes. Inner sparse solves and outer eigen residual
must converge. Stored modes are M-normalized. Diagnostics report total inner
PCG iterations and maximum accepted relative eigen residual (<1e-6). This is
unprestressed modal analysis: static load/thermal pre-stress is not added to K,
and nonzero displacement supports are rejected. Mode vectors are separate from
physical static displacement/stress.

## Thermoelasticity

Thermal strain is alpha(T−Tref) times the identity. Temperatures are sampled
uniformly per structural region from a Phase 8 runtime/completed experiment,
or the persistent region/reference-node initial temperature when no runtime is
supplied. Sampling freezes the result; later thermal changes do not alter it.
No gradient is invented from one lumped temperature. There is no structural
feedback into the thermal solver and no flexible-body rigid-mechanics coupling.

## Integrated UI

Existing SIMULATE gains a contextual Structural view; ANALYZE uses the same
Phase 7 typography, themes, icons, Inspector and scientific drawing primitives.
The workflow creates studies, edits material/region/support/load records with
units, generates mesh, solves and refines. All persistent fields use Command Core.

Results show boundary mesh edges/nodes, quality, displacement magnitude,
raw von Mises/principal stress/strain and temperature maps, range/units legend,
manual/auto range, undeformed overlay, exaggerated deformation with an explicit
scale label, support reaction vectors and raw element probes. Modal selection
shows frequency and animated shape with an explicitly arbitrary 20 mm visual
amplitude. ANALYZE provides frozen result lists, comparisons and displacement
refinement plots. Results can be stored and reopened through an explicit path.
Warnings are readable in the Inspector. Element probes show reference centroid
and interpolated displacement alongside raw stress/strain/temperature. Force,
traction, displacement and gravity entries use N, Pa, m and m/s² respectively. No new top-level workspace or UI fork.

## Engineering API and bounded agent loop

Engineering API remains version 1 with **171 tools**, including **25 structural
tools**: record lists/inspection/mutation, mesh inspection, solve, result
summary/probe/compare/store, mode listing, convergence and validated deletion.
The previous Phase 5 and thermal schema digests remain unchanged; structural
schemas have their own frozen compatibility digest. Common permissions, drafts,
revision checks, audit and experiment limits apply. Solves never add undo entries.

The separate public-protocol test inspects a bracket, drafts three thickness
candidates, remeshes/solves, probes, compares, independently refines the selected
candidate, publishes one transaction, undoes/redoes and stores the original
immutable result. Thickness 15→13 mm reduces mass 13.3333%; finer-mesh maximum
displacement 3.42189799e-6 m meets the explicit 6 µm bound. This is a bounded
architecture acceptance, not an optimal or safety-certified design claim.
No AI model or cloud request is involved. Audit: ignored
`build/structural-agent-audit.json`.

## Persistence and result storage

Document/operation/dynamic-model header is `LAB 6 6 4`. Versions 1–5 migrate
non-destructively on load, with an empty structural domain. The original file
changes only on explicit save. Definitions serialize explicit fields, stable
IDs and semantic selectors; generated meshes do not bloat the manifest.

Structural model, mesher, solver and FEM result format each start at version 1.
Immutable result directories contain frozen definition, human-readable metadata
and `LABFEM01` binary data. Integers are explicit little-endian and floating
values IEEE binary64, with no native struct dumps. Counts, exact file length,
finite values, connectivity bounds, definition fingerprint and stream checksum
are checked before publication/use. FNV is an integrity/cache identity, not
cryptographic authentication. Existing directories cannot be overwritten; an
incomplete failed store has no completed publication marker.

## Numerical validation

| Test | Linux release result |
|---|---:|
| Constant-strain single T4 patch error | 3.47e-18 |
| Assembled uniaxial displacement error | 7.81e-18 m |
| Axial equilibrium diagnostic | 7.22e-11 |
| Gravity reaction error | 9.42e-12 N |
| Prescribed displacement error | 1.18e-14 m |
| Free thermal expansion error | 3.01e-14 m |
| Constrained thermal axial stress error | 2.65e-9 relative |
| L-bracket thermal expansion error | 1.87e-14 m |

Cantilever reference displacement is 3 µm. Refinement results:

| Elements | DOFs | Tip displacement | Error versus slender beam theory |
|---:|---:|---:|---:|
| 1,632 | 1,350 | 1.68592732 µm | 43.8024% |
| 13,056 | 8,505 | 2.47572186 µm | 17.4759% |
| 102,912 | 58,956 | 2.84065329 µm | 5.31156% |

First modal frequency at 1,350 / 8,505 DOFs is 531.470516 / 416.870296 Hz,
against 363.551080 Hz slender beam reference: error falls 46.1887%→14.6662%.
Coarse T4 modes are visibly stiff; no exact/converged-frequency claim is made.
The practical continuous L-bracket thickness 8→6 mm changes mass
0.08736→0.06552 kg and displacement 4.4830126e-7→9.4219991e-7 m under 1 N.
Phase 8-derived thermal capacity supplies a 50 K rise; free expansion leaves
less than 0.79 Pa numerical von Mises stress. Axial constrained expansion is
validated separately against −E alpha ΔT.

See VALIDATION.md for equations, fixtures, tolerances and cross-platform numerical
expectations. Relative residual is distinct from discretization error.

## Performance and preconditioner decision

Final isolated Linux release benchmark (`make bench-structural`):

| DOFs | Mesh/assembly | Solve/recovery | Total | PCG | Nonzeros |
|---:|---:|---:|---:|---:|---:|
| 1,350 | 0.00327 s | 0.04236 s | 0.04565 s | 703 | 46,980 |
| 8,505 | 0.02496 s | 0.77439 s | 0.79957 s | 1,772 | 333,423 |
| 58,956 | 0.20777 s | 12.69674 s | 12.90646 s | 3,807 | 2,469,402 |

Largest mesh: 102,912 T4; true relative residual 8.07e-10. Estimated active
buffers: 54,605,228 bytes; measured process peak RSS: **56,856 KiB (55.52 MiB)**.
Measurements describe this host/workload, not a comparative performance claim.
Jacobi uses 3,807 iterations at the largest size; it is retained as the validated baseline,
with IC(0) deferred as a measured improvement opportunity. No dense production
FEM solve is used. CPU only; no external numerical library or threading runtime.

## Failure testing, regression and sanitizers

**PASS:** all 34 C executables in release, debug and combined ASan/UBSan;
six public-protocol/provider/golden/agent Python suites in each build; and seven
real Linux native acceptance workflows. Phase 1–8 regression remains green.
The full sanitized core run completed in 739.8 s; final release/debug core runs
in 32.6/171.5 s. The focused final structural core/fault suite and 21-check
native path were rerun under ASan/UBSan after final UI/result test additions.
No suppression or disabled leak check was used. The structural native path has
21 actual-input/framebuffer checks. Release themes are tested separately in
Dark and Light. Prior CAD, mechanics, electronics, controllers, thermal,
agent tools, portability and Phase 7 design tests remain mandatory.

Structural allocation exhaustion covers 240 failed allocation points. Of 256
manifest mutations, 192 reject and the accepted survivors validate. All 128
result binary/header/checksum mutations reject. Tests cover forced
nonconvergence, singularity, material/size errors, semantic failure, stale-cache
prevention, immutable old results, explicit v1–v5 migration, modal/static binary
round trips and transactional undo/redo. No sanitizer suppressions are added.
Reproduction: `python3 tools/validate_structural.py`; logs and machine-readable
stage results remain in ignored build state. Evidence includes
`build/phase9-validation.json`, `phase9-final-{release,debug,sanitize}-core.log`,
`phase9-final-sanitize-structural.log`, `phase9-final-sanitize-structural-native.log`
and `phase9-final-benchmark.log`. These outputs are deliberately not committed.

## Dependencies, Git and preservation

New production/test dependencies: **NONE**. No external FEM engine, mesher,
sparse/eigen library, AI model or platform framework is added. Existing vendored
fonts/icons/Sokol remain pinned. Everything created stays under `/data/lab`;
`/data/ai` and `/data/monitoring` were not modified.

Milestones (four commits including this report):
- `017ba29`: structural definitions, swept T4 meshes, sparse elasticity.
- `395b497`: immutable experiments, modal/thermal analysis, API and native UI.
- `922f716`: diagnostics, result hardening and complete regression tooling.
- Final report commit: Inspector unit/probe finalization and measured validation report.

Branch: `main`. Completion leaves a clean working tree, with build/cache/log
outputs ignored and no generated binaries committed. Four meaningful commits
were created during this task; no branches or repositories were added.
The final report-containing commit is obtained with
`git log -1 --format=%H -- docs/PHASE9_STRUCTURAL_FEM_REPORT.md`, avoiding a
self-referential hash inside the committed file. Final terminal output records
that exact hash and total task commit count.

## Limitations and next sector

- Small-strain isotropic linear elasticity only; no plasticity, contact,
  large deformation, shells, beam elements or general industrial B-Rep meshing.
- Separate evaluated solids/instances remain disconnected; no implicit bonding.
  A bracket intended as one continuum must be modeled as a continuous profile.
- Circular boundaries are chord approximations; coarse T4 bends too stiffly,
  and near-incompressibility warns of locking. Point/corner peak stresses may
  remain singular under refinement. No hidden nodal stress smoothing.
- Lumped-mass, unprestressed modes; refinement is necessary. Mode amplitude is
  arbitrary. Only uniform temperature per structural region is mapped.
- Solves are bounded but synchronous; large cases can block UI/API input.
  Cancellation is between candidate solves, not inside PCG.
- No optional result subsets, automatic error-estimator refinement or IC(0) yet.
- Native macOS FEM validation remains pending; no Mac runtime claim from DGX.

Recommended next work: hands-on study setup review and improved preconditioning/
mesh accuracy before any broader structural fidelity or CFD sector. No next
sector is implemented automatically.
