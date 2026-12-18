# Phase 18 — beam, shell and linear buckling

Baseline: main `09af32c4961e6326b0c9f76ae52fc97a5429ac69`. Work was performed in place on the DGX Spark, without an external FEM/eigen library or new production dependency. All runtime scratch is under `tmp/phase18`.

**Campaign decision: C — not ready for an unrestricted serious AutoDesign campaign.** The new models and explicit certification pipeline work, but the bounded acceptance produced no verified candidate. Peak shell stress refinement, load-introduction differences, and unresolved shell/T10 discrepancies remain real engineering gates. No gates were relaxed to produce a winner. This is distinct from solver failure: the 24-design exercise had zero numerical solver failures, one bounded solid-modal timeout, and no certified optimum.

Compact run evidence: [measurements](evidence/phase18-measurements.json), [analytic references](../tests/fixtures/numerics/phase18-reference.json). Raw local logs remain under `tmp/phase18/logs` and `build/current-*`.

## Structural idealization

CAD → explicit region idealization → dedicated beam, shell or solid representation. A persistent Section contains geometry, not material. Section dimensions and member length can reference the same CAD length parameters used by box/I/channel AutoDesign. An explicit origin, axis and section orientation define a stable right-handed frame. Parallel/degenerate orientation is rejected. There is no automatic arbitrary midsurface extraction and no substitution of render or collision meshes.

Beam/shell nodes have six global components (metres, radians). The existing structural study, material, region, support/load commands, frozen experiment definition and Engineering API v2 remain the ownership boundary. Derived reference meshes, matrix/factor/device workspaces and results are disposable runtime state. Separate regions are not implicitly welded into a frame assembly. The present useful geometry scope is straight prismatic members and their rectangular planar wall surfaces.

## Beam

The project-owned two-node 3D Timoshenko element includes axial EA/L, torsion GJ/L and bending/shear in both section axes, using the closed-form shear parameter 12EI/(G As L²). It recovers the slender Euler–Bernoulli limit without equal-order shear locking. G derives from existing E and nu. Consistent linear translational and rotary mass is explicit; modal refinement is required.

Rectangle, rectangular box, I and channel sections have analytic composite area, centroid and second moments. Rectangle torsion uses the convergent odd series, box torsion uses the thin-wall Bredt approximation, and open sections use sum(bt³/3). Effective shear areas use documented 5/6 wall-area assumptions. These are not arbitrary warping/shear-center models. Independent polygon section oracles caught and corrected a pre-existing AutoDesign channel second-moment/clockwise-centroid error; the production section implementation was independently checked against the corrected polygon integration.

Loads: nodal N and Nm, uniform global line load N/m with consistent end moments, gravity. Existing component support masks extend to rotations. Recovery exposes both local nodal action vectors, axial/bending normal-stress estimates, displacement/rotation, reactions and energy. It does not certify open-section torsional stress or constrained warping.

| Beam validation | Measured error |
| --- | ---: |
| Axial, slender/deep Timoshenko bending, torsion, distributed load | approximately 1e-14 relative; test limit 1e-7 |
| Arbitrary 3D orientation | global displacement component errors <1e-7 |
| First slender frequency | 16.346371 vs 16.359799 Hz; 0.08208% |
| Pinned Euler column, finest | 3289.0249 vs 3289.8681 N; 0.02563% |
| Fixed-free Euler column, finest | 822.4143 vs 822.4670 N; 0.006413% |

The two column support cases each use three lengths of element. Reference equations and signs are in [Beam FEM](BEAM_FEM.md) and [Sections](BEAM_SECTIONS.md).

## Shell

The element is **flat rectangular Q4 MITC4 Reissner–Mindlin**, with membrane, bending and transverse shear. Membrane/bending use 2×2 integration; transverse shear uses edge-midpoint tying. Global rotations are transformed consistently into the surface frame. Thickness/material belong to each region/wall. Normals define top (+t/2), mid and bottom (-t/2).

