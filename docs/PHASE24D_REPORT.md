# Phase 24D report: product follow-ups in the core (results of the project, validity by dependencies, unsaved state, visible idealization, agent budgets, a diagnosis)

Scope: core and API only; no user interface test and, but for one line, no user interface source was touched (`src/app/result.c:301`: see "Found along the way"). Base: `5114dbe` (the Mac -> DGX synchronization that contains 24C and UI-2). The interface that will use this is built in UI-3
([PHASE24D_HANDOFF.md](PHASE24D_HANDOFF.md)); the contracts are in [RESULT_STORE.md](RESULT_STORE.md), [IDEALIZATION.md](IDEALIZATION.md), [AGENT_SESSIONS.md](AGENT_SESSIONS.md) ("Limits and resources"),
[PROJECT_FORMAT.md](PROJECT_FORMAT.md) (LAB 19) and [AXIAL_COMPRESSION_DIAGNOSIS.md](AXIAL_COMPRESSION_DIAGNOSIS.md).

## What was done

| part | result | commit |
|---|---|---|
| **B** validity by dependencies | `lab_dependency_*`: a result is current when the inputs that influence *its* study are those of the definition judged; used by the verdicts, the API lookup of session results and the staleness of jobs; the hard gate `tests/test_dependency.c` | `f86f9f8` |
| **A** results of the project | a store owned by the editor, saved with the project (LAB 19: index in the manifest, one immutable directory per result), lazy, validated against its index entry; adoption, validity, supersession, soft delete / restore, usage; `result.*` tools; sessions' results copied by `result.keep` / `draft.commit` | `550cc8e` |
| **C** unsaved state, journal | `lab_editor_unsaved` / `project.unsaved`: the model, the task journal and the results in one contract; where runs and attempts live is written down | `550cc8e` |
| **D** idealization | the rule is the core's (`lab_idealization_advice`), a study records which rule chose its idealization (`idealization_rule`), the scope of a verdict names it with a warning when the choice is outside its range, `structural.idealization.assess`, `structural.study.assumptions`, the override recorded as the person's own | `550cc8e` |
| **E** agent budgets | the analysis of why the limits were 8 and 8; configurable sessions / experiments / results memory (`labctl serve --max-sessions / --max-experiments / --results-memory-mb`), accounting (`host.resources`, `session.inspect`), `RESOURCE_BUDGET`, `result.unload` | `550cc8e` |
| **F** diagnosis | why the axial case is UNDETERMINED, whether the demo's load is reasonable, how to model it; experiments on copies, nothing changed | this report |
| docs, handoff, examples | `tools/result_examples.py` records the real responses quoted by the handoff | see the list at the end |

## Gates

**B2, the hard gate** (`tests/test_dependency.c`, the demo project: 10 structural studies, 4 refinement ladders, 5 requirements; and the strip of `tests/fixtures/task` with real solves):

