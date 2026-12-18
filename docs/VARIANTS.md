# Variants (Phase 24B)

A **variant** is a named alternative of the project, defined as *overrides of CAD parameter expressions against the baseline*. "Box 1.6 mm walls" is `tw = 1.6 mm`, `tf = 1.6 mm` and
nothing else: every other parameter follows the baseline, and so does everything that is not a parameter (geometry operations, studies, materials, loads, supports, mesh settings).
Only parameters vary. A topology change is not a variant; it is a different project or a draft.

The record is part of the project (LAB 17), edited through the Command Core (undo, redo, persistence, validation), and **does not enter the model hash**: adding, editing or deleting a variant never
makes a result stale.

## Model

`LabVariant` (`include/lab/requirement_types.h`): `id`, `name`, `note`, up to 16 overrides `{parameter ID, expression text}` (the dimensional expressions of
[PARAMETERS_AND_UNITS.md](PARAMETERS_AND_UNITS.md)), at most 32 variants per project.

* **Overrides are by parameter ID**, so renaming a parameter keeps the variant. Deleting a parameter a variant overrides is refused (`CONFLICT`, naming the variant).
* `lab_validate` checks the referential invariants only: the parameter exists, at most 16 overrides, unique names, expression length. Whether an expression **evaluates** is a property of the
  variant against the baseline of the moment: it is checked when the variant is set (materialized once) and reported as the computed state `invalid` by `variant.compare` and by the solve tools. It
  is never stored, and it never blocks an edit of the baseline.
* **Materialization** (`lab_variant_materialize`, `lab_project_with_overrides`) is one clone of the project with the override expressions written and the model re-evaluated once. It is the
  same function that the compare, the solve by variant and the promotion use.

## Results belong to a definition, not to a variant name

A result stores the hash of the definition it was computed on. A variant is a materialized definition with its own hash; the baseline is the variant with no overrides. A result is **stale** when the hash of the
definition the caller sees is not the hash the result carries, decided at the moment of reading (never "marked when it arrived"). Consequences:

* solving the baseline does not give a variant a result, and the other way round (`tests/test_requirement_agent.py` checks that the cell of a variant stays `missing` until it is solved);
* a variant whose materialized definition equals another one has the same hash and therefore the same results;
* editing the baseline changes the definition of every variant that does not override the edited parameter, so their results become stale too.

## API

| tool | what |
|---|---|
| `variant.set`, `variant.list`, `variant.inspect` | the record: `count`, `parameter[]`, `expression[]`, `name`, `note` |
| `variant.delete` | removes the variant (undoable) |
| `variant.compare` | **read-only**: baseline and variants side by side |
| `variant.promote` | the variant becomes the baseline; `keep_previous` (default true) keeps the old baseline as a variant |
| `draft.save_as_variant` | turns the parameter changes of the draft into a variant (below) |
| `structural.solve`, `verification.study.run`, `solve.start` | optional `variant`: the solve runs on the materialized variant |

`variant.compare` **never solves**. For each requirement and each variant it returns a cell with the verdict, value, margin and confidence from the results the session already holds for that
definition, plus the mass (exact, from the definition, with its change against the baseline) and the parameters that differ. A cell says what it is: `ok`, `missing` (no result for that
definition: solve it), `unavailable` (there is a result but no verdict can be given: stale, no source, ... with the reason code), or `invalid` (the expression does not evaluate against the baseline). Solving a variant is explicit and consumes the session's experiment budget like any other solve; the reason is that a
comparison that silently starts hours of computation is not a comparison.

### Promotion

`variant.promote` is **one command**: the baseline expressions take the variant's overrides and the variant is deleted; with `keep_previous` a new variant `Baseline r<revision>` holds the old expressions,
so that nothing is lost and the move can be reversed. The other variants stay relative to the new baseline (a parameter they do not override now follows the *promoted* value; the response
lists them in `variants_that_follow_the_new_baseline`). Undo and redo restore the project byte for byte. Promotion advances the live revision.

### An agent's proposal as a variant: `draft.save_as_variant`

An agent that explored a change in its draft can keep it as a variant instead of replacing the baseline. `draft.save_as_variant(name, note)` is an **edit of the draft** (it does not add a state
to the session machine of [AGENT_SESSIONS.md](AGENT_SESSIONS.md)): in one transaction the parameter values go back to the baseline and a variant holding the differences is written. The candidate
the session reviews is then "*add this variant*": `draft.commit` publishes the variant and leaves the baseline alone (the session ends `APPLIED`), `draft.discard` changes nothing (`REJECTED`).
This keeps the 24A rule that one session reviews one candidate.

It refuses (`CONFLICT`, the draft untouched) when the draft changes anything a variant cannot hold: a created or deleted parameter, a renamed parameter or one with another kind or Part, more
than 16 differences, no difference at all, or any change that is not a parameter expression (an entity, a study, a record). A variant never silently drops part of a proposal.

### Concurrency with drafts

Setting, deleting or promoting a variant on the live project advances the live revision, so an open draft of another session gets `PROJECT_REVISION_CONFLICT` at commit, as for any other change of the project.

## Limits

* **Loads, supports, mesh settings, arc-length targets and every study setting are shared by all variants.** A variant of a thickness solves the same load on the same study; a variant that needs
  another load is another project. The response of `variant.compare` says so in its `statement`, so that nobody reads a variant verdict as a statement about a different loading.
* Only CAD parameters can be overridden (16 per variant, 32 variants).
* The evidence of a variant is its own: a requirement is judged on a variant only from results computed on that variant's definition, and the session that computed them (a session admits eight experiments).

## Tasks use variants (Phase 24C)

The proposal of a task ([TASKS.md](TASKS.md)) is a variant named `Proposal: <task>`, created at the end of the run by one undoable command; accepting it is `variant.promote` in one undoable transaction together with
the recreation of the variant if it was undone; rejecting it leaves the variant in the project, archived. A run is stale (and cannot be accepted) when the model or a requirement changed after it, and a proposal whose variant was
edited cannot be accepted.
