# Phase 25B report: the structural solve, from iterations to a direct factorization

Phase 25B started from a profile of the AutoDesign Box evaluations on the DGX Spark (GB10, 20 Arm cores, 128 GB unified memory).
At the MITC4 shell certification level (F3), one candidate of case A took about 31 minutes. Almost all of it went into a preconditioner
detour, not into arithmetic. The phase fixes that detour, adds a sparse direct Cholesky of our own, and makes it the AUTO choice of
the structural linear, modal and buckling solves. Every number below was measured on the Spark with `tools/bench_structural_solver.py`
(`run()` with `solve_timeout` lifted where a solve takes longer than its 180 s default), CPU backend unless stated.

## What the profile showed

- **F3 shell, case A: 329,664 DOFs, 27.3 million nonzeros.**
  - The robust threshold LDLᵀ (drop 1e-4) outgrew its fixed cap of 40 million entries (480 MB).
  - AUTO then fell back to nodal block Jacobi, which stagnated for 8192 iterations, about 25 minutes.
  - The nonconvergence retry built a coarse factor (drop 1e-3, shift 0.01) that converged in 2286 iterations.
  - The lateral solve reused that factor: 2218 iterations, 155 s.
  - Cases B and C at F3, and the CUDA backend (Jacobi PCG, more than 5000 iterations in 120 s, 94 % of the GPU time in SpMV), never finished inside the benchmark's 120 s limit.
- **F4 T10 solid, cases A, B and C: 30,240 DOFs.** The threshold LDLᵀ PCG worked, in 300-850 iterations: 7-14 s per candidate on the CPU, 5-8 s on CUDA.

## Changes

1. **Coarse retry before block Jacobi** (`lab_sparse_execution_strategy`).
   - A threshold factor that hits its storage limit is retried with the drop and shift of the nonconvergence retry before AUTO falls back to block Jacobi.
   - On case A that is the factor that converged anyway, so the result is unchanged and the detour is gone.
2. **Factor cap from the memory budget** (`lab_structural_factor_limit`, `run->factor_limit`).
   - The absolute cap is what the structural memory budget leaves after the estimate of the solve, at 24 bytes per entry while the factor is built.
   - The old 40 million stays the floor and 256 entries per DOF the ceiling, so no smaller system changes.
   - The persisted evidence now accepts factors up to 1.5e9 entries and bandwidths up to the 32-bit index.
   - The left-looking scan of the threshold factor starts at each row's first column; its result is bitwise the same.
3. **A sparse direct Cholesky** (`include/lab/cholesky.h`, `src/numerics/cholesky.c`, about 440 lines, no dependency).
   - Nested dissection of the DOF graph, compressed to supervariables (the DOFs of a node with the same pattern). The separators come from breadth-first level structures of a pseudo-peripheral vertex: the smallest level with 30-70 % on either side, thinned.
   - Elimination tree, column structures, fundamental supernodes and relaxed amalgamation (the CHOLMOD rule).
   - An exact count of factor entries and multiply-adds, and the peak memory of the numeric phase, **before** any numeric storage exists. The factor is refused (`LAB_OOM`, `LAB_LIMIT`) when it does not fit.
     - The peak counts what occupies memory: the factor columns stored so far (the factor fills as it is written), plus the live fronts and update matrices. Above 32 MiB, only their lower triangle is touched.
     - Until 30 Nov 2026 it counted the whole factor at once and full squares. On Box B at F3 that gave 74.8 GiB, against a measured process peak of 38.5 GiB, and the factor was refused. The estimate is now 35.8 GiB.
   - Multifrontal numeric factorization of the symmetrically scaled matrix in 64-column panels, with an 8×4 register-tiled trailing update. Independent subtrees run on a thread pool; the large fronts near the root split their trailing update by columns.
   - **Determinism.** Every entry is computed in an order fixed by the elimination order and the panel width, never by the threads, so the factor and every solve are bitwise the same for any thread count. `tests/test_cholesky.c` checks 1, 2, 3, 5 and 8 threads.
4. **AUTO selects the direct factorization** (`LAB_SPD_DIRECT`, `selected` 5).
   - From 1000 DOFs, structural static, modal and buckling solves try the direct factor first, within what the memory budget leaves and 5e13 multiply-adds (about 14 minutes on the GB10; 2e12 until 30 Nov 2026).
   - On the CPU the solve is refined against the physical true residual (the compensated product of PCG): `x += A⁻¹(b − Ax)` until the study tolerance is met or the residual stops halving. No step length is computed, so the solution stays linear in the right-hand side. With a CUDA context, the factor is the exact preconditioner of the device PCG.
   - A refusal or a singular pivot leaves the iterative strategies exactly as before.
   - Requesting policy 3 keeps the iterative path.

