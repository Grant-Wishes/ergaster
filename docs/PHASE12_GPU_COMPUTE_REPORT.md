# Phase 12 — GPU and heterogeneous compute

**COMPLETE — validated on DGX/Linux GB10.** CPU-only release/debug and full
ASan/UBSan regression passed. CUDA release/debug, scientific equivalence and
device validation passed. Ready for the documented scientific workloads within
the underlying model validity limits; this is not certification of arbitrary GPUs
or physical models.

## Host / CUDA environment

Actual runtime queries detected NVIDIA GB10, compute capability 12.1, 48 SMs,
CUDA driver 580.178.04 (driver API 13000), CUDA runtime/toolkit 13.0 and nvcc
13.0 V13.0.88. Compute Sanitizer 2025.3.1.0 is installed. Device-visible memory
130,661,134,336 bytes; initial free memory 113,052,794,880 bytes. Integrated,
managed/concurrent-managed, pageable access, unified addressing and native host
atomics are supported. Reported FP32:FP64 throughput ratio is 64. No hardware,
AI runtime, driver or system configuration was changed.

## CPU profiling baseline

Profiling preceded major CUDA implementation. Three serial release runs covered
FEM mesh/assembly/solve/recovery, thermal transient stages, 2D/3D CFD stages,
verification, MNA, mechanics collision/contact and hydraulic networks.
[Baseline](PHASE12_GPU_PROFILING_BASELINE.md) records the measurements. Sparse
linear solves dominate large FEM; pressure dominates CFD. Small MNA, contact and
network solves remain CPU workloads. Model/graph construction is measured
separately from numerical solution and is not disguised as a GPU opportunity.

## Compute architecture / API / memory / precision

Pure-C opaque compute interfaces and `LabSparseExecution` separate model equations
from execution. CUDA types live only in `src/compute`; source boundary checks
cover C/C++/CUDA headers. CPU-only builds do not invoke/link CUDA. All authoritative
project state remains C17/host-owned; device arrays are disposable derived state.
Future Metal Compute remains possible but is not implemented. The existing Metal
renderer/macOS architecture is retained; native Mac validation was not performed.

CPU is default and scientific reference. Explicit CUDA errors if unavailable,
unsupported, cancelled or unconverged; no silent fallback. AUTO uses conservative
GB10-only thresholds: 50k structural DOFs and 32³ 3D CFD cells. Thermal, 2D CFD,
small cases and unknown devices remain CPU in AUTO. All precision is FP64;
there is no mixed-precision scientific path. CUDA disables implicit FMA contraction.

Contexts own streams, timing/reduction scratch and child allocations. CSR is an
immutable snapshot. Buffers have checked sizes, explicit ownership, allocation
limits, peak counters and cleanup on errors. Repeated linear solves reuse CSR and
PCG workspace; CFD retains fields across timesteps. There is no global allocator
or GPU scheduler. Independent verification candidates execute sequentially.

## CUDA primitives / sparse math / iterative solver

Project-owned fill/copy/scale/AXPY, deterministic dot/reductions and row-wise CSR
SpMV feed Jacobi PCG. CPU retains its existing CG/IC(0). Both use the same CSR,
fixed-DOF semantics and recomputed true residual before acceptance. Unconverged or
cancelled candidates do not overwrite output. CUDA cancellation is checked between
PCG iterations; host/session timeouts use the same callback. No cuBLAS/cuSPARSE,
Thrust or external solver is linked.

## CFD GPU

3D fields remain resident: shared MAC momentum/advection/diffusion equations,
axis-ordered boundaries, divergence/RHS, pressure PCG/correction, scalar thermal
transport and diagnostics execute on CUDA. Shared pointwise C equations avoid a
second physical model. Pressure uses shared CSR; no incompatible sparse subsystem
or alternative pressure scheme was introduced. 2D accelerates pressure only.

