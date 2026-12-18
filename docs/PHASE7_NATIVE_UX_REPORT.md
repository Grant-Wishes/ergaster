# Phase 7 — Native UX and visual system

Date: 2026-10-13. Status: **ready for user hands-on UX review** on the tested
native Apple Silicon / 1× configuration. This phase evolves the existing custom
UI and renderer; the C17 engineering model, Command Core and scientific domains
remain intact. No second frontend or GUI toolkit was introduced.

The starting repository was clean on `main` at the accepted Phase 6B baseline
`330eddca90095fb5dd265339439d1f209c78918d`. Work used the existing
`laboratory-phase6-ready` checkout, without creating a duplicate repository.

Host: Darwin, macOS 27.0.1 (26A434), Apple M4 / arm64, Apple Clang 21.0.0
(`clang-2100.3.34.2`), installed Command Line Tools and native Apple SDK.
Actual application diagnostics report `GPU: Metal / Apple M4`. The system reports
Metal 4 support. Both attached 1920 × 1080 monitors use 1× backing scale.
**Retina remains implemented / awaiting real 2× validation.**

## TYPOGRAPHY

Inter replaces the crude uppercase-style presentation; Roboto Mono serves code
and numeric readouts. Antialiased glyphs use the project-owned font API and one
2048 × 1024 R8 texture, 2 MiB, with 32-pixel rasterization. Logical sizes are
body 16, small 13, section title 17, heading 24 and mono/numeric 16. Visual review
covered mixed-case labels, units, selected fields, plots and code in both themes.

UTF-8 storage and clipboard semantics are preserved. Latin, Greek and selected
engineering symbols are covered; unavailable glyphs visibly use a replacement
box. This is not full Unicode shaping, CJK coverage, IME, bidi or grapheme support.
Body text scales safely through the existing logical/framebuffer boundary;
larger 2× headings may benefit from a future higher-resolution atlas tier.

The first full sanitizer run exposed a global-buffer-overflow in the interaction
between multi-range packing and stb missing-glyph aliasing. The font boundary now
flattens the 448 requested code points into one explicit packing range, preserving
valid relative glyph indices. The vendor file was not patched, and tests were not
weakened. The font test, full sanitizer suite and native sanitized Agent workflow
then passed.

## ICONS

36 original Ergaster vector icons share a 24-unit coordinate system. Workspace,
file, history, editing, playback, visibility, settings, warning and Inspector
actions use scalable geometry. There is no icon font, atlas, external icon set or
third-party icon license. Source is `src/ui/icons.c`, part of the project-owned
code. Labels remain where helpful, and non-obvious actions have delayed tooltips.

## THEMES

Dark, Light and System switch at runtime. The choice persists in local
`appearance.txt`, outside engineering project files. macOS System reads effective
application appearance each frame; the observed System mode resolved to Light.
The same widgets, plots, schematic and viewport consume theme tokens. Linux
System uses the documented `LAB_SYSTEM_THEME=light` preference, otherwise Dark.
No operating-system appearance setting was changed to manufacture a test.

## DESIGN TOKENS

`LabDesign` centralizes surfaces, borders, text hierarchy, accent, selection,
hover, semantic status, axes, grids, plot series and overlay colors. Shared metrics
provide 4/8/12/24 spacing, 16-point padding, 32-point standard controls, 6-point
radii and 1-point borders. Tested primary-text combinations exceed 7:1 contrast;
secondary text and selected labels exceed 4.5:1 on their tested surfaces.
Dense legacy panels still contain some explicit positioning and smaller controls.

## LAYOUT

Reusable rows, columns, inset, equal cells, remaining space and constrained shell
calculations replace repeated ad hoc placement in the updated views. The shell
keeps project navigation, workspace, Inspector and quiet status separate. Both
vertical splitters resize panels; the console is collapsible with Command-L.

The documented minimum editing size is **1280 × 720 logical points**. Native
review used 1280 × 800 content and window zoom to 1920 × 1022 content, then back.
The viewport and panels resized correctly; a pane splitter was dragged out and
back. Layout tests include narrower 900- and 320-point bounds, but these are not a
claim of usable full engineering editing at those widths.

## WIDGETS

Shared widgets include rounded text/icon buttons, toggles, tree rows, collapsible
sections, text/unit fields, multiline editor primitives, tooltips and splitters.
UI focus, caret, anchor, hover and section state remain separate from engineering
records. Registered rendered-control rectangles let acceptance tests find actual
controls after toolbar rearrangement; the engineering assertions remain intact.

