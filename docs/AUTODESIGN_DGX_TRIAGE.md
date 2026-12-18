# AutoDesign DGX performance triage

Date: 2026-10-15. This is a bounded diagnostic, not an optimization campaign or a design certification.

## Repository and method

The existing `/data/lab` repository began clean on `main` at `40aa661`. The transferred
`.local/import/autodesign/laboratory-autodesign-handoff.bundle` passed `git bundle verify`;
its history contains that HEAD. `main` was fast-forwarded to
`a9af44c47b01ebe685a6e8b827984c662c12f547`, including Phase 16.1 and AutoDesign.
No second repository or branch was created. Current project files say `LAB 11`;
Engineering API v2 was used throughout. No format changes or migrations were made.

CPU and CUDA release `labctl` were rebuilt from the handoff. The focused
`python3 tests/test_autodesign.py build/release/labctl` passed all six checks,
including real FEM/theory evaluation (also passed against the pre-rebuild binary).
No full regression or optimization campaign was requested or run.

Host: NVIDIA GB10, compute capability 12.1; NVIDIA driver 580.178.04;
CUDA driver/runtime/toolkit API version 13000; nvcc 13.0.88; Linux aarch64.
Both paths use FP64. C compilation is `-O2 -g`, without fast math.
The GPU is integrated/shared-memory; device allocations retain explicit ownership.
Runs were sequential, without competing triage solves. These are short diagnostic
samples, not statistically established throughput benchmarks.

A diagnostic build under `build/autodesign-triage/` links the same production objects
with timestamp-only copies of `structural/solve.c`, `structural/mesh.c`, and
`numerics/sparse.c`. It logs stage boundaries, IC(0) failing pivots, sparse iterations
(every 500), and modal inverse-iteration progress. Numerical expressions and solver
policies are unchanged. **No production scientific solver source was modified.**
Each solve request has a 120 s external deadline; a timed-out host is killed and
reaped, leaving authoritative projects unchanged. One-iteration setup probes are
explicitly distinguished from attempted full solutions. RSS high-water values were
sampled from `/proc/PID/status`; GPU owned-buffer peaks come from result metadata.

Local reproducibility artifacts: `build/autodesign-triage/instrument.py`, `run.py`,
`results.jsonl`, `*.stages`, and `summarize.py`. Projects are reconstructed locally
through the supplied bootstrap and Engineering API; no transferred candidate projects
were sought. Stage times include host/device work and transfers within the solve;
CUDA event intervals alone are not used as candidate times. First session/device
availability setup is reported separately where measured and amortizes over a worker.

## Reconstructed workloads

All cases are straight 250 mm extrusions of a closed rectangular YZ profile along X,
clamped at X=0 in all three translations. The primary solve distributes a total
1000 N in -Z over the X=250 mm end nodes, exactly as AutoDesign does. Lateral
measurements use -Y. Linear static T10, refinement=0, minimum size=1e-7 m,
relative true-residual tolerance=1e-8, initially 40,000 PCG iterations. The diagnostic
100,000-iteration cap changes only the permitted work, not the convergence tolerance.

Material: synthetic handbook-typical aluminium, density 2700 kg/m³, E=69 GPa,
nu=0.33, alpha=23.6e-6 K^-1; uniform/reference temperature 293.15 K. The 276 MPa
nominal yield/1.5 safety-factor allowance belongs to the search, not this linear model.

| Case | W mm | H mm | web tw mm | flange tf mm | mass g | provenance |
|---|---:|---:|---:|---:|---:|---|
| A | 40 | 30 | 3 | 3 | 259.200 | original source/report baseline |
| B | 51.8963 | 59.7784 | 1.41402 | 1.6367 | 222.531 | exact parameter strings in transferred report audit |
| C | 25 | 51.4 | 1.4 | 1.4 | 139.104 | deliberately reconstructed tall/narrow surrogate; not the exact Mac candidate |

The report calls B “verified at F3”; it explicitly says the full evidence gate was
not completed. This triage does not upgrade that claim. C preserves the requested
mass/thickness scale and is a workload, not a demonstrated feasible optimum.

