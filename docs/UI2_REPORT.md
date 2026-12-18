# Phase UI-2 — Study and Result chapters in the new design, with the core's verdicts, variants and solves in the background

Mac mini (Apple M4, macOS 27, Metal), repository at `374b01b` (UI-1b integrated on both machines). Scope: the structural vertical slice of the Study and Result chapters (static, modal, linear
buckling, nonlinear arc-length) on the layout engine, the verdicts of the 24B core, variants, the solves of the 24B jobs, and the home "Needs attention" panel. The numerical core and the Engineering API
were **not** touched. Hand checklist: [UI2_USER_CHECKLIST.md](UI2_USER_CHECKLIST.md). Image: `tmp/ui2/before_after.png` (windows of Ergaster only).

## 1. What was done

### Part 0 — the long Mac runs
* **0.1 No sleep.** `tools/keep_awake.py` (caffeinate `-dimsu` tied to the run) is used by `make verify`, `verify-fast`, `verify-sequential` (Makefile `KEEP_AWAKE`), by `tools/run_acceptance.py`,
  `run_native_macos.py`, `validate.py`, `verify.py` and by the screenshot tools. `tests/test_keep_awake.py` checks that the assertion exists while the run lives and ends with it. (Cause found on the
  way: a sleeping display stops the display link and a step that waits for a frame times out.)
* **0.2 The flaky thermal acceptance** ("unit-aware edit through Command Core"). Root cause, reproduced (2 of 6 runs): a *real* BLUR sent by the operating system (another application taking the
  focus) dropped the focused field between the scripted step that focused it and the one that typed. `src/platform/native.c` no longer forwards real input to the application while an acceptance or a UI
  script is active (`lab_ux_active()`). No retry, no sleep. **30 consecutive runs green, then 20 more with the focus stolen every 0.2 s** (`tests/test_acceptance_isolation.py`, opt-in because it flashes
  Finder).

### Part A — the Study chapter (wireframe A3) — `src/app/study.c`, `questions.c`
* **Questions.** The chapter is a list of *questions* (a structural study plus its requirement and its evidence study, seen as one thing: `src/app/questions.c`). Chips under the toolbar: the questions
  that need attention first, then the rest; as many chips as fit the window width are shown and the remainder is **"N more"**, a menu grouped by part; **+ Ask a question**; **Other analyses** (mechanics, thermal, fluids,
  CFD keep their editors).
* **+ Ask a question**: *How strong is it? / How does it vibrate? / When does it buckle? / Where does it stop following a path?* (static, modal, buckling, nonlinear). It creates, in **one undo step**,
  the study, the region with the part's material, a fixed support at the start face, the load where it matters (across the weaker direction for a deflection, along the member for a buckling factor, none
  for a vibration), the limit and the evidence study; the question opens on its path bar. A nonlinear path follows a buckling question (it copies its idealization).
  A member much longer than it is thick (more than 8×) is idealized as a beam for every kind of question: a solid mesh of 1/8 of the length on a 2 mm strip does not converge (found by the acceptance;
  the buckling question already did it).
* **Compact assumption rows** in the inspector: Material, Support, Load, Limit, Mesh, each a one-line row that opens its editor; **Details** holds the solver, the tolerances and the convergence study.
  Raw records live only in the console and the API.
* **Graphics that guide** (UI-1 annotations): the support and the load are drawn on the model with labels; what is missing is a dashed ghost glyph (**"Load — click here"**, `lab_study_note_rect`);
  clicking it creates it. The **path bar** *Material → Support → Load → Run* has one primary button: the next step only.
* **Background solve.** *Run* starts the 24B jobs (`lab_job_start`): the field solve, then the convergence ladder (*Convergence study · level k of n*). The path bar becomes a readable progress
  (phase, fraction, elapsed) with **Cancel**; the rest of the window stays usable. When the run ends **while the person is on the Study chapter** the window passes to Result by itself (not if they
  were elsewhere or the run was cancelled or failed). The synchronous solve of the window was removed for migrated studies.
* **Coverage.** Migrated: structural static, modal, linear buckling, nonlinear arc-length (existing curves chart). **Declared as hosted** (they keep their old panels, reached through "Other analyses"
  and unchanged): thermal, fluids, CFD, electrical, mechanics, and the spatial heat FEM panel (`hosted_heat`).

### Part B — the Result chapter (wireframes A4, B4) — `src/app/result.c`, `result_view.c`
* **Order, top down**: core title of the verdict; verdict word and margin with its band on a bar against the limit (the tick is the limit, the square the value, the line the band); the **trust** as a
  label with the core's explanation; the scope (Verified / Not verified); then three or four key tiles (critical load, mass, …); then **Evidence** and **Details** (convergence study, solver, warnings),
  folded.