Tab/Shift-Tab traverse rendered fields. Enter validates, Escape leaves editing,
and Shift-Enter inserts a code newline. Arrow/Home/End movement, UTF-8 deletion,
selection, clipboard and scrolling share one implementation. Command shortcuts
retain macOS semantics. Real native checks included text selection, Save and the
Command-O file chooser, opening both the original golden-derived project and
the extended review assembly successfully.

## WORKSPACE NAVIGATION

Build, Wire, Code, Simulate, Analyze and Agent have icon-plus-label navigation
with clear selected state. Contextual actions stay in their workspace. The footer
shows concise status and saved/changed state; verbose console output is optional.
The Build tree uses disclosure, icons, selection and feature hierarchy rather
than whitespace alone. Scene/mechanics and Part/features remain distinct views.

## INSPECTOR

The CAD Inspector groups Transform, Geometry, Parameters, Add parameter and
Display appearance into sections. XYZ position fits one row; lengths display mm,
area mm² and volume mm³. Unit formatting and parsing preserve authoritative SI
double precision and existing dimensional expressions. Electrical properties
show appropriate V/A/Ω/F/H suffixes and accept supported prefixes. Mechanics and
solver Inspectors retain some explicitly labeled raw SI fields and dense text.

Neutral, Graphite and Blue are visual appearance presets, separate from physical
material. All authoritative edits continue through Command Core. Opening a new
project prepares ownership, editor/cache and API state before replacing the old
view; failure rollback is tested, and unsaved work must be saved first.

## VIEWPORT

The real native Metal renderer uses four-sample MSAA, neutral hemisphere/key/fill
lighting, cached feature/silhouette edges, clear hover/selection, restrained
major/minor grids and improved translation handles. Cofactor normal transforms
handle nonuniform scale. Adaptive near/far planes and deliberate depth bias fix
grid bleed and coplanar speckling observed during native visual review. Ground
footprints provide an inexpensive spatial cue, not a physical shadow solution.

Camera controls retain right-drag orbit, middle-drag pan and scroll zoom. F frames
selection, Shift-F frames all, O toggles orthographic/perspective, and 1–7 select
front/back/left/right/top/bottom/isometric. Native canonical-view and resize checks
passed. The user also confirmed left, right and middle mouse buttons worked in
their physical test. Gizmo changes continue through Command Core.

No software/mock renderer replaced Metal. Native acceptance checks resource
creation and encoded frames; because Metal drawable readback is not implemented,
appearance was checked with actual native screenshots rather than inferred from
those resource checks.

## SKETCH

Sketch review shows plane axes, profile geometry, construction/selected states,
dimensions, DOF, closed-profile count and explicit constraint status. Opening a
long profile now fits evaluated bounds instead of cropping it. The final screen
shows the complete fully constrained 300 × 30 mm arm profile and its driving
parameter. There is no general filled-profile preview.

## WIRE

Project-owned vector symbols distinguish passive devices, sources, ground,
battery, driver and motor. Terminal dots, orthogonal routes, net selection and
live values preserve existing electrical topology. Native review revealed an
overly conservative fit bound and H-bridge routes passing under the symbol body;
fit and presentation port placement were corrected. The complete review circuit
is visible, with motor properties in a unit-aware Inspector. Dense circuits do
not yet have obstacle-avoiding autorouting.

## CODE

The PI controller uses Roboto Mono, line numbers, lexical color, caret/selection,
scrolling, visible focus and contextual compile feedback. The I/O view correctly
identifies GPIO direction, ADC, PWM and DAC types. Enter validates and Shift-Enter
adds a line. The small existing language and bounded source capacity remain;
there is no language server or new IDE dependency.

## SIMULATE

Run/Pause, Step, Reset and Record share a compact strip with quality and speed.
Record seals and stores the existing experiment recording. Time, steps, contacts,
penetration, joint error, residual, energy and electrical diagnostics are grouped
below the viewport. A real native simulation ran to 12.510 s / 25,020 steps and
was paused for review. This was an interaction test, not the frame-cost benchmark.

Consistent overlay colors and a visible scale legend explain COM/contact,
velocity, force, torque and angular velocity. Overlay groups cycle off, vectors,
shapes+vectors and all. Per-category independent toggles are not yet exposed.

## ANALYZE

Plots now have time axes, units, grid ticks, readable channel names, legends,
two-channel layouts, cursor transforms, statistics and comparison in both themes.
Rendering uses bounded line segments (about 1,500 per series). Full-record
statistics are independent of display sampling. Quick choices select joint
angle, motor current and joint speed by the correct channel/source kinds.

