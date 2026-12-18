# Phase 21 — AutoDesign campaign hardening, out-of-sample calibration and full-pipeline readiness

Baseline: main `590bfeeca729930dbbb6db6e93657d3320cd0a02` (the Phase 20 completion). Work was performed in place on the DGX Spark (GB10, CUDA 13.0, 20 cores) with **no new dependency, no C or CUDA change and no new physics**
(`git diff 590bfee -- src include shaders Makefile` is empty). Scratch is `tmp/phase21`. The final multi-hour campaign was **not** run.

Documents: [certification policy](AUTODESIGN_CERTIFICATION_POLICY.md) · [F2 calibration](AUTODESIGN_CALIBRATION.md) · [campaign recovery](AUTODESIGN_CAMPAIGN_RECOVERY.md) · [AutoDesign fidelity](AUTODESIGN_FIDELITY.md).
Compact evidence in `docs/evidence/`: `phase21-campaign.json`, `phase21-replay.json`, `phase21-fixtures.json`, `phase21-cost-model.json`, `phase21-lhs7-diagnosis.json`, `phase21-f2-calibration.json`,
`phase21-holdout*.json`, `phase21-validation.json`.

**Decision: GO WITH EXPLICIT LIMIT** (§12). Box, I-beam and channel are READY for the first full campaign under the limits listed there.

## 1. What Phase 20 left open, and what was found