| change | studies whose dependency changed | ladders whose dependency changed |
|---|---|---|
| add a question (a study with its region, support, load, a ladder and a requirement) | **0 of 10** | **0 of 4** |
| remove it (deleted, or undone) | 0 of 10 | 0 of 4 |
| the wall thickness `tw` (every study of the Box; the strip studies are on another Part) | **7 of 10** (the 7 Box studies, none of the 3 strip studies) | **4 of 4** (every ladder measures a Box study) |
| the mesh `size` of one study | **1 of 10** (that study) | **0 of 4** (the ladder replaces the mesh at every level) |
| the solver tolerance of one study (the ladder does not replace it) | 1 of 10 | that study's ladders only |
| the material (Young's modulus), a load, a support | the studies that read it: all of the Part's, 1, 1 | |
| a name, an unused parameter, a requirement, a variant, a limit | 0 | 0 |
| `idealization_rule` (a label) | 0 | 0 |
| the initial temperature of the thermal node a region refers to | 1 | |

On real solves the same evidence, judged after a question was added, gives the same verdict to the digit and is not stale (before this phase it was STALE: `lab_definition_hash` had changed); an edit of the
limit flips the verdict without staling it; the thickness stales it with the reason in words; editing back makes it valid again. Cost: **0.3 ms** for the dependency of all ten studies of the demo (the CAD of the project is evaluated once
per context), **0.5 ms** for the four ladders, against 0.23 ms for the whole-model hash.

**A5** (`tests/test_results.c`, `tests/test_results_agent.py`): solve, keep, save, close, open, judge gives verdicts **identical to the digit** with no solve and an open that reads the index only (a lazy load is not a change:
the content serial does not move); a variant's result is current for the variant and the baseline's for the baseline, and promoting the variant swaps them; an edit makes a result not current with the reason, undo makes it valid again,
a newer result supersedes the old one and nothing is deleted; delete is soft until the save, restore undoes it, Save As copies everything (never loaded entries too) and a delete in the copy leaves the original intact; an orphan directory
is harmless, a name collision takes another name, a missing or corrupt directory flags the entry and the project opens, an index that lies is refused at the payload; a result that depends on a thermal or fluid input is never
adopted; 512 results and then a clear refusal; a session's result is copied, not moved. Stored sizes of the strip: 5.6 KB for a four-level ladder, 6.5 KB for a solve. Under AddressSanitizer / UBSan (clang): clean.

**D3** (`tests/test_idealization.c`, `tests/test_idealization_agent.py`): the rule on the Box (4.86 times: solid; buckling: beam and it says the member is stocky) and the strip (50 times: beam), a shell with 5.6 % walls in range and
12.8 % out of range, a beam on a member 2.5 times and 5 times as long as its cross-section out of range (below 3 it says it is not a beam at all), a solid on a slender member advisory; the scope of a verdict carries the idealization,
the rule and the warning, a mass has none, and the title of the verdict is the one it had; the override is recorded as `user`, a stated rule is kept, an invalid rule is refused, the manifest keeps it.

**E** (`tests/test_resources_agent.py`): defaults 8 / 8 / a quarter of the available memory, 20 sessions and 40 experiments when asked for, the ninth session of a default host refused with the way out in the message, 65 refused at
start, the memory of the results counted per session and per host, `RESOURCE_BUDGET` at the budget, `result.unload` returns the memory of the stored results and keeps them.

## Decisions, and what the architect changed

The architect (Opus) was consulted once, before A and B were implemented. It found the design sound and **changed it in seven places**; the coordinator kept the responsibility for each choice.

1. **The directory of a result is a token in the index, not the entry's number.** `lab_structural_store` refuses a directory that exists; after a crash between writing `results/7/` and renaming the manifest, the next entry would have taken
   the name 7 again and every later save would have failed. The token is random; a name that exists is never touched.
2. **Save As copies every live entry, the ones never loaded too, before the manifest is renamed, and never deletes anything in the project it copies from.**
3. **`lab_save` keeps its `const LabEditor *` signature** (the window calls it and its sources were off limits): the store is behind a pointer of the editor, and an empty store writes nothing (the frozen definitions of results are saved with the same function).
4. **A lazy load does not move the serial** (viewing a result must not mark the project modified) and moves no payload already handed out.
5. **A hash failure is "unknown", and unknown is never current** (`lab_definition_hash` returns 0 on failure: 0 == 0 would have read as current).
6. **The closure missed an input**: the thermal node a region refers to (a job solves with its initial temperature). And a result with an input that is not in the project (a thermal runtime or field, a mapped fluid load) has the same closure
   as a plain solve and would have been served as *the* result of its study: such results are never adopted, and carry the reason (`LabStructuralResult.input_sources`).
7. **The dependency of a refinement ladder is the closure after the same edit the run makes at each level**, not a list of masked fields: `mesh_control` only partially overwrites some fields (`minimum_step`, `arc_minimum`, `modes`), so zeroing them would
   have hidden a real change. The edit is now one function (`lab_verification_level_apply`) shared by the run and by the dependency.
   Also: *superseded* is computed when listing and not stored, and the variant a result was solved for is informative only (`LAB_PROMOTE_VARIANT` deletes a variant and creates another with a new ID); no staging directory (a session's result is copied
   through the stored format into a scratch directory and adopted from memory); the listing uses the stored dependency and recomputes it from the frozen definition only when a verdict uses the payload.

Decisions of the coordinator: the dependency is the canonical **text** of a pruned view written by the persistence writers (completeness enforced by persistence tests, no padding bytes), plus the **evaluated** geometry signature (the one the FEM mesh
cache already keyed on, now one function) and the values behind the parameters sections and idealizations refer to; everything without a closure falls back to the whole model and says so; the rule's limit is 8 (the window's) and the shell's thin limit
10 %; the defaults of the host stay 8 and 8 (a policy, not a bug); a delete is soft until the save, with no automatic removal of any kind.

## Found along the way

* **The debug configuration of the matrix did not compile at `5114dbe`.** `src/app/result.c:301` (UI-2) prints five strings that can reach 479 bytes into a 320-byte line; gcc 13 at `-O0` with `-Werror=format-truncation` rejects it (clang on the Mac and gcc at `-O2` do not). It was found by building the
  debug configuration for 24D and it is the only error of that configuration. Fixing it needed a line of a UI source, which the brief excluded; the owner was asked and agreed. The text is built in a buffer that cannot truncate and copied with the same 319-byte cut:
  what is drawn is the same (commit `acbdd23`). To be carried to the Mac side.
