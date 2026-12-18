# Ergaster architecture

Ergaster is one C17 application with a project-owned numerical stack, native
custom UI, and optional CUDA execution. GUI, console, headless clients and Agent
providers operate on the same project definition through Command Core. This is
the current architecture; phase reports are historical development records.

## Source map

| Responsibility | Source | Contract |
| --- | --- | --- |
| Authoritative project, IDs, edits, history, manifest | `src/core` | `include/lab/core.h` |
| Parameters, sketches, features, evaluated geometry | `src/cad`, `src/geometry` | `cad.h`, `geometry.h` |
| Rigid bodies, contacts, joints, experiments | `src/mechanics` | `mechanics.h`, `experiment.h` |
| MNA, devices, SPICE validation interchange | `src/electrical` | `electrical.h` |
| Bounded compiled controller runtime | `src/controller` | `controller.h` |
| Lumped heat networks and spatial heat FEM | `src/thermal` | `thermal.h`, `thermal_fem.h` |
| Explicit beam/shell/T4/T10 idealization, static/modal/buckling/nonlinear solid solve | `src/structural` | `structural.h`, `reduced_structural.h`, `nonlinear.h` |
| Hydraulic networks, 2D/3D MAC CFD | `src/fluid` | `fluid.h`, `cfd.h` |
| CSR, CG/IC/threshold LDLᵀ, MINRES, GMRES/ILU(0), verification/evidence | `src/numerics` | `sparse.h`, `verification.h` |
| Optional execution buffers/kernels/provenance | `src/compute` | `compute.h`, `compute_result.h` |
| Registry, sessions, drafts, transport, providers | `src/agent` | `agent.h` |
| Workspace logic and transient application state | `src/app` | internal `src/app/app.h` |
| Widgets, design tokens, fonts, scientific drawing | `src/ui`, `src/render` | `ui.h`, `render.h` |
| OS services and Sokol native lifecycle | `src/platform` | `platform.h` |

## Authoritative and derived state

`LabEditor` owns one `LabProject`, bounded undo/redo snapshots, and at most one
transaction snapshot. Project tables own stable-ID records. The derived ID index
provides typed lookup; borrowed views expire on edit/history/load. Command Core
clones a candidate, mutates, reindexes and validates it, then publishes through
one ownership transition. Failed edits leave no partially published project;
transaction failure rolls back. Agent draft publication uses the same history
transition and an expected-revision check.

CAD definitions are authoritative. Evaluated geometry, display triangles,
collision geometry, FEM meshes and CFD grids are distinct derived representations.
Semantic references resolve against geometry provenance, not transient triangle
numbers. Cache identities include inputs, mesher/classifier versions and settings;
stale data regenerates. Device buffers are derived execution state, never project
state.

Simulation instances own frozen definitions, domain runtime states and scheduling.
Rigid-body mechanics, MNA, thermal networks, fluid networks and controllers retain
separate equations and clocks. Partitioned exchanges are explicit. Selected strong
coupling paths iterate with residuals, relaxation and rollback. Structural and
spatial thermal studies own separate meshes/solutions. Immutable experiments and
field results own the definition snapshot needed to interpret their data.

## Numerical execution

CPU is the scientific reference. Shared CSR algebra supplies reliable PCG with scalar/nodal-block Jacobi, shifted IC(0) and bounded threshold LDLᵀ,
and nonsymmetric GMRES/ILU(0); small MNA uses dense LU where appropriate. FEM
symbolic sparsity, constitutive laws and T4/T10 integration are shared above the
execution boundary. Structural element assembly, solve orchestration and raw
stress recovery are separate responsibilities. Structural/thermal boundary
selection shares one semantic facet predicate.

`src/numerics/compute_solve.h` is the private per-solve CPU/CUDA bridge. It borrows
the matrix/mask and owns its compute context/device representation; destruction
releases children before context. Structural API sessions additionally own a sequential workspace for unchanged assembly/factors; changed stiffness/constraints invalidate it. Modal analysis uses block inverse subspace iteration with Rayleigh–Ritz and exact eigen residual checks. `compute.h` exposes C-compatible opaque handles.
CUDA types/headers stay inside `src/compute`. CPU/CUDA numerical kernels may differ
in execution layout, but use the same studies, equations, precision policy and
convergence criteria. The 2D and 3D CFD layouts remain specialized because their
staggering and performance differ. AUTO policies are measured, conservative and
centrally defined. No Metal Compute backend exists; the boundary permits one.

NumericalEvidence distinguishes solver convergence, refinement, balance and model
validity. Confidence is evidence classification, not a probability of correctness.
Raw element/integration-point values remain distinct from visualization recovery.

