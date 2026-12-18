# Phase UI-3 — the Assistant chapter in the new design: tasks of 24C, the deterministic engine, the activity of external agents

Mac mini (Apple M4, macOS 27, Metal), repository at `5114dbe` (24C and UI-2). Scope: the Assistant chapter (wireframe A5 of the concept the owner chose), the activity of agents that work through the Engineering API,
the move of the provider configuration to the settings, and "unsaved" that counts the journal of the tasks. The numerical core and the Engineering API were **not** touched. Hand checklist:
[UI3_USER_CHECKLIST.md](UI3_USER_CHECKLIST.md). Images: `tmp/ui3/before_after.png` (windows of Ergaster only).

## 1. What was done

### Part A — the chapter (`src/app/assistant*.c`)
* **A1 the column.** TASKS: one card per task (and per run whose task was deleted: a run outlives its template), with a glyph, a state in words and "38 s · 9 attempts"; what waits for the person comes first (proposal ready,
  running, ready to run, the runs that ended, applied, rejected). **+ New task**. The column also holds AGENT ACTIVITY (B1), HISTORY (A7) and, at the bottom, **RUNS ON**: *This Mac · no AI* (the default) or *An external agent*.
* **A2 the sentence.** *Make [what changes] [as light as possible] so that [requirements] stay met. Between [lo] and [hi] in steps of [step]. A [larger|smaller] value is safer. Try at most [24] points, for no longer than [0 s].*
  It is the 24C record in words (`assistant_compose.c`): the variable is the parameters it drives together (up to four of one kind: "the wall" is `tw` and `tf`), the range and the **step** are quantity fields in the
  unit of the parameter (suggested from the current value: a step of 1, 2 or 5 times a power of ten near 1.5 % of it, the range of 51 points holding the current value on its grid: the Box gives 1 to 2 mm in 20 µm, the demo's
  own task), the requirements are chosen among those of the project (each with its present verdict), the budget is the task's. **`safer` is the person's statement**: until it is made the chip is dashed, the
  button is grey and says why; it is never inferred. What is missing is a dashed chip; what the core would refuse (`lab_task_fields_valid`, `lab_task_check`: a step that does not divide the range, a requirement
  that links no evidence study) is shown in the core's words before anything is spent. A mass limit in a task that makes the part heavier gets the handoff's warning about the assumption. **Details**: name, workers.
* **A3 background.** *Delegate* creates the task (one undo step) and starts the host's one local run (`lab_app_task_run`: the same runner, stepped by `lab_agent_tick`, as `task.run`: the window and the API can never run two
  local tasks at once). The card says what is being tried now, the attempts appear in "What it tried" as the journal receives them, **Cancel** is cooperative (the evaluation in progress is dropped, the attempts kept). The window
  keeps drawing: longest wait between two frames **29 ms** during a run (limit 250 ms), 63 frames in 1.2 s.
* **A4 the proposal.** One card: *what changes* (`tw, tf 1.4 mm → 1.44 mm`), then each requirement with the core's **verdict** (look + word), its value before and after, its margin, **trust** (a label and the core's sentence
  for that very result) and the **scope** (Verified / Not verified in full where the verdict is not met, two lines on a MEETS, "the same as above" for a second verdict of one scope), the mass before and after, **Reject · Compare ·
  Accept**, and the core's own summary (three lines until opened: never reworded). Accept is `lab_task_accept`: one undoable step, the former baseline kept as a variant; a stale run (the model or a limit changed) says so with the
  core's reason and cannot be accepted. **Compare** opens Result in Compare on the proposed variant, which says who proposed it and what the core recorded of it, and offers *Solve this variant* in its column.
* **A5 What it tried.** One row per attempt (the latest ten, or all): the point, the core's **reason** word for word, a look that follows R8; a click opens its requirements with verdicts, sentences, trust and scope.
* **A6 no proposal.** `NO_SOLUTION` / `NOT_DETERMINABLE` / cancelled: the core's reason by its name, its summary **whole** (the precision that it is not evidence that none exists comes with it), what the last point could not
  judge with **See its answer** (Result of that requirement) and **Open its question** (Study), **Widen the range** (a copy in the sentence with a wider range and, after a budget, a larger budget) and **Run again as a copy**.
* **A7 history.** After Accept the card is **APPLIED** with the change, *Proposed by* the engine (or the identity the agent declared, not verified), *Applied* when, and *In the model now* (and, after an undo, *Applied, later undone*).
  After a session's Apply the changes stay readable (**WHAT WAS APPLIED**), where the old panel said "No candidate changes to review". HISTORY in the column lists what the window saw decided.

