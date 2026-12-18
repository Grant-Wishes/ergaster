# Phase 20 — open-section fidelity, degenerate buckling modes and AutoDesign certification

Baseline: main `d09d2bbd6c8303d5ffd83fd54fd29a1bc05ac31f` (`git rev-parse HEAD` at the start; the Phase 19 completion). Work was performed in place on the DGX Spark (GB10, CUDA 13.0, 20 cores) without a new
production dependency. Scratch state is under `tmp/phase20`. No physics domain was added and the full AutoDesign campaign was **not** run.

Compact evidence: [open-section matrix](evidence/phase20-open-section-matrix.json), [F2 calibration](evidence/phase20-f2-calibration.json), [bounded campaign](evidence/phase20-campaign.json),
[rejection audit](evidence/phase20-rejection-audit.json), [semantic regions](evidence/phase20-regions.json), [channel lhs7](evidence/phase20-lhs7.json), [measurements](evidence/phase20-measurements.json), [validation ledger](evidence/phase20-validation.json).
Specifications: [Open-section fidelity](OPEN_SECTION_FIDELITY.md), [Buckling verification](BUCKLING_VERIFICATION.md), [Cross-fidelity verification](CROSS_FIDELITY_VERIFICATION.md), [AutoDesign fidelity](AUTODESIGN_FIDELITY.md).

**Campaign decision: PARTIAL → see the readiness table.** Box READY, I-beam READY, channel READY with one condition (a per-solve allowance of at least 900 s and the acceptance that wide thin candidates may stay unverified); overall `FULL CAMPAIGN READY: PARTIAL`.

## Open-section Beam audit

What the Timoshenko beam captures and omits, and the resulting roles (details and reference axes in [Open-section fidelity](OPEN_SECTION_FIDELITY.md)):

| Beam captures | Beam omits |
| --- | --- |
| area, mass, centroid, Iy, Iz (exact for the sharp-corner sections), bending/shear flexibility for loads through the shear centre, uncoupled bending modes | warping torsion, shear-centre kinematics (the axis is the **centroid**, torsion is Saint-Venant), bending-torsion coupling of the channel, restrained-warping stress, local plate behaviour |

* **I-beam role: ADVISORY. Channel role: ADVISORY.** The box keeps the beam as a screening model (validated). **Shear-centre support: YES in the section record** (thin-wall closed forms of the shear-centre offset and the warping constant,
  validated against an independent derivation), **NO in the beam element.** A seven-DOF Vlasov beam was not built: the shell is cheap enough to screen with (57 ms per static pair at 10 mm) and the evidence does not demand it.
* **Why Beam and Shell differ (measured, 24 deterministic designs).** The first beam mode is Saint-Venant torsion in 10 of 12 designs of each family (I-beam reference 281.7 Hz = the closed form `√(GJ/ρI_p)/4L`); the shell's first mode is lateral bending (426 Hz) because
  restrained warping raises the torsion mode to 546 Hz (Vlasov 568 Hz). The web load of a channel acts 11.7 mm from the shear centre and twists the section: shell 2.44 mm against beam 1.17 mm; the Vlasov twist predicts 2.443 mm and the shell shows
  0.894–1.052 of the predicted twist displacement over the 12 channel designs. Over all designs the beam errs in both directions (it would reject the I-beam on frequency, and accept channel lhs5 on displacement and frequency).
  The I-beam differs from the shell by −9.4 % … −2.7 % vertically only because of the declared idealization (junction overlap raises the shell inertia by up to 7.5 %) plus shear.
* **Loads are not moved to make the beam match.** Both receive the same resultant; the comparison reports each model's torque about the shear centre and classifies the difference.
* **Known beam limitations (stated in the family policy and in every certification record):** no warping torsion; no shear-centre kinematics; no bending-torsion coupling; no restrained-warping normal stress; no local flange/web plate behaviour.
* **Family policy: PASS** (`tools/autodesign/policy.py`, one table read by the evaluator, the screening module, the certification chain and the campaign; unit tests and the open-section API workflow).

