# The idealization of a study: which one, why, and whether it is valid (Phase 24D)

A structural study models a member as a **solid** (a tetrahedral mesh of the part), a **beam** (a line mesh with a section) or a **shell** (flat walls). The choice changes the answer, and a verdict is only as
good as it. Before this phase the choice left no trace in the model: the window applied a rule when it built a question, and nothing in the project or in the verdict said "beam" or why.

## The rule (the core's, not the window's)

[include/lab/idealization.h](../include/lab/idealization.h), `lab_idealization_advice`:

| The member | Question | Idealization | Rule recorded |
|---|---|---|---|
| more than **8 times** longer than its largest cross-section dimension (length = the longest side of the bounding box, cross-section = the larger of the other two) | static, modal, nonlinear | beam | `slender` |
| a linear **buckling** question of a member | buckling | beam (an Euler problem; it says so when the member is stocky) | `buckling` |
| anything else | any | solid | `compact` |

The limit 8 is `LAB_IDEAL_SLENDER_RATIO`; the reason for it is the one of the window: a solid mesh fine enough for a 2 mm strip of a metre is not what a first answer needs, and the coarse one does not converge.
A shell is never chosen by the rule; it is chosen by the person who builds the study.

## What a study records

`LabStructuralStudy.idealization_rule` (`STRUCTURAL_STUDY`, the last field, LAB 19): 0 none recorded (a script, a legacy project, whoever wrote the study), 1 `user`, 2 `slender`, 3 `compact`, 4 `buckling`.
It is a **label**: it is not an input of any result and the dependency of a study ignores it ([RESULT_STORE.md](RESULT_STORE.md)), so stating a rule never makes a result stale.

**Override.** The idealization of any study can be changed through the API (`structural.study.set`, field `idealization`). A change of `idealization` that does not change `idealization_rule` is recorded as
`user`: a person's choice is never left looking like the rule's. A change that states a rule keeps it. The answer of `structural.study.set` carries the idealization the study has now and its warning.
`structural.idealization.assess {part, question}` says what the rule would choose for a Part and why, so that a client can compare before it overrides.

## Whether the choice is valid (a warning, never a refusal)

`lab_idealization_report` (tool `structural.study.assumptions`, field `idealization`, and the scope of every verdict of the study):

| Choice | Outside its range when | Warning |
|---|---|---|
| beam | the member is less than 8 times longer than its cross-section (below 3 it says the member is not a beam at all) | shear deformation and the local behaviour near supports and loads, which a beam cannot show, are not negligible: the result can differ from a solid or shell model by more than its discretization error |
| shell | the walls are more than 10 % of the smallest dimension of the section (`LAB_IDEAL_THIN_RATIO`) | through-thickness shear and the variation of the stress across the wall are not represented |
| solid | never outside its range; **advisory** when the member is slender | the rule would use a beam; a solid mesh fine enough for the thinnest dimension is very large and may not converge |

The numbers come from what the study states (a beam or a shell holds the length and the section, with the CAD parameters they refer to evaluated at the moment) or, for a solid, from the geometry.
A warning is repeated by every verdict of the study. The person may know better than the rule; the system makes sure they are told.

## In the verdict and in the assumptions

* **Scope of a verdict** (`LabScope`, requirement.h): the code `idealization` is in the *verified* list (after the load cases, so the title of the verdict, which names the first things covered, does not change), and
  `LabScope.idealization` holds the kind, the rule, the numbers, `in_range` and the sentence. In the API, `scope.idealization` has the same. `lab_scope_item_text(scope, verified, index)` is the sentence of an item
  *as it applies to this verdict*: for the idealization it is "Beam idealization, chosen by the rule: the member is more than 8 times longer than its cross-section. The member is 50 times longer than its
  cross-section (length 1000 mm, cross-section 20 mm)."; the interface prints this one, not `lab_scope_text`. The existing "model-form difference of the beam or shell idealization against the solid" stays in the *not verified* list.
* **Assumptions of a study** (`structural.study.assumptions {id}`): the rows a person reads before trusting a verdict, generated from the records: material, supports, loads, **idealization** (text and warning),
  mesh and solver, convergence evidence. No solve, no result.