## Measurements

| AutoDesign evaluation (CPU) | c472f59 | changes 1-2 | direct (2-4) |
|---|---:|---:|---:|
| A, F3 shell, static solve | 1728 s ¹ | 147 s (726 PCG iterations) | 27.1 s (2 corrections) |
| A, F3 shell, lateral solve | 155 s | 99 s (716) | 1.3 s |
| **A, F3 shell, candidate** | **1884 s ¹** | **246 s** | **28.4 s** |
| A / B / C, F4 T10, candidate | 7.4 / 13.2 / 14.2 s | — | 0.86 / 0.87 / 0.91 s |
| A / B / C, F4 T10, candidate on CUDA (c472f59) | 5.2 / 7.6 / 8.4 s | — | — |
| B, F2 shell (166,464 DOFs), modal, 3 modes | cancelled at 120 s on CUDA | cancelled at 1800 s (policy 3) | 30.1 s ² |
| B, F3 shell (1,279,872 DOFs), candidate | — | cancelled at 1800 s, on the CPU and on CUDA | 418 s ³ |

² With the modal precision-floor rule of the open points below.

³ 30 Nov 2026, with the default memory budget, after the peak estimate and the multiply-add limit changed (see change 3 and change 4).
- The factor: 4.55 billion entries, 2.42e13 multiply-adds in 392 s (62 GFLOPS).
- Memory: an estimate of 35.8 GiB against a limit of 42.5 GiB, and a peak resident of 38.5 GiB for the whole process.
- The solves: two corrections each, true residuals 4.8e-9 and 9.0e-9.
- The "shell" cases are thin-walled boxes meshed with T10 solids. Incomplete-factor PCG does not converge on them in useful time.
- Compact solids above 2e12 multiply-adds now also take the direct factor. No case measured so far is slower that way, but a time model that compares the two paths is still missing.

¹ Measured with an experiment build whose first factor attempt (drop 0) also failed at the cap; past that attempt the path is the one of c472f59.

Case A direct factor:
- 108,800 supervariables, 9835 supernodes, 666 million entries, largest front 10,560;
- 1.22e12 multiply-adds in 23.8 s on 16 threads;
- ordering 0.16 s, symbolic 0.6 s;
- peak resident 7.0 GB, against a budget of about 50 GB;
- true residuals 1.6e-9 and 7.1e-10 for a tolerance of 1e-8.

The F4 factor has 24.7 million entries and is ready in 0.65 s.

Why the separators are this large: the supervariable graph of case A has a breadth-first diameter of only 58, with about 1000 nodes per level.
- A connectivity that thick scales like a solid: about n^(2/3) per separator.
- A separator of about 9000 DOFs is therefore what nested dissection should find here.
- A multilevel separator written from the published ideas of METIS (heavy-edge matching, several refined level cuts on the coarsest graph, greedy then max-gain-first vertex-separator refinement while uncoarsening) was tried on case A and not kept:

  | ordering | entries | multiply-adds | ordering time | candidate |
  |---|---:|---:|---:|---:|
  | level structure (kept) | 666 M | 1.22e12 | 0.16 s | 28.7 s |
  | multilevel | 696 M | 1.36e12 | 3.6 s | 34.8 s |
  | the lighter separator of the two at each cut | 654 M | 1.24e12 | 3.6 s | 32.9 s |

  On regular test grids it was worse than the level structure, and better only on irregular random graphs.

## Validation

- `tests/test_cholesky.c` covers:
  - spring networks with 3 DOFs per node on 3D grids and 6 DOFs per node on 2D grids, irregular random graphs and a dense block;
  - the residual, and the agreement with the skyline LDLᵀ within 1e-9;
  - thread determinism;
  - fixed DOFs;
  - refusal by memory, both at the symbolic stage and at the full estimate, and refusal by multiply-adds;
  - singular and nonpositive systems, disconnected pieces, one DOF and everything fixed.
- It is clean under AddressSanitizer and UndefinedBehaviorSanitizer (macOS).
- The solver targets of `make test` pass on the Spark with the direct path in AUTO: SPD, structural and its failures, T10, reduced structural, failures and compute, shell verification, mode tracking, open sections, thin wall, results, demo hashes, numerical failures, thermal FEM, verification, LDLᵀ, compute.

