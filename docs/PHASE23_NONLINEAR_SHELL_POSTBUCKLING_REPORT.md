# Phase 23 continuation — compatible transfer and remaining validation gate

**Historical Phase 23 continuation gate: NO. Part B was not implemented.**

**Latest bounded Phase 23B transfer gate: YES.** The physical clear-web and work-conjugate offset correction closes the selected I-junction interface tests below 5%, with unchanged Channel/canonical regressions. This does not certify all local hotspots or the 139 g Box. See [Phase 23B handoff](PHASE23B_IBEAM_JUNCTION_CLOSURE_HANDOFF.md); the earlier findings below remain the historical record.

The subsequent bounded [Phase 23A investigation and Claude handoff](PHASE23A_SUBMODEL_CLOSURE_HANDOFF.md)
reproduces the 6.22–9.08% I-beam discrepancy, isolates its strong-axis moment
component, and proves a source-section stiffness mismatch with a manufactured
bending test. It rules out moment-reference and solid action-counting errors,
adds bounded Channel refinement evidence, and retains the gate at **NO**.
No production physics or acceptance tolerance was changed by that audit.

The original nearest-wall ownership jump is removed by a common junction reconstruction. This continuation also found and fixed a separate support-mesh defect: finite sleeves could acquire different effective lengths as the axial mesh changed. These are substantial corrections, but they do not close the I/Channel source-model, interface and complete refinement gates. No general submodel certificate, nonlinear shell capability or recertification of the 139 g Box is claimed.

The [previous Phase 23 report is preserved verbatim](evidence/phase23-first-attempt-report.md), along with its 9 full-solid references, 108 local solves and original artifacts. Its decision to stop at Part A was scientifically correct. The [pre-implementation mathematical audit](PHASE23_TRANSFER_CONTINUATION_AUDIT.md) records the continuation's equations and numerical counterexample before production changes.

## Baseline

The first successful repository command was `git rev-parse HEAD`:
**`4b84bf01d262e3a7b57f3e1f29caf2e5d8f632ad`**, clean `main`.
Work remained on `main` in `/data/lab`, with scratch in `/data/lab/tmp`.
Neither `/data/ai` nor `/data/monitoring` was modified. No secondary repository,
external FEM package, production dependency or new solver framework was added.

## PART A — compatible global-to-local submodeling

### Audit and before/after kinematics

The rectangular MITC4 shell stores global translation and infinitesimal rotation at each node. Its frame follows the extrusion, in-wall direction and their cross product. Wall thickness is symmetric about the midsurface. Incident wall endpoints share actual source node indices and six DOFs. The old mapping bilinearly interpolated each wall separately, reconstructed `u_mid + theta × offset`, and chose the nearest wall. The solid node bitmap prevented duplicate scalar writes, but the parent displacement trace was multivalued and its ownership could switch discontinuously.

For the 60 × 12 × 16 mm Box with 2 mm walls, prescribe
`u=(.001*x,-.0003*y,-.0003*z)`, theta=0. At `(30,5.5,7.5) mm`:

| Quantity | Displacement in micrometres |
|---|---|
| Side-wall reconstruction | (30, −1.50, −2.25) |
| Top-wall reconstruction | (30, −1.65, −2.10) |
| Top minus side | (0, −0.15, +0.15) |
| Compatible common field | (30, −1.65, −2.25) |

The old competing-wall mismatch is **2.12132034356e−7 m**. The old one-sided ownership jump is **2.12132076782e−7 m**. With the common reconstruction, the same two perturbed points differ by **8.48528134512e−14 m**, the analytical field variation over their separation. Original wall disagreement remains in evidence; it is not relabeled as a solver error or erased.

### Common junction formulation

At an actual shared junction line, interpolate `u_J` and `theta_J`. For each incident branch, extract its one-sided midsurface translation derivative `g_w` in the outward transverse direction `v_w`. Determine the transverse correction B from

`min_B sum_w t_w ||B v_w − (g_w − theta_J × v_w)||²`.

The weights are incident physical thicknesses, not node counts. A bounded 2 × 2 normal system uses the idealization's transverse frame. The common field is