## UI, platform and agents

The UI thread owns platform/window/render operations and live edits. Provider and
transport work uses bounded queues; workers do not mutate Project Definition.
The Phase7 design system, Inter/Roboto Mono assets, icons and themes are shared
across Linux and macOS. Sokol selects GL on Linux and Metal on macOS. Logical UI
coordinates and framebuffer pixels are distinct. Platform services isolate paths,
processes, sockets, timing, clipboard and native dialogs.

The canonical Engineering API v2 registry supplies schemas to every provider and
client. Sessions enforce explicit read/edit/simulate/experiment/runtime/save
permissions, budgets and cancellation. Drafts are isolated until atomic commit.
Stdio and private Unix sockets expose no unrestricted shell or public listener.
Credentials remain outside projects and audit output is redacted.

## Persistence and build

Only the current manifest is supported: `LAB 20`, or `LAB 21` with dynamics or
phase-change records ([PROJECT_FORMAT.md](PROJECT_FORMAT.md)). Domain records are explicit text
fields emitted from small typed catalogs by `tools/record_codegen.py`. Binary
field payloads are explicit little-endian words/binary64, never C struct dumps;
FEM/CFD share a checked checksum stream while retaining domain-specific payloads.
Atomic manifest publication retains temporary-file sync, rename and directory
sync under a writer lock. See [compatibility policy](COMPATIBILITY_POLICY.md).

The Makefile groups real dependency sets: core, UI, fault-injected tests and CUDA.
Normal builds need no CUDA compiler. Vendored dependencies build offline. See
[development](DEVELOPMENT.md) for checks and [architectural debt](ARCHITECTURAL_DEBT.md)
for the remaining material limitations.

## Nonlinear structural state

Persistent nonlinear controls, load paths, contact selections and material tables
are separate stable-ID records. `material.c` evaluates a pure constitutive trial;
`nonlinear_element.c` evaluates reference-element force and tangent;
`nonlinear_solve.c` owns Newton scratch, accepted/trial integration-point histories,
continuation and rollback. The accepted history changes only after both equilibrium
and correction criteria pass. Deformed coordinates never replace CAD/reference
mesh coordinates. CPU MINRES handles the symmetric, potentially indefinite tangent;
CUDA remains available for existing validated linear solvers.

Lumped radiation contributes its temperature-dependent residual and tangent to
thermal Newton iteration. An explicit-duration one-way plastic heat pulse maps
committed dissipation into compatible spatial thermal FEM. This is distinct from
the existing strongly iterated electrical/fluid/lumped-thermal scheduler.

## Advanced fluid boundaries

`src/fluid/sst.c` is the pure SST-2003m closure; `rans.c` owns transported
variables and wall diagnostics and adds narrow stress/conductivity hooks to the
existing MAC kernels. `compressible.c` independently advances conservative
ideal-gas Euler states with Rusanov fluxes and SSP-RK2. It shares Cartesian study,
classification, storage and inspection contracts, never the projection equation.

`fluid.interface` is an authoritative semantic surface definition.
`src/fluid/transfer.c` derives conservative planar nodal forces or heat rates;
existing structural/thermal FEM solvers consume those borrowed fields. Result
owners retain source provenance. No CFD field or raw facet index becomes CAD
state. GPU execution remains derived and optional; SST can use CUDA pressure PCG while retaining CPU transport; ideal-gas Euler
rejects explicit CUDA requests. Project format is LAB 20 (LAB 21 with dynamics or phase-change records), API v2, current only.

Structural solver policy and measured AutoDesign readiness are documented in
[STRUCTURAL_SOLVER_STRATEGY.md](STRUCTURAL_SOLVER_STRATEGY.md),
[MODAL_SOLVER.md](MODAL_SOLVER.md), and
[AUTODESIGN_DGX_READINESS.md](AUTODESIGN_DGX_READINESS.md).

## Reduced structural representations

CAD remains authoritative. StructuralSection owns material-independent section geometry;
StructuralIdealization references a CAD region, section, span and explicit local frame.
Study idealization selects solid, beam or shell. Dedicated line/surface meshes never reuse
render/collision/tetrahedral connectivity. Six-DOF beam/shell assembly uses the same CSR,
SPD strategy, runtime workspace and block eigensolver as solids. Static multiple-RHS
reuse includes material, section, geometry and support identity. Runtime fields and factors
belong to immutable structural results; they do not enter Project Definition.

