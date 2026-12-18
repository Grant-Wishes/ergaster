# Phase 17 — Structural solver hardening and AutoDesign readiness

Development host: NVIDIA DGX Spark, NVIDIA GB10, compute capability 12.1,
CUDA driver/runtime API 13000, toolkit/nvcc 13.0.88, driver package 580.178.04.
CPU C17 reference and optional CUDA FP64 remain separate execution backends.
Start revision: **80da8b4**, clean `main`. The source, triage report, AutoDesign
client and current numerical/architecture documents were inspected before edits.
No Beam/Shell, physics, CFD model or UI redesign was introduced.

## Baseline and reproducible workloads

`tests/fixtures/structural_solver_cases.json` and
`tools/bench_structural_solver.py` reconstruct the same representative workloads
through Engineering API v2. No transferred candidate projects are required.
Dimensions below are millimetres. All use a 250 mm sweep, E=69 GPa, nu=0.33,
rho=2700 kg/m³, alpha=23.6e-6/K, temperature/reference 293.15 K, fixed xyz at
x=0, and a 1000 N total end-selection force in −Z or −Y. Static F3 is T10 with
requested h=20 mm; modal F2 requests h=30 mm and three modes. Static tolerance
remains **1e-8**. The benchmark cap is 40,000, not millions of iterations.

| Case | W | H | tw | tf | Mass g | F3 DOFs | Tetrahedra | nnz | Min quality |
|---|---:|---:|---:|---:|---:|---:|---:|---:|---:|
| A baseline | 40 | 30 | 3 | 3 | 259.200 | 6,480 | 1,248 | 480,816 | 0.17623 |
| B optimized-like | 51.8963 | 59.7784 | 1.41402 | 1.6367 | 222.53113 | 23,328 | 4,992 | 1,836,000 | 0.068881 |
| C thin surrogate | 25 | 51.4 | 1.4 | 1.4 | 139.104 | 23,328 | 4,992 | 1,836,000 | 0.052437 |

B/C have 864 constrained DOFs. B F2 modal has 4,560 DOFs, 864 tetrahedra and
335,088 nonzeros. Meshes are identical between old/new comparisons. Baseline
measurements come from the accepted triage at 80da8b4; slow CPU paths were not
rerun merely to reproduce known costs.

| Accepted baseline | CPU | CUDA | Iterations / status |
|---|---:|---:|---|
| A vertical+lateral candidate | 4.2789 s | 1.74194 s | both converged |
| B vertical+lateral candidate | 191.2005 s | 15.8883 s | both converged |
| B vertical | 95.8817 s | 7.9072 s | CPU IC0 22,744; CUDA Jacobi 40,716 |
| C vertical | not repeated | 7.9912 s | 40,621, converged |
| C lateral | not repeated | 19.21004 s | **failed**, 100,000, residual 3.85046e-8 |
| B F2 modal | not repeated | 112.47794 s | 869,871 total inner iterations |

## Matrix scaling and conditioning diagnostics

The robust factor uses D^−1/2 K D^−1/2 with a unit input diagonal; permutation
and scale are reversed when applying its inverse. **Only the preconditioner is
scaled/shifted.** Physical K, RHS, displacement and stopping norm are unchanged.
Scalar Jacobi already gives equivalent diagonal scaling at the Krylov level;
scaling alone is not claimed to cure thin-wall bending conditioning.

B's unconstrained diagonal spans 3.0910754e9–1.30643089e11 (ratio 42.2646);
C spans 1.69647723e9–1.13471165e11 (ratio 66.8863). These ratios are not condition
numbers. Unit-diagonal factor input normalizes coefficient dropping and pivots;
it does not prove a well-conditioned physical operator. Results expose diagonal,
scale/pivot ranges, factor entries, bandwidth, constraints, nnz and mesh quality.
Invalid physical diagonals and missing rigid-mode constraints reject the model
before numerical recovery.

## Preconditioners and reordering

Policies: scalar Jacobi (0), robust shifted IC(0) (1), nodal 3×3 block Jacobi (2),
threshold incomplete LDLᵀ (3), AUTO (4). AUTO uses the threshold factor from
1,000 DOFs and blocks below that size.

- Scalar Jacobi remains an independent reference.
- Block Jacobi uses scaled Cholesky of each free nodal principal block, FP64 CPU
  and CUDA applications, and singular-block checks. B needed about 40,494 versus
  40,716 old Jacobi iterations; C lateral still failed at 100,000 near 1.85e-8.
  It is useful infrastructure but **not the thin-wall solution**.
