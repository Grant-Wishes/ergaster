# Phase 22 — Load introduction, boundary modeling and structural submodeling

The engineering model now owns the load application region, force/moment reference, coupling semantics, physical zone and local-result provenance. Global and local evidence remain separate. The implementation does not remove local peaks or discard inconvenient eigenvalues.

Exact starting commit, obtained with `git rev-parse HEAD` before the audit: **`6a7cc26ddfb9957a21433006dadc8c8b3685a4b3`**. Work remains on **main**. The Campaign 1 report's `8e25dc94c34935e653751e137043ce14707a15cb` is an earlier historical baseline, not the Phase 22 start.

## LOAD MODELING

The audit covered the Campaign 1 and Phase 19/20/21 reports, structural/shell/buckling/NumericalEvidence documentation, assembly, selectors, stress recovery, tracking, persistence, API, UI and AutoDesign source. Existing type-0 nodal splitting and reduced type-4 moment splitting are preserved as Direct legacy choices. Existing type-6 measure-distributed facet/edge loading was already materially better than arbitrary splitting; Phase 22 extends it rather than claiming it was absent.

New persistent `structural.boundary` definitions support uniform distributed resultant, remote force, remote moment, combined force/moment and planar compressive bearing. The project-owned weighted distributing formulation integrates FE shape functions against `F/A + omega × r`, with the continuum rotational measure tensor enforcing the requested moment. Beam coupling uses its generalized section forces; shell edge null couples use rotational DOFs. Unsupported rank/demand combinations fail explicitly.

Finite box pads are clipped geometrically against T10 faces, shell faces and free edges. The original element shapes are integrated over the clipped region. This correction was important: selecting only whole elements changed the effective pad size during refinement. A 2×2 mm interior pad with no selected mesh vertices now retains exactly 4×10⁻⁶ m² in Shell and T10.

See [formulation and API details](LOAD_BOUNDARY_SUBMODELING.md). All new production code is C17; no external FEM framework or package was introduced.

## SUPPORT MODELING

Fixed remains available. Added explicit pinned reduced point, global-axis roller, fixed region and remote prescribed rigid support. A rigid reference displacement/rotation maps to each supported node using `U + theta × (P−reference)`. This is an infinitely stiff support assumption, not unspecified contact hardware. General free-reference MPCs, flexible connectors and bolted/contact fixtures are outside the bounded implementation.

Support constraints remain strong nodal constraints; the actual represented sleeve extent needs mesh review. Reaction distributions are paged through API v2. Every inspected boundary reports force/moment resultants and whole-model force/moment equilibrium residuals. No user needs to manually enter support node IDs.

## LOAD/SUPPORT ZONES

Zones refer to actual engineering source definitions, with source ID, explicit physical reach and provenance. Load boxes retain physical geometry even when they cut elements. Support zones derive from constrained-node geometry. Overlap receives support precedence so modal participation is not double-counted.

The AutoDesign investigation uses a **10 mm remote load pad and 10 mm rigid support sleeve**. This changes the fixture assumption and invalidates reuse of the old nominal certification. A sleeve-edge singularity can still exist; the implementation exposes it rather than treating the improved input semantics as automatic physical realism.

## STRESS EVIDENCE

Raw peaks are retained. Shell N/M/Q and top/mid/bottom stresses remain distinct from visualization recovery. Solid raw VM peak inspection now includes quadrature locations. Regional area/volume-weighted statistics, probes and section-derived nominal stress remain available.

The new explicit solid stress path integrates the tensor into membrane and linear bending components, then evaluates fibre VM. NumericalEvidence can track this selected metric independently from the raw peak. Canonical bending demonstrates GOOD verified linearized-path evidence while a different, oscillating regional-mean metric remains FAIR and unverified. No metric is silently substituted for another.

Hotspot provenance includes global structure, load introduction, support zone and native geometric notch. The existing refinement sequence identifies suspected singularities; one result alone cannot prove one. A regression caught and corrected notch metadata overriding legacy peak-origin labels; those evidence channels now coexist.

## BUCKLING MODE REGIONS

Phase 20 canonical sampling and cluster/eigenspace tracking remain intact. New fields record load fraction, support fraction and section distortion fraction. The measure is a weighted modal displacement norm, not strain energy; the Campaign 1 description of its legacy `load_zone_energy` field as strain energy was imprecise.

