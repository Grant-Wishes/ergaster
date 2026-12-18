# Ergaster design system

The visual language is restrained: cool neutral surfaces, blue selection, clear
mixed-case text, modest radii and purposeful use of color. Every theme reads from
one `LabDesign` token structure in `src/ui/design.c`.

## Tokens and themes

Tokens cover window, primary/secondary/raised surfaces, borders, text hierarchy,
accent/selection/hover/active, success/warning/error/info, viewport, major/minor
grid, axes, plotting series, solids, edges and ground shading. Layout metrics
include 4/8/12/24 spacing, 16-point padding, 32-point rows/controls, 6-point radius,
and 1-point borders. Body text is 16, small text 13, section title 17, heading 24,
monospace/numeric text 16 logical points. Specialized dense legacy panels retain
some explicit positions; this is a reusable subset, not a CSS implementation.

The top-right appearance control cycles System → Dark → Light. Changes apply at
runtime and save to the user's Ergaster state directory (`appearance.txt`),
not the project. macOS System follows effective application appearance every
frame. Linux System reads `LAB_SYSTEM_THEME=light`; otherwise it uses Dark.

Primary text exceeds 7:1 contrast on primary surfaces in both themes; secondary
text and selected labels exceed 4.5:1 in the tested token combinations. Warnings
also carry icons/text. Visible field focus, selection and keyboard traversal are
provided. Screen-reader support for custom controls, user-scalable type and
complete keyboard activation of non-field controls remain future work.

## Typography and icons

Inter is the UI face; JetBrains Mono (since ui7, before it Roboto Mono) is used for the readable model, code and numeric readouts.
Two font faces share one 2048 × 1024 R8 atlas (2 MiB). Glyphs are rasterized at 32
pixels and linearly filtered for the current 13–24 point hierarchy. Logical/pixel
conversion remains in the platform layer. This safely covers common 1× and 2×
body text, though large headings at 2× may need a higher atlas tier later.

Coverage includes Latin, Greek and selected engineering symbols. Unsupported
characters show an explicit replacement box. File storage, copy/paste and model
names still preserve their UTF-8 bytes. This is not a claim of full Unicode font
coverage or shaping. Bundled source revisions/licenses/hashes are documented in
`third_party/typography.json` and `DEPENDENCIES.md`.

The icons are the filled rounded set "B" chosen by the owner in ui7 (95 shapes: the 93 drawn for Ergaster
plus pause and step in the same style), kept as SVG files in `assets/icons` (24-unit grid,
`currentColor`, holes as real masks). `tools/generate_icons.py` (with `--check`) turns them into a C table of
paths, `src/ui/icons.generated.h`; `src/ui/icons.c` rasterises a shape the first time a size is drawn, at the
exact device pixel size, into the glyph atlas (fill by the non-zero or even-odd rule, round strokes, knock
layers for the holes, coverage from the signed distance at the pixel centre), and draws one quad in the colour
of the caller: crisp at 16, 20 and 24 points and white on the round buttons, with the theme's colours on light
and dark. No runtime asset or dependency; `tests/test_icons.c` checks the table, bounds, holes, the fill rules,
exact edges and areas at 16 points and the quad on the pixel grid. Workspace labels stay visible; non-obvious
buttons expose concise delayed tooltips.

## Fields, Inspector and navigation

Build presents a Part/Feature hierarchy with disclosure controls, icons, warning
state and selection. Its Inspector groups Transform, Geometry, Parameters and
Display appearance; XYZ position fits one row. CAD lengths show mm, areas mm²,
and volumes mm³. Quantity formatting avoids excessive digits. Electrical fields
show relevant V/A/Ω/F/H suffixes and accept compatible SI prefixes. Bare values
continue to mean the authoritative base unit. The underlying core remains SI
and double precision. Existing CAD expressions retain their own dimensional
parser. Some mechanics/solver fields still show explicitly labelled SI values.

Build, Wire, Code, Simulate, Analyze and Agent are coordinated views of one
project. The footer shows status and saved/changed state; verbose logs are hidden
until requested. Top-level actions have icons and tooltips. Context actions stay
within their relevant workspace.

## UI-1 tokens and components