- IC(0) validates pivots and tries relative shifts 0, 1e-4, 1e-3, 1e-2, 0.1.
  The original strict unshifted routine remains a reference. Exhausted IC pivots
  can proceed to the stronger strategy; allocation failure is never concealed.
- The production stronger factor is project-owned threshold incomplete LDLᵀ,
  drop=1e-4 on equilibrated coefficients, initial relative shift=.001, bounded
  decade pivot retries, at most min(256×DOFs, 8 million) lower entries. No exact
  sparse direct factorization or external library is present.
- Deterministic reverse Cuthill–McKee reduces B/C bandwidth 20,411→3,074.
  RCM alone made IC0 break down. With threshold fill, B factor storage fell from
  5.34 million to 2.30 million entries and setup from 6.34 to 0.58 s in ablations.
  It is enabled for this measured stronger factor, not attached to every solve.
- A graph-square fill experiment was larger/slower; a near-exact tiny-drop
  experiment exhausted a 32-million-entry exploratory cap. Neither was retained.

Production B factor: 2,304,780 entries; C: 2,465,601. The factor owns sequential
scratch, allocates nothing during application, and releases setup column links.
Storage exhaustion may fall back to blocks. A stagnated/capped AUTO/robust solve
permits one bounded factor retry, recorded explicitly. Invalid physical curvature,
cancellation and allocation failures are not relabeled as success.

## PCG robustness

Both paths require the physical free-row norm
`||b−Kx||₂ / max(||b_free||₂,1e-20) <= tolerance`. True residual multiplication
recovers product rounding through explicit FMA plus compensated summation.
Compensated addition alone left C lateral near 4e-8 even after a much better
factor; recovering product error allowed the existing 1e-8 criterion to be met.
This changes the reliability of evaluating the same criterion, not its tolerance.

Periodic true checks occur every 2,048 iterations and at acceptance/cap. Drift
above 10% of the true norm or false recursive convergence replaces the residual
and restarts the direction. No 5% best-residual progress over 8,192 iterations
returns STAGNATED. Finite state, curvature, divergence, iteration cap and
cancellation have explicit outcomes. Failed candidates remain unpublished.
Tests exercise cancellation, early stagnation, invalid factors, nonzero initial
guesses and precise cancellation sums. Unrelated designs are not warm-started.

## Numerical evidence, API and compact UI

`structural.solve` and `structural.result.summary` expose one grouped `solver`
object; verification levels retain the same evidence. It contains requested and
actual policy, original IC attempts/shift, final factor statistics, scaling/RCM,
true residual/check/replacement counts, outcomes, bounded fallback chain and reuse.
`structural.mode.list` reports each eigenpair and its iteration/residual evidence.
Existing `structural.study.set` configures the five policies through Command Core;
no extra per-scalar tool family or API compatibility layer was introduced.
The normal structural result line shows actual backend, iterations and residual.
Phase 16.1 renderer, quantities, workflow separation and Agent review remain intact.

## Multiple RHS and lifetime

A session-owned `LabStructuralWorkspace` retains assembled stiffness, thermal
force/mass data, scaling, factor and CUDA representation. It supports sequential
RHS solves; it is not shared concurrently by workers. Coordinates/connectivity,
order, material/density/thermal properties and spatial temperature enter assembly
identity. Constraint mask/backend/policy separately invalidate solver state.
Changing just vertical/lateral load retains the matrix and preconditioner.

Tests change RHS, modulus, constraints and geometry, cancel a solve, inject
allocation failures into reused workspaces, and retry after invalid selections.
Previously published fields remain immutable. Failure resets derived workspace.
Modal analysis retains K/M and all invariant factor/device data within its solve.
Compute context counters are cumulative across reused RHS; stage wall timings
are per result. Repeated setup time in evidence describes the retained factor,
not a second setup charge.

## AUTO backend and CUDA

The former structural threshold was only 50,000 DOFs. On measured GB10, T10 with
robust/AUTO policy now selects CUDA at ≥10,000 DOFs (≥3,000 for repeated modal inverses) and ≥60 nnz/row; other
structural paths retain the old threshold. Unknown devices remain conservative.
B/C F3 and B F2 modal select CUDA; A F3 and tiny screening systems remain CPU. Explicit
CPU/CUDA overrides remain. No geometry ID or learned optimization label enters
selection. No runtime-history scheduler was needed.

