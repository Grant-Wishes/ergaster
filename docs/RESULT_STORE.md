# The results of a project: ownership, validity, retention (Phase 24D)

Until Phase 24D the results of a simulation lived where they were computed: the window kept 48 of them in memory and forgot them when the project was closed, an agent session kept eight and lost them
with the host, and any new question made every result stale. This page is the contract that replaces that: who owns a result, when it is current, what is kept, what is saved and what is never
thrown away. The words of the interface are in [PHASE24D_HANDOFF.md](PHASE24D_HANDOFF.md); the numbers behind each decision are in [PHASE24D_REPORT.md](PHASE24D_REPORT.md).

## 1. Ownership (A1)

| Result | Belongs to | Becomes the project's when |
|---|---|---|
| a solve of the person in the window | the **project** | at once (`lab_results_adopt_*` takes the result of a job) |
| an experiment of an agent session (`structural.solve`, `verification.study.run`, `solve.start`...) | the **session** | `result.keep`, or `draft.commit` for every result of the session that is current for the project after the commit (a copy is made; the session keeps its own) |
| a result that depends on something outside the project (a lumped thermal runtime, a temperature field, a mapped fluid load) | the **session**, always | never: it is not a function of the definition, so the store refuses it with the reason |

A result is a function of the *definition* of the project only when a solve of the same definition would give the same numbers. That is what the store requires, and what makes it safe to find a result
again after the project was closed and reopened.

## 2. The store belongs to the editor (the 24C precedent)

The store is held by the `LabEditor`, exactly like the task journal ([TASKS.md](TASKS.md), "Undo, drafts and the journal"): it is **not** part of the project value, is not cloned into snapshots, drafts, forks
or jobs, never enters the undo history and never moves the revision. Its own `serial` counts the writes (a result adopted, deleted or restored) and, with the journal's, feeds `lab_editor_content_serial`.
Undo, redo, rollback and the publication of a draft do not touch it. Why not in the project: the same reasons as for the journal (a result is megabytes, the history would drop it; every snapshot would carry it;
a draft opened before a solve would go stale), and a result outlives the definition it was computed on, which is the point of keeping it.

## 3. On disk

```
<project>.lab/
  manifest                    the project and, after the task journal, the index:  RESULTS <next id> <next sequence>
                                                                                  RESULT <id> <kind> <study> <evidence> <variant> <dependency> <precise> <sequence> <mesher> <solver> <model> <bytes> <created> "<token>"
  results/<token>/            one result, in the immutable format that existed (lab_structural_store, lab_verification_store, lab_thermal_fem_store):
                              the frozen definition (a full project save), the payload, a checksum
```

* The index was introduced in **LAB 19**; the current format is LAB 20 (LAB 21 with dynamics or phase-change records). Formats are forward-only: no migration; an older project is `PROJECT_FORMAT_UNSUPPORTED`.
* **Opening a project reads the index only.** A payload is loaded when it is asked for (a verdict, `lab_results_payload`) and checked against its index entry: kind, study and dependency. An entry whose directory is
  missing, corrupt or does not match its entry is flagged `unreadable` with the reason and **kept** in the index: the project opens, the other results work, nothing is dropped silently, and a later save keeps it.
  Looking at a result is not a change: a lazy load does not move the serial.
* **A save writes first what is not on disk yet** (a new directory is written under a temporary name and renamed), **then the manifest**, then removes the directories of deleted results. A crash leaves orphan
  directories (harmless, never read) and never a manifest that points at nothing. A directory that already has the name of a new result is never touched: the result takes another name.
* **Save As** copies every live entry, the ones never loaded too, before the manifest is renamed. It never deletes anything in the project it copies from: a delete after a Save As removes the copy's directory only.
* The directory name is a token in the index, not the entry's number, so that a crash cannot make a later save collide with an orphan.

## 4. Validity: current is not the same as kept (B, A3)

An entry is **current** for the baseline, and for each variant, whose *dependency* equals the entry's and whose producer (mesher, solver and model version) is that of this build. A result stays in the store when it is
not current, and it can become current again: undoing an edit, or promoting a variant, makes it valid for the definition it was computed on. The reasons are listed by `result.list` in words.

The dependency of a result is [include/lab/dependency.h](../include/lab/dependency.h): the inputs that influence *that* study, and nothing else. Adding a question, editing a limit, defining a variant, renaming
anything does not change it; the wall thickness, the material, a support, a load, the idealization or the settings of the study do. A refinement ladder depends on the study it measures at every one of its levels, after the
same edit the run makes. Everything without a closure of its own (heat FEM, CFD, circuits) depends on the whole model and says `precise: false`. Unknown is never current.

**Superseded** is a label of the listing: a newer entry for the same quantity exists, and this one is current for nothing (or the newer one answers the same dependency). It is computed when listed, not stored,
so a promoted or deleted variant cannot leave a wrong label behind. The `variant` an entry was solved for is informative; the identity of an entry is its dependency.

## 5. Retention (A3)

| Rule | |
|---|---|
| what is kept | every result adopted. The newest result of a quantity is the one lookups prefer; older ones are `superseded` and stay |
| what is removed | **only** by `result.delete` / `lab_results_delete`, an explicit command. Never automatically: no age, no size, no count removes a result |
| undo | a delete is **soft until the next save**: the entry is hidden from every lookup at once, its bytes are reported as pending deletion, `result.restore` brings it back. At the save the directory is removed and the entry leaves the index. After the save it cannot be restored (said in the answer of the delete) |
| the cap | 512 entries. At the cap an adoption is refused with the reason ("delete some results"); the result stays with whoever holds it and remains usable in memory. A soft-deleted entry still counts until the save |
| what is reported | `result.usage` / `lab_results_usage`: entries, bytes by kind, bytes of results that are not current, bytes pending deletion, bytes in memory not yet saved, free space of the volume, the cap and the policy in words |