≥80% load/support participation yields separate LOAD_ZONE_MODE / SUPPORT_ZONE_MODE evidence. Section distortion is the residual after a rigid-section least-squares projection. High local participation does not prove a mathematical artifact. All calculated factors remain recorded, and the first mode is not automatically skipped. A later structural mode cannot earn a global pass until the fixture interpretation is independently established; the present finalist evidence does not establish that exemption.

## SUBMODELING

First-class definitions connect an immutable static Beam/Shell result to a partial native-extrusion T10 region. Load end, support end and an interior span containing flange/web junctions are supported. Local mesh density is independent of the global mesh. Cut-boundary mapping, conflicting constraints, parent identity, generation budgets and solver failures are checked.

The local result records parent study/revision, mesh and definition hashes, transfer version/hash, mapping count, offset and time, interface reactions and global section resultants. Stale parent definitions invalidate the result. Changed local transfer definitions are reported stale on inspection. Checksummed companion persistence round-trips and corruption is rejected.

The existing Phase 17 solver and AUTO backend policy are reused. A separate test explicitly forces CUDA for local T10. No new CUDA physics kernels were added.

Engineering API v2 provides grouped boundary definitions/resultants/reactions, region inspection, stress paths, submodel definitions/solve/result inspection and local NumericalEvidence. The schema contains 260 unique tools. Phase 16.1 controls remain in place, with focused load application/support choices, local-study creation and Global/Load zone/Support zone/Local submodel analysis scopes. Model Cards explain distributing coupling, load-introduction stress and global-local limits.

## SHELL→SOLID TRANSFER

The map is `u_solid(P)=sum(N*u_mid)+sum(N*theta) × (P−P_mid)`. It includes the actual through-thickness offset. Shell junction footprint extrapolation is bounded by declared wall thickness; it is documented and requires interface-location checks. Beam transfer uses linearly interpolated generalized fields and rigid-section kinematics.

The rigid translation/rotation patch error is **2.48×10⁻¹⁹ m**. The pure-bending local sequence approaches a full fine T10 reference: linearized stress error decreases **2.987% → 1.382% → 0.749%**. The full reference also matches beam theory at the central path. The finest local interface moment discrepancy is about **1.20%**, below the explicit 5% acceptance bound. Matched load-end and support-end T10 submodels also agree with the full fine solid: **0.00652%** and **0.2933%** linearized-stress error respectively. Load-end force/moment discrepancies are below 10⁻⁷; support-end discrepancies are **0.0577% force / 0.2262% moment**. Beam→T10 axial transfer is independently exercised; its approximately 4.5–4.7% discrepancy is exposed rather than hidden.

## VALIDATION

The canonical test suite covers remote force, remote moment, combined eccentric force/moment, distributed resultant, reaction force/moment equilibrium, fixed/pin/roller/remote kinematics, interior clipped pads, compressive bearing and tensile rejection, rigid shell transfer, Beam/Shell local solves, stale parent rejection, local persistence and corrupted provenance, refinement and full-solid comparison.

Saint-Venant comparison: a point-loaded and distributed-loaded 80 mm member both give **100,000 Pa** mean axial stress in the interior. Interior displacement is **1.98140714×10⁻⁸ vs 1.98140711×10⁻⁸ m**. Their raw peaks differ markedly: **3.3548 MPa vs 0.10668 MPa**. This demonstrates equivalent far-field response without asserting equivalence of local stress.

Across the twelve force/moment cases, the largest normalized load-transfer errors are **5.42×10⁻¹⁵ force / 6.47×10⁻¹⁶ moment**. The largest solved reaction residuals are **1.93×10⁻⁷ force / 1.82×10⁻⁹ moment**, normalized by `max(resultant norm, 1 N or 1 Nm)`; iterative solve residuals, especially pure-moment cases, are distinct from assembly conservation. The clipped interior-pad cases conserve force/moment to at most **2.66×10⁻¹⁵ / 1.30×10⁻¹⁷**. [Boundary measurements](evidence/phase22-boundary.txt), [forced-CUDA measurements](evidence/phase22-boundary-cuda.txt), [CPU benchmark](evidence/phase22-benchmark.txt) and [sanitized benchmark](evidence/phase22-benchmark-sanitize.txt) retain the numerical results. The protocol test exposed duplicate registry names during development; result tools were renamed to `structural.boundary.resultants` and `structural.submodel.result.inspect`, leaving generated definition inspection distinct. API v2 schema freeze includes unique registry names. A sanitizer benchmark also exposed padding-sensitive parent fingerprints; canonical persisted-field serialization replaced raw struct hashing, and round-trip plus corruption checks then passed under both GCC and Clang sanitizers.