* **Model view** with the field that matters (the mode shape, shape only, amplitude declared arbitrary; the stress for a static question) and a legend sized by *Text size*.
* **Variants.** Top right **Baseline | Variant | Compare**. A variant not yet solved says *NOT_EVALUATED, no result of its own yet* and offers **Solve this variant**. **Compare**: two columns (verdict,
  margin, trust, mass, changed parameters). Bottom decision bar: **Keep the baseline** / **Use variant …**: the promotion is `LAB_PROMOTE_VARIANT` with the former baseline kept as the variant
  *Baseline r<rev>*, and **Undo the promotion** (or ⌘Z) restores everything (tested).
* The nonlinear curves chart is reused with honest termination (see R6).
* **All requirements**: every requirement of the project with its verdict, from every result the window keeps.

### Part C — the home
In Model, with nothing selected, the right pane is **Needs attention**: the core's own summary (`lab_verdicts` attention order: FAILS then UNDETERMINED by severity, then NOT_EVALUATED), each card with
verdict, confidence word, the core's title and **Open the answer** (goes to that question's Result). The strip of questions at the bottom shows each question with its real verdict (a word and a shape).

## 2. The results archive (what is handed to `lab_requirement_evaluate`)

The core judges a requirement from results somebody gives it through a lookup callback; evidence belongs to the session that computed it (`PHASE24B_HANDOFF.md`). The native window has no session, so it
keeps its own: `src/app/results.h/.c`.
* **One archive per open project**, capacity 48 results, filled **only** by the jobs of this window (the result of a job is taken once with `lab_job_take` and is immutable afterwards). Entries are kept
  by **the hash of the definition they were computed on** (`lab_definition_hash`, not by variant): the baseline, a variant equal to it and a promoted variant all find the same results.
* **Lookup.** Baseline: *non-strict* (a result of an earlier definition is still found and the core calls it **STALE**, which the window shows as such). Variant: *strict* (a missing cell is
  NOT_EVALUATED, never a borrowed result). The entries handed to the core are borrowed, never copied.
* **Staleness is the core's**: decided at read time by the hash; editing back (undo) makes a result valid again; a running job keeps working on the snapshot taken at its start (24B contract), and a
  banner says *The model changed…* while the job runs on an out-of-date definition.
* **Rules that follow from the core, visible in use**: adding a question (a study) changes the definition hash, so it stales the results computed before (said in the "Ask a question" menu); editing
  a limit or adding a variant does not.
* **No persistence**: the archive lives with the window. Reopening a project shows NOT_EVALUATED until the questions run again (a limit of this phase, §6).

## 3. The honesty rules and the tests that hold them

| Rule | How it is kept | Test (`tests/test_ui_rules.c` unless noted) |
|---|---|---|
| R1 verdict title only from the core | the title drawn is the string `lab_requirement_evaluate` returned; no verdict sentence composed by the interface; the sources of every UI file are scanned for forbidden words (*holds, safe, passes, OK…*) in literals | texts of 14 judged states in two themes, forbidden-word scan of the UI sources |
| R2 scope beside the verdict | Verified / Not verified under the verdict; in full where the verdict is not met, folded to two lines (*show every item*) only on a MEETS | text position/ordering on each state |
| R3 nothing green but MEETS | UNDETERMINED / NOT_EVALUATED / STALE use their own shape and the muted/amber role; green vertices counted over the **whole frame** (chips, bar, glyphs, strip) | green vertex count = 0 unless the state has a MEETS |
| R4 confidence word + explanation | the label of the core (`lab_confidence_name`) and its sentence, always together | text check on every judged state |
| R5 numbers through the core | every number comes from `lab_format_value`/the core formats; the UI-1 roundings (e.g. "20 mm") were removed; the sources are scanned for float format specifiers; no number on screen has more than 6 digits | source scan + digit count on every text |
| R6 partial/cancelled/stopped never look complete | a path stopped at a critical point, partial or cancelled says so in amber with its cause and is never a complete result; a cancelled ladder leaves the question NOT_EVALUATED / UNDETERMINED, never a verdict; an out-of-date result is STALE, not a verdict | partial path, stopped at a critical point, cancelled ladder (tests + study acceptance) |

Numbers of this run: `test_ui_rules` **602 assertions** over **14 judged states** in two themes; `test_hub` **69 checks**; `test_ui_layout` (extended to the new surfaces, every axis: 5 window sizes ×
3 appearances × 2 display scales × 2 text sizes) **65 migrated surfaces, 3 855 audited states, 33 217 assertions, zero violations** (including "study: forty questions" and "result: forty questions");
`test_ui_hosted` **35 states**, none worse than the baseline.

## 4. The solve in the background

