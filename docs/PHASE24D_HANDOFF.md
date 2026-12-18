# Phase 24D handoff: what the interface builder of UI-3 can rely on

Phase 24D put in the core what UI-2 had to improvise: the results of a project survive closing it, a result is stale only when something *that study reads* changed, "unsaved" is one question for the model, the
task journal and the results, the idealization a verdict rests on is named in it, and the limits of an agent host are numbers a person can change. No UI test was touched, and one line of one UI source: `src/app/result.c:301` (UI-2) did not compile under gcc 13 at `-O0 -Werror`, the debug configuration of the matrix, since `5114dbe`; the cut it has always made is now explicit and what is drawn is byte for byte what it was (commit `acbdd23`; carry it to the Mac side at the next synchronization). The responses below are **real**
(`tools/result_examples.py`, the beam strip of `tests/fixtures/task`); the reasoning is in [RESULT_STORE.md](RESULT_STORE.md), [IDEALIZATION.md](IDEALIZATION.md) and [AGENT_SESSIONS.md](AGENT_SESSIONS.md).

## What changes for the window, in one table

| UI-2 | Now | What the window does |
|---|---|---|
| `saved_revision != revision` decides "Unsaved" (`shell.c:58`) | `lab_editor_unsaved(editor)` | ask it, show which of `project` / `journal` / `results` changed, warn before closing, opening another project and quitting |
| the archive of `src/app/results.c` (48 results, in memory, forgotten on close, keyed by the whole-model hash) | the store of the editor (`lab_results_*`, 512 results, saved with the project, keyed by dependency) | adopt the result of every job into the store (`lab_results_adopt_*`), judge with `lab_results_lookup`, list with `lab_results_validity`; drop the archive |
| "adding a question stales the earlier results" (said in the *Ask a question* menu) | false since 24D | remove the sentence; the earlier results are as valid as they were |
| reopening a project shows NOT_EVALUATED until everything is solved again | the verdicts come back with the project | nothing to do: judge as usual |
| the scope lists what is verified and not verified | it also names the idealization, the rule that chose it and a warning | print `lab_scope_item_text` instead of `lab_scope_text` |
| `src/app/questions.c` decides beam / solid (`length > 8 * cross`) | `lab_idealization_advice` is the rule; the study records it | call it; store the rule (`idealization_rule`) in the study you create |
| fixed 8 sessions / 8 experiments | configurable, accounted | read `host.resources` if the window shows agent work |

Format: **LAB 19**. A LAB 18 project is `PROJECT_FORMAT_UNSUPPORTED` (forward-only); `STRUCTURAL_STUDY` gained one field, `RESULTS`/`RESULT` records are new.

## 1. "Something changed since the last save": one question

```c
#include "lab/result_store.h"
LabUnsaved u = lab_editor_unsaved(editor);
/* u.unsaved           anything below
   u.project           the model changed (the revision moved)
   u.journal           a task run was recorded
   u.results           a result was kept, deleted or restored
   u.saved_known       the project was saved or loaded at least once (false: "Save" needs a place)
   u.serial, u.saved_serial   lab_editor_content_serial now and at the last save/load */
```

`lab_save` and `lab_load` update it; nothing else needs to be called. Undo moves the revision forward, so a project undone back to its saved text is still `unsaved`: the question is by counter, never by content.
Looking at a result (a lazy load) is not a change. Places of UI-2 that decide "dirty" with the revision and must ask this instead: `src/app/shell.c:47,58`, `editor.c:22,51`, `agent_editor.c:129,143`,
`agent_acceptance.c:42`, `study_acceptance.c:56`; the field `saved_revision` of `LabApp` goes away. API: `project.unsaved` (a control call: not counted, not audited), `project.inspect.unsaved`, `project.save`'s answer.

