# Ergaster UI architecture

The engineering model and Command Core remain authoritative. Presentation is a
view of that model: workspace selection, camera, focus, panel widths, hover,
sections and local appearance never become engineering records.

```
C17 engineering core → workspace presentation → design tokens
→ project-owned layout/widgets → Ergaster canvas → Sokol → Metal / OpenGL
```

`src/app/presentation.c` owns workspace names/icons, coordinated selection,
canonical camera views and framing. Existing workspace modules own their domain
Inspectors. `include/lab/design.h` supplies tokens, row/column layouts, inset,
equal cells, remaining space, constrained shell and plot transforms. The shell
has a project pane, workspace, Inspector and quiet status strip. Drag the two
vertical separators to resize panes. Console/log output is collapsible (Cmd+L).
The supported minimum editing size is **1280 × 720 logical points**; smaller
windows remain resizable but dense legacy Inspectors are not fully responsive.

`LabUi` stores ephemeral focus, cursor/anchor, sections and tooltip state. Widgets
include rounded text/icon buttons, toggles, tree rows, collapsible sections,
single-line fields and multiline/code fields. Registered control rectangles let
native acceptance click the actual rendered control rather than obsolete global
coordinates. This registry is not an accessibility tree or alternate frontend.

Tab/Shift+Tab traverse rendered fields. Enter submits through Command Core;
Escape abandons focus; Shift+Enter adds a newline to multiline input. Arrow keys,
Home/End, selection, UTF-8 deletion, clipboard and page/scroll navigation share
one implementation. UTF-8 storage is maintained, but grapheme clusters, IME
composition, bidirectional text and advanced shaping are not implemented.

Opening another project prepares its editor, CAD cache, writer ownership and API
host before replacing the current view. Unsaved changes must first be saved.
Failures retain the old project. API drafts and simulation snapshots remain
isolated from the live editor; Apply is one undoable command.

The renderer batches triangles for geometry, vector icons, widget shapes and
antialiased glyphs. `font.c` is the sole stb_truetype boundary, and only loads
trusted bundled fonts. Cocoa appearance, native file dialogs, clipboard and
Metal setup stay in platform code. Linux retains its existing Sokol/GL backend.
No platform API is called by core or UI modules.

## UI-1: one workbench, four chapters (layout engine, layers, hosting)

The six workspaces are no longer the navigation. A toolbar built with the layout engine carries the project and its save state, the chapter control **Model · Study · Result · Assistant**, Find or ask
(Cmd-K: objects, studies, commands and settings, no AI), undo/redo and settings. Model has the sections Shape, Circuit and Code (the former BUILD, WIRE, CODE); Study hosts SIMULATE, Result hosts ANALYZE,
Assistant hosts AGENT. `LabWorkspace` remains the internal key of the surfaces that are still drawn by the old editors (*hosted*: they keep their coordinates inside the region the shell leaves them, clipped
above the status bar). Surfaces built with the engine (*migrated*) are the toolbar, the popovers, the palette and Model > Shape.

* `src/ui/layout.c` (`include/lab/layout.h`): a box tree declared every frame (row, column, stack; fixed, content-sized and growing sizes; min/max; padding; gap; alignment; text with ellipsis and tooltip
  or wrapping; scroll containers), laid out, resolved against explicit **layers** (base, HUD, popover, modal, tooltip) and drawn inside one call, `lab_tree_run`, so the result of a click is known in the
  same frame. All edges are snapped to the device pixel grid (scale 1 or 2). Overlays are placed by a rule (anchor, side, flip) and clamped inside the window.
* Layers apply to every widget, migrated or not: `lab_ui_hit` / `lab_ui_press` test the point where a press began against the rectangles of the previous frame's blockers, an open overlay takes the
  press, the wheel and (modal) the keyboard away from the old cascades, a press outside the topmost popover closes it and is swallowed, Esc closes it first. UP, MOVE and BLUR always pass.
* `src/ui/kit.c`: the component kit (buttons with one primary per surface, segmented control, chips, cards, inspector rows, quantity fields with units, banners, status and trust indicators, popovers),
  `src/ui/annotate.c`: dimensions and labels anchored to the 3D viewport with collision handling and hit testing.
* The frame has two trees: the base tree is declared before the hosted editors draw (they need the rectangles it leaves), the overlay tree after them. `tools/ui_shots.py` and `src/app/ui_driver.c`
  (`LAB_UX_SCRIPT`) script real sessions and capture only the window of the application that was started.
* Tests: `test_layout` (engine and the component gallery), `test_annotate`, `test_ui_layout` (**hard gate**: every migrated surface at 1024×640, 1280×800, 1440×900, 1920×1080, 2560×1440, in Dark, Light
  and System, at scale 1 and 2: no sibling overlap, nothing outside the window, no text cut without an ellipsis from the draw log, nothing under the status bar or the console, nothing below its minimum size,
  every edge on the pixel grid, one primary action per surface), `test_ui_hosted` (hosted surfaces may not get worse than the committed baseline) and the native family `--shell-acceptance`.
  Details and limits: [UI1_REPORT.md](UI1_REPORT.md).

## UI-4: the two-pane screen (the model as text)