The drilling stabilization is explicitly artificial: stiffness coefficient 1e-3 Gt multiplying `[theta_z - (v,x-u,y)/2]²`, and inertia 1e-3 rho t³/12. It is excluded from physical stress recovery. The implementation rejects warped/skewed quadrilaterals rather than claiming general curved/distorted MITC4 behavior. Zero area, nonfinite values, nonpositive thickness and extreme aspect ratio are rejected. Box normals are outward; I/channel conventions are documented and visible.

The dedicated mesher builds conforming wall junctions for rectangular box/I/channel sections and a planar strip for rectangle. There is no general arbitrary surface triangulation or universal CAD midsurface inference. Shared wall centerlines cause a small junction-overlap mass discrepancy for thick open sections; the 3 mm I example has +2.63% shell mass and is reported as such.

Surface traction, normal pressure, boundary line loading, total nodal force/moment and gravity reuse structural loads. Results distinguish N (N/m), M (N), Q (N/m), and top/mid/bottom in-plane stress (Pa). Surface von Mises excludes transverse and through-thickness stress. UI and API identify this scope.

| Shell validation | Coarse → medium → fine |
| --- | --- |
| Cantilever strip displacement error | 0.249985% → 0.062154% → 0.015418% |
| Uniform-pressure simply supported square plate error | 2.24393% → 0.462787% → 0.074551% |
| Square plate fundamental-frequency error | 7.20792% → 1.70359% → 0.394348% |
| Square plate compression buckling error | 9.21401% → 2.11726% → 0.467061% |
| Membrane patch | 10 kPa stress, approximately 1e-9 relative error |

Pressure/modal/buckling plate grids are 4×4, 8×8, 16×16. Finest buckling residual is 1.08e-7. Strip tests at thickness/span 0.1, 0.01, 0.001 give 0.05977%, 0.062154%, 0.062181% error on a fixed longitudinal grid: no increasing thin-limit shear-locking trend over this tested range. An exploratory t/L=0.0001 case stagnated; it is not included in the validated operating range. See [Shell FEM](SHELL_FEM.md).

## Modal and buckling

Both reuse Phase 17's generalized block/subspace eigensolver, CSR operators and invariant SPD solve workspace. There is no second eigen library or solver. Every returned eigenpair must pass its physical residual and orthogonality checks; a nonconverged mode is not a valid frequency/factor.

Buckling first solves the reference preload, then assembles beam initial-axial-force or shell initial-membrane-stress geometric stiffness. With G=-KG, the implementation solves G phi = mu K phi and reports lambda=1/mu > 0, equivalent to `(K + lambda KG) phi=0`. For indefinite G, an adaptive iteration shift and K-orthogonal subspace deflation select the positive critical spectrum without changing the physical eigenproblem. Residual is `||G phi - mu K phi||/||G phi|| < 1e-6`; K-orthogonality is checked against 1e-8.

Beam KG uses Hermite transverse initial-force terms; shell KG uses membrane prestress with translational gradients and the t²/12 rotational contribution. Initial bending-moment coupling and arbitrary beam warping are outside this foundation. Shell wall degrees of freedom allow local flange/wall modes; the algorithm is not restricted to Euler global modes.

A factor multiplies the **entire defined reference load**. It assumes a linear elastic, perfect-geometry, small-prebuckling state. It is not an ultimate load, imperfection knockdown, nonlinear collapse, material instability or postbuckling prediction. Geometric nonlinearity, plastic shells, shell contact and composites are unsupported and rejected by the reduced path.

## Cross-fidelity results

All prismatic comparisons use L=250 mm, E=69 GPa, nu=0.33, rho=2700 kg/m³, root clamp, and separate 1000 N vertical/lateral end resultants. Dimensions below are millimetres. The same CAD parameter IDs drive section and idealization. A face force on a solid, end-line force on a shell and centerline force on a beam have equal resultant but different local distributions; equivalence is inspected, never assumed from one scalar result.

| Design | Dimensions | CAD/beam mass |
| --- | --- | ---: |
| A box | W40 H30 tw=tf3 | 259.200 g |
| B box | W51.8963 H59.7784 tw1.41402 tf1.6367 | 222.531 g |
| C box | W25 H51.4 tw=tf1.4 | 139.104 g |
| I reference | bf40 H40 tw=tf3 | 230.850 g |
| Channel reference | bf30 H40 tw=tf3 | 190.350 g |