The selected path is a **CPU-factor/CUDA-Krylov hybrid**, not GPU IC: CSR and
Krylov buffers stay resident; residual and preconditioned correction cross the
boundary each iteration. A bounded borrowed callback isolates this in the compute
backend. Nodal blocks stay on device. B vertical transfers about 169 MB up and
147 MB down over the solve; this cost is included in wall time. No cuSPARSE,
cuSOLVER, cuBLAS or additional production dependency was added. Event intervals
include host-dependent gaps and must not be described as active kernel time.

## Static acceptance and stage breakdown

Timing is release API wall time for configuring and solving the two load cases,
including mesh/assembly, factor setup, transfers, iteration, recovery and result
serialization. Initial worker launch/base-project bootstrap and backend discovery
are amortized outside the pair, as in the triage; parameter/discovery timings are
retained separately in raw records. The smoke wall time includes its bootstrap.
Final measurements use an excluded warmup and three repetitions after validation
jobs finish; medians and ranges are reported. No kernel-only speedup is claimed.

Final release medians, three repetitions per backend after an excluded warmup:

| Case | CPU pair s (range) | CUDA pair s (range) | CUDA first-use pair incl. discovery s | Warm-worker CPU/CUDA speedup |
|---|---:|---:|---:|---:|
| A | .5293 (.5290–.5510) | .3591 (.3575–.3741) | .6037 | 1.47× |
| B | 9.2700 (9.2509–9.4333) | 5.0337 (5.0211–5.2257) | 5.2809 | 1.84× |
| C | 9.9544 (9.9038–9.9890) | 5.7432 (5.5268–5.7685) | 5.9875 | 1.73× |

Explicit CUDA discovery costs about .24 s per fresh worker and occurs before the
pair timer; it is shown rather than hidden. AUTO discovery occurs inside the first
solve if needed. Consequently the final AUTO measurements were **A CPU .5437 s,
B CUDA 5.4688 s, C CUDA 6.0106 s**. A's initialized CUDA worker is faster, but its
first-use total loses to CPU; the conservative small-system AUTO choice reflects
that cost. Explicit CUDA remains useful for repeated small work. A runtime-history
policy could refine this later, but was not added here.

Compared with triage, B is 20.6× faster on CPU and 3.16× faster on an initialized
CUDA worker (2.91× using the measured AUTO first-use pair). This is complete pair
work, including factor/setup, not kernel-only timing. C lateral passes without
changing geometry, constraints, loads or tolerance.

| Case | CPU iterations vertical/lateral | CUDA iterations vertical/lateral | CUDA true residuals | Second load reuse |
|---|---:|---:|---|---|
| A | 125 / 125 | 125 / 125 | 8.11e-9 / 6.21e-9 | matrix + factor + device |
| B | 784 / 786 | 784 / 776 | 9.31e-9 / 9.89e-9 | matrix + factor + device |
| C | 786 / 791 | 786 / 791 | 4.54e-9 / 9.16e-9 | matrix + factor + device |

Stage medians for initialized CUDA workers, seconds. Linear includes first factor
setup/context and transfers; the factor column is a subset, not added again.
Assembly includes sparse pattern, element assembly and boundary/RHS work; the
reused lateral case only rebuilds the RHS/boundary work.

| Case/load | Mesh | Assembly/RHS | Linear incl. first setup | Recovery | Factor setup subset |
|---|---:|---:|---:|---:|---:|
| A vertical | .00086 | .02298 | .23117 | .00222 | .12987 |
| A lateral | .00085 | .00062 | .09683 | .00222 | reused |
| B vertical | .00331 | .09223 | 2.76627 | .00868 | .59038 |
| B lateral | .00305 | .00247 | 2.14751 | .00870 | reused |
| C vertical | .00331 | .09287 | 3.14732 | .00866 | .70406 |
| C lateral | .00306 | .00239 | 2.47585 | .00867 | reused |

CPU linear stages are A .3193/.1811, B 4.8401/4.3080, C 5.2367/4.6008 s;
first factor setups .1391/.5878/.7022 s. CAD parameter edits are below .001 s.
Assembly/recovery remain small. Stage medians need not sum to a median total;
API, allocation/snapshot and serialization overhead is not hidden in a fake stage.