### Part B — agents
* **B1 activity.** AGENT ACTIVITY lists the sessions (`Session 1 · External agent`, the state of 24A in words: Ready, Draft ready, Working, Awaiting review, Applied, **Rejected**, Cancelled, and the reason of an ended one) with *identity declared, not
  verified*. A session opens as a page: what it would change **in words** (*Parameter t: 2.52 mm → 3.82 mm*, *Added part ...*; not records), the decision (Reject; Apply when the draft is current and valid, with the reason
  when it is not: a draft made on an older model can only be rejected), what it did (counts, and the calls one by one), the evidence it gathered (runs, displacement, the criterion of its convergence study, *Open its
  completed runs*), what it reported (labelled as written by the agent). A task an agent claims is in TASKS with *An agent is working* and its attempts as they are recorded, the same card for its proposal, and **Stop it**.
* **B2 settings.** The provider configuration is behind the gear: **Assistant settings (advanced)**: the provider session first (Local program, OpenAI, Anthropic, External agent; model, endpoint, goal, budget, permissions; **Run**,
  **Cancel**, **Save settings** pinned where they are never scrolled away), with **what leaves this Mac** for each mode (the facts of AI_PROVIDERS.md and AGENT_SECURITY.md), then who runs a task and how to connect an agent.
* **B3 the old panel is removed** (`lab_agent_ui`, `lab_agent_ui_event`; `agent_editor.c` → `agent_host.c`, which keeps only the host). Inventory:

| Capability of the old AGENT panel | Now |
|---|---|
| list of sessions with provider and status (the status "Cancelled" for a discarded draft, `DISCARDED` that no longer exists) | AGENT ACTIVITY, with the states of 24A including Rejected |
| Copy API path | **Copy the API path** in the card of a task waiting for an agent, in *Connect an agent* and in the settings |
| provider mode (Local, OpenAI, Anthropic, External), model, executable or endpoint, credential note | Assistant settings → provider session |
| goal, tool budget, Read only / Draft + run, **Run**, **Cancel**, **Save config** | the same, in the settings; the session then appears in AGENT ACTIVITY and is opened |
| "Run" with OpenAI/Anthropic and no model or key creates nothing and says so (L18) | kept, same words, in the settings |
| the structured change preview (before / candidate per field, five records per page) | WHAT IT WOULD CHANGE, a sentence per change |
| Apply / Reject with the validity rule (valid draft, runs complete, verification criterion met, base revision current) | the same rule; Reject is also possible on a stale draft (24A) |
| the timeline of calls (operation, tool, revision range, arguments in a tooltip), paged | *The calls, one by one* |
| experiment evidence (runs, warnings, motor peak, displacement before → after, verification criterion), *Open completed runs in analyze* | **Evidence it gathered**, *Open its completed runs* |
| the evidence summary of the agent, "Review barrier" texts | *Reported by the agent* (declared, not checked) and the explanation under the decision |
| calls / steps counters, draft base and live revision | on the session page |
| `lab_app_open_project` (the project owned by the host) | `agent_host.c`, with the dirty check on the content serial |
| *acceptance*: `--agent-acceptance` | ported to the new surfaces (20 checks), plus `--assistant-acceptance` (54) |
Nothing was lost; what changed is where it lives and the words (no tool names on the first screen).

### Part C
* **C1 unsaved.** `LabApp.saved_revision` became `saved_serial`, compared with `lab_editor_content_serial` (the revision plus the writes of the journal) at every place the handoff listed (title "Unsaved", reload, API
  save, open project, acceptance). A run of a task that moves no revision (a cancelled run, an agent's attempts) makes the project unsaved; opening another project is refused; **closing the window asks** (*Keep working ·
  Close without saving · Save and close*) through the quit request of the platform (`sapp_cancel_quit`); a scripted session is never held back. A save that fails does not close the window.
* **C2** (the contract and the persistent index of 24D) is **waiting for the synchronisation**: see §6.

## 2. Whose words are on the screen