`src/structural/section.c`, `beam.c`, `shell.c`, `reduced_mesh.c` and `reduced_solve.c`
implement this bounded prismatic path. `src/app/reduced_structural_view.c` presents its
fields. CUDA executes the shared matrix/vector operations; there is no GPU-specific
beam/shell physics. [Idealization](STRUCTURAL_IDEALIZATION.md) documents limits.

## Structural verification (Phase 19)

`src/structural/metrics.c` evaluates explicit RAW region statistics, mass-weighted section displacement and
reactions from an immutable result; `shell_recovery.c` derives the separate RECOVERED layer and the error indicator;
`mode_tracking.c` samples modes on a canonical physical grid, computes the MAC and follows the physical mode
backwards from the finest level; `cross_fidelity.c` classifies Beam/Shell/T10 differences on one revision. They feed the
existing `LabNumericalEvidence` through `src/numerics/verification_run.c` and `verification.c` (stress status,
mode status, `lab_evidence_verified`); the Engineering API exposes `structural.result.region`,
`structural.fidelity.compare` and the evidence fields. `tools/autodesign/certification.py` consumes only that
evidence.

## Open-section fidelity and family policy (Phase 20)

`src/structural/mode_tracking.c` also follows a **cluster** of nearly degenerate modes (Gram/Jacobi subspace capture, principal angles, completeness, split/merge events) and samples a beam on the shell's wall grid so that
modes of different idealizations can be paired by shape; `section.c` carries the thin-wall shear centre and warping constant and the closed-form Vlasov cantilever torsion (`lab_open_section_torsion`); `cross_fidelity.c` compares
shell walls with their *declared* idealization and explains, never corrects, the Beam limitations of I and channel sections. AutoDesign has one small table, `tools/autodesign/policy.py`, that decides per section family which model
screens (box: beam; I, channel: Shell F2 with calibrated one-sided bands, `screening.py`, `calibration.py`), which only advises, which gates are required and whether the solid is required or selective; the evaluator, the screening module, the
certification chain (`certification.py`: both buckling series, cluster statuses, plain-language `explanation`) and the bounded campaign (`mini_campaign.py`) read it. No fidelity decision branches on the family name anywhere else.
Documents: [Open-section fidelity](OPEN_SECTION_FIDELITY.md), [AutoDesign fidelity](AUTODESIGN_FIDELITY.md), [Buckling verification](BUCKLING_VERIFICATION.md).

## AutoDesign campaign hardening (Phase 21)

No C file changed. The Python driver (`tools/autodesign/`, standard library only, an external client of Engineering API v2) gained the structure a multi-hour campaign needs. `ranking.py` gives every
candidate a stable identity and an **evidence class** (`GLOBAL_PASS`, `SCREENED`, `INFEASIBLE`, censored execution outcomes), an interval domination that is a strict partial order, the certified and exploratory fronts
and the family `COST_SKIP`; NSGA-II keeps constrained domination on the violation. `store.py` makes every file atomic and every evidence study resumable (a study cache keyed by the solver binary, the design and the
ladder; censored studies reused only for a not larger budget; an append-only journal); `budget.py` decides the time of each study before it starts; `robust.py` states what the tolerance Monte Carlo can claim;
`screening.py` carries the supported range of the F2 bands and the audit guard; `sched.py` measures the GPU slots and finds stale hosts; `campaign.py` ties them into stages with a manifest, one source of
verdicts (the certification chain), concurrent family verification, an audit stage, final commit with reopen and baseline check. Documents: [certification policy](AUTODESIGN_CERTIFICATION_POLICY.md),
[calibration](AUTODESIGN_CALIBRATION.md), [recovery](AUTODESIGN_CAMPAIGN_RECOVERY.md), [report](PHASE21_AUTODESIGN_CAMPAIGN_HARDENING_REPORT.md).

## Phase 23 submodel validation gate

`structural/junction.c` reconstructs a shared-line anchored transverse affine field from incident wall gradients. `submodel.c` applies explicit full, bounded directional or complementary mixed support-end cut policies, retaining discrete shell section actions and their centroid comparison. `submodel_storage.c` checksums transfer version 3 / LABSUB03, including projection and cut work/traction evidence. API v2 exposes the same evidence; the existing Local submodel view remains conservative.

The native solver still uses scalar global component constraints. Experimental directional/mixed policies restrict their supported orientations explicitly and reuse the existing SPD solver and boundary quadrature. No general MPC framework or parallel nonlinear driver is added. The original junction jump is resolved, but source model-form, support and local refinement validation remain open. Part A remains NO, so nonlinear shells/postbuckling were not implemented. See [the report](PHASE23_NONLINEAR_SHELL_POSTBUCKLING_REPORT.md).