Peak observed per-process RSS (CPU/CUDA): A 28.07/136.18 MiB,
B 84.85/202.83 MiB, C 88.54/206.60 MiB. B/C owned device peak is 23,737,000 bytes
(22.64 MiB); do not add it to RSS as if necessarily separate physical memory on
GB10. Factor storage is included in host memory. No memory-pressure failure occurred.
Maximum B/C/A CPU–CUDA relative engineering-metric differences across repeats:
displacement 7.48e-11, stress 7.32e-11, strain energy 1.51e-10. Equilibrium residuals
are below 2.30e-9. These metric comparisons complement the canonical equivalence
suite; they are not claimed as new full-field mesh verification.

Raw records: `build/phase17/final-cpu/results.json`, `final-cuda/results.json`,
`final-auto/results.json`, `final-summary.json`; fixed source fixtures/scripts are
tracked, while local reconstructed projects and large fields remain ignored.

## Modal solver

The old algorithm used independent inverse iterations with expensive tight inner
solves. The new block inverse subspace iteration carries requested+3 vectors
(maximum 15), two-pass mass orthogonalization, and project-owned small symmetric
Jacobi Rayleigh–Ritz extraction. Inner tolerance is
`max(study_tolerance,min(1e-3,.05*Ritz_residual))`; final eigenpair residual remains
below 1e-6 and mass orthogonality below 1e-8. No unconverged modes are returned.
T10 consistent mass and T4 lumped reference mass remain unchanged.

B F2 final median: **3.4625 s** (3.4518–3.4691), **7,476 inner iterations,
66 inner solves, 11 outer iterations**, versus 112.47794 s / 869,871: 32.5× faster
after discovery, 116.4× fewer inner iterations. First-use explicit CUDA including discovery
is 3.7069 s; the final AUTO run was 3.6871 s. CPU median is 6.3739 s (6.3729–6.5373) / 7,475. GPU modal assembly
is .0256 s, factor setup .0355 s, total eigen stage 3.4342 s, recovery <.00001 s.
Peak modal CPU/CUDA RSS is 22.45/124.89 MiB; device buffers 4,355,992 bytes. New CUDA
frequencies: 865.1830364629, 974.0602262693, 2318.8262495441 Hz. Relative change
from triage is below 4e-11; eigen residuals 9.08e-9, 9.58e-9, 2.82e-7;
orthogonality 2.22e-16. Per-mode evidence includes outer/inner counts; totals
also include the three extra subspace vectors. Stronger preconditioning with the
old scalar algorithm alone gave 8.0631 s / 18,639: both improvements matter.

## AutoDesign integration

AUTO is the default, with explicit CPU/CUDA override and actual per-result
backend/policy evidence. Ergaster owns numerical retries. AutoDesign uses no
IC error-string fallback. Cache keys include solver generation and backend;
failed solves are not cached as infeasible designs. Numerical failures are
SOLVER_FAILED/TIMEOUT/MODEL_INVALID; successful unassessed results are UNVERIFIED.
Numerically failed evaluations are archived but excluded from optimizer selection.

The hard safety timeout defaults to 180 s per solve, configurable. Solver progress
and stagnation act inside it. The synchronous client does not pretend to stream
or predict convergence. Verification gets a bounded level-based time budget.
Failed modal solves may retain a diagnostic Rayleigh estimate but cannot pass
certification. A missed mesh criterion also prevents certification. Reliability
sampling reports incomplete numerical samples rather than omitting failures and
inflating reliability. T4 cannot certify thin bending designs; search uses coarse
T10, corrected coarse T10, then fine T10/evidence. Promotion is by design quality
and margins, not solve latency.

Concurrency measurements (complete candidates, all passed):

| Batch | GPU slots | Wall seconds |
|---|---:|---:|
| B,C | 1 | 11.9077 |
| B,C | 2 | 6.8741 |
| B,C,B,C | 2 | 13.4170 |
| B,C,B,C | 4 | 8.5292 |

Four is the best tested GB10 default, with override 1/2/4. The hybrid also uses
parallel CPU factor applications; this is throughput evidence, not a claim that
four fully resident GPU solvers always beat one. Each worker owns its model and
workspace. CPU/light tasks can proceed independently of the GPU semaphore.

## Bounded mini-campaign

One fixed 12-design box smoke set (seed 17: A/B/C plus nine bounded Latin
hypercube designs) was executed during integration and **replayed once** after
AUTO calibration. It was not expanded into a search campaign. The initial run
was 16.4951 s; final replay **17.3353 s**, four GPU slots. Each run used twelve F1
evaluations, three F3 promotions (B, C and ranked design 8), one finalist F2 modal
evaluation, and one three-level displacement study: 16 candidate evaluations /
36 structural solves. Across both executions: the same 12 distinct geometries,
32 candidate evaluations / 72 structural solves, 33.83 s measured smoke wall time.