| Design/model | Vertical / lateral displacement mm | Peak stress vertical / lateral MPa | First frequency Hz |
| --- | --- | --- | ---: |
| A beam | 1.5653 / 0.9756 | 73.77 / 61.43 | 497.74 |
| A shell 10 mm | 1.5807 / 0.9832 | 73.53 / 60.18 | 503.48 |
| A T10 15 mm | 1.5443 / 0.9725 | 74.43 / 62.18 | 511.30 (30 mm modal) |
| B beam | 0.4779 / 0.6074 | 40.15 / 46.35 | 842.48 |
| B shell 10 mm | 0.9601 / 1.3672 | 102.06 / 122.87 | 813.24 |
| B shell 5 mm | 0.9592 / 1.4490 | 136.12 / 177.84 | — |
| B T10 15 mm | 0.5128 / 0.6815 | 42.24 / 48.89 | 865.18 (30 mm modal) |
| B T10 10 mm | 0.5863 / not run | 95.30 / not run | not run |
| C beam | 1.1550 / 3.5028 | 91.08 / 138.18 | 455.00 |
| C shell 10 mm | 1.2278 / 4.1271 | 87.61 / 155.96 | 452.57 |
| C shell 5 mm | 1.2579 / 4.3184 | 97.57 / 233.43 | — |
| C T10 15 mm | 1.1597 / 3.5769 | 93.59 / 143.07 | 462.94 (30 mm modal) |
| I beam | 0.9326 / 2.4014 | 54.26 / 155.88 | 281.98 |
| I shell 10 mm | 0.9832 / 2.3722 | 52.76 / 106.94 | 432.72 |
| I T10 15 mm | 1.0025 / 2.3863 | 58.42 / 148.38 | 434.37 |
| Channel beam | 1.1681 / 3.0311 | 69.87 / 195.37 | 289.75 |
| Channel shell 10 mm | 6.2351 / 3.0341 | 136.23 / 137.21 | 327.10 |
| Channel T10 15 mm | 6.0749 / 3.0317 | 162.13 / 184.92 | 334.69 |

These are measured comparisons, **not blanket model-equivalence PASS claims**. A's shell/T10 vertical displacement difference is about 2.4%; I's about 1.9%; channel's about 2.6% at 10 mm shell (about 1.7% at 5 mm). Open-section torsional frequencies and channel eccentric-load response are not reproduced by the simple beam warping-free model. Peak stresses near clamps differ and often fail refinement.

B's 166,464-DOF, 38,400-T10-element fine check converged in 102.0 s, with residual 4.78e-9. It required the visible robust-factor fallback (15,721 total iterations). Its displacement rose 14.3% from the 15 mm requested mesh. Neither that solid sequence nor the large shell/solid discrepancy establishes a converged reference. The case remains unverified. CAD/model/load-introduction review is required before declaring either idealization sufficient.

A separate matched flat-strip test compares interior stress against the same bending reference at each physical sampling location (solid centroid versus shell surface). At 198 shell / 5,103 T10 DOFs, displacement differs by **0.07504%**, mass by <6e-15, and mean interior axial-stress error is approximately 7e-12 shell / **2.899% solid**. The attempted finer 0.01 m CPU solid solve stagnated; it is recorded as an unresolved solid-conditioning case, not a passing cross-model refinement. The permanent compact regression retains the converged 0.02 m comparison; the separate box solid sequences above provide additional refinement evidence.

## AutoDesign and C reevaluation

The current ladder is analytic/beam screening → shell working/refined → three-level shell stress, frequency and buckling gates → selected T10 static/modal verification. T4 remains a low-trust diagnostic, never a thin-wall certification model. The same family/design variables feed all representations. Corrections can guide search but cannot predict certification.

Certification uses existing VerificationStudy for six metrics: vertical displacement, both stress load cases, frequency, and both buckling load cases. It requires convergence and mesh criteria for every gate. Bounds use max(GCI, twice final refinement change); defaults remain displacement 2 mm, stress 184 MPa, frequency 400 Hz and minimum linear eigenvalue factor 1.5. The selected T10 displacement must agree within 10%. Failure states remain distinct from physical infeasibility. Publication is blocked without the explicit complete gate record; a failed final modal rerun leaves the draft unpublished.