`LabDesign` gained the tokens of the new visual language, shared by Dark and Light: type scale (see UI-1b below), grid of 4 (4, 8, 12, 16, 24, 32, 48), controls 28 / 32 / 40, radii 8 (controls) and 12 (cards), the toolbar and status heights, the primary
action colour and its hover and pressed states, the scrim, and tinted backgrounds for success, warning, error, information and neutral. Status is never colour alone: the kit always draws a word
(`lab_kit_status`: Not set, Ready, Running, Done, Needs a look, Failed; `lab_kit_trust`: Verified, Reliable, Indicative, Doubtful, with a four-segment meter). `lab_kit_gallery` draws every component in its
states (`LAB_UX_GALLERY=1 build/release/lab` shows it); it is audited at every size by `test_layout`.

## UI-1b typography

Inter (text) and JetBrains Mono (the readable model, numbers in fields and tables, code; Roboto Mono until ui7), both OFL, bundled in `assets/fonts` with their licences and pinned in
`third_party/typography.json`. The owner compared Inter with a corrected renderer against IBM Plex Sans with the same corrections and chose Inter (the alternative was not kept in the tree); in ui7 he chose
Inter + JetBrains Mono over IBM Plex and Geist.

* **Sizes are em sizes.** A token of 14 draws a 14-point em. (Until UI-1b the rasteriser took the size as a line height: Inter was drawn at 83 % and Roboto Mono at 76 % of the declared size.) Scale: display 30, title 20,
  headline 16, body 14, caption 13 (the floor: no text is drawn smaller), mono 14; lead 1.35. With the **Large** text size: 34 / 24 / 18 / 16 / 15 / 16, controls 32 / 36 / 44, pills and rows 28, toolbar 48, columns 14 % wider.
  The setting is persisted (`text_size.txt` next to `appearance.txt`), reachable from the settings popover and from Find or ask, and is one more axis of `tests/test_ui_layout.c`.
* **Weights.** Regular for running text; medium for short labels (buttons, chips, pills, status words, values) and for every muted text; semibold for headings, section titles and the selected segment. JetBrains Mono
  is bundled as static Regular, Medium and SemiBold files and every weight is drawn from its own file. Inter is the variable file and the rasteriser reads its default instance (the regular), so its weights are synthesised
  by widening the stems by a fraction of the em at the device size (medium 1.1 %, semibold 2.4 %), with the matching extra advance; static `Inter-Medium.ttf` and `Inter-SemiBold.ttf` placed in `assets/fonts` would be
  used instead without a code change (`src/render/font.c`, one slot per face and weight).
* **Tracking** follows Inter's dynamic metrics (`-0.0223 + 0.185 e^(-0.1745 size)` em).
* **Rendering** (`src/render/font.c`): every glyph is rasterised on demand at the exact device size of the display it is drawn on (no atlas scaled down), the baseline is on a pixel row, the pen on a pixel column
  below 18 device pixels (a quarter of a pixel above), the x-height is brought to a whole number of pixels (light vertical hinting), and the coverage goes through a curve chosen by the polarity of the text (light on
  dark is lifted) because the framebuffer blends in the gamma encoding. Quads are whole device pixels with texel-exact coordinates (`test_design` checks it at scale 1 and 2). Characters missing from a face come from the other.
* **Contrast.** Every foreground token reaches 4.5:1 on every background it is drawn on, disabled text and control borders 3:1, in both themes (`test_design`, `contrast_tokens`).

## UI-1b Circuit and Code

The Circuit and Code sections of the Model chapter follow the pattern of Shape: source list, a centre that is the thing itself (the schematic drawn under the tree, or the code editor), a short inspector with
**Details**, the strip of questions. Patterns introduced: a floating palette that **highlights the natural next step** and says it in one sentence; **warnings on the thing**, not in lists (dashed open component,
ringed open terminals, "Floating" and "No source" pills on the schematic); **diagnostics in the code** (`LAB_NODE_CODE`, `lab_ui_text_diagnostic`: squiggle, gutter dot and message after the line) repeated once in a
banner; a reference or a choice is a **chip that names the current value and steps to the next on click** (`lab_model_choice_row`); the wiring of a controller is a table of rows that say what each pin reads or drives.
See `docs/UI1B_REPORT.md` §4.
