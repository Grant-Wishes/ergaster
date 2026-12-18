# AutoDesign calibration: the Shell F2 screening bands, validated out of sample and frozen

Phase 20 calibrated the one-sided error bands of the Shell F2 screening level (open sections) on a fixed-seed Latin hypercube plus the corners of the design box (46 designs per family). The
open question was whether those bands hold on **designs they were not fitted on**, and in particular on the designs an optimiser actually visits. Phase 21 answers it with measurements, freezes
the bands, the datasets and the supported range, and states what happens outside it. Code: `tools/autodesign/holdout_f2.py` (design, measure, analyze), `freeze_calibration.py`,
`calibration.py`, `screening.py`. Evidence: `docs/evidence/phase21-*.json`.

F2 never certifies. It screens: a **rejection** needs the F2 value to violate a limit even after it is moved by the calibrated *pessimism* (how much worse than the reference F2 can be);
the *optimism* (how much better) only decides whether a pass is *likely* to be confirmed. Both are promoted; the refined shell chain decides.

## 1. Datasets

| Set | Designs per family | Role | How it was made |
| --- | --- | --- | --- |
| calibration (Phase 20) | 46 | fit | Latin hypercube seed 20 + feasible corners of the design box; `phase20-f2-calibration.json` |
| generic held-out | 60 | fit after validation | independent Latin hypercube (seed 2101, 400 candidates screened by F2, none equal to a calibration design) |
| near-active | 30 | fit after validation | from the same pool: smallest F2 margin of a limit within ±20 % (where a screening decision is taken); chosen on the F2 result only |
| thin/light | 30 | fit after validation | from the same pool: wall thickness in the lower third of the range (where an optimiser drifts for mass); chosen on the geometry only |
| optimiser-like A | 47 | **audit, never fitted** | the front and the least-violating neighbours of two short NSGA-II runs on F2 (seeds 2111, 2112; the real `Campaign.make_problem`, true modal frequency), frozen **before** their reference was evaluated |
| optimiser-like B (confirmation) | 46 (I) / 41 (C) | **final test, never fitted, never used to choose** | two more NSGA-II runs (seeds 2121, 2122), generated after the bands were frozen, excluding every earlier design |

Reference: shell 2.5 mm, static pair + 3 modes, the same revision and mesh policy for F2 and reference. Errors are signed and relative, `(F2 − REF) / REF`. Design lists:
`phase21-holdout-designs.json` (fingerprint `bd01bec4b1e99f25`), `phase21-holdout-designs-confirmation.json` (`c23c5e971ba8a2a8`). Measurements: `phase21-holdout.json`,
`phase21-holdout-confirmation.json`, `phase21-holdout-buckling-optimiser.json` (buckling of set A); analyses: `phase21-holdout-analysis.json`, `phase21-holdout-confirmation-analysis.json`.

## 2. Acceptance rules (fixed before the reference of the held-out designs was evaluated)

* **Unit**: per family and quantity, on the coarse regime (F2 mesh larger than the 2.5 mm reference; with the reference mesh the error is exactly 0 and says nothing about the band). All 334
  held-out designs are in the coarse regime (the identical-mesh designs of the calibration set are corners).
* **Miss**: the pessimistic-side error exceeds the band by more than 0.5 % of the value ("material"; strict counts are reported too).
* **Coverage test**: exact one-sided binomial test of `H0: miss probability ≤ 0.1` at level 0.05, Holm-adjusted over the quantities of the family. Group tested: the exchangeable sets.
* **Decision test**: of the F2 *rejections* produced by `screening.screen` with the band, how many are false (the reference does not violate the rejected quantity)? Same exact test.
* **Shift audit**: the optimiser-like sets, same tests; a decision taken on set A needs a new set with other seeds (set B).

## 3. Result for the Phase 20 bands (before any change)

Per family and quantity, the pessimism band and the held-out errors (`n` = 120 exchangeable designs, 47 optimiser-like; full tables in `phase21-holdout-analysis.json`):

| Family | Quantity | Pessimism band | Misses on the exchangeable sets (material / strict) | Misses on optimiser-like A | Signed error range (all held-out) |
| --- | --- | ---: | --- | --- | --- |
| I-beam | displacement vertical | 0.0000 | 0 / 1 (excess +0.01 %) | 0 / 0 | −0.72 % … +0.01 % |
| I-beam | displacement lateral | 0.0000 | 0 / 0 | 0 / 0 | −1.48 % … −0.11 % |
| I-beam | nominal stress vertical | 0.0000 | 0 / 0 | 0 / 0 | −0.65 % … 0.00 % |
| I-beam | nominal stress lateral | 0.0000 | 0 / 0 | 0 / 0 | −14.1 % … −1.9 % |
| I-beam | first frequency | 0.0000 | 0 / 0 | 0 / 0 | +0.03 % … +0.90 % |
| Channel | displacement vertical | 0.0001 | 0 / 0 | 0 / 0 | −1.92 % … 0.00 % |
| Channel | displacement lateral | 0.0000 | 0 / 0 | 0 / 0 | −0.97 % … 0.00 % |
| Channel | nominal stress vertical | 0.0451 | 0 / 0 (largest positive error +0.83 %) | 0 / 0 | −9.9 % … +0.8 % |
| Channel | nominal stress lateral | 0.0000 | 0 / 0 | 0 / 0 | −11.1 % … 0.0 % |
| Channel | first frequency | 0.0000 | 0 / 0 | 0 / 0 | 0.00 % … +0.88 % |