AutoDesign mesh levels are F1=40 mm, F2=30 mm, F3=20 mm, F4=15 mm. These are mesher
controls, **not wall-thickness element sizes**. Cross-section red refinement and
longitudinal sweep layers determine the realized mesh, in discrete jumps.

## Results

### End-to-end static solves

Times are API wall seconds, including CAD reevaluation, FEM generation, matrix work,
linear solution, recovery and serialization. “Candidate” means the two static load
cases used by AutoDesign, summed from separately measured requests; host launch is
amortized. These are not kernel-only timings.

| Case/level | CPU vertical | CUDA vertical | successful vertical speedup | CPU two-load candidate | CUDA two-load candidate | candidate speedup |
|---|---:|---:|---:|---:|---:|---:|
| A F3 | 2.137 | 0.873 | 2.45× | 4.279 | 1.742 | 2.46× |
| B F3 | 95.882 | 7.907 | 12.13× | 191.201 | 15.888 | 12.03× |
| C F3 | full CPU omitted | 7.991 | not available | not tested | **27.201 s attempted; lateral FAIL** | not available |
| A F4 | 35.566 | 4.387 | 8.11× | not tested | not tested | not available |

A/B CPU uses IC(0); CUDA uses Jacobi. A/B successful primary values agree at the
same 1e-8 true-residual tolerance. GPU diagnostic runs permit 100,000 iterations;
CPU A/B stop well below their original 40,000 limit. Raising the cap did not relax
accuracy or change a successful CPU result. Under the **unchanged 40,000 cap**, B/C
CUDA vertical solves fail in 7.83 s; those are not included as successful speedups.

C lateral reaches the **maximum permitted study cap of 100,000** in 19.210 s,
residual 3.85046e-8, and returns `FEM_NONCONVERGENCE`. No result is published.
A longer wall timeout alone cannot fix an iteration-cap termination. No tolerance
was loosened. A full high-fidelity C CPU run was skipped after the GPU-first evidence
and B's roughly 114 s Jacobi attempt showed it would be an expensive diagnostic.
The 0.144 s C CPU setup probe intentionally permitted only one iteration.

### Mesh sizes and engineering results

| Case/level | nodes | tetrahedra | DOFs | CSR nonzeros | minimum quality | vertical displacement mm |
|---|---:|---:|---:|---:|---:|---:|
| A F1 | 360 | 168 | 1,080 | 71,496 | 0.18008 | 1.486850 |
| A F3 | 2,160 | 1,248 | 6,480 | 480,816 | 0.17623 | 1.527910 |
| A F4 | 10,080 | 6,528 | 30,240 | 2,392,416 | 0.12003 | 1.544334 |
| B F1 | 1,200 | 672 | 3,600 | 262,224 | 0.07302 | 0.472440 |
| B F2 (modal) | 1,520 | 864 | 4,560 | 335,088 | 0.08072 | not a static run |
| B F3 | 7,776 | 4,992 | 23,328 | 1,836,000 | 0.06888 | 0.502267 |
| C F1 | 1,200 | 672 | 3,600 | 262,224 | 0.05840 | 1.115300 |
| C F3 | 7,776 | 4,992 | 23,328 | 1,836,000 | 0.05244 | 1.150867 (vertical only) |

B lateral displacement is 0.666212 mm, matching the report's 0.6662 mm; B vertical
matches its 0.5023 mm. The reconstructed geometry is therefore representative of
the transferred workload, not just similar in mass. C remains a surrogate.

### Stage breakdown, seconds

CAD update itself takes 0.00005–0.00008 s in the primary runs and is included in
“mesh.” Parameter edits before the solve are less than 0.001 s. “Pattern” is separate
from numerical element assembly; “BC” includes support validation/load construction.
CUDA init includes derived CSR/device allocation/upload. “PC” is IC(0) factorization
on CPU; CUDA Jacobi has no separate factorization stage.

