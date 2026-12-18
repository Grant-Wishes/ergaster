# Numerical execution backends

The C17 numerical models remain authoritative. CPU is the scientific reference
and the default execution preference. CUDA is an optional FP64 execution backend,
not a second set of material laws, elements, boundary conditions or result types.
There is no Metal Compute implementation in this phase.

`include/lab/compute.h` exposes opaque context, buffer and immutable CSR handles,
backend discovery, explicit transfer, fill/copy/scale/AXPY/dot, SpMV, scalar/block Jacobi PCG and a bounded host-preconditioner callback,
cancellation, synchronization and allocation statistics. CUDA types and headers
are confined to `src/compute`. Ordinary CPU builds neither invoke nvcc nor link
CUDA. `tools/check_portability.py` checks this boundary.

`LabSparseExecution` is the solver integration seam. CPU uses the existing CSR
solver and study preconditioner. CUDA uploads the same matrix and constraint mask
and executes PCG. Structural IC/threshold LDLᵀ factors apply on CPU through an explicit hybrid callback; scalar/block Jacobi apply on device. The actual strategy is reported.
Both paths test the true residual against the study tolerance. A failed or
cancelled CUDA solve does not publish its candidate solution.

## Selection

- **CPU** always uses the reference implementation.
- **CUDA** requires a compiled backend and usable device. Errors are explicit;
  no silent CPU fallback is performed.
- **AUTO** is conservative. On the measured NVIDIA GB10 (compute capability
  12.1), T10 robust/AUTO systems with at least 10,000 DOFs (3,000 for repeated modal inverses) and 60 nonzeros per row select CUDA. Other structural systems retain the 50,000-DOF threshold. Laminar 3D CFD selects CUDA at 32,768 cells. Smaller easy systems, thermal FEM, 2D CFD, and unknown devices select CPU. A measured 6,480-DOF case takes .529 s on CPU versus .359 s after CUDA discovery, but .604 s including first-use discovery; the conservative AUTO threshold uses that first-use cost. Overrides remain available.

Thresholds live in `lab_compute_select` / `lab_compute_select_structural`, not in the UI or provider adapters.
They are execution policy, not physical parameters. Verification AUTO resolves
the structural backend from the first mesh and holds it for the refinement sequence, avoiding backend changes between levels. Other domains retain their conservative policy. Explicit CUDA verification uses CUDA on every supported level.

## Integrated workloads

| Workload | CUDA execution | CPU execution retained |
| --- | --- | --- |
| 3D MAC CFD | predictor, boundaries, divergence, pressure RHS/PCG/correction, thermal scalar, diagnostics | grid/CSR construction, orchestration |
| 2D CFD | pressure PCG | momentum, scalar, diagnostics |
| T4/T10 structural | static PCG and modal inverse solves | meshing, assembly, IC(0), recovery, modal orthogonalization |
| Spatial thermal FEM | steady/transient PCG with reusable matrix | assembly, mass/RHS operations, reactions |
| Electronics, rigid bodies, networks, lumped thermal | none | entire solver, by measured design |

Public `_compute`/`_controlled` solve functions take the preference. Existing
functions preserve CPU behavior. CFD selects its backend before its first step;
a later preference change requires a fresh runtime. UI selectors and Agent API
use these same entry points. No project revision/undo operation is needed to
change a session execution preference.

## Ownership and invalidation

Device arrays are derived runtime data, never Project Definition. CSR handles
copy host input and cannot be edited. Structural workspaces retain unchanged assembly/factors and invalidate on relevant CAD/material/temperature/BC/settings changes. Each result owns a new frozen snapshot. CFD owns a frozen definition and immutable
classification; replacing its execution representation first constructs the new
one, leaving the old one intact if setup fails. Existing stale-result checks apply.

Contexts own streams and reduction scratch; child buffers/matrices retain their
context until released. Device arrays have checked sizes, capacities, explicit
cleanup and configurable memory limits. No allocation exceeds half the currently
available device memory. Reusable per-solve scratch replaces per-iteration
allocation. There is no global pool or unbounded GPU job queue.

