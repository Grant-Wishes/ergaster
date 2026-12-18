# Phase 19 — shell verification, buckling maturity and cross-fidelity correlation

Baseline: main `320485bdc6abe1598cc832c797f8d943f8b7be9b`. Work was performed in place on the DGX Spark (GB10, CUDA 13.0) without a new
production dependency. Scratch state is under `tmp/phase19`. No physics domain was added and no full AutoDesign campaign was run.

**Campaign decision: PARTIAL.** The box family is ready; I-beam and channel need two bounded changes first (see AutoDesign and Limitations). Estimated full-campaign runtime for the box family: about 3 hours (≈ 40 finalists, four parallel chains of 12–18 min).

Compact evidence: [candidate B](evidence/phase19-candidate-b.json), [measurements](evidence/phase19-measurements.json),
[validation ledger](evidence/phase19-validation.json). Specifications: [Shell stress semantics and verification](SHELL_VERIFICATION.md),
[Buckling and modal verification](BUCKLING_VERIFICATION.md), [Cross-fidelity verification](CROSS_FIDELITY_VERIFICATION.md),
[AutoDesign fidelity and certification](AUTODESIGN_FIDELITY.md).

## What was wrong in Phase 18

Three independent defects stacked, and none of them was a plain "the mesh is too coarse":

1. **Load introduction.** The tip resultant was split in equal shares over the end nodes. In a thin box about half of it entered through
   the flanges as out-of-plane point loads. The shell's maximum displacement was flange bowing (0.96 mm against a section displacement
   of 0.47 mm), the shell's raw stress peak was a logarithmic point-load singularity *at the tip* (not at the clamp as Phase 18 concluded),
   and T10 with 15 mm elements on 1.4–1.6 mm walls could not represent the bowing at all, so Beam, Shell and T10 disagreed by a factor of two
   for reasons that had nothing to do with their accuracy.
2. **Wrong stress quantities.** "Maximum von Mises" is a singularity detector, not a design stress, and a plain maximum over a region
   carries a sampling sawtooth. The clamp itself is a weak singularity in the idealization.
3. **Eigenvalue index is not mode identity, and the buckling criterion was unreachable.** Local-wall buckling converges at order about 1.9
   from a pre-asymptotic coarse level; "two successive changes below 3 %" cannot be met by three levels of such a sequence, and no evidence
   said whether the same physical mode was being followed.

Two solver/infrastructure defects were found on the way: the robust factor's 8-million-entry fill cap made a 125k-DOF shell fall back silently to
block Jacobi (a 30–80× iteration cliff), and the AutoDesign client had been dropping the session timeout, so every session silently expired after the
default 600 s.

## Shell stress

**Semantics.** The shell record is RAW and element-centroid: membrane N (N/m), bending M (N), transverse shear Q (N/m), top/mid/bottom
plane stress (Pa), surface von Mises. Local frame: x = member axis, y = along the wall, normal = x × y, top = +normal, tension positive; Qx is
negative for a downward load. A strip test reproduces the analytic bending stress exactly (315 000 Pa top/bottom, M 5.25 N, Q −10 N/m) and a
constant membrane patch to roundoff (1.000000 MPa). The RECOVERED layer (per-wall, area-weighted nodal average of the raw centroid values) is
separate: it is never written into a result, never used for evidence, and feeds only visualization and an error indicator, which falls from
5.9 % to 3.0 %, 1.7 % and 0.9 % over four refinements of the B support region. `structural.result.probe recovered:true` returns it next to the
raw record.

