# Phase 23 — submodel validation closure and nonlinear-shell gate

**SUBMODEL VALIDATION READY: NO. Phase 23 stops at the Part A gate.**

The expanded reference suite preserves the Phase 22 canonical agreement and finds good selected-path agreement in several new cases. It also demonstrates incompatible shell-junction displacement traces and incomplete local refinement evidence. These are not a validated foundation for the requested general-use submodel certificate. Part B was **not started**, following the explicit instruction to stop if a fundamental architectural/scientific blocker remains. This report does not claim Phase 23 complete.

## Baseline and audit

The first repository command was `git rev-parse HEAD`. The exact starting commit was **`4a9a9967e1e14bfab07601f79fc8ca7e067a2e58`**, on clean `main`. Work remained in `/data/lab`; scratch measurements are under `tmp/phase23`. Neither `/data/ai` nor `/data/monitoring` was modified.

The audit covered the Phase 22 report, SHELL_FEM, STRUCTURAL_FEM, STRUCTURAL_IDEALIZATION, NUMERICAL_VERIFICATION, BUCKLING_VERIFICATION, MODEL_CARDS and ARCHITECTURE, followed by the actual mapping, mesh generation, shell element/recovery, constraints, interface balance, NumericalEvidence, persistence and API code.

The existing mapping is `u(P) = u_mid + theta × (P − P_mid)`. It prescribes **all three global translation components at every cut node**. At a shell junction, wall footprints are extended by half the maximum wall thickness and the closest eligible wall supplies the field. This covers geometry but does not establish a compatible three-dimensional displacement trace. The global solver's constraint representation consists of scalar fixed-component masks; it has no general directional/mixed shell-to-solid cut constraint formulation.

## PART A — SUBMODEL VALIDATION CLOSURE

### Implemented corrections and diagnostics

1. **Discrete shell interface actions.** At a cut aligned with an existing shell mesh row, sum retained-side element nodal forces and nodal couples about the common cut reference. This is the resultant conjugate to rigid virtual motion. It replaces a centroid-stress estimate only when the adjacent elements have no external nodal loads. Interior-element or loaded-row cuts explicitly retain the centroid estimate. Beam end-action interpolation is unchanged. The original centroid estimate remains available for comparison.
2. **Competing-wall mapping diagnostic.** Count cut nodes admitting nonparallel wall reconstructions and measure their maximum displacement disagreement. Preserve the actual mapping and stress field; do not hide the ambiguity by arbitrary averaging.
3. **Semantic cut diagnostic.** Measure the fraction of cut nodes within actual load/support zones. This warns about a cut intersecting a disturbance region. It is not a universal Saint-Venant distance formula and does not prove that a more distant cut is valid.
4. **Separated evidence and conservative gates.** API v2 adds diagnostic status, cut quality and separate missing-evidence categories. The existing Local submodel UI reports junction/cut warnings. AutoDesign local PASS additionally requires independent closure evidence; a converged regional mean alone cannot certify a junction or waive a physical peak.
5. **Persistence.** Transfer version 2 uses checksummed `LABSUB02`, including competing-wall, cut-zone and discrete/centroid-resultant evidence. Old `LABSUB01` companions are rejected and must be recomputed. Project definitions and ordinary result formats remain unchanged.

The single-result diagnostic precedence is `TRANSFER_EQUILIBRIUM_FAILED`, `JUNCTION_MAPPING_UNVERIFIED`, `CUT_LOCATION_SENSITIVE`, then `LOCAL_REFINEMENT_UNVERIFIED`. A single result never produces `SUBMODEL_VERIFIED`. The independent offline ledger can also identify `GLOBAL_BOUNDARY_UNCONVERGED` and `FULL_SOLID_REFERENCE_UNVERIFIED`. A fixture-specific verified path would still not certify an arbitrary design or its raw stress peak.

### Matched full-solid fixtures

