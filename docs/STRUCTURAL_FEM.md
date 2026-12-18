# Structural FEM

Current structural solver version is 4; the solid mesher version is 5. T4 remains supported; see [T10 and refinement](T10_FEM.md) for quadratic formulation, IC(0), raw integration-point data and improved modal convergence. The original T4 formulation below remains the reference baseline.

Structural definitions are separate from Scene Graph and rigid-body mechanics.
Material extensions reference a base Material for density; they add isotropic
Young modulus (Pa), Poisson ratio, linear expansion (1/K), and stress-free
reference temperature (K). Studies own regions, mesh settings, supports and
loads. All edits use Command Core, including API record tools. The current document format (LAB 20, or LAB 21 when transient-dynamics or phase-change records exist; see [PROJECT_FORMAT.md](PROJECT_FORMAT.md)) stores the explicit study records. Obsolete internal
project formats are unsupported; solver versions remain independent.

The dedicated FEM mesh is generated from evaluated swept CAD profiles. It never
consumes the render mesh or collision geometry. A linear tetrahedron uses
constant shape gradients. Tensor order is xx, yy, zz, xy, yz, xz, with engineering
shear strains. The isotropic constitutive matrix uses Lamé coefficients
mu=E/(2(1+nu)) and lambda=E nu/((1+nu)(1-2nu)). Ke=V Bᵀ D B.
Thermal eigenstrain is alpha(T-Tref)[1,1,1,0,0,0].

Assembly constructs sorted scalar CSR from tetrahedral node adjacency. Strong
Dirichlet elimination preserves symmetry and the original stiffness for reaction
recovery. The shared adaptive SPD strategy reports the compensated true relative
residual. A six-dimensional rigid-mode rank test is applied independently to
every connected mesh component before solving. No artificial springs are added.

Loads include total force distributed over a selection (N), face traction (Pa),
inward pressure (Pa), and acceleration/body force (m/s²). Supports constrain
selected displacement components. Semantic cap/side references and explicit
world construction planes are remapped at each mesh generation; empty selections
fail. Pattern surface selections explicitly include all matching instances.

Results retain raw element strain/stress and von Mises/principal stresses;
there is no hidden smoothing. Reactions are Ku minus applied and thermal loads.
Elastic energy integrates 1/2 elastic-strainᵀ stress over the reference volume.
Small strain, small rotation, linear isotropic material only. T4 is susceptible
to bending stiffness and near-incompressible locking; mesh convergence is
necessary. Point loads and sharp support transitions can produce singular peak
stress. Rigid-body movement and structural deformation are separate analyses.

Current result requests are fixed by study type: static studies request the
full displacement/strain/stress/reaction/energy set, and modal studies request
`modes` lowest frequencies and M-normalized vectors. Output subsets are not yet
configurable. Results are separate immutable structural experiments with frozen
definitions, geometry identity and solver metadata. They never enter project
undo history. Existing time-series experiments remain unchanged.

Solves are bounded and synchronous. Controlled/API entry points check cancellation
between PCG iterations. AUTO selects a measured preconditioner/backend strategy;
advanced studies may request scalar/block Jacobi, shifted IC(0), or bounded
threshold incomplete LDLᵀ. See [structural solver strategy](STRUCTURAL_SOLVER_STRATEGY.md)
and [modal solver](MODAL_SOLVER.md). No dense FEM fallback or unreported physical
stabilizing spring is used. A session-owned workspace reuses unchanged assembly,
factor and CUDA buffers across load cases. Reference geometry/material/temperature
and support changes invalidate the appropriate derived state.

For nearly zero loads, the PCG residual denominator is
`max(norm(rhs_free), 1e-20 N)`; the configured tolerance multiplies that floor.
This prevents division by zero while keeping ordinary-load residuals relative.
The six-mode support rank check still runs for a zero-load study.

## Nonlinear analysis boundary

The linear solver and its accuracy tests are retained. Study type 2 invokes the
separate nonlinear runtime described in NONLINEAR_STRUCTURAL.md. It shares mesh,
semantic selections, reference loads, sparse storage and immutable result ownership.
There is no hidden nonlinear behavior in LINEAR_STATIC. Temperature-property tables
and J2 definitions require the explicit nonlinear study. Current result format 7 (`LABFEM06`)
preserves weighted element summaries and separate raw nonlinear quadrature fields.

## Solver evidence

Results record requested/selected policy, backend, scaling/ordering, factor fill,
shift/pivots, true residual checks/replacements, retries and reuse. These are also
available in `structural.result.summary` and verification evidence. Modal lists
include residual, outer/inner iterations and mass orthogonality. Unsupported old
result versions are rejected; the project format is LAB 20 (LAB 21 with dynamics or
phase-change records) and the Engineering API remains v2.

## Beam, shell and buckling

Study `idealization` is explicit: 0 solid, 1 beam, 2 shell. Type 3 is linear eigenvalue
buckling for beam/shell. Type 2 nonlinear accepts solid and shell, not beam; the shell uses
corotational MITC4 (see [SHELL_FEM.md](SHELL_FEM.md) and
[NONLINEAR_STRUCTURAL.md](NONLINEAR_STRUCTURAL.md)). The six-DOF boundary mask
adds rotations 8/16/32 to translations 1/2/4. Loads add nodal moment (type 4, Nm) and line
load (type 5, N/m). Thermal loading and contact are not applied to reduced models.
Among reduced models, plasticity applies only to an explicit nonlinear shell study (layered J2, see
[PLASTICITY_SHELL.md](PLASTICITY_SHELL.md)). Unsupported combinations return errors.

See [beam](BEAM_FEM.md), [sections](BEAM_SECTIONS.md), [shell](SHELL_FEM.md),
[idealization](STRUCTURAL_IDEALIZATION.md) and [buckling](LINEAR_BUCKLING.md).
FEM result format 7 has one backend-neutral frame and explicit representation payload.
Shell top/mid/bottom stresses and N/M/Q resultants are distinct quantities.

## Phase 22 engineering boundaries

Explicit remote/distributed load regions, support semantics, raw/local stress
evidence, measured mode-region participation and global-to-local T10 transfer
are documented in [LOAD_BOUNDARY_SUBMODELING.md](LOAD_BOUNDARY_SUBMODELING.md).
Legacy Direct load behavior and Phase 20 cluster tracking remain available.
A load/support-dominated mode remains recorded and does not acquire an automatic
artifact exemption.

Phase 23 continuation reconstructs one compatible junction field and provides explicit bounded directional/mixed cuts while retaining corrected section actions. General certification remains blocked by source-model, support and refinement closure. [Part A evidence and stop decision](PHASE23_NONLINEAR_SHELL_POSTBUCKLING_REPORT.md) distinguish kinematic compatibility from validated force/moment and local stress transfer. That continuation did not implement its nonlinear shell part (Part B); the nonlinear shell added from Phase 23C on is described in [SHELL_FEM.md](SHELL_FEM.md) and [NONLINEAR_STRUCTURAL.md](NONLINEAR_STRUCTURAL.md).
