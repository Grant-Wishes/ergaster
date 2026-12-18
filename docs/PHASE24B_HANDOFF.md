# Phase 24B handoff: what the UI-2 builder can rely on

Written for whoever builds the Result screens of UI-2. Phase 24B built **the model and the API only**; no UI source was touched. Everything below is in the core library (C17, `include/lab/`) and in
the Engineering API v2 (JSON over the host socket); the two give the same answers because the API is a thin layer over the C functions. The responses quoted here are **real**: they were recorded from
the demo project `examples/nonlinear-arc-length-demo.lab` by `tools/requirement_examples.py` (the full files are produced under the directory you pass with `--out`; regenerate them after any change
of the model; the lateral buckling ladder takes about 8 minutes on the DGX).

The three questions of the Result screen map to three calls:

| the person asks | the call | C function |
|---|---|---|
| "Does it hold? With what margin? How far can I trust that?" | `requirement.evaluate` | `lab_requirement_evaluate` |
| "What needs my attention?" | `requirement.attention` | `lab_requirements_evaluate_all` + `LabAttention` |
| "Which variant is better?" | `variant.compare` | `lab_variant_materialize` + `lab_requirement_evaluate` per variant |
| "Where is the solve? Can I stop it?" | `solve.start` `solve.status` `solve.cancel` | `lab_job_start` `lab_job_status` `lab_job_cancel` |

Specifications: [REQUIREMENTS.md](REQUIREMENTS.md), [VARIANTS.md](VARIANTS.md), [ASYNC_SOLVES.md](ASYNC_SOLVES.md), [DISPLAY_FORMATTING.md](DISPLAY_FORMATTING.md), [AGENT_API.md](AGENT_API.md).

## The rules the Result screen must keep

These are the reasons the model is the way it is. A screen that breaks one of them can say something the numbers do not support.

1. **Show the `title` as it comes.** It names the quantity actually computed and the scope in brackets ("Linear critical load factor ≥ 3: not met (linear (eigenvalue) instability, perfect geometry, elastic material)"). The
   words *holds*, *safe*, *OK* and *passes* are never in it, and the UI must not add them: a linear buckling study does not say that a structure "holds".
2. **Scope is one tap away from every verdict**: `scope.verified[]` and `scope.not_verified[]` (stable `code` + `text`). What is *not* verified (yield, imperfections, collapse, fatigue, the load-introduction zone, ...) is
   the part a person most needs to see; do not hide it behind a "more" that is collapsed by default on a FAILS or an UNDETERMINED.
3. **`UNDETERMINED` is not a weak `MEETS`.** It means the evidence cannot say. Show `why_text` ("the band straddles the limit", "one solve: the numerical error is unknown", ...). Give it its own look, not a pale green.
4. **`NOT_EVALUATED` has no number to show.** Show what is missing (`why`: `NO_RESULT`, `STALE`, `SOURCE_MISSING`, ...) and offer the action: solve it (the job calls below).
5. **Margin is a ratio**: above 1 there is reserve, below 1 there is a shortfall. Show `value` with its `low`..`high` band; `holds_with_reserve` is true only when even the `low` end is above 1. For a temperature the margin
   is a difference in kelvin (`kind: "difference"`).
6. **Confidence is a separate axis from the verdict**: `NOT_ASSESSED < INDICATIVE < CONVERGED < VERIFIED`, with a sentence generated from the data. Show the sentence, not a bare badge. A MEETS at `INDICATIVE` cannot occur (one solve is
   `UNDETERMINED`), but a MEETS at `CONVERGED` is not a MEETS at `VERIFIED`, and the sentence says why ("... but the balance was not measured").
7. **Never reformat a number.** Every quantity comes as `{value, display, number, unit, significant}`: `value` is the full-precision SI value (for calculation and storage), `display` the string to show. The digits of
   `display` are chosen from the band of evidence when there is one (a ±1.5 % band on a buckling factor prints 2.8, not 2.834993). Measures of geometry are rounded to the kernel tolerance or taken from the
   definition (below).
8. **A result belongs to a definition.** `stale: true` (or `why: STALE`) means it was computed on another definition than the one on screen; it is `NOT_EVALUATED`, never shown as a verdict. Editing a limit or adding a variant never stales a
   result; editing a parameter does. Edit it back and the same result is valid again.
9. **A variant shares loads, supports, mesh and study settings with the baseline**; only CAD parameters differ. Say so where variants are compared (the response carries the sentence in `statement`).
10. **Mass is exact** (`VERIFIED`, from the evaluated solids and the declared density, the band is the kernel tolerance) and needs no solve: it is always available, also for a variant, also on a project that has never been solved.

## "Does it hold? With what margin? How far can I trust that?"

`requirement.evaluate {id?, variant?}` returns one item per requirement. The record of the demo (`requirement.list`; the eight-entry arrays are the study / evidence pairs, zero filled):

```json
{
  "id": "91",
  "version": 1,
  "quantity": 2,
  "qualifier": 0,
  "sense": 1,
  "limit_source": 0,
  "limit": 3,
  "limit_material": "0",
  "limit_property": 0,
  "safety_factor": 0,
  "target": "8",
  "axis": 0,
  "region": 0,
  "x0": 0,
  "y0": 0,
  "z0": 0,
  "x1": 0,
  "y1": 0,
  "z1": 0,
  "count": 1,
  "study": ["62", "0", "0", "0", "0", "0", "0", "0"],
  "evidence": ["85", "0", "0", "0", "0", "0", "0", "0"],
  "unit": "",
  "name": "Buckling factor at least 3, lateral tip load"
}
```

