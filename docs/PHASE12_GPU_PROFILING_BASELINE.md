# Phase 12 CPU profiling baseline

Measured on the DGX/Linux host from accepted Phase 11 commit
`a5954f187875b0b22278c183a233080104bb4e3e`, with additive timing counters
only. Physics, solver tolerances and preconditioners are unchanged. Release
C17 `-O2`, FP64, serial CPU reference. Three executions of each benchmark
are archived locally under `build/phase12-profile/`. Compilation and diagnostic
probe are excluded. These are workload timings, not theoretical FLOPS.

## Detected hardware and tools

Runtime query (`tools/cuda_environment.cu`): NVIDIA GB10, compute capability
12.1, 48 multiprocessors, driver API/runtime 13000, total device-visible memory
130661134336 bytes; free memory at probe 113052794880 bytes. Integrated,
unified addressing, managed memory, concurrent managed access, pageable
access and host native atomics all report supported. FP32:FP64 throughput
ratio reports 64. This is shared physical memory with explicit logical
host/device ownership still required by the backend.

Installed driver 580.178.04; nvcc 13.0 V13.0.88; compute-sanitizer
2025.3.1.0. nsys and ncu are available. No tool installation or host
reconfiguration. FP64 remains mandatory despite the reported throughput ratio.

## Observed CPU breakdown before CUDA implementation

Representative recorded executions (seconds, not yet a CUDA comparison):

| Workload | Mesh/setup | Assembly | Linear / pressure | Recovery / other |
|---|---:|---:|---:|---:|
| T10 8,505 DOF | .00114 | .0250 | .891 | .00282 |
| T10 59,823 DOF | .00820 | .203 | 17.29 | .0218 |
| T10 94,503 DOF | .0127 | .340 | 30.91 | .0482 |
| Thermal T10 4,131 nodes, 20 steps | .00156 | .0351 | .0354 | .00797 |
| CFD 32³, per step | .00412 setup | — | .0598 | .0145 momentum |
| CFD 64³, per step | .0330 setup | — | 1.082 | .1174 momentum |
| CFD 128², per step | .00107 setup | — | .0747 | .00057 momentum, .00026 thermal |
| CFD 256², per step | .00404 setup | — | .6228 | .00228 momentum, .00108 thermal |

CFD values average five startup projection steps, not converged-flow costs.
64³ total is 1.230 s/step; the difference from the listed stages includes
thermal transport, reductions, diagnostics and copies. These bounds identify
projection as the priority; later end-to-end comparisons must include all
stages. T10 uses IC(0), tolerance 1e-9, 637/1403/1427 iterations respectively.
Thermal uses IC(0), 161 aggregate iterations. Cold mesh generation and matrix
construction are included above, not charged to GPU transfers later.

Mechanics at 500 stacked bodies / 2,000 contacts: broad phase .130 ms,
narrow phase .494 ms, solver 4.171 ms per step; separated bodies .0875/.0553/
.0001 ms. Three-body articulated case solver .0265 ms. Keep mechanics CPU:
small typical models, contact ordering and serial dependency dominate.

Sparse MNA DC at 100/500/1000 nodes: .0314/.1456/.2945 ms; linear stage
.0181/.0783/.1595 ms. Keep sparse MNA CPU; these solve sizes offer little
room to amortize dispatch and transfer. Network 100/500 components takes
.392/11.17 ms, one Newton iteration. Keep networks CPU; do not replace
small nonlinear model execution with kernels for checklist coverage.

Verification repeats the same mesh/assembly/solve pipeline. Its independent
baseline (three levels: 1.953 s, evidence-only evaluation 0.0539 µs) is in
`verification-initial.txt`; repeated serial measurements follow
in `verification-*.txt`. The initial run overlaps circuit model construction,
so use the later serial repeats for performance comparisons.

## Implementation priorities derived from these observations

1. Shared resident FP64 CSR/vector/PCG execution, with explicit convergence.
2. CFD pressure solve and resident structured-field stages; preserve equations.
3. Structural sparse solves; keep symbolic/element assembly and recovery CPU
   initially because their combined cost is below 2% of these T10 runs.
4. Thermal repeated solves with reusable matrix/workspace; tiny thermal cases
   may remain faster on CPU.
5. Verification uses these same execution paths, not a separate GPU model.

No AUTO crossover is assumed from this CPU profile. Establish it using
measured CPU/CUDA end-to-end timings and equivalent tolerances. GPU Jacobi
must be compared both to CPU Jacobi and the production CPU IC(0) baseline;
never imply identical preconditioners if they differ.