`u(P) = u_J + theta_J × r + B r`, with r transverse to the junction line.

This fixes line translation exactly and reproduces infinitesimal rigid modes algebraically. At two nonparallel branches the translation gradients determine the transverse jet; a zero fit residual there does **not** prove compatibility with every original director constraint. The original disagreement and resulting correction must also be inspected. At three-branch I junctions the least-squares residual retains incompatible opposite flange gradients. An intentional conflicting-gradient test produces residual **8.16496580928e−4**, which remains unverified.

The common field occupies radius `t_max / min(nonzero |sin incident angle|)`. A cubic smoothstep transitions to the original single-wall field out to twice that radius. This explicit interpolation neighborhood covers the overlap; it is **not** a Saint-Venant distance or a three-dimensional joint constitutive model. Current native families are orthogonal. Ambiguous shared topology, rank deficiency and overlapping junction neighborhoods reject with `JUNCTION_AMBIGUOUS`; no arbitrary wall order resolves them.

Box/I/Channel translation, rotation, combined rigid motion, membrane, bending, shear and torsion-like patch fields reproduce the specified analytical field to **4.47028007668e−19 m**. Reversing element order gives **zero measured change**. Reconstructed rigid symmetric strain is **6.66133814775e−16**. These are linear/infinitesimal transfer tests, not finite-rotation nonlinear shell objectivity.

### Explicit cut and support policies

The existing grouped `structural.submodel.set` tool adds `cut_policy`:

| Policy | Prescribed field | Complementary behavior / scope |
|---|---|---|
| 0 Full displacement | All three translations from the common reconstruction | Default; preserves the flat Phase 22 canonical case |
| 1 Directional | All translations in the central 10% thickness band and junction patch; wall-tangential components elsewhere | Experimental; axis-aligned normals; released normal direction has zero natural traction; normal anchors required |
| 2 Mixed support end | Extrusion-axis displacement on the cut | Experimental; transverse force and axial torque from discrete global section actions, distributed by existing consistent face quadrature; requires retained support, axis-aligned extrusion and unloaded global mesh row |

Policy 2 leaves axial force and bending moments as reactions to be checked. A transverse force closing by construction does not prove moment, displacement or stress agreement. Load-end studies use policy 0 or 1; the mixed policy does not add arbitrary reference pins. Existing rigid-mode support checks reject underconstraint. Retained physical supports remain independent from cut prescriptions; shell rotation constraints are not copied as extra solid nodal constraints.