Small scalar diagnostics cross the host boundary; field uploads do not occur
between resident steps. Probe/export performs one cached readback after a change.
GPU representations derive from frozen grid/BC/material/scheme definitions and
cannot survive incompatible model edits unnoticed. GPU selection after the first
step is rejected. Scientific field/result schemas remain backend-neutral.

CPU/CUDA canonical validation retains Couette, Poiseuille, cavity, obstacles,
periodic/minmod transport, 3D duct and thermal channel. The refined square-duct RMS
error is .00143258916; heated-channel outlet error at n=8 is 6.11e-9 K, with
3.02e-14 J energy residual and zero mass imbalance. No analytic tolerance changed.

## Structural GPU

T4/T10 meshing, constitutive equations, numerical assembly and recovery remain
shared CPU code. Static CG and modal inverse solves use CUDA on request. Profiling
shows assembly/recovery are small compared with linear solve; GPU assembly is
**not implemented by design**, not claimed as a GPU element formulation.

Canonical T10 finest cantilever error remains **0.1133364%**; refined modal error
**0.1832753%**. Patch, tension, gravity, pressure/reactions and thermoelastic tests
retain their original assertions. CPU/GPU displacement relative L2 differences
on the benchmark meshes are at most 7.052e-12. CPU IC(0)/CUDA Jacobi differences
are explicit in provenance and performance reporting.

## Thermal FEM GPU

Steady and transient T4/T10 matrices use resident CUDA PCG, including existing
convection, source and fixed-temperature assembly. CPU mass/RHS/reaction work is
retained. The same matrix/workspace is reused over fixed-dt transient steps.
Canonical T4/T10 linear-gradient maximum errors are 6.39e-10/4.47e-9 K. Spatial
thermoelastic mapping passes without changing field interpretation.

A 775-node, 20-step case loses to CPU (0.262×). A 19,941-node, 100-step case gains
**2.43×** end-to-end; temperature relative L2 delta 1.1602e-9, energy delta
5.5262e-6 J. AUTO stays CPU until more thermal shapes/step counts establish a
safe general selection rule; explicit CUDA supports the measured larger case.

## CPU-retained domains

Electronics: 2k-node sparse DC solve about .60 ms. Mechanics: 500-body contact
solver about 4.2 ms with much smaller broad/narrow phases. Fluid networks:
500-component solve about 11 ms. Lumped thermal remains CPU. Dispatch/transfer
costs, branching and expected project scale do not justify new GPU implementations
here. This phase adds execution backends, not new physics domains.

## Numerical equivalence / conservation / repeatability

GPU_VALIDATION.md defines explicit field and engineering tolerances. Canonical
analytic validation and backend equivalence are separate gates. Largest 128³
case passed velocity/pressure/temperature thresholds; across all measured grids,
max deltas were 3.081e-11 m/s, 1.92e-9 Pa and 6.841e-10 K. Max divergence was
3.53e-9 /s. Closed-cavity mass imbalance was zero; final-step energy residuals
were below 8.88e-14 J. Structural equilibrium and thermal balance assertions pass.

All three repeated CUDA full-field fingerprints matched at each 32³–128³ size.
No unordered atomic assembly is used. This observed repeatability is not a general
bitwise cross-platform guarantee.

`NumericalEvidence.backend_equivalence` stores measured thresholds/count/deltas,
not a probability. Normal solves leave it unmeasured. Optional checksummed
`equivalence.bin` persists explicit comparisons. GPU and CPU refinement share the
same evidence rules; the deliberately short cavity refinement remains DIVERGING/
FAIR on both. A developed three-grid duct gives matching observed order
1.897445263, Richardson .07368489713 m/s and GCI .0003043080893 m/s. Direct
50-step paired duct/channel tests compare all fields; the heated channel maximum
velocity/pressure/temperature deltas are 9.28e-15/9.65e-13/1.71e-13 in SI, mass
imbalance 2.22e-16 kg/s and energy residual 5.65e-12 J. The public T10 Agent
workflow also checks criterion, observed order,
Richardson and GCI consistency. No failed comparison is silently relabelled CPU.

