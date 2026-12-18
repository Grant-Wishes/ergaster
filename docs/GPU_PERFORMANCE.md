# Phase 12 GPU performance

Measured on NVIDIA GB10 / compute capability 12.1, CUDA 13.0 / driver 580.178.04.
Release `-O2`, FP64, CUDA `--fmad=false`. The CPU reference is serial. CPU uses
IC(0) where configured; CUDA uses Jacobi PCG, with the same matrix, constraints,
true-residual tolerance and iteration ceiling. This is a comparison of available
production execution paths, **not a claim of identical preconditioners**.

After a context warmup, three complete runs were measured serially. This task's
regression jobs were paused during timing and resumed afterward. Unrelated host
services were not modified; these are workstation measurements, not an exclusive
GPU reservation. Medians are reported; no theoretical FLOPS are used.

## Resident 3D CFD

Cubic moving-wall/thermal cavity, five steps of 0.0001 s, first-order upwind,
pressure tolerance 1e-9, maximum 10,000 PCG iterations. Identical definitions and
initial fields on both backends. Initialization includes grid/matrix creation and
upload. Total includes initialization, five steps and final host field refresh.
It excludes traversing the fields to compute the validation comparison, equally
for both paths. The short run is a performance/equivalence case, not steady flow.

| Grid | CPU step s | CUDA step s | CPU total s | CUDA total s | Total speedup | CUDA PCG iterations, last step |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| 32³ | .068596 | .018897 | .345432 | .098454 | 3.51× | 249 |
| 64³ | 1.1274 | .14503 | 5.66199 | .784767 | 7.21× | 527 |
| 96³ | 5.7429 | .80017 | 28.8151 | 4.27873 | 6.73× | 806 |
| 128³ | 18.634 | 2.8367 | 93.4159 | 14.6419 | 6.38× | 1091 |

| Grid | CUDA initialization s | Final readback s | PCG event interval, all steps s | Peak owned device bytes |
| --- | ---: | ---: | ---: | ---: |
| 32³ | .003911 | .0000594 | .091770 | 12,392,136 |
| 64³ | .058104 | .0002261 | .715105 | 97,477,320 |
| 96³ | .189307 | .0006565 | 3.97122 | 327,216,840 |
| 128³ | .457025 | .0015009 | 14.1141 | 773,569,224 |

The event interval includes host dispatch/scalar synchronization gaps, not just
active kernels. Independent medians of stages need not sum to the median total.
At 128³, initialization varied .457–.722 s across trials; total timing includes it.
Peak host RSS for the complete repeated benchmark was 1,288,648 KiB. Driver/context
memory is outside Ergaster's allocation counter. The case uses 2,097,152 cells
and does not intentionally approach system memory exhaustion.

Maximum CPU/CUDA field differences across these runs: velocity sum of component
absolute deltas 3.081e-11 m/s, pressure 1.92e-9 Pa, temperature 6.841e-10 K.
Maximum divergence 3.53e-9 /s. Closed-cavity mass imbalance is zero; final-step
energy residual magnitude at most 8.88e-14 J. Full-field fingerprints were
identical across all three CUDA repeats at every size; general portability still
uses tolerance-based comparisons.

Pressure remains the dominant stage. The shared CSR PCG implementation was kept
instead of adding another pressure discretization. The first pressure-only GPU
prototype took about .324 s/step at 64³; full residency reduced the measured
steady per-step cost to about .145 s, with no whole-field upload between steps.

## Structural T10

Parametric bracket, target sizes .009/.0045/.0028 m, tolerance 1e-9, at most
30,000 iterations. Totals include FEM mesh, assembly, solve and recovery. The
paired runs share evaluated CAD caching; FEM mesh/matrix generation is repeated.
Cached CAD evaluation is a millisecond-scale part of these totals. CUDA assembly
and recovery are not implemented; profiling identifies the linear solve as the
useful target.

| DOFs | CPU total s | CUDA total s | Speedup | Relative displacement L2 delta | Peak owned device bytes |
| --- | ---: | ---: | ---: | ---: | ---: |
| 8,505 | .889237 | .337317 | 2.64× | 5.818e-12 | 8,088,205 |
| 59,823 | 17.0894 | 2.85952 | 5.98× | 7.052e-12 | 61,006,243 |
| 94,503 | 28.0245 | 5.23600 | 5.35× | 3.975e-12 | 96,662,683 |

