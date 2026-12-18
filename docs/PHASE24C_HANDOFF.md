# Phase 24C handoff: what the Assistant interface builder can rely on

Written for whoever builds the Assistant screens (after UI-2). Phase 24C built **the model, the engine and the API only**; no UI source was touched. Everything below is in the core library (C17, `include/lab/`) and in the Engineering
API v2 (JSON over the host socket); the two give the same answers because the API is a thin layer over the C functions. The responses quoted here are **real**: recorded by `tools/task_examples.py` (the beam strip of
`tests/fixtures/task`, a few seconds) and by `examples/nonlinear-arc-length-demo.py --examples DIR` (the Box of the demo project, about an hour); regenerate them after any change of the model.

Specifications: [TASKS.md](TASKS.md) (the model, the state machine, undo and drafts, the words, the bridge), [TASK_ENGINE.md](TASK_ENGINE.md) (the method and its measurements), [AGENT_API.md](AGENT_API.md) (the tools),
[PROJECT_FORMAT.md](PROJECT_FORMAT.md) (LAB 18).

The questions of the Assistant screen map to calls:

| the person asks | the call | C function |
|---|---|---|
| "What did I delegate, and where is it?" | `task.list`, `task.inspect` | `lab_task_at`, `lab_task_state`, `lab_task_run` |
| "What is it doing right now?" | `task.inspect` → `progress` | `lab_task_runner_step` → `LabTaskProgress` |
| "What did it try, and why was each attempt discarded?" | `task.attempts` | `lab_task_attempt` |
| "What does it propose, how far can I trust it, can I accept it?" | `task.proposal` | `lab_task_run`, `lab_task_run_stale` |
| "Do it" / "stop" / "accept" / "reject" | `task.run` / `task.cancel` / `task.accept` / `task.reject` | `lab_task_runner_start` / `lab_task_runner_cancel` / `lab_task_accept` / `lab_task_reject` |
| "Delegate this" | `task.set` (in a draft), `task.clone` | `lab_task_set` |

## The rules the screen must keep

These are the reasons the model is the way it is. A screen that breaks one of them can say something the numbers do not support.

1. **Show `run.summary` as it comes.** The core generates it from the recorded attempts; it names what changes, what each requirement says (value, margin, confidence), the **scope that was not verified**, how the search ended and the assumption it
   rests on. Do not shorten the not-verified list to nothing and do not add "safe", "optimal" or "OK": `search_end` says what was shown (`OPTIMUM` of the range, `BRACKETED` between two evaluated neighbours, `FRONTIER` exact for two
   variables, `LOCAL` not certified), and `monotone_violated: true` means no result may be called optimal.
2. **The assumption is part of the answer.** `run.assumption` ("the requirements are assumed not to get harder to meet as t increases") is stated by the person when the task is defined (`safer`) and rests on every result. A task whose requirements
   get harder in the safer direction (a mass limit for a task that thickens the walls) breaks it.
3. **An attempt shows why it was not admissible.** `attempts[].reason` is a sentence; the verdicts per requirement carry `why_text`, confidence and scope. `UNDETERMINED` is not a weak `MEETS`: it has its own look (the engine did not
   judge it, and it is never proposed). A `failed` attempt (a solve that did not complete, a definition that did not evaluate) is "not judged", never "failed".
4. **"No solution" has three meanings and the summary says which.** `reason: NO_ADMISSIBLE_POINT` after two evaluations is a **deduction** from the declared assumption (the safest point of the range fails), not a scan; `NOT_DETERMINABLE` means the engine
   could not judge what it needed (*not* evidence that none exists); `BUDGET_EXHAUSTED` / `TIME_EXHAUSTED` are limits of the run.
5. **Who ran it.** `run.engine` is `local` ("the deterministic engine of the core: no model, no network") or `external` with the identity the client **declared** (`client_declared: true`: label it *declared by the client, not verified*;
   the core computed every verdict itself).
6. **A run is stale when the model or a requirement changed after it** (`stale: true` + `stale_reason`); `proposal.can_accept` is then false. Edit it back and the run is valid again. Never show a stale run as a current verdict.
7. **Accept is one undoable step and the task keeps saying ACCEPTED after the undo.** Show `proposal.in_baseline` ("accepted, later undone" when false on an ACCEPTED task). **Reject keeps the variant** (archived): offer "delete the
   variant" as a separate action (`variant.delete`).
8. **The proposal is a variant** (`Proposal: <task>`), never applied to the baseline; the Phase 24B screens (`variant.compare`, `requirement.evaluate {variant}`) already show it. A proposal that changes nothing has no variant (`proposal.variant`
   is null, `in_baseline` true): say "nothing to change".
9. **Never reformat a number.** Quantities come as `{value, display, number, unit, significant}` ([DISPLAY_FORMATTING.md](DISPLAY_FORMATTING.md)).
10. **A task is run once.** `INVALID_TASK_STATE` is the refusal of an event the state does not allow (a finished task is never reopened; a started task cannot be edited). "Run again" is `task.clone`.

## Using the engine from the window

The window owns the live editor, so it can run a task itself, without a host:

```c
LabTaskRunnerOptions options = {.parallel = 3};             // workers of one point (the load cases side by side), 1..4; the default evaluator runs the verification ladders as jobs
LabTaskRunner *runner = NULL;
LabResult r = lab_task_runner_start(editor, task, &options, &runner);     // freezes the task, records the start; refuses with the reason (a transaction is open, the journal or the project is full, a reference is gone...)
...                                                          // every frame, never blocking:
LabTaskProgress p = lab_task_runner_step(runner);            // p.evaluating, p.evaluations, p.attempts, p.at (the grid point), p.seconds, p.done
...
lab_task_runner_cancel(runner);                              // cooperative: the evaluation in progress is dropped, the attempts recorded are kept
lab_task_runner_destroy(runner);                             // before the editor is destroyed or another project is opened: it cancels what runs
```

A run started through the API (`task.run`) is stepped by `lab_agent_tick`; the window needs nothing to see it. Only one of the two may run a given task. The journal is read with `lab_task_run(editor, task)`,
`lab_task_attempt(editor, task, index)`, `lab_task_state`. Everything the window needs is in `include/lab/task.h` and `include/lab/task_engine.h`.

## REQUIRED change of the window: "unsaved" must include the journal

**Done in Phase UI-3** (the window compares `lab_editor_content_serial`; `LabApp.saved_serial` replaced `saved_revision`; the file `agent_editor.c` named below is now `agent_host.c`): see [UI3_REPORT.md](UI3_REPORT.md). The text below is what was asked.

The journal (runs and attempts) belongs to the **editor** and **does not change the revision**: that is what keeps drafts valid and the undo stack clean. It is persisted only when the project is saved, so the window must treat it as unsaved
content. Wherever the window compared the revision to decide whether the project is **dirty** it must compare `lab_editor_content_serial(editor)` (the revision plus the writes of the journal) instead. The places found in the sources of this phase
(not touched, per the instructions of the phase):

* `src/app/shell.c:45` and `:56` (the dirty mark of the title: `a->saved_revision` against `lab_project_revision`);
* `src/app/editor.c:21` and `:50` (the value stored at save and at open);
* `src/app/agent_editor.c:128` ("Save your changes before opening another project") and `:142`;
* `src/app/agent_acceptance.c:42` and `src/app/structural_acceptance.c:106` (acceptance checks that compare the same two numbers).

Until then a run that ended and was not saved is lost, without a warning, when the project is closed. `lab_task_journal_serial` alone counts the writes of the journal; it never decreases while the editor lives.
Do **not** use the content serial where the window compares revisions to decide whether a *result* or a *simulation* is current (`dc_revision`, "Definition changed", "Frozen evidence"): those want the revision.

## Delegating a task