| Validation | Result |
|---|---|
| Strict C17 GCC release build and full regression | PASS: 71 core executables, 22 Python workflows, 16 dark/light native acceptance runs, generator/vendor/portability checks |
| Clang 18 ASan + UBSan core | PASS aggregate: all 71 core executables covered; zero sanitizer diagnostics |
| ASan + UBSan workflows and native UI | PASS: all 22 Python workflows, eight dark native acceptance runs, generator/vendor/portability checks |
| CUDA matrix | PASS: 36 records including native physics, forced-CUDA local T10, 16 memcheck/racecheck/initcheck/synccheck combinations, debug CUDA build/API and dark/light structural/fluid UI |
| Canonical full-solid/submodel benchmark | PASS in release and ASan + UBSan; persistence corruption rejected |
| Final affected API/build checks | PASS in GCC, Clang sanitizer and CUDA builds |

The practical sanitizer configuration uses the existing Clang 18 runtime under `tmp/clang-runtime`, `-O1 -fno-omit-frame-pointer -fsanitize=address,undefined`, `ASAN_OPTIONS=detect_stack_use_after_return=1:halt_on_error=1` and `UBSAN_OPTIONS=halt_on_error=1`. No suppressions were added. The CPU-only sanitizer build skips its optional CUDA equivalence check; forced-CUDA validation covers that separately.

The initial sanitizer `make all test` exited 2 on the legacy shell peak-origin assertion described above. After correction, the affected shell/mode/boundary suites passed, and every initially unstarted core target completed, including allocation-failure injection. The canonical parent-hash correction passed sanitized benchmark storage round-trip/corruption tests. Final conservative gate checks and API wording changes received focused checks; the full matrices retain their actual source digests rather than being presented as identical-source reruns. This is an explicitly recorded aggregate validation, not a claim that the first invocation passed.

[Validation ledger](evidence/phase22-validation.json) records commands, configuration, source digests, 78 current workflow/check records, 36 CUDA records, coverage and log fingerprints. [Regression summary](evidence/phase22-regression.txt) preserves the results. Linux native UI was tested; native macOS was not run on this DGX Spark.

## PERFORMANCE

The canonical full fine T10 reference has **84,099 DOFs / 18,432 tetrahedra**. The finest local T10 has **18,207 DOFs / 3,840 tetrahedra**, plus **156 global shell DOFs**. Combined DOFs are **4.58× lower**. Representative CPU timings are approximately **19–20 s full fine** versus **1.5 s shell + local**, about **12.3× faster**, at 0.749% linearized-stress discrepancy. These are single-run release CPU solve measurements on this machine during validation, not isolated thermal/cache-controlled performance guarantees. Repeated remote assembly and 100 canonical sampling calls measure the small-operation overhead.

Remote assembly on the small canonical fixture costs about **0.77 microseconds/call**. Canonical region sampling/classification of a synthetic localized field costs about **32–33 microseconds/call**; its load fraction is 1.0. The finest canonical local mesh takes about **2.3 ms** to generate and **51 microseconds** to map; assembly is about **60 ms**, linear solve **1.5 s**, and recovery **6.6 ms**. The three local refinement solves together cost about **1.6 s**. Benchmark logs retain the measured breakdown. Large thin-section finalists still encounter existing sparse/node budgets; no budget was enlarged to force a result.

## AUTODESIGN IMPACT

`engineering_certificate` has separate global, load, support and submodel gates, plus `engineering_outcome` and `complete_verified`. Historical `verified` / FEASIBLE retain their nominal global scope for campaign replay; the new wider certificate cannot pass without local evidence. Promotion eligibility requires a competitive global pass with governing or uncertain local evidence. Cheap search candidates do not automatically run submodels.

The bounded investigation rechecks the known 139.104 g Box and archived lighter exploratory candidates relative to Campaign 1's certified winners: Box `box-6b61a8cc` (155.808 g), I-beam `ibeam-bb742b49` (155.168 g, lateral support stress blocker), and Channel `channel-f33907c7` (231.350 g). The 155.8 g Box is lighter than Campaign 1's 182.1 g winner, not lighter than the separate 139 g regression fixture.