Before anything is solved (`before.requirement.evaluate`): the requirement is `NOT_EVALUATED` with the reason, a title that already says what will be judged, and the scope of what *would* be verified:

```json
{
  "id": "91",
  "name": "Buckling factor at least 3, lateral tip load",
  "quantity": "buckling_factor",
  "sense": "at_least",
  "limit": {
    "available": true,
    "basis": "stated",
    "unit": "",
    "limit": {"value": 3, "display": "3", "number": "3", "unit": "", "significant": 4}
  },
  "verdict": "NOT_EVALUATED",
  "title": "Linear critical load factor ≥ 3: not evaluated (linear (eigenvalue) instability, perfect geometry, elastic material)",
  "confidence": {"level": "NOT_ASSESSED", "text": "NOT_ASSESSED: no result", "case": 0},
  "governing_case": 0,
  "margin": null,
  "cases": [
    {
      "study": "62",
      "evidence": "85",
      "verdict": "NOT_EVALUATED",
      "why": "NO_RESULT",
      "why_text": "nothing has been solved for this case yet",
      "title": "Linear critical load factor ≥ 3: not evaluated (linear (eigenvalue) instability, perfect geometry, elastic material)",
      "value": null,
      "band": null,
      "conservative": null,
      "optimistic": null,
      "value_vs_limit": null,
      "margin": null,
      "confidence": {"level": "NOT_ASSESSED", "text": "NOT_ASSESSED: no result"},
      "levels": 0,
      "stale": false,
      "scope": {
        "verified": [
          {"code": "linear_stability", "text": "linear (eigenvalue) instability"},
          {"code": "perfect_geometry", "text": "perfect geometry"},
          {"code": "elastic_material", "text": "elastic material"},
          {"code": "listed_load_cases", "text": "only the load cases listed in the requirement"}
        ],
        "not_verified": [
          {"code": "not_yield", "text": "yielding and plasticity"},
          {"code": "not_imperfections", "text": "geometric and load imperfections"},
          {"code": "not_collapse", "text": "post-buckling behaviour and collapse load"},
          {"code": "not_fatigue", "text": "fatigue"},
          {"code": "not_load_introduction", "text": "the zone where the load is introduced and the supports"},
          {
            "code": "not_model_form",
            "text": "model-form difference of the beam or shell idealization against the solid"
          },
          {
            "code": "not_discretization_error",
            "text": "the numerical (discretization) error: no refinement study bounds it"
          },
          {"code": "not_other_load_cases", "text": "load cases that are not listed"}
        ]
      }
    }
  ]
}
```

After the convergence study of the lateral buckling case has run (the 4-level ladder, 1.25 mm shells at the finest level): **the baseline does not meet the requirement**. The factor is 2.83 ± 1.5 %, even the optimistic end 2.88 is below 3.
This is the complete item, with the scope in full:

```json
{
  "id": "91",
  "name": "Buckling factor at least 3, lateral tip load",
  "quantity": "buckling_factor",
  "sense": "at_least",
  "limit": {
    "available": true,
    "basis": "stated",
    "unit": "",
    "limit": {"value": 3, "display": "3", "number": "3", "unit": "", "significant": 4}
  },
  "verdict": "FAILS",
  "title": "Linear critical load factor ≥ 3: not met (linear (eigenvalue) instability, perfect geometry, elastic material)",
  "confidence": {
    "level": "CONVERGED",
    "text": "CONVERGED, not VERIFIED: 4 refinement levels bound the discretization error to 1.5 % of the value, but the balance was not measured",
    "case": 0
  },
  "governing_case": 0,
  "margin": {
    "kind": "ratio",
    "value": {"value": 0.9449975879413572, "display": "0.94", "number": "0.94", "unit": "", "significant": 2},
    "low": {"value": 0.9305316586539433, "display": "0.93", "number": "0.93", "unit": "", "significant": 2},
    "high": {"value": 0.9594635172287712, "display": "0.96", "number": "0.96", "unit": "", "significant": 2},
    "holds_with_reserve": false
  },
  "cases": [
    {
      "study": "62",
      "evidence": "85",
      "verdict": "FAILS",
      "why": "NONE",
      "why_text": "even the optimistic end 2.878 violates the limit 3",
      "title": "Linear critical load factor ≥ 3: not met (linear (eigenvalue) instability, perfect geometry, elastic material)",
      "value": {"value": 2.8349927638240717, "display": "2.8", "number": "2.8", "unit": "", "significant": 2},
      "band": {"value": 0.0433977878622418, "display": "±0.0434", "relative": 0.015307900752347349},
      "conservative": {"value": 2.79159497596183, "display": "2.8", "number": "2.8", "unit": "", "significant": 2},
      "optimistic": {"value": 2.8783905516863135, "display": "2.9", "number": "2.9", "unit": "", "significant": 2},
      "value_vs_limit": {"within": false, "is_a_verdict": false},
      "margin": {
        "kind": "ratio",
        "value": {"value": 0.9449975879413572, "display": "0.94", "number": "0.94", "unit": "", "significant": 2},
        "low": {"value": 0.9305316586539433, "display": "0.93", "number": "0.93", "unit": "", "significant": 2},
        "high": {"value": 0.9594635172287712, "display": "0.96", "number": "0.96", "unit": "", "significant": 2},
        "holds_with_reserve": false
      },
      "confidence": {
        "level": "CONVERGED",
        "text": "CONVERGED, not VERIFIED: 4 refinement levels bound the discretization error to 1.5 % of the value, but the balance was not measured"
      },
      "levels": 4,
      "stale": false,
      "scope": {
        "verified": [
          {"code": "linear_stability", "text": "linear (eigenvalue) instability"},
          {"code": "perfect_geometry", "text": "perfect geometry"},
          {"code": "elastic_material", "text": "elastic material"},
          {
            "code": "discretization_bounded",
            "text": "discretization error bounded by a mesh refinement study"
          },
          {"code": "listed_load_cases", "text": "only the load cases listed in the requirement"}
        ],
        "not_verified": [
          {"code": "not_yield", "text": "yielding and plasticity"},
          {"code": "not_imperfections", "text": "geometric and load imperfections"},
          {"code": "not_collapse", "text": "post-buckling behaviour and collapse load"},
          {"code": "not_fatigue", "text": "fatigue"},
          {"code": "not_load_introduction", "text": "the zone where the load is introduced and the supports"},
          {
            "code": "not_model_form",
            "text": "model-form difference of the beam or shell idealization against the solid"
          },
          {"code": "not_other_load_cases", "text": "load cases that are not listed"}
        ]
      }
    }
  ]
}
```