| text | author | how it is kept |
|---|---|---|
| summary of a run, its note, the reason of an attempt, the sentence of a verdict, the scope items | the core | carried as they came; the tests look for them on the screen (R7) |
| verdict word, confidence word | the core (`lab_verdict_name`, `lab_confidence_name`) | R1, R4 |
| every number | the core's formats (`lab_format_value` through `lab_ui_number`) | R5: no float conversion in the sources, at most six digits on the screen |
| state of a task (*Proposal ready*, *Working*, *Applied, later undone*...) | the interface, a label of the machine of 24C | one word per state; a run that ended without a proposal is labelled with the **name of the core's reason, only spelt** (*Not determinable*, *No admissible point*, *Budget exhausted*) |
| *declared by the client, not verified* | the interface, about an identity that the client gave | R10 |
| *what changes*, *as light as possible*, the sentence | the interface, about what the person asks | it is not an outcome |
| when something was applied | the window's clock | §5: the journal keeps no clock |

## 3. The honesty rules (extend R1–R6 of UI-2) and the tests that hold them (`tests/test_ui_rules.c` unless noted)

| Rule | How it is kept | Test |
|---|---|---|
| R7 outcomes only from the core | no literal of the five Assistant sources contains a word of an outcome (*solution, optimal, best, safe, success, proof, fails, passes...*) or of a verdict; every drawn text that speaks of an outcome is a piece of a sentence of the core (summary, note, a reason, a `why_text`) | source scan; the page of a proposal, of NOT_DETERMINABLE, of NO_ADMISSIBLE_POINT and of BUDGET_EXHAUSTED (real runs) checked text by text |
| R8 undetermined is never a success | `as_attempt_look`: MEETS only when the attempt is admissible; an attempt with an UNDETERMINED requirement keeps the amber diamond whatever the others say; a solve that failed is not judged | unit cases; all attempts of the persisted runs; on the page of NOT_DETERMINABLE no vertex is green, and opened, the only green is that of the MEETS requirements of the attempt, one word of the core each |
| R9 NO_SOLUTION / NOT_DETERMINABLE with the core's text | the summary is drawn whole in these states (never folded), under the core's own name of the reason | persisted NOT_DETERMINABLE (*"this is NOT evidence that no solution exists"* is on the screen), and two runs that really end that way |
| R10 identity declared | every place that names an agent says *declared by the client, not verified*; the word *verified* appears on a page only as a scope of the core or as a denial | an agent that calls itself "Sir Totally Verified" (`assistant_identity`) |
| R3 (extended) | nothing is green but a verdict met: the glyphs of tasks use the accent and muted tones only | the pages above |

`test_ui_rules`: **700 assertions** (602 in UI-2), the judged states of UI-2 untouched.

## 4. Tests of this phase

| Test | Result |
|---|---|
| `test_ui_layout` (every axis: 5 window sizes × 3 appearances × 2 display scales × 2 text sizes) | **105 migrated surfaces, 6 260 audited states, 45 828 assertions, zero violations** (65 / 3 855 / 33 217 before); 40 new surfaces: the persisted proposal, NOT_DETERMINABLE, an attempt open, out of date, applied, applied later undone, rejected, the sentence (empty, said, with details, refused by the core, with a mass limit), five menus, the settings (four modes and a refused run), closing, the empty project, a task ready, waiting for an agent, running (held at its third attempt), cancelled, an agent working, an agent's proposal, the session of an agent with a draft, applied, rejected, its calls, sixteen tasks with long names, a very long name |
| `test_ui_assistant` (new): the sentence and the core's refusals, a real run on the strip (0.15 s per study, the real engine and jobs) while the window draws, the card, a stale run, Compare, Accept, Undo, Redo, the history, the unsaved journal and closing, cancel, an external agent that claims and proposes through the API, a draft applied and rejected, the settings | **185 assertions** (release and under ASan/UBSan) |
| `test_ui_hosted` | 30 states (the Assistant left the hosted surfaces), none worse than the baseline |
| `test_hub`, `test_design`, `test_layout`, `test_annotate` | PASS (69, 1 775, 168, 44) |
| native `--assistant-acceptance` | **54 checks**: the four scenarios of §5 |
| native `--agent-acceptance` (ported) | 20 checks: a provider session through the settings, its review, Apply, undo, redo, reject, an independent socket client |
| ASan + UBSan | `test_ui_assistant`, `test_ui_rules`, the 2 300 states of the Assistant of `test_ui_layout`: clean |
| gcc 13 `-Werror` on the DGX (`tools/check_gcc_on_dgx.sh`) | 18 files: clean (it found 7 misleading indentations and formats that clang accepts; fixed) |