Final replay: **zero solver failures, zero numerical fallbacks**, 41.53 unique
candidates/minute including promotion/evidence. F1 median .2922 s; concurrent
promoted B/C took 6.395/6.593 s. Four independent worker hosts were initialized;
there were no failure restarts or cache hits. Verification held the backend
selected at its first level (CPU) across its entire refinement sequence.

The lightest nominally feasible finalist was C, 139.104 g, true first frequency
462.936755 Hz. Its displacement refinement values were 1.115300, 1.125109,
1.148108 mm at realized maximum edges .0440000, .0378430, .0244775 m. The last
change is 2.00319%, exceeding the unchanged 2% gate; confidence remains FAIR.
**Verified feasible candidates: 0. Best verified mass: none.** Solver readiness
is demonstrated; an optimized or certified 139 g structure is not. Peak stress,
material assumptions and buckling remain separate modeling concerns. No full
campaign or Monte Carlo was run. Records: `build/phase17/mini-final/summary.json`
and its ledger, with the initial run retained under `build/phase17/mini/`.

## Campaign estimate and Beam/Shell decision

Default search requests up to 32×17 + 24×9 = 760 F1 evaluations per family,
plus up to 36 promotions. Three-family calibration adds 27 F2 modal candidates;
verification can test up to nine finalists per family with F2/F3 modes and three
mesh levels. The diagnostic T4 trap adds 416 probes. Robust reoptimization and
40 geometry samples × two reliability checks add further work; 60 analytic
material/load scalings per geometry do not require new FEM solves.

Using the measured box throughput, allow **10–25 minutes for box nominal search,
promotion and evidence**, rather than extrapolating the 16-second smoke as a
universal rate. I-beam and channel are **20–60 minutes each**, unmeasured open-section
engineering estimates with 2–4× contingency. Full current three-family workflow,
including trap, margin reoptimization and evidence, is approximately **1–3 hours**;
reserve **up to 4 hours** for difficult refinements/timeouts. Dominance skips and
cache hits can shorten it. These are planning ranges, not measured campaigns.
A full run might find no verified candidate; solver speed does not guarantee one.

Decision **B: solver robustness is now adequate, but Beam/Shell is the highest-value
next major capability** for thin structures. C span/wall≈179, poor tetra quality
and rapid refinement growth remain. The bounded factor has an 8-million-entry
cap and a simple quadratic scan during setup, so it is not a universal large-solid
scaling solution. Solids are useful for final/local details; shell models suit
thin walls and beam models suit global slender response when their assumptions
hold. A full DGX AutoDesign experiment is now reasonable with strict evidence
gates, before or alongside planning that future capability. Neither was started.

## Scientific regression, failure testing and formats

Canonical T10 finest displacement error remains **0.113336413%** and first-mode
error **0.18327528%**. Existing physical tolerances, CPU/CUDA equivalence limits,
linear/nonlinear/thermal equations and equilibrium checks were not relaxed.
General nonlinear MINRES/GMRES tangent policy is not replaced by SPD PCG.
Thermal/shared SPD users receive reliable residual/cancellation checks, not an
unmeasured structural factor policy.

Failure tests cover scaling/reordering/factor allocation, storage cap, block/hybrid
buffers, repeated RHS, cancelled publication, workspace invalidation, modal
workspace, malformed result/evidence, and cleanup. GPU validation is separate
from host ASan/UBSan. Linux GCC warnings in transferred UI code were fixed with
statement separation and appropriately sized labels, preserving Phase 16.1
quantity formatting, field renderer, workflow and diff-first review.

Project **LAB11** and Engineering API **v2** remain current. Structural solver
version is 3, structural result framing **LAB_FEM_RESULT 5 / LABFEM04**, verification
framing **LABVER02**. Portable explicit fields include SPD evidence/mode counts;
old incompatible result versions are safely rejected. No migrations or new
compatibility layer. AutoDesign result-cache keys include solver generation; mesh cache identity remains mesher/order/geometry based because the mesh formulation did not change.