Native inspection caught a battery-current channel being presented as the motor
metric; the filter now identifies the motor device. The screenshot compares
stored candidate run 8 with baseline run 7, showing Motor0 current [A] and joint
position [rad]. The difference label explicitly says Reference − selected
(−0.1396 A at the final sample). Plot zoom/pan and extrema-preserving decimation
remain future work.

## AGENT

Agent is an engineering operation view: goal/provider/budget/status, grouped
operation timeline, experiment evidence and structured Before/Candidate fields.
Review, Apply and Reject expose the existing live-model review barrier. Native
acceptance exercised Apply, Undo, Redo and Reject plus an independent public
socket client whose committed change appeared in the live GUI.

Codex also drove the real open app exclusively through labctl / Engineering API
v1: discover tools, inspect project, create a draft, run the baseline, change
parameter 10 from 300 mm to 280 mm, validate, run/store the candidate, inspect
channels, compare and review the diff. Each run used 1,000 steps and stride 5,
producing 201 samples over 0.5 s. No internal model file was edited for this flow.

| Motor-current statistic | 300 mm baseline | 280 mm candidate |
| --- | ---: | ---: |
| Peak magnitude [A] | 1.8116076513184562 | 1.5610625034820074 |
| RMS [A] | 1.3599946266595140 | 1.1857015002700722 |
| Final [A] | −1.1419022532051393 | −1.0023432594548503 |

The Agent UI displays 1.812 A / 1.561 A from the correct motor channel. A public
API discard was verified earlier; the final refreshed screenshot fixture was
rejected with the native Reject control. The UI showed REJECTED, the live
Inspector still showed 300 mm, and Command-S saved the project. No cloud key,
downloaded model or live provider was needed. Local/OpenAI/Anthropic contracts
remain supported and tested with synthetic transports.

## ACCESSIBILITY FOUNDATION

Readability, tested token contrast, visible field focus, keyboard editing,
selection, standard control sizes and text/icon warning cues improve the
foundation. This is not accessibility certification. Custom controls do not yet
expose a full screen-reader tree, all buttons are not keyboard-activatable, some
legacy/global controls are smaller than 32 points, and user type scaling plus
advanced text input remain incomplete.

## PERFORMANCE

Measured on real Metal at 1280 × 800 logical/pixel size, after 60 warmup frames,
over 240 sampled frames per run. UI time measures CPU assembly; submission time
measures the CPU renderer/backend path through commit. **These are not GPU
execution timestamps.** Measurements are small local samples, not universal
performance guarantees.

| Scenario | UI mean / p95 [ms] | CPU submission mean / p95 [ms] | Peak RSS [MiB] | Vertices |
| --- | ---: | ---: | ---: | ---: |
| Before: original two-part review project | 0.2814 / 0.3650 | 0.6017 / 0.7730 | 60.16 | 33,336 |
| After: same project | 0.2126 / 0.3360 | 0.2628 / 0.4150 | 60.55 | 8,100 |
| After: four-part Showcase, Simulate view | 0.5161 / 0.7360 | 0.2680 / 0.4230 | 63.25 | 11,202 |

These are idle/paused definition-view costs with no solver stepping during the
sample. The complex Showcase has no matching pre-change benchmark. The same-
project sample improved UI mean about 24% and CPU submission mean about 56%, with
0.39 MiB more peak RSS. The font atlas uses 2 MiB; icons use no atlas. Vertex stride
grew from 32 to 40 bytes for UVs, increasing fixed vertex-buffer capacity from
16 to 20 MiB. No pathological overhead appeared in the measured cases.

## VISUAL ITERATION PROCESS

Repeated native build/package/launch/inspect/correct cycles were used throughout,
with at least nine review rounds before final capture. One coherent project,
derived from the Linux golden arm and extended with collar/plate through public
commands, exercised CAD, materials, joints, circuit, controller and experiments.
`tools/prepare_visual_review.py` reproduces its creation into a new destination;
`tools/prepare_visual_agent.py` prepares the public-interface draft fixture for
an already listening native app.

Actual screenshot feedback corrected toolbar widths, grid bleed, coplanar depth
noise, long-sketch framing, schematic fit/routes, current-source labeling and
Agent experiment evidence. Both plot themes and diff/timeline views were reviewed.
All ten final PNGs were inspected for typography, contrast, alignment, spacing,
selection, clipping, hierarchy and workspace purpose. The Agent captures were
refreshed after final inspection to remove a tooltip over Reject. The archive is
not a set of first-pass screenshots or synthetic mockups.