Contract (`include/lab/job.h`, `src/app/results.h`): everything of the window runs on the authoritative thread; `lab_job_start` clones the definition before it returns; the worker touches nothing else;
the window may edit, undo, save and start other jobs while one runs; a result is judged against the live definition only when somebody asks.
`tests/test_ui_background.c` runs the real, long solve of the demo (the Box's ladder to level 2 of 4, 15+ s) with the Study chapter on screen:
* longest frame **0.96 ms** (release; 56.8 ms under ASan/UBSan, limit 100 ms), the window draws at the pace of a display;
* an edit during the solve (parameter `tw`) costs the window a few ms, marks the job stale, shows the banner; the undo makes it valid again;
* **cancel takes 0.025 s** from the click to CANCELLED, nothing is published for the ladder, the verdict is not a verdict (the field solve ended, the ladder did not).

## 5. End-to-end scenario and acceptance

`--study-acceptance` (`src/app/study_acceptance.c`, replaces `structural_acceptance.c`; **91 checks**, green) drives the real window: Study → demo Box → *lateral buckling* question → *Run* in the
background (progress, Cancel visible) → **Result opens** → **FAILS, margin 0.95, band 0.92–0.98, CONVERGED, not VERIFIED** → variant *Box 1.6 mm walls* → solve → **MEETS, margin > 1** → Compare →
**Use variant** → the baseline is the 1.6 mm box and the former baseline is the variant *Baseline r…* with no new solve → **Undo the promotion** → baseline fails again → Home lists the failure and
**Open the answer** goes to it. The same acceptance covers the nonlinear chart (Light/Dark, partial and stopped paths), both themes and the *Ask a question* flow (a modal question created,
run in the background, its Result opened, no limit given so no verdict, only numbers). The scenario uses buckling ladders of three coarse levels (9, 4.5, 2.25 mm; `tools/make_fast_demo.py`) so that each
solve takes about a minute and a half; the demo's real ladder (down to 1.25 mm) takes about seven minutes for each definition on the Mac.

## 6. Limits and open problems (to be read as such)
* **Hosted, not migrated**: thermal, fluids, CFD, electrical, mechanics (reached from "Other analyses", unchanged); the spatial heat FEM panel is kept through `hosted_heat`. Nonlinear paths have no
  judgeable requirement in the core, so they show numbers and the chart without a verdict.
* **The archive is not persisted**: a reopened project shows NOT_EVALUATED until the questions run again; 48 results at most (when full, the oldest result that is not for the definition on screen goes first, then the oldest of all).
* **Adding a question stales the earlier results** (the core's rule: a study is part of the definition hash); the menu says so. Editing a limit, or adding a variant, does not.
* The volume tile of the old result view was removed (no core value for it); thermal-stress and load-transferred results are not archived; the circuit voltages still use the editor's formats, not the
  core's.
* Beam sections created by the question are the bounding rectangle of the part (said in the assumptions, literal values); slender parts of any question are beams.
* UI text is in English (as the rest of the application).
* **Platform**: built and verified on the Mac with clang; `tools/check_gcc_on_dgx.sh` compiles the changed C files with the DGX's gcc 13 `-Werror` (scratch in `/data/lab/tmp/mac_cycle_ref/`): clean.
  ASan/UBSan: found and fixed a use after free in `lab_question_create` (project pointer read after the edits); `test_hub`, `test_ui_rules`, `test_ui_background`, `test_ui_layout` clean.
* **Verification (Part D).** `make verify-fast` PASS during the work (1 252 s, then 1 501 s after the last test changes). `make verify` once, at the end, on the clean commit `ce26a96`: **PASS, 147 steps in
  9 lanes (release, debug, sanitize, tsan; C suites, all workflows, native acceptance in both themes), 135.5 min wall on the Mac**; the only skips are the explicit ones of the platform (CUDA-only tests
  and the optional CUDA beam/shell equivalence, CUDA=0). Three problems of the *test infrastructure* on the Mac, found by the first full runs and fixed (core and API untouched): the lanes run `make -jN`,
  so the targets of this phase (`test-ui-rules`, `-layout`, `-background`) now each work on their own copy of the demo and the fixture's bar project is one per process; `test_ui_rules` took the demo
  from a path that only the release tree has; `test_agent_sessions` put its unix socket in `TMPDIR`, which the Makefile points inside the tree (a path longer than the 104 bytes of `sun_path` on
  macOS), so it now uses a short directory under `/tmp`; `tools/verify.py` no longer tries to copy a socket left in `.local`.
* **DGX synchronisation: done** after the owner declared 24C finished (DGX at `e4b901d`). The UI-2 commits were rebased on `e4b901d` (no conflicts; the only files touched by both sides were `Makefile` and `tools/validate.py`), `make verify-fast` passed on the Mac (1 262 s) and on the verification copy of the DGX (`/data/lab/tmp/mac_sync_check`, 1 496 s) at `4eec399`, then `merge --ff-only` on `/data/lab`; temporary ref and worktree removed. The first DGX attempt found two things fixed before the merge: the copy of the verification needs `.local/sysroot` for the Xvfb of the native acceptance, and the bar project of the test fixtures was named with the pid, whose seven digits on Linux tripped R5 (the name is drawn as the project title): it is named with letters now.
* **Roles used (global CLAUDE.md)**: Sonnet 5.5 alone; no `opus-architect` consultation and no `haiku-worker` delegation (no architectural block, no delegable mechanical work).