How to read it:

| field | meaning |
|---|---|
| `verdict` | `MEETS`, `FAILS`, `UNDETERMINED`, `NOT_EVALUATED`; of several cases the worst one (`governing_case` indexes `cases`) |
| `title` | what to print as the headline; carries the scope |
| `margin` | `value`: the margin at the computed value; `low`, `high`: at the two ends of the band; `holds_with_reserve` |
| `confidence` | `level` and `text` (the sentence), `case` (the case that sets the level) |
| `cases[]` | per study: `value`, `band {value, display, relative}`, `conservative`, `optimistic` (the ends, in the direction that is worse / better for the limit), `why` and `why_text`, `levels` (refinement levels behind the band), `stale`, `scope` |
| `cases[].value_vs_limit` | the value alone against the limit, `is_a_verdict: false` always: it is what a single solve can say |

The same requirement on the variant "Box 1.6 mm walls" (`requirement.evaluate {id, variant}`), judged on the variant's own results:

```json
{
  "id": "91",
  "name": "Buckling factor at least 3, lateral tip load",
  "quantity": "buckling_factor",
  "sense": "at_least",
  "limit": {
    "available": true,
    "basis": "stated",
    "unit": "",
    "limit": {"value": 3, "display": "3", "number": "3", "unit": "", "significant": 4}
  },
  "verdict": "MEETS",
  "title": "Linear critical load factor ≥ 3: met (linear (eigenvalue) instability, perfect geometry, elastic material)",
  "confidence": {
    "level": "CONVERGED",
    "text": "CONVERGED, not VERIFIED: 4 refinement levels bound the discretization error to 1.5 % of the value, but the balance was not measured",
    "case": 0
  },
  "governing_case": 0,
  "margin": {
    "kind": "ratio",
    "value": {"value": 1.3923316471905631, "display": "1.4", "number": "1.4", "unit": "", "significant": 2},
    "low": {"value": 1.3707570456706817, "display": "1.4", "number": "1.4", "unit": "", "significant": 2},
    "high": {"value": 1.4139062487104448, "display": "1.4", "number": "1.4", "unit": "", "significant": 2},
    "holds_with_reserve": true
  },
  "cases": [
    {
      "study": "62",
      "evidence": "85",
      "verdict": "MEETS",
      "why": "NONE",
      "why_text": "the conservative end 4.112 meets the limit 3",
      "title": "Linear critical load factor ≥ 3: met (linear (eigenvalue) instability, perfect geometry, elastic material)",
      "value": {"value": 4.17699494157169, "display": "4.2", "number": "4.2", "unit": "", "significant": 2},
      "band": {"value": 0.06472380455964455, "display": "±0.06472", "relative": 0.01549530355315459},
      "conservative": {"value": 4.112271137012045, "display": "4.1", "number": "4.1", "unit": "", "significant": 2},
      "optimistic": {"value": 4.241718746131334, "display": "4.2", "number": "4.2", "unit": "", "significant": 2},
      "value_vs_limit": {"within": true, "is_a_verdict": false},
      "margin": {
        "kind": "ratio",
        "value": {"value": 1.3923316471905631, "display": "1.4", "number": "1.4", "unit": "", "significant": 2},
        "low": {"value": 1.3707570456706817, "display": "1.4", "number": "1.4", "unit": "", "significant": 2},
        "high": {"value": 1.4139062487104448, "display": "1.4", "number": "1.4", "unit": "", "significant": 2},
        "holds_with_reserve": true
      },
      "confidence": {
        "level": "CONVERGED",
        "text": "CONVERGED, not VERIFIED: 4 refinement levels bound the discretization error to 1.5 % of the value, but the balance was not measured"
      },
      "levels": 4,
      "stale": false
    }
  ]
}
```

A stress requirement whose limit is computed (yield 276 MPa divided by the safety factor 1.5 = 184 MPa; `limit.basis` says so), met with `VERIFIED` confidence (the case without the scope lists, which are the
same codes as above plus `not_shear_combination`, `not_local_concentrations`, `not_code_compliance`):