`task.set` (in a draft) / `lab_task_set` (C). A **variable** is the parameters it drives (the wall is `tw` and `tf`), the range, the **minimal significant step** (the grid is `lo + k * step`: a range that is not a whole number of steps is refused),
and `safer` (the direction in which the requirements are easier to meet: **required**, never defaulted: it is the person's statement). Every requirement that is not a mass must link its verification study: one solve is never a verdict, and such a
task is refused when it is set, with the reason. Suggested defaults for the form: the objective is the mass; the step is a few times the evidence band of the requirement (a buckling band of ±1.5 % is ±0.5 % of a wall: 0.02 mm on 1.4 mm);
the budget 24 evaluations; `max_seconds` 0. A task over three variables is a **local** optimum of the grid and says so.

```json
{
  "task": {
    "id": "23",
    "name": "Thinnest strip",
    "sense": "minimize",
    "objective": "mass",
    "engine": "local",
    "variables": [
      {
        "index": 0,
        "kind": "length",
        "parameters": [
          {
            "id": "4",
            "name": "t"
          }
        ],
        "lo": {
          "value": 0.0015,
          "display": "1.5 mm",
          "number": "1.5",
          "unit": "mm",
          "significant": 6
        },
        "hi": {
          "value": 0.004,
          "display": "4 mm",
          "number": "4",
          "unit": "mm",
          "significant": 6
        },
        "step": {
          "value": 5e-05,
          "display": "50 µm",
          "number": "50",
          "unit": "µm",
          "significant": 6
        },
        "points": 51,
        "safer": "up"
      }
    ],
    "requirements": [
      {
        "id": "18",
        "name": "Buckling factor at least 2"
      },
      {
        "id": "19",
        "name": "Mass at most 1 kg"
      }
    ],
    "budget": {
      "max_evaluations": 64,
      "max_seconds": 0
    }
  }
}
```


The review of a draft that creates a task (`draft.diff`) shows it like every other record:

```json
{
  "base_revision": "2",
  "changes": [
    {
      "operation": "CREATE",
      "record": "task",
      "id": "23",
      "old": null,
      "new": {
        "id": "23",
        "name": "Thinnest strip",
        "sense": "minimize",
        "objective": "mass",
        "engine": "local",
        "variables": [
          {
            "index": 0,
            "kind": "length",
            "parameters": [
              {
                "id": "4",
                "name": "t"
              }
            ],
            "lo": {
              "value": 0.0015,
              "display": "1.5 mm",
              "number": "1.5",
              "unit": "mm",
              "significant": 6
            },
            "hi": {
              "value": 0.004,
              "display": "4 mm",
              "number": "4",
              "unit": "mm",
              "significant": 6
            },
            "step": {
              "value": 5e-05,
              "display": "50 µm",
              "number": "50",
              "unit": "µm",
              "significant": 6
            },
            "points": 51,
            "safer": "up"
          }
        ],
        "requirements": [
          {
            "id": "18",
            "name": "Buckling factor at least 2"
          },
          {
            "id": "19",
            "name": "Mass at most 1 kg"
          }
        ],
        "budget": {
          "max_evaluations": 64,
          "max_seconds": 0
        }
      }
    }
  ],
  "total": 1,
  "next_offset": 1,
  "truncated": false,
  "experiments": 0
}
```


## "What did I delegate, and where is it?"

`task.list`:

```json
{
  "items": [
    {
      "id": "23",
      "name": "Thinnest strip",
      "state": "DRAFT",
      "engine": "local",
      "template_present": true
    },
    {
      "id": "24",
      "name": "Thinnest strip, external agent",
      "state": "DRAFT",
      "engine": "external",
      "template_present": true
    },
    {
      "id": "25",
      "name": "Strip nobody can make strong enough",
      "state": "DRAFT",
      "engine": "local",
      "template_present": true
    },
    {
      "id": "26",
      "name": "Strip with a limit at the factor of 2.5 mm",
      "state": "DRAFT",
      "engine": "local",
      "template_present": true
    }
  ],
  "total": 4,
  "next_offset": 0,
  "journal_serial": "0"
}
```


### A task in DRAFT

```json
{
  "id": "23",
  "name": "Thinnest strip",
  "state": "DRAFT",
  "engine": "local",
  "template_present": true,
  "definition": {
    "id": "23",
    "name": "Thinnest strip",
    "sense": "minimize",
    "objective": "mass",
    "engine": "local",
    "variables": [
      {
        "index": 0,
        "kind": "length",
        "parameters": [
          {
            "id": "4",
            "name": "t"
          }
        ],
        "lo": {
          "value": 0.0015,
          "display": "1.5 mm",
          "number": "1.5",
          "unit": "mm",
          "significant": 6
        },
        "hi": {
          "value": 0.004,
          "display": "4 mm",
          "number": "4",
          "unit": "mm",
          "significant": 6
        },
        "step": {
          "value": 5e-05,
          "display": "50 µm",
          "number": "50",
          "unit": "µm",
          "significant": 6
        },
        "points": 51,
        "safer": "up"
      }
    ],
    "requirements": [
      {
        "id": "18",
        "name": "Buckling factor at least 2"
      },
      {
        "id": "19",
        "name": "Mass at most 1 kg"
      }
    ],
    "budget": {
      "max_evaluations": 64,
      "max_seconds": 0
    }
  },
  "run": null,
  "progress": null,
  "journal_serial": "0"
}
```


### While it runs (the beam strip, three attempts in)

`task.inspect` returns the run so far (`run.attempts`, `run.evaluations` against `definition.budget.max_evaluations`) and `progress`; poll every 0.5 to 2 seconds (it is cheap and writes nothing). The state of a local run changes to
`PROPOSAL_READY`, `NO_SOLUTION` or `CANCELLED` by itself.

```json
{
  "id": "23",
  "name": "Thinnest strip",
  "state": "RUNNING",
  "engine": "local",
  "template_present": true,
  "attempts": 3,
  "evaluations": 2,
  "definition": {
    "id": "23",
    "name": "Thinnest strip",
    "sense": "minimize",
    "objective": "mass",
    "engine": "local",
    "variables": [
      {
        "index": 0,
        "kind": "length",
        "parameters": [
          {
            "id": "4",
            "name": "t"
          }
        ],
        "lo": {
          "value": 0.0015,
          "display": "1.5 mm",
          "number": "1.5",
          "unit": "mm",
          "significant": 6
        },
        "hi": {
          "value": 0.004,
          "display": "4 mm",
          "number": "4",
          "unit": "mm",
          "significant": 6
        },
        "step": {
          "value": 5e-05,
          "display": "50 µm",
          "number": "50",
          "unit": "µm",
          "significant": 6
        },
        "points": 51,
        "safer": "up"
      }
    ],
    "requirements": [
      {
        "id": "18",
        "name": "Buckling factor at least 2"
      },
      {
        "id": "19",
        "name": "Mass at most 1 kg"
      }
    ],
    "budget": {
      "max_evaluations": 64,
      "max_seconds": 0
    }
  },
  "run": {
    "state": "RUNNING",
    "engine": "local",
    "client": "local-deterministic-v1",
    "client_declared": false,
    "session_provider": "",
    "session_model": "",
    "identity_note": "the deterministic engine of the core: no model, no network",
    "evaluations": 2,
    "attempts": 3,
    "seconds": 0.0,
    "reason": "NONE",
    "search_end": "NONE",
    "monotone_violated": false,
    "stale": false,
    "stale_reason": "",
    "base_hash": "622397948210113039",
    "assumption": "The requirements are assumed not to get harder to meet as t increases",
    "summary": "",
    "note": "",
    "proposal": null,
    "definition": "(the frozen copy of `definition`, omitted here)"
  },
  "progress": {
    "evaluating": true,
    "at_baseline": false,
    "evaluations": 2,
    "attempts": 3,
    "seconds": 0.433
  },
  "journal_serial": "4"
}
```


### On the Box of the demo project, in progress (two attempts in; the task over the two tip-load cases)

```json
{
  "id": "98",
  "name": "Thinnest wall of the Box with a buckling factor of at least 3 in the two tip-load cases",
  "state": "RUNNING",
  "engine": "local",
  "template_present": true,
  "attempts": 2,
  "evaluations": 1,
  "definition": {
    "id": "98",
    "name": "Thinnest wall of the Box with a buckling factor of at least 3 in the two tip-load cases",
    "sense": "minimize",
    "objective": "mass",
    "engine": "local",
    "variables": [
      {
        "index": 0,
        "kind": "length",
        "parameters": [
          {
            "id": "12",
            "name": "tw"
          },
          {
            "id": "13",
            "name": "tf"
          }
        ],
        "lo": {
          "value": 0.001,
          "display": "1 mm",
          "number": "1",
          "unit": "mm",
          "significant": 6
        },
        "hi": {
          "value": 0.002,
          "display": "2 mm",
          "number": "2",
          "unit": "mm",
          "significant": 6
        },
        "step": {
          "value": 2e-05,
          "display": "20 µm",
          "number": "20",
          "unit": "µm",
          "significant": 6
        },
        "points": 51,
        "safer": "up"
      }
    ],
    "requirements": [
      {
        "id": "91",
        "name": "Buckling factor at least 3, lateral tip load"
      },
      {
        "id": "92",
        "name": "Buckling factor at least 3, vertical tip load"
      }
    ],
    "budget": {
      "max_evaluations": 24,
      "max_seconds": 0
    }
  },
  "run": {
    "state": "RUNNING",
    "engine": "local",
    "client": "local-deterministic-v1",
    "client_declared": false,
    "session_provider": "",
    "session_model": "",
    "identity_note": "the deterministic engine of the core: no model, no network",
    "evaluations": 1,
    "attempts": 2,
    "seconds": 0.0,
    "reason": "NONE",
    "search_end": "NONE",
    "monotone_violated": false,
    "stale": false,
    "stale_reason": "",
    "base_hash": "13966051834435425778",
    "assumption": "The requirements are assumed not to get harder to meet as tw, tf increases",
    "summary": "",
    "note": "",
    "proposal": null,
    "definition": "(the frozen copy of `definition`, omitted here)"
  },
  "progress": {
    "evaluating": true,
    "at_baseline": false,
    "evaluations": 1,
    "attempts": 2,
    "seconds": 1680.113
  },
  "journal_serial": "3"
}
```


## "What did it try, and why was each attempt discarded?"

`task.attempts {id, offset?, limit?}` (the first attempt of a local run is the **baseline**: the design as it stands). The listing below is the finished run on the strip; the attempts of the Box follow.

```json
{
  "items": [
    {
      "index": 0,
      "baseline": true,
      "admissible": false,
      "failed": false,
      "values": [
        {
          "value": 0.002,
          "display": "2 mm",
          "number": "2",
          "unit": "mm",
          "significant": 6
        }
      ],
      "grid": [
        10
      ],
      "objective": {
        "value": 0.314,
        "display": "314 g",
        "number": "314",
        "unit": "g",
        "significant": 6
      },
      "mass": {
        "value": 0.314,
        "display": "314 g",
        "number": "314",
        "unit": "g",
        "significant": 6
      },
      "reason": "discarded: Buckling factor at least 2 not met (even the optimistic end 1 violates the limit 2)",
      "results": [
        {
          "requirement": "18",
          "name": "Buckling factor at least 2",
          "quantity": "buckling_factor",
          "sense": "at_least",
          "verdict": "FAILS",
          "why": "NONE",
          "why_text": "even the optimistic end 1 violates the limit 2",
          "confidence": "CONVERGED",
          "value": {
            "value": 0.9999974422877516,
            "display": "1.000",
            "number": "1.000",
            "unit": "",
            "significant": 4
          },
          "limit": {
            "value": 2,
            "display": "2",
            "number": "2",
            "unit": "",
            "significant": 4
          },
          "margin": {
            "kind": "ratio",
            "value": {
              "value": 0.4999987211438758,
              "display": "0.5",
              "number": "0.5",
              "unit": "",
              "significant": 4
            },
            "low": {
              "value": 0.49999859933064994,
              "display": "0.5",
              "number": "0.5",
              "unit": "",
              "significant": 4
            }
          },
          "scope": {
            "verified": [
              {
                "code": "linear_stability",
                "text": "linear (eigenvalue) instability"
              },
              {
                "code": "perfect_geometry",
                "text": "perfect geometry"
              },
              {
                "code": "elastic_material",
                "text": "elastic material"
              },
              {
                "code": "discretization_bounded",
                "text": "discretization error bounded by a mesh refinement study"
              },
              {
                "code": "listed_load_cases",
                "text": "only the load cases listed in the requirement"
              }
            ],
            "not_verified": [
              {
                "code": "not_yield",
                "text": "yielding and plasticity"
              },
              {
                "code": "not_imperfections",
                "text": "geometric and load imperfections"
              },
              {
                "code": "not_collapse",
                "text": "post-buckling behaviour and collapse load"
              },
              {
                "code": "not_fatigue",
                "text": "fatigue"
              },
              {
                "code": "not_load_introduction",
                "text": "the zone where the load is introduced and the supports"
              },
              {
                "code": "not_other_load_cases",
                "text": "load cases that are not listed"
              },
              {
                "code": "not_model_form",
                "text": "model-form difference of the beam or shell idealization against the solid"
              }
            ]
          }
        },
        {
          "requirement": "19",
          "name": "Mass at most 1 kg",
          "quantity": "mass",
          "sense": "at_most",
          "verdict": "MEETS",
          "why": "NONE",
          "why_text": "the conservative end meets the limit",
          "confidence": "VERIFIED",
          "value": {
            "value": 0.314,
            "display": "314.000 g",
            "number": "314.000",
            "unit": "g",
            "significant": 6
          },
          "limit": {
            "value": 1,
            "display": "1 kg",
            "number": "1",
            "unit": "kg",
            "significant": 6
          },
          "margin": {
            "kind": "ratio",
            "value": {
              "value": 3.1847133757961785,
              "display": "3.185",
              "number": "3.185",
              "unit": "",
              "significant": 4
            },
            "low": {
              "value": 3.184713375477707,
              "display": "3.185",
              "number": "3.185",
              "unit": "",
              "significant": 4
            }
          },
          "scope": {
            "verified": [
              {
                "code": "mass_of_definition",
                "text": "mass from the evaluated solids and the declared density"
              }
            ],
            "not_verified": []
          }
        }
      ]
    },
    {
      "index": 1,
      "baseline": false,
      "admissible": false,
      "failed": false,
      "values": [
        {
          "value": 0.0015,
          "display": "1.5 mm",
          "number": "1.5",
          "unit": "mm",
          "significant": 6
        }
      ],
      "grid": [
        0
      ],
      "objective": {
        "value": 0.23550000000000001,
        "display": "235.5 g",
        "number": "235.5",
        "unit": "g",
        "significant": 6
      },
      "mass": {
        "value": 0.23550000000000001,
        "display": "235.5 g",
        "number": "235.5",
        "unit": "g",
        "significant": 6
      },
      "reason": "discarded: Buckling factor at least 2 not met (even the optimistic end 0.4219 violates the limit 2)",
      "results": [
        {
          "requirement": "18",
          "name": "Buckling factor at least 2",
          "quantity": "buckling_factor",
          "sense": "at_least",
          "verdict": "FAILS",
          "why": "NONE",
          "why_text": "even the optimistic end 0.4219 violates the limit 2",
          "confidence": "CONVERGED",
          "value": {
            "value": 0.4218743945331027,
            "display": "0.4219",
            "number": "0.4219",
            "unit": "",
            "significant": 4
          },
          "limit": {
            "value": 2,
            "display": "2",
            "number": "2",
            "unit": "",
            "significant": 4
          },
          "margin": {
            "kind": "ratio",
            "value": {
              "value": 0.21093719726655136,
              "display": "0.2109",
              "number": "0.2109",
              "unit": "",
              "significant": 4
            },
            "low": {
              "value": 0.21093714604902014,
              "display": "0.2109",
              "number": "0.2109",
              "unit": "",
              "significant": 4
            }
          },
          "scope": {
            "verified": [
              {
                "code": "linear_stability",
                "text": "linear (eigenvalue) instability"
              },
              {
                "code": "perfect_geometry",
                "text": "perfect geometry"
              },
              {
                "code": "elastic_material",
                "text": "elastic material"
              },
              {
                "code": "discretization_bounded",
                "text": "discretization error bounded by a mesh refinement study"
              },
              {
                "code": "listed_load_cases",
                "text": "only the load cases listed in the requirement"
              }
            ],
            "not_verified": [
              {
                "code": "not_yield",
                "text": "yielding and plasticity"
              },
              {
                "code": "not_imperfections",
                "text": "geometric and load imperfections"
              },
              {
                "code": "not_collapse",
                "text": "post-buckling behaviour and collapse load"
              },
              {
                "code": "not_fatigue",
                "text": "fatigue"
              },
              {
                "code": "not_load_introduction",
                "text": "the zone where the load is introduced and the supports"
              },
              {
                "code": "not_other_load_cases",
                "text": "load cases that are not listed"
              },
              {
                "code": "not_model_form",
                "text": "model-form difference of the beam or shell idealization against the solid"
              }
            ]
          }
        },
        {
          "requirement": "19",
          "name": "Mass at most 1 kg",
          "quantity": "mass",
          "sense": "at_most",
          "verdict": "MEETS",
          "why": "NONE",
          "why_text": "the conservative end meets the limit",
          "confidence": "VERIFIED",
          "value": {
            "value": 0.23550000000000001,
            "display": "235.500 g",
            "number": "235.500",
            "unit": "g",
            "significant": 6
          },
          "limit": {
            "value": 1,
            "display": "1 kg",
            "number": "1",
            "unit": "kg",
            "significant": 6
          },
          "margin": {
            "kind": "ratio",
            "value": {
              "value": 4.246284501061571,
              "display": "4.246",
              "number": "4.246",
              "unit": "",
              "significant": 4
            },
            "low": {
              "value": 4.246284500636943,
              "display": "4.246",
              "number": "4.246",
              "unit": "",
              "significant": 4
            }
          },
          "scope": {
            "verified": [
              {
                "code": "mass_of_definition",
                "text": "mass from the evaluated solids and the declared density"
              }
            ],
            "not_verified": []
          }
        }
      ]
    },
    {
      "index": 2,
      "baseline": false,
      "admissible": true,
      "failed": false,
      "values": [
        {
          "value": 0.004,
          "display": "4 mm",
          "number": "4",
          "unit": "mm",
          "significant": 6
        }
      ],
      "grid": [
        50
      ],
      "objective": {
        "value": 0.628,
        "display": "628 g",
        "number": "628",
        "unit": "g",
        "significant": 6
      },
      "mass": {
        "value": 0.628,
        "display": "628 g",
        "number": "628",
        "unit": "g",
        "significant": 6
      },
      "reason": "admissible: every one of the 2 requirements is met",
      "results": [
        {
          "requirement": "18",
          "name": "Buckling factor at least 2",
          "quantity": "buckling_factor",
          "sense": "at_least",
          "verdict": "MEETS",
          "why": "NONE",
          "why_text": "the conservative end 8 meets the limit 2",
          "confidence": "CONVERGED",
          "value": {
            "value": 7.999917959935958,
            "display": "8.000",
            "number": "8.000",
            "unit": "",
            "significant": 4
          },
          "limit": {
            "value": 2,
            "display": "2",
            "number": "2",
            "unit": "",
            "significant": 4
          },
          "margin": {
            "kind": "ratio",
            "value": {
              "value": 3.999958979967979,
              "display": "4",
              "number": "4",
              "unit": "",
              "significant": 4
            },
            "low": {
              "value": 3.999957983146534,
              "display": "4",
              "number": "4",
              "unit": "",
              "significant": 4
            }
          },
          "scope": {
            "verified": [
              {
                "code": "linear_stability",
                "text": "linear (eigenvalue) instability"
              },
              {
                "code": "perfect_geometry",
                "text": "perfect geometry"
              },
              {
                "code": "elastic_material",
                "text": "elastic material"
              },
              {
                "code": "discretization_bounded",
                "text": "discretization error bounded by a mesh refinement study"
              },
              {
                "code": "listed_load_cases",
                "text": "only the load cases listed in the requirement"
              }
            ],
            "not_verified": [
              {
                "code": "not_yield",
                "text": "yielding and plasticity"
              },
              {
                "code": "not_imperfections",
                "text": "geometric and load imperfections"
              },
              {
                "code": "not_collapse",
                "text": "post-buckling behaviour and collapse load"
              },
              {
                "code": "not_fatigue",
                "text": "fatigue"
              },
              {
                "code": "not_load_introduction",
                "text": "the zone where the load is introduced and the supports"
              },
              {
                "code": "not_other_load_cases",
                "text": "load cases that are not listed"
              },
              {
                "code": "not_model_form",
                "text": "model-form difference of the beam or shell idealization against the solid"
              }
            ]
          }
        },
        {
          "requirement": "19",
          "name": "Mass at most 1 kg",
          "quantity": "mass",
          "sense": "at_most",
          "verdict": "MEETS",
          "why": "NONE",
          "why_text": "the conservative end meets the limit",
          "confidence": "VERIFIED",
          "value": {
            "value": 0.628,
            "display": "628.000 g",
            "number": "628.000",
            "unit": "g",
            "significant": 6
          },
          "limit": {
            "value": 1,
            "display": "1 kg",
            "number": "1",
            "unit": "kg",
            "significant": 6
          },
          "margin": {
            "kind": "ratio",
            "value": {
              "value": 1.5923566878980893,
              "display": "1.592",
              "number": "1.592",
              "unit": "",
              "significant": 4
            },
            "low": {
              "value": 1.5923566877388535,
              "display": "1.592",
              "number": "1.592",
              "unit": "",
              "significant": 4
            }
          },
          "scope": {
            "verified": [
              {
                "code": "mass_of_definition",
                "text": "mass from the evaluated solids and the declared density"
              }
            ],
            "not_verified": []
          }
        }
      ]
    },
    "... 6 more attempts, the same shape"
  ],
  "total": 9,
  "next_offset": 0,
  "state": "PROPOSAL_READY"
}
```


On the Box of the demo project, the task over the two tip-load cases (two requirements per attempt, each a four-level study of 1.25 mm shells):

```json
{
  "items": [
    {
      "index": 0,
      "baseline": true,
      "admissible": false,
      "failed": false,
      "values": [
        {
          "value": 0.0014,
          "display": "1.4 mm",
          "number": "1.4",
          "unit": "mm",
          "significant": 6
        }
      ],
      "grid": [
        20
      ],
      "objective": {
        "value": 0.13910399999999998,
        "display": "139.104 g",
        "number": "139.104",
        "unit": "g",
        "significant": 6
      },
      "mass": {
        "value": 0.13910399999999998,
        "display": "139.104 g",
        "number": "139.104",
        "unit": "g",
        "significant": 6
      },
      "reason": "discarded: Buckling factor at least 3, lateral tip load not met (even the optimistic end 2.878 violates the limit 3)",
      "results": [
        {
          "requirement": "91",
          "name": "Buckling factor at least 3, lateral tip load",
          "quantity": "buckling_factor",
          "sense": "at_least",
          "verdict": "FAILS",
          "why": "NONE",
          "why_text": "even the optimistic end 2.878 violates the limit 3",
          "confidence": "CONVERGED",
          "value": {
            "value": 2.8349927638240717,
            "display": "2.8",
            "number": "2.8",
            "unit": "",
            "significant": 2
          },
          "limit": {
            "value": 3,
            "display": "3",
            "number": "3",
            "unit": "",
            "significant": 4
          },
          "margin": {
            "kind": "ratio",
            "value": {
              "value": 0.9449975879413572,
              "display": "0.945",
              "number": "0.945",
              "unit": "",
              "significant": 4
            },
            "low": {
              "value": 0.9305316586539433,
              "display": "0.9305",
              "number": "0.9305",
              "unit": "",
              "significant": 4
            }
          },
          "scope": {
            "verified": [
              {
                "code": "linear_stability",
                "text": "linear (eigenvalue) instability"
              },
              {
                "code": "perfect_geometry",
                "text": "perfect geometry"
              },
              {
                "code": "elastic_material",
                "text": "elastic material"
              },
              {
                "code": "discretization_bounded",
                "text": "discretization error bounded by a mesh refinement study"
              },
              {
                "code": "listed_load_cases",
                "text": "only the load cases listed in the requirement"
              }
            ],
            "not_verified": [
              {
                "code": "not_yield",
                "text": "yielding and plasticity"
              },
              {
                "code": "not_imperfections",
                "text": "geometric and load imperfections"
              },
              {
                "code": "not_collapse",
                "text": "post-buckling behaviour and collapse load"
              },
              {
                "code": "not_fatigue",
                "text": "fatigue"
              },
              {
                "code": "not_load_introduction",
                "text": "the zone where the load is introduced and the supports"
              },
              {
                "code": "not_other_load_cases",
                "text": "load cases that are not listed"
              },
              {
                "code": "not_model_form",
                "text": "model-form difference of the beam or shell idealization against the solid"
              }
            ]
          }
        },
        {
          "requirement": "92",
          "name": "Buckling factor at least 3, vertical tip load",
          "quantity": "buckling_factor",
          "sense": "at_least",
          "verdict": "MEETS",
          "why": "NONE",
          "why_text": "the conservative end 13.45 meets the limit 3",
          "confidence": "CONVERGED",
          "value": {
            "value": 13.997969941774025,
            "display": "14",
            "number": "14",
            "unit": "",
            "significant": 2
          },
          "limit": {
            "value": 3,
            "display": "3",
            "number": "3",
            "unit": "",
            "significant": 4
          },
          "margin": {
            "kind": "ratio",
            "value": {
              "value": 4.665989980591342,
              "display": "4.666",
              "number": "4.666",
              "unit": "",
              "significant": 4
            },
            "low": {
              "value": 4.482284077711552,
              "display": "4.482",
              "number": "4.482",
              "unit": "",
              "significant": 4
            }
          },
          "scope": {
            "verified": [
              {
                "code": "linear_stability",
                "text": "linear (eigenvalue) instability"
              },
              {
                "code": "perfect_geometry",
                "text": "perfect geometry"
              },
              {
                "code": "elastic_material",
                "text": "elastic material"
              },
              {
                "code": "discretization_bounded",
                "text": "discretization error bounded by a mesh refinement study"
              },
              {
                "code": "listed_load_cases",
                "text": "only the load cases listed in the requirement"
              }
            ],
            "not_verified": [
              {
                "code": "not_yield",
                "text": "yielding and plasticity"
              },
              {
                "code": "not_imperfections",
                "text": "geometric and load imperfections"
              },
              {
                "code": "not_collapse",
                "text": "post-buckling behaviour and collapse load"
              },
              {
                "code": "not_fatigue",
                "text": "fatigue"
              },
              {
                "code": "not_load_introduction",
                "text": "the zone where the load is introduced and the supports"
              },
              {
                "code": "not_other_load_cases",
                "text": "load cases that are not listed"
              },
              {
                "code": "not_model_form",
                "text": "model-form difference of the beam or shell idealization against the solid"
              }
            ]
          }
        }
      ]
    },
    "... 8 more attempts, the same shape"
  ],
  "total": 9,
  "next_offset": 0,
  "state": "PROPOSAL_READY"
}
```


### An undetermined point, with real evidence

A requirement whose limit equals the factor at 2.5 mm to the last digit makes that point `UNDETERMINED` (the evidence band straddles the limit): the engine does not call it admissible and goes round it.

```json
{
  "items": [
    {
      "index": 1,
      "baseline": false,
      "admissible": false,
      "failed": false,
      "values": [
        {
          "value": 0.0015,
          "display": "1.5 mm",
          "number": "1.5",
          "unit": "mm",
          "significant": 6
        }
      ],
      "grid": [
        0
      ],
      "objective": {
        "value": 0.23550000000000001,
        "display": "235.5 g",
        "number": "235.5",
        "unit": "g",
        "significant": 6
      },
      "mass": {
        "value": 0.23550000000000001,
        "display": "235.5 g",
        "number": "235.5",
        "unit": "g",
        "significant": 6
      },
      "reason": "discarded: Buckling factor at least the value at 2.5 mm not met (even the optimistic end 0.4219 violates the limit 1.953)",
      "results": [
        {
          "requirement": "20",
          "name": "Buckling factor at least the value at 2.5 mm",
          "quantity": "buckling_factor",
          "sense": "at_least",
          "verdict": "FAILS",
          "why": "NONE",
          "why_text": "even the optimistic end 0.4219 violates the limit 1.953",
          "confidence": "CONVERGED",
          "value": {
            "value": 0.4218743945331027,
            "display": "0.4219",
            "number": "0.4219",
            "unit": "",
            "significant": 4
          },
          "limit": {
            "value": 1.9531171856203489,
            "display": "1.953",
            "number": "1.953",
            "unit": "",
            "significant": 4
          },
          "margin": {
            "kind": "ratio",
            "value": {
              "value": 0.21600055421104034,
              "display": "0.216",
              "number": "0.216",
              "unit": "",
              "significant": 4
            },
            "low": {
              "value": 0.21600050176407853,
              "display": "0.216",
              "number": "0.216",
              "unit": "",
              "significant": 4
            }
          },
          "scope": {
            "verified": [
              {
                "code": "linear_stability",
                "text": "linear (eigenvalue) instability"
              },
              {
                "code": "perfect_geometry",
                "text": "perfect geometry"
              },
              {
                "code": "elastic_material",
                "text": "elastic material"
              },
              {
                "code": "discretization_bounded",
                "text": "discretization error bounded by a mesh refinement study"
              },
              {
                "code": "listed_load_cases",
                "text": "only the load cases listed in the requirement"
              }
            ],
            "not_verified": [
              {
                "code": "not_yield",
                "text": "yielding and plasticity"
              },
              {
                "code": "not_imperfections",
                "text": "geometric and load imperfections"
              },
              {
                "code": "not_collapse",
                "text": "post-buckling behaviour and collapse load"
              },
              {
                "code": "not_fatigue",
                "text": "fatigue"
              },
              {
                "code": "not_load_introduction",
                "text": "the zone where the load is introduced and the supports"
              },
              {
                "code": "not_other_load_cases",
                "text": "load cases that are not listed"
              },
              {
                "code": "not_model_form",
                "text": "model-form difference of the beam or shell idealization against the solid"
              }
            ]
          }
        }
      ]
    },
    {
      "index": 4,
      "baseline": false,
      "admissible": false,
      "failed": false,
      "values": [
        {
          "value": 0.0021000000000000003,
          "display": "2.1 mm",
          "number": "2.1",
          "unit": "mm",
          "significant": 6
        }
      ],
      "grid": [
        12
      ],
      "objective": {
        "value": 0.32970000000000005,
        "display": "329.7 g",
        "number": "329.7",
        "unit": "g",
        "significant": 6
      },
      "mass": {
        "value": 0.32970000000000005,
        "display": "329.7 g",
        "number": "329.7",
        "unit": "g",
        "significant": 6
      },
      "reason": "discarded: Buckling factor at least the value at 2.5 mm not met (even the optimistic end 1.158 violates the limit 1.953)",
      "results": [
        {
          "requirement": "20",
          "name": "Buckling factor at least the value at 2.5 mm",
          "quantity": "buckling_factor",
          "sense": "at_least",
          "verdict": "FAILS",
          "why": "NONE",
          "why_text": "even the optimistic end 1.158 violates the limit 1.953",
          "confidence": "CONVERGED",
          "value": {
            "value": 1.157621734691368,
            "display": "1.158",
            "number": "1.158",
            "unit": "",
            "significant": 4
          },
          "limit": {
            "value": 1.9531171856203489,
            "display": "1.953",
            "number": "1.953",
            "unit": "",
            "significant": 4
          },
          "margin": {
            "kind": "ratio",
            "value": {
              "value": 0.5927046995511865,
              "display": "0.5927",
              "number": "0.5927",
              "unit": "",
              "significant": 4
            },
            "low": {
              "value": 0.5927045550497246,
              "display": "0.5927",
              "number": "0.5927",
              "unit": "",
              "significant": 4
            }
          },
          "scope": {
            "verified": [
              {
                "code": "linear_stability",
                "text": "linear (eigenvalue) instability"
              },
              {
                "code": "perfect_geometry",
                "text": "perfect geometry"
              },
              {
                "code": "elastic_material",
                "text": "elastic material"
              },
              {
                "code": "discretization_bounded",
                "text": "discretization error bounded by a mesh refinement study"
              },
              {
                "code": "listed_load_cases",
                "text": "only the load cases listed in the requirement"
              }
            ],
            "not_verified": [
              {
                "code": "not_yield",
                "text": "yielding and plasticity"
              },
              {
                "code": "not_imperfections",
                "text": "geometric and load imperfections"
              },
              {
                "code": "not_collapse",
                "text": "post-buckling behaviour and collapse load"
              },
              {
                "code": "not_fatigue",
                "text": "fatigue"
              },
              {
                "code": "not_load_introduction",
                "text": "the zone where the load is introduced and the supports"
              },
              {
                "code": "not_other_load_cases",
                "text": "load cases that are not listed"
              },
              {
                "code": "not_model_form",
                "text": "model-form difference of the beam or shell idealization against the solid"
              }
            ]
          }
        }
      ]
    },
    {
      "index": 5,
      "baseline": false,
      "admissible": false,
      "failed": false,
      "values": [
        {
          "value": 0.0024000000000000002,
          "display": "2.4 mm",
          "number": "2.4",
          "unit": "mm",
          "significant": 6
        }
      ],
      "grid": [
        18
      ],
      "objective": {
        "value": 0.37679999999999997,
        "display": "376.8 g",
        "number": "376.8",
        "unit": "g",
        "significant": 6
      },
      "mass": {
        "value": 0.37679999999999997,
        "display": "376.8 g",
        "number": "376.8",
        "unit": "g",
        "significant": 6
      },
      "reason": "discarded: Buckling factor at least the value at 2.5 mm not met (even the optimistic end 1.728 violates the limit 1.953)",
      "results": [
        {
          "requirement": "20",
          "name": "Buckling factor at least the value at 2.5 mm",
          "quantity": "buckling_factor",
          "sense": "at_least",
          "verdict": "FAILS",
          "why": "NONE",
          "why_text": "even the optimistic end 1.728 violates the limit 1.953",
          "confidence": "CONVERGED",
          "value": {
            "value": 1.7279936294304121,
            "display": "1.728",
            "number": "1.728",
            "unit": "",
            "significant": 4
          },
          "limit": {
            "value": 1.9531171856203489,
            "display": "1.953",
            "number": "1.953",
            "unit": "",
            "significant": 4
          },
          "margin": {
            "kind": "ratio",
            "value": {
              "value": 0.884736278064937,
              "display": "0.8847",
              "number": "0.8847",
              "unit": "",
              "significant": 4
            },
            "low": {
              "value": 0.8847360617640271,
              "display": "0.8847",
              "number": "0.8847",
              "unit": "",
              "significant": 4
            }
          },
          "scope": {
            "verified": [
              {
                "code": "linear_stability",
                "text": "linear (eigenvalue) instability"
              },
              {
                "code": "perfect_geometry",
                "text": "perfect geometry"
              },
              {
                "code": "elastic_material",
                "text": "elastic material"
              },
              {
                "code": "discretization_bounded",
                "text": "discretization error bounded by a mesh refinement study"
              },
              {
                "code": "listed_load_cases",
                "text": "only the load cases listed in the requirement"
              }
            ],
            "not_verified": [
              {
                "code": "not_yield",
                "text": "yielding and plasticity"
              },
              {
                "code": "not_imperfections",
                "text": "geometric and load imperfections"
              },
              {
                "code": "not_collapse",
                "text": "post-buckling behaviour and collapse load"
              },
              {
                "code": "not_fatigue",
                "text": "fatigue"
              },
              {
                "code": "not_load_introduction",
                "text": "the zone where the load is introduced and the supports"
              },
              {
                "code": "not_other_load_cases",
                "text": "load cases that are not listed"
              },
              {
                "code": "not_model_form",
                "text": "model-form difference of the beam or shell idealization against the solid"
              }
            ]
          }
        }
      ]
    },
    {
      "index": 6,
      "baseline": false,
      "admissible": false,
      "failed": false,
      "values": [
        {
          "value": 0.00245,
          "display": "2.45 mm",
          "number": "2.45",
          "unit": "mm",
          "significant": 6
        }
      ],
      "grid": [
        19
      ],
      "objective": {
        "value": 0.38465000000000005,
        "display": "384.65 g",
        "number": "384.65",
        "unit": "g",
        "significant": 6
      },
      "mass": {
        "value": 0.38465000000000005,
        "display": "384.65 g",
        "number": "384.65",
        "unit": "g",
        "significant": 6
      },
      "reason": "discarded: Buckling factor at least the value at 2.5 mm not met (even the optimistic end 1.838 violates the limit 1.953)",
      "results": [
        {
          "requirement": "20",
          "name": "Buckling factor at least the value at 2.5 mm",
          "quantity": "buckling_factor",
          "sense": "at_least",
          "verdict": "FAILS",
          "why": "NONE",
          "why_text": "even the optimistic end 1.838 violates the limit 1.953",
          "confidence": "CONVERGED",
          "value": {
            "value": 1.8382585620139875,
            "display": "1.838",
            "number": "1.838",
            "unit": "",
            "significant": 4
          },
          "limit": {
            "value": 1.9531171856203489,
            "display": "1.953",
            "number": "1.953",
            "unit": "",
            "significant": 4
          },
          "margin": {
            "kind": "ratio",
            "value": {
              "value": 0.9411921494255451,
              "display": "0.9412",
              "number": "0.9412",
              "unit": "",
              "significant": 4
            },
            "low": {
              "value": 0.9411919192591546,
              "display": "0.9412",
              "number": "0.9412",
              "unit": "",
              "significant": 4
            }
          },
          "scope": {
            "verified": [
              {
                "code": "linear_stability",
                "text": "linear (eigenvalue) instability"
              },
              {
                "code": "perfect_geometry",
                "text": "perfect geometry"
              },
              {
                "code": "elastic_material",
                "text": "elastic material"
              },
              {
                "code": "discretization_bounded",
                "text": "discretization error bounded by a mesh refinement study"
              },
              {
                "code": "listed_load_cases",
                "text": "only the load cases listed in the requirement"
              }
            ],
            "not_verified": [
              {
                "code": "not_yield",
                "text": "yielding and plasticity"
              },
              {
                "code": "not_imperfections",
                "text": "geometric and load imperfections"
              },
              {
                "code": "not_collapse",
                "text": "post-buckling behaviour and collapse load"
              },
              {
                "code": "not_fatigue",
                "text": "fatigue"
              },
              {
                "code": "not_load_introduction",
                "text": "the zone where the load is introduced and the supports"
              },
              {
                "code": "not_other_load_cases",
                "text": "load cases that are not listed"
              },
              {
                "code": "not_model_form",
                "text": "model-form difference of the beam or shell idealization against the solid"
              }
            ]
          }
        }
      ]
    },
    {
      "index": 7,
      "baseline": false,
      "admissible": false,
      "failed": false,
      "values": [
        {
          "value": 0.0025,
          "display": "2.5 mm",
          "number": "2.5",
          "unit": "mm",
          "significant": 6
        }
      ],
      "grid": [
        20
      ],
      "objective": {
        "value": 0.3925,
        "display": "392.5 g",
        "number": "392.5",
        "unit": "g",
        "significant": 6
      },
      "mass": {
        "value": 0.3925,
        "display": "392.5 g",
        "number": "392.5",
        "unit": "g",
        "significant": 6
      },
      "reason": "undetermined: Buckling factor at least the value at 2.5 mm cannot be judged (the conservative end 1.953 violates the limit 1.953 while the optimistic end 1.953 meets it)",
      "results": [
        {
          "requirement": "20",
          "name": "Buckling factor at least the value at 2.5 mm",
          "quantity": "buckling_factor",
          "sense": "at_least",
          "verdict": "UNDETERMINED",
          "why": "BAND_STRADDLES",
          "why_text": "the conservative end 1.953 violates the limit 1.953 while the optimistic end 1.953 meets it",
          "confidence": "CONVERGED",
          "value": {
            "value": 1.9531171856203489,
            "display": "1.953",
            "number": "1.953",
            "unit": "",
            "significant": 4
          },
          "limit": {
            "value": 1.9531171856203489,
            "display": "1.953",
            "number": "1.953",
            "unit": "",
            "significant": 4
          },
          "margin": {
            "kind": "ratio",
            "value": {
              "value": 1,
              "display": "1",
              "number": "1",
              "unit": "",
              "significant": 4
            },
            "low": {
              "value": 0.9999997553250531,
              "display": "1",
              "number": "1",
              "unit": "",
              "significant": 4
            }
          },
          "scope": {
            "verified": [
              {
                "code": "linear_stability",
                "text": "linear (eigenvalue) instability"
              },
              {
                "code": "perfect_geometry",
                "text": "perfect geometry"
              },
              {
                "code": "elastic_material",
                "text": "elastic material"
              },
              {
                "code": "discretization_bounded",
                "text": "discretization error bounded by a mesh refinement study"
              },
              {
                "code": "listed_load_cases",
                "text": "only the load cases listed in the requirement"
              }
            ],
            "not_verified": [
              {
                "code": "not_yield",
                "text": "yielding and plasticity"
              },
              {
                "code": "not_imperfections",
                "text": "geometric and load imperfections"
              },
              {
                "code": "not_collapse",
                "text": "post-buckling behaviour and collapse load"
              },
              {
                "code": "not_fatigue",
                "text": "fatigue"
              },
              {
                "code": "not_load_introduction",
                "text": "the zone where the load is introduced and the supports"
              },
              {
                "code": "not_other_load_cases",
                "text": "load cases that are not listed"
              },
              {
                "code": "not_model_form",
                "text": "model-form difference of the beam or shell idealization against the solid"
              }
            ]
          }
        }
      ]
    }
  ],
  "total": 8,
  "next_offset": 0,
  "state": "PROPOSAL_READY"
}
```


## "What does it propose, and can I trust it?"

The finished run of the demo project over the two tip-load cases (the proposal is saved as a variant, waiting for a decision):

```json
{
  "id": "98",
  "name": "Thinnest wall of the Box with a buckling factor of at least 3 in the two tip-load cases",
  "state": "PROPOSAL_READY",
  "engine": "local",
  "template_present": true,
  "attempts": 9,
  "evaluations": 8,
  "definition": {
    "id": "98",
    "name": "Thinnest wall of the Box with a buckling factor of at least 3 in the two tip-load cases",
    "sense": "minimize",
    "objective": "mass",
    "engine": "local",
    "variables": [
      {
        "index": 0,
        "kind": "length",
        "parameters": [
          {
            "id": "12",
            "name": "tw"
          },
          {
            "id": "13",
            "name": "tf"
          }
        ],
        "lo": {
          "value": 0.001,
          "display": "1 mm",
          "number": "1",
          "unit": "mm",
          "significant": 6
        },
        "hi": {
          "value": 0.002,
          "display": "2 mm",
          "number": "2",
          "unit": "mm",
          "significant": 6
        },
        "step": {
          "value": 2e-05,
          "display": "20 µm",
          "number": "20",
          "unit": "µm",
          "significant": 6
        },
        "points": 51,
        "safer": "up"
      }
    ],
    "requirements": [
      {
        "id": "91",
        "name": "Buckling factor at least 3, lateral tip load"
      },
      {
        "id": "92",
        "name": "Buckling factor at least 3, vertical tip load"
      }
    ],
    "budget": {
      "max_evaluations": 24,
      "max_seconds": 0
    }
  },
  "run": {
    "state": "PROPOSAL_READY",
    "engine": "local",
    "client": "local-deterministic-v1",
    "client_declared": false,
    "session_provider": "",
    "session_model": "",
    "identity_note": "the deterministic engine of the core: no model, no network",
    "evaluations": 8,
    "attempts": 9,
    "seconds": 6872.469915,
    "reason": "SEARCH_COMPLETE",
    "search_end": "BRACKETED",
    "monotone_violated": false,
    "stale": false,
    "stale_reason": "",
    "base_hash": "13966051834435425778",
    "assumption": "The requirements are assumed not to get harder to meet as tw, tf increases",
    "summary": "tw, tf 1.4 mm → 1.44 mm. Buckling factor at least 3, lateral tip load: 2.8 → 3.1 (margin ×1.026, CONVERGED); Buckling factor at least 3, vertical tip load: 14 → 15 (margin ×5.064, CONVERGED); mass +2.7 %; meets all 2 requirements judged (lowest confidence CONVERGED). Scope verified: linear (eigenvalue) instability; perfect geometry; elastic material; discretization error bounded by a mesh refinement study; only the load cases listed in the requirement. NOT verified: yielding and plasticity; geometric and load imperfections; post-buckling behaviour and collapse load; fatigue and 3 more. Best point of the grid found by bisection (8 evaluations of 51 points). The neighbouring point (1.42 mm) was evaluated and does not qualify: Buckling factor at least 3, lateral tip load not met (even the optimistic end 3 violates the limit 3). Assumes the requirements do not get harder to meet when tw, tf increase.",
    "note": "proposal saved as a project variant",
    "proposal": {
      "attempt": 8,
      "variant": {
        "id": "99",
        "exists": true
      },
      "values": [
        {
          "value": 0.00144,
          "display": "1.44 mm",
          "number": "1.44",
          "unit": "mm",
          "significant": 6
        }
      ],
      "in_baseline": false,
      "stale": false,
      "stale_reason": "",
      "can_accept": true,
      "changes": [
        {
          "parameter": "12",
          "name": "tw",
          "current": {
            "value": 0.0014,
            "display": "1.4 mm",
            "number": "1.4",
            "unit": "mm",
            "significant": 6
          },
          "proposed": {
            "value": 0.00144,
            "display": "1.44 mm",
            "number": "1.44",
            "unit": "mm",
            "significant": 6
          },
          "expression": "1.44 mm"
        },
        {
          "parameter": "13",
          "name": "tf",
          "current": {
            "value": 0.0014,
            "display": "1.4 mm",
            "number": "1.4",
            "unit": "mm",
            "significant": 6
          },
          "proposed": {
            "value": 0.00144,
            "display": "1.44 mm",
            "number": "1.44",
            "unit": "mm",
            "significant": 6
          },
          "expression": "1.44 mm"
        }
      ],
      "evidence": {
        "index": 8,
        "admissible": true,
        "reason": "admissible: every one of the 2 requirements is met",
        "results": "(2 results, as in `task.attempts` below)"
      }
    },
    "definition": "(the frozen copy of `definition`, omitted here)"
  },
  "progress": null,
  "journal_serial": "11"
}
```


`task.proposal {id}` is the part the decision screen needs:

```json
{
  "state": "PROPOSAL_READY",
  "summary": "tw, tf 1.4 mm → 1.44 mm. Buckling factor at least 3, lateral tip load: 2.8 → 3.1 (margin ×1.026, CONVERGED); Buckling factor at least 3, vertical tip load: 14 → 15 (margin ×5.064, CONVERGED); mass +2.7 %; meets all 2 requirements judged (lowest confidence CONVERGED). Scope verified: linear (eigenvalue) instability; perfect geometry; elastic material; discretization error bounded by a mesh refinement study; only the load cases listed in the requirement. NOT verified: yielding and plasticity; geometric and load imperfections; post-buckling behaviour and collapse load; fatigue and 3 more. Best point of the grid found by bisection (8 evaluations of 51 points). The neighbouring point (1.42 mm) was evaluated and does not qualify: Buckling factor at least 3, lateral tip load not met (even the optimistic end 3 violates the limit 3). Assumes the requirements do not get harder to meet when tw, tf increase.",
  "proposal": {
    "attempt": 8,
    "variant": {
      "id": "99",
      "exists": true
    },
    "values": [
      {
        "value": 0.00144,
        "display": "1.44 mm",
        "number": "1.44",
        "unit": "mm",
        "significant": 6
      }
    ],
    "in_baseline": false,
    "stale": false,
    "stale_reason": "",
    "can_accept": true,
    "changes": [
      {
        "parameter": "12",
        "name": "tw",
        "current": {
          "value": 0.0014,
          "display": "1.4 mm",
          "number": "1.4",
          "unit": "mm",
          "significant": 6
        },
        "proposed": {
          "value": 0.00144,
          "display": "1.44 mm",
          "number": "1.44",
          "unit": "mm",
          "significant": 6
        },
        "expression": "1.44 mm"
      },
      {
        "parameter": "13",
        "name": "tf",
        "current": {
          "value": 0.0014,
          "display": "1.4 mm",
          "number": "1.4",
          "unit": "mm",
          "significant": 6
        },
        "proposed": {
          "value": 0.00144,
          "display": "1.44 mm",
          "number": "1.44",
          "unit": "mm",
          "significant": 6
        },
        "expression": "1.44 mm"
      }
    ],
    "evidence": {
      "index": 8,
      "admissible": true,
      "reason": "admissible: every one of the 2 requirements is met",
      "results": "(2 results with their verdict, confidence and scope, as in `task.attempts`)"
    }
  }
}
```


### Accept, and the undo

`task.accept` is one undoable step (the strip):

```json
{
  "state": "ACCEPTED",
  "proposal_variant_kept": false,
  "note": "the proposal was promoted to the baseline in one undoable step (project.undo reverts the model; the task keeps saying ACCEPTED); the former baseline stays as a variant"
}
```


```json
{
  "id": "23",
  "name": "Thinnest strip",
  "state": "ACCEPTED",
  "engine": "local",
  "template_present": true,
  "attempts": 9,
  "evaluations": 8,
  "definition": {
    "id": "23",
    "name": "Thinnest strip",
    "sense": "minimize",
    "objective": "mass",
    "engine": "local",
    "variables": [
      {
        "index": 0,
        "kind": "length",
        "parameters": [
          {
            "id": "4",
            "name": "t"
          }
        ],
        "lo": {
          "value": 0.0015,
          "display": "1.5 mm",
          "number": "1.5",
          "unit": "mm",
          "significant": 6
        },
        "hi": {
          "value": 0.004,
          "display": "4 mm",
          "number": "4",
          "unit": "mm",
          "significant": 6
        },
        "step": {
          "value": 5e-05,
          "display": "50 µm",
          "number": "50",
          "unit": "µm",
          "significant": 6
        },
        "points": 51,
        "safer": "up"
      }
    ],
    "requirements": [
      {
        "id": "18",
        "name": "Buckling factor at least 2"
      },
      {
        "id": "19",
        "name": "Mass at most 1 kg"
      }
    ],
    "budget": {
      "max_evaluations": 64,
      "max_seconds": 0
    }
  },
  "run": {
    "state": "ACCEPTED",
    "engine": "local",
    "client": "local-deterministic-v1",
    "client_declared": false,
    "session_provider": "",
    "session_model": "",
    "identity_note": "the deterministic engine of the core: no model, no network",
    "evaluations": 8,
    "attempts": 9,
    "seconds": 1.237685,
    "reason": "SEARCH_COMPLETE",
    "search_end": "BRACKETED",
    "monotone_violated": false,
    "stale": true,
    "stale_reason": "the model changed since the run started: its results describe another definition",
    "base_hash": "622397948210113039",
    "assumption": "The requirements are assumed not to get harder to meet as t increases",
    "summary": "t 2 mm → 2.55 mm. Buckling factor at least 2: 1.000 → 2.073 (margin ×1.036, CONVERGED); Mass at most 1 kg: 314.000 g → 400.350 g (margin ×2.498, VERIFIED); mass +27.5 %; meets all 2 requirements judged (lowest confidence CONVERGED). Scope verified: linear (eigenvalue) instability; perfect geometry; elastic material; mass from the evaluated solids and the declared density; discretization error bounded by a mesh refinement study; only the load cases listed in the requirement. NOT verified: yielding and plasticity; geometric and load imperfections; post-buckling behaviour and collapse load; fatigue and 3 more. Best point of the grid found by bisection (8 evaluations of 51 points). The neighbouring point (2.5 mm) was evaluated and does not qualify: Buckling factor at least 2 not met (even the optimistic end 1.953 violates the limit 2). Assumes the requirements do not get harder to meet when t increases.",
    "note": "proposal saved as a project variant",
    "proposal": {
      "attempt": 6,
      "variant": {
        "id": "27",
        "exists": false
      },
      "values": [
        {
          "value": 0.00255,
          "display": "2.55 mm",
          "number": "2.55",
          "unit": "mm",
          "significant": 6
        }
      ],
      "in_baseline": true,
      "stale": true,
      "stale_reason": "the model changed since the run started: its results describe another definition",
      "can_accept": false,
      "changes": [
        {
          "parameter": "4",
          "name": "t",
          "current": {
            "value": 0.0025499999999999997,
            "display": "2.55 mm",
            "number": "2.55",
            "unit": "mm",
            "significant": 6
          },
          "proposed": {
            "value": 0.00255,
            "display": "2.55 mm",
            "number": "2.55",
            "unit": "mm",
            "significant": 6
          },
          "expression": "2.55 mm"
        }
      ],
      "evidence": {
        "index": 6,
        "admissible": true,
        "reason": "admissible: every one of the 2 requirements is met",
        "results": "(2 results, as in `task.attempts` below)"
      }
    },
    "definition": "(the frozen copy of `definition`, omitted here)"
  },
  "progress": null,
  "journal_serial": "12"
}
```


After `project.undo` the task still says `ACCEPTED` and `proposal.in_baseline` is false (the API test checks it).

## A task the evidence cannot judge: "UNDETERMINED" is never admissible

The task over **every** load case of the Box, as the person first asked for it, ends without a proposal and says why. In the axial compression case the critical mode is at the load introduction: the verification does not identify
it (`LOAD_ZONE_MODE`, `MODE_CORRELATION_UNCERTAIN`), so that requirement is `UNDETERMINED` at `INDICATIVE` confidence at every thickness, whatever the factor (28 at 1.4 mm, 66 at 2.0 mm). The core does not call a point admissible on a
verdict it cannot give, and it does not claim there is no solution: the run is `NO_SOLUTION` with the reason `NOT_DETERMINABLE` and the words "this is NOT evidence that no solution exists".

```json
{
  "id": "97",
  "name": "Thinnest wall of the Box with a buckling factor of at least 3 in every load case",
  "state": "NO_SOLUTION",
  "engine": "local",
  "template_present": true,
  "attempts": 3,
  "evaluations": 2,
  "definition": {
    "id": "97",
    "name": "Thinnest wall of the Box with a buckling factor of at least 3 in every load case",
    "sense": "minimize",
    "objective": "mass",
    "engine": "local",
    "variables": [
      {
        "index": 0,
        "kind": "length",
        "parameters": [
          {
            "id": "12",
            "name": "tw"
          },
          {
            "id": "13",
            "name": "tf"
          }
        ],
        "lo": {
          "value": 0.001,
          "display": "1 mm",
          "number": "1",
          "unit": "mm",
          "significant": 6
        },
        "hi": {
          "value": 0.002,
          "display": "2 mm",
          "number": "2",
          "unit": "mm",
          "significant": 6
        },
        "step": {
          "value": 2e-05,
          "display": "20 µm",
          "number": "20",
          "unit": "µm",
          "significant": 6
        },
        "points": 51,
        "safer": "up"
      }
    ],
    "requirements": [
      {
        "id": "91",
        "name": "Buckling factor at least 3, lateral tip load"
      },
      {
        "id": "92",
        "name": "Buckling factor at least 3, vertical tip load"
      },
      {
        "id": "93",
        "name": "Buckling factor at least 3, axial compression"
      }
    ],
    "budget": {
      "max_evaluations": 24,
      "max_seconds": 0
    }
  },
  "run": {
    "state": "NO_SOLUTION",
    "engine": "local",
    "client": "local-deterministic-v1",
    "client_declared": false,
    "session_provider": "",
    "session_model": "",
    "identity_note": "the deterministic engine of the core: no model, no network",
    "evaluations": 2,
    "attempts": 3,
    "seconds": 3422.590442,
    "reason": "NOT_DETERMINABLE",
    "search_end": "NONE",
    "monotone_violated": false,
    "stale": false,
    "stale_reason": "",
    "base_hash": "13966051834435425778",
    "assumption": "The requirements are assumed not to get harder to meet as tw, tf increases",
    "summary": "No admissible point was found in 2 evaluations of 51 grid points. The engine could not judge the points it needed (evidence insufficient or a solve failed): this is NOT evidence that no solution exists. Last point: undetermined: Buckling factor at least 3, axial compression cannot be judged (the critical mode is not identified (MODE_CORRELATION_UNCERTAIN): a convergence band of the wrong mo)",
    "note": "no admissible point",
    "proposal": null,
    "definition": "(the frozen copy of `definition`, omitted here)"
  },
  "progress": null,
  "journal_serial": "5"
}
```


```json
{
  "items": [
    {
      "index": 2,
      "baseline": false,
      "admissible": false,
      "failed": false,
      "values": [
        {
          "value": 0.002,
          "display": "2 mm",
          "number": "2",
          "unit": "mm",
          "significant": 6
        }
      ],
      "grid": [
        50
      ],
      "objective": {
        "value": 0.19548000000000007,
        "display": "195.48 g",
        "number": "195.48",
        "unit": "g",
        "significant": 6
      },
      "mass": {
        "value": 0.19548000000000007,
        "display": "195.48 g",
        "number": "195.48",
        "unit": "g",
        "significant": 6
      },
      "reason": "undetermined: Buckling factor at least 3, axial compression cannot be judged (the critical mode is not identified (MODE_CORRELATION_UNCERTAIN): a convergence band of the wrong mo)",
      "results": [
        {
          "requirement": "91",
          "name": "Buckling factor at least 3, lateral tip load",
          "quantity": "buckling_factor",
          "sense": "at_least",
          "verdict": "MEETS",
          "why": "NONE",
          "why_text": "the conservative end 7.802 meets the limit 3",
          "confidence": "CONVERGED",
          "value": {
            "value": 7.925596849152582,
            "display": "7.9",
            "number": "7.9",
            "unit": "",
            "significant": 2
          },
          "limit": {
            "value": 3,
            "display": "3",
            "number": "3",
            "unit": "",
            "significant": 4
          },
          "margin": {
            "kind": "ratio",
            "value": {
              "value": 2.641865616384194,
              "display": "2.642",
              "number": "2.642",
              "unit": "",
              "significant": 4
            },
            "low": {
              "value": 2.600504931718767,
              "display": "2.601",
              "number": "2.601",
              "unit": "",
              "significant": 4
            }
          },
          "scope": {
            "verified": [
              {
                "code": "linear_stability",
                "text": "linear (eigenvalue) instability"
              },
              {
                "code": "perfect_geometry",
                "text": "perfect geometry"
              },
              {
                "code": "elastic_material",
                "text": "elastic material"
              },
              {
                "code": "discretization_bounded",
                "text": "discretization error bounded by a mesh refinement study"
              },
              {
                "code": "listed_load_cases",
                "text": "only the load cases listed in the requirement"
              }
            ],
            "not_verified": [
              {
                "code": "not_yield",
                "text": "yielding and plasticity"
              },
              {
                "code": "not_imperfections",
                "text": "geometric and load imperfections"
              },
              {
                "code": "not_collapse",
                "text": "post-buckling behaviour and collapse load"
              },
              {
                "code": "not_fatigue",
                "text": "fatigue"
              },
              {
                "code": "not_load_introduction",
                "text": "the zone where the load is introduced and the supports"
              },
              {
                "code": "not_other_load_cases",
                "text": "load cases that are not listed"
              },
              {
                "code": "not_model_form",
                "text": "model-form difference of the beam or shell idealization against the solid"
              }
            ]
          }
        },
        {
          "requirement": "92",
          "name": "Buckling factor at least 3, vertical tip load",
          "quantity": "buckling_factor",
          "sense": "at_least",
          "verdict": "MEETS",
          "why": "NONE",
          "why_text": "the conservative end 37.25 meets the limit 3",
          "confidence": "CONVERGED",
          "value": {
            "value": 38.84066265472406,
            "display": "39",
            "number": "39",
            "unit": "",
            "significant": 2
          },
          "limit": {
            "value": 3,
            "display": "3",
            "number": "3",
            "unit": "",
            "significant": 4
          },
          "margin": {
            "kind": "ratio",
            "value": {
              "value": 12.946887551574688,
              "display": "12.95",
              "number": "12.95",
              "unit": "",
              "significant": 4
            },
            "low": {
              "value": 12.418028674622905,
              "display": "12.42",
              "number": "12.42",
              "unit": "",
              "significant": 4
            }
          },
          "scope": {
            "verified": [
              {
                "code": "linear_stability",
                "text": "linear (eigenvalue) instability"
              },
              {
                "code": "perfect_geometry",
                "text": "perfect geometry"
              },
              {
                "code": "elastic_material",
                "text": "elastic material"
              },
              {
                "code": "discretization_bounded",
                "text": "discretization error bounded by a mesh refinement study"
              },
              {
                "code": "listed_load_cases",
                "text": "only the load cases listed in the requirement"
              }
            ],
            "not_verified": [
              {
                "code": "not_yield",
                "text": "yielding and plasticity"
              },
              {
                "code": "not_imperfections",
                "text": "geometric and load imperfections"
              },
              {
                "code": "not_collapse",
                "text": "post-buckling behaviour and collapse load"
              },
              {
                "code": "not_fatigue",
                "text": "fatigue"
              },
              {
                "code": "not_load_introduction",
                "text": "the zone where the load is introduced and the supports"
              },
              {
                "code": "not_other_load_cases",
                "text": "load cases that are not listed"
              },
              {
                "code": "not_model_form",
                "text": "model-form difference of the beam or shell idealization against the solid"
              }
            ]
          }
        },
        {
          "requirement": "93",
          "name": "Buckling factor at least 3, axial compression",
          "quantity": "buckling_factor",
          "sense": "at_least",
          "verdict": "UNDETERMINED",
          "why": "STATUS_NOT_ACCEPTED",
          "why_text": "the critical mode is not identified (MODE_CORRELATION_UNCERTAIN): a convergence band of the wrong mode is not evidence",
          "confidence": "INDICATIVE",
          "value": {
            "value": 65.95544127068979,
            "display": "65.96",
            "number": "65.96",
            "unit": "",
            "significant": 4
          },
          "limit": {
            "value": 3,
            "display": "3",
            "number": "3",
            "unit": "",
            "significant": 4
          },
          "margin": {
            "kind": "ratio",
            "value": {
              "value": 21.98514709022993,
              "display": "21.99",
              "number": "21.99",
              "unit": "",
              "significant": 4
            },
            "low": {
              "value": 21.98514709022993,
              "display": "21.99",
              "number": "21.99",
              "unit": "",
              "significant": 4
            }
          },
          "scope": {
            "verified": [
              {
                "code": "linear_stability",
                "text": "linear (eigenvalue) instability"
              },
              {
                "code": "perfect_geometry",
                "text": "perfect geometry"
              },
              {
                "code": "elastic_material",
                "text": "elastic material"
              },
              {
                "code": "listed_load_cases",
                "text": "only the load cases listed in the requirement"
              }
            ],
            "not_verified": [
              {
                "code": "not_yield",
                "text": "yielding and plasticity"
              },
              {
                "code": "not_imperfections",
                "text": "geometric and load imperfections"
              },
              {
                "code": "not_collapse",
                "text": "post-buckling behaviour and collapse load"
              },
              {
                "code": "not_fatigue",
                "text": "fatigue"
              },
              {
                "code": "not_load_introduction",
                "text": "the zone where the load is introduced and the supports"
              },
              {
                "code": "not_other_load_cases",
                "text": "load cases that are not listed"
              },
              {
                "code": "not_model_form",
                "text": "model-form difference of the beam or shell idealization against the solid"
              },
              {
                "code": "not_discretization_error",
                "text": "the numerical (discretization) error: no refinement study bounds it"
              }
            ]
          }
        }
      ]
    }
  ],
  "total": 3,
  "next_offset": 0,
  "state": "NO_SOLUTION"
}
```


## No solution

On the Box: a lateral buckling factor of at least 30 (the factor at 2 mm walls is about 8): two evaluations and a deduction, said as such.

```json
{
  "id": "98",
  "name": "Box wall with a lateral buckling factor of at least 30",
  "state": "NO_SOLUTION",
  "engine": "local",
  "template_present": true,
  "attempts": 3,
  "evaluations": 2,
  "definition": {
    "id": "98",
    "name": "Box wall with a lateral buckling factor of at least 30",
    "sense": "minimize",
    "objective": "mass",
    "engine": "local",
    "variables": [
      {
        "index": 0,
        "kind": "length",
        "parameters": [
          {
            "id": "12",
            "name": "tw"
          },
          {
            "id": "13",
            "name": "tf"
          }
        ],
        "lo": {
          "value": 0.001,
          "display": "1 mm",
          "number": "1",
          "unit": "mm",
          "significant": 6
        },
        "hi": {
          "value": 0.002,
          "display": "2 mm",
          "number": "2",
          "unit": "mm",
          "significant": 6
        },
        "step": {
          "value": 2e-05,
          "display": "20 µm",
          "number": "20",
          "unit": "µm",
          "significant": 6
        },
        "points": 51,
        "safer": "up"
      }
    ],
    "requirements": [
      {
        "id": "97",
        "name": "Buckling factor at least 30, lateral tip load"
      }
    ],
    "budget": {
      "max_evaluations": 8,
      "max_seconds": 0
    }
  },
  "run": {
    "state": "NO_SOLUTION",
    "engine": "local",
    "client": "local-deterministic-v1",
    "client_declared": false,
    "session_provider": "",
    "session_model": "",
    "identity_note": "the deterministic engine of the core: no model, no network",
    "evaluations": 2,
    "attempts": 3,
    "seconds": 1693.718949,
    "reason": "NO_ADMISSIBLE_POINT",
    "search_end": "NONE",
    "monotone_violated": false,
    "stale": false,
    "stale_reason": "",
    "base_hash": "13966051834435425778",
    "assumption": "The requirements are assumed not to get harder to meet as tw, tf increases",
    "summary": "No admissible point was found in 2 evaluations of 51 grid points. The safest point of the range was judged and does not meet the requirements; under the declared assumption that nothing in the range is safer, there is no solution. That is a deduction from the assumption, not an evaluation of every point. Last point: discarded: Buckling factor at least 30, lateral tip load not met (even the optimistic end 8.05 violates the limit 30)",
    "note": "no admissible point",
    "proposal": null,
    "definition": "(the frozen copy of `definition`, omitted here)"
  },
  "progress": null,
  "journal_serial": "5"
}
```


## The bridge: an external agent

The scripted agent of `tests/test_task_agent.py` (plain Python, no model) solves the strip task only through the API and lands on the same point as the local engine, with the same attempts. The calls, in order, with real responses:

1. **Claim.** The declared identity is recorded (unverified); the project and the requirements are frozen for the run; the response says how to continue.

```json
{
  "task": "24",
  "state": "RUNNING",
  "client": "scripted-bisection-agent 1.0",
  "how": "solve the verification studies of each point in your own session (draft or variant), then task.attempt.record {id, client, index}: the core judges against the requirements frozen now; propose with task.propose; end with task.finish",
  "variables": [
    {
      "index": 0,
      "kind": "length",
      "parameters": [
        {
          "id": "4",
          "name": "t"
        }
      ],
      "lo": {
        "value": 0.0015,
        "display": "1.5 mm",
        "number": "1.5",
        "unit": "mm",
        "significant": 6
      },
      "hi": {
        "value": 0.004,
        "display": "4 mm",
        "number": "4",
        "unit": "mm",
        "significant": 6
      },
      "step": {
        "value": 5e-05,
        "display": "50 µm",
        "number": "50",
        "unit": "µm",
        "significant": 6
      },
      "points": 51,
      "safer": "up"
    }
  ],
  "max_evaluations": 64,
  "max_seconds": 0,
  "identity_note": "declared by the client; it coordinates, it does not authenticate"
}
```

2. **Point.** For each point the agent wants to try it asks for the expressions to set and the definition hash that the results of its session must carry (a result of any other definition is never used):

```json
{
  "index": [
    30
  ],
  "values": [
    {
      "value": 0.003,
      "display": "3 mm",
      "number": "3",
      "unit": "mm",
      "significant": 6
    }
  ],
  "overrides": [
    {
      "parameter": "4",
      "name": "t",
      "expression": "3 mm"
    }
  ],
  "definition_hash": "9879278331370757678",
  "note": "set exactly these expressions (parameter.set in a draft, or a variant): the results of a session count for this point only when its definition is byte for byte this one"
}
```

3. The agent sets those expressions in its own draft (`parameter.set`) and solves the study in its own session (`verification.study.run`); a session admits eight experiments (two four-level studies), so it opens a new session after two points.

4. **Record.** The **core** judges the point against the requirements frozen at the claim, on the results of this session for exactly that definition; the client supplies results, never a verdict (and `session.inspect` shows `base_revision == live_revision` after every call: the journal never makes the agent's draft stale):

```json
{
  "attempt": {
    "index": 0,
    "baseline": false,
    "admissible": true,
    "failed": false,
    "values": [
      {
        "value": 0.003,
        "display": "3 mm",
        "number": "3",
        "unit": "mm",
        "significant": 6
      }
    ],
    "grid": [
      30
    ],
    "objective": {
      "value": 0.47100000000000003,
      "display": "471 g",
      "number": "471",
      "unit": "g",
      "significant": 6
    },
    "mass": {
      "value": 0.47100000000000003,
      "display": "471 g",
      "number": "471",
      "unit": "g",
      "significant": 6
    },
    "reason": "admissible: every one of the 2 requirements is met",
    "results": [
      {
        "requirement": "18",
        "name": "Buckling factor at least 2",
        "quantity": "buckling_factor",
        "sense": "at_least",
        "verdict": "MEETS",
        "why": "NONE",
        "why_text": "the conservative end 3.375 meets the limit 2",
        "confidence": "CONVERGED",
        "value": {
          "value": 3.3749805433917404,
          "display": "3.375",
          "number": "3.375",
          "unit": "",
          "significant": 4
        },
        "limit": {
          "value": 2,
          "display": "2",
          "number": "2",
          "unit": "",
          "significant": 4
        },
        "margin": {
          "kind": "ratio",
          "value": {
            "value": 1.6874902716958702,
            "display": "1.687",
            "number": "1.687",
            "unit": "",
            "significant": 4
          },
          "low": {
            "value": 1.6874898566876362,
            "display": "1.687",
            "number": "1.687",
            "unit": "",
            "significant": 4
          }
        },
        "scope": {
          "verified": [
            {
              "code": "linear_stability",
              "text": "linear (eigenvalue) instability"
            },
            {
              "code": "perfect_geometry",
              "text": "perfect geometry"
            },
            {
              "code": "elastic_material",
              "text": "elastic material"
            },
            {
              "code": "discretization_bounded",
              "text": "discretization error bounded by a mesh refinement study"
            },
            {
              "code": "listed_load_cases",
              "text": "only the load cases listed in the requirement"
            }
          ],
          "not_verified": [
            {
              "code": "not_yield",
              "text": "yielding and plasticity"
            },
            {
              "code": "not_imperfections",
              "text": "geometric and load imperfections"
            },
            {
              "code": "not_collapse",
              "text": "post-buckling behaviour and collapse load"
            },
            {
              "code": "not_fatigue",
              "text": "fatigue"
            },
            {
              "code": "not_load_introduction",
              "text": "the zone where the load is introduced and the supports"
            },
            {
              "code": "not_other_load_cases",
              "text": "load cases that are not listed"
            },
            {
              "code": "not_model_form",
              "text": "model-form difference of the beam or shell idealization against the solid"
            }
          ]
        }
      },
      {
        "requirement": "19",
        "name": "Mass at most 1 kg",
        "quantity": "mass",
        "sense": "at_most",
        "verdict": "MEETS",
        "why": "NONE",
        "why_text": "the conservative end meets the limit",
        "confidence": "VERIFIED",
        "value": {
          "value": 0.47100000000000003,
          "display": "471.000 g",
          "number": "471.000",
          "unit": "g",
          "significant": 6
        },
        "limit": {
          "value": 1,
          "display": "1 kg",
          "number": "1",
          "unit": "kg",
          "significant": 6
        },
        "margin": {
          "kind": "ratio",
          "value": {
            "value": 2.1231422505307855,
            "display": "2.123",
            "number": "2.123",
            "unit": "",
            "significant": 4
          },
          "low": {
            "value": 2.1231422503184714,
            "display": "2.123",
            "number": "2.123",
            "unit": "",
            "significant": 4
          }
        },
        "scope": {
          "verified": [
            {
              "code": "mass_of_definition",
              "text": "mass from the evaluated solids and the declared density"
            }
          ],
          "not_verified": []
        }
      }
    ]
  },
  "definition_hash": "9879278331370757678",
  "note": "judged by the core against the requirements frozen at the claim, on the results of your session for exactly this definition"
}
```

5. **Propose.** The agent saves its answer with `draft.save_as_variant` (Phase 24B), commits the draft (the draft adds the variant, the baseline is untouched; the person can review it as any draft) and proposes it; the core requires the variant to be exactly the task's variables at the values of a recorded **admissible** attempt (or `task.propose {attempt}` lets the core create the variant itself):

```json
{
  "state": "PROPOSAL_READY",
  "summary": "t 3 mm. Buckling factor at least 2: 3.375 (margin ×1.687, CONVERGED); Mass at most 1 kg: 471.000 g (margin ×2.123, VERIFIED); meets all 2 requirements judged (lowest confidence CONVERGED). Scope verified: linear (eigenvalue) instability; perfect geometry; elastic material; mass from the evaluated solids and the declared density; discretization error bounded by a mesh refinement study; only the load cases listed in the requirement. NOT verified: yielding and plasticity; geometric and load imperfections; post-buckling behaviour and collapse load; fatigue and 3 more. Proposed by the client scripted-bisection-agent 1.0 after 1 evaluation; the core computed every verdict itself from the results of the client's session. The search method is the client's own.",
  "proposal": {
    "attempt": 0,
    "variant": {
      "id": "29",
      "exists": true
    },
    "values": [
      {
        "value": 0.003,
        "display": "3 mm",
        "number": "3",
        "unit": "mm",
        "significant": 6
      }
    ],
    "in_baseline": false,
    "stale": false,
    "stale_reason": "",
    "can_accept": true,
    "changes": [
      {
        "parameter": "4",
        "name": "t",
        "current": {
          "value": 0.0025499999999999997,
          "display": "2.55 mm",
          "number": "2.55",
          "unit": "mm",
          "significant": 6
        },
        "proposed": {
          "value": 0.003,
          "display": "3 mm",
          "number": "3",
          "unit": "mm",
          "significant": 6
        },
        "expression": "3 mm"
      }
    ],
    "evidence": {
      "index": 0,
      "baseline": false,
      "admissible": true,
      "failed": false,
      "values": [
        {
          "value": 0.003,
          "display": "3 mm",
          "number": "3",
          "unit": "mm",
          "significant": 6
        }
      ],
      "grid": [
        30
      ],
      "objective": {
        "value": 0.47100000000000003,
        "display": "471 g",
        "number": "471",
        "unit": "g",
        "significant": 6
      },
      "mass": {
        "value": 0.47100000000000003,
        "display": "471 g",
        "number": "471",
        "unit": "g",
        "significant": 6
      },
      "reason": "admissible: every one of the 2 requirements is met",
      "results": [
        {
          "requirement": "18",
          "name": "Buckling factor at least 2",
          "quantity": "buckling_factor",
          "sense": "at_least",
          "verdict": "MEETS",
          "why": "NONE",
          "why_text": "the conservative end 3.375 meets the limit 2",
          "confidence": "CONVERGED",
          "value": {
            "value": 3.3749805433917404,
            "display": "3.375",
            "number": "3.375",
            "unit": "",
            "significant": 4
          },
          "limit": {
            "value": 2,
            "display": "2",
            "number": "2",
            "unit": "",
            "significant": 4
          },
          "margin": {
            "kind": "ratio",
            "value": {
              "value": 1.6874902716958702,
              "display": "1.687",
              "number": "1.687",
              "unit": "",
              "significant": 4
            },
            "low": {
              "value": 1.6874898566876362,
              "display": "1.687",
              "number": "1.687",
              "unit": "",
              "significant": 4
            }
          },
          "scope": {
            "verified": [
              {
                "code": "linear_stability",
                "text": "linear (eigenvalue) instability"
              },
              {
                "code": "perfect_geometry",
                "text": "perfect geometry"
              },
              {
                "code": "elastic_material",
                "text": "elastic material"
              },
              {
                "code": "discretization_bounded",
                "text": "discretization error bounded by a mesh refinement study"
              },
              {
                "code": "listed_load_cases",
                "text": "only the load cases listed in the requirement"
              }
            ],
            "not_verified": [
              {
                "code": "not_yield",
                "text": "yielding and plasticity"
              },
              {
                "code": "not_imperfections",
                "text": "geometric and load imperfections"
              },
              {
                "code": "not_collapse",
                "text": "post-buckling behaviour and collapse load"
              },
              {
                "code": "not_fatigue",
                "text": "fatigue"
              },
              {
                "code": "not_load_introduction",
                "text": "the zone where the load is introduced and the supports"
              },
              {
                "code": "not_other_load_cases",
                "text": "load cases that are not listed"
              },
              {
                "code": "not_model_form",
                "text": "model-form difference of the beam or shell idealization against the solid"
              }
            ]
          }
        },
        {
          "requirement": "19",
          "name": "Mass at most 1 kg",
          "quantity": "mass",
          "sense": "at_most",
          "verdict": "MEETS",
          "why": "NONE",
          "why_text": "the conservative end meets the limit",
          "confidence": "VERIFIED",
          "value": {
            "value": 0.47100000000000003,
            "display": "471.000 g",
            "number": "471.000",
            "unit": "g",
            "significant": 6
          },
          "limit": {
            "value": 1,
            "display": "1 kg",
            "number": "1",
            "unit": "kg",
            "significant": 6
          },
          "margin": {
            "kind": "ratio",
            "value": {
              "value": 2.1231422505307855,
              "display": "2.123",
              "number": "2.123",
              "unit": "",
              "significant": 4
            },
            "low": {
              "value": 2.1231422503184714,
              "display": "2.123",
              "number": "2.123",
              "unit": "",
              "significant": 4
            }
          },
          "scope": {
            "verified": [
              {
                "code": "mass_of_definition",
                "text": "mass from the evaluated solids and the declared density"
              }
            ],
            "not_verified": []
          }
        }
      ]
    }
  }
}
```

6. **The run as the window sees it** (`engine: external`, the identity labelled as declared):

```json
{
  "id": "24",
  "name": "Thinnest strip, external agent",
  "state": "PROPOSAL_READY",
  "engine": "external",
  "template_present": true,
  "attempts": 1,
  "evaluations": 1,
  "definition": {
    "id": "24",
    "name": "Thinnest strip, external agent",
    "sense": "minimize",
    "objective": "mass",
    "engine": "external",
    "variables": [
      {
        "index": 0,
        "kind": "length",
        "parameters": [
          {
            "id": "4",
            "name": "t"
          }
        ],
        "lo": {
          "value": 0.0015,
          "display": "1.5 mm",
          "number": "1.5",
          "unit": "mm",
          "significant": 6
        },
        "hi": {
          "value": 0.004,
          "display": "4 mm",
          "number": "4",
          "unit": "mm",
          "significant": 6
        },
        "step": {
          "value": 5e-05,
          "display": "50 µm",
          "number": "50",
          "unit": "µm",
          "significant": 6
        },
        "points": 51,
        "safer": "up"
      }
    ],
    "requirements": [
      {
        "id": "18",
        "name": "Buckling factor at least 2"
      },
      {
        "id": "19",
        "name": "Mass at most 1 kg"
      }
    ],
    "budget": {
      "max_evaluations": 64,
      "max_seconds": 0
    }
  },
  "run": {
    "state": "PROPOSAL_READY",
    "engine": "external",
    "client": "scripted-bisection-agent 1.0",
    "client_declared": true,
    "session_provider": "external",
    "session_model": "",
    "identity_note": "declared by the client and not verified; every verdict was computed by the core",
    "evaluations": 1,
    "attempts": 1,
    "seconds": 0.0,
    "reason": "SEARCH_COMPLETE",
    "search_end": "NONE",
    "monotone_violated": false,
    "stale": false,
    "stale_reason": "",
    "base_hash": "5623891959403336215",
    "assumption": "The requirements are assumed not to get harder to meet as t increases",
    "summary": "t 3 mm. Buckling factor at least 2: 3.375 (margin ×1.687, CONVERGED); Mass at most 1 kg: 471.000 g (margin ×2.123, VERIFIED); meets all 2 requirements judged (lowest confidence CONVERGED). Scope verified: linear (eigenvalue) instability; perfect geometry; elastic material; mass from the evaluated solids and the declared density; discretization error bounded by a mesh refinement study; only the load cases listed in the requirement. NOT verified: yielding and plasticity; geometric and load imperfections; post-buckling behaviour and collapse load; fatigue and 3 more. Proposed by the client scripted-bisection-agent 1.0 after 1 evaluation; the core computed every verdict itself from the results of the client's session. The search method is the client's own.",
    "note": "",
    "proposal": {
      "attempt": 0,
      "variant": {
        "id": "29",
        "exists": true
      },
      "values": [
        {
          "value": 0.003,
          "display": "3 mm",
          "number": "3",
          "unit": "mm",
          "significant": 6
        }
      ],
      "in_baseline": false,
      "stale": false,
      "stale_reason": "",
      "can_accept": true,
      "changes": [
        {
          "parameter": "4",
          "name": "t",
          "current": {
            "value": 0.0025499999999999997,
            "display": "2.55 mm",
            "number": "2.55",
            "unit": "mm",
            "significant": 6
          },
          "proposed": {
            "value": 0.003,
            "display": "3 mm",
            "number": "3",
            "unit": "mm",
            "significant": 6
          },
          "expression": "3 mm"
        }
      ],
      "evidence": {
        "index": 0,
        "admissible": true,
        "reason": "admissible: every one of the 2 requirements is met",
        "results": "(2 results, as in `task.attempts` below)"
      }
    },
    "definition": "(the frozen copy of `definition`, omitted here)"
  },
  "progress": null,
  "journal_serial": "3"
}
```

Closing without a proposal is `task.finish {outcome: "no_solution" | "closed"}`; a client that disappears leaves a run that ends by its own budget (the best admissible attempt is proposed, or there is no solution).

## Errors

```json
{
  "not_a_whole_number_of_steps": {
    "tool": "task.set",
    "arguments": {
      "name": "Thinnest strip",
      "sense": "minimize",
      "objective": "mass",
      "engine": "local",
      "max_evaluations": 64,
      "variables": [
        {
          "parameters": [
            "4"
          ],
          "lo": "1.5 mm",
          "hi": "4.03 mm",
          "step": "0.05 mm",
          "safer": "up"
        }
      ],
      "requirements": [
        "18",
        "19"
      ]
    },
    "error": {
      "code": "INVALID_ARGUMENT",
      "message": "task \"Thinnest strip\": the range of a variable must hold a whole number of steps, 2 to 4096 grid points"
    }
  },
  "a_single_solve_is_never_a_verdict": {
    "tool": "task.set",
    "arguments": {
      "name": "Thinnest strip",
      "sense": "minimize",
      "objective": "mass",
      "engine": "local",
      "max_evaluations": 64,
      "variables": [
        {
          "parameters": [
            "4"
          ],
          "lo": "1.5 mm",
          "hi": "4 mm",
          "step": "0.05 mm",
          "safer": "up"
        }
      ],
      "requirements": [
        "21"
      ]
    },
    "error": {
      "code": "INVALID_ARGUMENT",
      "message": "requirement \"Buckling factor at least 2, one solve\" case 1 links no verification study: one solve is never a verdict, so no point could be judged admissible; link the study that carries its e"
    }
  },
  "a_task_for_an_external_agent_is_not_run_by_the_engine": {
    "tool": "task.run",
    "arguments": {
      "id": "24"
    },
    "error": {
      "code": "CONFLICT",
      "message": "this task is for an external agent: it is claimed, not run by the local engine"
    }
  },
  "nothing_to_accept_in_a_draft": {
    "tool": "task.accept",
    "arguments": {
      "id": "23"
    },
    "error": {
      "code": "INVALID_TASK_STATE",
      "message": "INVALID_TASK_STATE: accept is not allowed while the task is DRAFT"
    }
  },
  "a_task_that_has_run_cannot_be_edited": {
    "tool": "task.set",
    "arguments": {
      "id": "23",
      "name": "renamed"
    },
    "error": {
      "code": "INVALID_SESSION_STATE",
      "message": "INVALID_SESSION_STATE: edit refused, the session is APPLIED and finished; its outcome is final (open a new session for another candidate)"
    }
  },
  "accepting_twice": {
    "tool": "task.accept",
    "arguments": {
      "id": "23"
    },
    "error": {
      "code": "INVALID_TASK_STATE",
      "message": "INVALID_TASK_STATE: accept refused, the task is ACCEPTED and finished; its outcome is final (copy the task to run it again)"
    }
  },
  "nothing_to_judge_before_the_solve": {
    "tool": "task.attempt.record",
    "arguments": {
      "id": "24",
      "client": "scripted-bisection-agent 1.0",
      "index": [
        30
      ]
    },
    "error": {
      "code": "CONFLICT",
      "message": "nothing could be judged: the session holds no result for the definition of this point (model hash 9879278331370757678); solve the verification studies on it first"
    }
  },
  "a_point_twice": {
    "tool": "task.attempt.record",
    "arguments": {
      "id": "24",
      "client": "scripted-bisection-agent 1.0",
      "index": [
        30
      ]
    },
    "error": {
      "code": "CONFLICT",
      "message": "this point was already recorded as attempt 0"
    }
  },
  "another_client": {
    "tool": "task.attempt.record",
    "arguments": {
      "id": "24",
      "client": "somebody else",
      "index": [
        30
      ]
    },
    "error": {
      "code": "CONFLICT",
      "message": "the task is claimed by another client: repeat the identity declared at task.claim"
    }
  }
}
```


## The demo project

`examples/nonlinear-arc-length-demo.lab` (LAB 18, generated by `examples/nonlinear-arc-length-demo.py`; the two runs take about three hours) carries, besides what Phase 24B put on the Box 139.104 g, **two tasks and their runs by the deterministic
engine**, both "the thinnest wall of the Box with a buckling factor of at least 3" (tw and tf move together from 1.0 to 2.0 mm in steps of 0.02 mm, objective the mass, `safer: up`):



* **every load case**: state `NO_SOLUTION`, reason `NOT_DETERMINABLE`, 3 attempts (2 evaluations), 57 minutes. The summary the core wrote:

  > No admissible point was found in 2 evaluations of 51 grid points. The engine could not judge the points it needed (evidence insufficient or a solve failed): this is NOT evidence that no solution exists. Last point: undetermined: Buckling factor at least 3, axial compression cannot be judged (the critical mode is not identified (MODE_CORRELATION_UNCERTAIN): a convergence band of the wrong mo)

* **the two tip-load cases**: state `PROPOSAL_READY`, reason `SEARCH_COMPLETE`, 9 attempts (8 evaluations), 115 minutes. The summary the core wrote:

  > tw, tf 1.4 mm → 1.44 mm. Buckling factor at least 3, lateral tip load: 2.8 → 3.1 (margin ×1.026, CONVERGED); Buckling factor at least 3, vertical tip load: 14 → 15 (margin ×5.064, CONVERGED); mass +2.7 %; meets all 2 requirements judged (lowest confidence CONVERGED). Scope verified: linear (eigenvalue) instability; perfect geometry; elastic material; discretization error bounded by a mesh refinement study; only the load cases listed in the requirement. NOT verified: yielding and plasticity; geometric and load imperfections; post-buckling behaviour and collapse load; fatigue and 3 more. Best point of the grid found by bisection (8 evaluations of 51 points). The neighbouring point (1.42 mm) was evaluated and does not qualify: Buckling factor at least 3, lateral tip load not met (even the optimistic end 3 violates the limit 3). Assumes the requirements do not get harder to meet when tw, tf increase.


The first is the task as it was first asked ("in every load case"); it is in the project because it shows, with real evidence, what the Assistant must say when it **cannot** judge: the axial compression case of the Box is a control case whose critical mode sits at the load
introduction and is never identified (24B: "a cluster of two critical points 4 % apart"), so no point can be called admissible on it and the run does not pretend otherwise. The second asks for the cases that the project can verify (the two tip loads) and ends with a
proposal that is waiting for a decision: **the baseline is not touched, `task.accept` has not been called**, so the interface opens on a real, pending proposal (`task.proposal`), and `task.accept` / `task.reject` / `project.undo` can be exercised on it.
The earlier requirements, studies and variant of Phase 24B are unchanged.

## Limits you will meet

* A **local run is billed to the task budget**, not to the session; one local run per host; `parallel` 1 to 4. The three load cases of the Box are three jobs of 8 to 10 minutes each (four-level studies of 1.25 mm shells): one point takes
  about as long as the slowest case when `parallel` is 3, and a run takes about an hour.
* An **external agent** works with the session contract of 24A: two four-level studies per session, eight sessions per host, so about sixteen evaluations per host; it must repeat the identity it declared at `task.claim` (coordination, not authentication).
* Requirements are assumed **monotone** in the declared safer direction; the engine detects a contradiction between points it evaluated, not between points it did not. Two variables: exact under that assumption; three: local.
* The journal is bounded (64 runs, 2048 attempts); a run that would not fit is refused with the reason. A saved project always loads.
* A run saved while it was running is `CANCELLED` / `INTERRUPTED` after the project is reopened; the attempts are kept.
* The window of UI-1 and UI-2 does not show tasks, and does not yet treat the journal as unsaved content (above).
