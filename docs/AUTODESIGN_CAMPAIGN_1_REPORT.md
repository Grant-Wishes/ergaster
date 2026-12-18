# AutoDesign Campaign 1 — Certified Structural Optimization (BOX, I-BEAM, CHANNEL)

> **Vocabulary note (Phase 23E).** This report is a historical record and keeps its words. "CERTIFIED" and "FEASIBLE" here mean what the code now calls `GLOBAL_PASS`: every required **global** gate passed on the nominal design. They are not
> complete certificates; the local support and load-introduction zones had not been checked. The re-audit of these designs under the Phase 23E policy is in [the Phase 23E report](PHASE23E_CERTIFICATION_TRUTH_REPORT.md).

First full production-style campaign of the Phase 21 AutoDesign pipeline. It is an *execution* of the existing pipeline, not a development phase.

| Item | Value |
|---|---|
| Start commit (`git rev-parse HEAD` before anything ran) | `8e25dc94c34935e653751e137043ce14707a15cb` (Phase 21 report) |
| Production code changed | **YES — one blocking fix**, commit `237729613bb1ca10e10c41c1247ca0ef73ca0b1a` (see *Defects found*) |
| Configured wall-clock ceiling | 7 h (explicit `--budget`, split over the invocations below) |
| Actual wall clock | about 5.9 h (349 min) from the first launch to the last audit (driver invocations sum to 324.7 min; the rest is the commit fix, the finalist publication, the audits and this report) |
| Profile | `full` (pop 32, gens 16, 2 refinement rounds 24×8, promote 18, F2 bands frozen from Phase 21) |
| Evidence | `docs/evidence/campaign1-results.json`, `campaign1-audit.json`, `campaign1-replay.json` |
| Campaign directory (git-ignored) | `build/autodesign/campaign1/` (52 MB: archive, ledger, journal, study cache, cert records, `report.html`, `final/`) |

Limits used everywhere: deflection ≤ 2 mm, f1 ≥ 400 Hz, support stress ≤ 184 MPa, buckling factor ≥ 1.5. Objective: minimum mass. Nothing about objectives, gates, refinement tolerances, buckling/modal rules or robustness requirements was changed.

## Operational decisions (disclosed, no gate changed)

1. **`verify_rounds` 3 → 10**, applied through a wrapper (`tmp/campaign1/run_campaign.py`, not committed). With three rounds of k = 3 candidates *no family certified anything*: every attempt ended UNVERIFIED for a genuine rule reason (lateral support-stress hotspot bound above the limit; buckling mode dominated by the load zone). More rounds only let the unchanged chain reach heavier candidates.
2. **Family denial breaker disabled for the channel pass.** After two denied extensions the breaker left the remaining channel candidates with the normal 900 s buckling budget, shorter than the cost of certifying one channel candidate (1 000–1 770 s). All of them ended TIMEOUT at 900 s, which says nothing about the designs. The pass was restarted with the breaker off.
3. The campaign was run in stages with sub-budgets (search → verify per family → audit/trap/robust/commit). SIGINT did not stop the driver promptly while certification threads were running, so three invocations ended killed (SIGKILL); resume from the stores worked each time (the path validated in Phase 21).

## Defects found