* **Coverage on the side that decides rejections: no miss in 5 × 120 exchangeable and 5 × 47 optimiser-like comparisons per family**; every Holm-adjusted tail is 1.00. The 78–96 % "coverage" seen
  in Phase 20 on 23 audit points was sampling noise (Phase 20 stated it as such); it does not reappear.
* **Decisions**: 68 (I-beam) and 103 (channel) F2 rejections among the exchangeable designs, 16 and 15 among the optimiser-like ones, **zero false rejections** (and 15 / 21 among the near-active designs, I-beam / channel).
* F2 is systematically *stiffer* than the reference (lower displacement and stress, higher frequency); it is never pessimistic except for the channel's vertical stress, whose rare positive errors
  (+0.83 % at most) are far inside its 4.51 % band. This is why the pessimism bands are ≈ 0 and why a rejection is safe.
* **Optimism side** (informational: it only separates *likely* from *uncertain*): the Phase 20 optimism bands are the 90th-percentile quantiles of 46 points. On the exchangeable designs 1–17 %
  of the points exceed them strictly, by at most 0.4 % of the value for the small bands (I-beam vertical stress: 20 of 120, band 0.29 %, largest error 0.65 %). On optimiser-like set A the
  Phase 20 bands are exceeded strictly by 2 – 15 of 47 I-beam designs per quantity (frequency 15, vertical stress 11) and 0 – 1 of 47 channel designs, never by more than 0.5 % of the value (largest excess about 0.2 %).

### What the refit exposed, and the rule that follows (not widened blindly)

Refitting the same quantile rule on the pool of 166 designs *lowers* several optimism bands (I-beam lateral stress 14.11 → 13.31 %): a quantile of more points is a smaller number. Checked against the
never-fitted set A, those bands under-cover the optimiser's region: **13 of 47 I-beam designs exceed the 13.31 % lateral-stress band by more than 0.5 % (largest excess 0.8 %)**, and 24–26 of 47 exceed
the lateral displacement, lateral stress and frequency bands strictly. The optimiser concentrates in the tail of the error distribution; a 90th-percentile band is the wrong summary of a tail.

* **Regime**: the error grows monotonically with the F2 element size (`by_F2_mesh_size_mm` in the analysis): I-beam lateral stress −1.9 … −10 % at 2.5–5 mm, −4.6 … −13.3 % at 5–8 mm, −9.1 … −14.1 %
  at 8–10 mm. The adaptive F2 size is `min(10, max(2.5, min(bf, H) / 6))` mm, so wide sections get the coarsest elements; thin-flange wide I-beams are what an optimiser likes.
* **Family and metric**: the I-beam lateral stress (flange bending, in-plane) and, by a fraction of a percent, the small-band quantities of both families. Heteroscedastic: yes, in the element size.
* **Decision**: no strata. The affected side decides no rejection and no certification, the excess is ≤ 0.8 % of the value, and strata on the F2 size would add parameters fitted on a handful of
  designs per class. The simplest defensible rule is the one the pessimism already had: **optimism = the larger of the conformal quantile and the largest value observed** in the fit set
  (n = 166 per family): conservative where the bias should be toward caution (a pass is called *likely* only if it survives the worst observed optimism). Stratification stays available and is not needed.
* Because set A informed that choice, it cannot validate it: the final test is set B (new seeds, generated after the freeze).

## 4. Frozen bands (`phase21-f2-calibration.json`)

Fit set: calibration (46) + generic held-out (120) = **166 designs per family**; audit set: optimiser-like A (47). One-sided split-conformal quantile at α = 0.1, with the observed maximum
as a floor on both sides.

| Quantity | I-beam pessimism | I-beam optimism | Channel pessimism | Channel optimism |
| --- | ---: | ---: | ---: | ---: |
| displacement vertical | 0.0001 | 0.0117 | 0.0001 | 0.0192 |
| displacement lateral | 0.0000 | 0.0160 | 0.0000 | 0.0136 |
| nominal stress vertical | 0.0000 | 0.0075 | 0.0451 | 0.1038 |
| nominal stress lateral | 0.0000 | 0.1415 | 0.0000 | 0.1271 |
| first frequency | 0.0000 | 0.0133 | 0.0000 | 0.0098 |

Quantities are stated as fractions of the value (displacement and stress combine with the nominal shear before the band is applied: the band was fitted on the axial value, which has the larger
relative error, so the combined stress is treated conservatively).

### Final test: optimiser-like set B (new seeds, never fitted, never used to choose)