C's finest 2.5 mm shell has vertical displacement 1.2752 mm, frequency 448.92 Hz, and lateral peak stress 301.43 MPa. Vertical factors are 18.7664 → 15.2545 → 14.2735; lateral factors 3.2668 → 2.9360 → 2.8567. The sampled factors exceed 1.5, but the full refinement criterion fails. C is **UNVERIFIED**, not a new 139 g certified optimum. Its stress growth also prevents certification. Buckling did not physically reject this candidate; unsupported claims to the contrary would be misleading.

The bounded acceptance evaluated 24 unique designs (eight each box/I/channel), with nine shell promotions, shell buckling screens, four explicit refinement finalists, and selected solid checks. The initial recorded wall time including recovery was 767.55 s. A final bounded gate attempt on the thicker A baseline added 75.70 s: **843.25 s (14.05 min)** total, **1.708 candidates/min** including expensive gates. A passed displacement and frequency bounds (1.6236 mm and 498.20 Hz), but also failed stress and buckling refinement, so remained UNVERIFIED. Results: **zero numerical solver failures, one solid-modal timeout, zero verified candidates, zero physical buckling rejections**. No best verified mass exists. A unit acceptance using converged factor evidence below the required threshold confirms BUCKLING_GATE_FAILED/INFEASIBLE and refusal to publish; missing evidence remains UNVERIFIED.

The first bounded run reused a host after the C modal timeout and consequently skipped five subsequent beam cases. Those five were rerun successfully; the original record is preserved in scratch. The production bounded driver now isolates candidates in separate hosts and propagates one monotonic wall-clock deadline through all candidate and verification RPCs, preventing a late finalist from silently overrunning the campaign budget. Timeout/invalid-model/solver-failure semantics are preserved in evidence as well as worker results. The recorded 24 counts are unique designs, not a claim that the initial run was flawless. Heavy solves were sequential (one slot); no full optimization campaign ran.

## Performance and CUDA

GPU: NVIDIA GB10, compute capability 12.1, Linux driver 580.178.04, runtime/driver API/toolkit 13.0 (13000), nvcc V13.0.88. Runtime discovery reports integrated=true, managed=true, pageable=true and 130,661,134,336 device-visible bytes; free bytes were 111,366,221,824 at the snapshot. This is shared system/device-visible memory, not a discrete VRAM capacity. CPU and CUDA scientific execution are FP64. No GPU-specific beam/shell element physics was added.

Shell static benchmark: L250 × W40 × H50 mm box, 1.4 mm walls, E200 GPa, nu0.3, rho7800, 1000 N transverse load. Release, three repeats per backend; matrix setup, assembly, transfers, solve and recovery included. Device discovery occurs before the internal solve timer; process launch adds approximately 0.3 s. Static tolerance remains 1e-8. Times below are medians; CUDA's benefit depends on iterations, not size alone.

| DOFs / shell elements | CPU s | CUDA s | CPU/CUDA |
| --- | ---: | ---: | ---: |
| 11,016 / 1,800 | 0.1705 | 0.1466 | 1.16× |
| 56,580 / 9,348 | 1.6629 | 1.3478 | 1.23× |
| 106,176 / 17,584 | 4.3005 | 4.2803 | 1.00× |
| 265,056 / 44,000 | 83.4407 | 10.6926 | 7.80× |

Largest static case: mesh ~0.0035 s, assembly ~0.95 s, recovery ~0.054 s, 3,628 iterations both backends, residual ~9.8e-9, identical reported displacement 0.452790 mm. Device peak 197,012,584 bytes; process RSS peaks 482,868 KiB CPU and 653,864 KiB CUDA. The solver's approximate host-buffer diagnostic excludes some factor/allocator overhead; process RSS is reported separately. A finer request hit the explicit 24-million-nonzero budget and failed cleanly rather than exhausting the host.