| Solve | mesh incl. CAD | pattern | assembly | BC | PC | CUDA init | linear / eigen | recovery | total |
|---|---:|---:|---:|---:|---:|---:|---:|---:|---:|
| A F3 CPU | .0009 | .0030 | .0157 | .0006 | .0079 | — | 2.1058 | .0022 | 2.1373 |
| A F3 CUDA | .0009 | .0028 | .0187 | .0006 | — | .0029 | .8434 | .0023 | .8728 |
| B F3 CPU | .0057 | .0241 | .0622 | .0024 | .0334 | — | 95.7414 | .0086 | 95.8817 |
| B F3 CUDA | .0033 | .0126 | .0747 | .0026 | — | .0098 | 7.7912 | .0087 | 7.9072 |
| C F3 CUDA, vertical | .0033 | .0123 | .0742 | .0024 | — | .0090 | 7.8774 | .0087 | 7.9912 |
| A F4 CPU | .0074 | .0275 | .0858 | .0032 | .0436 | — | 35.3830 | .0113 | 35.5663 |
| A F4 CUDA | .0043 | .0164 | .0972 | .0032 | — | .0127 | 4.2367 | .0113 | 4.3868 |
| B F2 CUDA modal | .0006 | .0036 | .0212 | .0004 | — | .0020 | 112.4489 | <.0001 | 112.4779 |

Small unlisted time is allocation, project-definition snapshot, API/cleanup and
instrumentation overhead; rows are not forced to sum by hiding that work. CPU runs
were not affinity-pinned on the 20-core Cortex-X925/Cortex-A725 host; submillisecond
comparisons and small assembly differences should not be interpreted as speedups.

**Dominant measured cause:** sparse iterative convergence, not meshing, CAD or
assembly. B spends 99.85% of CPU solve wall time in PCG; even CUDA spends 98.5%
there. This is already a GPU-suitable hot path. Porting element assembly would save
less than 0.1 s on B, whereas convergence policy determines whether the candidate
finishes at all.

Peak observed process RSS: 166,340 KiB (162.44 MiB, A F4 CUDA); maximum owned device
buffers: 30,676,648 bytes (29.26 MiB). B F3 CPU peaks at 44,772 KiB, B/C CUDA around
157,000 KiB. B/C owned device buffers are 23,550,376 bytes (22.46 MiB).
The rough CPU active-buffer estimate is 27.22 MB for B/C and 35.46 MB for A F4;
RSS includes additional allocator/driver overhead. On integrated memory, do not add
RSS and device allocations as if necessarily disjoint physical memory. No memory
pressure or allocation failure was observed. Very short failed probes finished before
the RSS sampler tick and have “not captured,” not zero memory usage.

A/B F3 CPU/CUDA relative displacement differences are 7.80e-13 and 2.96e-12;
relative maximum-stress differences are 2.31e-11 and 9.17e-12. A F4 displacement
difference is 6.42e-12. Equilibrium residuals for successful primary static runs are
below 2.3e-9. These are engineering-metric comparisons, not a new full-field
backend-certification suite or mesh-convergence claim.


## Preconditioner and convergence findings

There are three distinct observations; they must not be conflated:

1. **IC(0) breakdown is real, but mesh-dependent.** A, B and C fail factorization
   at F1. B and C also fail at F2. B F2 fails at zero-based row 4292/4560:
   incomplete pivot -3.647e8 versus original positive diagonal 6.267e10.
   C F2 fails at row 4339/4560: pivot -5.557e9 versus diagonal 6.082e10.
   B F1 fails at row 3332/3600 (-6.099e8); C F1 at 3379/3600 (-7.258e9).
   These are incomplete-factorization failures, **not proof that the physical
   stiffness matrix is singular**. No condition number was computed.
2. **A successful factorization does not imply a cheap solve.** At F3, B's IC(0)
   succeeds in 0.033 s, but its vertical solve needs 22,744 iterations/95.74 s.
   Its residual initially grows above 30 before eventually converging. C F3's
   IC(0) setup also succeeds; its full CPU solve was deliberately omitted.
   C's setup-only one-iteration run is not a failed engineering solution.
3. **Jacobi works if given enough iterations, but the existing cap is marginal.**
   B CPU Jacobi hits 40,000 iterations at 113.91 s with residual 4.9665e-8,
   above the required 1e-8. CUDA B and C also hit the 40,000 cap. A diagnostic
   cap of 100,000 permits convergence at 40,716 and 40,621 iterations, respectively,
   in about 8 s. Their tolerance, matrices, loads and FP64 precision are unchanged.
   Failed CUDA results were not accepted or counted as speedups.