Classification (`EXPECTED_OPEN_SECTION_BEAM_LIMITATION`) is evidence-based: the Vlasov twist must reproduce the displacement difference within 15 % (maximum observed deviation 10.6 %), a beam mode without a shape partner needs a closed-form shell frequency
within 15 %, mismatched loads, masses and revisions remain `IDEALIZATION_MISMATCH`. Of 96 beam modes considered, 28 are explained limitations, 31 pair within the ordinary allowances, 36 lie above the computed shell spectrum (not claimed) and one is unexplained.
Phase 19's `2(t/ℓ)²` corner allowance would have declared the I section a mismatch (+3.08 % inertia); the allowance is now the exact `|ideal − exact|` of the declared walls.

## Shell F2

* **Definition.** MITC4 shell, element size `min(10 mm, max(2.5 mm, min(flange width, depth)/6))` for the open families (six elements across the bending-carrying wall; the box keeps 10 mm); AUTO backend; static pair + three modes.
  The adaptive mesh was chosen on evidence: with the fixed 10 mm mesh a 15 mm flange had two elements across and the lateral displacement was 12 % and the lateral stress 41 % too small against the 5 mm mesh (bilinear in-plane bending over-stiffens by about `0.45/n²`).
* **Accuracy against the finest static shell level of the certification ladder (2.5 mm), 46 designs per family:** displacement vertical −1.17 % … 0 (I) / −1.83 % … +0.01 % (channel); displacement lateral −1.60 % … 0 / −1.36 % … 0;
  nominal stress vertical −0.75 % … 0 / −10.4 % … +4.5 %; nominal stress lateral −14.2 % … 0 / −12.7 % … 0 (centroid sampling of the flange tips); first frequency 0 … +1.33 % / 0 … +0.98 %.
  Buckling (not calibrated, never used to reject): single-solve lowest factor of F2 against 2.5 mm is −5 % … +15 % (n = 12 per family).
* **Promotion policy: PASS.** One-sided split-conformal bands (α = 0.1, order statistic 43 of 46, pessimism taken as the larger of the quantile and the largest value seen); `REJECT_F2` only when a limit is violated after the calibrated pessimism, with the quantity named;
  `PROMOTE_LIKELY` / `PROMOTE_UNCERTAIN` otherwise; F2 never certifies; no band, no rejection. Audits: half-set bands cover 78–96 % of held-out errors (nominal 90 %, standard error ≈ 6 % at 23 points); **all 26 F2 rejections of the campaign were re-evaluated at the
  2.5 mm reference and all 26 violate the rejected limit there (0 false rejections)**; the 6 promoted-and-certified candidates stayed inside their bands for all four screened quantities (0 outside).

## Buckling clusters