No persistent blocking panel overlap was observed in the final review set. Dense
mechanics diagnostic text, abbreviated long names and a few ordinary hover
tooltips remain visible weaknesses; they are not claimed to be fully polished.

## SCREENSHOTS

Final images are ignored local evidence under `.local/phase7-visual-review/`.
Each is a direct 1280 × 832 native window capture including title bar. The capture
API returned JPEG data, converted to the requested PNG format with macOS sips;
there was no resizing, cropping, retouching or compositing. Original capture bytes
remain in ignored local evidence. The macOS capture indicator may appear in the
title bar.

| Image | Theme / content |
| --- | --- |
| 01-build-dark.png | Dark selected CAD assembly and compact Inspector |
| 02-build-light.png | Light version of the same assembly |
| 03-sketch.png | Dark constrained profile and dimensions |
| 04-wire.png | System resolving to Light; fitted circuit and motor fields |
| 05-code.png | Dark controller source, gutter, lexical color and I/O |
| 06-simulate.png | Dark paused real simulation and overlay legend |
| 07-analyze.png | Dark current comparison and joint-position plots |
| 08-agent.png | Light Before/Candidate diff, Apply/Reject and evidence |
| 09-agent-timeline.png | Light structured parameter/experiment operations |
| 10-analyze-light.png | Light current comparison and joint-position plots |

The review archive is `.local/export/laboratory-phase7-visual-review.tar.gz` and
contains only these ten PNGs and a short README. Temporary iterations, logs,
projects, session tokens and build caches are excluded.

## DEPENDENCIES

Only one narrow font implementation and two complementary font assets were
added. `third_party/typography.json` pins exact source URLs, byte counts and SHA-256
hashes for all files, including licenses; `tools/verify_vendor.py` verifies them.

| Addition | Exact source revision | License |
| --- | --- | --- |
| stb_truetype.h (199,192 bytes), LICENSE | nothings/stb `2c980bb59875b0d32144a71867fbdebb2f77cd20` | MIT or public domain |
| Inter.ttf (876,576 bytes), Inter-OFL.txt | google/fonts `66928797f271fed5ee428544e7229685e2d90127` | SIL OFL 1.1 |
| RobotoMono.ttf (183,700 bytes), RobotoMono-OFL.txt | same google/fonts revision | SIL OFL 1.1 |

The rasterizer is isolated behind `src/render/font.c` and only reads bundled
trusted fonts. Sokol's pin is unchanged. No Homebrew dependency, UI toolkit,
physics library, new provider or icon runtime was added. Normal builds are offline.
Updated architecture, design-system, visualization, development, dependency and
macOS documents describe the final behavior.

## REGRESSION

Release, debug, tests, sanitizer binaries and Ergaster.app were built natively
with Apple Clang and `-arch arm64`, using the existing build architecture. The
prepared validation script began with a clean build; its first run stopped at the
font ASan defect described above. After the fix, the complete suites and remaining
protocol/native stages were rerun successfully. This report does not represent
that initial script invocation as an uninterrupted PASS.

| Check | Result / evidence |
| --- | --- |
| Release / debug / Ergaster.app | PASS; actual bundle launches through macOS open |
| Full C suites | PASS; 29 test executables in each release/debug/sanitizer configuration |
| Phase 7 design coverage | PASS; final 95 assertions, including themes, layouts, font metrics, glyph fallback, units, icons, keyboard, presentation, plots, open rollback and long-sketch fit |
| Phase 1 foundation | PASS; model, history, persistence, failures, UI/native acceptance |
| Phase 2 parametric CAD | PASS; sketch, constraints, profiles, evaluation, patterns, history, STL and persistence |
| Phase 3 mechanics / experiments | PASS; materials, collisions, joints, assemblies, failure injection and immutable recordings |
| Phase 4 electronics / multiphysics / controllers | PASS; circuits, solver methods, PI/PWM, controlled arm, driven rover, cross-domain experiments |
| Phase 5 API / Agent runtime | PASS; isolation, budgets, permissions, malformed input, errors, cancellation, apply/discard/history |
| Phase 6B functional regressions | PASS; native Metal, Command behavior, portable persistence, public protocols; real 2× gate unchanged |
| Native Metal acceptance | PASS; Foundation 31, CAD 46, Mechanics 57, Electronics 109, Agent 14 checks |
| Native sanitized Agent | PASS; 14 checks |
| ASan / UBSan | PASS after font fix; full C suites and native Agent workflow |
| Public API / stdio / Unix socket / labctl | PASS; 126 tools, frozen v1 schemas, framing, ownership, rollback and independent client |
| Provider contracts | PASS for Local/OpenAI/Anthropic fixtures; live providers not tested or required |
| Vendor / shaders / platform boundary | PASS |
| Native Linux execution | Not performed on this Mac; static portability checks pass, DGX rerun remains pending |