CFD fields remain resident between timesteps. Only small reductions and coupling
temperatures cross to the host. Probe/export refreshes a cached host field view.
Strong CFD/lumped-solid coupling checkpoints on device and rolls back both domains
on nonconvergence. Structural/thermal solves transfer RHS/solution per linear
solve, while retaining CSR and PCG scratch. Structural hybrid factors additionally transfer residual/correction each iteration; reported transfer counts include that cost.

## Precision and evidence

CPU and CUDA use binary64. No mixed/FP32 scientific mode exists. CUDA disables
implicit multiply-add contraction in this validated build. Fixed reduction trees
and row-wise compensated SpMV avoid unordered atomic assembly/reductions.
Floating-point equivalence is tolerance-based, not a general bitwise promise.

Scientific field formats are backend-neutral. Optional checksummed little-endian
`compute.bin` records backend version, FP64, device/toolkit/runtime/driver,
memory/transfers and event timing, tied to mesh/grid/definition identity.
Missing execution provenance is rejected for current archives. `equivalence.bin` can accompany
verification evidence when an explicit CPU comparison was performed; it contains
measured count, max absolute/L2 differences, thresholds and pass/fail. Neither
GPU identity nor execution history enters the portable current project manifest (LAB 20 (LAB 21 with dynamics or phase-change records)).

See [CUDA implementation](CUDA_BACKEND.md), [validation](GPU_VALIDATION.md), and
[measurements](GPU_PERFORMANCE.md).

## Advanced-fluid backend boundary

SST supports a pressure-only CUDA hybrid. Effective-viscosity momentum,
k/omega, wall diagnostics and thermal transport stay on CPU FP64. The existing
project-owned CSR/PCG backend keeps the pressure matrix on device and transfers
RHS/solution each step. This is not full device-resident RANS. On GB10, AUTO uses
this hybrid from 262144 3D cells; smaller SST and unknown devices stay CPU.
Explicit CUDA can also run the tested small 2D/3D hybrid. CPU uses IC(0), CUDA
uses Jacobi; both enforce the same true residual threshold.

Euler AUTO stays CPU and explicit CUDA returns `GPU_UNSUPPORTED_OPERATION`.
Existing laminar 2D/3D, structural and thermal CUDA paths are unchanged. The
measured SST pressure bottleneck justified the small hybrid addition; a separate
Euler GPU flux port remains deferred until broader physical validation.

Phase 17 structural measurements and the limits of the CPU-factor/CUDA-Krylov
hybrid are in [the strategy](STRUCTURAL_SOLVER_STRATEGY.md) and
[AutoDesign readiness](AUTODESIGN_DGX_READINESS.md). No runtime learning scheduler
or automatic cross-design warm start is present. Small CPU-only builds remain
fully supported.

Beam/shell use the same execution contract. Beam, shell modal and shell buckling AUTO stay CPU; shell static AUTO on GB10
uses a measured 50k-DOF threshold, with unknown devices retaining CPU. The Phase 18 report
records assembly-inclusive timings and the limits of this conservative size policy.

## Phase 19 calibration

Shell modal and buckling eigenproblems were retained on the CPU in Phase 18 because the only measurements overlapped
a device checker. Clean GB10 measurements (nothing else running, FP64, robust IC, identical iteration counts): buckling
8.6k DOFs 6.3 → 4.2 s, 31.5k DOFs 24.6 → 14.7 s, 125k DOFs 146 → 86 s; modal 14k DOFs 2.7 → 1.8 s, 54k DOFs 15.7 → 8.7 s.
AUTO now selects CUDA for shell eigenproblems from 8,000 DOFs on a detected GB10; beams and small shells stay on the CPU, and
explicit overrides are unchanged. The robust factor fill budget rose from 8 to 40 million entries: a 125k-DOF shell needs 9.8
million and previously fell back silently to block Jacobi (static 17.5 → 5.7 s, buckling > 600 → 146 s on the CPU).