* **Cluster rule.** The window `w = clamp(max(1 %, 2|last relative change of the lowest factor|, geometric tail), 25 %)` is the discretization uncertainty of the critical factor on the finest levels (never widened by a coarse level's own error, no fixed 5 % cap: a larger uncertainty widens the set of modes that must be computed).
  A run of at most 4 coarse modes inside the window around the best match is the identity span; a runner-up counts as a competitor only if it correlates above `max(0.70, best − 0.2)` and no finer neighbour explains it decisively (> 0.05); the best match must be reciprocal; a coarse set whose cluster reaches its last computed mode is ambiguous.
* **Subspace metric.** Capture `‖P_S φ‖²` of the finest tracked mode in the span (Gram matrix of the canonical metric W, project-owned Jacobi, directions below 1e-2 dropped; K/Kg-orthogonal modes are not W-orthogonal), invariant to sign, permutation and rotation inside the span, equal to the MAC for one mode; ≥ 0.90 correlated, 0.80–0.90 uncertain.
  Principal angles between the clusters of consecutive levels (singular values of `Q_aᵀ W Q_b`) are diagnostics. Clustering **PASS**, subspace correlation **PASS** (synthetic eigenbases rotated 0°…75° between levels: single-vector MAC to the finest mode below 0.80, capture and principal angles above 0.99).
* **Mesh mapping: PASS.** Every mode is sampled on the canonical wall grid of the design (independent of the mesh); a beam is expanded with rigid-section kinematics `u + θ × r` on the same grid so that beam and shell modes are correlated.
* **Split/merge: PASS.** Cluster size changes between levels are counted and flagged (`CLUSTER_SPLIT`, `CLUSTER_MERGED`, verified statuses); plates with a/b = 2.42 → merged, 2.47 → order changed, √6 → cluster of two, all within 0.6 % of the analytic minimum with a conservative bound not above it.
* **Adaptive mode count: PASS.** The finest level requests 4 modes, is re-solved with 8 when every computed mode lies inside the window, and the study is `CLUSTER_TRUNCATED` (UNVERIFIED) if the spectrum is still not closed. The buckling solver returns the converged leading eigenpairs when trailing modes of a dense cluster do not converge in 160 outer iterations
  (previously the whole solve failed: the channel lateral case at 2.5 mm with 6 modes; warning `PARTIAL_SPECTRUM`, never an unconverged mode).
* **Conservative critical factor.** The cluster **minimum**, never an average; the gate takes the more conservative of the bound of the tracked series and the bound of the identity-free lowest-factor series.
* **Uncertain-cluster rejection: PASS.** Capture 0.83 → `CLUSTER_CORRELATION_UNCERTAIN`; another family inside the window → lost; two candidates with different values (also when the coarse level's own error is 20 %) → ambiguous; non-reciprocal best match, single-mode coarse level, cluster filling the spectrum → ambiguous/truncated;
  all end `UNVERIFIED` with reason `BUCKLING_UNVERIFIED` and a plain-language explanation (tests: `test_mode_tracking`, `test_verification`, `test_autodesign`).

## I-beam

* **Phase 19 candidate (reference 40 × 40 × 3 × 3 mm, 230.8 g) — cause of the former UNVERIFIED.** Not a true shape change (match to the previous level 1.000, 0.997, 0.999), not a poor mapping (canonical grid), not insufficient refinement: the lowest three vertical modes are local buckles of the flange outstands at different axial positions (energy: top flange 56 %, bottom flange 30 %, web 13 %; relative gaps 4.4 % and 2.7 %) with mutual MAC 0.80–0.95
  (K/Kg-orthogonal, not W-orthogonal), so the runner-up of the lowest mode correlated 0.86 with it *because the modes are parallel* and each runner-up is explained by its own finer partner (MAC 1.00). The shape of the lowest mode does sharpen at the finest level (match 0.928, centroid 0.72 → 0.58), still above 0.90. Applying the rules above does not force anything: it is `TRACKED`.
* **Beam / Shell F2 / refined Shell.** Beam 0.933 mm, 282 Hz (torsion without warping); Shell F2 (6.67 mm) 0.885 mm, 428.7 Hz; refined shell (ladder 10 → 5 → 2.5 mm) 0.887 mm, bound 0.890 mm (limit 2 mm).
* **Stress.** Nominal support stress vertical 54.6 MPa `CONVERGED`; lateral 146.3 MPa `HOTSPOT_SENSITIVE` certified only through the geometric tail bound (167.3 MPa ≤ 184 MPa, `HOTSPOT_BOUNDED`: the flange-tip centroid sampling converges at first order). Raw peaks reported separately and not certified.
* **Frequency.** 425.9 Hz `TRACKED`, bound 423.0 Hz (≥ 400).
* **Buckling.** Vertical 29.953 (32.118 → 30.708 → 30.141 → 29.953, `TRACKED`, bound 29.58); lateral 14.609 (15.589 → 14.989 → 14.722 → 14.609, `TRACKED_CLUSTER`, cluster of 2 within 1.5 %, bound 14.38). Limit 1.5 unchanged.
* **T10:** not required by the policy; selective check on the lightest verified I-beam (lhs14, 224.7 g): PASS (solid section displacement 0.664 mm vertical, 2.07 mm lateral).
* **Final certification status: CERTIFIED** (`FEASIBLE`, `ALL_EXPLICIT_GATES_PASSED`).

## Channel

* The reference channel (30 × 40 × 3 × 3 mm, 190.3 g) is **rejected at F2 for the right reason**: web load twist, shell displacement 2.4 mm > 2 mm (the beam says 1.17 mm and is advisory). Phase 19 rejected it after a full certification; F2 now needs 1 s.
* Certified candidates: **lhs2** (bf 34.08, H 60.36, tw 3.62, tf 5.00 mm, 353.0 g) and **lhs5** (475.8 g). lhs2: beam 0.315 mm / 311 Hz (advisory, −53 % / −24 % against the shell, classified `EXPECTED_OPEN_SECTION_BEAM_LIMITATION`), Shell F2 0.664 mm / 410.0 Hz (5.68 mm),
  refined 0.670 mm (bound 0.679 mm); nominal stress vertical 48.3 MPa and lateral 87.4 MPa, both `HOTSPOT_SENSITIVE` and certified through the tail bound (51.8 and 96.8 MPa ≤ 184); frequency 407.4 Hz `TRACKED` (bound 403.6 ≥ 400; the lightest candidates sit on the frequency limit);
  buckling vertical 61.47, lateral 49.71 (`TRACKED`, bounds 59.6 and 49.0); T10 selective check PASS (0.635 mm vertical, 1.265 mm lateral). **Status: CERTIFIED.**
* **lhs7** (356.3 g; bf 32.5, H 55.8, tw 5.94, tf 3.70 mm): displacement 0.596 mm, nominal stress 46.4 / 139.0 MPa, frequency 406.6 Hz (bound 404.7) and vertical buckling 69.80 (bound 69.32) PASS; the lateral buckling ladder reaches the campaign deadline in the bounded campaign (twice: `TIMEOUT` at 1784 s and at 1819 s) and the 900 s per-study allowance when certified alone (`TIMEOUT`, 1179 s).
  Given 2700 s per study it **completes in 964 s and is `UNVERIFIED` (`CLUSTER_TRUNCATED`)**: the lowest lateral mode keeps its shape (MAC ≥ 0.99997 between all four levels, amplitude centroid 0.829) but its factor is oscillatory (69.94 → 66.78 → 65.51 → 68.78 at 2 028, 7 344, 27 876 and 109 746 DOFs; the last change 4.8 % makes the cluster window 9.5 %), the finest level is flagged ambiguous and no computed mode closes the window, so the chain refuses to name a factor — as designed (`BUCKLING_UNVERIFIED`; 70 % of the mode's energy lies in the loaded end zone, below the 80 % at which a mode is classed `LOAD_ZONE_MODE`; the cause of the oscillation was not isolated). A timeout and an unverified cluster are execution/evidence outcomes, never infeasibility.
* The restrained-warping stress of a twisted channel is not linear in x; the fit residual guard did not trigger on the three channels (the extrapolation is judged by the fit residual and by the convergence status of the sequence).

## Box regression

**The 139.104 g candidate (box C, 25 × 51.4 × 1.4 × 1.4 mm) is still certified: YES**, with the identical bounds: displacement 1.145 mm, nominal stress 92.2 / 141.1 MPa, frequency 448.9 Hz (bound 447.3), buckling vertical 13.998 (bound 13.447, now `TRACKED_CLUSTER`: the 10 mm level that Phase 19 trimmed is retained as a cluster link with capture 0.913),
lateral 2.835 (bound 2.792), T10 PASS, certification 765 s with three other certifications running. A second box (lhs9, 203.6 g) is certified. No box result changed.

## AutoDesign

* **Family-specific ladder (policy table).** Box: analytic/beam screen → shell → shell refinement + buckling → T10 required. I and channel: section analytics and Beam advisory → **Shell F2 screening** (calibrated) → refined shell (displacement, nominal stress, tracked modal, tracked buckling with cluster identity) → selective T10.
  Certification strictness unchanged: no candidate is verified because the beam, a correction, one mesh level or one uncorrelated mode looks fine; limits unchanged (2 mm, 400 Hz, 184 MPa, λ ≥ 1.5).
* **Bounded campaign** (`mini_campaign.py --budget 2700 --workers 4 --gpu-slots 2`, AUTO compute): **48 candidates** (box 12, I 18, channel 18), screening 24 s, 8 certification attempts, **wall time 2666 s (44.4 min)** — the replay on the final tree; it reproduced the first run (same 7 verified candidates, every gate value, band and status identical; only the durations differ).

| Family | Evaluated | Rejected at screening | Promoted | Certified (attempts) | Infeasible | Unverified | Solver failures / timeouts | Dominant rejection reason | Lightest verified |
| --- | ---: | ---: | ---: | --- | ---: | ---: | --- | --- | --- |
| box | 12 | 0 | 12 (beam-feasible) | 2 (2) | 0 | 0 | 0 / 0 | – | **139.104 g** (C) |
| I-beam | 18 | 12 | 6 | 3 (3) | 0 | 0 | 0 / 0 | F2 frequency (5), F2 lateral stress (5), F2 displacement (2) | **224.7 g** (lhs14) |
| channel | 18 | 14 | 4 | 2 (3) | 0 | 0 | 0 / 1 (campaign budget) | F2 displacement (8: twist), F2 frequency (4), F2 lateral stress (2) | **353.0 g** (lhs2) |

  Certification time (median / min / max): box 1380 / 765 / 1380 s (two candidates), I 634 / 591 / 772 s, channel 995 / 527 / 1819 s (the last is the timeout at the campaign deadline). The beam would have disagreed: the beam f1 of the three certified I-beams (282, 255, 219 Hz) is torsion without warping and would have rejected all of them; the beam displacement of the certified channels is 38–47 % of the shell's.

### Full-campaign readiness

| Family | Status | Basis | Condition |
| --- | --- | --- | --- |
| **Box** | **READY** | the Phase 19 chain is unchanged; the 139.104 g candidate was certified again in two independent runs with identical gate values; the cluster rules only turned the 10 mm level of its vertical buckling into a documented `TRACKED_CLUSTER` link | none beyond the cost below |
| **I-beam** | **READY** | beam advisory + calibrated Shell F2 screening; 3 of 3 certification attempts verified, 0 solver failures; 0 false rejections in 26 audited rejections; 0 of 6 audited promotions outside the bands; the Phase 19 `UNVERIFIED` reference is now a documented `TRACKED` result | keep the rejection and promotion audits in every campaign (the bands assume exchangeability and the optimiser drifts toward thin walls) |
| **Channel** | **READY, with one condition** | 2 of 3 attempts verified, 0 solver failures; the reference channel is rejected at F2 for the right physical reason (twist under the web load) in one second | wide, thin candidates (lhs7) need a lateral-buckling ladder of 964 s alone and then end `UNVERIFIED` (`CLUSTER_TRUNCATED`, oscillatory factor); the full driver's default per-solve allowance (`--solve-timeout 180`, studies get three times that, 540 s) would end them in `TIMEOUT`: run with `--solve-timeout 900` or more and expect some channel candidates to stay unverified. A timeout or an unverified cluster is never infeasible and never a result |
| **Overall** | **PARTIAL** | all three certification chains work and the full driver now follows the family policy (search on beam F1 / shell F2 with its true mode, robust Monte Carlo on the true mode, publication of the screening model) | the open-section path of the search, verify, robust and commit stages is covered by unit tests and bounded smokes (search, Monte Carlo and publication of the I reference) but **not** by an end-to-end driver run, which was excluded by the task; the dominance rule (a family more than 12 % heavier than the leader is not verified) would skip I and channel next to the box unless it is relaxed on purpose; the F2 bands were calibrated on a Latin-hypercube sample plus the corners of the design box, not on the designs an optimiser drifts to |

**Estimated runtime of the full workflow** (extrapolated from measured stage costs, *not* measured end to end): ladder and calibration 2–3 min; search 10–20 min for the three families (beam F1 in milliseconds, F2 with modes 0.4 s for the I-beam and 1.0 s for the channel, about 550 and 220 evaluations in the two rounds); verify 15–70 min per family for 1–3 rounds of three finalists (measured 9–23 min per certification with four running in parallel on two GPU slots); robust stage 20–80 min (a second search and verification with tightened limits, Monte Carlo in seconds); commit 1 min.
Box only (open families skipped as dominated, the default): **about 1.5–2.5 hours**; all three families verified: **about 3–4.5 hours**; up to 6 hours with timeouts. The Phase 17 planning allowance (1–3 hours, 4 hours contingency) was for the box and a beam-screened open section; the cluster-aware ladder (4 modes at the finest level) and the shell screening move it up modestly.

## Performance

All wall-clock on the DGX Spark (GB10, 20 cores, CUDA 13.0, FP64), machine idle for the benchmark runs, median of 3 on new revisions ([phase20-measurements.json](evidence/phase20-measurements.json), `tools/autodesign/bench_phase20.py`);
I reference 40 × 40 × 3 × 3 mm / channel reference 30 × 40 × 3 × 3 mm, L = 250 mm, vertical + lateral pair per call.

| Operation (public API call: assembly + solve + recovery) | I-beam | Channel |
| --- | ---: | ---: |
| **Beam advisory** static pair / pair + 4 modes | 1.0 ms / 5.9 ms | 1.5 ms / 7.4 ms |
| **Shell F2** (family mesh 6.67 / 5.0 mm) static pair / pair + 3 modes | 69 ms / 0.42 s | 125 ms / 1.00 s |
| **Refined shell F3** (5 mm) static pair / pair + 4 modes | 0.15 s / 2.10 s | 0.13 s / 1.45 s |
| Selective **T10** (15 mm) static pair / classified comparison with modal pairing | 10.1 s / 3.6 ms | 4.8 s / 2.6 ms |

Shell linear buckling, one load pattern, requested modes 2 / 4 / 6 (the finest level of a ladder now asks for 4), CPU against CUDA (AUTO selects CUDA from 8 000 DOFs):

| Mesh | DOFs (I / channel) | I-beam CPU | I-beam CUDA | Channel CPU | Channel CUDA |
| --- | --- | --- | --- | --- | --- |
| 10 mm | 2 028 / 1 716 | 1.14 / 1.43 / 1.61 s | 0.89 / 1.14 / 1.30 s | 1.45 / 1.89 / 2.20 s | 1.18 / 1.55 / 1.82 s |
| 5 mm | 7 650 / 6 426 | 8.1 / 10.6 / 11.6 s | 4.5 / 5.9 / 6.5 s | 7.6 / 9.2 / 10.9 s | 4.4 / 5.3 / 6.4 s |
| 2.5 mm | 29 088 / 24 240 | 50.6 / 63.8 / 74.3 s | 26.7 / 33.7 / 39.2 s | 59.1 / 71.8 / 82.1 s | 30.2 / 37.1 / 43.3 s |

* **Cluster correlation overhead is negligible:** `lab_mode_track` (competitors, reciprocity, Gram/Jacobi capture, principal angles, split/merge) on three real levels takes 5.3 ms, **0.0031 %** of the three buckling solves (170.6 s); mode sampling plus the 6 × 6 MAC matrix cost 0.16 % of the solve at 3.7 k DOFs and 0.005 % at 54 k DOFs. Requesting four instead of two modes on the finest level costs +26 % of that solve on CPU and CUDA alike.
* **AUTO per level** (a defect found on the way: the first level's AUTO decision pinned every finer level to the CPU) cut the I-beam reference vertical ladder (10 → 1.25 mm, 114 570 DOFs at the finest level) from 495 s to 268 s alone, and 300 s with the lateral ladder running beside it.
* Certification of one candidate through the full chain with four certifications in parallel on two GPU slots: I-beam 591–772 s, channel 527–995 s (one wide channel did not finish by the deadline, 1819 s), box C 765 s, box lhs9 1380 s. Screening of 48 candidates: 24 s.

## Validation

Ledger: [phase20-validation.json](evidence/phase20-validation.json). The debug, sanitizer and CUDA matrices ran on the final C tree; the only later changes are the Python AutoDesign tools and their unit tests (`acc452a`) and documentation, and the **release matrix was rerun at the end on the final tree** (`tools/validate.py` records the source digest of every step).

| Matrix | Result |
| --- | --- |
| **CPU release** (gcc 13.3 `-O2 -Werror`) | **PASS** — `release-core` 389.6 s (70 C suites, including the new `test_open_section`, the extended `test_mode_tracking`, `test_verification`, `test_reduced_failures`), 17 Python workflows (new: `open_section_agent`), native Dark and Light (16 steps), portability, vendor and generator checks |
| **CPU debug** (`-O0 -g3 -Werror`) | **PASS** — `debug-core` 1904 s, the same workflows, native Dark |
| **CUDA** (`tools/validate_cuda.py`, 35 steps) | **PASS** — 1578 s: build, eight suites with `LAB_TEST_COMPUTE=cuda`, SST equivalence, invalid launch, refinement, compute agent `--cuda`, compute-sanitizer memcheck/racecheck/initcheck/synccheck, native light/dark |
| **CUDA-free** (`make CUDA=0 NVCC=/nonexistent`) | **PASS** — the CLI links only `libm`/`libc`; `test_open_section`, `test_mode_tracking`, `test_verification`, `test_shell_verification`, `test_reduced_structural` and the workflows `agent_protocol`, `agent_schema`, `structural_agent`, `verification_agent`, `compute_agent`, `autodesign`, `reduced_agent`, `fidelity_agent`, `open_section_agent` pass |

* **Canonical Beam/Shell/buckling validation: PASS, not loosened and numerically unchanged** — Beam modal 16.34637 Hz against 16.35980 Hz (0.0821 %), Euler buckling 0.0256 % / 0.0064 %; Shell pressure plate 0.0746 % (16-element grid), plate modal 0.394 %, plate buckling 0.467 %.
* **Open-section validation: PASS** — 24 deterministic designs (12 I, 12 channel), 48 Beam/Shell comparisons with all preconditions satisfied and 0 `IDEALIZATION_MISMATCH`; 96 beam modes: 28 explained limitations, 31 ordinary pairs, 36 above the shell spectrum, 1 unexplained (reported); the project-owned Vlasov determinant reproduces the published closed forms (unit-tested against an independent derivation) and the shell twist of the channels within 11 %; the section record's shear centre and warping constant match the independent derivation.
* **Degenerate-mode validation: PASS, with positive and negative controls** — a synthetic ladder with eigenbases rotated 0°–75° between levels (single-vector MAC below 0.80, capture and principal angles above 0.99, sign/permutation invariant), controls that must stay ambiguous (a second family inside the window, a non-reciprocal best match, a coarse level that closes on its last mode, a cluster that fills the spectrum, load-zone modes, drift), split/merge by size change, and finite-element plates at a/b = √6 (cluster of two), 2.42 (merged) and 2.47 (order change) within 0.6 % of the analytic minimum with a conservative bound.
* **Failure tests: PASS** — `test_reduced_failures` injects an allocation failure at every allocation of the reduced structural paths (602 injection points) and, new in Phase 20, at each of the 10 allocations of the open-section evidence (beam sampling on the shell wall grid, modal pairing, the open-section comparison): every case returns `LAB_OOM` cleanly, without a leak, a partial result or corrupted state (clean under ASan/UBSan too); the subspace primitives reject invalid inputs with typed errors; the AutoDesign unit tests cover timeouts, solver failures, a missing mode, an uncertain cluster and a rejected band, each ending in a named, explainable status instead of a verdict.
* **Regression Phases 1–19: PASS** (the whole matrix above includes every earlier suite).

## Sanitizers

| Configuration | Result |
| --- | --- |
| **ASan + UBSan, clang 18.1.3**, `-O1 -fno-omit-frame-pointer -Werror`, `detect_stack_use_after_return=1`, `halt_on_error=1`, no suppressions (local runtime from `tmp/clang-runtime`) | **PASS** — `sanitize-core` 1404.7 s, 17 Python workflows against the sanitized `labctl`, native Dark (8 steps), generator checks; **0 diagnostics** |
| **CUDA** compute-sanitizer memcheck, racecheck, initcheck, synccheck | **PASS** (part of the 35-step CUDA matrix; the longest step, racecheck of the SST device kernels, takes 758 s) |

*Why not GCC.* GCC 13 with ASan and UBSan **together** is the slow part, not either alone (measured on `test_cfd3`, which takes 1.7 s in release; the campaign was running beside it): UBSan only 5.7 s, ASan only 85 s, both at `-O1` more than 240 s when stopped (Phase 19: more than 45 minutes), while the same code with clang's combined instrumentation runs the whole core in 23 minutes. Clang is therefore the supported sanitizer configuration; the slowdown of the GCC combination is the interaction of its instrumentation with the tight FP loops, not a finding about the code.

## Dependencies, persistence and API

**Dependencies: NONE new** (production or test; Python standard library only; no LAPACK, no eigen/FEM/statistics package: the Jacobi iteration for the tiny Gram, principal-angle and Vlasov determinants is project-owned).
**Persistence:** the numerical evidence container is `LABVER04` (cluster window/completeness, per-level cluster record, identity-free lowest factor); `LABVER03` evidence is simply regenerated. The project format stays LAB 13 (no definition field was added).
**Engineering API v2:** 247 tools; `structural.fidelity.compare` accepts the optional `beam_modal` / `shell_modal` results and returns `open_section` and `mode_pairs`; `structural.section.properties` returns the `open_section` analytics; the verification evidence JSON carries the cluster block. Schema digest re-frozen once.
**UI (Phase 16.1 conventions, no redesign):** the structural section tab states "Open section · shear centre … · Cw …" and that the beam is advisory; the numerical evidence panel shows the tracked status, the cluster size/window/subspace match and an INCOMPLETE flag; the near-degenerate warning is the status itself.

## Subagents

* **Opus (advisory, two consultations, both outputs verified before use).** (1) Early, after reading the code and the Phase 19 evidence, a precise question on open-section modelling and cluster mathematics. Changed because of it: beam/shell frequencies are compared per physical mode (beam expanded on the shell wall grid)
  instead of by index; the Vlasov quantities are analytic references that explain the shell and never enter a value, band or verdict; the F2 bands are signed, one-sided, with n and the order statistic reported, F2 never certifies and buckling is not calibrated; clusters use projection of the finest mode on the coarse span with a Gram matrix and Jacobi (not Gram–Schmidt, not σ_min as the gate),
  a window tied to the band without a 5 % cap, completeness at the finest level, the more conservative of two series, a load-zone energy test instead of a centroid test; statuses were designed after the I-beam data (8 modes per level), which showed an explained runner-up and clusters of 1–4 modes, not the feared dense train.
  Not adopted: excluding load-zone modes from the critical factor (reported and UNVERIFIED instead). (2) A focused review of the implementation before the campaign found real defects, all fixed: an unbounded coarse-level reach, missing reciprocity, hidden competitors on a partial coarse spectrum, inconsistent trimming, diagnostics of the wrong mode,
  and the finest-level extension on an ambiguous link (one finding, the Python status set, was already fixed).
* **Haiku (one mechanical task):** a read-only scan of the documentation for statements contradicting the Phase 20 facts: ten findings, nine verified and fixed, one left (a historical sentence in the Advanced fluid validation section).
* **Sonnet retained final ownership** of architecture, scientific decisions, implementation, integration, Git, validation and this report.

## Git

Branch `main`, no rewritten history, no branches; baseline `d09d2bbd6c8303d5ffd83fd54fd29a1bc05ac31f`. Milestone commits (each with the `Co-Authored-By: Claude Sonnet 5.5` trailer):

| Commit | Content |
| --- | --- |
| `e33c57b` | cluster tracking of nearly degenerate buckling modes by subspace identity; new statuses; `LABVER04`; partial-spectrum buckling solve; tests |
| `bfb9d34` | open-section analytics (shear centre, warping constant, Vlasov roots), the new classification, per-mode Beam/Shell pairing, API fields, schema digest re-frozen once |
| `59ffe7c` | family fidelity policy, calibrated Shell F2 screening, family-aware certification, the 24-design matrix, the bounded campaign driver |
| `8674b03` | review fixes of the cluster tracker (Opus review), region summaries, rejection audit, benchmark and fault tests |
| `88d8424` | the full campaign's search follows the family policy; CAD-mass ranking; measurements |
| `acc452a` | robust and publication stages for open sections; region evidence; documentation of the cluster and API fields |
| the commit of this report | the campaign replay on the final tree, validation ledger, readiness, report text |

Phase 20 touches 64+ files (about 8 300 insertions); the final hash is printed at the end of the session output and `git status` is clean after the last commit.

## Limitations

1. **Support and load zones are not certified** (unchanged): the nominal support stress is the section stress extrapolated from the reference region; clamp, fitting, weld and fastener are outside it; the metric is not the IIW hot-spot stress.
2. **Linear elastic bifurcation buckling only**: no imperfections, knock-down, post-buckling, plasticity or fatigue; global lateral-torsional buckling is outside the local-buckling model of the boom load cases.
3. **The cluster identity is shape-based** on a canonical wall grid with at most 8 modes at the finest level; a cluster that is not closed by the computed modes is `CLUSTER_TRUNCATED` (seen once: the lateral buckling of channel lhs7 certified alone, UNVERIFIED as designed), the partial-spectrum return assumes the block subspace did not miss an eigenvector entirely (the same proviso as the full path), and the window is a discretization window, not a model-error window.
4. **Vlasov references** are closed forms for uniform-thickness I and channel on the midlines, rigid section; twist within 11 % of the shell, coupled frequencies within a few percent for thin walls (12 % at t = 6 mm); allowances (`0.45/n²`, 15 % twist and torsion) are evidence values for the matrix's design box.
5. **F2 bands** are exchangeability-based: the optimiser drifts toward thin walls and constraint boundaries, so the audits (promoted-and-certified pairs, rejected candidates) must be kept in every campaign; the bands are per family and for this boom (L = 250 mm, 1000 N).
6. **Cost.** A certification is 8–30 minutes per candidate; the thin or wide sections need the 1.25 mm finest level (up to 200 k DOFs) and one channel exhausted the campaign budget.
7. **The thin-wall T10** remains a displacement/equivalence cross-check, not a stress or modal model.