## Strong multiphysics coupling

The existing relaxed/Aitken macro-step contract now has a CFD/lumped-solid runtime
entry point. CUDA checkpoints remain device-local. Both domains roll back on
failed coupling; only converged trials publish. A 20-step CPU/CUDA test produced
386.828627252 K, 60 total coupling iterations, residual 1.47e-16 and transfer
balance 7.11e-14 J on both. Forced nonconvergence preserves both starting states.
This remains bounded partitioned coupling, not spatial conjugate heat transfer.

## UI / CLI / Engineering API

Existing structural/spatial-heat and CFD controls expose CPU/CUDA/AUTO, actual
backend and FP64 status. Numerical Quality displays the backend. Themes, fonts,
icons, maps and scientific result semantics are unchanged. Native tests exercise
the selector and verify actual result backend.

Four API v1 discovery/control tools were added; supported solve calls accept an
optional compute enum. Session preference is permission-checked runtime state;
project revision/undo is unaffected. Public stdio tests discover, draft/edit,
solve CPU/GPU, store provenance, refine, compare evidence and discard. Agents do
not manipulate buffers, CUDA details or kernels. No provider/model is required.

## Persistence / cache

Document version remains **8**, with prior migrations unchanged. No availability-
specific GPU ID enters a project. Existing FEM/CFD/thermal scientific field
encodings are retained. `LABCMP01` (352 bytes) adds optional portable execution
provenance tied to mesh/grid/definition identity; `LABEQV01` (80 bytes) adds
optional measured equivalence. Both use explicit little-endian encoding and
checksums. Missing old provenance is UNKNOWN. Geometry/material/BC/numerical
changes create fresh solver snapshots; stale frozen-result checks remain active.

## Performance / memory

Medians of three warm release runs, including initialization and readback:

| Case | CPU s | CUDA s | End-to-end speedup |
| --- | ---: | ---: | ---: |
| CFD 32³, five steps | .345432 | .098454 | 3.51× |
| CFD 64³, five steps | 5.66199 | .784767 | 7.21× |
| CFD 96³, five steps | 28.8151 | 4.27873 | 6.73× |
| CFD 128³, five steps | 93.4159 | 14.6419 | 6.38× |
| T10 8,505 DOFs | .889237 | .337317 | 2.64× |
| T10 59,823 DOFs | 17.0894 | 2.85952 | 5.98× |
| T10 94,503 DOFs | 28.0245 | 5.23600 | 5.35× |
| Thermal 19,941 nodes, 100 steps | 1.5636 | .64478 | 2.43× |

GPU_PERFORMANCE.md records stage/device intervals, initialization/transfer costs,
precision, tolerances, preconditioners, deltas and primitive measurements. No
kernel-only timing is reported as application speedup. Largest owned device memory
773,569,224 bytes; repeated benchmark peak host RSS 1,288,648 KiB. Memory remains
well below the detected shared-memory capacity. Explicit allocation/copy beat
managed variants in the bounded 64 MiB AXPY experiment; this is not a universal
managed-memory claim.

## Errors / failure testing / device validation

Structured unavailable, allocation, kernel, unsupported, cancellation,
nonconvergence and singular statuses propagate through solver/API boundaries.
Launch and asynchronous errors are checked at synchronization boundaries. A test-
only invalid block-size launch verifies error mapping and subsequent context use.
No intentional out-of-bounds device access is needed to test that contract.

CPU allocation fault injection: 11 failures; CUDA host/snapshot allocation
injection: 8 failures. Configured device limits exercise partial device allocation
rollback. Tests cover fixed DOFs, invalid ownership/sizes, cancellation, unchanged
failed iterates, invalid/stale backend replacement and coupling rollback. Every
single-byte mutation of 352-byte provenance and 80-byte equivalence is rejected.

