# Structural fidelity and certification

One CAD parameter set drives the section record and the explicit region idealization. The supported
families are box, I and channel. Length, width/depth, web and flange thickness are shared length-parameter
references, not three independent geometries.

| Level | Representation | Requested size | Role |
| --- | --- | --- | --- |
| F1 | 3D Timoshenko beam | 25 mm | Global-response search and modal screening |
| F2 | Rectangular MITC4 shell | 10 mm (box); open sections: min(10 mm, max(2.5 mm, min(flange width, depth)/6)) | Working surface model. **Screens the open families** (see [Family policy](#family-policy)); stress and buckling screening |
| F3 | Rectangular MITC4 shell | 5 mm | Promotion and comparison |
| F4 | T10 solid | 15 mm | Selected cross-check of the section displacement and equivalence; **not** a stress model for thin walls |
| T4 | Linear tetrahedron | 12 mm | Low-trust diagnostic only |

These are different physical idealizations, not an automatic accuracy ordering. The ladder is **not** one ladder for every family: see the family policy. Beam does not represent
section distortion, local plate instability or channel warping. Shell does not resolve through-thickness
stress or a 3D joint. T10 with elements larger than 2.5 times the mean wall thickness (2V/S) raises
`SOLID_THIN_WALL_UNRESOLVED`: its stress and modal response are not comparable and the comparison says so.

## Family policy

`tools/autodesign/policy.py` is the one table that says, for every section family, which model screens, which only advises, which gates are required
and when the solid is used. The evaluator, the screening module, the certification chain and the campaign read it; nothing else branches on the family name for a fidelity decision.

| Family | Beam | Screening | Required gates | T10 |
| --- | --- | --- | --- | --- |
| box | **SCREEN** (validated strong predictor: 139.104 g candidate within 1–2 % of the shell) | F1 beam | geometry, displacement, nominal stress ×2, modal, buckling ×2, T10 | REQUIRED |
| I | **ADVISORY** | F2 shell | the same without T10 | SELECTIVE |
| channel | **ADVISORY** | F2 shell | the same without T10 | SELECTIVE |

For I and channel the beam omits warping torsion and shear-centre kinematics ([Open-section fidelity](OPEN_SECTION_FIDELITY.md)): its first mode is Saint-Venant torsion
(I-beam 282 Hz against a shell lateral bending of 427 Hz), the web load of a channel misses the shear centre and the section twists (beam 1.17 mm, shell 2.44 mm). It is
advisory: mass, ranking and uncoupled bending. It never rejects and never promotes. A beam/shell disagreement carries the class `EXPECTED_OPEN_SECTION_BEAM_LIMITATION`
when the closed-form Vlasov model explains it; that is **not** a candidate failure, and `explanation` in the certification record says so in words.

**Selective solid.** The solid is run for the lightest verified candidate of an open family (`selective_solid`), for local 3D checks and for model calibration, never for every
candidate. A thin-wall solid keeps `SOLID_THIN_WALL_UNRESOLVED` and is judged on the section displacement and equivalence only; a T10 modal solve of an unresolved wall is not attempted.

## Screening and promotion (open sections)

F2 is a stiffer shell than the refined ladder: displacement and stress lower, frequency higher. `tools/autodesign/calibrate_f2.py` measures the signed error against the finest
static shell level (2.5 mm) on a fixed-seed Latin hypercube plus the corners of the design box and keeps one-sided split-conformal bands per family and quantity
(`calibration.py`): for n designs the band is the ⌈(n + 1)(1 − α)⌉-th smallest error, α = 0.1, reported with n and the order statistic; with fewer than 9 points there is no finite guarantee and no
band. Half of the designs calibrate and half audit the bands (coverage reported). Buckling is **not** calibrated or used to reject: ten-millimetre-class elements put 3–6 elements across a local plate and the coarse level is a different
mode (Phase 19); its F2 value is a flag (`BUCKLING_NEAR_REQUIREMENT` below 3× the requirement).

| Decision | Condition |
| --- | --- |
| `REJECT_F2` | an F2 value violates a limit even after it is moved by the calibrated *pessimism* (how much F2 can be worse than the reference); the quantity is named. F2 is optimistic by construction, so a violation at F2 is a violation of the refined model. No calibration for a quantity: no rejection on it |
| `PROMOTE_LIKELY` | every screened quantity meets its limit even after the calibrated *optimism* of F2 is applied against it |
| `PROMOTE_UNCERTAIN` | F2 passes but the refined model may not |

Ranking inside the certification budget: class (likely before uncertain), then mass; the documented reference design is always a finalist unless F2 rejects it for a stated reason. F2 never
certifies. Every promoted candidate that is later certified is audited against the band (`audit_pairs`; outside-band count in the campaign summary).


## Load introduction

The tip resultant (1000 N, vertical or lateral) is applied as a uniform traction on the walls that carry the
shear in the load direction — both webs for the vertical case, both flanges for the lateral case, the single
web of an I section or channel for the vertical case (load type 6 with a box selector, see
[Idealization](STRUCTURAL_IDEALIZATION.md)). The boxes follow the design parameters. Beam, shell and solid
receive the *same* resultant, the same support and the same wall distribution. The Phase 18 equal-share nodal
loading is not used: it loaded the thin flanges as out-of-plane point loads, which is what made the maximum
displacement and the raw stress of candidate B depend on the model.

## Responses used

Section displacement (mass-weighted mean over the end-section box, not the local maximum; the requirement bounds
the vertical deflection, the lateral one is reported), the **nominal support stress** (the RAW per-slab envelope of
the axial stress over the reference region x ∈ [D, L − D], D = largest section dimension, fitted by a straight line
and extrapolated to the support; it borrows the reference-region extrapolation of hot-spot-stress practice but, unlike it, removes the
structural concentration instead of keeping it, and never reads the singular value at the clamp), tracked lowest mode, tracked critical buckling mode. The support-band mean and the global raw peak
are reported with their statuses and origin and are flagged `certified: false`. The two Saint-Venant zones
x ∈ [0, D] (support detail) and x ∈ [L − D, L] (load introduction) are declared **not certified**.

## Certification gates

`tools/autodesign/certification.py` certifies a candidate **only if every required gate passes**. The gates (geometry, vertical displacement, nominal support stress in both load cases, tracked modal, tracked
buckling in both load patterns, the T10 comparison where the family policy requires it, and the local support and load-introduction zones), their numbers, the bands that turn a refinement sequence into a conservative bound, the
rule for PASS / FAIL / UNVERIFIED and the states of a design (`INFEASIBLE`, `UNVERIFIED`, `GLOBAL_PASS_LOCAL_UNVERIFIED`, `COMPLETE_PASS`) are defined once, in the
[certification policy](AUTODESIGN_CERTIFICATION_POLICY.md) (Part I). A beam value or a learned beam→shell discrepancy never enters a pass condition. Cheap decisive gates run first and an established physical violation skips the expensive
buckling studies; publication requires the complete gate record, an incomplete record is `UNVERIFIED`. The execution statuses `SOLVER_FAILED`, `TIMEOUT`, `MODEL_INVALID` are never physical infeasibility; modal execution failures keep their own
names (`MODAL_SOLVER_FAILED`, `MODAL_TIMEOUT`, `MODAL_UNVERIFIED`).

Buckling statuses beyond Phase 19 ([cluster tracking](BUCKLING_VERIFICATION.md#clusters-nearly-degenerate-modes-phase-20)): `TRACKED_CLUSTER`, `CLUSTER_SPLIT`, `CLUSTER_MERGED` are verified; `CLUSTER_CORRELATION_UNCERTAIN`,
`CLUSTER_TRUNCATED`, `LOAD_ZONE_MODE` and `MODE_LOST` end as `UNVERIFIED` with reason `BUCKLING_UNVERIFIED`. The certification record carries `explanation`: one plain sentence per non-passing gate
("physical constraint", "unverified metric", "not reliably identified: not a failure of the design", "an execution outcome, never physical infeasibility") and the statement that a Beam advisory
disagreement is not a failure for open sections; `beam_advisory` (campaign, per verified open candidate) lists the explained limitation rows and the unexplained ones.

The tracked mode is, by construction, the lowest mode of the finest level, so a lower mode cannot hide below the gate at that
level; the beam's first frequency is reported next to the tracked shell frequency as an independent plausibility check (reported, not gated:
open sections differ by torsion and warping).

## Timeouts

`structural.solve` and `verification.study.run` take `timeout_s`. The solver polls the deadline between
iterations and returns a clean `CANCELLED`; the host survives, the failure is reported with the time spent
and mapped to `TIMEOUT`. The hard client timeout is only a backstop (`timeout_s` + 15 s). One monotonic
campaign deadline is propagated through every call.

Since Phase 21 the time a study may take is decided **before it starts** (`budget.py`): per family and study class a `(normal, maximum)` tier, a frozen cost model of the tracked buckling ladder
(shell DOFs, PCG iterations, cost per DOF-iteration, the cluster re-solve of the finest level), an extension up to the maximum when the model says the ladder may need it, a refusal
(`UNVERIFIED`, `BUDGET_EXCEEDED_PREDICTED`) when even the optimistic estimate exceeds the maximum, and no extension for a candidate whose earlier ladder ended with an unidentifiable cluster. A study
that exhausts its grant is `TIMEOUT`: censored evidence, stored with its budget and run again only for a larger one, never infeasibility, never learned from. See
[the certification policy](AUTODESIGN_CERTIFICATION_POLICY.md#6-time-budget-budgetpy).

## Surrogates and discrepancy models

Beam→shell and shell→T10 discrepancy may rank candidates. It is guidance with explicit uncertainty and is
disabled outside its calibrated design range; a corrected value is never a certificate. Corrections are not
applied inside `certify`.

## Fidelity ladder

box: analytic section → beam screening → shell working mesh → shell refinement studies (displacement, stress,
modal, buckling) → one selected T10 solve on the same revision (avoided unless every shell gate passed).

I and channel: section analytics and Beam as advisory → **shell F2 screening** (calibrated) → shell refinement studies (displacement, nominal stress, modal, buckling with
cluster tracking) → selective T10 on the final candidate.

## Bounded acceptance

```sh
python3 tools/autodesign/mini_campaign.py --exe build/cuda/labctl --out tmp/phase20/campaign --budget 2700
```

48 designs (box 12 screened by the beam, I and channel 18 each screened by F2 with the calibrated bands) are screened; the box reference C (the 139.104 g regression candidate) and the lightest beam-feasible
box design, and per open family the reference and the lightest promoted designs, are certified through the chain of their policy; the lightest verified open candidate gets the selective T10 check. No full campaign is
started by building or testing Ergaster. See [the Phase 20 report](PHASE20_OPEN_SECTION_CERTIFICATION_REPORT.md) (and [Phase 19](PHASE19_SHELL_BUCKLING_VERIFICATION_REPORT.md)) for measured outcomes. An empty
certified set is an acceptable, explicit scientific result.

## Full campaign driver (`tools/autodesign/campaign.py`)

The multi-hour driver (ladder → calibrate → search → verify → audit → trap → robust → commit) reads the same family policy table. It is **not** started by anything in the repository; it needs an explicit request.
Phase 21 ran every stage in one integrated bounded campaign ([report](PHASE21_AUTODESIGN_CAMPAIGN_HARDENING_REPORT.md)); the policy is in [AUTODESIGN_CERTIFICATION_POLICY.md](AUTODESIGN_CERTIFICATION_POLICY.md),
the screening bands in [AUTODESIGN_CALIBRATION.md](AUTODESIGN_CALIBRATION.md), interruption and resume in [AUTODESIGN_CAMPAIGN_RECOVERY.md](AUTODESIGN_CAMPAIGN_RECOVERY.md).

* **Search.** The NSGA-II objective is the CAD mass (the shell of an I section counts the junction overlap twice) and the vertical deflection of the family's screening model: the beam F1 with the
  calibrated Rayleigh frequency for the box; the shell F2 (adaptive mesh) with its **true lowest mode** for I and channel. The open-section constraint is the one of the certification chain (nominal stress
  combined with the nominal shear), moved by the calibrated pessimism of F2 inside the supported range. Every evaluated design enters the archive with its evidence class.
* **Promotion.** The front is promoted to the refined shell F3 with the true mode and a single-solve buckling screen of both load patterns; the screen only *orders* the verification (candidates with
  a comfortable margin first, then by mass), it never rejects.
* **Verify.** One source of verdicts: `certification.certify` (the policy chain) with the study cache and the time budget. Families verify **concurrently** on a shared pool; a family is skipped only by a
  recorded `COST_SKIP` (a certified candidate dominates its optimistic ideal point in mass and deflection), never because a screening mass of another family is lower. The winner of an open family gets the selective T10.
* **Audit.** The F2 bands against the campaign's own evidence, including a sample of the F2 *rejections* re-evaluated at the reference; a declared rule disables F2 rejections if the bands fail.
* **Robust.** A robustness statement for every family winner (geometry pass fraction with a Clopper–Pearson bound, worst margins, a labelled model estimate; numerical failures counted apart), tightened
  limits, the lightest certified candidate meeting them or a tightened search and verification, confirmation.
* **Commit.** The final candidate carries explicit T10 evidence; the project is published on a copy of the baseline through draft → diff → commit → save, reopened and checked; the baseline digest is
  compared before and after.
