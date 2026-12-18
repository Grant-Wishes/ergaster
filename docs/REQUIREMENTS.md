# Requirements, verdicts, margin, confidence and scope (Phase 24B)

A **requirement** is what the user wants of a design, as data: *"buckling factor at least 3 in this load case"*, *"nominal stress at the support at most yield / 1.5"*, *"mass at most 150 g"*.
The core answers four questions about it, and the answers are separate on purpose:

| question | answer | where it comes from |
|---|---|---|
| does it hold? | **verdict** `MEETS` / `FAILS` / `UNDETERMINED` / `NOT_EVALUATED` | the conservative end of the evidence band against the limit |
| by how much? | **margin** with the band that bounds it | limit / value (or value / limit) at the value and at the conservative end |
| how far can I trust it? | **confidence** `NOT_ASSESSED` < `INDICATIVE` < `CONVERGED` < `VERIFIED` | the convergence evidence and what was measured |
| what does the verdict cover? | **scope**: what was verified, what was not | the quantity, the model and the case, written by the core, never by the caller |

Nothing here solves. A requirement is judged from the results the caller already holds (in the Engineering API: the session's results) against the definition the caller sees.
The record is part of the project (LAB 17) and is edited through the Command Core like any other: undo, redo, persistence, validation.

## The record

`LabRequirement` (`include/lab/requirement_types.h`):

* **quantity**: `stress` (qualifier `nominal` | `linearized` | `von_mises_peak`), `displacement` (qualifier `magnitude` | `x` | `y` | `z`), `buckling_factor`, `frequency`, `temperature_max`, `mass`, `collapse_factor` (Phase 25A: the load factor at which an elastoplastic shell path ends, [COLLAPSE_REQUIREMENT.md](COLLAPSE_REQUIREMENT.md)).
* **sense**: `at_most` or `at_least`.
* **limit**: a stated number with its unit (`"150 g"`, `"3"`, `"400 Hz"`: the unit must belong to the family of the quantity, otherwise the record is refused), or a property of a
  material divided by a safety factor (`limit_source = material`, `limit_property = yield`, `safety_factor >= 1`): the allowable is **computed** from the structural material and
  the verdict states its basis (`yield / 1.5`). A missing yield is `NOT_EVALUATED` (`SOURCE_MISSING`); the core never invents a default.
* **cases** (`count` <= 8): parallel `study[i]` and `evidence[i]`: the study that produces the quantity and the verification study that holds the convergence evidence of *that* quantity.
  A requirement with several cases is judged on all of them and the worst one decides. Mass needs no study (`count = 0`).
* **region** (only without evidence), **axis** (nominal stress), **target** (the Part the requirement is about), **name**.

Units are accepted per family and displayed in the unit of the record: stress `Pa kPa MPa GPa psi ksi`, length `m mm cm um in ft`, factor (none), frequency `Hz kHz MHz rpm`,
temperature `K C`, mass `kg g mg t lb`. The limit is stored in SI.

The record does **not** enter the model hash (`lab_definition_hash`), and neither do variants, verification studies and the `LAB`/`NEXT` lines. Editing a limit never makes a result stale;
adding a convergence study never stales the solve it studies. What makes evidence stale is its own verification record and the study it measures at each level of the ladder: both are part of the dependency of the evidence, compared with the current ones when the evidence is read. Since Phase 24D the staleness of **every** result is decided by its dependency and not by `lab_definition_hash` (which still answers "has anything changed" for the whole model).

## The verdict

The rules are a port of `tools/autodesign/certification.py` (`usable`, `conservative`, `verdict_for`, `stress_gate`, `mode_gate`) to C, with the same edge cases, and they are tested against it:
`tests/fixtures/requirements/golden.json` holds 41 vectors produced by the Python implementation (`tests/test_requirement_golden.py` regenerates and checks them) and `tests/test_requirement.c`
reads them. The one deliberate difference is stated below.

For one case, from the levels of the convergence study:

1. **No result** for the study: `NOT_EVALUATED` (`NO_RESULT`). A result computed on other **inputs** than the ones being judged: `NOT_EVALUATED` (`STALE`), not merely a lower confidence. "Other inputs" is decided by the *dependency* of the study (Phase 24D, [RESULT_STORE.md](RESULT_STORE.md), [include/lab/dependency.h](../include/lab/dependency.h)): the geometry, material, supports, loads, idealization and settings that *that* study reads, not the whole project. Adding a question, editing a limit, defining a variant or renaming something does not make a result stale; the wall thickness does.
2. **One solve, no study**: `UNDETERMINED` (`NO_EVIDENCE`). The value is reported together with `value_vs_limit.within`, labelled *not a verdict*: a single solve can say where the number is, not that it is converged.
3. **A study**: the levels are usable if there are at least three converged levels, not diverging, with a bounded band (<= 25 %) and the geometric tail rule holds; the band is the Richardson /
   grid-convergence band, the **conservative end** is the end of the band that is worse for the limit. `MEETS` only if the conservative end satisfies the limit, `FAILS` only if even the
   optimistic end violates it, `UNDETERMINED` if the band straddles it (`BAND_STRADDLES`). Unusable evidence is `UNDETERMINED` (`EVIDENCE_UNUSABLE`), a study not accepted by the numerical-confidence status
   `UNDETERMINED` (`STATUS_NOT_ACCEPTED`), a sign change across levels `UNDETERMINED` (`SIGN_CHANGE`), a solve that did not converge (`SOLVE_NOT_CONVERGED`).
4. **Mass** is exact: volume of the definition times density, with the kernel tolerance as the band; it needs no solve and is `VERIFIED`.

Across cases: `FAILS` if any case fails; `MEETS` only if every case meets; `NOT_EVALUATED` only if all are; otherwise `UNDETERMINED`. The governing case (the worst margin) is named.

*Reason codes* (`why`): `NONE`, `NO_RESULT`, `STALE`, `SOURCE_MISSING`, `SOURCE_UNAVAILABLE` (linearized stress without a stress-classification source: never replaced by the raw von Mises),
`EVIDENCE_INCOMPATIBLE` (the verification does not study this quantity of this study), `NO_EVIDENCE`, `EVIDENCE_UNUSABLE`, `STATUS_NOT_ACCEPTED`, `BAND_STRADDLES`, `SOLVE_NOT_CONVERGED`, `SIGN_CHANGE`.
Every code has a sentence (`why_text`) written by the core.

## Margin

`margin = limit / value` for `at_most`, `value / limit` for `at_least`: 1 is the edge, above 1 is room. The response carries the margin at the value, the margin at the conservative end
(`low`, the one the verdict uses) and the band (the same relative width as the evidence). Temperature has no natural zero in kelvin: its margin is the difference `limit - value` in K.

## Confidence

`NOT_ASSESSED` (no result) < `INDICATIVE` (a value without usable evidence) < `CONVERGED` (the evidence is good enough for a verdict) < `VERIFIED` (converged, **and** the evidence says the
quantity was verified: a measured balance and no model warning). The confidence of an aggregate is the lowest of its cases. The response carries a sentence generated from the
data that says what the level rests on, for example (the lateral buckling case of the demo Box): *"CONVERGED, not VERIFIED: 4 refinement levels bound the discretization error to 1.5 % of the value,
but the balance was not measured"*.

`CONVERGED` is deliberately *not* the `GOOD` of `LabNumericalConfidence`: it is the definition of "evidence good enough for a verdict", which is what AutoDesign certifies on.

## Scope

Every evaluation carries a structured scope: `verified[]` and `not_verified[]`, each entry a stable `code` and a `text`. It is generated from the quantity and the model, never supplied by
the caller, and the **title of a verdict never claims more than the scope**: *"Linear critical load factor ≥ 3: not met (linear (eigenvalue) instability, perfect geometry, elastic material)"*.

Codes: verified `linear_stability perfect_geometry elastic_material linear_static nominal_normal_stress raw_von_mises mean_displacement_in_region free_vibration thermal_field
mass_of_definition discretization_bounded listed_load_cases`; not verified `not_yield not_imperfections not_collapse not_fatigue not_local_concentrations not_load_introduction
not_other_load_cases not_shear_combination not_code_compliance not_preload not_model_form not_dynamic_loads not_material_variation not_discretization_error`
(`discretization_bounded` replaces `not_discretization_error` when a refinement study bounds the error; a single solve says the opposite).

What the scope says in this phase, so that no verdict is read as more than it is: a buckling factor is the **linear** eigenvalue of the perfect structure (not the collapse load, not with
imperfections; a structure that yields first or buckles in the plastic range collapses below it: that is the question of the `collapse_factor` requirement, [COLLAPSE_REQUIREMENT.md](COLLAPSE_REQUIREMENT.md)); the nominal stress is the **normal** stress extrapolated to the support (the shear is not combined: AutoDesign adds it as `sqrt(s^2 + 3 t^2)`, see below); yield and safety factor
are declared by the user and are not a code-compliance statement; a modal frequency is without preload; a mean displacement is the mean over the region.

## Against AutoDesign (B5)

`tests/test_requirement_autodesign.py` runs each global gate of the Box `box-85b1431c` (W 25, H 51.4, tw = tf = 1.4 mm, 139.104 g) exactly as AutoDesign runs it (`evidence.run_study`,
unchanged) and asks the same session, through the API, for the verdict of a requirement with the same limit. The two implementations read the same levels and agree number for number:

| gate | limit | value | band | conservative end | core verdict | confidence | AutoDesign |
|---|---|---|---|---|---|---|---|
| vertical displacement | <= 2 mm | 1.1395 mm | 5.0 um | 1.1445 mm | MEETS | VERIFIED | PASS |
| nominal stress, support, vertical | <= 184 MPa | 91.12 MPa | 0.28 MPa | 91.40 MPa | MEETS | VERIFIED | PASS |
| nominal stress, support, lateral | <= 184 MPa | 138.31 MPa | 0.59 MPa | 138.90 MPa | MEETS | VERIFIED | PASS |
| first natural frequency | >= 400 Hz | 448.92 Hz | 1.67 Hz | 447.25 Hz | MEETS | CONVERGED | PASS |
| buckling factor, vertical | >= 1.5 | 13.998 | 0.551 | 13.447 | MEETS | CONVERGED | PASS |
| buckling factor, lateral | >= 1.5 | 2.835 | 0.043 | 2.792 | MEETS | CONVERGED | PASS |

The difference that is stated, not hidden: AutoDesign combines the nominal shear into the stress; the core limits the nominal **normal** stress and its scope says so. The test compares against
`stress_gate(tau = 0)` and reports what the shear costs (6.9 and 14.3 MPa of nominal shear, PASS with it too). The report is written to `build/requirement-autodesign.json`.

## One source of truth: the plan

The rules now exist twice, in C and in Python. The golden vectors are the guard that keeps them equal. The next step, not done here because AutoDesign is out of the scope of this phase, is to
let `certification.py` ask the core (`requirement.evaluate`) for the bands and verdicts and keep in Python only the campaign policy (which gates, which limits, the decision to continue);
the golden vectors then become a regression test of the delegation.

## API

Records (`*.set`, `*.list`, `*.inspect` as for every record): `requirement.set`, `requirement.list`, `requirement.inspect`; tools: `requirement.delete`, `requirement.parse_limit` (a limit text
with its unit to the SI value, or the refusal), `requirement.evaluate` (`id`, `variant`, paging), `requirement.attention`. See [AGENT_API.md](AGENT_API.md) and the real responses in
[PHASE24B_HANDOFF.md](PHASE24B_HANDOFF.md).

`requirement.attention` lists first the requirements that fail, then the undetermined ones, worst margin first; the ones that are not evaluated are listed apart, with the reason, and the
statement that neither a pass nor a missing evaluation is a safety statement beyond its scope.

## Limits of this phase

* A session admits eight experiments (Phase 24A) and the evidence belongs to the session that computed it, so a requirement whose cases are backed by several four-level ladders is judged in
  the session that holds all of them. The demo project therefore has one buckling requirement per load case.
* Thermal FEM temperature requirements are judged from the result and the verification of the thermal FEM study; no other thermal result kind is read.
* The linearized stress is accepted by the record and reported as `SOURCE_UNAVAILABLE` until a stress-classification source is attached to the study.

## Tasks judge by requirements (Phase 24C)

A task ([TASKS.md](TASKS.md)) names the requirements an attempt must satisfy; an attempt is admissible only if **every** one of them is `MEETS` in its governing case. `UNDETERMINED` is never admissible. A requirement
that is not a mass must link the verification study that carries its evidence for a task to accept it, because one solve is always `UNDETERMINED`. The engine judges with `lab_requirement_evaluate` on results whose
definition hash is exactly the hash of the point; the requirements are frozen at the start of the run, and a run whose requirements were edited afterwards is stale.