```json
{
  "id": "94",
  "name": "Nominal stress at the support at most the allowable (yield / 1.5)",
  "quantity": "stress",
  "sense": "at_most",
  "limit": {
    "available": true,
    "basis": "yield stress / 1.5",
    "unit": "MPa",
    "limit": {"value": 184000000, "display": "184 MPa", "number": "184", "unit": "MPa", "significant": 4}
  },
  "verdict": "MEETS",
  "title": "Nominal normal stress at the support ≤ 184 MPa: met (linear static response, small displacements, elastic material, nominal normal stress extrapolated to the support, shear excluded)",
  "confidence": {
    "level": "VERIFIED",
    "text": "VERIFIED: 3 refinement levels, all solves converged, MONOTONIC trend, error band 0.31 % of the value; the validity checks that apply passed (stress status CONVERGED)",
    "case": 0
  },
  "governing_case": 0,
  "margin": {
    "kind": "ratio",
    "value": {"value": 2.0193765569145197, "display": "2.02", "number": "2.02", "unit": "", "significant": 3},
    "low": {"value": 2.013162225146237, "display": "2.01", "number": "2.01", "unit": "", "significant": 3},
    "high": {"value": 2.0256293729099744, "display": "2.03", "number": "2.03", "unit": "", "significant": 3},
    "holds_with_reserve": true
  },
  "cases": [
    {
      "study": "79",
      "evidence": "88",
      "verdict": "MEETS",
      "why": "NONE",
      "why_text": "the conservative end 9.14e+07 meets the limit 1.84e+08",
      "title": "Nominal normal stress at the support ≤ 184 MPa: met (linear static response, small displacements, elastic material, nominal normal stress extrapolated to the support, shear excluded)",
      "value": {"value": 91117230.8948364, "display": "91.1 MPa", "number": "91.1", "unit": "MPa", "significant": 3},
      "band": {"value": 281265.31260865927, "display": "±281.3 kPa", "relative": 0.00308685097040848},
      "conservative": {"value": 91398496.20744506, "display": "91.4 MPa", "number": "91.4", "unit": "MPa", "significant": 3},
      "optimistic": {"value": 90835965.58222774, "display": "90.8 MPa", "number": "90.8", "unit": "MPa", "significant": 3},
      "value_vs_limit": {"within": true, "is_a_verdict": false},
      "margin": {
        "kind": "ratio",
        "value": {"value": 2.0193765569145197, "display": "2.02", "number": "2.02", "unit": "", "significant": 3},
        "low": {"value": 2.013162225146237, "display": "2.01", "number": "2.01", "unit": "", "significant": 3},
        "high": {"value": 2.0256293729099744, "display": "2.03", "number": "2.03", "unit": "", "significant": 3},
        "holds_with_reserve": true
      },
      "confidence": {
        "level": "VERIFIED",
        "text": "VERIFIED: 3 refinement levels, all solves converged, MONOTONIC trend, error band 0.31 % of the value; the validity checks that apply passed (stress status CONVERGED)"
      },
      "levels": 3,
      "stale": false
    }
  ]
}
```

The mass requirement, which needs no solve (exact, `VERIFIED`):

```json
{
  "id": "95",
  "name": "Mass at most 150 g",
  "quantity": "mass",
  "sense": "at_most",
  "limit": {
    "available": true,
    "basis": "stated",
    "unit": "g",
    "limit": {"value": 0.15, "display": "150 g", "number": "150", "unit": "g", "significant": 6}
  },
  "verdict": "MEETS",
  "title": "Mass ≤ 150 g: met (mass from the evaluated solids and the declared density)",
  "confidence": {
    "level": "VERIFIED",
    "text": "VERIFIED: the mass is computed from the definition (analytic volume of the evaluated solids times the declared density), exact to the kernel tolerance; no solve is involved",
    "case": 0
  },
  "governing_case": 0,
  "margin": {
    "kind": "ratio",
    "value": {"value": 1.0783298826777088, "display": "1.078", "number": "1.078", "unit": "", "significant": 4},
    "low": {"value": 1.078329882569876, "display": "1.078", "number": "1.078", "unit": "", "significant": 4},
    "high": {"value": 1.0783298827855419, "display": "1.078", "number": "1.078", "unit": "", "significant": 4},
    "holds_with_reserve": true
  },
  "cases": [
    {
      "study": "0",
      "evidence": "0",
      "verdict": "MEETS",
      "why": "NONE",
      "why_text": "the conservative end meets the limit",
      "title": "Mass ≤ 150 g: met (mass from the evaluated solids and the declared density)",
      "value": {
        "value": 0.13910399999999998,
        "display": "139.104 g",
        "number": "139.104",
        "unit": "g",
        "significant": 6
      },
      "band": {"value": 1.3910399999999999e-11, "display": "±0.0000139104 mg", "relative": 1e-10},
      "conservative": {
        "value": 0.13910400001391038,
        "display": "139.104 g",
        "number": "139.104",
        "unit": "g",
        "significant": 6
      },
      "optimistic": {
        "value": 0.13910399998608958,
        "display": "139.104 g",
        "number": "139.104",
        "unit": "g",
        "significant": 6
      },
      "value_vs_limit": {"within": true, "is_a_verdict": false},
      "margin": {
        "kind": "ratio",
        "value": {"value": 1.0783298826777088, "display": "1.078", "number": "1.078", "unit": "", "significant": 4},
        "low": {"value": 1.078329882569876, "display": "1.078", "number": "1.078", "unit": "", "significant": 4},
        "high": {"value": 1.0783298827855419, "display": "1.078", "number": "1.078", "unit": "", "significant": 4},
        "holds_with_reserve": true
      },
      "confidence": {
        "level": "VERIFIED",
        "text": "VERIFIED: the mass is computed from the definition (analytic volume of the evaluated solids times the declared density), exact to the kernel tolerance; no solve is involved"
      },
      "levels": 0,
      "stale": false
    }
  ]
}
```

**UNDETERMINED**, real: a single solve of the bracket (no convergence study) against a displacement limit. The value is known, the numerical error is not, so there is no verdict, and `value_vs_limit` is the
only thing that may be said about the number:

