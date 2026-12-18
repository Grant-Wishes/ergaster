# Phase UI-1 — the foundations of the new interface

Mac mini (Apple M4, macOS 27, Metal), repository at `d45b172` plus the commits listed in the last section. Scope: the layout engine, the component kit and visual language, the chapter structure
(Model · Study · Result · Assistant), and the Model chapter (section Shape) built on them. The numerical core and the Engineering API were not touched. Concept A of `tmp/ux_audit/UX_AUDIT.md` was
the target; the principles P1–P9 are the acceptance criteria. Hand checklist: [UI1_USER_CHECKLIST.md](UI1_USER_CHECKLIST.md). Before/after: `tmp/ui1/before_after.png`, pairs in `tmp/ui1/screens/pairs/`.

## 1. What was built

| Part | Where | What |
|---|---|---|
| A. Layout engine | `src/ui/layout.c`, `include/lab/layout.h` | Box tree per frame: row, column, stack; fixed, content-sized and growing sizes (basis 0 growth, so a centred control stays centred); min/max, padding, gap, alignment; text measured with the same function that draws it, with ellipsis (readable minimum) plus a tooltip with the full text, or wrapped; scroll containers (declared, bounded state, quantised offsets, overlay scrollbar); layers with placement rules; input resolved in the same call that draws (no one-frame latency); edges snapped to the device pixel grid at scale 1 and 2. |
| A2. Layers and input | `src/ui/ui.c`, `include/lab/ui.h` | Every old widget goes through `lab_ui_hit` / `lab_ui_press`; a press is tested at the point where it began; the previous frame's blockers take input away from lower layers; an open overlay owns Esc, the wheel and, if modal, the keyboard; a press outside the topmost popover closes it and is swallowed; UP, MOVE and BLUR are never swallowed; an overlay opened in a frame takes no input in that frame. The registry records layer and visibility and `lab_ui_find` prefers a control that can be clicked. |
| A3. Invariants | `lab_tree_audit`, `tests/test_ui_layout.c` | Overlap of siblings, child escaping its parent, outside the window, under the status bar or console, text cut (from the canvas draw log, not from layout flags), below minimum size, off the pixel grid, tree overflow, more than one primary action per surface. Hard gate (below). |
| B. Tokens and kit | `include/lab/design.h`, `src/ui/design.c`, `src/ui/kit.c` | Type scale, grid of 4, control heights, radii, semantic colours for Dark and Light; primary / secondary / tertiary / danger buttons, segmented control, chips (dashed when missing), pills, cards, metric tiles, inspector rows, quantity fields with units, banners, status indicator and trust indicator (always with a word), popover. `lab_kit_gallery` shows all of them. |
| B. Annotations | `src/ui/annotate.c` | Dimensions, labels and callouts anchored to world points: deterministic placement without overlaps, away from the palette, inside the viewport, hidden when they cannot be placed unless pinned, hit-testing for selection. |
| C. Structure | `src/app/shell.c`, `src/app/studies.c` | Toolbar (project and save state; Model · Study · Result · Assistant; Find or ask, undo, redo, settings); Model has the sections Shape, Circuit, Code; settings and project popovers; Find or ask (Cmd-K) over objects, studies, commands and settings with no AI, one Esc to close, a last row that only opens the Assistant. |
| D. Model chapter | `src/app/model.c` | Source list (Shape / Circuit / Code / Systems, two levels), the model in the middle, floating palette that highlights the natural next step (Sketch after a part, Extrude after a closed sketch), view pill, dimensions on the model, short inspector, Details (expressions, named dimensions, provenance, the sketch solver in plain words), home with "Needs attention" and the strip of questions with overflow. |

### Design of the layout engine
It follows `tmp/ui1/LAYOUT_DESIGN.md`, reviewed by Opus before implementation. The review changed the design in thirteen places; the ones that mattered: clicks are tested against the point of the press and never
against the current mouse; UP is never swallowed (a drag must be able to end over an overlay); dismissal is decided at the start of the frame from the overlay drawn in the previous one, before any widget sees the press;
an overlay opened in a frame gets no input until the next one; two trees per frame (the base tree before the hosted editors, which need the rectangles it leaves; the overlay tree after them); growth with
basis 0 and a declared readable minimum for ellipsis; measure and draw share one text function with the 13-point floor; edges (not sizes) are snapped, after the scroll offset, and content sizes are rounded up
to the grid (a text that fits to the hundredth of a point must not grow an ellipsis through rounding: found by screenshot, then fixed in the engine); TEXT_CUT is checked from the draw log; hashed ids use the
high bit so they never collide with the literal ids of old code; a mutation fixture proves the gate can fail; hosted surfaces are gated as non-regression.

