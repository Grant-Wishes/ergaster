# Optional CUDA backend

## Build

CPU-only remains `make`, `make tests`, `make sanitize`; nvcc is not required.
CUDA is explicitly enabled:

```sh
make CUDA=1 -j4
make CUDA=1 test-cuda test-compute-failures
python3 tests/test_compute_agent.py build/cuda/labctl --cuda
python3 tools/validate_cuda.py
```

Default CUDA output is `build/cuda`, separate from `build/release`. Use a separate
BUILD directory when changing compiler flags. Defaults: CUDA_HOME=/usr/local/cuda,
NVCC=$CUDA_HOME/bin/nvcc, CUDA_ARCH=native, CUDA C++17, `-O2 -g --fmad=false`.
`CUDA_ARCH=sm_121` is an explicit example for this host. `native` detects visible
hardware and does not embed PTX; build for the deployment architecture rather
than copying this binary to an unrelated GPU. No SDK download is part of a build.

```sh
make CUDA=1 BUILD=build/cuda-debug \
  CFLAGS='-std=c17 -O0 -g3 -Wall -Wextra -Wpedantic -Werror' \
  NVCCFLAGS='-std=c++17 -O0 -G -g --fmad=false' all test-cuda
```

The optional dependency is NVIDIA CUDA runtime/toolchain. No cuBLAS, cuSPARSE,
Thrust, external solver, or C++ migration is required. CUDA translation units
expose C linkage. macOS uses the existing CPU/Metal-renderer path; **Metal rendering
is independent of numerical compute**. Native macOS validation was not performed.

## Algorithms

The CUDA PCG path operates on the shared deterministic CSR format and Dirichlet
mask. Scalar Jacobi and nodal 3×3 block Jacobi apply on device. Structural robust
factors apply on CPU through a borrowed callback, transferring residual/correction
per iteration while retaining CSR and Krylov buffers. Both CPU/CUDA use the same
factor and physical stopping criterion. This measured hybrid is not GPU IC.
True residual products recover multiplication rounding with explicit FMA and
compensated summation; implicit contraction remains disabled. Periodic residual
replacement, stagnation, curvature and finite checks preserve solver evidence.
Cancellation is checked between iterations. Modal block inverse solves reuse the
same factor, device matrix and buffers. See [strategy](STRUCTURAL_SOLVER_STRATEGY.md).

`src/fluid/cartesian.h` contains shared pointwise 3D discretization equations,
compiled as C for CPU and device functions inside the CUDA boundary. Momentum
and thermal kernels use the same staggered MAC grid, upwind/minmod selection,
central diffusion and projection semantics. Boundary kernels run in axis order.
The pressure matrix is shared CSR, not a different pressure discretization.
GPU numerical FEM assembly is not implemented: measured CPU assembly/recovery is
small compared with the linear solve. There is no GPU-only T10 formulation.

Field arrays, pressure solution/RHS, matrix and scratch remain resident through
3D timesteps. PCG output stays on device in this path. Accepted fields are swapped
only after stability, pressure and finite-state checks. Lazy host refresh supports
existing scientific visualization, probes and storage. 2D accelerates only its
pressure solve and is not selected by AUTO.

## Errors and timing

Synchronous runtime calls, launch errors, stream synchronization and event errors
are checked. Structured statuses distinguish unavailable backend, invalid input,
allocation failure, kernel failure, unsupported operation, nonconvergence,
singularity and cancellation. Explicit CUDA never relabels a CPU fallback as CUDA.
Cleanup APIs return status; resource destruction attempts all owned releases.

CUDA events delimit PCG and CFD stages. Their elapsed interval includes gaps
between dependent host-controlled launches; it is **not** summed active kernel
time. End-to-end benchmark timing separately includes setup, uploads, timesteps,
and final readback. Device counters report allocations owned by Ergaster, not
all driver/context/process memory. Unified physical memory does not erase logical
host/device ownership.

Device discovery currently selects device 0. Multi-GPU scheduling, GPU IC(0),
GPU assembly, persistent cross-study allocation pools, GPU rendering/compute
interop, and Metal Compute are deferred. CPU and CUDA PCG both check cancellation between iterations.

The CUDA binary additionally links the host C++ standard runtime (`libstdc++.so.6`
and `libgcc_s.so.1` on this Linux toolchain) across the isolated CUDA/C++ boundary.
They are not new numerical libraries and CPU-only binaries do not acquire this
CUDA dependency. The installed runtime is `libcudart.so.13`.

Provenance `driver_version` is the CUDA driver API integer returned by
`cudaDriverGetVersion` (13000 on the validated host), not the installed driver
package release. The host environment report separately records 580.178.04.

## Advanced fluid execution

SST-2003m uses the same CUDA CSR/Jacobi pressure solver as the reference MAC
path. Its momentum correction, k/omega transport, closure, wall diagnostics and
thermal transport remain CPU FP64. This is a pressure-only hybrid, not a fully
device-resident RANS solver. AUTO selects it on GB10 for 3D studies of at least
262144 cells, following measured end-to-end crossover. Explicit CUDA also allows
smaller SST studies. Ideal-gas Euler remains CPU-only and rejects explicit CUDA.

`test_sst_cuda` compares 2D and 3D heated cases, all turbulence fields, pressure,
velocity, temperature and continuation against CPU. `tools/validate_cuda.py`
includes this suite in its bounded device memory/race/initialization/sync checks.
No new device kernels or CUDA libraries were introduced for these model paths.

## Beam and shell execution

Beam/shell element equations and assembly are CPU C17. Explicit CUDA uses the existing
FP64 sparse execution and hybrid robust factor application; modal/buckling retain K and
preconditioner/device state across inverse solves. No new CUDA kernel or library is added.
AUTO keeps beam systems on CPU. On detected GB10, static shell systems at least 50,000 DOFs use CUDA;
smaller shells and unknown devices remain CPU. This threshold is based on measured shell
workloads, independently of the T10 CSR-density heuristic. Explicit overrides remain.
`test_reduced_compute` compares CPU/CUDA static fields and modal/buckling factors with
unchanged physical residual checks; compute-sanitizer is separate from host sanitizers.