At 59,823 DOFs, CPU IC(0) took 1,403 iterations and CUDA Jacobi 4,701. GPU
advantage is not achieved by relaxing tolerance. The small 459-DOF cold CUDA case
lost badly (.25–.30 s versus roughly .009 s CPU). The measured crossover is bounded
between those small and 8,505-DOF cases for this shape, not a universal DOF law.
AUTO deliberately waits until 50,000 DOFs on this measured device.

## Thermal FEM and CPU-retained domains

For a 775-node T10 transient, 20 steps: median CPU .012967 s, CUDA .049440 s
(0.262×). Temperature relative L2 delta 1.489e-9 and stored-energy delta 7.81e-7 J.
Matrix and PCG scratch are retained across steps; RHS/solution transfers and small
kernel dispatch dominate this size. Thermal FEM AUTO therefore remains CPU.
At 19,941 T10 temperature nodes and 100 steps, median CPU was 1.5636 s versus
CUDA .64478 s: **2.43×** end-to-end. Relative temperature L2 delta was 1.1602e-9,
energy delta 5.5262e-6 J, maximum residual 9.9411e-11, peak device allocation
7,644,409 bytes. Matrix reuse is effective here. CPU assembly/linear medians were
.1877/1.1515 s; CUDA .1820/.2364 s. The remaining cost is CPU mass/RHS/reaction
work. Explicit CUDA is useful for this case; AUTO remains conservatively CPU
until a broader set of thermal sizes/step counts establishes a reliable rule.

A separate 59,823-DOF stage profile measured CPU assembly/linear/recovery
.2374/16.9384/.02185 s versus CUDA .2377/2.4803/.02228 s. Mesh was about .008 s.
The 64³ five-step stage profile measured CPU momentum/pressure/thermal
.4194/5.0777/.1268 s versus CUDA .00333/.73990/.00370 s. CUDA stage figures are
event intervals; CPU figures are synchronized host stages. These stage profiles
explain the selected acceleration targets; they are separate from median totals.

CPU profiling retained sparse MNA (2,000-node solve about .60 ms), fluid networks
(500 components about 11 ms), and mechanics (500-body contact solver about 4.2 ms)
on CPU. Building those graphs is not a reason to move their small linear solve
to CUDA. Lumped thermal networks also stay CPU. See the pre-implementation baseline
for complete timings and distinctions between construction and solve time.

## Physical memory choices

A development-only 64 MiB two-buffer FP64 AXPY workload (100 updates), four runs
with the first excluded, compared explicit allocation/copies with managed memory.
End-to-end medians: explicit .048999 s, managed .061053 s, managed with prefetch
.061007 s. Device intervals: .037698/.041226/.041272 s respectively. All errors
were 1.12e-14 or smaller. This supports explicit ownership for this workload;
it does not establish that managed memory is always slower on GB10.

Production uses explicit allocations and reusable per-study scratch. It does not
assume discrete PCIe transfers or that unified physical memory makes transfers free.
Primitive AXPY/CSR timings are reported separately from application speedups.

Raw local logs: `build/phase12-profile/repeated-performance.txt`,
`performance.json`, `stage-profile.txt`, `primitives.txt`, `memory-choices.txt`.
Reproduction commands are in GPU_PROFILING.md. No performance assertion is used
to weaken a scientific correctness gate.

## Primitive end-to-end medians

Each row includes context/buffers, input upload, 100 operations, synchronization,
dot reduction and output download. These are microbenchmarks, not application
speedups. First run excluded; three medians. CPU and CUDA errors were below
1e-12 per output element. The separate dot check uses a 1e-8 relative threshold
against the independently accumulated host scalar.

| Operation | Entries | CPU s | CUDA s |
| --- | ---: | ---: | ---: |
| AXPY | 1,003 | .0000843 | .0004358 |
| AXPY | 65,536 | .005369 | .0005980 |
| AXPY | 1,048,576 | .09135 | .004028 |
| AXPY | 8,388,608 | .77827 | .09366 |
| CSR SpMV, tridiagonal | 1,000 | .0002051 | .0006385 |
| CSR SpMV, tridiagonal | 10,000 | .002021 | .0007010 |
| CSR SpMV, tridiagonal | 100,000 | .021384 | .002726 |

Kernel dispatch loses on tiny arrays. A primitive crossover is not a sufficient
reason to move a complete circuit/contact/network solver to GPU. AUTO thresholds
are based on complete domain workloads.