| Open item (Phase 20) | Finding | Resolution |
| --- | --- | --- |
| the full driver had never run end to end | the first integrated run found two defects of the new driver (§8) | fixed, replayed |
| the dominance rule | reproduced with a deterministic case against the baseline commit: a box leader of 139 g **known only from the beam** makes the driver declare the I-beam (225 g, **0.89 mm** against the box's 1.145 mm) dominated and skip its refinement. Mass only, an unverified leader, deflection ignored. In addition `certification.overall` let a later `TIMEOUT` hide a certain `FAIL` | evidence classes, interval domination, `COST_SKIP` (§2) |
| F2 bands calibrated on a Latin hypercube | validated on 334 held-out designs and 87 further optimiser-like designs; no miss on the side that decides rejections | frozen, one rule changed (§4) |
| extreme channel (lhs7) | 944 s ladder, 89 % in the 1.25 mm level and in a cluster re-solve that returns the same single mode (§5) | pathological and correctly handled; budget policy |
| robust / Monte Carlo / commit never run together | ran in the bounded campaign | robustness statement redefined (§7) |

## 2. Dominance, classes and fronts

Policy and rationale in [AUTODESIGN_CERTIFICATION_POLICY.md](AUTODESIGN_CERTIFICATION_POLICY.md). Final policy: classes `CERTIFIED` / `SCREENED` (includes `UNVERIFIED` attempts) / `INFEASIBLE` / censored
(`TIMEOUT`, `SOLVER_FAILED`, `MODEL_INVALID`); interval domination (conservative deflection of the dominator against the optimistic deflection of the dominated, mass exact), a strict partial order verified on a
random population; a screened candidate never dominates or displaces a certified one; censored candidates are incomparable and in no front; **certified front** (the result) and **exploratory front** (a hypothesis)
are separate; a family is skipped only by a recorded `COST_SKIP` (a certified candidate dominates its optimistic ideal point) after `family_floor` rounds. NSGA-II keeps constrained domination on the violation.
Precedence in a certification: certain `FAIL` → execution outcome → `UNVERIFIED`.

Deterministic tests (`tests/test_autodesign_campaign.py`, 30 offline tests, all PASS): **A** certified vs lighter unverified; **B** feasible vs physically infeasible; **C** unverified vs solver failed; **D** timeout vs infeasible;
**E** two feasible candidates; **F** violations of different severity; **G** missing evidence; plus partial-order properties, the Phase 20 family rule (reproduction in `tests/repro_phase20_dominance.py`), identity,
archive, precedence, atomic persistence, study cache, budget model and decisions, robust statement, fixtures comparison, directory ownership, unsupported band, completion and cost-skip rounds, censoring factor rule.
In the bounded campaign the certified front is `box-43fe20a7` (184.0 g), `box-71b24d47` (186.3 g), `box-6a07051d` (188.6 g), `ibeam-ad2a7da7` (297.3 g), `channel-52664dc3` (356.4 g): the I-beam 230.1 g
(`ibeam-80e8f024`) is certified but dominated by the lighter and stiffer box; no family was skipped.

## 3. Censoring and the budget policy

A timeout is censored evidence (§5 of the policy): recorded with the budget it was censored at, never in the population, a violation, a discrepancy or the learned evidence factor (survivor bias handled: the largest
observed factor replaces the median when 25 % or more of the candidates are censored), repeated only for a larger budget, reported apart. `budget.py` fixes per family and study class `(normal, maximum)` tiers
(static/modal 600/1200 s; buckling 900/1800 s, channel 900/2400 s), predicts the buckling ladder before it starts and decides `RUN`, `EXTENDED` (grant `min(maximum, 1.1 · upper estimate · speed)`), `REFUSED`
(`BUDGET_EXCEEDED_PREDICTED`, deterministic), `SKIPPED_NOT_CERTIFIABLE` (second ladder of a candidate whose first ended with an unidentifiable cluster) and `DENIED_EXTENSION` (two such candidates in a family).
No in-flight solver progress exists in the API (a cancelled verification study returns no partial result) and no C change was made: the progress evidence used is *between studies* (the measured slowness of the
candidate's earlier studies can only lengthen a grant), which keeps the run/refuse classification a function of frozen constants and the design alone.

The cost model was validated on **14 real ladders** (`phase21-cost-model.json`): actual / central estimate **0.21 – 1.48 (median 0.34)**, all inside the stated range [0.2, 2.0]×; the lhs7 lateral ladder (the slowest
observed) at 944 s against a central estimate of 639 s. It is a conservative envelope: almost every ladder with a 1.25 mm finest level is labelled `EXTENDED` (12 of 78 decisions in the bounded campaign), which only
raises the ceiling. In the bounded campaign: 0 refusals, 0 skips, 0 timeouts, 0 mispredictions.

## 4. Out-of-sample calibration of the F2 screening bands

Full account in [AUTODESIGN_CALIBRATION.md](AUTODESIGN_CALIBRATION.md). Summary (rules fixed before the reference was evaluated; reference = shell 2.5 mm):

| | I-beam | Channel |
| --- | ---: | ---: |
| calibration designs (Phase 20) | 46 | 46 |
| generic held-out (Latin hypercube) + near-active + thin/light | 60 + 30 + 30 | 60 + 30 + 30 |
| optimiser-like set A (audit, never fitted) | 47 | 47 |
| optimiser-like set B (confirmation, new seeds, generated after the freeze) | 46 | 41 |
| pessimism-side misses of the Phase 20 bands, exchangeable sets (5 quantities × 120) | **0** | **0** |
| same, optimiser-like A (5 × 47) | **0** | **0** |
| F2 rejections / false rejections, exchangeable | 68 / **0** | 103 / **0** |
| F2 rejections / false rejections, optimiser-like A + B | 31 / **0** | 30 / **0** |
| frozen bands, misses on set B (both sides, 5 quantities) | **0** | **0** |
| buckling, single solve F2 − 2.5 mm (24 comparisons per set) | −2.2 … +4.8 % (generic), −3.1 … +6.2 % (A) | −4.5 … +4.9 % (generic), −1.0 … +2.7 % (A) |

Displacement, nominal stress and frequency coverage: see the tables in the calibration document (F2 is systematically stiffer than the reference: displacement −0.7 … −1.9 %, frequency +0.0 … +0.9 %, lateral
stress −2 … −14 %). **One rule changed**: refitting the conformal quantile on the pool lowered the optimism bands and under-covered the optimiser's region (I-beam lateral stress: 13 of 47 beyond the band by > 0.5 %,
largest excess 0.8 %); the optimism is now the larger of the quantile and the largest observed value (as the pessimism always was), confirmed on set B with new seeds. Heteroscedastic in the F2 element size; no strata
needed because the affected side decides no rejection and no certification. Frozen: bands (166 fit designs per family), supported range (bounding box of eight features), behaviour outside it
(`SCREENING_OUT_OF_CALIBRATION_RANGE`: no rejection, never `PROMOTE_LIKELY`, unbounded deflection interval: unit test PASS). In the campaign the audit re-evaluated 16 F2 rejections (8 per open family) at the reference and compared 12 F2-versus-certified pairs (3 certified promoted candidates × 4 quantities): 0 misses; the declared rule (exact binomial tail < 0.05 after ≥ 10 checks disables F2 rejections) did not trigger.

## 5. The extreme channel (lhs7)

Candidate: channel bf 32.54, H 55.76, tw 5.94, tf 3.70 mm, 356.3 g. Per-level solves on an idle machine (`phase21-lhs7-diagnosis.json`):

| Lateral buckling ladder | 10 mm | 5 mm | 2.5 mm | 1.25 mm | 1.25 mm, 8 modes (cluster re-solve) | total |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| DOFs | 2 028 | 7 344 | 27 876 | 109 746 | 109 746 | |
| PCG iterations | 12 209 | 20 928 | 25 272 | 35 627 | 35 627 | |
| seconds | 4.6 | 18.7 | 80.6 | **419.2** | **420.9** | **944** |
| factors returned | 3 | 1 | 1 | 1 | 1 | |
| lowest factor | 69.94 | 66.78 | 65.51 | 68.78 | 68.78 | |

* **Why expensive.** 89 % of the time is the 1.25 mm level and the cluster re-solve. Iterations grow ×1.2–1.7 per halving on the lateral case of this candidate (the vertical case of the same candidate: 3.9 k → 21.8 k iterations, ×1.7–1.8 per halving, 264 s for the four levels; its cluster is complete, so the tracker needed no re-solve).
* **Is the mode-count expansion the cause?** Yes, of the second half of the cost: the re-solve with 8 modes **returns the same single mode** (identical iteration count 35 627 and factor): the block eigensolver converges only
  the lowest, so requesting more modes cannot close the cluster window. The cluster cannot be proved complete beyond the computed modes (the next mode of the coarse levels is 83 % higher); it does not extend
  *within* what is computed.
* **Is refinement driving repeated solves?** One re-solve, by design. The factor sequence is non-monotone (65.51 → 68.78, a change of 4.8 % of the finest value), which sets a 9.5 % cluster window the single returned mode cannot close.
* **Verdict.** Pathological (non-monotone convergence, partial spectrum) **and correctly handled**: `UNVERIFIED` / `CLUSTER_TRUNCATED`, never infeasible, never certified. The cluster rule was not touched.
  A cheaper handling (skipping a re-solve that cannot add modes) would be a change in `mode_tracking`/`verification_run` and was left as a documented option, not made.
* **Production policy.** Normal 900 s, maximum 2400 s, the grant of the model (≈ 1 400 s) covers the 944 s; the second ladder of a truncated candidate is not run; after two truncated candidates the family gets no
  extension. The regression run of §10 shows the outcome under this policy.

## 6. Integrated bounded campaign

`autodesign.py run --profile bounded --budget 3600 --exe build/cuda/labctl` (box 32, I-beam 32, channel 32 screening evaluations = **96**, NSGA-II population 8 × 3 generations + the seed, promotion of 6 per family,
2/2/2 candidates per family and round, one verification round, tightened search and verification always run, `gpu-concurrency 2`, 4 certification workers). Every stage ran: ladder, calibration, search,
promotion, verification (refined shell, tracked modal, tracked buckling clusters, nominal stress, selective T10), audit, trap, robust (Monte Carlo of every family winner, tightened limits, tightened search and
verification, confirmation), final commit.

| Metric (campaign B, uninterrupted) | Box | I-beam | Channel | Total |
| --- | ---: | ---: | ---: | ---: |
| candidates generated / unique evaluated | 32 / 30 | 32 / 28 | 32 / 27 | **96 / 85** |
| F2 rejections (`REJECT_F2`) | – (beam) | 8 | 22 | 30 |
| promoted to the refined shell F3 / feasible at F3 | 6 / 6 | 6 / 6 | 2 / 2 | 14 / 14 |
| refined shell solves (F3 + certification) | 8 | 8 | 3 | 19 |
| certification attempts | 2 (+1 tightened) | 2 | 1 | 5 (+1) |
| **certified** (unique) | **3** | **2** | **1** | **6** |
| buckling cluster ladders run (nominal verification 4 / 4 / 2 = 10, plus the 2 of the tightened-limit certification) | 6 | 4 | 2 | 12 |
| T10 (in the chain for the box / selective for the open winners) | 2 | 1 | 1 | 4 |
| robust evaluations (Monte Carlo) | | | | 4 |
| certification attempts ending infeasible / unverified (screening-infeasible candidates are counted in the F2 rejections and the archive: 2 / 8 / 22) | 0 / 0 | 0 / 0 | 0 / 0 | 0 / 0 |
| solver failures / timeouts / refusals | 0 / 0 / 0 | 0 / 0 / 0 | 0 / 0 / 0 | **0 / 0 / 0** |
| best certified mass | **184.0 g** (`box-43fe20a7`) | 230.1 g (`ibeam-80e8f024`) | 356.4 g (`channel-52664dc3`) | **184.0 g** box |

Wall time: **B 2 782 s (46.4 min)**; A 2 685 s (44.7 min, two invocations of 751 s and 1 933 s, see §9). Stage times (B): search 39 + 52 + 30 s, verification 1 836 / 1 220 / 1 263 s (concurrent),
audit 64 s, trap 30 s, robust 607 s (of which the tightened verification 532 s), commit 107 s.

Certified candidates (`verify-*.json`): box 186.3 g: deflection bound 0.850 mm, modal 615 Hz, buckling 17.8 / 6.77, T10 in chain PASS; 188.6 g; **184.0 g (tightened-limit winner)**; I-beam 230.1 g: bound
0.843 mm, stress 53.4 / 174.5 MPa (limit 184), modal 410.7 Hz, buckling 29.9 / 14.3, selective T10 PASS; 297.3 g; channel 356.4 g: 0.549 mm, 47.8 / 102.4 MPa, 427.95 Hz, buckling 62.9 / 53.8, selective T10 PASS.
The F2 trap stage: 2 of 8 linear-tetrahedron "optimal" designs violate the requirements, worst deflection ×5.4 the prediction. The campaign did **not** need to beat 139.104 g; the bounded NSGA reaches 184 g and the
139.104 g candidate is a separate regression fixture (§10).

## 7. Robust / Monte Carlo stage

Semantics in the policy (§7). Statements of campaign B (seed `20261015-<family>-<tag>`, 40 geometries, 100 scale draws per geometry):

| Candidate | geometries meeting every limit | 95 % lower bound | smallest margin | model estimate | Status |
| --- | ---: | ---: | ---: | ---: | --- |
| box 186.3 g | 40 / 40 | 0.928 | +0.50 | 1.000 | `ROBUST_DEMONSTRATED` |
| I-beam 230.1 g | 26 / 40 | 0.508 | −0.063 (lateral stress) | 0.595 | `ROBUST_NOT_DEMONSTRATED` |
| channel 356.4 g | 40 / 40 | 0.928 | +0.05 (frequency) | 1.000 | `ROBUST_DEMONSTRATED` |
| box 184.0 g (robust winner) | 40 / 40 | 0.928 | +0.49 | 1.000 | `ROBUST_DEMONSTRATED` |

Tightened limits (from the measured spread, `Z₉₉·CV`): deflection ≤ 1.715 mm, f₁ ≥ 415.5 Hz. The I-beam winner sits on its stress and frequency limits (as in Phase 20): its robustness is *not* demonstrated and the
campaign says so. "Demonstrated" is defined in `robust.DEFINITION` and copied into the commit record: it never means a demonstrated reliability of 0.99 (40 geometries support at most 0.928; 0.99 needs 299).
Numerical failure of a sample (tested with timeouts and solver failures injected) is counted apart, counts as a failure in the lower bound and as a pass in the upper one. Robust-stage cost: 4 Monte Carlo runs
≈ 37 s in total; the tightened verification is a certification (530 s). Deterministic: the sample and the model estimate were bit-identical in the replay.

The robust stage also found the main optimality limitation of the first-round stop (§12, limit 1): the tightened search certified a **lighter box (184.0 g) than the nominal winner (186.3 g)** that the nominal round had not
tried. A completion round (untested designs lighter than the winner) was added; the bounded profile keeps it off to stay comparable with campaigns A and B, the full campaign has it on.

## 8. What the campaign found in the driver

1. The published-parameter check compared the reopened project with the *unrounded* design; the project holds the six-significant-digit CAD expression that the evaluator and every study used. The commit of run A reported
   `consistent: False`; re-checked with the fixed code on the same saved project: True (max deviation from the unrounded design 4.8·10⁻⁸ m). Fixed (`problem.expression_value_m`) and replayed.
2. A candidate certified under the tightened limits was not registered as certified. Fixed; summary and archive count both verifications.

Both are the reason for the 3 differences in §9.

## 9. Interruption, resume and determinism

Campaign A was killed with `SIGKILL` 12.5 min in (50 studies cached, the I-beam certifications just concluded, five hosts running). The restart: marked the invocation `killed`, killed the 3 stale hosts, **reused the two I-beam
certification records without a host**, reused 37 cached studies, re-ran only the studies that were running, did not repeat any search, ladder or evaluation, created one commit. A second campaign (B) in a new directory
reproduced it:

* `compare_campaigns.py` (`phase21-replay.json`): 75 checks, 72 identical. **All gate bounds are bit-identical** (6 gates × 5 candidates, relative difference 0.0), same candidate identities of the search, same evidence
  classes and reasons, same winners, same robust sample and model estimates, same committed candidate. The 3 differences are the two defects of §8: `box-43fe20a7` absent from A's archive (and hence its fronts) and A's
  commit verification flag.
* Wall time A 44.7 min (interrupted, two invocations) vs B 46.4 min.
* Resource checks (B): GPU slots held at once ≤ 2 of 2 (933 acquisitions, utilisation 78 %, longest wait 331 s behind 10–15 minute ladders; every task completed, none starved), no `PROJECT_BUSY`, no session exhaustion
  failure, no stale process or lock after the run. `tests/test_autodesign_pool.py`: 60 shell evaluations on 3 workers (19 sessions, 6 host starts), one host `SIGKILL`ed mid-batch (all results returned, 0
  failures), a ladder cut by its cooperative deadline (`TIMEOUT`, host survives, next study runs), six workers on two slots (max 2), no process left.
* Unit and driver tests of persistence: atomic write that dies mid-way, corrupt file quarantined, journal line cut by a kill, finished campaign restarts for free (no study, no commit), campaign interrupted in the middle of
  the evidence chain resumes without repeating the six studies that finished.

## 10. Regression fixtures

`autodesign.py run --stages fixtures` certifies the Phase 20 candidates through the **same path as a campaign candidate** (cache, budget policy, shared pool, four concurrent certifications on two device slots) and
compares them with the Phase 20 gates (`tests/fixtures/autodesign_regression.json`, tolerance 0.5 % on every certified bound; `phase21-fixtures.json`). All four match.

| Fixture | Mass (CAD) | Phase 20 | Phase 21 | Largest relative difference of a certified bound | Certification | Lateral buckling ladder (granted / used) |
| --- | ---: | --- | --- | ---: | ---: | --- |
| **box C** (the regression candidate) | **139.104 g** | `FEASIBLE` | **`FEASIBLE`, certified: YES**, same gates and bounds | 3.6·10⁻⁶ | 1 401 s | 1 800 s / 582 s (vertical 767 s, cluster link at 10 mm) |
| I-beam reference | 230.85 g | `FEASIBLE` | `FEASIBLE` | 2.6·10⁻⁶ | 854 s | 1 480 s / 521 s |
| channel lhs2 | 353.013 g | `FEASIBLE` | `FEASIBLE` | 7.9·10⁻⁷ | 1 151 s | 1 517 s / 693 s |
| **channel lhs7 (extreme)** | 356.306 g | `TIMEOUT` (campaign deadline; 900 s per study) / `UNVERIFIED` with 2 700 s | **`UNVERIFIED` / `BUCKLING_UNVERIFIED`** (`buckling_lateral`: `CLUSTER_TRUNCATED`); every other gate `PASS` | 2.5·10⁻⁶ | 1 844 s | 1 407 s / 1 198 s |

The box candidate keeps its Phase 20 status with the same displacement (1.145 mm class), stress, frequency and buckling bounds: no accidental regression. The extreme channel ends **deterministically `UNVERIFIED`**
inside the budget the policy granted (1 198 s used of 1 407 s; 944 s on an idle machine; four ladders shared two device slots), is neither infeasible nor certified and did not hang the campaign; the vertical ladder
(612 s) was complete (`TRACKED`). The bounded campaign itself does not reach 139.104 g (its NSGA-II has 8 individuals and 3 generations): the fixture is the regression, the campaign the integration test.


## 11. Performance and full-campaign estimate

Measured in the uninterrupted bounded campaign B (`summary.json: performance`; per-worker figures; the machine ran four certifications and the farm at once on two device slots, so ladders are slower than on an idle
machine):

| Operation | Measured | Throughput |
| --- | --- | --- |
| F1 beam evaluation (box search) | 8 ms (n = 47) | 7 700 / min / worker |
| F2 shell static pair (n = 85) / with the true modal solve (n = 157) | 0.16 s / **2.43 s** (max 5.7 s) | 380 / **24.6** per min per worker (≈ 200 / min with 8 workers) |
| refined shell F3 static pair (n = 11) / with modal and buckling screen (n = 26) | 0.66 s / **24.9 s** (max 42 s) | 91 / **2.4** per min per worker |
| reference REF 2.5 mm with modal (audit of F2 rejections, n = 16) | 19.9 s (max 46 s) | 3.0 / min / worker |
| certification static studies (n = 60) / tracked modal (n = 6) | 22 s / 23 s | |
| **tracked buckling ladder** (n = 12; 4 levels, cluster tracking) | **369 s** (190 – 710 s) | 0.16 / min / worker |
| selective T10 (beam + shell + solid, classified comparison) | I-beam 305 s (under contention), channel 58 s | |
| robust stage | Monte Carlo 4 runs ≈ 37 s in total; tightened search 39 s; tightened verification 532 s (a certification) | |
| final certification + commit | 107 s (cached studies, explicit T10 comparison, draft → diff → commit → save → reopen, 31 audited actions) | |
| certification of one candidate | 854 – 1 438 s (5 concurrent), 530 s alone | effective 367 s per certification at 5 concurrent |
| scheduling | GPU slots: ≤ 2 of 2 at once, utilisation **78 %**, 933 acquisitions, longest wait 331 s; certification pool: 5 893 study-seconds on 4 workers in a 1 836 s stage = **80 %** | |

**Estimate of the future full campaign** (full settings: population 32 × 16 generations + 24 × 8 refinement, 18 promotions per round, 3 candidates per round and family, up to 3 verification rounds, 1 completion round,
tightened search and verification, trap 32 × 12; *derived from the unit costs above, not measured end to end*). Search is sequential by family; verification is concurrent and GPU-bound (≈ 367 s of wall per certification at the
measured concurrency, ≈ 250 s with a single family running).

| Scope | Normal | Pessimistic | Composition |
| --- | ---: | ---: | --- |
| **Box only** | 1.0 – 1.5 h | ≈ 2.5 h | search 5 min; 3 – 6 certifications 15 – 35 min; trap 5 min; robust 1.5 min + 3 – 6 certifications 15 – 35 min; commit 2 min. Pessimistic: three rounds, completion, two robust rounds |
| **I-beam only** | 1.0 – 1.5 h | ≈ 2.5 h | search 8 min (F2 with the true mode: 3.9 min + promotion 3.5 min); certifications as above (≈ 530 – 850 s each); audit 2 min |
| **Channel only** | 1.5 – 2 h | ≈ 3.5 – 4 h | search 8 min; certifications 1 000 – 1 200 s each; pessimistic: lhs7-like candidates (1 200 s each; after two, the family gets no extension) |
| **All three families** | **2 – 3 h** | **5 – 6 h** | search 20 min (sequential); verification 55 min per set of nine certifications, a completion set up to +55 min; robust 30 – 40 min; trap, audit, commit 10 min. Pessimistic: three rounds (27 certifications ≈ 165 min), completion, two robust rounds, truncated channel candidates |

Phase 20 estimated 3 – 4.5 h for the all-family case from microbenchmarks; the integrated measure is lower for the normal case (certifications overlap on the device) and similar for the pessimistic one. A `--budget` is
recommended (§12); studies that cannot finish inside what remains are not started.


## 12. Decision

**GO WITH EXPLICIT LIMIT.** The full AutoDesign campaign can be run next without further development, with the limits below stated in its report. The precondition raised in the final review — the 139.104 g box re-certified with its
Phase 20 bounds — is met (§10).

| Family | Readiness | Basis |
| --- | --- | --- |
| **Box** | **READY** | 3 candidates certified in the integrated campaign (184.0, 186.3, 188.6 g), the 139.104 g fixture identical to Phase 20, T10 in the chain, robust statement demonstrated |
| **I-beam** | **READY** | 2 certified (230.1, 297.3 g) and the reference fixture; 0 false rejections in 99 held-out F2 rejections (68 + 16 + 15) and 8 re-checked in the campaign; the winner's robustness is *not* demonstrated (on its stress and frequency limits) and is reported as such |
| **Channel** | **READY, with conditions** | 1 certified (356.4 g) and lhs2; wide thin candidates in the lhs7 region close `UNVERIFIED` after ≈ 20 minutes each; after two such candidates the family gets no extension and the second ladder of a truncated candidate is not run |
| **Overall** | **GO WITH EXPLICIT LIMIT** | every stage ran end to end, determinism and resume shown, F2 bands validated out of sample, policy reviewed twice |

**Limits to state in the campaign report** (from the final review, all accepted):

1. **The winner is the lightest *proved* candidate, not the lightest that exists.** The first verification round stops at a winner; the buckling ordering can postpone a light design whose coarse factor is low; the
   F3 × evidence-factor filter prunes. Evidence in this phase: the tightened search certified 184.0 g where the nominal round stopped at 186.3 g. Mitigation: `completion_rounds = 1` (full campaign default;
   unit-tested, not run in the bounded campaign). The ideal point of a family used by `COST_SKIP` is the optimistic point *of the designs the search visited*.
2. **The F2 bands are empirical.** The pessimism and optimism are the largest observed values (166 designs per family) inside the bounding box of the calibrated features; a new design has a probability of about
   1/(n+1) per quantity of exceeding them. The I-beam lateral-stress optimism has a margin of 0.04 percentage points on the confirmation set. The campaign monitors them (`GuardBand`: 28 checks, 0 misses here) and, if the declared
   rule trips, disables F2 rejections instead of recalibrating.
3. **"Robust" means exactly `robust.DEFINITION`**: a lower bound of 0.928 on 40 geometries at nominal scatter parameters and a model estimate; never a demonstrated 0.99.
4. **`UNVERIFIED` and censored are not "not feasible".** A family may close without a certificate for cost (truncated clusters, timeouts); the report lists them apart. The pathology is correlated in a region: the
   family circuit breaker (two truncated candidates) is a cost decision, recorded.
5. **Duration is not guaranteed.** The cost model is a conservative envelope without in-flight progress; the duration is bounded by the per-study caps (900 / 1 800 / 2 400 s) and by `--budget`. Run with an explicit
   `--budget` of about 7 h.
6. **Paths without a real end-to-end execution in the bounded campaign:** verification rounds 2 – 3, the censoring factor rule, a real `COST_SKIP`, the completion round, `robust_search = if_needed`, `SKIPPED` and `DENIED`
   decisions, `REFUSED`. They are covered by deterministic unit tests of the decision logic and by the stubbed-study driver test on the real API, not by a campaign.
7. **Before launching:** the fixtures stage (done), `tools/validate.py` green, an idle machine, **no rebuild of `build/cuda/labctl` during the campaign**, one campaign process per directory (enforced), private project
   copies (automatic), the same command to resume after an interruption.

Main residual risk (from the final review): not wrong certificates — rejections show 0 false in every set — but a result that is *less optimal and less complete than it looks*: a non-minimal winner and one family, probably the
channel, consumed by truncated clusters. Both are visible afterwards (`summary.json`: censored counts, `performance.study_seconds_by_family`, the exploratory front).


## 13. Validation and regression

No C, CUDA or shader file changed (`git diff 590bfee -- src include shaders Makefile` is empty), so the native matrix is a **regression confirmation of the unchanged production code with the changed Python tree**, not
validation of new C; the Phase 17–20 canonical validation thresholds (Euler–Bernoulli, beam modal, plate pressure/modal/buckling, cluster tracking) are in the core suites and were not touched. Ledger: `phase21-validation.json`.

| Matrix | Result |
| --- | --- |
| C suites, release (`tools/validate.py release`: `make all test`) | **PASS**, core 390 s |
| C suites, debug (`-O0 -g3`) | **PASS**, core 1 900 s |
| Engineering API v2 / agent workflows (protocol, schema, providers, golden, thermal, structural, fluid, verification, compute, nonlinear, fidelity, open-section, reduced; 20 Python suites with the three new ones) | **PASS** in release, debug and sanitize |
| native acceptance (Dark and Light, foundation / CAD / mechanics / electrical / agent / thermal / structural / fluid) | **PASS** |
| **ASan + UBSan** (clang 18.1.3 with the local runtime, `-O1`, `halt_on_error`) | **PASS**: core 1 405 s, 38 steps, **0 sanitizer diagnostics** |
| **CUDA validation** (`tools/validate_cuda.py`) | **PASS**: 35 steps, 26.2 min: build, suites with `LAB_TEST_COMPUTE=cuda`, SST equivalence, invalid launch, refinement, compute agent, `compute-sanitizer` memcheck / racecheck / initcheck / synccheck on `spd`, `compute`, `compute_domains`, `sst_cuda` (16 sanitizer steps) |
| all records of `tools/validate.py` (release + debug + sanitize) | 105 steps, **105 passed, 0 failed** |
| AutoDesign suites | `test_autodesign` (lab-vs-theory, certification chain), `test_autodesign_campaign` (30 offline tests), `test_autodesign_driver` (196 s release, 910 s debug, 911 s sanitize), `test_autodesign_pool` (20 / 79 / 78 s): **PASS** in all three builds |
| open-section / buckling / T10 fixtures of Phase 18–20 | unchanged and **PASS** (`open_section_agent`, `fidelity_agent`, `verification_agent`, `structural_agent`; the four campaign fixtures of §10 match to 3.6·10⁻⁶) |

Failure tests added (§55 of the task): dominance (A–G, partial order), checkpoint write / read (atomic write interrupted, corrupt file quarantined, journal line cut), resume (finished campaign restarts for free,
interrupted campaign resumes, killed owner recognised, a second live owner refused), candidate archive (merge, evidence never goes backwards, damaged file), held-out calibration loading (Phase 20 and frozen layout, out-of-range, guard band),
timeout classification (censored reuse by budget, certain `FAIL` before `TIMEOUT`, refusal and skip are `UNVERIFIED` not execution failures), worker recovery (host `SIGKILL`, session recycling, cooperative cancellation),
robust-stage partial failure (timeouts and solver failures injected, nothing evaluated), final commit (explicit T10, reopen, baseline digest).


## 14. Subagents

* **Opus 5.5** — two consultations, advisory (Sonnet decided and implemented). (1) *Methodology*, after reading the Phase 20 report and isolating the dominance and calibration issues: interval domination with classes only in the
  archive (NSGA-II unchanged), `COST_SKIP` only against a certified leader's dominance of the optimistic ideal point, certain `FAIL` before `TIMEOUT`, exact binomial acceptance tests with a held-out set and an optimiser-like
  audit set that is never reused, a predictive cost model as the primary budget instrument (the C progress watchdog deferred and in the end not built), Clopper–Pearson robustness with numerical failures counted apart. The property test written
  for the order then exposed a transitivity counterexample in my first rule for screened-against-screened candidates; interval domination fixed it. (2) *Final review* of the measured evidence before the decision: GO WITH EXPLICIT LIMIT, the fixture precondition, the unsupported-band hole, the completion
  round, the skipped second ladder and the family circuit breaker, the robustness record in the commit; all accepted and implemented before the freeze.
* **Haiku 5.5** — one read-only consistency task: ≈ 170 figures of this report, the calibration document and the policy compared with the evidence JSON files. It reported 15 discrepancies; I checked each one against the
  files: 4 factual errors (a miscount of exceedances of the Phase 20 optimism bands, a swapped pair 21 / 15, a family attribution of the rejection counts, a margin of 99.97 % that is 99.7 %), 6 stale or rounded figures
  (offline test count 30, 0.549 mm, 44.7 min, 4.8 % of the finest value, 1 407 s, −0.97 %) and 5 definitions to state (what the ladder, promotion-pair and infeasible counts count). All corrected; the other figures matched.
* **Sonnet 5.5** retained architecture, implementation, integration, the campaigns, Git and the final validation, and checked every subagent conclusion against the code and the measurements (e.g. the transitivity counterexample, the
  band-extrapolation hole and the 39/40 bound were reproduced before being accepted).


## 15. Dependencies, persistence, git

* **Dependencies:** none added (standard library only; no numpy, no optimisation library, no server). No model downloaded.
* **Commits** on `main`, each ending with the `Co-Authored-By: Claude Sonnet 5.5` trailer, no history rewritten: `9a4cc8c` evidence classes, dominance, resume, budget, robustness; `a79b1fe` fixtures stage, comparison tool, finalist
  trail, held-out tooling; `67d92fb` F2 calibration frozen and validated; `317bb60` findings of the first integrated run; `2c9f2ea` policy refinements of the final review; `49ea870` fixture evidence; `dcf4016` report draft; and the
  commit that contains this report and the validation ledger (its hash is `git rev-parse HEAD`).
* **Persistence:** all work is under `/data/lab` (scratch in the ignored `tmp/phase21`); `/data/ai` and `/data/monitoring` were not written by this phase (the services that live in `/data/ai/state` and `/data/ai/private-cipher`
  updated 19 of their own state files in the meantime; `/data/monitoring`: 0 files changed).
* **Not done on purpose:** the final multi-hour campaign was not started; no new physics; no UI change; Engineering API v2 unchanged.