The completed investigation retained six load cases across four designs. Static shell meshes were 10, 5 and 2.5 mm. Local T10 spans were 30 mm, refined independently at requested sizes 12, 6 and 3 mm. All six displacement sequences meet the 3% numerical criterion; this does **not** establish a complete global certificate, which also requires stress, modal and buckling evidence. The 2 mm campaign displacement limit applies to the vertical case, not every lateral displacement shown below.

| Candidate / case | Max displacement (mm) | Section-derived nominal stress (MPa) | Shell raw peak (MPa) | Finest tracked factor | Mode tracking / load, support norm fraction |
|---|---:|---:|---:|---:|---|
| box139 / vertical | 1.0235 | 87.475 | 110.145 | 14.9470 | SUPPORT_ZONE_MODE / 0.000%, 87.46% |
| box139 / lateral | 3.1425 | 132.894 | 181.710 | 3.0014 | TRACKED / 0.633%, 62.29% |
| box-6b61a8cc / vertical | 0.6813 | 63.400 | 82.569 | unresolved | 240 s solve cancelled; no accepted factor |
| box-6b61a8cc / lateral | 3.4073 | 136.442 | 180.090 | 2.0769 | TRACKED / 0.322%, 66.26% |
| ibeam-bb742b49 / lateral | 2.2214 | 162.482 | 173.520 | 5.5968 | TRACKED_CLUSTER / 0.019%, 61.10% |
| channel-f33907c7 / lateral | 1.8071 | 178.583 | 206.053 | unresolved | 240 s solve cancelled; no accepted factor |

The 139 g vertical mode is **87.46% support-region dominated**, with 93.99% section distortion. Its factor 14.947 is retained, not treated as a structural buckling pass. Lateral factors for Box139, the lighter Box and I-beam are tracked but remain FAIR/unverified over this bounded three-level sequence. I-beam cluster tracking remains active. The lighter Box vertical and Channel lateral buckling solves reached their 240 s budget. Cancellation is insufficient evidence, not physical failure.

Finest completed local mesh results follow. “Mean/max” are volume-weighted mean and raw **centroid** maximum in the explicitly selected pad (`x=240–250 mm`) or sleeve-adjacent member (`x=10–20 mm`) region. “All-local peak” includes the full submodel quadrature peak. It is preserved even when outside the selected metric region. Force/moment discrepancies compare the transferred interface with the global section.

| Candidate / case / region | Regional mean / max (MPa) | All-local raw peak (MPa) | Interface force / moment discrepancy | Local status |
|---|---:|---:|---:|---|
| box139 / vertical / load | 6.193 / 12.656 | 227.814 | 0.0005% / 4.510% | LOCAL_UNVERIFIED |
| box139 / vertical / support | 45.098 / 79.424 | 444.916 | 5.4509% / 15.830% | SUPPORT_TRANSFER_INVALID |
| box139 / lateral / load | 14.720 / 38.690 | 707.214 | 0.0013% / 4.612% | LOCAL_UNVERIFIED |
| box139 / lateral / support | 82.679 / 128.059 | 796.072 | 7.3662% / 15.067% | SUPPORT_TRANSFER_INVALID |
| box-6b61a8cc / vertical / load | 5.352 / 12.296 | 44.289 | 0.0006% / 4.445% | LOCAL_UNVERIFIED |
| box-6b61a8cc / vertical / support | 34.973 / 58.757 | 162.323 | 4.6936% / 16.661% | SUPPORT_TRANSFER_INVALID |
| box-6b61a8cc / lateral / load | 14.415 / 33.808 | 112.958 | 0.0019% / 4.805% | LOCAL_UNVERIFIED |
| box-6b61a8cc / lateral / support | 80.053 / 128.767 | 484.124 | 10.8572% / 13.825% | SUPPORT_TRANSFER_INVALID |
| ibeam-bb742b49 / lateral / load | 5.512 / 12.441 | 1204.196 | 0.0012% / 4.836% | LOCAL_UNVERIFIED |
| ibeam-bb742b49 / lateral / support | 55.677 / 142.405 | 1328.148 | 12.0166% / 13.284% | SUPPORT_TRANSFER_INVALID |
| channel-f33907c7 / lateral / load | 6.594 / 21.182 | 420.774 | 0.0007% / 4.602% | LOCAL_UNVERIFIED |
| channel-f33907c7 / lateral / support | 39.498 / 166.939 | 354.879 | 11.3501% / 15.461% | SUPPORT_TRANSFER_INVALID |