```json
{
  "id": "12",
  "name": "Tip deflection at most 2 mm",
  "quantity": "displacement",
  "sense": "at_most",
  "limit": {
    "available": true,
    "basis": "stated",
    "unit": "mm",
    "limit": {"value": 0.002, "display": "2 mm", "number": "2", "unit": "mm", "significant": 4}
  },
  "verdict": "UNDETERMINED",
  "title": "Maximum displacement ≤ 2 mm: undetermined (linear static response, small displacements, elastic material)",
  "confidence": {
    "level": "INDICATIVE",
    "text": "INDICATIVE: one solve; the numerical error is unknown until a refinement study is linked and run",
    "case": 0
  },
  "governing_case": 0,
  "margin": {
    "kind": "ratio",
    "value": {"value": 1156.759050205317, "display": "1157", "number": "1157", "unit": "", "significant": 4},
    "low": {"value": 1156.759050205317, "display": "1157", "number": "1157", "unit": "", "significant": 4},
    "high": {"value": 1156.759050205317, "display": "1157", "number": "1157", "unit": "", "significant": 4},
    "holds_with_reserve": true
  },
  "cases": [
    {
      "study": "8",
      "evidence": "0",
      "verdict": "UNDETERMINED",
      "why": "NO_EVIDENCE",
      "why_text": "one solve: the numerical (discretization) error is unknown, so the value is neither a pass nor a failure; link and run a refinement study",
      "title": "Maximum displacement ≤ 2 mm: undetermined (linear static response, small displacements, elastic material)",
      "value": {
        "value": 1.728968534670218e-06,
        "display": "1.729 µm",
        "number": "1.729",
        "unit": "µm",
        "significant": 4
      },
      "band": null,
      "conservative": null,
      "optimistic": null,
      "value_vs_limit": {"within": true, "is_a_verdict": false},
      "margin": {
        "kind": "ratio",
        "value": {"value": 1156.759050205317, "display": "1157", "number": "1157", "unit": "", "significant": 4},
        "low": {"value": 1156.759050205317, "display": "1157", "number": "1157", "unit": "", "significant": 4},
        "high": {"value": 1156.759050205317, "display": "1157", "number": "1157", "unit": "", "significant": 4},
        "holds_with_reserve": true
      },
      "confidence": {
        "level": "INDICATIVE",
        "text": "INDICATIVE: one solve; the numerical error is unknown until a refinement study is linked and run"
      },
      "levels": 1,
      "stale": false,
      "scope": {
        "verified": [
          {"code": "linear_static", "text": "linear static response, small displacements"},
          {"code": "elastic_material", "text": "elastic material"},
          {"code": "listed_load_cases", "text": "only the load cases listed in the requirement"}
        ],
        "not_verified": [
          {"code": "not_yield", "text": "yielding and plasticity"},
          {"code": "not_dynamic_loads", "text": "dynamic and impact loads"},
          {
            "code": "not_discretization_error",
            "text": "the numerical (discretization) error: no refinement study bounds it"
          },
          {"code": "not_other_load_cases", "text": "load cases that are not listed"}
        ]
      }
    }
  ]
}
```

## "What needs my attention?"

`requirement.attention {variant?}`: the requirements that fail, then the ones that are undetermined, worst margin first, with the counts; those with nothing to judge are listed apart (they are not failures).
This is the answer of the session that has run the lateral buckling ladder (`requirement.attention` right after `lateral.solve.status.finished`):

```json
{
  "variant": "0",
  "definition_hash": "13966051834435425778",
  "counts": {"requirements": 5, "meets": 1, "fails": 1, "undetermined": 0, "not_evaluated": 3},
  "attention": [
    {
      "rank": 1,
      "id": "91",
      "name": "Buckling factor at least 3, lateral tip load",
      "verdict": "FAILS",
      "title": "Linear critical load factor ≥ 3: not met (linear (eigenvalue) instability, perfect geometry, elastic material)",
      "why": "NONE",
      "why_text": "even the optimistic end 2.878 violates the limit 3",
      "confidence": "CONVERGED",
      "margin": {
        "kind": "ratio",
        "value": {"value": 0.9449975879413572, "display": "0.94", "number": "0.94", "unit": "", "significant": 2},
        "low": {"value": 0.9305316586539433, "display": "0.93", "number": "0.93", "unit": "", "significant": 2},
        "high": {"value": 0.9594635172287712, "display": "0.96", "number": "0.96", "unit": "", "significant": 2},
        "holds_with_reserve": false
      }
    }
  ],
  "not_evaluated": [
    {"id": "92", "name": "Buckling factor at least 3, vertical tip load", "why": "NO_RESULT"},
    {"id": "93", "name": "Buckling factor at least 3, axial compression", "why": "NO_RESULT"},
    {
      "id": "94",
      "name": "Nominal stress at the support at most the allowable (yield / 1.5)",
      "why": "NO_RESULT"
    }
  ],
  "statement": "A requirement that is met is not listed; a requirement that is not evaluated has nothing to judge yet. Neither is a safety statement beyond its scope."
}
```

and in the second session, after the stress study (the buckling cases of that session are `NOT_EVALUATED` because *evidence belongs to the session that computed it*, see the limits):

```json
{
  "variant": "0",
  "definition_hash": "13966051834435425778",
  "counts": {"requirements": 5, "meets": 2, "fails": 0, "undetermined": 0, "not_evaluated": 3},
  "attention": [],
  "not_evaluated": [
    {"id": "91", "name": "Buckling factor at least 3, lateral tip load", "why": "NO_RESULT"},
    {"id": "92", "name": "Buckling factor at least 3, vertical tip load", "why": "NO_RESULT"},
    {"id": "93", "name": "Buckling factor at least 3, axial compression", "why": "NO_RESULT"}
  ],
  "statement": "A requirement that is met is not listed; a requirement that is not evaluated has nothing to judge yet. Neither is a safety statement beyond its scope."
}
```