```json
{
  "unsaved": false,
  "project": false,
  "journal": false,
  "results": false,
  "content_serial": "2",
  "saved_serial": "2",
  "saved_known": true
}
```
A kept result is a change:
```json
{
  "unsaved": true,
  "project": false,
  "journal": false,
  "results": true,
  "content_serial": "3",
  "saved_serial": "2",
  "saved_known": true
}
```
`project.save` answers with the same object (after the save):
```json
{
  "saved": true,
  "unsaved": {
    "unsaved": false,
    "project": false,
    "journal": false,
    "results": false,
    "content_serial": "3",
    "saved_serial": "3",
    "saved_known": true
  }
}
```

## 2. The results of the project

**Ownership.** A result the person's solve produced is the project's: take it from the job (`lab_job_take`) and give it to the store. An experiment of an agent session stays the session's until `result.keep` or
`draft.commit` copies it. A result that depends on something outside the project (a lumped thermal runtime, a temperature field, a mapped fluid load) is refused by the store with the reason; keep it where it is.

```c
#include "lab/result_store.h"
/* a job succeeded (authoritative thread): */
void *payload = NULL; lab_job_take(jobs, job_id, &payload);          /* LabStructuralResult *, LabVerificationResult * or LabThermalFemResult * by job kind */
uint64_t id = 0;
LabResult r = lab_results_adopt_structural(editor, payload, variant_id /* informative */, &id);
if (r.code) { /* LAB_CONFLICT: the 512 results are there (say "delete some results"), or the result is not a function of the project.
                 You still own `payload`: show it from memory, then destroy it. */ }
```

**Judging.** A `LabRequirementLookup` over the store, with the dependency book of the definition judged (the live project, or a materialized variant):

```c
LabDependencyBook *book = lab_dependency_book_create(lab_project(editor));      /* one per definition judged, destroyed after */
LabResultsLookup lookup = { editor, book, /* strict */ false };
LabRequirementOutcome out;
lab_requirement_evaluate(lab_project(editor), requirement, lab_results_lookup, &lookup, &out);
/* strict = true for the cell of a comparison: a result of another dependency is "missing", never borrowed.
   strict = false for the baseline: the newest result of any dependency is found and the verdict says STALE, so an out-of-date number is never a verdict. */
lab_dependency_book_destroy(book);
```

A materialized variant holds **no requirements**: judge the project's requirements on a view of the variant (`LabProject view = *variant_project; view.requirements = project->requirements; view.requirements_count = ...`), as `variant.compare`
and `tests/test_results.c` do. `lab_requirements_evaluate_all` shares one book for all requirements (much cheaper than one `lab_requirement_evaluate` each).

**Listing and validity.** `lab_results_count` / `lab_results_at` (index order, deleted entries included until the save) and `lab_results_validity(editor, out, capacity)` (no payload is loaded): for each entry `current`,
`current_for[]` (0 is the baseline, otherwise a variant ID), `superseded`, `producer_current`, `reason` in words. `lab_results_usage` has the numbers for a "storage" line: entries, bytes by kind, bytes of results that are not
current, bytes pending deletion, bytes in memory not yet saved, free space of the volume, the cap (512).