A person starts on one screen: a thin top bar, the project as readable text at the left (tabs model, notes, assistant), the 3D scene
at the right with three round buttons (▶ run every question, + add, ⋯ more). The four chapters of UI-1..3 are its advanced view
(⋯ → Advanced, back with "‹ Simple view"); `LabApp.simple` says which one is on show, and the scripted families of the earlier
phases start on the chapters. The text pane is a custom leaf of the layout engine with its own document model (`src/ui/textdoc.c`,
`src/ui/textpane.c`): focus is a literal id (7400 model, 7401 notes) like the console's, the press is claimed in the draw, the
keyboard and the wheel go through `lab_readable_event`, the clipboard of the platform through `lab_readable_selection` /
`lab_readable_paste` (any length). Live sync, apply on pause and the merge are described in [READABLE_MODEL.md](READABLE_MODEL.md).
Gate: the `simple:` surfaces of `test_ui_layout` (the same five sizes, three appearances, two scales and two text sizes), the unit
test `test_textdoc`, and `python3 tools/mac_window_shots.py tmp/ui4 -- build/release/lab --readable-acceptance`.
Step 4a gives the screen the look of the mockups (its own palette, `LabSimpleStyle`; the layout engine takes an explicit text colour, fill, hover fill and
outline per node for it), folding in the pane, the scene drawn by `src/app/readable_scene.c` (no grid; supports, loads, the selection, the card of an object,
the result with its legend and card), and the + library (`src/app/readable_library.c`). Gate: the new `simple:` and `popover: simple,` surfaces of
`test_ui_layout`, the folding tests of `test_textdoc`, and `python3 tools/mac_window_shots.py tmp/ui4b -- build/release/lab --readable-acceptance` with
`LAB_UX_SIZE=1440x900` (the window then floats at that size; `tools/mac_window_id.swift` accepts its floating level).
Step 4b: who changed the model (a word in the gutter of the changed lines and a tooltip, the recent changes under ⋯), an agent's isolated draft shown as a
read-only diff with Accept and Reject (`src/app/readable_review.c`), the notes and the comments in the sidecar `readable.notes` (`src/app/readable_notes.c`,
`src/text/comments.c`), the clipped stress scale, and the top bar without SHARE, Docs and the appearance (under ⋯ → SETTINGS). Gate: the new `simple:` surfaces
of `test_ui_layout`, `test_textdoc`, `test_readable`, and `python3 tools/mac_window_shots.py tmp/ui4c -- build/release/lab --readable-acceptance` with
`LAB_UX_SIZE=1440x900`.
Step 4c (the owner's notes on 4b): Agent changes, ask before applying or apply automatically (the host's own `draft.commit` / `draft.discard` once the agent
is quiet, the API unchanged), `Agent: none`, a bottom line that speaks only of what the person did not see happen, and a view cube at the top right of the
scene. Gate: the new `simple:` surfaces of `test_ui_layout`, and `python3 tools/mac_window_shots.py tmp/ui4d -- build/release/lab --readable-acceptance` with
`LAB_UX_SIZE=1440x900`.
Step 4e: the sketch mode of the scene (`src/app/readable_sketch.c`, its geometry in `src/app/sketch_tools.c`): + → Profile (sketch) or "edit sketch", the plane (a base
plane, a plane of the part, or a flat face that gets an offset plane), a bar of round buttons (line/polyline, rectangle, circle, arc, fillet, chamfer, dimension,
construction, Done), snapping with a marker and guides, typed sizes, the validity of the profile on the bottom line, Done as one undo step and a prompt to Extrude,
Revolve or Cut through; the session is a list of actions replayed on a fork of the live model (its own undo, rebuilt when the model moves). Agent changes no longer
finish an agent's session: the window applies the draft and the session goes on (`lab_agent_draft_apply`). Gate: the unit tests, the end-to-end run and the `sketch`
surfaces of `test_ui_layout`, and `python3 tools/mac_window_shots.py tmp/ui4e -- build/release/lab --readable-acceptance` with `LAB_UX_SIZE=1440x900`
(`LAB_READABLE_SKETCH_ONLY=1` runs the sketch part alone).
v0.1 (READABLE_MODEL.md, "v0.1: the three gaps"): the results archive of the window (`src/app/results.c`) is a view of the project's result store, so verdicts and the field
come back when a project is reopened (RESULT_STORE.md §9); `--cad-acceptance` reaches the Model chapter through ⋯ → ADVANCED and waits out a resize by the window manager;
`Agent: external` while a program is connected to the API socket; `LAB_CAPTURE_SELF=1` makes the holds and the `shot` of `LAB_UX_SCRIPT` write the frame as a PNG from an
offscreen pass (`src/platform/native.c`, `lab_native_save_texture_png`), for windows kept on a hidden workspace; coding agents on the running window: AGENTS_QUICKSTART.md.
ui6 (READABLE_MODEL.md, "ui6: the owner's hands-on review"): no useless text on the two-pane screen (no sublines or disclaimers in its menus; explanations are tooltips); a view cube that
orbits when dragged and snaps to a face, an edge or a corner when clicked (eased; ⌂ home); tooltips hidden by a press or a menu that opens until the pointer leaves (`src/ui/ui.c`); the Agent
menu None / API; short Assistant settings; the assistant tab as a list of one-line rows with one card at a time. Gate: `test_ui_layout` and `--readable-acceptance` (`tmp/ui6`).