The full-suite logs initially contain 90 design assertions; the later added
sketch-framing checks brought the final design suite to 95. The changed design
and UI integration targets were rerun in release, debug and sanitizer modes.
The integration suite retains 54 assertions plus Foundation 30, CAD 45, Mechanics
56 and Electronics 108 checks; native totals include the actual backend check.
No numerical tolerance or engineering acceptance assertion was weakened.

Linux-created golden project loading, byte-stable Unicode v4 saving and numerical
comparison passed natively in release and sanitizer builds. The corpus checks
122 channels and 21 little-endian binary64 samples with the documented scalar
tolerance of 0.2% relative plus 1e-5 absolute. Largest absolute deviations across
the reported channel statistics were:

| Channel | Largest absolute deviation |
| --- | ---: |
| Joint position | 3.7470e-15 rad |
| Joint speed | 4.4853e-14 rad/s |
| Motor current | 2.4425e-14 A |
| Motor back EMF | 1.5321e-14 V |
| Battery voltage | 3.5527e-15 V |

These are far inside tolerance; bit-identical floating-point output is not
required. Native Save/Open/reload also preserved the review assembly and its
300 mm parameter after the isolated candidate was rejected.

Local evidence is retained under `.local/visual-review/`: `full-validation.log`
(including the original ASan failure), `font-sanitizer.log`, `release-final.log`,
`debug-final.log`, `sanitizer-final.log`, `debug-complete.log`,
`sanitizer-complete.log`, `controls-final.log`, `native-final.log`, `api-final.log`,
`agent-public-interface.json`, `golden-deviations.json`, `package-final.log` and
the three `performance-*-project/complex.log` measurements. These local artifacts
are excluded from source control and the visual archive.

## GIT

Branch remains `main`, with previous history preserved. Phase 7 implementation
commits are:

- `560dd84840eaedfe047a799d03975d286db26617` — Build project-owned typography,
  themes, widgets and CAD presentation.
- `89e82ffbd42ce6f02f0664a8eedfe52ea3d62633` — Redesign engineering workspaces
  and validate native scientific presentation.

The final documentation commit contains this report and the current dependency
overview. Its hash is the exported `main` head, reported by the final handoff;
the report intentionally does not embed its own self-referential commit hash.
The working tree is checked clean after that commit. The full-history export is
`.local/export/laboratory-phase7-ready.bundle`; finalization verifies it with
`git bundle verify` and checks its `refs/heads/main` against the final HEAD.
The bundle and visual archive stay in ignored local export state.

## KNOWN UX LIMITATIONS

- Real 2× Retina hardware validation remains unavailable; 1× results and scaling
  tests do not substitute for it.
- Linux keeps the shared architecture and passes static audits, but must be
  natively revalidated after transfer to DGX.
- Text has limited glyph coverage and no advanced shaping, IME, bidi or grapheme
  semantics. Larger 2× headings may need a higher atlas tier.
- Screen-reader exposure, complete keyboard activation and user-scalable type
  remain incomplete. Dense legacy Inspectors retain SI text and smaller targets;
  long labels/diff values may be abbreviated. The editing minimum is 1280 × 720.
- Sketch closed profiles have outlines/counts, not general filled previews.
  Translation gizmos are improved; a complete rotation/scale tool suite is not
  introduced here.
- Ground shading is approximate. There is no physical shadow map, SSAO, PBR
  material system or general transparent-solid rendering.
- Schematic routing is deterministic, without obstacle avoidance for dense
  circuits. The Code editor remains a bounded small-language editor.
- Overlay switches are grouped. Plot zoom/pan is absent; display stride sampling
  can miss extrema, while recorded data and full-record statistics remain intact.
- Metal pixel readback and GPU execution-time profiling are not implemented;
  actual screenshots and CPU submission measurements are reported explicitly.
- Some diagnostic typography and spacing can still improve through hands-on
  feedback. Passing functional tests is not a claim of finished product design.

The native app, ten-screen visual archive and full-history bundle are the Phase 7
handoff. No Phase 8 or new scientific domain was started.