| Validation | Result | Evidence / elapsed time |
|---|---|---|
| CPU release, full core | PASS | 298.4 s, `build/phase17/full-release-final.log` |
| CPU debug, full core | PASS | 1,144.9 s, `build/phase17/full-debug.log` |
| CPU ASan + UBSan, full core | PASS | 1,003.2 s, `build/phase17/full-sanitize.log` |
| Final changed-path debug/sanitizer checks | PASS | `build/phase17/final-checks/`, includes AutoDesign |
| CPU-only build with unavailable nvcc/CUDA_HOME | PASS | `cuda-free-final.log`; libc/libm linkage, unavailable-CUDA rejection |
| CUDA release/debug, canonical equivalence and API | PASS | `build/phase17/full-cuda.log`, serial API retry noted below |
| Native UI, API v2, Agent workflows, generated records, portability | PASS | completed full-mode run logs |
| CUDA memcheck/racecheck/initcheck/synccheck | PASS | zero errors/hazards, four bounded executables each |
| CUDA explicit leak checks | PASS | SPD/primitives/fault cleanup: zero bytes in zero allocations |

Host sanitizers used Clang 18, `-O1 -fsanitize=address,undefined`, stack-use-after-return
checking and UBSan halt-on-error. CPU release uses `-O2`; debug `-O0 -g3`; project
warnings are errors. CUDA debug uses `-O0 -G -g --fmad=false`. No suppression was
added. Structural fault coverage exercised 420 failed allocations; shared numerical
coverage exercised 513. No device-memory claim relies on host ASan.

The current matrix contains 63 C executables including the newly wired SPD suite,
14 Python workflows, release Dark/Light native acceptance (16 runs), and Dark
native acceptance for debug and sanitizers (eight each). The full long-running
matrix was complemented by final affected-path checks after evidence/selection
changes; this avoids repeating an unchanged multi-minute reference modal solve.
CUDA tests include canonical structural/thermal/CFD equivalence, strong coupling,
refinement, API provenance, CUDA debug, and Dark/Light native structural/fluid.
Four device checkers cover SPD, primitives, domain and SST paths. Explicit
`memcheck --leak-check full` covers SPD, primitives and allocation-failure cleanup.

One parallel validation attempt collided over the shared structural-bracket API
fixture: CUDA debug API's fixture creation failed while the CPU API test held it.
The fixture script and complete CUDA debug API/native checks passed when repeated
serially. The initial failure log is preserved; this was not suppressed or
relabeled as a kernel pass. Existing top-level validation runs modes sequentially;
concurrent separate invocations can share these fixtures.

## Dependencies and Git

Production dependencies added: **NONE**. Existing CUDA runtime/toolkit remains
optional. Existing Clang 18 sanitizer runtime extracted under repository `tmp`
was reused; no package installation, model download or external numerical solver.
All production edits and retained artifacts are in `/data/lab`; `/data/ai` and
`/data/monitoring` were not modified. Boundary exception: early focused AutoDesign
tests briefly created automatically deleted `TemporaryDirectory` fixtures in
`/tmp` before TMPDIR was pinned. The test now explicitly places its fixtures in
`/data/lab/tmp`; no outside fixture remains. Thus strict “all work under /data/lab”
is not claimed for those early transient fixtures.
No Mac transfer/native validation was performed. No branch/history rewrite.

Milestones on main:
- `ff0108f` — SPD robustness, reusable static execution and modal acceleration.
- `03d84e7` — AutoDesign outcomes, resource scheduling and bounded readiness smoke.
- `560cf78` — lifetime/fault coverage and strict certification/failure gates.
- `4b0f7a4` — retained IC breakdown evidence and static/modal AUTO calibration.
- Final validation/report commit: see repository HEAD and final terminal summary.

## Limitations and next recommendation

Threshold factor setup is bounded but not a scalable sparse-direct/multigrid
implementation. Hybrid transfer cost remains. Four slots were measured only on
this GB10 and these workloads. No automatic warm start across changed meshes,
learned runtime scheduler, GPU triangular solve, shell, beam or buckling analysis.
A successful residual test does not resolve thin-wall modeling uncertainty.

Next action may be an explicitly requested full DGX AutoDesign campaign with its
strict current gates. Next major development recommendation is Beam/Shell FEM
with its own validation. Do not interpret this phase as implementing either.

Status: **AUTODESIGN READY FOR FULL DGX CAMPAIGN — YES**, with the existing strict
evidence gates and bounded failure outcomes. This is readiness to run an experiment,
not a claim of a verified optimal design. Beam/Shell decision: **B**.