**Verification (Part D).** `make verify-fast` PASS during the work (1 320 s). `make verify` once at the end, on the clean commit `21e48ab`: **PASS, 155 steps in 9 lanes (release, debug, sanitize, tsan; the C suites, all workflows, native
acceptance in both themes), 136.5 min wall on the Mac**; the only skips are the explicit ones of the platform (CUDA-only tests, CUDA=0). The first complete run (at `2082bb5`) had one failing lane, `debug-core`, from a race of
the *test infrastructure*: `test-ui-layout` and `test-ui-hosted` both (re)made `build/controlled-arm.lab` and, under `make -jN`, the second `labctl` found the project being rewritten (the layout test alone passes in
debug, 6 260 states). The layout test now makes its own `build/<mode>/ui_layout_arm.lab`; the other eight lanes had passed, and the whole matrix was run again on the fixed commit. Core and API untouched.

## 5. The four scenarios, on the real window (`--assistant-acceptance`)

1. **A quick task, live** (the strip of `tests/fixtures/task`: a beam, a four-level ladder in a fraction of a second; the Box takes minutes per point, 114 minutes for a task): the sentence, clicked as a person does →
   *Delegate* → the engine works while the window draws → proposal *t 2 mm → 2.52 mm* (9 attempts, both requirements MEETS, CONVERGED / VERIFIED) → *Compare* → *Accept* → *Undo* → *Redo*; the journal makes the project unsaved
   with no revision moved, the window asks on closing, *Save* clears it.
2. **The task of the Box that the demo holds** (the thinnest wall, buckling at least 3 in the two tip-load cases: *tw, tf 1.4 mm → 1.44 mm*, nine attempts, `BRACKETED`), shown from the data the project persisted: nothing is
   run (no job, the content serial unchanged).
3. **The task of the demo that could not judge** (every load case: the axial compression requirement is UNDETERMINED at every thickness): `NOT_DETERMINABLE`, the core's text whole, the ways forward; *See its answer* opens
   the Result of that requirement.
4. **A scripted external agent** (`tests/fixtures/agent/task_agent.py`, no language model, a separate process on the public socket): it takes the waiting task over, tries two points, has the core judge each, proposes;
   the window shows *An agent is working* with *Stop it*, the session, the identity declared, each attempt as it is recorded, the same card for the proposal, the agent's draft in words (rejected: it was made on an older
   model), and the history attributes the acceptance to the identity it declared.
Holds for the screenshots: `tools/mac_window_shots.py tmp/ui3/acc -- build/release/lab --assistant-acceptance` (15 windows of Ergaster only).

## 6. Synchronisation with the DGX

**Waiting.** The owner has not declared 24D finished: no synchronisation was done and nothing was written on the DGX (its repository is at `4eec399` with its own uncommitted work; only a read and a scratch copy for the gcc
check were used). When the owner declares it, the procedure of Part S (rebase on the DGX head, `verify-fast` on both machines, `merge --ff-only`) and then C2 (the single contract of unsaved changes of 24D and the persistent
index of results, so that the verdicts of Study, Result and Assistant survive the reopening of a project) are the next work: the places are `LabApp.saved_serial` (one comparison in `lab_app_unsaved`) and the archive of
`results.c`.

## 7. Limits and open problems (to be read as such)
* **The journal has no clock.** "When" is the window's: an event the window saw (accept, reject, cancel, the apply or reject of a session) has its time; one of an earlier session says so. A timestamp in the run is a change of
  the core: proposed for 24D, not done here.
* **A proposal's verdicts are in the journal, not in the results archive.** *Compare* opens Result on the variant, which says who judged it and offers to solve it; solving is the existing background job (minutes on the Box).
  The archive is still in memory (UI-2 §6) until C2. (**Done in UI-4 v0.1**: the window's results are the project's, saved and found again on reopening; RESULT_STORE.md §9.)
* **The sentence has one variable.** The core allows three; a task made through the API with two or three is shown (the first variable in words, the others counted), run, and copied by *Run again as a copy*, but not edited in the sentence.
* **A task is run once** (24C): *Run again* is a copy with a new name. One local run at a time per host (the window and the API share it).
* **OpenAI and Anthropic** provider sessions are as before, "LIVE NOT TESTED" (AI_PROVIDERS.md); no model is built in, and the first screen offers none.
* **Identity is coordination, not authentication** (24C): the window says *declared, not verified* and nothing more.
* The Box was not run live (114 minutes on the DGX for the task of the demo); the live scenario uses the strip, the Box is shown from its persisted run.
* UI text is in English, as the rest of the application.
* **Roles used (global CLAUDE.md)**: Sonnet 5.5 alone; no `opus-architect` consultation and no `haiku-worker` delegation (no architectural block, no mechanical work worth delegating).