All listed largest raw peaks occur near the cut (`x≈220.8–221.7 mm` for load submodels; `x≈29.17 mm` for support submodels), outside the chosen pad/sleeve-adjacent metric region. Large stress growth there is evidence of unresolved transfer-boundary/junction behavior. It is **not** proof that the physical pad fails, and a lower regional average is **not** proof that it passes. The support interfaces fail the 5% force/moment acceptance bound. The 3 mm refinement hits the existing 150,000-node limit for Box/Channel and 24-million-nonzero limit for I-beam; no converged local stress certificate can be produced from the two remaining levels. AUTO actually selects CUDA for the larger local solves on NVIDIA GB10; the smallest I-beam local solve selects CPU.

**139.104 g Box status:** not recertified under the changed finite-pad/sleeve fixture. Its historical nominal certificate remains archived, but the new result is `GLOBAL_UNVERIFIED_LOCAL_UNVERIFIED`, with support transfer invalid and unresolved local refinement. No lighter candidate gains complete certification. For the three exploratory designs, the evidence distinguishes an unresolved boundary-transfer/resolution problem from an established physical failure; it does not justify declaring the previous rejections wholly artificial.

**Bound and provenance:** the corrected global/local pass took 923.35 s (15.39 min). After canonical parent hashing was fixed, the local replay plus additional lighter-Box vertical case took 580.32 s (9.67 min), reusing unchanged global/buckling evidence. Every recreated parent reproduced maximum displacement and stress with zero reported relative delta. Including two interrupted setup/correction attempts, recorded execution stayed below 30 min; the elapsed span from first attempt to final completion was 29 min 37 s. No six-hour campaign was run. The raw replay archive is [phase22-finalists.json](evidence/phase22-finalists.json); its referenced `tmp/phase22/finalists-final/results.json` global evidence is retained as [phase22-finalists-global.json](evidence/phase22-finalists-global.json). Earlier local hashes are intentionally not reused.

The local certificate requires both verified regional evidence and an independently resolved hotspot gate. A regional mean below allowable cannot set local PASS. Promotion is selective policy metadata; this investigation invokes finalists explicitly and does not schedule submodels for cheap candidates.

## KNOWN LIMITATIONS

- Native prismatic partial-span extraction; no arbitrary CAD decomposition or isolated cross-section crop. A flange/web junction is studied inside its local span.
- One-way linear static submodel; no feedback, plastic/contact local solve, nonlinear parent or spatial thermal-field transfer. Uniform temperatures must match.
- Remote load distribution and prescribed rigid supports, not a universal free-reference MPC framework or contact hardware.
- Sharp pad/sleeve edges can retain singular stresses. Both local mesh and cut-location convergence are necessary; canonical verification does not certify every finalist fixture.
- Shell junction mapping is a bounded thickness-based convention. Large interface discrepancy blocks local acceptance. Full local 3D fields differ from shell plane-stress fields.
- Canonical modal displacement norm is not strain energy. Spatial participation does not alone authorize excluding a mode. No automatic artifact exemption is claimed.
- Current T10 150,000-node and 24-million-nonzero budgets remain enforced. Hitting them means unresolved local evidence, not physical infeasibility.
- Historical nominal AutoDesign fields remain for replay compatibility; consumers needing complete engineering certification must use the explicitly scoped new certificate.
- No physical experiment, bolt/contact validation, collapse strength, arbitrary notch stress-intensity analysis or universal certification code compliance is claimed.

## NEXT RECOMMENDATION

Validate cut-location convergence and shell-junction through-thickness mapping against an extended full-solid reference, then add bounded cross-section local refinement before another mass optimization campaign. Existing region evidence should decide where that work is needed. Phase 23 has not been started.

## GIT

Start: `6a7cc26ddfb9957a21433006dadc8c8b3685a4b3`, branch `main`. Implementation: **`a0b99f7ebd924a91f7a9ea63fc09812d79d31fe6`** (`Add engineering boundary models and global-to-local T10 submodels`). This report and its evidence are recorded in the following documentation commit; `git log -1 -- docs/PHASE22_LOAD_BOUNDARY_SUBMODELING_REPORT.md` identifies it. The final HEAD is printed in the completion response. No push or branch switch was performed. All persistent work is under `/data/lab`; scratch is under `/data/lab/tmp`. No changes to `/data/ai` or `/data/monitoring`. New production dependencies: **none**.