## "Which variant is better?"

`variant.compare {variants?, id?}` is read only and solves nothing. For every requirement it puts the baseline (`subject: "0"`) and each variant side by side; a cell that has no result says `missing` and does not
invent one. Here the lateral case has results for both (the baseline fails, the variant meets), the other cases have none yet. (The listing omits the vertical, axial and stress requirements, whose cells are all `missing` with `why: NO_RESULT`; the response has them.)

```json
{
  "baseline": {"definition_hash": "13966051834435425778"},
  "subjects": [
    {
      "id": "0",
      "name": "Baseline",
      "state": "ok",
      "definition_hash": "13966051834435425778",
      "mass": {
        "value": 0.45310399999999995,
        "display": "453.104 g",
        "number": "453.104",
        "unit": "g",
        "significant": 6
      },
      "mass_scope": "every Part of the project; the mass of one Part is the value of a mass requirement"
    },
    {
      "id": "96",
      "name": "Box 1.6 mm walls",
      "state": "ok",
      "definition_hash": "864393595167595246",
      "mass": {
        "value": 0.4721120000000001,
        "display": "472.112 g",
        "number": "472.112",
        "unit": "g",
        "significant": 6
      },
      "mass_scope": "every Part of the project; the mass of one Part is the value of a mass requirement",
      "mass_change": {
        "delta": {
          "value": 0.019008000000000136,
          "display": "19.008 g",
          "number": "19.008",
          "unit": "g",
          "significant": 6
        },
        "relative": 0.04195063385006563
      },
      "changes": [
        {
          "parameter": "12",
          "name": "tw",
          "part": "Box 139.104 g",
          "baseline": "1.4 mm",
          "variant": "1.6 mm",
          "evaluated": true,
          "baseline_value": {"value": 0.0014, "display": "1.4 mm", "number": "1.4", "unit": "mm", "significant": 6},
          "variant_value": {"value": 0.0016, "display": "1.6 mm", "number": "1.6", "unit": "mm", "significant": 6}
        },
        {
          "parameter": "13",
          "name": "tf",
          "part": "Box 139.104 g",
          "baseline": "1.4 mm",
          "variant": "1.6 mm",
          "evaluated": true,
          "baseline_value": {"value": 0.0014, "display": "1.4 mm", "number": "1.4", "unit": "mm", "significant": 6},
          "variant_value": {"value": 0.0016, "display": "1.6 mm", "number": "1.6", "unit": "mm", "significant": 6}
        }
      ]
    }
  ],
  "requirements": [
    {
      "id": "91",
      "name": "Buckling factor at least 3, lateral tip load",
      "quantity": "buckling_factor",
      "sense": "at_least",
      "limit": {
        "available": true,
        "basis": "stated",
        "unit": "",
        "limit": {"value": 3, "display": "3", "number": "3", "unit": "", "significant": 4}
      },
      "rows": [
        {
          "subject": "0",
          "state": "ok",
          "verdict": "FAILS",
          "title": "Linear critical load factor ≥ 3: not met (linear (eigenvalue) instability, perfect geometry, elastic material)",
          "confidence": "CONVERGED",
          "value": {"value": 2.8349927638240717, "display": "2.8", "number": "2.8", "unit": "", "significant": 2},
          "margin": {
            "kind": "ratio",
            "value": {"value": 0.9449975879413572, "display": "0.94", "number": "0.94", "unit": "", "significant": 2},
            "low": {"value": 0.9305316586539433, "display": "0.93", "number": "0.93", "unit": "", "significant": 2},
            "high": {"value": 0.9594635172287712, "display": "0.96", "number": "0.96", "unit": "", "significant": 2},
            "holds_with_reserve": false
          },
          "why": "NONE"
        },
        {
          "subject": "96",
          "state": "ok",
          "verdict": "MEETS",
          "title": "Linear critical load factor ≥ 3: met (linear (eigenvalue) instability, perfect geometry, elastic material)",
          "confidence": "CONVERGED",
          "value": {"value": 4.17699494157169, "display": "4.2", "number": "4.2", "unit": "", "significant": 2},
          "margin": {
            "kind": "ratio",
            "value": {"value": 1.3923316471905631, "display": "1.4", "number": "1.4", "unit": "", "significant": 2},
            "low": {"value": 1.3707570456706817, "display": "1.4", "number": "1.4", "unit": "", "significant": 2},
            "high": {"value": 1.4139062487104448, "display": "1.4", "number": "1.4", "unit": "", "significant": 2},
            "holds_with_reserve": true
          },
          "why": "NONE"
        }
      ]
    },
    {
      "id": "95",
      "name": "Mass at most 150 g",
      "quantity": "mass",
      "sense": "at_most",
      "limit": {
        "available": true,
        "basis": "stated",
        "unit": "g",
        "limit": {"value": 0.15, "display": "150 g", "number": "150", "unit": "g", "significant": 6}
      },
      "rows": [
        {
          "subject": "0",
          "state": "ok",
          "verdict": "MEETS",
          "title": "Mass ≤ 150 g: met (mass from the evaluated solids and the declared density)",
          "confidence": "VERIFIED",
          "value": {
            "value": 0.13910399999999998,
            "display": "139.104 g",
            "number": "139.104",
            "unit": "g",
            "significant": 6
          },
          "margin": {
            "kind": "ratio",
            "value": {"value": 1.0783298826777088, "display": "1.078", "number": "1.078", "unit": "", "significant": 4},
            "low": {"value": 1.078329882569876, "display": "1.078", "number": "1.078", "unit": "", "significant": 4},
            "high": {"value": 1.0783298827855419, "display": "1.078", "number": "1.078", "unit": "", "significant": 4},
            "holds_with_reserve": true
          },
          "why": "NONE"
        },
        {
          "subject": "96",
          "state": "ok",
          "verdict": "FAILS",
          "title": "Mass ≤ 150 g: not met (mass from the evaluated solids and the declared density)",
          "confidence": "VERIFIED",
          "value": {
            "value": 0.15811200000000009,
            "display": "158.112 g",
            "number": "158.112",
            "unit": "g",
            "significant": 6
          },
          "margin": {
            "kind": "ratio",
            "value": {
              "value": 0.9486945962355793,
              "display": "0.9487",
              "number": "0.9487",
              "unit": "",
              "significant": 4
            },
            "low": {
              "value": 0.9486945961407097,
              "display": "0.9487",
              "number": "0.9487",
              "unit": "",
              "significant": 4
            },
            "high": {
              "value": 0.9486945963304488,
              "display": "0.9487",
              "number": "0.9487",
              "unit": "",
              "significant": 4
            },
            "holds_with_reserve": false
          },
          "why": "NONE"
        }
      ]
    }
  ],
  "statement": "Read only: a cell is a result this session already holds for exactly that definition, or it says missing. Nothing was solved. A variant shares loads, supports, mesh and study settings with the baseline; only CAD parameters differ."
}
```