A 1,000-element/6,006-DOF beam static solve took 0.01874 s: assembly 0.00248, solve 0.01566, recovery 0.00046, 60 iterations, residual 5.04e-9. On the same 6,006-DOF beam, modal took 0.3276 s (1,795 inner iterations, residual 1.77e-7) and axial-preload buckling 0.8873 s (2,141 inner iterations, residual 5.77e-7). A transverse-only beam preload has no axial KG and correctly produces no usable Euler buckling spectrum; the buckling benchmark uses 1000 N axial compression. Small campaign beam static-pair+modal evaluations are roughly 0.006 s. Representative shell 10 mm pair+modal costs were 0.15–0.49 s; shell 5 mm static pairs ~0.13–0.18 s. I and channel 15 mm T10 pairs+modal took 110.1 and 51.8 s. C's 15 mm modal exceeded 120 s; its separate 30 mm modal completed. These are different fidelity sizes and must not be conflated.

One-shot 56k-DOF shell modal costs were 8.57 s CPU / 9.80 s CUDA; buckling 81.49 / 103.72 s. Those eigen timings overlapped a device checker and are explicitly contention-affected, not clean GPU speedup evidence. AUTO therefore retains CPU for beam and shell eigenproblems. On detected GB10, shell static at least 50k DOFs can select CUDA; unknown devices retain CPU. Explicit overrides remain. A 56,580-DOF AUTO check selected CUDA and took 1.326 s.

Six dedicated CPU/CUDA comparisons cover beam/shell static, modal and buckling. Field tolerance is 1e-10 absolute + 1e-6 relative, eigenvalue relative delta <1e-6, physical static residual 1e-8 and eigen residual 1e-6 unchanged. Memcheck, racecheck, initcheck and synccheck all passed bounded new representation paths; ordinary ASan is not claimed to validate kernels.

A planning estimate for the existing approximately thousands-of-evaluations search is seconds to minutes of beam work, minutes for limited shell promotion, and tens of minutes to hours for shell buckling refinement and selected solid modal checks. At the measured acceptance mix, 1,000 candidate-equivalents would be about 9.8 hours, but that extrapolates far too many expensive finalist gates. A useful budget is 1–3 hours per family with 3–6 explicit finalists, or 3–9 hours for box/I/channel, **conditional on resolving certification gates**. This is an engineering estimate, not a measured full campaign or readiness approval.

## UI, Engineering API and Agent

The existing guided structural workflow, themes, quantity formatting, field renderer and Analyze/Simulate separation are preserved. Added controls cover explicit idealization, section dimensions/derived properties, orientation/thickness, rotation constraints and buckling analysis. Beam lines support displacement, stress and internal-action color fields. Shells support mesh/normals, deformation, top/mid/bottom stress and resultants. Mode display states arbitrary amplitude and reports frequency or critical factor, with the reference and critical net force resultants when nonzero. API mode metadata also carries the preload residual and frozen source study. A balanced reference pattern may have zero resultant; its factor still scales the entire pattern. This is not a new general plotting/UI framework.

API v2 reuses generated Section/Idealization records and grouped structural result/probe/mode/solve tools. `structural.section.properties` exposes derived section values. Frozen result comparison distinguishes CAD/material/section identity, load/support equivalence and unverified idealization applicability. Mutations remain Command Core drafts. The bounded API acceptance checks independent section properties for all families, invalid-edit rollback, beam/shell result comparison, changed-CAD detection, beam refinement, and discard. AutoDesign checks refuse missing modal, failed mesh evidence, missing buckling evidence and buckling-invalid publication.

Native acceptance adds beam/shell/buckling solving, adoption, field rendering and result interaction. The reduced-mode readback checks actual colored field pixels and distinct color bands; it does not reuse a solid-stress-specific RGB assumption. Focused runs pass 82 checks, with approximately 17,800 field pixels and seven color bands in both Dark and Light themes. The final debug and sanitizer interface reruns also pass the preload-result and Model Card API checks, deadline/failure semantics, and 82 native checks.

## Numerical verification, persistence and failure testing

Existing VerificationStudy handles beam element-length, shell surface and buckling-factor refinement; the added metric selects the lowest factor. Cross-idealization differences are not disguised as ordinary numerical refinement. Numerical convergence and model applicability remain separate evidence.