| Family | Designs | Misses, pessimism side (strict) | Misses, optimism side (strict) | F2 rejections | False rejections | Smallest remaining margin of the optimism band |
| --- | ---: | ---: | ---: | ---: | ---: | --- |
| I-beam | 46 | 0 of 5 × 46 | 0 of 5 × 46 | 15 | **0** | lateral stress: error −14.12 % against the 14.15 % band (margin 0.04 %) |
| Channel | 41 | 0 of 5 × 41 | 0 of 5 × 41 | 15 | **0** | vertical stress band 10.38 %, error −9.16 % |

The I-beam lateral stress optimism sits at the edge of its band: the frozen value is the largest observed error and the new set reaches 99.7 % of it (margin 0.04 percentage points). It is the only quantity where F2 is
close to unreliable as a *likelihood* statement; it never rejects anything.

## 5. Buckling

Buckling is **not calibrated and never used to reject**: ten-millimetre-class elements put few elements across a local plate and a coarse level can follow another mode (Phase 19). It is measured
for information: single lowest-factor solves of both load patterns at the F2 mesh against 2.5 mm, 12 designs per family and set (24 comparisons each).

| Family | Set | n | Signed error F2 − REF (min … max) | Mean |
| --- | --- | ---: | --- | ---: |
| I-beam | generic held-out | 24 | −2.2 % … +4.8 % | +1.8 % |
| I-beam | optimiser-like A | 24 | −3.1 % … +6.2 % | +2.6 % |
| Channel | generic held-out | 24 | −4.5 % … +4.9 % | +0.8 % |
| Channel | optimiser-like A | 24 | −1.0 % … +2.7 % | +1.6 % |

The Phase 20 range of −5 … +15 % (12 values) was a small-sample overestimate. The screening still treats a factor under three times the requirement as `BUCKLING_NEAR_REQUIREMENT`, and the campaign
uses the single-solve factor at F3 (5 mm) only to *order* the candidates of a verification round (`buckling_order_margin`), never to reject one.

## 6. Supported range and behaviour outside it

The supported range is the bounding box (not the convex hull: 166 points in four dimensions leave a hull far too thin) of every feature over the fit **and** the audit designs:

| Feature | I-beam | Channel |
| --- | --- | --- |
| flange width bf [mm] | 15 … 60 | 15 … 60 |
| depth H [mm] | 20 … 70 | 20 … 70 |
| web thickness tw, flange thickness tf [mm] | 1.2 … 6.0 | 1.2 … 6.0 |
| F2 element size [mm] | 2.5 … 10.0 | 2.5 … 10.0 |
| F2 size over the thinnest wall | 0.42 … 8.33 | 0.42 … 8.33 |
| web slenderness (H − 2 tf) / tw | 1.33 … 56.3 | 1.33 … 56.3 |
| flange slenderness | 0.75 … 24.5 | 1.50 … 49.0 |

`SCREENING_OUT_OF_CALIBRATION_RANGE` (`screening.out_of_range`): a design with any feature outside its interval gets `PROMOTE_UNCERTAIN` and the flag; **no F2 rejection is possible and it is never
`PROMOTE_LIKELY`** (the withheld rejection is kept in the record for the audit). The design box of the campaign equals the calibrated one, so nothing is outside it today; the rule protects a
campaign run with other bounds, other limits of the family policy or a family that was never calibrated (no band, no rejection).

## 7. What the campaign checks while it runs

`screening.GuardBand` counts, against the nominal rate of the bands (α = 0.1), (1) certified promoted candidates whose F2-versus-certified error fell on the pessimistic side beyond the band
and (2) a deterministic sample of F2 *rejections* re-evaluated at the reference (shell 2.5 mm; 2.5–10 s each): a false rejection is a miss. The audit of promoted candidates alone is blind to wrong
rejections — promotion is selected by the band — which is why the second kind exists. After at least 10 checks an exact binomial tail below 0.05 **disables F2 rejections** (every candidate is promoted,
by mass) and records the event; the guard never changes a band. The rule is declared here, before the campaign.

## 8. Reproduction

    python3 tools/autodesign/holdout_f2.py design  --out docs/evidence/phase21-holdout-designs.json                     # frozen design lists (seeds 2101, 2111, 2112)
    python3 tools/autodesign/holdout_f2.py measure --designs docs/evidence/phase21-holdout-designs.json --out docs/evidence/phase21-holdout.json
    python3 tools/autodesign/holdout_f2.py analyze --measure docs/evidence/phase21-holdout.json --out docs/evidence/phase21-holdout-analysis.json
    python3 tools/autodesign/freeze_calibration.py --calibration docs/evidence/phase20-f2-calibration.json --holdout docs/evidence/phase21-holdout.json --out docs/evidence/phase21-f2-calibration.json
    python3 tools/autodesign/holdout_f2.py design --only-optimiser --optimiser-seeds 2121,2122 --exclude docs/evidence/phase21-holdout-designs.json \
        --out docs/evidence/phase21-holdout-designs-confirmation.json