All fixtures use native parametric geometry, the same isotropic material (E=200 GPa, nu=0.3, density=7800 kg/m³), the same fixed physical end and explicit remote end force/moment definitions. Full-solid T10 is compared with global Shell plus local T10. Shell and solid represent the same resultant and reference point; their dimensional traction descriptions need not produce identical local three-dimensional stresses at the loaded face.

| Fixture | Geometry | Applied end resultant | Physical quantities sampled |
|---|---|---|---|
| Flat pure bending | L=60, W=10, t=4 mm | My=1 N·m | Load-end and support-end through-thickness paths |
| Flat bending + shear | Same flat member | Fz=−10 N, My=0.2 N·m | Same paths under nonzero shear and bending gradient |
| Box corner/junction + shear | L=60, W=12, H=16, walls=2 mm | Fz=−10 N, My=0.2 N·m | Top-flange paths near, but away from, the sharp inner corner; cuts include intersecting walls |

For each fixture: three full-solid reference resolutions, two global shell resolutions (6 and 3 mm), two physical end regions, three retained local lengths (18, 30 and 42 mm), and three independent local meshes. The local and full-solid meshes use the same native CAD section, including its physical corner volume; no independently meshed flange/web solids are joined or overlapped. The ambiguity is in the competing shell transfer footprints, not a gap deliberately introduced into the solid geometry.

The complete matrix has **9 full-solid solves and 108 local T10 solves**, with repeated parent solves and 36 NumericalEvidence sequences. Full-reference results contain both physical probes. No full-member refinement is required to refine a local region.

Flat T10 sizes are 10, 5 and 2.5 mm; box sizes are 6, 4 and 3 mm. These are requested mesh controls; actual DOFs/elements are recorded. The finer full-solid models have 42,483 DOFs / 9,216 tetrahedra (flat) and 133,824 DOFs / 30,720 tetrahedra (box). The box ladder has unequal refinement ratios, so existing NumericalEvidence withholds Richardson extrapolation where appropriate.

Probe stations are fixed in physical space: x=48 mm for the load region and x=12 mm for the support region. Flat paths run from z=−2 to +2 mm at y=0; box paths from z=6 to 8 mm at y=2 mm. These are membrane-plus-bending tensor linearizations with 64 integration intervals. They do **not** sample or certify the sharp corner itself. Displacement is interpolated with the actual T10 shape functions at the path midpoint. Raw quadrature peaks and total strain energy are retained separately. Energies from different retained volumes are not compared as though they described the same domain.

### Independent comparison axes

The following figures use the finer shell parent and finest local meshes, spanning all three cuts. Cut and global-mesh bounds are declared 3% comparison diagnostics; full-solid selected-stress agreement is checked against 5%, with reference refinement also required. These are not general accuracy promises.

| Fixture / region | Maximum selected stress discrepancy vs full solid | Maximum displacement discrepancy | Cut stress spread | Cut displacement spread | Global-mesh stress change | Global-mesh displacement change |
|---|---:|---:|---:|---:|---:|---:|
| Flat bending / load | 0.525% | 0.282% | 0.525% | 0.094% | 0.013% | 0.206% |
| Flat bending / support | 0.459% | 1.417% | 0.079% | 0.889% | 0.282% | 0.646% |
| Flat combined / load | 0.678% | 0.296% | 0.692% | 0.057% | 0.008% | 0.359% |
| Flat combined / support | 0.455% | 1.231% | 0.095% | 0.782% | 0.525% | 1.175% |
| Box combined / load | 1.109% | 2.108% | 1.114% | 0.705% | 0.528% | 2.177% |
| Box combined / support | 2.170% | 3.298% | 0.403% | 0.569% | 2.192% | 2.670% |

The largest last-step full-solid **selected-stress** change is 0.477% (flat combined load path). The comparison suite's maximum measured selected-stress discrepancy is **2.170%**, and displacement discrepancy **3.298%**. Neither is a bound on arbitrary hotspots or a substitute for the failed closure gate. Only two global shell resolutions were tested; those comparisons do not establish an asymptotic global error bound.