| # | What | Fix |
|---|---|---|
| 1 | `Campaign.commit_design` published the **box** as a 15 mm *solid* (`idealization 0`) although the record named it a beam. Static solves passed, but the modal solve of the 1.2–1.5 mm-web solid stagnated (`STAGNATED` after 430 s; the first attempt ended in `PCG cancelled`) and the final commit failed twice. | Publish the box with the F1 beam it was screened with and fix the clamp rotations (mask 63). Beam vs solid agree (0.652 vs 0.639 mm vertical, 2.674 vs 2.670 mm lateral). Driver smoke test now asserts the model of record; `test_autodesign_campaign` and `test_autodesign_driver` pass. The certification evidence is unaffected (shell ladders). |
| 2 | Observation, not fixed: a buckling ladder served from the study cache does not tell the budget that the cluster is unidentifiable, so the "second ladder not run" rule is learned only by a live ladder. Found by the replay. | None (no effect on this campaign's results). |
| 3 | Observation, not fixed: SIGINT does not stop the driver while certification threads run. | None. |

## SEARCH RESULTS (exploratory — nothing here is a certified claim)

| | BOX | I-BEAM | CHANNEL | Total |
|---|---|---|---|---|
| Candidates generated | 760 | 760 | 760 | 2 280 |
| Unique evaluated | 693 | 693 | 695 | 2 081 |
| Rejected at screening (F2, frozen bands) | 0 | 123 | 156 | 279 |
| Promoted to F3 shell | 36 | 36 | 36 | 108 |
| Feasible at F3 | 36 | 34 | 34 | 104 |
| Lightest exploratory (not certified) | 155.8 g `box-6b61a8cc` | 148.5 g `ibeam-86e8bcc1` | 231.3 g `channel-f33907c7` | |
| Exploratory front members | 36 | 154 | 0 | 190 |

The 190-member exploratory front mixes SCREENED and CERTIFIED candidates; no INFEASIBLE or censored candidate is in it. The channel has no front member because lighter and stiffer box/I-beam hypotheses dominate every channel candidate.

## CERTIFIED RESULTS

A CERTIFIED design passed displacement, support stress (vertical and lateral), tracked modal, tracked buckling clusters (vertical and lateral) and, for the box, the selective T10 solid cross-check, at the finest refinement level with a conservative bound.

| | BOX | I-BEAM | CHANNEL |
|---|---|---|---|
| Certification attempts | 6 | 12 | 30 |
| CERTIFIED | **1** | **2** | **0** |
| INFEASIBLE (at certification) | 0 | 0 | 0 |
| UNVERIFIED | 5 | 10 | 25 |
| TIMEOUT (censored) | 0 | 0 | 5 (2 buckling ladders, 3 cut by the sub-budget) |
| Best certified | **182.1 g** `box-291f30f1` | **258.0 g** `ibeam-22be8333` (also 268.3 g `ibeam-f77f7cc9`) | **NO CERTIFIED WINNER** |

(The 299 INFEASIBLE archive records are all screening-level rejections with an established reason: F2 / beam / geometry rule / F3 violation.)

### Global best — BOX `box-291f30f1`, 182.1 g, CERTIFIED, ROBUST_DEMONSTRATED

Design (mm): H 59.459, W 25.564, tf 2.111, tw 1.465. Published: `build/autodesign/campaign1/final/box-291f30f1-robust.lab`.

| Gate | Limit | Fine | Conservative bound | Margin on the bound |
|---|---|---|---|---|
| Deflection (vertical) | ≤ 2 mm | 0.639 mm | 0.641 mm | 68 % |
| Support stress, vertical | ≤ 184 MPa | 58.1 MPa | 58.2 MPa | 68 % |
| Support stress, lateral | ≤ 184 MPa | 110.0 MPa | 110.6 MPa | 40 % |
| f1 (tracked) | ≥ 400 Hz | 447.9 Hz | 446.1 Hz | 11.5 % |
| Buckling, vertical | ≥ 1.5 | 27.5 (`MODE_ORDER_CHANGED`) | 26.7 | 17.8× |
| Buckling, lateral (tracked) | ≥ 1.5 | 3.45 | 3.41 | 2.3× |
| T10 selective solid | pass | PASS | | |

Smallest margin in the sampled robustness set: frequency, +9.8 % over the *tightened* limit (415.3 Hz).

### I-BEAM `ibeam-22be8333`, 258.0 g, CERTIFIED, ROBUST_DEMONSTRATED

Design (mm): H 69.608, bf 51.935, tf 2.196, tw 2.363. Published: `…/final/ibeam-22be8333-robust.lab`.

| Gate | Limit | Fine | Conservative bound |
|---|---|---|---|
| Deflection (vertical) | ≤ 2 mm | 0.3006 mm | 0.3011 mm |
| Support stress, vertical | ≤ 184 MPa | 29.2 MPa | 29.2 MPa |
| Support stress, lateral | ≤ 184 MPa | 121.0 MPa | 131.3 MPa |
| f1 (tracked) | ≥ 400 Hz | 490.7 Hz | 488.5 Hz |
| Buckling, vertical | ≥ 1.5 | 20.07 | 19.59 |
| Buckling, lateral (`TRACKED_CLUSTER`) | ≥ 1.5 | 6.62 | 6.46 |
| T10 selective | pass | PASS (189 s) | |

Second certified I-beam: `ibeam-f77f7cc9`, 268.3 g (H 69.49, bf 55.85, tf 2.23, tw 2.28 mm), displacement 0.289 mm — 10.3 g heavier and 4 % stiffer than the lighter one.

### CHANNEL — NO CERTIFIED WINNER

30 attempts (27 between 231 and 360 g, three at 425–433 g): 25 UNVERIFIED, 5 TIMEOUT. The lateral buckling gate stayed open in all 25 UNVERIFIED attempts (cluster not established or load-zone-dominated, `BUCKLING_UNVERIFIED`); 14 of them also had the lateral support-stress hotspot bound above the limit, and one also the modal gate. A channel buckling ladder cost 650 s on average (maximum 1 389 s run, 1 757 s recorded); three candidates (425–433 g) were cut by the campaign sub-budget (`CAMPAIGN_TIME_BUDGET`, 17 s each) — these are *not* evidence about the designs. The 231.3 g `channel-f33907c7` remains an exploratory (SCREENED, UNVERIFIED) hypothesis only. Pathological channel behaviour ended as UNVERIFIED/TIMEOUT as specified; no cluster rule was weakened.

### Why the lightest designs are not certified (UNVERIFIED ≠ infeasible)

* **BOX** (155.8–179.3 g, five designs): vertical buckling factors are large (≫ 1.5), but the critical cluster is dominated by the load zone (`LOAD_ZONE_MODE`, ≥ 0.80 of the strain energy in the load patch), which the rule treats as not certifiable. The second (lateral) ladder is then not run by rule.
* **I-BEAM** (148.5–219.8 g, ten designs): the nominal lateral support stress is HOTSPOT_SENSITIVE and its bounded conservative value (≈187–208 MPa) exceeds the 184 MPa limit; one design fails the vertical displacement bound.
* The bounded Phase 21 run certified a 230.1 g I-beam; this campaign did not reproduce a certified design below 258.0 g. The lighter candidates the larger NSGA run found are all unproved, and the 258.0 g one is the lightest *proved*.

### Completion round

Executed after the first verified candidate of each family. For the box and the I-beam it found **no untested, F3-feasible candidate lighter than the winner**, so it ran no studies: the check ran and passed its precondition, but it did not exercise the "one more round" path. It was not tested for the channel (no verified candidate).

## ROBUSTNESS

Method (unchanged from Phase 21): 40 geometry samples evaluated with F2 plus analytic scatter for E, density and load; one-sided **95 % Clopper–Pearson lower bound** of the geometry pass fraction; limits tightened by Z99·CV (deflection ≤ 1.715 mm, f1 ≥ 415.3 Hz).

| Candidate | Geometry passes | 95 % lower bound | Model estimate (E/ρ/load scatter) | Smallest margin | Status |
|---|---|---|---|---|---|
| `box-291f30f1` (robust winner) | 40 / 40 | 0.928 | 1.0000 | 0.098 (frequency) | ROBUST_DEMONSTRATED |
| `ibeam-22be8333` | 40 / 40 | 0.928 | 1.0000 | 0.182 (lateral stress) | ROBUST_DEMONSTRATED |
| `ibeam-f77f7cc9` | not sampled | | | | certified, robustness not evaluated |
| Channel | no certified candidate | | | | |

Interpretation: with 40 of 40 passes the data support, at 95 % confidence, a geometry pass fraction of at least 0.928. A bound of 0.99 would need 299 independent samples with no failure and was **not** demonstrated. ROBUST_DEMONSTRATED means lower bound ≥ 0.90 *and* a model estimate ≥ 0.99 under the stated scatter; it is not a claim of 99 % reliability and no probability requirement was invented. The tightened-limit search was not needed (all three certified designs already met the tightened limits).

## PARETO

* Certified front (3): box 182.1 g / 0.639 mm; I-beam 258.0 g / 0.3006 mm; I-beam 268.3 g / 0.2894 mm. The box is 29 % lighter than the best certified I-beam at 2.1× its deflection; the heavier I-beam buys 4 % stiffness for 4 % mass.
* Exploratory front (190): box 36, I-beam 154, channel 0. Lighter unverified hypotheses remain visible there and removed no certified candidate.

## NUMERICAL EVIDENCE AND LIMITATIONS

* **Refinement:** displacement and stress use the 10 → 2.5 mm shell ladders with conservative bounds; certified bounds lie within 0.1–8.5 % of the fine values (the I-beam lateral stress bound, 131.3 vs 121.0 MPa, is the widest).
* **Modal:** tracked-mode gate on every certified design; the box published as a beam gives 456 Hz against 447.9 Hz for the refined shell (the certification value).
* **Buckling:** four-level tracked ladders. Mean study cost: box 626 s, I-beam 191 s, channel 653 s. Clusters: box vertical `MODE_ORDER_CHANGED` (PASS), I-beam lateral `TRACKED_CLUSTER` (PASS).
* **T10 selective:** in the chain for the box (PASS); one selective run for the I-beam finalist (189 s, PASS).
* **Screening (frozen Phase 21 F2 bands, no refit):** audit of 42 promoted designs × 4 quantities: 0 pessimism misses. Audit of 24 F2 rejections: **1 false rejection** (`ibeam-0f2ac715`), binomial tail 0.92, guard not tripped. This is the F2 rejection error the design accepts; it means a small fraction of the I-beam design space may have been wrongly excluded.
* **Trap study (T4 naive vs production):** 7 of 16 T4 "optimal" designs violate the requirements; worst deflection ×7.75; lightest claim 88.7 g — the reason the pipeline refuses to trust linear tetrahedra.
* **Unresolved:** (a) the lightest box and I-beam designs are blocked by two rules (load-zone modes, support-stress hotspot sensitivity) whose resolution needs a model of the load/support introduction, not more search; (b) the channel ladder cost (≈ 17–29 min per candidate) limits how many channel candidates a 7 h campaign can prove; (c) F2 rejection has a small false-rejection rate; (d) 40 geometry samples cannot support a 0.99 claim.

## FAILURES

| Kind | Count | Note |
|---|---|---|
| SOLVER_FAILED (candidate evidence) | 0 | |
| SOLVER_FAILED in the evaluation ledger | 3 | channel F3 modal, `BUDGET_EXHAUSTED` session cancellation from the sub-budget cut; a fresh farm reproduces them at 1.1 s; not physical |
| TIMEOUT (censored) | 5 | 2 channel buckling ladders, 3 sub-budget cuts; never promoted to INFEASIBLE |
| MODEL_INVALID | 0 | |
| Commit stage failure | 2 (fixed) | box solid modal; see *Defects found* |
| Systemic issue | **NO** (one commit-model defect, fixed) | |

## PERFORMANCE

| Measure | Value |
|---|---|
| F1 screening | ≈ 6 100 evaluations / min / worker |
| F2 screening (+modal) | 1.79 s mean, ≈ 33 / min / worker (1 459 evaluations) |
| F3 shell + modal | 34.4 s mean (152 evaluations) |
| Refined shell + modal (REF) | 14.5 s mean (24 evaluations) |
| T4 trap | 7.8 s mean (389 evaluations) |
| Static gate studies | 1–4 s each |
| Modal gate study | box 22 s, I-beam 14 s, channel 24 s |
| Buckling study (run/extended) | box 626 s, I-beam 191 s, channel 653 s mean |
| T10 selective | 189 s |
| Recorded certification time | box 3 957 s, I-beam 4 908 s, channel 29 723 s |
| Robust stage | 8.4 s (ledger / F2 samples) |
| Completion round | no solves |
| Driver wall per invocation (min) | 74.2, 46.9, 128.0, 53.9, 12.0, 7.3, 0.0, 2.3 (total 324.7) |
| GPU scheduler | limit 4 slots respected in every invocation; main verification pass: max 3 concurrent, utilisation 0.63, waits ≈ 0.4 ms; trap/robust pass: 4 concurrent, utilisation 0.09, waits 162 s total, 9.7 s maximum |

The channel accounts for 29 723 of the 38 588 recorded certification seconds (77 %) and produced no certified result.

## AUDIT

* **Dominance / certified-front audit (post-campaign, read-only):** certified and exploratory fronts recomputed from the archive equal the stored fronts; the certified front holds only CERTIFIED candidates; every CERTIFIED record has all required gates PASS; no certified candidate is displaced by an unverified one; no SCREENED candidate dominates a certified one; infeasible reasons are established; censored rows carry no violation value; no TIMEOUT / SOLVER_FAILED became INFEASIBLE; UNVERIFIED stay SCREENED. **PASS on all of them except one strict check**: `no_evidence_factor_learned_from_a_censored_row` flags 5 channel rows. The evidence factor (conservative displacement / F3 displacement, median ≈ 1.016) is a scheduling anticipation that only filters which untested F3-feasible designs enter the next round; in these rows the displacement gate completed and the censoring is in the buckling ladder or the sub-budget. It changes no class and no gate; the median over all rows and over the uncensored rows differ by 0.01 %. Reported, not hidden.
* **Deterministic replay from stored data (no solver):** every definitive certification (45) replays from the study cache with identical outcome, statuses, conservative values and modal status; classes, per-family best certified, the robust statements (recomputed from the ledger) and the identity of the committed candidate reproduce. Three channel rows cut by the sub-budget are excluded. **PASS** (the cached-ladder status had to be supplied for 5 box rows — Defect 2).
* **Final project reopen:** both published projects were reopened in a fresh host: parameters match the design (max deviation 4.5e-8 m from the unrounded design), saved revision equals the committed one, the audit trail contains draft → commit → save in order with the parameter sets of the design, the baseline project is untouched (digest equal). **PASS**.

## Artifacts

* Report: `docs/AUTODESIGN_CAMPAIGN_1_REPORT.md` (this file); evidence: `docs/evidence/campaign1-results.json`, `campaign1-audit.json`, `campaign1-replay.json`.
* HTML report: `build/autodesign/campaign1/report.html` (CERTIFIED / INFEASIBLE / UNVERIFIED / TIMEOUT separated; certified front apart).
* Final projects: `build/autodesign/campaign1/final/box-291f30f1-robust.lab`, `build/autodesign/campaign1/final/ibeam-22be8333-robust.lab`.
* Checkpoint / archive: `build/autodesign/campaign1/{archive.json,campaign.json,ledger.jsonl,journal.jsonl,studies/,certs/}`; invocation log in `campaign.json` (8 invocations: 3 killed, 2 failed, 2 completed, 1 finalization).

## Verdict

* **Best result actually certified:** BOX `box-291f30f1`, 182.1 g (vs. 258.0 g I-beam), ROBUST_DEMONSTRATED under the defined rule (40/40, 95 % lower bound 0.928, not 0.99). The channel has no certified design.
* **Is another campaign worth it?** Not with the same pipeline: the unproved lighter designs (box 155.8 g, I-beam 148.5 g, channel 231 g) are blocked by rules, not by search effort, so a second run would spend another ~6 h reproducing the same UNVERIFIED reasons.
* **Single highest-value next step:** an evidence-based treatment of the load and support introduction zones — a hotspot-stress bound for the lateral support stress and a separation of load-zone buckling modes from structural ones — so that designs whose factors are far above the limits can be certified or cleanly rejected.