The core structural solver returns an explicit error on IC(0) breakdown; it has
no automatic fallback. **The external AutoDesign evaluator does have one**, in
`Evaluator._solve`: an IC(0)/nonpositive-pivot error triggers a fresh solve with
`preconditioner=0`. This was exercised using that actual function, not emulated:
B F1 converged in 4.438 s including failed IC(0), 11,609 Jacobi iterations;
C F1 in 4.644 s, 12,096 iterations. The failed setup costs only about 0.016 s.
It does not retry iteration-cap failures or timeouts as a different preconditioner.
The retry regenerates mesh/matrix; that duplication is insignificant in these cases.

CUDA uses Jacobi PCG even when the study requests IC(0); its metadata says so.
There is no CUDA IC(0) implementation and no claim that both backends use the same
preconditioner. Jacobi setup is diagonal extraction during common assembly and
CSR/device initialization, rather than a separate factorization.

## Modal: exactly one solve

Case B, F2=30 mm, T10 consistent mass, three requested modes, explicit CUDA:
864 tetrahedra, 1,520 nodes, 4,560 DOFs, 335,088 stiffness nonzeros.

- Mesh/CAD: 0.0006 s; stiffness + mass patterns: 0.0036 s;
  numeric assembly: 0.0212 s; supports: 0.0004 s; CUDA initialization: 0.0020 s.
- Eigensolver/inner solves: 112.449 s; total API solve/mode-query time: 112.478 s.
- 869,871 accumulated inner PCG iterations; outer visits per mode: 52, 10, 27
  (includes the final convergence check).
- Frequencies: 865.1830, 974.0602, 2318.8262 Hz.
- Eigen residuals: 8.260e-7, 8.347e-7, 9.158e-7; mass orthogonality error 1.11e-15.
- Existing modal criteria were retained: inner tolerance max(study tolerance, 1e-7),
  eigen residual threshold 1e-6. The run completed before the 120 s deadline.

This confirms successful modal execution on one coarse mesh, not frequency mesh
convergence. No second modal solve was run. Inverse iteration repeatedly solves a
poorly conditioned stiffness system and starts each inner solve without a persistent
Krylov space; matrix/device allocations are retained across those inner solves.
The modal cost is numerical iteration, not setup or output recovery. F3 modal cost
is an extrapolation risk, not measured here.

## Thin-wall suitability

C has L/t=178.6, H/t=36.7 and W/t=17.9; B's minimum-wall L/t is about 176.8.
These are natural shell/beam search workloads. A global beam model is useful for
section stiffness/mass and beam modes, provided shear, torsion, shear-centre and
end-restraint assumptions are respected. Shells are more natural for local wall
bending/distortion and eventual plate-buckling assessment. Neither model would by
itself validate clamp stress concentrations or arbitrary three-dimensional joints.
The existing search's slenderness proxy is not a buckling solve.

T10 solids are not intrinsically invalid here: B reproduces the report's displacement,
and successful CPU/CUDA results agree. But they are expensive per useful engineering
quantity for repeated search. The swept mesh uniformly subdivides a skinny ear-clipped
cross-section. Refinement retains its aspect-ratio problem; increasing order adds
mid-edge DOFs without repairing element shape. F3 minimum tetrahedral quality is
0.1762 for A, 0.06888 for B, 0.05244 for C. B/C F3 have four profile subdivisions
along original short corner-bridging edges. Mesh inspection gives minimum corner-edge
lengths 0.5407 mm (B) and 0.4950 mm (C), versus 19.23 mm axial layers: ratios about
36–39. These are corner-edge metrics; adding quadratic mid-edge nodes does not
change element shape. Merely saying “20 mm mesh” hides those slender tetrahedra.

There is no universal mandatory number of T10 elements through thickness. The needed
resolution depends on through-thickness gradients and the quantity being verified.
Thickness refinement should be demonstrated, especially for local stresses; global
deflection convergence alone is insufficient. If nearly isotropic solid cells were
required at t/2≈0.7 mm, approximately volume/h³ gives 150,000 cell-volume equivalents
for C before tetrahedral subdivision, versus 4,992 current tetrahedra. This is an
order-of-magnitude illustration, not a mesher count prediction. Uniform refinement
can make DOF and conditioning costs grow quickly.