### Retina
All geometry is in logical points and snapped to the device grid at the scale the platform reports (`display_scale`, set from `sapp_dpi_scale()` each frame); the tests run every migrated surface at scale 1 and 2.
**Not validated on a 2× display** (none available): glyphs come from a 32-pixel atlas, so Title and Display sizes are slightly soft at 2×; a larger atlas tier and a static SemiBold face are in the UI-2 plan.
Semibold is simulated (the same glyphs twice, a third of a point apart).

## 2. Numbers

| | |
|---|---|
| New code | layout engine 591 lines, kit 174, annotations 120, shell 279, Model chapter 560, studies 37, UI driver 64, shell acceptance 61; tests 289 (`test_layout`), 104 (`test_ui_layout`), 62 (`test_ui_hosted`), 48 (`test_annotate`) |
| Removed | the legacy CAD surface (`cad_editor.c` 41 KB → 21 KB), the old top bar with its literal coordinates, the View-settings overlay |
| `test_layout` | 168 assertions: geometry, symmetric toolbar centre, shrink and ellipsis, wrapping, scroll, layers and click-through, legacy widgets under a layer, Retina grid, a Model-shaped screen at 5 sizes × 2 scales × 2 themes × 2 content sets, the component gallery at 4 sizes × 2 scales, the mutation fixture |
| `test_ui_layout` (hard gate) | **20 migrated surfaces, 575 audited states** (5 window sizes × 3 appearances × 2 scales), 87 063 nodes and 33 852 texts audited, 2 473 assertions, zero violations; the gate fails on a deliberately broken tree |
| `test_ui_hosted` | 75 hosted states (13 surfaces × 5 sizes + extras) against a committed baseline of cut, outside-window and under-status text: they may go down, never up |
| Native acceptance | 9 families × 3 appearances = 27 runs on the real Cocoa/Metal window, all pass (foundation 31, **shell 29 (new)**, CAD 50, mechanics 58, electrical 109, agent 16, thermal 22, structural 144, fluid 47 checks) |
| `make test` | passes on the Mac (CUDA-only tests skipped explicitly: 5, counted by the target) |
| Sanitizers | the UI tests (`test_layout`, `test_annotate`, `test_ui_layout`, `test_ui_hosted`, `test_geometry_ui`, `test_design`) are clean under ASan + UBSan |

## 3. Migrated and hosted

| Surface | State |
|---|---|
| Toolbar, chapter control, undo/redo, project and settings popovers, Find or ask | **migrated** (layout engine; hard gate) |
| Model > Shape: source list, palette, view pill, dimensions, inspector, Details, strip of questions, popovers | **migrated** |
| Model > Circuit (WIRE editor), Model > Code (CODE editor), thermal and fluid networks (BUILD panels) | **hosted**, to migrate; reached from the source list, the way back is the breadcrumb in the toolbar |
| Study (SIMULATE: mechanics, structural, thermal, fluids) | **hosted**, to migrate in UI-2 (depends on the requirements and variants of phase 24B) |
| Result (ANALYZE) | **hosted**, to migrate in UI-2 |
| Assistant (AGENT) | **hosted**, to migrate in the phase of the Assistant |
| BUILD with the entity inspector (`cad_mode` off) | kept only for the foundation acceptance; no user path reaches it any more |
| Status bar and console | unchanged (drawn by the shell, outside the gated region; the gate keeps everything else out of it) |

Hosted editors keep their own coordinates, now clipped above the status bar and the console: a control that does not fit is clipped (and cannot be clicked), never painted over.

## 4. Defects L1–L22 and how each was closed