Compute Sanitizer memcheck, racecheck, initcheck and synccheck report zero errors
(and racecheck zero hazards/warnings) on bounded primitive and integrated tests.
A separate `memcheck --leak-check full` integrated run reported zero leaked bytes.
CPU ASan/UBSan is tracked separately; it does not validate device kernels.

## Regression and sanitizers

All Phase 1–11 regression gates pass. The final Linux matrix contains **73 passing
gates**: three build/core modes, ten public API/provider workflows per mode,
32 native workspace runs, and eight portability/vendor/generated-source checks.
The default core target has **53 distinct C suite executables**. The new coupling
and final metadata hardening checks also ran separately under ASan/UBSan after
their final changes. No sanitizer diagnostic or suppression was accepted.

Core suite wall times: release 347.826 s, debug 1436.838 s, combined ASan/UBSan
4522.051 s. Native coverage: eight workspaces in release Dark/Light, debug Dark
and sanitizer Dark. This preserves typography, icons, themes and manual workflows.

The **23-gate canonical CUDA matrix** and **18-gate final hardening matrix** passed.
Native CUDA acceptance passed 31 structural and 21 fluid checks in each of Dark
and Light themes; CUDA debug execution also passed. Compute Sanitizer memcheck,
racecheck, initcheck and synccheck reported zero errors; racecheck reported zero
hazards/warnings. Additional full device leak checking reported zero bytes leaked
in zero allocations. Invalid-launch mapping and cancellation/rollback tests passed.
A fresh CPU-only build with CUDA_HOME and NVCC deliberately unavailable also passed.

Machine-readable gate ledgers and raw logs are retained under ignored build state:
`build/phase12-validation.json`, `build/phase12-cuda-validation.json`,
`build/phase12-cuda-hardening-validation.json`, and `build/phase12-profile/`.
The repeatable procedures and numerical tolerances are tracked in GPU_VALIDATION.md.

## Dependencies

Only optional NVIDIA CUDA runtime/toolchain was added (`libcudart.so.13`, with
the CUDA/C++ boundary linking the host `libstdc++.so.6`/`libgcc_s.so.1`). No production scientific
framework, BLAS/sparse library, GPU scheduling framework, model or AI dependency.
Profiler/checker programs are development-only. CPU/macOS builds remain CUDA-free.

## Git / preservation

Starting main: `a5954f187875b0b22278c183a233080104bb4e3e`.
Three coherent milestones: `488bb84` (profiling/portable primitives), `b1ba4f8`
(resident CFD, sparse FEM integration, API/UI/evidence), and the completion commit
containing this report (hardening, repeated benchmarks and final validation).
Resolve that final hash with
`git log -1 --format=%H -- docs/PHASE12_GPU_COMPUTE_REPORT.md`; the completion
terminal summary prints its full SHA. Final branch is main and the working tree
is clean after that commit. All project work remained under /data/lab; /data/ai and /data/monitoring were not modified. No model downloads,
new repository, branch, Mac transfer or native Mac validation occurred.

## Limitations

- CUDA device 0 only; tested hardware is GB10. Unknown hardware AUTO remains CPU.
- CUDA Jacobi can require more iterations than CPU IC(0); no GPU IC(0) claim.
- FEM assembly/recovery and 2D CFD momentum/scalar remain CPU.
- Thermal RHS/result transfers remain per solve; no fully resident heat FEM loop.
- Small workloads lose to launch/setup costs. No universal crossover is claimed.
- Events include dispatch gaps; counters exclude driver/context allocations.
- CPU cancellation is limited by existing reference solver boundaries.
- No GPU scientific validity beyond the underlying validated models/grids/regimes.
- No Metal Compute, multi-GPU, GPU electronics/contacts, turbulence or new domain.

## Next recommendation

The planned next phase is **CODEBASE SIMPLIFICATION / MAINTAINABILITY**, before
adding advanced physical fidelity. It was not started during Phase 12.