```json
{
  "items": [
    {
      "id": "1",
      "kind": "verification",
      "study": {
        "id": "11",
        "name": "Strip buckling"
      },
      "evidence": {
        "id": "16",
        "name": "Strip ladder, 4 levels"
      },
      "solved_for_variant": "0",
      "dependency": {
        "hash": "4754566243758059586",
        "precise": true
      },
      "validity": {
        "current": true,
        "producer_current": true,
        "superseded": false,
        "current_for": [
          {
            "variant": "0",
            "name": "Baseline"
          }
        ],
        "reason": ""
      },
      "producer": {
        "mesher": 5,
        "solver": 4,
        "model": 1
      },
      "bytes": 41408,
      "created": 1792839750,
      "state": {
        "loaded": true,
        "saved": false,
        "deleted": false,
        "unreadable": false
      }
    }
  ],
  "total": 1,
  "next_offset": 0,
  "results_serial": "1"
}
```
After the wall changed from 2 mm to 2.4 mm and a new result was kept by `draft.commit` (the old one is not current, not deleted, and superseded; undoing the wall makes it current again):
```json
{
  "items": [
    {
      "id": "1",
      "kind": "verification",
      "study": {
        "id": "11",
        "name": "Strip buckling"
      },
      "evidence": {
        "id": "16",
        "name": "Strip ladder, 4 levels"
      },
      "solved_for_variant": "0",
      "dependency": {
        "hash": "4754566243758059586",
        "precise": true
      },
      "validity": {
        "current": false,
        "producer_current": true,
        "superseded": true,
        "current_for": [],
        "reason": "the inputs of the study changed since this result was computed (geometry, material, supports, loads, idealization or the settings of the study): solve again"
      },
      "producer": {
        "mesher": 5,
        "solver": 4,
        "model": 1
      },
      "bytes": 5611,
      "created": 1792839750,
      "state": {
        "loaded": true,
        "saved": true,
        "deleted": false,
        "unreadable": false
      }
    },
    {
      "id": "2",
      "kind": "verification",
      "study": {
        "id": "11",
        "name": "Strip buckling"
      },
      "evidence": {
        "id": "16",
        "name": "Strip ladder, 4 levels"
      },
      "solved_for_variant": "0",
      "dependency": {
        "hash": "14684242814387094994",
        "precise": true
      },
      "validity": {
        "current": true,
        "producer_current": true,
        "superseded": false,
        "current_for": [
          {
            "variant": "0",
            "name": "Baseline"
          }
        ],
        "reason": ""
      },
      "producer": {
        "mesher": 5,
        "solver": 4,
        "model": 1
      },
      "bytes": 41408,
      "created": 1792839750,
      "state": {
        "loaded": true,
        "saved": false,
        "deleted": false,
        "unreadable": false
      }
    }
  ],
  "total": 2,
  "next_offset": 0,
  "results_serial": "2"
}
```json
{
  "entries": 1,
  "limit": 512,
  "current": 1,
  "not_current": 0,
  "superseded": 0,
  "deleted_pending": 0,
  "unreadable": 0,
  "unsaved": 0,
  "bytes": {
    "total": 5611,
    "structural": 0,
    "verification": 5611,
    "thermal_fem": 0,
    "not_current": 0,
    "pending_deletion": 0,
    "in_memory_unsaved": 0
  },
  "disk_free_bytes": 2822957006848,
  "policy": "Nothing is removed automatically. The newest result of a quantity is kept; older ones are marked superseded and stay until result.delete. A deleted result can be restored until the project is saved."
}
```

**Retention.** Nothing is ever removed by itself. `lab_results_delete` / `result.delete` hides a result at once and removes its files at the next save; `lab_results_restore` / `result.restore` undoes it until then (say so in
the confirmation: "can be restored until you save"). After the save it cannot be restored. At 512 entries an adoption is refused: offer to delete the ones that are *not current* and *superseded* (that is what the numbers are for).
`lab_results_unload_saved` / `result.unload` frees the memory of the payloads that are on disk (pointers handed out before are invalid: call it between uses, not while a surface holds a result).

```json
{
  "id": "1",
  "deleted": true,
  "results_serial": "3",
  "note": "hidden from every lookup; its files are removed when the project is saved; result.restore undoes it until then"
}
```

**What the person sees after reopening.** The index is read at open and nothing is solved: a verdict is judged from the stored result when a surface asks for it (the payload is loaded then and checked against its index entry).
A missing or damaged result directory is a state of that entry (`unreadable` and why), never an error of the project; say "this result could not be read; solve again" and keep the entry (a later save keeps it).

```json
{
  "name": "Buckling factor at least 2",
  "verdict": "FAILS",
  "title": "Linear critical load factor ≥ 2: not met (linear (eigenvalue) instability, perfect geometry, elastic material)",
  "confidence": {
    "level": "CONVERGED",
    "text": "CONVERGED, not VERIFIED: 4 refinement levels bound the discretization error to 2.4e-05 % of the value, but the balance was not measured",
    "case": 0
  },
  "case": {
    "stale": false,
    "why": "NONE",
    "why_text": "even the optimistic end 1 violates the limit 2",
    "value": {
      "value": 0.9999974422877516,
      "display": "1.000",
      "number": "1.000",
      "unit": "",
      "significant": 4
    },
    "scope": {
      "verified": [
        {
          "code": "idealization",
          "text": "Beam idealization, no rule recorded (chosen by whoever built the study). The member is 50 times longer than its cross-section (length 1000 mm, cross-section 20 mm)."
        }
      ],
      "idealization": {
        "kind": "beam",
        "rule": "none",
        "in_range": true,
        "advisory": false,
        "text": "Beam idealization, no rule recorded (chosen by whoever built the study). The member is 50 times longer than its cross-section (length 1000 mm, cross-section 20 mm).",
        "warning": "",
        "member": {
          "length": 1,
          "cross_section": 0.02,
          "ratio": 50,
          "slender_above": 8
        }
      }
    }
  }
}
```

## 3. Validity by dependencies

A result depends on the inputs that influence *that study*: its geometry (the evaluated bodies of the Parts it uses and their placement), materials, supports, loads, idealization and its own settings; and a refinement ladder
on the study it measures at every level. Adding a question, editing a limit, defining or deleting a variant, renaming anything, and the other studies' mesh do **not** change it. What the window must stop doing:

* telling the person that a new question invalidates the earlier results (it does not);
* keying results by `lab_definition_hash` (`lab_hub_live_hash`). The key is the study (and the evidence study) plus the dependency; the store does it.
* deciding "this job is stale" by comparing `LabJobStatus.definition_hash`: use `LabJobStatus.dependency` against `lab_study_dependency` / `lab_verification_dependency` of the definition of the moment (as `solve.status` does).

An edit of the wall (any input of the study) makes the stored result not current and the verdict says so, in words, instead of showing an old number:
```json
{
  "name": "Buckling factor at least 2",
  "verdict": "NOT_EVALUATED",
  "title": "Linear critical load factor ≥ 2: not evaluated (linear (eigenvalue) instability, perfect geometry, elastic material)",
  "confidence": {
    "level": "NOT_ASSESSED",
    "text": "NOT_ASSESSED: stale result",
    "case": 0
  },
  "case": {
    "stale": true,
    "why": "STALE",
    "why_text": "the result was computed on other inputs than the ones judged (geometry, material, supports, loads, idealization or the settings of this study changed); solve again",
    "value": null,
    "scope": {
      "verified": [
        {
          "code": "idealization",
          "text": "Beam idealization, no rule recorded (chosen by whoever built the study). The member is 2.5 times longer than its cross-section (length 50 mm, cross-section 20 mm)."
        }
      ],
      "idealization": {
        "kind": "beam",
        "rule": "none",
        "in_range": false,
        "advisory": false,
        "text": "Beam idealization, no rule recorded (chosen by whoever built the study). The member is 2.5 times longer than its cross-section (length 50 mm, cross-section 20 mm).",
        "warning": "Outside the range of the beam idealization: the member is only 2.5 times longer than its cross-section (length 50 mm, cross-section 20 mm) and a beam is valid above 8. The member is stocky, not a beam at all. Shear deformation and the local behaviour near supports and loads, which a beam cannot show, are not negligible: the result can differ from a solid or shell model by more than its discretization error.",
        "member": {
          "length": 0.05,
          "cross_section": 0.02,
          "ratio": 2.5,
          "slender_above": 8
        }
      }
    }
  }
}
```
Undoing the edit makes the old result current again (the same verdict as before, to the digit):
```json
{
  "name": "Buckling factor at least 2",
  "verdict": "FAILS",
  "title": "Linear critical load factor ≥ 2: not met (linear (eigenvalue) instability, perfect geometry, elastic material)",
  "confidence": {
    "level": "CONVERGED",
    "text": "CONVERGED, not VERIFIED: 4 refinement levels bound the discretization error to 2.4e-05 % of the value, but the balance was not measured",
    "case": 0
  },
  "case": {
    "stale": false,
    "why": "NONE",
    "why_text": "even the optimistic end 1 violates the limit 2",
    "value": {
      "value": 0.9999974422877516,
      "display": "1.000",
      "number": "1.000",
      "unit": "",
      "significant": 4
    },
    "scope": {
      "verified": [
        {
          "code": "idealization",
          "text": "Beam idealization, no rule recorded (chosen by whoever built the study). The member is 50 times longer than its cross-section (length 1000 mm, cross-section 20 mm)."
        }
      ],
      "idealization": {
        "kind": "beam",
        "rule": "none",
        "in_range": true,
        "advisory": false,
        "text": "Beam idealization, no rule recorded (chosen by whoever built the study). The member is 50 times longer than its cross-section (length 1000 mm, cross-section 20 mm).",
        "warning": "",
        "member": {
          "length": 1,
          "cross_section": 0.02,
          "ratio": 50,
          "slender_above": 8
        }
      }
    }
  }
}
```

## 4. The idealization

`lab_idealization_advice(project, cad, part, study_type, &advice)` is the rule (beam above 8 times, beam for a linear buckling question, otherwise solid); create the study with the suggested idealization and store the rule in
`study.idealization_rule` (`LAB_IDEAL_RULE_SLENDER`, `_COMPACT`, `_BUCKLING`). A study you did not build by the rule (a script, an old project) has `LAB_IDEAL_RULE_NONE`: say "no rule recorded".
A change of `idealization` that does not state its rule is recorded as `LAB_IDEAL_RULE_USER` by the core.

```json
{
  "part": "1",
  "question": "buckling",
  "rule": {
    "slender_above": 8,
    "thin_up_to": 0.1,
    "text": "A member more than 8 times longer than its largest cross-section dimension is a beam; a linear buckling question of a member is a beam problem; anything else is a solid. A section whose walls are up to 10 % of its smallest dimension may be a shell."
  },
  "suggested": "beam",
  "rule_applied": "buckling",
  "text": "Beam: a linear buckling question of a prismatic member is a beam (Euler) problem. This member is 50 times longer than its cross-section (length 1000 mm, cross-section 20 mm).",
  "member": {
    "length": 1,
    "cross_section": 0.02,
    "ratio": 50
  },
  "override": "set `idealization` (0 solid, 1 beam, 2 shell) of the study with structural.study.set: the change is recorded as the person's own choice (idealization_rule 1) and the answer carries the warning of a choice outside its range"
}
```
The scope of a verdict (`LabScope` in C, `scope` in the API) has `idealization` {kind, rule, in_range, advisory, text, warning, member}; print `lab_scope_item_text(&scope, verified, index)` for every item: for the idealization it is the sentence of this verdict
("Beam idealization, no rule recorded (chosen by whoever built the study). The member is 50 times longer than its cross-section (length 1000 mm, cross-section 20 mm)."), and show `warning` next to the verdict when `in_range` is false.
`structural.study.assumptions` gives the rows of the inspector already written (material, supports, loads, idealization, mesh, evidence):
```json
{
  "study": "11",
  "name": "Strip buckling",
  "type": "linear buckling",
  "rows": [
    {
      "key": "material",
      "title": "Material",
      "text": "Strip: Steel (generic, synthetic), Young's modulus 200 GPa, Poisson 0.3, density 7850 kg/m3 (Generic handbook values; test fixture)",
      "warning": ""
    },
    {
      "key": "supports",
      "title": "Supports",
      "text": "1 support (a fixed or restrained region of a part; translations and rotations restrained as stated)",
      "warning": ""
    },
    {
      "key": "loads",
      "title": "Loads",
      "text": "1 load; the force applied adds up to 6.58 N (the reference load that the buckling factor multiplies)",
      "warning": ""
    },
    {
      "key": "idealization",
      "title": "Idealization",
      "text": "Beam idealization, no rule recorded (chosen by whoever built the study). The member is 50 times longer than its cross-section (length 1000 mm, cross-section 20 mm).",
      "warning": ""
    },
    {
      "key": "mesh",
      "title": "Mesh and solver",
      "text": "element size 250 mm, refinement 0, element order quadratic, solver tolerance 1e-08; the numerical error is bounded only by a convergence study (verification study) of this study",
      "warning": ""
    },
    {
      "key": "evidence",
      "title": "Convergence evidence",
      "text": "1 convergence study linked to this study",
      "warning": ""
    }
  ],
  "idealization": {
    "kind": "beam",
    "rule": "none",
    "in_range": true,
    "advisory": false,
    "text": "Beam idealization, no rule recorded (chosen by whoever built the study). The member is 50 times longer than its cross-section (length 1000 mm, cross-section 20 mm).",
    "warning": "",
    "member": {
      "length": 1,
      "cross_section": 0.02,
      "ratio": 50,
      "slender_above": 8
    }
  }
}
```
A beam on a stocky member (the member shortened to 50 mm) is outside the range of the beam idealization, and the answer of the edit says so:
```json
{
  "idealization": {
    "kind": "beam",
    "rule": "none",
    "in_range": false,
    "advisory": false,
    "text": "Beam idealization, no rule recorded (chosen by whoever built the study). The member is 2.5 times longer than its cross-section (length 50 mm, cross-section 20 mm).",
    "warning": "Outside the range of the beam idealization: the member is only 2.5 times longer than its cross-section (length 50 mm, cross-section 20 mm) and a beam is valid above 8. The member is stocky, not a beam at all. Shear deformation and the local behaviour near supports and loads, which a beam cannot show, are not negligible: the result can differ from a solid or shell model by more than its discretization error.",
    "member": {
      "length": 0.05,
      "cross_section": 0.02,
      "ratio": 2.5,
      "slender_above": 8
    }
  }
}
```json
{
  "rows": [
    {
      "key": "idealization",
      "title": "Idealization",
      "text": "Beam idealization, no rule recorded (chosen by whoever built the study). The member is 2.5 times longer than its cross-section (length 50 mm, cross-section 20 mm).",
      "warning": "Outside the range of the beam idealization: the member is only 2.5 times longer than its cross-section (length 50 mm, cross-section 20 mm) and a beam is valid above 8. The member is stocky, not a beam at all. Shear deformation and the local behaviour near supports and loads, which a beam cannot show, are not negligible: the result can differ from a solid or shell model by more than its discretization error."
    }
  ],
  "idealization": {
    "kind": "beam",
    "rule": "none",
    "in_range": false,
    "advisory": false,
    "text": "Beam idealization, no rule recorded (chosen by whoever built the study). The member is 2.5 times longer than its cross-section (length 50 mm, cross-section 20 mm).",
    "warning": "Outside the range of the beam idealization: the member is only 2.5 times longer than its cross-section (length 50 mm, cross-section 20 mm) and a beam is valid above 8. The member is stocky, not a beam at all. Shear deformation and the local behaviour near supports and loads, which a beam cannot show, are not negligible: the result can differ from a solid or shell model by more than its discretization error.",
    "member": {
      "length": 0.05,
      "cross_section": 0.02,
      "ratio": 2.5,
      "slender_above": 8
    }
  }
}
```