**Framework.** `VerificationStudy` gained explicit structural metrics (7 energy, 8 reaction, 9 section displacement, 10 region stress with
statistics maximum/mean/percentile/**nominal support stress**) and `NumericalEvidence` gained a stress status (CONVERGED, HOTSPOT_SENSITIVE,
SINGULARITY_SUSPECTED, UNVERIFIED) from the increment ratio of the sequence and the settledness of a robust companion, plus the origin of the
raw peak. A singular maximum is classified, never forced to converge or smoothed, and the raw peak is stored beside every governing value.

**Refinement results (B box, equivalent loading).**

| Quantity | 10 mm | 5 mm | 2.5 mm | 1.25 mm | Status |
| --- | ---: | ---: | ---: | ---: | --- |
| section displacement (mm) | 0.4665 | 0.4685 | 0.4690 | — | GOOD, monotone, order 1.73, GCI 3e-7 m |
| elements / DOFs | 600 / 3,744 | 2,300 / 14,076 | 9,000 / 54,540 | not recorded | |
| global raw peak (MPa) | 42.4 | 49.8 | 60.2 | 78.9 | SINGULARITY_SUSPECTED (SUPPORT) |
| support-band maximum (MPa) | 45.7 | 53.7 | 65.1 | 78.9 | SINGULARITY_SUSPECTED |
| support-band mean (MPa) | 29.4 | 29.9 | 29.8 | 29.7 | CONVERGED |
| free-field maximum from 0.25 D (MPa) | 38.3 | 37.4 | 37.7 | — | CONVERGED (edge sawtooth) |
| **nominal support stress (MPa)** | **40.095** | **40.159** | **40.182** | — | **CONVERGED**, beam theory 40.148 |
| recovery indicator | 5.9 % | 3.0 % | 1.7 % | 0.9 % | |
| direct nodal tip loading, raw peak (MPa) | 102.0 | 135.4 | 165.0 | — | SINGULARITY_SUSPECTED (LOAD_INTRODUCTION) |

The stress classifier was also run on four synthetic sequence families and on the real support/point-load cases (`tests/test_verification.c`,
`tests/test_shell_verification.c`). The support and the load introduction are each a singularity of the idealization: the support-band mean and the
free-field maximum from 0.25 D are *not* governing metrics (the band mean of the thin candidate C is itself slightly singular, 116.1 → 116.3 → 118.6 MPa,
and the clamp boundary layer reaches about one section depth); the governing metric is the nominal support stress, a straight-line fit of the RAW
slab envelope over x ∈ [D, L − D] evaluated at the support (a reference-region extrapolation in the manner of hot-spot-stress practice, but a *nominal* stress: the concentration is removed, not kept). Both Saint-Venant zones are declared not certified.


## Buckling

**Mode correlation.** `src/structural/mode_tracking.c`. Every computed beam/shell mode is sampled on a canonical physical grid that depends only on the
design (shell: 64 span cells × wall arclength, surface-area weights, bilinear interpolation of the global translations; beam: 96 stations, translations
plus section-radius-scaled rotations so torsion is visible). The MAC is sign- and amplitude-invariant. The tracked mode is the lowest mode of the finest
level, followed backwards: ≥ 0.90 and unambiguous (best − second ≥ 0.2) is correlated; a nearly degenerate, mutually distinct pair that jointly explains the
finer mode (summed MAC ≥ 0.90, factors within max(1 %, twice the last change)) is a cluster and the series follows its minimum; 0.80–0.90 is accepted for
continuity but the study becomes `MODE_CORRELATION_UNCERTAIN`; below 0.80 the mode is lost. A level that loses the mode is re-solved once with more modes;
coarse levels whose shape correlates below 0.90 with the next finer level are trimmed (never averaged in) and at least three correlated levels must remain.
Evidence per level: mesh size, DOFs, tracked factor, sorted rank, `lowest_value`, eigen residual, MAC to the previous level, runner-up MAC, flags, amplitude
centroid. Overhead: 0.16 % of the solve at 3.7k DOFs and 0.005 % at 54k DOFs.

**Mode switching validated.** Simply supported plate in uniaxial compression, a/b = 1.42 (> √2): two half waves are physically lowest (analytic k = 4.4878 against
4.5123 for one half wave). The coarse mesh makes the one-half-wave mode lower: on the 1/6 mesh the lowest eigenvalue is 4.6989 and the physical mode is eigenvalue
#2 (4.7384). The runner returns rank `[1, 0, 0]`, MAC 0.9995 and 1.0000, tracked factors 4.7384 → 4.5404 → 4.4910 (analytic 4.4878, +0.07 %), status
`MODE_ORDER_CHANGED`, with the order switch recorded on level 0. Synthetic analytic modes (permuted, sign-flipped, scaled 37×, 2 % noise, ambiguous, clustered,
lost) pass in `tests/test_mode_tracking.c`. A beam torsion mode has no translational signature, so the beam sample also carries section-radius-scaled rotations; without them torsion modes pair wrongly.

**Phase 18 buckling failures: what the cause actually was.** I re-ran the box/I/channel cases. Not wrong mode pairing (the lowest mode kept its identity for A, B
and C; MAC ≥ 0.94 between the finest levels), not the boundary representation, shell topology or element formulation (the compressed-plate and column validations
are unchanged), and not the load introduction (the critical factor is identical to six digits with the old equal-share loading and with the equivalent loading:
12.5595 at 10 mm for B in both, because the critical mode is the compressed flange near the root). The causes were (1) the convergence criterion — "two successive changes below 3 %" — applied to a local-wall mode that converges at order about 1.9 from a
pre-asymptotic coarse level (C vertical: 15.254 → 14.274 → 13.998, the earlier change 6.4 %, the last 1.9 %: with three levels the criterion cannot be met), (2) a coarse level that cannot
represent the mode (the 10 mm level of the A lateral case, and one coarse level in B, C and lhs2, correlate below 0.90 with the next finer level and are now trimmed), and (3) no
evidence that the same mode was followed. The 25 % band, MAC trimming and four-level ladder address exactly those; the pass threshold (λ ≥ 1.5) was not changed.

**Load-factor convergence (tracked mode).**

| Design / load | Levels used (mm) | Tracked factor | Min MAC | Status |
| --- | --- | --- | --- | --- |
| B vertical | 10 → 5 → 2.5 (one coarser level trimmed) | 12.560, 11.708, 11.472 (Richardson 11.38, order ≈ 1.9); certified bound 11.00 | 0.982 | TRACKED |
| B lateral | same | 7.320, 6.777, 6.644; bound 6.38 | 0.989 | TRACKED |
| A vertical | 10 → 5 → 2.5 → 1.25 | 46.111, 39.609, 38.123, 37.684; bound 36.81 | 0.944 | TRACKED |
| A lateral | 5 → 2.5 → 1.25 (10 mm trimmed) | 75.650, 71.456, 70.202; bound 67.69 | 0.980 | TRACKED |
| C vertical | 5 → 2.5 → 1.25 (10 mm trimmed) | 15.254, 14.274, 13.998; bound 13.45 | 0.955 | TRACKED |
| C lateral | 10 → 5 → 2.5 → 1.25 | 3.267, 2.936, 2.857, 2.835; bound 2.79 | 0.983 | TRACKED |
| lhs2 vertical / lateral | 5 → 2.5 → 1.25 / 10 → … → 1.25 | 11.607, 11.088, 10.945 / 17.223, 15.721, 15.298, 15.156 | 0.991 / 0.967 | TRACKED |
| I reference vertical | 10 → 5 → 2.5 → 1.25 | 32.118, 30.708, 30.141, 29.953 | 0.928 (runner-up MAC 0.86 at 5 and 2.5 mm) | `MODE_CORRELATION_UNCERTAIN` → UNVERIFIED |


## Candidate B — source of the Shell/T10 discrepancy

Candidate B: W 51.8963 × H 59.7784 mm, tw 1.41402, tf 1.6367 mm, L 250 mm, aluminium, 222.531 g, 1000 N tip load. Phase 18: shell 0.960 mm and 102 → 136 MPa, T10 0.513 mm, beam 0.478 mm.

Reproduced exactly (shell 10 mm 0.9601 / 1.3672 mm, T10 15 mm 0.5128 / 0.6815 mm, beam 0.4779 / 0.6074 mm) and then audited against the
list in the task: midsurface location (exact, (W − tw)×(H − tf)), thickness, offset (none), exterior dimensions, neutral axis, load line, load
distribution, supports, section dimensions, mass (agrees to 1e-9), density, local frames, probe locations.

* **Source.** The load. Equal shares over the end nodes put about half of 1000 N on the 52 mm flanges as out-of-plane point loads. End-node
  displacements: webs at the neutral axis 0.465 mm (beam −2.6 %), flange centre 0.958 mm. The maximum displacement was therefore flange bowing and the
  maximum stress (−94 MPa at 10 mm, −107 MPa at 5 mm, transverse flange bending, last element row, x = 245–247.5 mm) a point-load singularity at the
  tip. T10 with one element layer through a 1.4–1.6 mm wall could not bow the flange: its 0.513 mm was *agreement by lack of resolution*; at 10 mm it
  already read 0.586 mm.
* **Not the source.** Geometry, midsurface placement, thickness, mass, the section inertias (the thin-wall integral differs from the exact box by
  −0.059 %), support representation (rotations clamped in shell, none needed in solid) or the elements.
* **Fix.** The same resultant as a uniform traction on the shear-carrying walls (load type 6 on a box selector 4, identical for beam, shell and solid),
  the section displacement as the response, region statistics for stress. No correction factor.
* **After** (vertical / lateral, mm): beam 0.4779 / 0.6074, shell 5 mm 0.4685 / 0.6057, T10 15 mm 0.4606 / 0.5957. Shell − beam −1.98 % / −0.28 %,
  T10 − shell −1.67 % / −1.65 %. Remaining differences are explained: the beam's 5/6 wall-area shear factor (κ = 1 would give 0.4658 mm, 0.6 % from
  the shell) and a T10 discretization with elements ten wall thicknesses wide. Equivalence preconditions all satisfied; zero `IDEALIZATION_MISMATCH`,
  zero `UNEXPLAINED`.


## Candidate C (about 139 g)

Design: W 25 × H 51.4 mm, walls 1.4 mm, L 250 mm, aluminium, 139.104 g, 1000 N tip load in each of two cases (vertical on the webs, lateral on the flanges).
Evidence is the single record of the final bounded campaign (`docs/evidence/phase19-campaign.json`, certification 1098 s with three other certifications running in parallel).

| Gate | Result | Bound used | Limit | Evidence |
| --- | --- | --- | --- | --- |
| Beam (screening only) | 1.155 mm, 96/145 MPa, 455.0 Hz | — | — | never a certificate |
| displacement, vertical (section mean) | 1.140 mm (shell 10 → 5 → 2.5 mm: 1.128, 1.137, 1.140) | 1.145 mm | ≤ 2 mm | GOOD, monotone |
| nominal support stress, vertical | 91.1 MPa axial, **91.9 MPa** with shear (√(σ² + 3τ²)) | 92.2 MPa | ≤ 184 MPa | CONVERGED: 90.66, 90.98, 91.12 MPa |
| nominal support stress, lateral | 138.3 MPa axial, **140.5 MPa** with shear | 141.1 MPa | ≤ 184 MPa | CONVERGED: 137.03, 138.02, 138.31 MPa |
| first frequency | **448.92 Hz** (beam 455.0 Hz, −1.3 %) | 447.25 Hz | ≥ 400 Hz | TRACKED, MAC 0.99999 |
| buckling, vertical | **13.998** | 13.447 | ≥ 1.5 | TRACKED, MAC ≥ 0.955, coarse level trimmed (MAC < 0.90): 15.254 → 14.274 → 13.998 |
| buckling, lateral | **2.835** | 2.792 | ≥ 1.5 | TRACKED, MAC ≥ 0.983: 3.267 → 2.936 → 2.857 → 2.835 |
| T10 (15 mm), same revision | 1.1245 mm vertical, 3.471 mm lateral; classified comparison PASS | — | solid ≤ 2 mm | equivalence preconditions satisfied; thin-wall bit raised and handled |

**Final status: CERTIFIED (`FEASIBLE`, `ALL_EXPLICIT_GATES_PASSED`, `verified: true`).** Not a policy relaxation: Phase 18 did not certify C (shell lateral 4.13 mm and 233 MPa against the beam's 3.50 mm and 138 MPa, with no
converged stress and no buckling evidence), and it is certified now because the evidence chain changed, not the limits (limits are the original 2 mm, 400 Hz, 184 MPa and buckling 1.5).

What is *not* certified, and is stated in the record: the raw support peak is `SINGULARITY_SUSPECTED` (origin SUPPORT, vertical 87.6 → 97.6 → 114.4 MPa, lateral 139.2 → 160.2 → **188.4 MPa**, above the
allowable at the finest level and still growing); the support-band mean is `DIVERGING` in the lateral case (116.1, 116.3, 118.6 MPa); the two Saint-Venant zones (one section depth at the
clamp and at the tip) are outside the certified region. The certificate says: the nominal section stress away from the clamp and the load introduction is below the allowable, with a converged
discretization band — it does **not** say the clamp detail or the load fitting is safe. The lateral buckling margin (2.79 against 1.5) is the thinnest margin of the design, and the buckling
factor is a perfect-geometry linear eigenvalue, not a collapse load.


## Solid modal timeout

The Phase 18 evidence file shows the killed host on the third box design (candidate C, 25 × 51.4 mm, 1.4 mm walls); the report called it a solid
modal timeout. Reproduction on the CPU with a trace of every inner solve:

| Case | Result |
| --- | --- |
| C, T10 30 mm, 4,560 DOFs, 3 modes | 6.3 s, 7,198 inner iterations (converges; 462.94 Hz) |
| C, T10 15 mm, 30,240 DOFs, static | 7.7 s, 843 iterations |
| C, T10 15 mm, 30,240 DOFs, 3 modes | not converged after 10 minutes (≥ 60 inner solves of 130–740 iterations at 8.8 ms); a 15 minute run ended in `STAGNATED` |
| C, T10 20 mm modal, factor drop tolerance 1e-4 / 1e-5 / 1e-6 | 10:57 / 9:19 / 8:56 minutes |
| smooth deterministic start vectors (instead of index-hashed) | inner iterations −5 % to +38 %: not adopted |

**Diagnosis.** Not the preconditioner selection (AUTO chose the robust factor), not the AUTO threshold, not repeated setup (one factor serves every inner
solve), not the convergence target (unchanged physical residual 1e-6), not a stagnating inner solve in the common case. It is size and conditioning of an
**invalid model**: a solid whose elements are 10.7 wall thicknesses wide has no resolved bending, a smooth static load still converges but the modal
subspace needs many inner solves on a very ill-conditioned operator. There is no genuine algorithmic defect to repair in the modal engine.

**Changes.** (1) `SOLID_THIN_WALL_UNRESOLVED` (element edge > 2.5 × 2V/S) is raised for every solid result and recorded as `minimum_thickness` in the
evidence; it is excluded from the study-level warning mask because refinement exists to cross it. (2) `structural.solve` and `verification.study.run` accept
`timeout_s`: the deadline is polled between iterations and ends the call with a clean `CANCELLED` — the host survives (the 125k-DOF test returns in 3.9 s with
a one second deadline and keeps answering) — which AutoDesign reports as `TIMEOUT`, and for modal studies as `MODAL_TIMEOUT`; `MODAL_SOLVER_FAILED` and
`MODAL_UNVERIFIED` (ran, but the mode could not be trusted) are distinct classes and none is physical infeasibility. (3) AutoDesign no longer depends on a
thin-wall T10 modal solve: the tracked shell/beam modes govern the frequency gate and the solid is a displacement/equivalence cross-check. (4) The client had
been dropping the session `timeout` field (`rpc(timeout=...)` consumed it as the reply timeout), so every session expired after the server default of 600 s
and long solves ended as `CANCELLED: PCG cancelled between iterations`; fixed.

**Resolved: YES** as a classification and containment problem (the old failure is now named, bounded and cancellable); the 15 mm thin-wall solid modal remains
unsolved on purpose — it is not a valid model.


## Cross-fidelity comparison

See [Cross-fidelity verification](CROSS_FIDELITY_VERIFICATION.md) for the classes and allowances. `structural.fidelity.compare` takes frozen Beam, Shell and T10 results of
one revision and an explicit end-section box and free-field box. It first classifies the equivalence preconditions (mass, centroid, both second moments, applied
resultant, support reaction), then the response (section displacement, strain energy, free-field axial stress, first frequency or critical factor when present, solve time).

Candidate B, vertical load, equivalent loading ([evidence](evidence/phase19-candidate-b.json)):

| Quantity | Beam | Shell 5 mm | T10 15 mm | Shell − Beam | T10 − Shell |
| --- | ---: | ---: | ---: | --- | --- |
| mass | 222.531 g | 222.531 g | 222.531 g | AGREEMENT | AGREEMENT |
| second moment about y | 1.8612e-7 m⁴ | −0.059 % | exact | EXPECTED_MODEL_DIFFERENCE (thin-wall corners) | EXPECTED_MODEL_DIFFERENCE |
| resultant, reaction | 1000 N | 1000 N | 1000 N | AGREEMENT | AGREEMENT |
| section displacement (magnitude) | 0.4779 mm | 0.4685 mm | 0.4606 mm | −1.98 % EXPECTED_MODEL_DIFFERENCE (5/6 shear factor) | −1.67 % DISCRETIZATION_DIFFERENCE |
| strain energy | 0.2390 J | 0.2342 J | 0.2302 J | −2.01 % EXPECTED_MODEL_DIFFERENCE | −1.68 % DISCRETIZATION_DIFFERENCE |
| free-field axial stress | 36.1 MPa | 37.4 MPa | reported, 0.16 % from the shell | +3.6 % EXPECTED_MODEL_DIFFERENCE | NOT_APPLICABLE (solid walls unresolved) |

Lateral: section displacement shell − beam −0.28 % AGREEMENT, T10 − shell −1.65 % DISCRETIZATION; strain energy −0.31 % AGREEMENT and −1.67 %; free-field stress +3.7 % EXPECTED_MODEL_DIFFERENCE. Differences that are *not* expected: none; a deliberately mismatched
revision (thicker walls in the shell than in the beam and solid) is classified `IDEALIZATION_MISMATCH` and fails the equivalence preconditions
(`tests/test_fidelity_agent.py`). Where Shell and T10 should not agree — concentrated load introduction, support singularities, wall junction corners, through-thickness
stress, unresolved walls — is documented and detected rather than compared.


## AutoDesign certification and the bounded campaign

**Policy** (`tools/autodesign/certification.py`, [AUTODESIGN_FIDELITY.md](AUTODESIGN_FIDELITY.md)): a design is `FEASIBLE` and `verified` only when every required gate has status PASS on the conservative end of a
discretization band — geometry, section displacement, nominal support stress in both load cases (with shear), tracked first frequency, tracked buckling factor in both load cases, and the T10 equivalence/displacement
cross-check. Physical failure (a certain violation) is `INFEASIBLE`; missing or untrustworthy evidence is `UNVERIFIED`; `TIMEOUT`, `SOLVER_FAILED` and `MODEL_INVALID` are execution outcomes and are never physical
infeasibility. A beam value and the learned beam→shell discrepancy (guidance only, disabled outside its calibrated range) never enter a pass condition. Unit tests: `tests/test_autodesign.py`
(stress status decides the gate, creeping and accelerating sequences carry no bound, geometric tail, modal failure names, deadline, dead host).

**Bounded campaign** (`tools/autodesign/mini_campaign.py --budget 2100 --finalists 1 --workers 4 --gpu-slots 2`, auto compute, CUDA for shell eigenproblems): 24 designs (8 per family: box, I, channel), beam
screening of all 24 in under one second, then the reference designs and the lightest beam-feasible design of each family certified through the full chain.

| | |
| --- | --- |
| candidates evaluated (beam) | 24, of which 9 beam-feasible |
| certification attempts | 6 (box A, box C, box lhs2, I reference, channel reference, channel lhs5) |
| wall time | **1542 s (25.7 min)** |
| verified (CERTIFIED) | **3**: box A 259.2 g, box lhs2 190.6 g (W 37.63, H 42.83, tw 2.161, tf 1.460 mm), **box C 139.104 g** |
| best verified mass | **139.104 g** |
| solver failures / timeouts | 0 / 0 |

Rejections, by gate and reason:

| Candidate | Outcome | Gate and reason |
| --- | --- | --- |
| channel reference (30×40×3, 190.3 g) | INFEASIBLE | displacement 2.46 mm > 2 mm (physical: the web load does not pass through the shear centre and the section twists, flange tip 3.79 mm; the beam says 1.17 mm because it is loaded on its axis); modal 320.8 Hz < 400 Hz (beam 289.7 Hz) |
| channel lhs5 (232.0 g) | INFEASIBLE | displacement 2.21 mm > 2 mm; modal 334.3 Hz < 400 Hz. The beam predicted 1.26 mm and 411 Hz and called it feasible |
| I-beam reference (230.8 g) | UNVERIFIED | `buckling_vertical`: value 29.95 (far above 1.5) but the tracked mode is `MODE_CORRELATION_UNCERTAIN` (competing modes MAC 0.86 at 5 and 2.5 mm, MAC 0.928 to the finest level, centroid moved 0.72 → 0.58); stress lateral `HOTSPOT_SENSITIVE` bounded at 167 MPa; the gate is not weakened |

So the right reasons: the channel is rejected because the shell (not the beam) captures the twist of an eccentric load on an open section; the I-beam is *not* rejected on strength but held `UNVERIFIED` because
its buckling mode cannot be identified reliably — a correct refusal to certify rather than a failure of the design.

**What the first campaign run taught.** Run 1 (same code, 25.5 min) certified A and lhs2 but ended C with `SOLVER_FAILED t10`: three box certifications ran concurrently and the T10 gate opened the shared base project; the
second host exited with `PROJECT_BUSY` and the client reported only "host terminated". Isolated, the gate passes in 9.2 s. Fixed: the gate uses a private copy and the client keeps the host's stderr and exit status
(`host terminated (exit 1: PROJECT_BUSY: …)`), with a regression test; run 2 (above) is the reported campaign. Run 1's record is kept in scratch only.

**Beam vs shell as a screen.** Four of the six certified designs were beam-feasible (box A, C, lhs2 and channel lhs5): three were certified, and the shell rejected the fourth (channel lhs5) for a physical reason the beam cannot represent (twist of an
eccentric load on an open section). The I-beam and channel references, which the beam itself judged infeasible, were certified to document behaviour, and show that the beam errs in both directions: the I-beam's beam frequency is 282 Hz against a
tracked shell value of 425.9 Hz (the beam would have rejected a design that passes the frequency gate; restrained warping at the clamp, which the beam omits, is the likely cause but was not separately verified), and channel lhs5 is 411 Hz in the beam
against 334.3 Hz in the shell. Beam screening is therefore a ranking, never a decision, and the campaign should screen open sections with the shell (F2 costs 57 ms per static pair) rather than the beam.


## Performance and CUDA

All measurements are wall-clock on the DGX Spark (GB10, 20 CPU cores, CUDA 13.0, FP64), machine idle for the benchmark runs; raw values are in
[phase19-measurements.json](evidence/phase19-measurements.json) (`tools/autodesign/bench_phase19.py`) and `build/release/test_mode_tracking --benchmark`. Candidate B, vertical + lateral pair per call, every repeat on a new revision:

| Operation (public API call, assembly + solve + recovery) | Median |
| --- | ---: |
| F1 beam static pair | 0.7 ms |
| F1 beam static pair + modal | 6.5 ms |
| F2 shell 10 mm static pair | 57 ms |
| F2 shell 10 mm static pair + modal | 0.49 s |
| F3 shell 5 mm static pair | 0.31 s |
| F4 T10 15 mm static pair | 7.4 s |
| `structural.fidelity.compare` (Beam + Shell + T10) | 1.1 ms |
| `structural.result.region` (nominal support stress) | 0.7 ms |

Shell linear buckling, B box, tracked-mode request sizes (2 modes on the finest level, 6 on coarse levels), CPU against CUDA (AUTO selects CUDA for shell eigenproblems from 8,000 DOFs):

| Mesh | DOFs | 2 modes CPU / CUDA | 6 modes CPU / CUDA |
| --- | ---: | ---: | ---: |
| 10 mm | 2,184 | 1.41 / 1.04 s | 2.34 / 1.74 s |
| 5 mm | 8,568 | 6.3 / 4.0 s | 9.8 / 6.1 s |
| 2.5 mm | 31,512 | 24.9 / 14.5 s | 40.9 / 24.1 s |
| 1.25 mm (A box, earlier measurement) | 125k | 146 / 86 s | — |

CUDA remains an accelerator of the same algorithm; the CPU result is the scientific reference and CUDA is checked against it in `tests/test_reduced_compute.c` and the CUDA matrix.
Beam modal stays on the CPU (it is smaller than the device break-even).

**Mode correlation overhead** (CPU 6-mode buckling solve, 3,584 sample points, 6×6 MAC): 4.37 s / 14,076 DOFs → 0.16 %; 24.25 s → 0.029 %; 143.5 s at 54,540 DOFs → 0.005 % (sampling two sets
0.5–1.6 ms, MAC matrix 6.7 ms). It is not a cost question. The cost of mode tracking is the extra finest-level solves of a four-level ladder, not the correlation.

**Solver fixes that were also performance defects**: the robust factor's fill cap of 8 million entries (a 125k-DOF shell silently fell back to block Jacobi) raised to `min(256 n, 40M)`: static 17.5 → 5.7 s, buckling > 600 → 146 s CPU; the AutoDesign client dropped the session timeout, so every long evaluation
expired at 600 s.

**Certification chain** (A/B/C, GPU auto): B 262 s alone, A 437 s alone, C ≈ 800 s alone; in the bounded campaign with four certifications in parallel on two GPU slots: A 448 s, C 1098 s, lhs2 1094 s, I 1138 s. Beam screening of 24 designs took under one second.
The campaign as a whole took 1542 s (25.7 min) for 24 evaluated candidates and 6 certification attempts (0.93 candidates/min including certification).


## Validation, regression and sanitizers

Everything below is on the final source (`8e125f7`; the report commit changes documentation only). Ledger: [phase19-validation.json](evidence/phase19-validation.json).

| Check | Result |
| --- | --- |
| CPU release (gcc 13.3, `-O2 -Werror`) | **PASS**, 69 C test executables, 16 Python workflows, native Dark and Light acceptance across eight workspaces, 342 s |
| CPU debug (`-O0 -g3 -Werror`) | **PASS**, same 69 + 16 + native Dark, 1670 s |
| ASan + UBSan (clang 18, `-O1`, `detect_stack_use_after_return=1`, `halt_on_error=1`, no suppressions) | **PASS**, same 69 + 16 + native Dark, 1233 s, 0 sanitizer diagnostics |
| CUDA matrix (`tools/validate_cuda.py`, run concurrently with the CPU matrix) | **PASS**, 35 steps: SPD, structural, T10, thermal FEM, CFD and 3D CFD, transport, SST equivalence, invalid launch, refinement, agent, memcheck / racecheck / initcheck / synccheck, CUDA debug build and API, native Dark/Light |
| CUDA memory checks on the touched path | `compute-sanitizer` memcheck (with leak check) and initcheck on `test_reduced_compute` (the new wall-resultant CPU/CUDA case): 0 errors, 0 bytes leaked |
| CUDA-free (`NVCC=/nonexistent`) | **PASS**; the CLI links libm and libc only; `fidelity_agent`, `reduced_agent`, `verification_agent` pass |
| `make check-portability`, vendor verification, generated-record checks | **PASS** |

**Canonical Phase 18 validation, unchanged** (release log): beam modal 16.34637 Hz against 16.35980 Hz, **0.082 %**; Euler buckling pinned 0.0256 %, fixed-free 0.0064 %; shell pressure plate, 16-grid, **0.0746 %**;
shell plate modal **0.394 %**; shell plate buckling **0.467 %**. Strip bending, thin/deep ratio and the shell/T10 strip cross-model checks are unchanged. Nothing was loosened to keep a canonical check green.

**New validation.** Mode tracking: plate a/b = 1.42 order switch (tracked rank `[1, 0, 0]`, 4.7384 → 4.5404 → 4.4910 against analytic 4.4878, `MODE_ORDER_CHANGED`), synthetic permutation / sign / amplitude / noise /
ambiguity / cluster / lost cases (`test_mode_tracking`). Shell stress: analytic strip stress, constant membrane patch, raw versus recovered (`test_shell_verification`). Stress and mode classification (`test_verification`), evidence round trip with
mutations (`test_shell_verification`, every mutated record rejected), allocation-fault injection through evidence derivation and tracked refinement (594 faults, `test_reduced_failures`), 125k-DOF cooperative cancellation, the Python
workflows `fidelity_agent` (classified comparison, mismatched revision, raw versus recovered, input validation) and `autodesign` (policy, bounds, deadline, dead-host diagnosis).

**Regression.** Phases 1–18: all 69 C suites (67 existing + `test_shell_verification`, `test_mode_tracking`) and all 16 workflows (15 existing + `fidelity_agent`) pass in release, debug and under the sanitizers.
Defects found and fixed on the way (none loosened a check): the model-card version bound in `tests/test_electrical_failures.c` (≤ 2, cards were already 3), the `examples/cfd-wall-transfer.lab` manifest still in LAB 12, test objects
that did not track their headers (a stale `test_mode_tracking` binary after a struct change; the Makefile now includes their dependency files), and a clang-only `-Werror` on an unused counter.

**Sanitizer note.** The first sanitizer attempt used the default `cc` (gcc 13) and was stopped: `test_cfd3`, which takes 1.7 s in release, ran for more than 45 minutes at 100 % CPU under gcc's ASan/UBSan. Phase 18 had used clang 18; this pass
does too, with the locally extracted runtime in `tmp/clang-runtime`. The cause of the gcc slowdown was not investigated; the fluid sources are unchanged since the baseline.

## Dependencies, persistence and Git

**Dependencies: NONE new** (production or test). No external FEM, eigensolver, statistics or JSON package; the CLI links libm and libc. Python tooling uses the standard library only.

**Persistence.** Project format bumped **once**, to LAB 13 (`LabStructuralBC/Load` box half-extents and the resultant load type; `LabVerificationDefinition` axis / statistic / percentile / box). Evidence container `LABVER03`.
Current formats only; no migration chain, no API v1. Engineering API v2 grew by two tools (`structural.result.region`, `structural.fidelity.compare`), 247 in total, schema digest re-frozen once; existing tools gained optional arguments
(`recovered`, `timeout_s`, evidence fields), and none of the new tools can present a singular peak, an uncorrelated mode or an unconverged metric as verified (`evidence_verified` is the only verified flag).

**Roles used.** Sonnet 5.5 (this session) did the architecture decisions, implementation, integration, validation and Git. Opus (opus-architect) was consulted twice, as advice: once early, after reading the code and the Phase 18 report, on the design of the shell/T10/buckling verification (stress evidence, singularity classification,
mode tracking), and once to review the scientific approach to the nominal support stress (its corrections — not calling it hot-spot stress, a fit-misfit guard, shear
combination, a tail term for slowly decaying sequences, and three declared limitations — were implemented and tested). Haiku (haiku-worker) was used once for a mechanical scan of stale documentation references. No other
delegation; subagent findings were verified before use.

**Git.** Work stayed on `main`; no second repository, no long-lived branch, no rewritten history.

| Commit | Content |
| --- | --- |
| `e503291` | Box selector, resultant wall loads and LAB 13 for equivalent Beam/Shell/T10 load introduction |
| `8dfb9e7` | Singularity-aware stress evidence, MAC mode tracking and classified cross-fidelity comparison |
| `e67c55b` | Evidence-chain certification of thin-wall booms; shell solver cliffs and AutoDesign session fixes |
| `71053cb` | Nominal support stress review: tail bounds, shear combination, fit guard; CFD wall example to LAB 13 |
| `ac306b4` | Private project copy for each T10 gate; report why a host died |
| `9c3a521`, `92027b0` | Benchmark per-section hosts, real-solve timings, campaign evidence; open-section load line |
| `8e125f7` | Clang `-Werror` fix in a test |
| (report) | This report and the validation ledger |

Baseline `320485bdc6abe1598cc832c797f8d943f8b7be9b`. The final hash and the clean working tree are stated in the completion summary after the report commit.

## Limitations and next recommendation

1. **Support and load zones are not certified.** The nominal support stress is the section stress extrapolated to the support from the reference region
   [D, L − D]; the clamp (an ideal rigid constraint, a weak singularity of the idealization) and the load fitting (a uniform wall traction, not a real
   fitting) are inside the excluded Saint-Venant zones. A nominal stress below the allowable does not prove the clamp, the fitting, a weld or a fastener, and
   it is not the IIW hot-spot stress (which keeps the structural concentration; this removes it). It is not conservative at the detail.
2. **Linear elastic bifurcation buckling only.** No geometric imperfection, no knock-down factor, no post-buckling, no plasticity, no fatigue. The gate
   (λ ≥ 1.5 on the conservative end of the discretization band) is the project requirement of Phase 18, not a code-based allowable.
3. **The band is a discretization band.** It assumes the refinement sequence is in its asymptotic range (checked by increment ratio, order and GCI) and says
   nothing about model-form error: the 5/6 shear factor, thin-wall section corners, the rigid clamp, and the linear-in-moment extrapolation are separate,
   declared idealizations. A distributed load needs a quadratic reference fit before the nominal stress is applicable (the fit residual guards it: > 3 % is
   `UNVERIFIED`).
4. **The thin-wall T10 is a displacement/equivalence cross-check, not a stress or modal model.** Elements ten wall thicknesses wide carry
   `SOLID_THIN_WALL_UNRESOLVED`; a resolving solid would need at least two second-order elements through the wall.
5. **Mode tracking is shape-based on a canonical grid.** Weak correlation (MAC 0.80–0.90) is reported as `MODE_CORRELATION_UNCERTAIN`, never PASS; coarse levels
   below 0.90 are trimmed, so a series that loses its coarse levels needs the four-level ladder (cost).
6. **Cost.** A certification chain is 4–13 minutes per candidate on GB10 (CUDA for shell eigenproblems from 8,000 DOFs). A full campaign is therefore bounded by the
   certification budget, not by the optimizer: the beam screen must remain the filter and only shell-guided finalists enter the chain.

## Next recommendation

Do not start the full campaign yet for all three families. Run it for the **box family** (ready: two references and the lightest screened design certified cleanly, 0 solver failures, the thin 139 g design certified with a 2.79 minimum
buckling bound). Before including I-beam and channel, make two bounded changes: (1) screen open sections with the shell (F2, 57 ms per static pair) because the beam errs in both directions there (twist of an eccentric load on a channel, restrained
warping on the I-beam); (2) decide, with a scientific review, how a near-degenerate pair of local buckling modes that jointly explain the finer mode should be treated for the I-beam (today it is `MODE_CORRELATION_UNCERTAIN` → `UNVERIFIED`, which is the
safe answer, but it will reject many I-beam candidates for a reason that is not a design defect). A mode-agnostic lower bound (lowest eigenvalue of the finest level minus its band) is a candidate rule; it was not adopted because it is a new gate that
needs its own validation. The nominal support stress also needs a quadratic reference fit before any distributed load (self-weight, inertia) is added to the load cases.