## Open points

- **Modal tolerance below the attainable residual (resolved).** Case B at F2 (166,464 DOFs) factors in 9.9 s, and every inner solve meets its tolerance in one correction, except the final ones.
  - Those ask for the study tolerance of 1e-8. On this shell the true residual of a double-precision solution stops at 1.42e-8.
  - The iterative path (policy 3, with changes 1-2) does not finish this study at all: it was cancelled at the 1800 s solve limit.
  - Decision: the modal driver accepts an inner direct solve that stops improving below 1e-6, sets warning bit 16384 `INNER_SOLVE_PRECISION_FLOOR`, and leaves the verdict to the eigenpair checks (physical residual 1e-6, orthogonality 1e-8). Static solves are unchanged.
  - Result: Box F2 modal in 30 s, 834.7 / 941.6 / 1243.6 Hz, eigen residuals 3.5e-8 / 3.1e-8 / 9.2e-7, orthogonality 2.2e-16.
- The parallel SpMV is done (3 Dec, below). Still to do: a parallel triangular solve (IC(0) in PCG) for the problems that stay iterative, and the direct factor for thermal FEM.

## x86-64 and the dense kernels (3 Dec 2026)

First runs on x86-64 Linux: an RTX A5000 RunPod container, Xeon Gold 6342, cgroup of 8 CPUs and 46.6 GiB, gcc 13.3, CUDA 13.2. Case B needs `LAB_SOLVE_MEMORY_MB=44000` there, because its direct factor estimate is 35.8 GiB.

- **Before:** the factor ran at about 63 GFLOPS (A) whatever the core count, which is what the GB10 gave with 20 cores. Each 4-column tile of the trailing update streamed the whole 64-column panel from memory.
  - At the root, only about 4.8 of 8 cores were busy, because the panel columns and the extend-add were serial.
- **Changes in `src/numerics/cholesky.c`:**
  - Rows go in blocks of 256 in the trailing update, so a block of the panel stays in cache for every column tile.
  - The panel rows below the diagonal block are independent row chunks, on the pool near the root.
  - The columns of one child's extend-add run on the pool, while the children keep their ascending order.
  - On x86-64 Linux with gcc, the dense kernels are also built for AVX2 and AVX-512 (`target_clones`, picked at load time), with no fused multiply-add on any path.
  - Every entry keeps its operations and their order, so the factor and the solutions are **bitwise unchanged**. Results agree to the last bit with the earlier code on A and B: displacements, stresses, energies and residuals. Only timings differ.

| F3 case, CPU direct (policy 5) | before | after |
|---|---|---|
| A (329,664 DOFs, 1.22e12 multiply-adds): candidate / linear | 76.3 s / 69.6 s | **43.6 s / 36.7 s** (factor 30.9 s, 79 GFLOPS) |
| B (1,279,872 DOFs, 2.42e13 multiply-adds): candidate / linear | 1230 s / 1197 s | **555 s / 520 s** (factor 480 s, 101 GFLOPS) |

- B's peak resident memory is unchanged at 39.7 GB.
- `test_cholesky` passes on the Mac M4 and on the pod, including the thread-determinism cases, whose 60 × 40 × 6 grid has fronts above 256 rows and takes the parallel paths. It is clean under Valgrind DRD on x86-64.
- ThreadSanitizer cannot run in that container: `setarch -R` is not permitted.

### Row-parallel sparse products (3 Dec 2026)

- `lab_sparse_multiply` (compensated) and `lab_sparse_multiply_precise` (error-free products) now go through `lab_sparse_rows`.
  - Above 2^21 nonzeros the rows are split into contiguous ranges of equal nonzeros, one per available CPU, at most 8.
  - Every row is computed by the same code in the same order, so the product is bitwise the same for any thread count.
  - `tests/test_spd.c` checks this on 2.7 M entries with 1, 2, 5 and 8 threads, with and without fixed DOFs.
- Users: PCG, GMRES, transient thermal, Newmark dynamics, the arc-length driver and the CPU compute path.
- Measured on the A5000 pod with 8 CPUs, on a 1.28 M-row banded matrix with 108.8 M entries:
  - compensated product: 560 ms to 73 ms (7.7×);
  - precise product: 450 ms to 70 ms (6.4×).