## 6. Unsaved changes (C)

`lab_editor_unsaved(editor)` and the tool `project.unsaved` answer one question for three kinds of work: the model (the revision), the task journal (runs and attempts) and the results.
`unsaved` is true when any of the three changed since the last save or load; `project`, `journal` and `results` say which; `serial` and `saved_serial` are `lab_editor_content_serial` now and at the last save.
`lab_save` and `lab_load` update it. Undo moves the revision forward, so a project undone back to its saved state is still reported as unsaved: the comparison is by counter, never by content. A project that was
never saved or loaded has `saved_known: false`. `project.inspect` carries the same object, `project.save` answers with it.

## 7. What the API reads

`requirement.evaluate`, `requirement.attention` and `variant.compare` look in the session first and then in the store; a result that answers the definition judged wins over one that does not, wherever it is kept.
A variant's cell is **strict** (a result of another definition is "missing", never borrowed); the baseline is not strict (the newest result of any dependency is found and the verdict calls it STALE).
The window uses `lab_results_lookup` the same way.

## 8. The task engine keeps the results of its proposal (Phase 25A, 0.2)

When a run of the deterministic engine ends with a proposal, the verification results of two of its attempts are written into the store: the **baseline** and the **attempt that generated the proposal** (the proposal variant is saved with it, and the run notes
"2 results stored in the project, the proposal's for its variant"). Each carries its dependency hash like any other result, so `requirement.evaluate` with `variant` and `variant.compare` answer from the store without a solve, for the requirements the task judged;
the cell of any other requirement is "missing", as before. The attempts of an external agent (`task.attempt.record`) are not stored: the engine did not evaluate them. The window adopts this in the Assistant's before / after table ([PHASE25A_HANDOFF.md](PHASE25A_HANDOFF.md)).

## 9. The window keeps its results in the project (UI-4 v0.1, "C2")

Until UI-4 v0.1 the window kept its solves in an archive of its own (`src/app/results.c`, 48 results in memory, filed under the hash of the definition): the verdicts at the end of the `ask` lines, the
colours on the scene and the card of the result were gone when the project was closed, and ▶ had to run again. The archive is now a view of the store of the editor:

* **A solve of the window is the project's** (A1 above): when a job of ▶ (or of the Study chapter, or *Solve this variant*) ends, its result is adopted by the store (`lab_results_adopt_*`: ownership moves, no copy)
  and the archive refers to it by its store ID. The payload is asked of the store at every use (`lab_results_payload`), never kept by the window, so an agent that calls `result.unload` or `result.delete` through
  the API cannot leave the window a dangling pointer (the payload is loaded again from disk, or the entry leaves the archive). A result the store refuses (the cap, a result that depends on something outside the
  project) stays in the window's memory as before, and the reason is kept (`lab_hub_unreadable`). A newer solve of the same definition replaces the older one in the archive, as it always did; in the store the
  older one is deleted too **only when it was never saved** (the same definition kept twice for nothing). A saved result is never removed by the window (§5).
* **The archive follows the store** (`lab_hub_sync`, every frame, a no-op unless the store's serial or count changed or another project was opened): per study and per convergence study it takes the newest result
  of all (so that an edited model is judged **STALE**, "out of date: press ▶", and never shown as current) and the newest one current (§4) for the model and for each variant. It therefore also takes the results
  an agent's change brought into the project (`draft.commit`, the window's apply of a draft, `result.keep`) and the ones the task engine stored (§8), with no solve.
* **Opening a project** (at start, *Open project*, *Reload saved project*): the verdicts of the ask lines are judged from those results at once (the judging is unchanged: `lab_hub_lookup`, the core's dependency
  rule), and the scene shows the field of the first question whose result answers the model as it is, with its legend and card, as after ▶. Nothing is solved; the project is not unsaved.
* **Unsaved.** A solve now makes the project unsaved (§6: a result was adopted), and *Save* writes it; closing asks, as for any other change.
* **A result that cannot be read** (its directory missing, a file corrupt, a mismatch with its index entry) is left out of the archive; the store flags it `unreadable` and keeps it in the index (§3). The scene
  says once "A saved result could not be read (…): press ▶ to solve again"; the other results work, and ▶ solves as for a model never solved.
* **No format change.** The index (`RESULTS`, `RESULT`, LAB 19) and the result directories are those of Phase 24D; the manifest stays LAB 20 / LAB 21 and COMPATIBILITY_POLICY.md is unchanged. A project saved
  before this change simply has no results of the window in its index, and opens as before.

Tests: `tests/test_ui_layout.c` (`results_survive_reopen`): the bar solved with ▶, saved and reopened: the notes of every ask line identical, the field on show, no job started, nothing unsaved; an edit after the
reopen says "out of date: press ▶" and hides the field, its undo gives the same notes back; a result directory removed and another corrupted: the project opens, the sentence is said, the index keeps every
entry, ▶ gives the same notes again. The fixture of UI-2 (`tests/ui2_fixture.h`) saves its bar without results (a fork of the definition), as the audited applications borrow the results of the scratch one.