The old centroid interface estimate produced a 6.17% moment discrepancy for the box combined load-end case. With discrete section actions, maximum load-end interface discrepancy over the fine-parent cases is below **9.28×10⁻⁸**. Maximum support-end discrepancy in the canonical matrix is **1.451%**. All 108 before/after local cases retain exactly the same recorded selected stress and probe displacement. This corrects the measurement of equilibrium, not the junction displacement field. Force normalization remains `max(|F|, |M|/section radius, 1 N)` and moment normalization `max(|M|, 0.001 N·m)`; unchanged 5% acceptance limits apply.

### Kinematics and the architectural blocker

`test_submodel_closure` independently prescribes fields on the global mesh rather than using solver agreement as a mapping oracle.

- A rigid **infinitesimal** translation/rotation maps at the box corner with error **4.47×10⁻¹⁹ m**. The reconstructed symmetric strain is at most **4.44×10⁻¹⁶**. This is a linear-transfer test, not finite-rotation nonlinear shell objectivity.
- Flat bilinear translation/rotation fields, including bending and thickness offsets, match the analytical mapping to below **10⁻¹⁴ m**.
- Uniform axial strain `epsilon_xx=0.001` with Poisson contraction `epsilon_yy=epsilon_zz=−0.0003` gives a counterexample at the box corner. At `(30, 5.5, 7.5) mm`, the two eligible wall traces disagree by **2.12132034356×10⁻⁷ m**, exactly `sqrt(2) × 0.0003 × 0.0005`. Perturbations of 10⁻¹⁰ m to opposite sides of the wall-ownership boundary produce a displacement jump of **2.12132076782×10⁻⁷ m**.

This jump is imposed by the transfer, not caused by the local solver's residual. Refining the local T10 mesh cannot make the prescribed trace continuous. In addition, fixing every translation through thickness suppresses the thickness-normal contraction that a plane-stress shell leaves unresolved. Rigid-motion success therefore does not establish general transfer validity or absence of artificial stiffness.

The box full-solid suite detects up to 202 multiply mapped cut nodes and about **4.28×10⁻⁹ m** competing-wall displacement in its small-load fields. Its selected paths can agree while its cut remains unverified. The diagnostic intentionally records both observations.