`subjects[].mass` is the mass of every Part in the project (here the strip and the box); the mass of one Part is the value of a mass requirement, in the rows (139.1 g → 158.1 g: the variant exceeds the 150 g limit while it fixes buckling, which is exactly the trade-off the comparison is for).
`changes[]` lists the parameters that differ, with the baseline and variant expression and the evaluated values.

Promoting a variant (`variant.promote`) and saving an agent's proposal as a variant (`draft.save_as_variant`) are described in [VARIANTS.md](VARIANTS.md).

## "Where is the solve? Can I stop it?"

A solve that takes minutes is started with `solve.start` and does not block anything: the UI keeps editing, undoing, saving. The job works on a snapshot of the definition taken at the call. `solve.start` answers at once:

```json
{
  "job": "1",
  "kind": "verification",
  "target": "85",
  "state": "RUNNING",
  "revision": "2",
  "definition_hash": "13966051834435425778",
  "variant": "0",
  "reserved_experiments": 4
}
```

`solve.status {job?}` (a control call: it answers also after the session was cancelled; without `job` it lists all of the session's jobs). Two jobs were started together; the host runs one at a time, the other is `QUEUED`. Real
samples taken while the 4-level ladder runs; the bar is `progress.fraction`, the label `phase` and `level` of `levels`, `polls` moves while the worker is inside a long phase (a liveness signal), `elapsed_s` is the time since the worker started:

```json
[
  {
    "job": "1",
    "state": "RUNNING",
    "phase": "start",
    "progress": {"done": 0, "total": 1, "fraction": 0.01, "level": 0, "levels": 0},
    "elapsed_s": 0.00022,
    "polls": 0,
    "stale": false
  },
  {
    "job": "1",
    "state": "RUNNING",
    "phase": "solve",
    "progress": {"done": 0, "total": 1, "fraction": 0.0875, "level": 1, "levels": 4},
    "elapsed_s": 0.500793,
    "polls": 1510,
    "stale": false
  },
  {
    "job": "1",
    "state": "RUNNING",
    "phase": "solve",
    "progress": {"done": 0, "total": 1, "fraction": 0.3375, "level": 2, "levels": 4},
    "elapsed_s": 2.503352,
    "polls": 6478,
    "stale": false
  },
  {
    "job": "1",
    "state": "RUNNING",
    "phase": "solve",
    "progress": {"done": 0, "total": 1, "fraction": 0.5875, "level": 3, "levels": 4},
    "elapsed_s": 12.515858,
    "polls": 18434,
    "stale": false
  },
  {
    "job": "1",
    "state": "RUNNING",
    "phase": "solve",
    "progress": {"done": 0, "total": 1, "fraction": 0.8375, "level": 4, "levels": 4},
    "elapsed_s": 90.130304,
    "polls": 54102,
    "stale": false
  }
]
```

The two jobs, listed together:

```json
{
  "jobs": [
    {
      "job": "1",
      "kind": "verification",
      "target": "85",
      "state": "RUNNING",
      "phase": "solve",
      "progress": {"done": 0, "total": 1, "fraction": 0.8375, "level": 4, "levels": 4},
      "elapsed_s": 90.102979,
      "cancel_requested": false,
      "deadline_exceeded": false,
      "polls": 54503,
      "revision": "2",
      "definition_hash": "13966051834435425778",
      "variant": "0",
      "stale": false
    },
    {
      "job": "2",
      "kind": "verification",
      "target": "85",
      "state": "QUEUED",
      "phase": "queued",
      "progress": {"done": 0, "total": 0, "fraction": 0.0, "level": 0, "levels": 0},
      "elapsed_s": 0.0,
      "cancel_requested": false,
      "deadline_exceeded": false,
      "polls": 0,
      "revision": "2",
      "definition_hash": "864393595167595246",
      "variant": "96",
      "stale": false
    }
  ],
  "running": 1,
  "pending_experiments": 8
}
```

When the job ends successfully, `result` names what to read it with, and the result is already part of the session (`requirement.evaluate` sees it):

```json
{
  "job": "1",
  "kind": "verification",
  "target": "85",
  "state": "SUCCEEDED",
  "phase": "finish",
  "progress": {"done": 1, "total": 1, "fraction": 1.0, "level": 4, "levels": 4},
  "elapsed_s": 486.922467,
  "cancel_requested": false,
  "deadline_exceeded": false,
  "polls": 72215,
  "revision": "2",
  "definition_hash": "13966051834435425778",
  "variant": "0",
  "stale": false,
  "result": {"id": "1", "kind": "verification", "read_with": "verification.result.inspect"}
}
```

Cancelling is cooperative and fast: `solve.cancel {job}` then `solve.status` shows `CANCELLED`, nothing was published, and the experiment reserved for the job is back. Real, a few minutes into the ladder:

```json
{
  "solve.cancel": {
    "job": "1",
    "kind": "verification",
    "target": "85",
    "state": "RUNNING",
    "phase": "solve",
    "progress": {"done": 0, "total": 1, "fraction": 0.8375, "level": 4, "levels": 4},
    "elapsed_s": 200.266166,
    "cancel_requested": true,
    "deadline_exceeded": false,
    "polls": 59861,
    "revision": "2",
    "definition_hash": "13966051834435425778",
    "variant": "0",
    "stale": false
  },
  "solve.status after": {
    "job": "1",
    "kind": "verification",
    "target": "85",
    "state": "CANCELLED",
    "phase": "finish",
    "progress": {"done": 1, "total": 1, "fraction": 0.8375, "level": 4, "levels": 4},
    "elapsed_s": 200.297364,
    "cancel_requested": true,
    "deadline_exceeded": false,
    "polls": 59862,
    "revision": "2",
    "definition_hash": "13966051834435425778",
    "variant": "0",
    "stale": false,
    "error": {"code": "CANCELLED", "message": "PCG cancelled between iterations"}
  }
}
```

What the UI may do while a job runs: everything. Edit, undo, redo, save, start other jobs. `stale` of the job is decided at every `solve.status`, against the definition at that moment: if the person edited a parameter meanwhile, `stale: true`
and the result must not be shown as a verdict for the new definition (it is still correct for the one it was computed on, and it becomes valid again if the edit is undone).

How progress behaves: `fraction` is monotone and reaches 1 only when the job has ended. A refinement study is (levels finished + the stage of the current level) / levels, and the levels are not equal in cost (each finer one takes
several times longer), so the bar moves slowly in the finest level; show `level k of n` next to it. Poll every 0.5 to 2 seconds; `solve.status` is not written to the audit trail and does not use up the call budget.

## Numbers and geometry: use the core's rounding

`include/lab/format.h` is the one formatting library for the UI and the API (`LabResult lab_format_value(LabFormatKind kind, double value, double band, LabFormatted *out)`: `out->text` is what to print, `out->number` and `out->unit` its parts, `out->significant` the digits). The measurement of geometry is in the core too
(`lab_cad_snap`, `lab_cad_measure_distance` in `evaluate.h`): a point snaps to the kernel's vertices and a distance between two of them is reported rounded to the kernel tolerance, or as the authoritative value of the definition when there
is one. The "19.999987 mm" of the Measure tool came from a ray/surface hit computed in float32 through the camera projection; the UI-1 rounding to "20 mm" hid it, and the core now never produces it ([DISPLAY_FORMATTING.md](DISPLAY_FORMATTING.md)).
UI-2 should drop its own rounding and call these functions.

## Limits you will meet

* **Evidence belongs to the session that computed it**, and a session admits 8 experiments (a 4-level ladder uses 4). A requirement is judged from the results the session holds. For a screen that shows all five requirements of the demo, either
  the app keeps its own results and calls `lab_requirement_evaluate` with its own lookup (the C function takes a callback that returns the results; this is what the native window should do), or it uses several sessions and merges. A result archive that
  survives sessions is not part of this phase.
* A job table holds 8 jobs per session; the host runs one worker (the others queue); the memory budget of a job is its own (`memory_budget_mb`), not shared.
* `requirement.evaluate` judges **nominal normal stress** (AutoDesign adds the nominal shear); its scope says `not_shear_combination`. Linearized stress is accepted by the record and is `SOURCE_UNAVAILABLE` until a stress classification source is attached.
* Variants vary CAD parameters only. Loads and supports are shared.
* The native window has its own synchronous solve path; moving it to `lab_job_*` is a UI-2 task.

## Agreement with AutoDesign, and the plan for one source of truth

The core and `tools/autodesign/certification.py` agree on the six global gates of the Box `box-85b1431c` number for number (table in [REQUIREMENTS.md](REQUIREMENTS.md), test `tests/test_requirement_autodesign.py`, 17 minutes in release).
The plan, not done here because AutoDesign is out of scope: `certification.py` asks the core for the band and the verdict (`requirement.evaluate`) and keeps only the campaign policy (which gates, which limits, whether to continue);
the 41 golden vectors (`tests/fixtures/requirements/golden.json`) become the regression test of that delegation, and the Python port of `usable`/`conservative`/`verdict_for` is deleted.

## The demo project

`examples/nonlinear-arc-length-demo.lab` (LAB 17, generated by `examples/nonlinear-arc-length-demo.py`) now carries, on the Box 139.104 g: the nine studies of Phase 23H plus one linear static study; four verification studies (a tracked
buckling ladder per load case and the nominal support stress); five requirements (**buckling factor ≥ 3** in the lateral, vertical and axial cases; **nominal stress at the support ≤ yield / 1.5** with a strength-reference record, Al 6061-T6 yield 276 MPa; **mass ≤ 150 g**);
and the variant **Box 1.6 mm walls** (`tw = tf = 1.6 mm`). The numbers are the ones above: the baseline fails the lateral case (2.83), the variant meets it (4.18) and then exceeds the mass.