The implementation reuses the current SPD solver and CUDA path. No general directional MPC system, contact hardware or second nonlinear driver was added. Unsupported orientations/cuts fail explicitly. A methodological comparison is the [primary shell-to-solid theory](https://docs.software.vt.edu/abaqusv2025/English/SIMACAETHERefMap/simathe-c-submodeling.htm); Ergaster does not claim equivalence to another implementation.

### Support geometry must conform to the mesh

The first padded full-solid ladder exposed a **30.47%** last-step support-probe displacement change. Its requested sleeve ended at x=6 mm, but the 4 mm uniform sweep had no facet-corner layer there. The effective support ended at x=4 mm; the 3 mm mesh represented the intended 6 mm sleeve. Quadratic midside nodes did not cure the facet-selection defect.

Mesher version **3** inserts selected axial support boundaries in native axis-aligned extrusions. It snaps only within the declared selection tolerance and only to an actually selectable layer. Normal plane supports are included. Support selection geometry now participates in the mesh-cache key. Tests verify the selected sleeve reach at 6 and 7 mm and cache invalidation when the boundary changes. Prescribed values/temperature do not become geometric cache dependencies. Node and nonzero limits are unchanged. Oblique extrusion/box intersections remain outside this bounded insertion scheme.

The result API and text publication metadata had an additional hard-coded mesher label of 2. The metadata correction records solid mesher 3 (reduced mesher remains 2) and preserves the recorded version when results are loaded. Archived pre-correction outputs are intentionally not rewritten: their solid `mesher_version: 2` label is a known reporting defect, including the aligned runs whose geometry already uses the support-station fix. Geometry/mesh hashes and the before/after selected-support checks identify those runs; a changed label is not presented as a new numerical solve.

The padded references were rerun. Their last-step support stress/displacement changes are now **0.925% / 1.325%**, instead of the former unconverged displacement comparison. Pre-fix padded data are retained and explicitly marked superseded in the comparison ledger.

### Full-solid references, cuts and refinement matrix

This continuation executed **30 full-solid T10 solves and 306 local T10 solves**, including the repeated padded references after the support fix. Repeated policy runs intentionally share geometry; these counts are executions, not 30 unique geometries. They supplement the preserved original Phase 23 suite.

The native full-solid fixtures include Box, I and asymmetric Channel sections, plus a finite-pad/sleeve Box. I/Channel CAD is constructed as the actual polygon, not the former rectangular test-helper proxy. Solid junction volume is generated once from the section polygon; walls are not independently meshed and overlapped.

All members are 60 mm long, 12 mm wide, 16 mm deep, with 2 mm walls, E=200 GPa, nu=0.3 and density=7800 kg/m³. Combined end loading is Fz=−10 N and My=0.2 N·m. The padded case has a 6 mm physical pad/sleeve. Shell and solid use the same resultant/reference and support definition, with dimensional shell/solid traction descriptions documented separately.

Each complete policy/role matrix has two shell meshes (6 and 3 mm), three retained spans (18, 30 and 42 mm), and three local meshes (6, 4 and 3 mm). Three full-solid resolutions supply the reference ladder. Fixed physical linearized paths are x=48 mm at the load end and x=12 mm at the support end, y=2 mm, z=6–8 mm. These are away from the sharp inner corner; raw quadrature peaks remain separate. Displacement uses actual T10 shape interpolation. Energy is recorded, but different retained volumes are not compared as though they were the same domain.

The table reports maxima over the **fine parent/fine local, three-cut** comparisons. It reports measured discrepancies, not certified accuracy bounds. Padded rows use the corrected support mesh.

| Fixture / policy / region | Selected stress vs full solid | Probe displacement vs full solid | Normalized force discrepancy | Moment discrepancy |
|---|---:|---:|---:|---:|
| Box / full / load | 1.191% | 2.074% | <0.00001% | <0.00001% |
| Box / full / support | 2.180% | 3.641% | 1.527% | 1.091% |
| Padded Box / directional / load | 1.214% | 0.729% | <0.00001% | <0.00001% |
| Padded Box / directional / support | 1.531% | 0.989% | 0.224% | 1.460% |
| Padded Box / mixed / support | 0.418% | 4.197% | 0.009% | 2.149% |
| I / directional / support | 5.503% | 2.837% | 1.289% | 10.724% |
| I / mixed / support | 5.387% | 3.975% | 0.008% | 9.084% |
| Channel / directional / support | 3.676% | 7.181% | 4.090% | 4.778% |
| Channel / mixed / support | 6.774% | 10.397% | 0.016% | 3.380% |

Near-cut mixed results are not accepted merely because a farther cut performs well. Channel mixed support stress/displacement discrepancies decrease from **6.774% / 10.397%** at 18 mm to **1.075% / 2.373%** at 42 mm. Padded Box mixed displacement discrepancy decreases from **4.197%** to **0.029%**. The measured three-cut diagnostic recommends `CUT_TOO_CLOSE` for those near cuts and `CUT_ACCEPTABLE` for their stable farther pair; this is a diagnostic, not proof or a universal distance rule.

The [comparison ledger](evidence/phase23-continuation-comparison.json) retains the complete two-dimensional global/local matrix, selected metrics, raw peaks, energy, interface errors, projection information, cut recommendations and independent NumericalEvidence. For example, the Channel mixed support intermediate cut has selected stresses (MPa):

| Global h | Local 6 mm / 7,425 DOFs | Local 4 mm / 11,475 DOFs | Local 3 mm / 52,479 DOFs |
|---|---:|---:|---:|
| 6 mm | 2.004357 | 2.105686 | 2.116769 |
| 3 mm | 2.027459 | 2.131245 | 2.141147 |

Global-boundary and local discretization contributions are therefore distinguishable. Channel directional support changes by up to **4.58% stress / 6.00% displacement** between global meshes; mixed transfer reduces these observations to **2.23% / 2.85%**, but the Channel full-solid displacement reference still changes **3.37%** on its final step. It is not a fully closed reference. The unchanged NumericalEvidence criteria also withhold many local sequences (FAIR, oscillatory or insufficient confidence), even where selected values are close. No tolerance or confidence rule was relaxed.

### Separate source-model error

The current reduced I geometry integrates its web to flange midsurfaces. Relative to the exact native solid polygon, this includes overlapping flange/web material. Direct integration of the shell's represented section gives:

| Family | Shell / native area, mm² | Shell / native Iy, mm⁴ |
|---|---:|---:|
| Box | 96 / 96 | 2888 / 2944 |
| I | 76 / 72 | 2825.333 / 2656 |
| Channel | 72 / 72 | 2628 / 2656 |

The I source has **5.556% excess represented area and 6.375% excess Iy**. These are model-form differences, not local discretization errors. The I full-solid selected stress/displacement last-step changes are only **0.237% / 0.771%**, while the transfer still misses bending moment by up to 9.084% under the mixed policy. The section differences identify a genuine source-model limitation; they are not subtracted from, or asserted to explain exactly, the entire measured interface error. A scalar thickness/stiffness correction would not validate the local junction load path.

The error budget keeps global discretization, global model form, junction projection/transfer, local discretization and hotspot uncertainty separate. Mathematical continuity does not supply the missing three-dimensional joint stiffness or guarantee reaction agreement.

### Evidence, failure handling and compatibility

Transfer version **3 / LABSUB03** stores original wall mismatch, projected-node/incident-branch counts, fit residual, correction/radius, explicit cut policy, released DOFs, applied interface traction and signed half interface work. The corrected Phase 23 discrete section actions and centroid comparison are retained. Half reaction/traction work is a diagnostic; no universal artificial-energy threshold is invented.

For mixed cuts, the legacy API `local_reaction` resultant represents total interface action (constraint reaction plus applied complementary traction). The applied contribution is also exposed independently. Force normalization retains `max(|F|,|M|/section radius,1 N)`; moment normalization retains `max(|M|,0.001 N·m)`. Raw force components are reported alongside normalized errors, so moment scaling cannot conceal a large shear mismatch.

Single-result states remain conservative: `TRANSFER_EQUILIBRIUM_FAILED`, `JUNCTION_PROJECTION_UNVERIFIED`, legacy `JUNCTION_MAPPING_UNVERIFIED`, `CUT_LOCATION_SENSITIVE`, or `LOCAL_REFINEMENT_UNVERIFIED`. No single solve produces a general certificate. AutoDesign rejects projected-but-unverified local evidence and retains independent global/load/support/local gates. Cheap search does not acquire new expensive submodels. The API remains v2 with 260 tools; only an existing grouped record gains a field. The schema snapshot was reviewed and updated accordingly. The Phase 16.1 UI remains intact.

Tests cover distinct-node ambiguous junction topology, nonzero incompatible-gradient residual, unsupported mixed cuts, existing support-mechanism checks, stale parent behavior, persistence and corruption. Transfer provenance, cut selection and mixed quadrature survive **35 injected allocation failures**. Junction projection uses bounded stack storage; there is no new projection heap allocation. Mesh/source changes invalidate cached/provenance identities. Current forward-only records and old result rejection are documented in [load/boundary/submodeling](LOAD_BOUNDARY_SUBMODELING.md).

## 139.104 g Box re-evaluation

**Status: LOCAL_UNVERIFIED.** Geometry is W=25, H=51.4, tw=tf=1.4, L=250 mm; mass 139.104 g; E=69 GPa, nu=0.33, density 2700 kg/m³. The Phase 22 10 mm load pad and support sleeve are retained, with separate 1000 N vertical and lateral cases. The five bounded investigations took a summed **1973.94 s (32.90 minutes)**. They are preserved in the [candidate summary](evidence/phase23-continuation-box139-summary.json), including superseded support results, rather than replaced by a favorable subset.

| Global Shell quantity | Vertical | Lateral |
|---|---:|---:|
| Maximum displacement, mm | 1.023489 | 3.142508 |
| Raw maximum stress, MPa | 110.145429 | 181.709883 |
| First eigenvalue buckling factor | 14.947005 | 3.001425 |
| Mode classification | SUPPORT_ZONE_MODE | TRACKED |
| Support-region displacement norm fraction | 87.465% | 62.290% |
| Buckling evidence | POOR / unverified | FAIR / unverified |

The first four unstressed modal frequencies with these supports are **484.512713, 851.319715, 1354.864709 and 1920.446935 Hz**, with maximum eigen residual **9.526e−7**. This is solver evidence, not a modal mesh-convergence certificate. Phase 20 cluster handling is unchanged; the first eigenvalue is not skipped.

Final aligned support results using directional policy 1 are:

| Case / cut span / local h, mm | Regional mean / regional max / raw peak, MPa | Normalized force / moment discrepancy |
|---|---:|---:|
| Vertical / 30 / 6 | 52.038 / 147.907 / 171.238 | 0.06875% / 0.47765% |
| Vertical / 60 / 8 | 51.230 / 103.076 / 116.199 | 0.36221% / 0.03985% |
| Vertical / 100 / 8 | 51.245 / 100.818 / 112.924 | 0.34788% / 0.23884% |
| Lateral / 30 / 6 | 96.690 / 241.614 / 280.651 | 0.18819% / 0.56777% |
| Lateral / 60 / 8 | 95.488 / 167.773 / 191.880 | 0.77525% / 0.33332% |
| Lateral / 100 / 8 | 95.549 / 164.347 / 187.288 | 0.74403% / 0.85237% |

At the 30 mm cut and h=6 mm, the vertical shear reaction is **−1003.104 N against −1000 N**, versus −590.026 N before aligning the support sleeve. Moment discrepancy falls from approximately **16.01% to 0.478%**. This identifies a real geometry/selection defect rather than a tunable transfer tolerance. Both 30 mm three-level regional-mean sequences now pass their local NumericalEvidence check. The 60 and 100 mm h=6 mm attempts still exceed the existing 24 million nonzero / 150,000 node budgets respectively; those missing levels are not passes.

At common requested h=8 mm, the three-cut regional-mean stress spread is **0.3924% vertical / 0.0644% lateral**; the farther 60/100 mm pair changes **0.0295% / 0.0644%**. This is encouraging cut evidence for that selected mean, not closure of raw peaks or a common-location displacement metric. Maximum displacement over differently sized local domains is not compared as a cut-independent probe.

The finest 30 mm support corner selection gives vertical mean/max **85.861 / 137.909 MPa** and lateral **139.222 / 227.977 MPa**, over 143 elements with selected measure 1.65180e−8 m³. Centroid-selected regional measures can change with mesh; raw peaks are always retained. The lateral regional maxima exceed the **184 MPa** allowable. A converged mean does not waive these peaks, and the available constraint-edge evidence does not yet prove a converged physical failure either.

Independent aligned 30 mm/h=8 mm probes give:

| Case / region / cut policy | Mean / regional max / raw peak, MPa | Force / moment discrepancy |
|---|---:|---:|
| Vertical load / directional | 6.179 / 13.088 / 18.966 | 0.01117% / 0.01518% |
| Lateral load / directional | 14.639 / 33.538 / 51.683 | 0.04672% / 0.05625% |
| Vertical support / mixed | 50.542 / 101.403 / 114.756 | 0.01877% / 0.49087% |
| Lateral support / mixed | 94.008 / 167.259 / 191.523 | 0.04511% / 0.89306% |

Mixed transverse force matches by construction; the remaining force discrepancy includes unconstrained global-to-local axial consistency. Distributed applied-load conservation is near roundoff, which is distinct from the solved interface discrepancy in this table. The full-solid/reference, cut, projection, refinement and hotspot gates remain independent. No candidate was recertified, and no nonlinear finalist evaluation was run before Part A passed.

## PART B — nonlinear shell / postbuckling

**Not started.** Part A does not pass. No nonlinear MITC4 formulation, finite-rotation objectivity result, tangent consistency number, Newton shell path, displacement/arc-length control, snap-through, imperfection/cluster study, elastic postbuckling curve or nonlinear finalist certification is claimed. The existing nonlinear solid solver remains under regression; it is not presented as nonlinear shell capability.

## Part A decision

| Requirement | Decision |
|---|---|
| One compatible junction trace / exact infinitesimal rigid modes | PASS for supported native junction patch tests |
| No wall-order dependence / residual retained | PASS |
| Finite support sleeve geometry stable under meshing | Fixed; tested selected reach and cache invalidation |
| General support/junction force and moment transfer | NO: I interface moments remain outside the unchanged bound |
| Full-solid I/Channel closure | NO: source-model difference and Channel boundary/reference sensitivity remain |
| Cut independence | Bounded farther-pair diagnostics improve; near-cut mixed cases rejected |
| Global/local refinement closure for every required sequence | NO; missing confidence/fine levels are not passes |
| Raw peak / hotspot closure | NO; peaks remain separate and unwaived |
| **SUBMODEL VALIDATION READY** | **NO** |

## Validation, performance, dependencies and git

The Phase 22 canonical test still gives **0.749127%** local linearized-stress discrepancy; its unchanged assertion is `<0.75%`. The finest submodel uses **18,207 DOFs**, the global shell **156**, and the full fine solid **84,099**: **4.57981× fewer combined DOFs**. On this run, the full solve took **19.3306 s**, global shell **0.000891 s** and local solve **1.50926 s**, an observed **12.8004×** combined speed ratio. Concurrent regression affects timings; this is not an isolated hardware benchmark or GPU speedup. The three-level local refinement sequence cost approximately **1.5933 s**. Fine local generation/mapping/assembly/linear solve/recovery took **0.002335 / 0.000582 / 0.058020 / 1.43903 / 0.006668 s**. Remote load assembly averaged **0.776 microseconds/call**, and canonical mode-region sampling **32.260 microseconds/call**.

The 139 g Box 30 mm/h=6 mm aligned local solid has **164,736 DOFs / 36,864 tetrahedra**. With AUTO selecting the existing NVIDIA GB10 backend, vertical mesh/assembly/linear solve/recovery/mapping took **0.02285 / 0.74264 / 23.19273 / 0.06647 / 0.08496 s**; the lateral linear solve took **23.93122 s**. Projection used 728 cut nodes at two-branch corners; the largest correction was 0.283 micrometres vertical / 0.512 micrometres lateral. No CUDA physics kernel was added. CPU remains the canonical reference; no isolated CPU/CUDA speedup is claimed.

The **48-check release matrix passed**, including the full core, API v2/AutoDesign workflows and native UI acceptance. The **72-executable ASan/UBSan core passed** with `ASAN_OPTIONS=detect_stack_use_after_return=1:halt_on_error=1` and `UBSAN_OPTIONS=halt_on_error=1`, using the established Clang 18 runtime configuration, `-O1 -fno-omit-frame-pointer -fsanitize=address,undefined`, and no suppressions. The **38-check CUDA matrix passed**, including all four compute-sanitizer tools, forced-CUDA submodel transfer, debug and native UI checks. The **40-check sanitized workflow/native matrix also passed** (80 distinct release/sanitized matrix records after the eight shared script checks). The metadata correction passed fresh release, ASan/UBSan and CUDA builds, persistence/API checks, historical producer-version preservation and future-version rejection, forced-CUDA transfer, sanitized junction patches and the unchanged canonical stress assertion.

The complete matrices cover scientific source `0879ad8a73b9ce3170fc948ff04c447776496af9` (source digest `c9e8e9e59e3915016844e302a66e69377b1875833a7f3bbcad1d0f307795baad`). The subsequent producer-version correction changes only result metadata/persistence interpretation, not geometry, loads, equations or tolerances; it passed focused release, ASan/UBSan and CUDA rebuild/tests. This staged validation scope is retained explicitly rather than relabeling older runs as a later source digest. Linux/DGX native acceptance was run; macOS native acceptance was not run on this machine.

The [validation manifest](evidence/phase23-continuation-validation.json) records both source digests, individual outcomes, sanitizer options and log hashes. The [compressed log archive](evidence/phase23-continuation-validation-logs.tar.gz) preserves the full output, including the queued wrappers that serialize shared native appearance state. No test or scientific threshold was skipped or loosened to obtain a pass.

**New production dependencies: NONE.**

## Reproduction

Build `build/release/test_submodel_closure`, `build/release/test_submodel_transfer`, `build/release/bench_phase22` and `build/release/bench_phase23_submodel` with the existing Makefile. The benchmark arguments are `FAMILY CASE POLICY [ROLE]`: family 1/2/3 is Box/I/Channel; case 1 is combined loading and 2 adds the finite pad/sleeve; policies are the table above; optional role 0/1 is load/support. For example, `build/release/bench_phase23_submodel 1 2 1` runs the corrected padded Box matrix; `build/release/bench_phase23_submodel 2 1 2 1` runs mixed I support comparisons. Each emits JSONL measurements and independent local NumericalEvidence.

Regenerate the comparison ledger with `python3 docs/evidence/phase23-continuation-summarize.py docs/evidence --prefix phase23-continuation- --output tmp/phase23-continuation/comparison-reproduced.json`. The resulting file was checked byte-for-byte against the archived comparison.

For a fresh bounded candidate investigation, use `python3 tools/autodesign/phase23_box_recheck.py --exe build/cuda/labctl --output tmp/phase23-recheck-new --cut-policy 1 --support-only`. Use a new output directory. For mixed-support and load probes plus modal values, run separately with `--probe-only --cut-policy 2`, omitting `--support-only`. Full matrix commands remain `python3 tools/validate.py release`, the established sanitized `make all test` plus `python3 tools/validate.py sanitize --workflows-only`, and `python3 tools/validate_cuda.py`. Serialize native appearance writes as recorded in the archived wrappers.

## Git

| Commit | Scope |
|---|---|
| `4b84bf01d262e3a7b57f3e1f29caf2e5d8f632ad` | Exact accepted starting baseline |
| `ac858d428715ff74db8ef2af99f843b540c72350` | Compatible common junction reconstruction, bounded cut policies, evidence and tests |
| `0879ad8a73b9ce3170fc948ff04c447776496af9` | Support-conforming solid mesh/cache correction and regression |
| Final continuation commit (HEAD, hash supplied in handoff) | Producer-version metadata correction, focused validation, complete report and archived evidence |

All work remains on `main`. The prior Phase 23 report is preserved byte-for-byte; its SHA-256 is `11300788da7723fb442b530c0425506ce091e860a77ccc5cfbe775eb45138801`.

## Next recommendation

Close the remaining source-model and refinement gaps before nonlinear shells: use a mechanically consistent shell-junction offset/volume treatment and validate its section stiffness and interface virtual work against the native I solid. Then complete Channel global/full-solid refinement and the remaining local/cut/hotspot evidence. Do not hide these discrepancies with wall displacement averaging, scalar stiffness tuning or relaxed thresholds. No Phase 24 work was started.

## Phase 23C continuation (2026-10-18)

The earlier mandatory Part A stops are preserved above. Phase 23B closed the
bounded I-beam transfer defect; Phase 23C passes a permanent Box/I/Channel
transfer/cut/probe/staleness acceptance suite and classifies unresolved Channel
hotspots explicitly. The 139.104 g Box remains LOCAL_UNVERIFIED after fresh
bounded load/support refinement; it has not been recertified.

Phase 23C adds a bounded, objective corotational MITC4 elastic shell core through
the existing nonlinear driver, with load and prescribed-displacement stepping.
It does **not** add arc-length, imperfections, nonlinear buckling or postbuckling.
See [the exact formulation, validation and Claude handoff](PHASE23C_NONLINEAR_SHELL_CORE_HANDOFF.md).