**Shell/beam recommendation: YES for a future serious search workflow, with T10
reserved for final/local verification.** The present measurements do not establish
that implementing them must precede a bounded DGX rerun. This interpretation agrees
with the documented use of shells for thin structures in the
[Ansys Element Reference](https://ansyshelp.ansys.com/public/Views/Secured/corp/v251/en/ans_elem/Hlp_E_ShellElements.html).
No shell or beam implementation was attempted.

## Execution policy matters

`tools/autodesign` does not call `compute.backend.set` or pass a compute argument.
New sessions default to CPU. Selecting the CUDA-enabled executable alone therefore
**does not accelerate the current campaign**. The CPU-only executable cannot provide
CUDA at all. A future campaign must explicitly select the backend in every rotated
session, including standalone evidence sessions.

Current structural AUTO uses CUDA on GB10 only at >=50,000 DOFs. Every mesh measured
here is smaller, including A F4 at 30,240 DOFs. Thus AUTO would retain CPU for all
these cases. Moreover, verification AUTO currently resolves to CPU for consistency.
The diagnosis follows the actual dispatch code; an extra 96 s AUTO rerun was not
needed to establish that routing. AUTO was not relabeled as CUDA.

The documented thresholds were conservative measurements on other shapes. Iteration
count and preconditioner difficulty matter as well as DOFs. CUDA availability does
not justify an unmeasured universal threshold change. No AUTO policy was changed.

First explicit CUDA availability/context setup measured 0.24–0.30 s per fresh host;
CPU selection about 0.0001 s. Candidate parameter edits are under 0.001 s here.
Steady worker totals below amortize host launch/availability. Cold single-candidate
CUDA latency should add about 0.3 s, plus process/session setup. Matrix upload,
PCG RHS/readback and recovery are included in the solve timings.

## Campaign economics — estimate only

The source default is eight workers, 32×(16+1)=544 first-round candidates plus
24×(8+1)=216 second-round candidates, **760 F1 evaluations per family** before
geometry rejection, cache hits and early stopping. Each evaluation contains two
static solves. Default all-family nominal search is up to 2,280 evaluations;
robust re-search adds about 760, and the T4 trap adds 32×13=416. These are planned
budgets, not work executed by this triage.

Other source budgets:

- Up to 18 promotions × two rounds × three nominal families, plus robust and trap:
  approximately 160 F3 two-load evaluations.
- Calibration adds up to nine F2 modal evaluations per family, 27 total.
- Verification takes three candidates per batch and up to three batches per family,
  with F2 and F3 modal solves and three-level displacement evidence. Including robust
  verification, that is roughly 12–36 finalists, 24–72 additional modal solves,
  36–108 evidence-level solves, plus their static evaluations.
- Robustness adds two sets of 40 geometry samples at F2; its 60 scale draws are
  algebraic rescalings rather than another 60 FEM solves per geometry.
- Dominated families, caching and successful early gates can reduce these counts
  substantially. Thin geometry failures can also reduce work, but that is selection
  bias, not successful completion.

| Stage | Measurement basis | Rough DGX cost / implication |
|---|---|---|
| Coarse search | B/C F1 CPU vertical 4.44–4.64 s including fallback; CUDA 1.51–1.58 s | about 9 s CPU or 3 s GPU per two-load evaluation, lateral extrapolated; up to ~8.6 CPU-core-hours for 3,456 evaluations, ~1.1–2.2 h at effective 4–8-worker throughput; ~2.9 h on one sequential GPU |
| Promotion | B measured 191.2 s CPU versus 15.9 s CUDA per complete F3 candidate | ~8.5 CPU-core-hours versus ~0.71 GPU-hours for 160 B-like candidates; C is not a completed candidate and cannot be costed as 16 s success |
| Modal/evidence | B F2 CUDA 112.5 s; F3 unmeasured; source modal request cap 600 s | main uncertain tail; 51–99 modal requests, plus evidence refinement; budget several hours, not seconds per finalist |
| Monte Carlo / final publication | 80 F2 geometry evaluations plus final solves | generally smaller than search/modal; allow tens of minutes, depending on geometry and concurrency |

**Planning answer for the complete default all-family campaign: order 4–12 hours
on DGX, with substantial uncertainty and no assurance that current evidence gates
will pass.** This is a scenario estimate, not a measured full-campaign runtime.
A practical scenario is CPU-parallel screening (~1–2 h), GPU-promoted static work
(~0.7 h), modal/evidence (~2–8 h), and remaining workflows (~0.3–1 h). The modal
allowance assumes many requests between the measured 112 s and the 600 s cap;
F3 completion was not measured. A strict sensitivity envelope from 51–99 requests
at 112–600 s spans 1.6–16.5 sequential GPU-hours for modal alone. Cache hits or
skipped families reduce this; difficult geometries can increase it.

The **unchanged current pipeline remains CPU**, even with a CUDA executable. A rough
4–10 h return-time budget with eight CPU workers is plausible from the measured
coarse/fine costs and bounded modal requests, but failed solves/evidence may leave
it incomplete. Running to a failed gate is not a completed scientific campaign.
Explicit CUDA plus adequate iteration budget gives real static savings; it does not
justify a claim that the entire campaign will finish in minutes.

Do not divide GPU time by eight because the farm has eight processes. They share one
GB10; concurrent-host GPU throughput was not benchmarked. CPU workers can parallelize
cheap searches while a sequential GPU is occupied by expensive verification. This is
an execution-policy observation, not a scheduler implementation or a campaign run.

The Mac report's F3 mean of 185.7 s is a heterogeneous population of *two-load*
evaluations, not one solve. The DGX B CPU pair at 191.2 s is in that same several-minute
range. Its baseline F3 pair is 4.28 s versus the report's 5.0 s; CPU hardware alone
therefore does not remove the thin-wall pathology. Do not infer an exact cross-host
speedup for B from a population mean.

## Decision

**Primary recommendation: B — PRECONDITIONER ROBUSTNESS IS THE MAIN BLOCKER.**
Do a small solver/execution hardening phase before launching the full campaign.

The evidence is specific: repeated IC(0) breakdown on coarse thin walls, expensive
convergence when IC(0) does succeed, Jacobi iteration-cap failures, and 869,871 inner
iterations for a small modal problem. A C lateral solve still fails even on CUDA
at the current maximum allowed iteration count. Extending wall time alone cannot
fix that. Mesh generation and assembly are already cheap; they are not priorities.

A follow-up should first make backend choice explicit in every AutoDesign/evidence
session, preserve and expose true residual/iteration/fallback evidence, and investigate
robust preconditioning/convergence for these thin-wall matrices and modal inverses.
Retain bounded failure handling and reject unconverged candidates. The measured
40,000-cap issue should be addressed as a configuration/convergence policy problem,
without silently loosening tolerances. Merely increasing the cap is insufficient for
C lateral. No specific replacement algorithm is justified by this triage alone.

Secondary recommendation: shells/beams are the more economical long-term search
representation; keep T10 for final/local verification. However, B's measured 12×
end-to-end gain and C's 8 s vertical solve do not support making shell/beam development
a prerequisite solely on performance grounds. This is why B, rather than C, is primary.

The DGX **does materially improve static AutoDesign economics**, but recommendation A
(launch the complete current pipeline now) would hide both dispatch and convergence
failures. No optimization, full evidence gate, Monte Carlo, I-beam/channel search,
new solver, new preconditioner, shell or beam implementation was performed.

## Final checks and artifacts

An uninstrumented production `build/cuda/labctl` repeat of B F3 vertical took
7.894 s, with exactly the same 40,716 iterations and 8.701846e-9 residual as the
instrumented successful run. This checks that the profiling build did not create
the observed result or speedup. A/B geometry and output also match the transferred
report to its printed precision. Mesh inspection reports no degenerate elements;
that does not establish mesh independence or eliminate poor conditioning.

The source tree is unchanged apart from this report. The verified handoff was
fast-forwarded without history rewriting. Raw measurements, profiler generation
script, reconstructed scratch projects and API fallback audits are retained locally
under `build/autodesign-triage/`; they are ignored build artifacts, not additional
repositories. No production dependencies were added. All retained project/profile artifacts and repository modifications are under
`/data/lab`; `/data/ai` and `/data/monitoring` were not modified.