Current project format is **LAB12 only**, one forward-only bump from the inspected LAB11 baseline. Engineering API remains v2. Current structural result framing is **format 6 / LABFEM05**, with a backend-neutral representation payload and embedded current definition. Old incompatible documents/results are rejected; no migration reader or cache upgrade chain exists. Mesh and workspace identities include section dimensions/family, geometry, frame, thickness, material, constraints and solver/backend semantics. RHS-only changes reuse valid matrix/factor state. Changed section and cancellation invalidate it.

Failure tests cover 224 initial allocation failure points, 33 beam and 35 shell reused-state failure points, cancellation/recovery, immutable definition, current buckling result roundtrip and 192 binary mutations. Bounds/checksums/connectivity/frame/thickness validation protect result loading. Invalid dimensions, orientation, unsupported nonlinear/thermal combinations and malformed current data reject cleanly.

## Regression and sanitizers

CPU release and debug builds, all **67 current C suites**, all **15 Python workflows**, and native acceptance passed. Release native checks include Dark/Light across eight workspaces; debug and sanitizer use the current Dark native matrix. The final reduced structural native checks pass 82 assertions in both themes. CUDA-free build passed with `NVCC=/nonexistent`; linked CLI libraries contain libc/libm and no CUDA.

**ASan and UBSan PASS**, with Clang 18, `-O1 -fsanitize=address,undefined -fno-omit-frame-pointer`, stack-use-after-return detection enabled and UBSan halt-on-error. No suppressions were added. Coverage is explicitly composed: the initial core invocation was stopped only for the newly exploratory finer solid cross-test after its known numerical stagnation; every other scheduled test completed without sanitizer diagnostics. The rebuilt current reduced suite and five deferred top-level make recipe tests then passed, followed by the full sanitizer Python/native workflow. A set comparison verifies all 67 current C executables were covered. The initial interrupted log remains preserved; it is not represented as a single successful invocation. See [validation audit](evidence/phase18-validation.json).

The full optional CUDA regression matrix passed **all 35 steps**, including structural/T10/thermal/CFD/SST equivalence, refinement, API, invalid-launch propagation, memcheck/racecheck/initcheck/synccheck, CUDA debug build/API, and native Dark/Light structural/fluid acceptance. The unchanged SST racecheck took 759.3 s and completed with no reported hazards. New beam/shell CPU/CUDA equivalence and all four device checkers also passed, including explicit memcheck leak checking: **0 bytes leaked, 0 errors**. The compact validation audit includes the complete matrix. Device validation is distinct from host ASan.

T10 cantilever remains **0.113336413%**, canonical modal **0.18327528%**. Current nonlinear/J2/contact/radiation, thermal, electronics/mechanics, laminar/RANS/compressible, transfer, verification, Command Core, API v2, portability and generated-record checks remain covered. No scientific tolerances were loosened.

## Dependencies, Git and preservation

No production dependencies added. Existing CUDA runtime/toolchain remains optional and isolated from C17 physics/public interfaces; macOS boundary checks run on Linux without a Mac transfer. Persistent work and scratch stayed under `/data/lab`; `/data/ai` and `/data/monitoring` were not modified.

Milestones: `82dc003` (representations/shared solvers), `66e8ab5` (workflow/eigen/gates), `ca79ada` (evidence gates/failure/native hardening), followed by final runtime Model Cards, deadline checks and this report. Existing history was not rewritten; branch remains main. Final hash and clean-tree check are recorded in the terminal completion summary.

## Limitations and next recommendation

Supported: explicit straight prismatic common sections; linear 3D Timoshenko beams; flat rectangular MITC4 shell walls; static/modal analysis; linear beam/shell buckling; bounded box/I/channel workflows. Unsupported: arbitrary midsurface extraction, curved/distorted general shells, implicit multi-region joints, nonlinear shells/plasticity/contact, composites, arbitrary warping, postbuckling/imperfections and fatigue.

Before a serious full campaign, resolve localized support/load-introduction stress evidence and B's cross-model discrepancy with controlled section-end loading and targeted solid refinement. Keep beam as a global screening model and shell as the local-wall model. The implementation now makes the missing evidence explicit; it does not make all previous light optima valid. No full campaign or next physics phase was started.