A validated directional/mixed boundary constraint formulation and a physically consistent junction reconstruction are required. A thickness-strain formula may address a particular uniform state, but cannot be assumed to resolve arbitrary junction bending/shear fields. No arbitrary averaging, artificial tolerance relaxation or removal of cut peaks was introduced. For methodological comparison, the [shell-to-solid submodel theory](https://docs.software.vt.edu/abaqusv2025/English/SIMACAETHERefMap/simathe-c-submodeling.htm) uses a central thickness zone for normal constraints and directional restraints elsewhere. Ergaster has not implemented or claimed equivalence to that method.

### Local refinement and support transfer

Local NumericalEvidence is evaluated separately for every parent/cut sequence. Some selected paths converge, including the fine-parent box support paths, but **not every required sequence passes**. Examples include an oscillatory flat-bending load path, a diverging flat-combined near-cut path, and sequences whose changes are small but do not establish the existing confidence/trend criteria. Existing tolerances and confidence semantics were retained.

The flat-bending raw local peak grows from about 32.5 MPa to 92.5 MPa over a near-cut refinement while the full-solid fine peak is about 36.3 MPa. That discrepancy is retained; the selected path is not substituted for the raw peak. A suspected transfer-boundary artifact is not proof of physical pad failure or permission to certify it away.

Canonical support-end force/moment and selected-path comparisons pass the stated comparison bounds. General support transfer nevertheless remains **unverified** because all-component through-thickness restraint, junction compatibility and complete local refinement have not been established. The finite-sleeve Box investigation below is a separate, more demanding support case.

### Phase 22 canonical regression and performance

The original canonical case is unchanged at **0.749127%** local linearized stress discrepancy. Its previous 5% test assertion was tightened to **0.75%**, not loosened. The full fine model has 84,099 DOFs; shell plus local model has 156 + 18,207 DOFs: **4.57981× fewer combined DOFs**.

The current CPU run measured 19.5306 s for full fine T10 and approximately 1.4855 s for shell plus local T10, **13.1476× faster**. Fine local mesh generation was 2.352 ms, boundary mapping 54.21 µs, assembly 58.99 ms, linear solve 1.4135 s and recovery 6.617 ms. These are observed wall times on the DGX Spark while other validation was running, not an isolated statistical speedup study. The immutable numerical comparison and DOF counts are the stronger evidence. No nonlinear-shell performance is reported because Part B did not start.

### 139.104 g Box re-evaluation

The known Box is W=25, H=51.4, tw=tf=1.4 mm, length 250 mm, mass 139.104 g, with the Campaign material E=69 GPa, nu=0.33 and density=2700 kg/m³. It retains the Phase 22 10 mm remote load pads and prescribed rigid support sleeve (`phase22-10mm-remote-pad-and-sleeve-v1`). The load resultant is 1,000 N in each investigated direction. This is a selected boundary investigation, not automatic promotion from a certified new-fixture global gate.

The global shell was solved at 5 and 2.5 mm. Fresh eigenvalue studies used 10, 5 and 2.5 mm with four requested modes and the unchanged Phase 20 cluster/eigenspace tracking. Every recreated local parent reproduced the saved global maximum displacement/stress with zero reported relative change.

| Case | Finest global max displacement | Shell raw centroid peak | Nominal support estimate | Finest tracked buckling factor | Buckling evidence |
|---|---:|---:|---:|---:|---|
| Vertical | 1.02349 mm | 110.145 MPa | 87.475 MPa | 14.9470 | SUPPORT_ZONE_MODE, POOR, unverified |
| Lateral | 3.14251 mm | 181.710 MPa | 132.894 MPa | 3.00142 | TRACKED, FAIR, unverified |

The vertical critical mode has **87.46% support-zone modal field norm** and 93.99% section distortion. Its eigenvalue is retained; it is not discarded to manufacture a structural buckling pass. The lateral mode has 62.29% support-zone participation, below the existing dominance threshold, but its refinement evidence still fails complete acceptance. These are eigenvalue factors, not nonlinear critical loads.

The local T10 studies use 30, 60 and 100 mm retained spans, with requested local mesh sizes 12, 8 and 6 mm. Load-region metrics use x=240–250 mm; support-region metrics use x=10–20 mm. They are volume-weighted centroid regional VM statistics, distinct from the global quadrature peak. The table gives the **finest available** result, not uniformly converged meshes:

| Case / zone | Span | Finest h | Regional mean / maximum MPa | Raw global peak MPa | Normalized force / moment discrepancy |
|---|---:|---:|---:|---:|---:|
| Vertical / load | 30 mm | 6 mm | 6.193 / 12.656 | 227.814 | 0.000052% / 0.000121% |
| Vertical / load | 60 mm | 8 mm | 6.171 / 13.193 | 80.671 | 0.000072% / 0.000056% |
| Vertical / load | 100 mm | 8 mm | 6.260 / 13.355 | 98.803 | 0.000059% / 0.000014% |
| Vertical / support | 30 mm | 6 mm | 45.098 / 79.424 | 444.916 | 5.474% / 15.480% |
| Vertical / support | 60 mm | 8 mm | 50.228 / 87.217 | 142.225 | 2.823% / 2.431% |
| Vertical / support | 100 mm | 8 mm | 51.136 / 88.442 | 120.529 | 2.340% / 0.534% |
| Lateral / load | 30 mm | 6 mm | 14.720 / 38.690 | 707.214 | 0.000279% / 0.000819% |
| Lateral / load | 60 mm | 8 mm | 14.479 / 32.960 | 222.728 | 0.000033% / 0.000277% |
| Lateral / load | 100 mm | 8 mm | 14.543 / 32.942 | 236.588 | 0.000080% / 0.000086% |
| Lateral / support | 30 mm | 6 mm | 82.679 / 128.059 | 796.072 | 7.393% / 14.761% |
| Lateral / support | 60 mm | 8 mm | 92.768 / 140.651 | 284.300 | 3.055% / 2.316% |
| Lateral / support | 100 mm | 8 mm | 94.628 / 143.688 | 260.529 | 2.251% / 0.359% |

The normalized force discrepancy uses the force-and-moment scale defined above, not simply |delta F|/|F|. For example, the vertical 30 mm support model reacts −580.14 N against −1,000 N globally: about **42% of the applied shear**, despite the normalized 5.474% figure. Its local moment is 185.94 N·m against 220 N·m globally. Moving the cut to 100 mm improves these numbers, but the available 8 mm model still reacts −877.60 N against −1,000 N; a passing normalized residual alone cannot establish transfer validity or remove this discrepancy.

For an actual cut comparison, use the **common requested 8 mm mesh**, rather than comparing the differently refined rows above. The regional mean spread relative to the far cut is 1.42% / 1.17% for vertical/lateral load regions, and **6.75% / 7.05% for support regions**. Actual axial mesh spacing and centroid-selected region measure change with span (the 100 mm model's selected measure is about 2.56% greater), so these are bounded cut/mesh sensitivity observations, not an isolated cut-error estimate. Support cut closure does not pass.

The 30 mm load-region mean has verified three-level local NumericalEvidence in both directions. Its junction and hotspot gates remain unverified. The 30 mm support sequence fails local verification and interface balance. All 60 mm fine solves hit the 118 s cooperative cancellation limit; all 100 mm fine attempts hit the existing 24-million-scalar-nonzero bound. Those missing third levels remain unverified, not physical failure. No limit or tolerance was relaxed.

Competing wall traces occur throughout the investigation, reaching **0.836 micrometres** disagreement. The 30 and 60 mm cuts intersect the declared boundary zones; the 100 mm cuts do not, but still have junction ambiguity. All raw peaks are retained. A lower regional mean or a more distant cut is not a local certificate, and these results do not prove that the physical fixture itself fails.

**139 g Box status: NOT RECERTIFIED — GLOBAL_UNVERIFIED_LOCAL_UNVERIFIED.** No nonlinear result or certification change is claimed. The corrected investigation completed in **942.39 s (15.71 min)**; including the two session-budget setup attempts, recorded execution totaled **22.06 min**. It completed within its 25-minute corrected-run budget. There was no new long campaign.

AUTO selected the existing CUDA backend on NVIDIA GB10 for the substantial local solves. For the 30 mm vertical load model at 6 mm, 139,392 DOFs took 0.019 s mesh generation, 0.609 s assembly, 40.699 s linear solve and 0.054 s recovery under concurrent validation load. No full fine 139 g Box solid or nonlinear-shell speedup is claimed.

### Part A decision

| Gate | Outcome |
|---|---|
| Full-solid load/support/combined/corner reference suite | Executed; selected-path comparisons within declared bounds |
| Cut-location comparison | PASS for the canonical selected paths; not a universal cut certificate |
| Global-mesh sensitivity comparison | PASS for the two tested canonical shell resolutions |
| Support transfer | Canonical equilibrium comparisons pass; general support closure FAIL / UNVERIFIED |
| Shell-junction transfer | FAIL / JUNCTION_MAPPING_UNVERIFIED; analytical incompatible-trace counterexample |
| Complete local refinement closure | FAIL / LOCAL_REFINEMENT_UNVERIFIED |
| Phase 22 canonical tolerance | PASS, 0.749127%, guard tightened to 0.75% |
| **SUBMODEL VALIDATION READY** | **NO** |

The genuine interface-resultant implementation issue was corrected and the comparison suite repeated. The remaining junction/constraint issue requires a new, validated transfer formulation. In accordance with the user's explicit stop condition, nonlinear shell development did not proceed.

## PART B — NONLINEAR SHELL / POSTBUCKLING

**NOT STARTED: prerequisite Part A gate failed.**

No new nonlinear shell formulation, consistent tangent, load/displacement/arc-length shell driver, snap-through path, imperfection field, cluster-based imperfection sampling, nonlinear critical factor or elastic postbuckling certificate is claimed. Consequently nonlinear-shell objectivity, tangent error, linear-limit error, canonical errors, eigen/nonlinear knockdown and imperfection sensitivity are **NOT TESTED / NOT APPLICABLE**, not PASS.

The existing nonlinear solid Newton/adaptive-step/rollback/line-search infrastructure, linear MITC4 shell, Phase 20 buckling cluster tracking and Phase 22 load/support model are preserved. Existing nonlinear solid regression success must not be mistaken for new nonlinear shell validation. No nonlinear AutoDesign finalist promotion was enabled, and no nonlinear global-to-local coupling approximation was introduced. I-beam/Channel nonlinear finalist runs were not started after the failed prerequisite gate. The 139 g Box remains an explicitly selected Part A investigation.

## Regression, sanitizers and CUDA

| Check | Result |
|---|---|
| GCC C17 release core | **PASS**, all 72 core executables |
| Release API/workflows | **PASS**, 23 Python workflows; API v2 remains 260 tools |
| Release native UI | **PASS**, eight acceptance domains in both dark/light themes |
| Clang 18 ASan + UBSan core | **PASS**, all 72 executables, zero sanitizer diagnostics |
| ASan + UBSan workflows/native UI | **PASS**, all 23 workflows, eight dark native acceptance domains |
| CUDA matrix | **PASS**, 37 records including forced-CUDA T10, boundary/submodel and closure tests |
| CUDA device sanitizers | **PASS**, memcheck, racecheck, initcheck and synccheck on the established sparse/compute/SST cases |
| Canonical full-solid/submodel regression | **PASS** in release and ASan + UBSan; 0.75% guard, storage round-trip/corruption rejection |
| Portability/vendor/generated records/shaders | **PASS** |

The established practical sanitizer configuration uses the existing Clang 18 runtime under `tmp/clang-runtime`, `-O1 -fno-omit-frame-pointer -fsanitize=address,undefined`, `ASAN_OPTIONS=detect_stack_use_after_return=1:halt_on_error=1`, and `UBSAN_OPTIONS=halt_on_error=1`. No suppression or scientific tolerance relaxation was added. An initial strict Clang build rejected misleading indentation in the new section-action loop; formatting was corrected before the successful full core run.

The release matrix retains its actual run-start source fingerprint. The final mapping-test backend wrapper, model-card/UI text and conservative Python gate checks received focused validation; the final-source sanitizer workflow and CUDA matrix then passed. This is an aggregate validation record, not a claim that every earlier invocation used byte-identical source. The final source digest is `5f9e4acd3d75afc3d2fa4230aa2f334aeab45e78d119188738030cd90fd8abdf`, corresponding to implementation commit `4cf96eac63b71eb10ba776a0df109f78b853e354`.

Sanitized API workflows ran concurrently with CUDA using an otherwise identical copy of `tools/validate.py`, with a wait inserted before native appearance tests. Native UI runs were serialized to preserve shared appearance state. All check outcomes, source digests where supplied, timings and log hashes are retained in the [validation ledger](evidence/phase23-validation.json); the [release](evidence/phase23-regression-release.txt), [sanitized workflow](evidence/phase23-regression-sanitize.txt) and [CUDA](evidence/phase23-regression-cuda.txt) stage logs record actual completion.

These checks preserve Beam/Shell/T4/T10, existing nonlinear solids and plasticity, modal/buckling cluster tracking, AutoDesign, CFD/RANS/compressible, optional CUDA, API v2 and the Phase 16.1 UI. Linux on the DGX Spark was tested; native macOS was not. Functional regression PASS does not change the failed Part A scientific gate.

## Dependencies and compatibility

**Production dependencies added: NONE.** All C implementation remains project-owned C17; Python investigation/ledger tools use the standard library. Existing optional CUDA sparse solves and AUTO policy are reused. No FEM framework, nonlinear solver package or new CUDA physics kernel was added. Engineering API remains v2, and Phase 16.1 navigation is preserved. Only the submodel companion format advances to LABSUB02 with explicit old-result rejection.

## Reproduction and evidence

```sh
make -j4 all test-submodel-closure build/release/bench_phase22 build/release/bench_phase23_submodel
build/release/bench_phase22
build/release/bench_phase23_submodel 0 0 > tmp/phase23-flat-bending.jsonl
build/release/bench_phase23_submodel 0 1 > tmp/phase23-flat-combined.jsonl
build/release/bench_phase23_submodel 1 1 > tmp/phase23-box-combined.jsonl
python3 tools/autodesign/submodel_validation.py tmp/phase23-flat-bending.jsonl tmp/phase23-flat-combined.jsonl tmp/phase23-box-combined.jsonl --output tmp/phase23-budget.json
python3 tests/test_submodel_validation.py
python3 tests/test_local_verification.py
make CUDA=1 -j4 all
python3 tools/autodesign/phase23_box_recheck.py --output tmp/phase23-box-new --minutes 25
```

Use a fresh Box output directory. Every local cut uses an isolated host and respects existing session/solve limits. Two earlier investigation attempts exhausted the eight-experiment session budget; those execution errors were not treated as physical failure. The corrected run recreates and checks its global parent for every cut.

Archived evidence:

- [Flat bending matrix](evidence/phase23-flat-bending.jsonl), [flat combined matrix](evidence/phase23-flat-combined.jsonl), [box corner matrix](evidence/phase23-box-combined.jsonl).
- [Independent error budget and gate](evidence/phase23-error-budget.json), [all 108 before/after interface comparisons](evidence/phase23-interface-comparison.json).
- [Kinematics and junction counterexample](evidence/phase23-kinematics.txt), [sanitized kinematics](evidence/phase23-kinematics-sanitize.txt).
- [Canonical regression/performance](evidence/phase23-canonical.txt), [sanitized canonical regression](evidence/phase23-canonical-sanitize.txt).
- [139 g Box raw API evidence](evidence/phase23-box139.json), [Box summary with raw interface resultants and common-mesh comparisons](evidence/phase23-box139-summary.json).
- [Final source fingerprint](evidence/phase23-source.json), [validation ledger](evidence/phase23-validation.json).

The JSONL canonical matrices describe fixture/parent/cut/mesh cohorts; immutable production submodel results and the Box API evidence carry the parent revision, definition/mesh and transfer identities. The fixture ledger is an offline validation artifact, not an arbitrary-design certificate.

## GIT

- Starting clean `main`: `4a9a9967e1e14bfab07601f79fc8ca7e067a2e58`.
- Implementation/tests/tools: `4cf96eac63b71eb10ba776a0df109f78b853e354` — Diagnose shell-to-solid cut incompatibility and correct interface resultants.
- Report and archived evidence: this documentation commit; obtain its exact hash with `git log -1 --format=%H -- docs/PHASE23_NONLINEAR_SHELL_POSTBUCKLING_REPORT.md`.
- Final hash and clean-tree check are reported in the task completion message. No push or branch change was performed.

## Next recommendation

Close Part A before any nonlinear shell work: design and verify directional/mixed shell-to-solid cut constraints, reconstruct compatible intersecting-wall traces without gaps/overlaps or arbitrary averaging, and rerun the independent global/cut/local/full-solid axes. Require uniform axial/Poisson and bending/shear junction patch tests, preserved rigid fields, interface work/resultants and finite-sleeve support validation. Only after the full gate passes should the requested nonlinear shell and continuation work resume. No Phase 24 work was started.