| # | How |
|---|---|
| L1 click through an overlay | A2: layers for every widget, press tested at its origin. `test_layout` (legacy widgets under a layer), `shell-acceptance` step 7–8, screenshot pair 2 |
| L2 popover stays open over the Inspector | The settings panel is a popover anchored to the gear: Esc and outside click close it; Reload moved to the project menu and closes it |
| L3 legacy entity inspector reachable | Removed from the user path (only the foundation acceptance uses it) |
| L4 chart footnotes under the status bar | Both footnote lines are inside the pane; hosted baseline: 0 cut at 1280×800 and above |
| L5 history plot over the legend | Result view re-spaced (view −50, plot −154); screenshot pair 7 |
| L6 CFD toolbar hole | The row closes ranks; Cancel only in Study |
| L7 Thermal shows the mechanics context | Own node list and run buttons only; a truthful, actionable empty result |
| L8 study navigation overflow | Advanced pinned under the list, visible scrollbar thumb, no control outside the window (clip) |
| L9 duplicate result labels | `· run N` when one study and revision have several results |
| L10 WIRE fields under the status bar | Hosted editors clipped above the status bar; `test_ui_hosted` under_status = 0 |
| L11 narrow windows | Chapters adapt (engine); hosted panes clipped; the documented minimum is unchanged (1280×720) and the gate also runs at 1024×640 |
| L12 workflow list navigates and acts | Study, Material, Support, Load navigate; Mesh, Solve, Verify only report done / not done (their buttons are above the model) |
| L13 "-0 mm" | Normalised where the expression is built |
| L14 "ARC", "REFS" | Gone with the old tool buttons ("Arc", "Construction geometry") |
| L15 "Previ…", "Normals…" | Widened and relabelled |
| L16 WIRE "Simulate" button | "Open in Study" |
| L17 measure readout | A label on the model with the digits the evidence supports ("20 mm") |
| L18 AGENT stale text, session without credentials | The right pane states what the chosen provider needs and what leaves the machine; Run refuses without model and key |
| L19 discarded / applied agent states | **Not a UI defect**: the states come from the agent core. Phase 24A-A on the DGX ("applied and rejected outcomes are final") closes it; it takes effect at integration |
| L20 Fluids/Thermal floating toggles | Rows "Thermal network", "Fluid network" in the source list |
| L21 raw `%.17g` under the formatted value | One draw: the editor keeps the raw text, the field draws the formatted one |
| L22 internal wording in the status strip | Plain wording; the original message stays in the console log |

## 5. Deviations and limits
* **The strip of questions is at the bottom of the workspace**, as in wireframe A1, not under the toolbar as the brief's wording suggests; moving it is one declaration.
* There are no verdicts, requirements or trust levels yet: the Model home shows the studies with their real state (Not solved, Solved, Solved with warnings, Solved earlier). The status, trust, pill and banner components exist and are in the gallery; the data arrives with 24B.
* Mass is shown only when the part has a material with a density (the demo box has none: the screen says so).
* The Study and Result chapters still contain the old record forms and charts (hosted); the Circuit and Code editors keep their own side panes. Retina and real mouse feel (trackpad, splitters, hover tooltips timing) are
  covered by the hand checklist, not by automation.
* gcc `-Werror` and the CUDA build were **not** run (no gcc on the Mac, the DGX is busy): see the synchronisation status. Clang builds with `-Wall -Wextra -Wpedantic -Werror`, release, debug and sanitizers.
* `make verify` is defined on the DGX main (Phase 24A-B), not in this tree: here "done" was `make test`, `make debug`, the native families in three appearances and the sanitizer UI tests; the complete
  `tools/validate.py` matrix runs at integration.

## 6. How to see and reproduce
```sh
python3 tools/ui_shots.py tools/ui_scenes/model_tour.txt tmp/out --project examples/nonlinear-arc-length-demo.lab   # scripted session, captures only the window of that process
LAB_UX_GALLERY=1 build/release/lab                                                                                    # every component in its states
make test-ui-layout test-ui-hosted test-layout test-annotate                                                          # the gates
python3 tools/run_native_macos.py build/release/lab --shell-acceptance                                                # the shell on the real window
build/release/test_ui_hosted --write                                                                                   # ratchet the hosted baseline after a deliberate improvement
```
Scenes are in `tools/ui_scenes/`. Commands of the script: wait, click "Label", clickxy, move, scroll, theme, key, text, field, point, drag, console, shot, quit; every shot also writes the registry of controls, every
text drawn with its clip, and the audit of the shell tree.

## 7. Plan for UI-2
1. **Study**: one strip of questions per physics ("Will it hold? How does it vibrate? Where does it buckle?…"), assumption chips, ghost supports and loads on the model (the annotation system is ready), one accent action naming the next step, non-blocking solves with progress and cancel (the observer exists).
2. **Result**: verdict, margin and trust first (needs the requirement record, verdicts and variants of 24B), the numbers and the evidence table one click away, the equilibrium-path chart with its sentence ("buckles at 1.005 × the applied load…") and the technical tests in Details.
3. **Circuit and Code** migrated onto the engine and the kit; the device palette moves into the source list's add menu; DC solve draws voltages on the schematic.
4. Typography: static SemiBold, a Display tier with a larger atlas, a 2× validation on real hardware.
5. Retire the hosted record editors (structural, mechanics, thermal, fluids), then the old widget calls; drive `test_ui_hosted` to zero.
6. The Assistant: a task record, an outcome summary, the engine chosen by the owner among the options of the audit (§C.3).

## 8. Roles and commits
`opus-architect` reviewed the design of the layout engine before it was implemented (its report changed the design, §1). `haiku-worker` was not used: the steps were shorter to do and verify directly.
Commits: see `tmp/ui1/SUMMARY.md`. Synchronisation with the DGX: **pending** (the DGX was not idle: an active Claude Code session and a running validation); nothing was pushed or merged on it.