## 5. Limits and resources (for agent work shown in the window)

```json
{
  "sessions": {
    "used": 7,
    "max": 8,
    "capacity": 64,
    "default": 8
  },
  "experiments_per_session": {
    "max": 8,
    "default": 8,
    "capacity": 64,
    "note": "a refinement level counts as one"
  },
  "memory": {
    "budget_bytes": 31664840704,
    "retained_bytes": 124224,
    "available_bytes": 126659411968,
    "project_results_in_memory_bytes": 41408,
    "sessions": [
      {
        "index": 0,
        "status": "CANCELLED",
        "experiments": 4,
        "max_experiments": 8,
        "retained_bytes": 41408
      },
      {
        "index": 1,
        "status": "APPLIED",
        "experiments": 4,
        "max_experiments": 8,
        "retained_bytes": 41408
      },
      {
        "index": 2,
        "status": "CANCELLED",
        "experiments": 0,
        "max_experiments": 8,
        "retained_bytes": 0
      },
      {
        "index": 3,
        "status": "CANCELLED",
        "experiments": 0,
        "max_experiments": 8,
        "retained_bytes": 0
      },
      {
        "index": 4,
        "status": "APPLIED",
        "experiments": 0,
        "max_experiments": 8,
        "retained_bytes": 0
      },
      {
        "index": 5,
        "status": "CANCELLED",
        "experiments": 0,
        "max_experiments": 8,
        "retained_bytes": 0
      },
      {
        "index": 6,
        "status": "READY",
        "experiments": 0,
        "max_experiments": 8,
        "retained_bytes": 0
      }
    ]
  },
  "disk": {
    "project_results_bytes": 47019,
    "pending_deletion_bytes": 0,
    "not_current_bytes": 47019,
    "entries": 2,
    "limit": 512,
    "free_bytes": 2822956941312
  },
  "policy": "Sessions and their results are kept for the life of the host so that its history says what happened; the memory they occupy is counted against the budget and an experiment that would start above it is refused (RESOURCE_BUDGET). Defaults: 8 sessions, 8 experiments per session, a quarter of the available memory; labctl serve --max-sessions N --max-experiments N --results-memory-mb N."
}
```
An experiment above the memory budget is refused with `RESOURCE_BUDGET`; the message says to look at `host.resources`, call `result.unload`, or restart with a larger `--results-memory-mb`:
```json
{
  "a_result_that_is_not_in_the_session": {
    "tool": "result.keep",
    "arguments": {
      "kind": "verification",
      "id": "9"
    },
    "error": {
      "code": "NOT_FOUND",
      "message": "no such verification result in this session"
    }
  },
  "no_such_result": {
    "tool": "result.delete",
    "arguments": {
      "id": "999"
    },
    "error": {
      "code": "NOT_FOUND",
      "message": "no such result"
    }
  },
  "the_memory_budget_is_reached": {
    "tool": "verification.study.run",
    "error": {
      "code": "RESOURCE_BUDGET",
      "message": "RESOURCE_BUDGET: results held in memory (0 MB) reach the budget (0 MB); see host.resources, result.unload, or --results-memory-mb"
    }
  }
}
```

## 6. Open items and limits

* The window itself was not changed in this phase: `src/app/results.c` still keys by the whole-model hash, so until UI-3 adopts the store the window keeps its old behaviour (a new question still stales *its* archive). The core and
  the API already behave as described here, and the verdicts the core computes from whatever the archive hands it are no longer stale after an unrelated edit when the lookup is not strict.
* Dependency is **precise** for structural studies and their refinement ladders. Spatial heat FEM, CFD and circuits depend on the whole model (`precise: false` in `result.list`); they can only over-invalidate.
* A result that depends on a thermal runtime or field or a mapped fluid load stays with its session; it is not in the project, so it is not saved. (`LabStructuralResult.input_sources` says which input.)
* The store holds 512 results; a delete is soft until the save; nothing is evicted. A host holds the results of its sessions for its life (restart it to give them back).
* Looking up by dependency evaluates the geometry of the definition once per lookup context: keep one `LabDependencyBook` per definition per frame, not per requirement.
* The diagnosis of the axial compression case of the Box (why it is UNDETERMINED at every thickness) is in [AXIAL_COMPRESSION_DIAGNOSIS.md](AXIAL_COMPRESSION_DIAGNOSIS.md); nothing in the policy or the demo changed.