* The first full `make verify` of the phase found one step red in the sanitize lane: `sanitize-results_agent`, UBSan: `memset(NULL, 0, 0)` in the validity of an empty store (a project without results passes no array to the function, and a zero-length `memset` of a null pointer is undefined). It passed every test of the release, debug and AddressSanitizer runs I had done by hand; only the sanitizer configuration of the matrix sees it. Fixed (`1c07e62`) and the whole matrix run again.
* The demo's axial compression case is blocked by the end condition of the model and not by the physics (the factor is 28.6 with a free loaded end and 51.9 with the section held; hand estimates 43.6 for the web plate): [AXIAL_COMPRESSION_DIAGNOSIS.md](AXIAL_COMPRESSION_DIAGNOSIS.md).
* `session_lookup` of the API compared the whole-model hash of the result with the judged one, so a variant's cell lost every baseline result as soon as a question was added; it uses the dependency now.
* The tests of the stale evidence simulated "another definition" by editing the stored hash of a synthetic result; they now give the evidence a definition that differs in a study setting (`tests/test_requirement.c`).
* Under clang `-Wmisleading-indentation` rejects the one-line `for(...) if(...){...}` that gcc accepts; `realpath` needs `_XOPEN_SOURCE` like the other POSIX sources; the thread audit needs a line for each libc function with hidden state.
* A shell ladder of three levels takes minutes: running several in one session needed more than 8 experiments, which is the limit that E removed (the diagnosis ran with `max_experiments=24`).

## Open items

* The window still keys its archive by the whole-model hash and decides "unsaved" by the revision (UI sources were not touched): UI-3 adopts the store and `lab_editor_unsaved`; the handoff lists the places.
* Dependency is precise for structural studies and their ladders only; heat FEM, CFD and circuits depend on the whole model (`precise: false`).
* The compute backend and the memory budget of a solve are not recorded in a result (producer attributes); the producer recorded is the mesher, solver and model version.
* The results of a session cannot be given back before the host closes (they are its history); `result.unload` gives back the stored results of the project. A "sealed session" is described in AGENT_SESSIONS.md and not implemented.
* A rigid end-plate constraint is the proper answer to the axial case and does not exist in the core.
* The cap of 512 stored results has no automatic relief by design; a project that keeps every result of an optimization will meet it.

## The closing run of `make verify`

Commit `1c07e62` (clean tree), the DGX (20 cores), run once at the end of the phase: **PASS, 150 steps in 9 lanes, 5579 s wall (93.0 min)**, no step missing from the ledgers of the lanes.
It is the second run: the first (on `acbdd23`) found, in the sanitize lane, one step red, `sanitize-results_agent`, with UBSan reporting `memset(NULL, 0, 0)` in the validity of an empty store (the call of a project without results passes no array);
the other eight lanes had passed or were still running when that run was stopped, and the fix is the commit `1c07e62`. The commit that adds this section follows the verified one and changes nothing but documentation.

| lane | mode | steps | seconds |
|---|---|---|---|
| `debug-stress` | debug | `local_stress` | 5577 |
| `sanitize-stress` | sanitize | `local_stress` | 3762 |
| `debug-core` | debug | `core` | 2416 |
| `sanitize-core` | sanitize | `core` | 1896 |
| `release-stress` | release | `local_stress,requirement_autodesign` | 2492 |
| `debug-rest` | debug | `quick-workflows,autodesign_driver,native` | 2815 |
| `sanitize-rest` | sanitize | `quick-workflows,autodesign_driver,native` | 3960 |
| `release-all` | release | `core,quick-workflows,autodesign_driver,native,generators` | 1705 |
| `tsan` | release | `tsan` | 522 |

New steps of this phase: the C suites `test_dependency` (the hard gate), `test_results`, `test_idealization` in the three modes, and the workflows `results_agent`, `idealization_agent` and `resources_agent` (33 workflows now).
Explicit skips, said by the steps themselves (as in 24B and 24C): the five CUDA-only tests and the optional CUDA beam/shell equivalence in the C suites (the build has no CUDA).

## Commits

| commit | content |
|---|---|
| `f86f9f8` | B: the dependency of a result, the hard gate, the verdicts / jobs / session lookup follow it |
| `550cc8e` | A, C, D, E: the result store, LAB 19, the unsaved contract, the idealization, the limits of a host; the schema digest (311 tools) |
| `15a485d` | F: the axial compression diagnosis; the handoff; the report; the record generator and the document version of the workflows follow LAB 19 |
| `acbdd23` | the one line of `src/app/result.c` that did not compile in the debug configuration |
| `1c07e62` | the validity of an empty store (UBSan) |
