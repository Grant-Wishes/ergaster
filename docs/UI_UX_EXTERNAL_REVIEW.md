# Ergaster — Independent UI/UX Review

Review date: 15 October 2026. Baseline: `main` at `4f53a75`. Host: Apple M4 Mac mini,
1× displays, native Cocoa/Metal build (`make app`; the same release binary was run
from `build/release/lab`). This document is analysis only: no production code was
changed.

## 0. Method and limits of this review

- The real application was built and launched on this Mac against a copy of the
  Phase 16 handoff project (`Motor-Cooling-Review.lab`). Each workspace was opened
  in Dark and in Light, using isolated state directories so the user's own
  appearance settings and project were not touched.
- Deeper states were captured while the application's own native acceptance flows
  drove the real UI through its logical input path. These flows cover CAD editing,
  structural setup/solve/results/verification/nonlinear, CFD setup/run/fields,
  mechanics experiments, electrical, thermal and the Agent review flow. Window-only
  screenshots were taken continuously during those runs.
- Where a state passed too quickly to capture (experiment comparison plots, the
  external-agent timeline, contact results, Numerical Quality, window resize),
  I inspected the real-app screenshots the Phase 16 session took today from the
  same source tree (`.local/phase16/screenshots/`). They are cited as such below.
- **Limitation:** in this session I was not permitted to inject OS-level mouse
  and keyboard events, so I could not drive the app by hand. I therefore could
  not personally judge orbit/pan feel, drag interactions, hover timing, keyboard
  traversal, or the Agent with a real model provider. Every visual finding below
  comes from a screenshot I examined. The interaction judgements come from what
  those screenshots show about the steps and controls, not from my own clicking.
- Screenshots are in the ignored folder `.local/uiux-opus-review/`:
  `dark-*.png` / `light-*.png` (one per workspace), `burst-structural/`,
  `burst-fluid/`, `burst-cad/`, `burst-agent/`, `burst-elec/`, and enlarged
  crops in `crops/`.

## 1. Overall assessment

Ergaster already has a coherent application shell. It has one top bar with six
clearly labelled workspaces, a stable three-column layout (tree, viewport,
Inspector), a restrained token-based palette, and a well-built Light theme. The
BUILD workspace, and its part Inspector in particular, feels like an engineering
product.

Outside BUILD, the impression changes quickly. The simulation and results
surfaces (structural FEM, CFD, fluid networks, thermal) are mostly
**record editors with a viewport attached**. They show raw numeric enums
(`type 1`), entity IDs (`material 7`, `medium 1`, `obstacle 0`), schema fields
(`version 1`), snake_case keys (`minimum_size`, `plastic_limit`), bitmask hints
(`Masks: X=1 Y=2 Z=4; fixed=7`) and truncated buttons (`Generate...`,
`Refine / s...`, `Mesh ed...`, `Undefor...`, `Next rec...`). There are also real
rendering and layout defects. FEM nodes draw over the Inspector, text rows overlap
buttons, and one convergence change was printed as a 27-digit percentage. These
are the places where Ergaster still reads as a developer tool.

The good news is that almost all of the highest-impact problems are **local and
cheap to fix inside the existing C UI**. The field catalog already contains the
enum meanings and units in its description strings, and the design tokens already
exist. No new dependency, frontend or architecture is needed for any change
recommended in this document.

Verdict: the shell and BUILD are close to product quality. SIMULATE/ANALYZE for the
FEM and CFD domains need a focused clean-up pass (field presentation, layout
overlap, number formatting and domain navigation) before the app reads as a
coherent engineering product.

## 2. What already works well

- **Shell and navigation.** One top bar with icon+label workspace tabs, a clear
  active state, undo/redo/save/open grouped at the left and appearance at the
  right. The layout keeps fixed side panels and gives extra width to the
  viewport; Phase 16's 1920-wide resize capture shows this working correctly.
- **BUILD Inspector** (`burst-cad/0001.png`, Phase 16 `native-resize.png`). It has
  collapsible sections with icons (Transform, Geometry, Parameters, Display
  appearance), one-row XYZ with `mm`, derived geometry (volume mm³, area mm²,
  bounds), and named parameters with units. This is the pattern the other
  Inspectors should copy.
- **Light theme.** It is clean, has good contrast, and its buttons have visible
  fills. CAD solids read well against the viewport.
- **Selection synchronization.** Selecting `Arm` in the SIMULATE list outlines
  the same body in the viewport (`burst-elec/0001.png`). Text-field focus is
  clearly shown by an accent outline.
- **Scientific honesty is visible.** `Frozen revision 15 · live 16`,
  `mesh convergence required`, `Concentrated load: peak stress may be singular`,
  `Order / extrapolation not justified by these levels`, gauge versus absolute
  pressure, and explicit SI units. The content is right; only its presentation
  needs work.
- **Experiment plot** (Phase 16 `final-experiments-system.png`). It has a real
  plot area with gridlines, labelled axis ticks, a `Time / s` axis title, a
  legend with series colours and a min/max/final/RMS summary. It is the best
  plot in the app and should be the reference for the others.
- **Numerical Quality panel** (Phase 16 `final-structural-system.png`). It shows
  a clear verdict (`GOOD · MONOTONIC`), a resolution/metric/change/residual
  table, and explicit reasons why extrapolation is withheld.
- **Agent review barrier.** The draft → review → Apply/Reject model, the timeline
  of typed operations with revision transitions, and the plain statements
  "The live project is unchanged by this draft" and "Apply publishes one
  undoable change" are the right concept.
- **Footer.** Saved/Unsaved state is always visible, the console is hidden until
  requested, and the last status message sits at the left.
- **Startup speed.** A window with the full project appeared in about 1–2 s.

## 3. Highest-impact UI problems

1. **3D/overlay content renders outside the viewport.** FEM node points and mesh
   draw across the viewport boundary into the Inspector. They overwrite field
   labels (`py`, `pz`, `name`) and hint text (`burst-structural/0002.png`,
   `0010.png`, `0016.png`, `0017.png`). This is the most visible defect in the
   app and makes the Inspector look broken.
2. **Overlapping text and controls in the structural toolbar.** In ANALYZE →
   Structural, the per-result lines (`1: 1350 DOF · u …`, `change 21.335%; verify
   same CAD/load`) are drawn on the same rows as the `Verify study` and
   `Numerical Quality` buttons (`burst-structural/0001.png`, `0017.png`).
3. **Raw record fields in Inspectors** (structural, CFD, fluid network, J2,
   load). Examples: `type 1`, `version 1`, `material 7`, `medium 1`,
   `obstacle 0`, `heat_fraction`, `minimum_size`, `x / y / z` without units,
   `yield 250000000 Pa`, `Masks: X=1 Y=2 Z=4; fixed=7`, `CFD: nz=0 2D; nz>=4 3D`,
   `Hover fields for units / enum meanings`. The user is asked to know the file
   schema.
4. **Number formatting.** `change 933580638814986200098013184.000%`,
   `change -100.000%`, `yield 250000000 Pa`, a legend reading `4432.6 –
   4.6411e+05 Pa` (two formats in one range), `0 – 0 Pa von Mises` on a modal
   result, and `Calls 6/128 Steps 0/100000`. There is no engineering-prefix
   scaling (kPa/MPa/µm). Values that should be readable at a glance have to be
   parsed.
5. **Truncated labels everywhere in FEM/CFD.** `Generate...`, `Refine / s...`,
   `Mesh ed...`, `FEM nod...`, `Undefor...`, `Next rec...`. The tooltip then
   repeats the same text (`Contact pressure Pa` over a button that already says
   it, covering the neighbouring `Reactions` button).
6. **Dark theme viewport toolbars lose their button chrome.** In Light,
   `Shaded`, `Fit part`, `Add support`, `Solve FEM` and similar have filled chips.
   In Dark they render as bare text on the viewport (`dark-build.png`,
   `burst-structural/0002.png`), so they no longer look clickable and the
   toolbar reads as a list of captions.
7. **Scientific overlays lack scales.** Field legends are a 200 px bar with only
   min–max text and no ticks. The nonlinear `Reaction N / displacement m` history
   and the CFD continuity history are sparklines with no axis values. The
   reaction plot is drawn on top of the model, and mesh nodes show through it
   (`burst-structural/0017.png`, Phase 16 `contact-pressure.png`).
8. **Dense secondary text is too small.** Field labels, hints, legend captions,
   probe readouts and the `Compute CPU / FP64` caption appear roughly 10–11 px at
   1×. That is visibly below the documented 13-pt small size. Warnings use the
   same tiny monospace in orange, so the most important caveats are the hardest
   to read.

## 4. Highest-impact UX / workflow problems

1. **The domain switcher is inconsistent and hard to find.** It sits in the
   Inspector header, and its labels change with context:
   `Fluids | Structural | Thermal` (SIMULATE), `Fluids | Dynamics` (Structural),
   `General | Structural` (CFD), `Fluids | Structural` (ANALYZE, no Thermal),
   `Fluids | Thermal` (BUILD). In some states the highlighted button is the
   domain you would go back to, not the one you are in. Users cannot form a
   reliable model of where they are.
2. **The structural setup has no visible order.** There are 12 equal-weight
   record tabs (Study, Region, Elastic, Support, Load, Heat study, Heat BC,
   Nonlinear, J2, Property, Load path, Contact). On top of those come
   `Next rec…`, `More fields` and `Delete FEM`, plus a 10-button toolbar
   (`Add support`, `Add load`, `Generate…`, `Solve FEM`, `Refine / s…`,
   `New heat study`, `Solve heat`, `Thermal stress`, `Verify study`,
   `Numerical Quality`, `Compute: CPU`). Nothing communicates the required
   sequence (material → supports → loads → mesh → solve → verify) or what is
   still missing.
3. **SIMULATE and ANALYZE are not clearly distinct for FEM/CFD.** For fluids, the
   left panel and the full setup Inspector (nx, ny, iterations…) look the same
   in both workspaces (`burst-fluid/0003.png` vs `0017.png`). For structural,
   ANALYZE shows setup actions (`Generate…`, `Solve FEM`) next to result
   selection. The workspace split costs a click without giving a different
   view.
4. **ANALYZE opens empty even when the project contains runs.** The message
   `Record and finish a run in simulate` is shown for a project that already has
   saved experiments; the user must find `Load saved runs` first
   (`dark-analyze.png`).
5. **Experiments are hard to tell apart.** `Run 1 · 101 samples` … `Run 5 · 101
   samples`. There is no name, time, source study or changed parameter, so
   comparison relies on memory.
6. **Agent review shows operations, not changes.** The list titled
   `Proposed engineering changes` is a tool-call log (`draft.create`,
   `project.inspect`, `draft.diff`…). The reviewer is not shown "bracket_thickness
   12 mm → 12.5 mm, displacement 5.1 → 4.6 µm" before deciding. `Apply` and
   `Reject` still look enabled on a candidate whose status is `REJECTED`
   (`burst-agent/0001.png`, Phase 16 `final-agent-dark.png`). I did not verify
   what happens if they are clicked. `Experiment evidence` is an empty block with
   no empty-state text.
7. **The app can silently fail to start after an unclean exit.** If Ergaster is
   force-quit or crashes, its local API socket file
   (`<state>/agent/laboratory.sock`) remains. On the next launch `bind()` fails,
   the app logs `Cannot start local API socket; path may already be owned` to
   `lab.log` and exits **without showing a window or any message**. I reproduced
   this repeatedly. Code: [server.c:23](../src/agent/server.c#L23) never removes
   a stale socket, and the former agent_editor.c (now [agent_host.c](../src/app/agent_host.c)) treats
   that as fatal. A normal user would conclude that the app is broken.
8. **Developer chatter replaces useful status.** The footer shows
   `OK: verification definitions valid` on every open, then `OK: ok`,
   `OK: stepped`, `OK: transaction committed` and `OK: undone`. The viewport
   shows `SURFACE: FEATURE 8 ELEMENT 0 ROLE 1 COPY DEPTH 0`. These are useful to
   a developer and noise to an engineer.
9. **Entity IDs leak into names.** Examples: `28 Arm position PI`,
   `Joint 17 : 15 - 7`, `SENSOR 33 Encoder0`, `PART ID 9`, `ID 8 · ST definition`,
   `Entity id 0`, `1 external / REJECTED`. Default names such as `Part 9`,
   `Driver0` and `Battery12V` add to this.
10. **Device and material choice by free text or duplicated fields.** WIRE uses a
    text field containing `resistor` with the same styling as the `Add device`
    button below it, so the device type is chosen by typing. SIMULATE → Mat shows
    two different `Density / kg/m³` fields: one for a new material and one for
    the part.

## 5. Workspace-by-workspace observations

### BUILD (`dark-build.png`, `light-build.png`, `burst-cad/0001.png`)
- Strongest workspace. The tree, feature buttons with icons and the part
  Inspector are good.
- The Inspector says `Create or select a part` while four parts exist and none is
  selected. It could instead show a project summary (part count, mass,
  parameters).
- The tool grid mixes icon and text-only buttons (`XY`, `Linear`, `Radial`,
  `Mirror`). `XY` is a plane choice styled as an action.
- `Perspective` appears twice: as a caption at the top left and as a button at
  the bottom. The top caption looks like a control but is not one.
- `Quality 1` and `Refs` are cryptic. `Export stl` should be `Export STL…`.
- The ground shadow is a long diagonal ellipse that does not match the geometry
  and reads as a separate object (`light-build.png`).
- Axis letters can sit on top of geometry (`Y` drawn on the part in
  `burst-cad/0001.png`).
- The CAD hover/selection readout (`SURFACE: FEATURE 8 ELEMENT 0 ROLE 1 COPY
  DEPTH 0`) is internal semantics in capitals.

### WIRE (`dark-wire.png`, `light-wire.png`, `crops/wire-pins.png`)
- The schematic fills only the top-left third of the canvas on open. `Fit layout`
  exists but is not applied initially.
- Pin numbers are about 6–7 px and barely legible. The `Driver0` label collides
  with a ground symbol. A wire runs along the canvas's left edge.
- Ground symbols are repeated at each grounded pin rather than one reference
  node. That is acceptable, but together with the overlaps it makes the drawing
  look unfinished.
- In the tree, nets (`ElectricalGround`, `BatteryBus`, `MotorOutput0`) are
  indented as if they were children of `Driver0`.
- The Inspector is completely blank with no selection: no hint and no circuit
  summary.
- Labels: `Dc solve` should be `DC solve`. `Settings` is vague.

### CODE (`dark-code.png`, `crops/code-gutter.png`)
- The editor itself is clean, with readable syntax colours.
- Gutter line numbers are tiny and very low contrast.
- `Enter validates · Shift+Enter inserts line` reverses the convention of every
  code editor. Validation should be the button or Cmd+Enter.
- There is no reference for the available functions (`adc_read`, `pwm_set`,
  `clamp`, `dt`, state `s0`). The Inspector has room for a short API list.
- The I/O list mixes IDs and labels (`ADC [0] · pin 34`, `SENSOR 33 Encoder0`).
  The Inspector exposes `Entity id 0`, `Gpio input` (should be `GPIO input`) and
  `Controller / i/o mapping`.

### SIMULATE — mechanics (`dark-simulate.png`, `burst-elec/0001.png`, `00-initial.png`)
- Run / Step / Reset / Record are clear, and the vector legend is helpful.
- The material panel is awkward. It shows a new-material form above the material
  list, a separate part density field below, materials labelled
  `Generic polymer example / 1000` (no unit), and the hint
  `Click material to assign to part` instead of an explicit assign control.
- `+ revolute to world` and `+ torque actuator` are lowercase and sit at the
  bottom of the tree, far from the joint list they affect.
- Telemetry (`Circuit 0 s · Δt 0 · Newton 0 · Rejected 0`, `K 0 J · U 0.459 J`)
  is dense monospace without grouping.

### SIMULATE / ANALYZE — structural FEM (`burst-structural/*`, Phase 16 `final-structural-system.png`, `contact-pressure.png`)
- The defects in sections 3.1–3.5 and 4.1–4.3 are concentrated here.
- Result selection (`von Mises Pa`, `Mesh ed…`, `FEM nod…`, `Reactions`,
  `Deformed`, `Undefor…`, `Animate`) is a wall of equal-weight chips. Field
  choice, display toggles and animation are not separated.
- White node dots are on by default and dominate the colour field. They should
  be off by default, or smaller and lower contrast.
- The results summary is a column of monospace strings
  (`u 2.09785e-06 m · VM 464109 Pa`, `PCG 789 · residual 9.59e-10`,
  `Equilibrium 8.2e-11 · warnings 20`). A small two-column key/value table with
  engineering units would be easier to scan.
- The result-file field shows a raw path as a button
  (`<checkout>/l…`).
- The modal result shows `Mode amplitude arbitrary · visual 20 mm` next to a
  `0 – 0 Pa von Mises` legend. The legend does not match the displayed quantity.

### SIMULATE / ANALYZE — fluids/CFD (`burst-fluid/*`)
- The field view itself is good: perceptual colour map, probe readout,
  `Pressure Pa (gauge)`.
- An 8×32 domain is drawn as a square. Aspect ratio is not preserved, so
  geometry and vectors are distorted.
- Vectors are thin dark strokes without heads. Direction can only be inferred.
- The left panel mixes category rows with tiny `+` buttons (`Medium +`,
  `Node / tank +`…) and instance rows (`Re100 cavity`). Snapshots read
  `1: 10 s · 300.00 K` and `Vs A: ΔT -8.984e-09 K`.
- Validity warnings (`Check validity: Mach regime / gas state / conservation`)
  are one line of small orange text above the plot.
- `Cancel` is always visible and looks the same as the run buttons.

### ANALYZE — experiments (`dark-analyze.png`, Phase 16 `final-experiments-system.png`)
- The empty state and the manual load are covered in section 4.4. Run identity
  is covered in section 4.5.
- Y-ticks are not rounded (`0.133, -0.348, -0.83, -1.31, -1.79`).
- When the compared runs are identical, one curve hides the other with no note
  saying so.
- `Reference – selected 0 A` and `Δ percent 0` are unclear.
- The channel list mixes identifiers (`device current`) with friendly names
  (`Motor current`).

### AGENT (`dark-agent.png`, `burst-agent/*`, Phase 16 `final-agent-dark.png`)
- The provider row (`Local | OpenAI | Anthropic | External`) is clear. However,
  `Model` and `Endpoint` remain visible and empty for `External`, while the far
  Inspector says only `No provider required`.
- `Draft + run` looks like a selected tab, not a mode. `RUN` in capitals is
  inconsistent with every other label.
- Statuses are ALL CAPS in the tree and the header (`1 local / REJECTED`).
- The timeline pages with Previous/Next instead of scrolling. The tooltip `NEXT`
  repeats the label.
- The full local socket path is shown in the tree footer. It is useful for
  experts but belongs behind a "Copy API path" action.

## 6. Visual consistency issues

| Issue | Where seen |
|---|---|
| Button fill present in Light, absent in Dark viewport toolbars | BUILD, structural, CFD toolbars |
| Domain switcher labels/placement differ per context | Inspector header in every workspace |
| Capitalization: `Dc solve`, `Gpio input`, `i/o`, `RUN`, `REJECTED`, `Export stl`, lowercase `+ revolute to world` | WIRE, CODE, AGENT, BUILD, SIMULATE |
| Field label style: friendly (`Density / kg/m³`) vs snake_case (`minimum_size`) vs single letters (`x`, `px`) | Mechanics vs FEM/CFD inspectors |
| Number styles: fixed (`4432.6`), scientific (`4.6411e+05`), raw (`250000000`), absurd % | Legends, inspectors, convergence lines |
| Plots: experiments have axes and ticks; FEM/CFD histories have none | ANALYZE vs FEM/CFD |
| IDs shown in names in some lists and not in others | CODE, SIMULATE joints, AGENT, BUILD Inspector |
| Empty Inspector: hint (BUILD) vs blank (WIRE, ANALYZE) vs one line (AGENT) | All |
| Monospace used for body/status text, not just numbers and code | FEM/CFD summaries, legends, hints |
| Floating toolbars: framed card (SIMULATE mechanics) vs loose buttons (BUILD/FEM/CFD) | Viewport headers |

## 7. Concrete recommendations

Each item lists problem, why it matters, proposed solution, expected impact,
complexity and dependency. **None requires a new dependency.**

### P0 — serious usability problems

**R1. Clip viewport rendering to the viewport rectangle**
- *Problem:* FEM nodes, mesh and some overlays draw over the Inspector.
- *Why:* It looks broken and hides Inspector labels in the main FEM workflow.
- *Solution:* Apply the viewport scissor rectangle to every world-space and
  point/overlay draw, including FEM node points. Add a native acceptance
  assertion that no viewport vertex is emitted outside `a->viewport`.
- *Impact:* High. *Complexity:* Low. *Dependency:* None.

**R2. Recover from a stale API socket and show a fatal startup error**
- *Problem:* After a crash or force-quit, the app exits silently on the next launch.
- *Why:* The user cannot reopen their work without deleting a hidden file in
  `~/Library/Application Support`.
- *Solution:* When `bind()` fails with `EADDRINUSE` and the project writer lock
  is held (so no live owner exists), try `connect()`. On `ECONNREFUSED`,
  `unlink()` the path and bind again. For any remaining fatal startup error,
  show a native alert from `macos.m` with the message and log path.
- *Impact:* High. *Complexity:* Low. *Dependency:* None.

**R3. Present catalog records as engineering fields, not schema fields**
- *Problem:* Raw enums, entity IDs, `version`, snake_case and bitmasks appear in
  the structural, CFD, fluid-network and thermal Inspectors.
- *Why:* This is the largest single gap between Ergaster and an engineering
  product. Every FEM/CFD user hits it immediately.
- *Solution:* The generators already store the needed metadata in description
  strings, for example `'0 linear static 1 modal 2 nonlinear static'`,
  `'fluid medium ID'`, `'evaluated Part ID or 0'` and `'domain origin m'`. Use
  it in one shared field renderer. The changes are:
  1. Parse the `N label` enum pattern and render a segmented control or
     drop-down with names.
  2. Render `id` fields that reference entities as a name picker, with
     `None` for 0.
  3. Hide `id` and `version`.
  4. Humanize labels (`minimum_size` → `Minimum size`, `x` → `Origin X`).
  5. Replace support bitmasks with three X/Y/Z toggles.

  Prefer adding an optional display-label column to the generators over
  hand-written tables. The data, wire format and API stay unchanged.
- *Impact:* Very high. *Complexity:* Medium (one renderer used by every
  domain). *Dependency:* None.

**R4. One shared quantity formatter**
- *Problem:* Mixed fixed/scientific notation, raw large integers and absurd
  percentages.
- *Why:* Engineers read magnitudes at a glance. `250000000 Pa` and
  `933580638814986200098013184.000%` undermine trust in correct numbers.
- *Solution:* Add a single `lab_format_quantity(value, unit, significant)`
  function with engineering prefixes (Pa → kPa/MPa/GPa, m → mm/µm), three to four
  significant digits, and the same format for both ends of a range. Percent
  change returns `n/a (reference ≈ 0)` when the reference is near zero, and
  `>999%` when large. Use it in legends, summaries, convergence lines and
  experiment stats. Inputs keep accepting full precision.
- *Impact:* High. *Complexity:* Low–medium. *Dependency:* None.

**R5. Remove overlapping rows and truncated buttons in FEM/CFD headers**
- *Problem:* Result lines overlap `Verify study`. Buttons are cut to
  `Generate…`, `Refine / s…`, `Mesh ed…`, `Undefor…`.
- *Why:* Overlap makes text unreadable and truncation hides meaning. Both look
  unfinished.
- *Solution:* Lay out the header with the existing `LabLayout` cursor instead of
  fixed y positions. Size buttons from measured text, with shorter canonical
  labels (`Mesh`, `Refine`, `Undeformed`, `Next record`). Move per-result
  convergence lines into the results panel or a collapsible "Compare" section.
  Make tooltips add information (unit, shortcut, consequence) rather than repeat
  the label.
- *Impact:* High. *Complexity:* Low. *Dependency:* None.

### P1 — high-value improvements

**R6. One consistent domain switcher**
- *Problem:* The labels and set change by context, and the switcher sits in the
  Inspector header.
- *Why:* Users lose track of which physics they are editing or viewing.
- *Solution:* Use one segmented control, always in the same place (top of the
  left panel in SIMULATE and ANALYZE), always with the same members:
  `Mechanics · Structural · Thermal · Fluids`. Show the current domain as
  selected and disable a domain that is unavailable instead of hiding it.
- *Impact:* High. *Complexity:* Low–medium. *Dependency:* None.

**R7. Give dark-theme toolbar buttons a surface**
- *Problem:* In Dark, viewport buttons render as plain text.
- *Why:* They lose their affordance, and Light and Dark behave differently.
- *Solution:* Draw `raised` fill plus `border` for viewport toolbar buttons in
  both themes, or place them on a framed card as the mechanics toolbar already
  does.
- *Impact:* Medium–high. *Complexity:* Low. *Dependency:* None.

**R8. Guided structural setup (stepper) with an Advanced group**
- *Problem:* Twelve flat record tabs and a ten-button toolbar give no order.
- *Why:* First-time and occasional users cannot tell what is missing before
  `Solve FEM`.
- *Solution:* Show a vertical checklist in the left panel:
  `Study → Material → Supports → Loads → Mesh → Solve → Verify`, each with a
  ✓ or a missing-item badge from existing validation. Put Heat, Nonlinear, J2,
  Load path and Contact under "Advanced". Keep the same commands underneath.
- *Impact:* High. *Complexity:* Medium. *Dependency:* None.

**R9. Make SIMULATE set up and ANALYZE inspect, for FEM and CFD**
- *Problem:* Both workspaces show the same setup Inspector and actions.
- *Why:* The extra workspace costs a click without giving a different view.
- *Solution:* In ANALYZE, show only result selection, field/legend controls,
  probes, warnings, evidence and comparisons. Show setup (and a "Back to setup"
  link) only in SIMULATE.
- *Impact:* Medium–high. *Complexity:* Medium. *Dependency:* None.

**R10. Scientific overlays with scales; dock history plots**
- *Problem:* Legends have no ticks, history plots have no axes, and plots cover
  the model.
- *Why:* Results without a scale cannot be read quantitatively.
- *Solution:* Make the legend 260–320 px with three to five ticks from R4's
  formatter and the quantity/unit as its title. Reuse the experiment-plot
  renderer, which already has ticks and axis titles, for the reaction and
  continuity histories. Dock them in a fixed strip under the viewport or as a
  collapsible panel, never over the model. Use "nice" tick values in all plots.
- *Impact:* High for results work. *Complexity:* Medium. *Dependency:* None.

**R11. Warnings as callouts, not orange monospace lines**
- *Problem:* Key caveats ("mesh convergence has not been established",
  "peak stress may be singular", "Check validity: Mach regime…") are tiny
  orange text.
- *Why:* These are the most important statements on the screen.
- *Solution:* Add a warning block at the top of the results Inspector with an
  icon, proportional font at body or small size, one line per warning, and a
  count badge on the result entry (`Result 2 · 2 warnings`). Keep the exact
  wording.
- *Impact:* Medium–high. *Complexity:* Low–medium. *Dependency:* None.

**R12. ANALYZE loads saved runs automatically; empty states tell the truth**
- *Problem:* ANALYZE opens empty for a project with experiments. The WIRE and
  ANALYZE Inspectors are blank.
- *Why:* It wastes a click and wrongly suggests there is no data.
- *Solution:* When ANALYZE opens and runs exist on disk, list them. When the list
  is empty, show `No experiments yet — Record a run in Simulate`. Every Inspector
  gets a short empty-state hint or a summary.
- *Impact:* Medium. *Complexity:* Low. *Dependency:* None.

**R13. Identify experiments and results by meaning**
- *Problem:* `Run 1 · 101 samples` and `Result 2 · 2400 T4`.
- *Why:* Comparing runs depends on knowing what changed.
- *Solution:* Use a default label with time, source, key parameter and duration,
  for example `14:02 · Motor sweep · bracket_thickness 12.5 mm · 5 s`. Allow
  renaming. Show sample and DOF counts as secondary text.
- *Impact:* Medium–high. *Complexity:* Low–medium (metadata already exists in
  the immutable experiment). *Dependency:* None.

**R14. Agent review: show the change, gate the actions**
- *Problem:* `Proposed engineering changes` is a tool log. `Apply`/`Reject` look
  enabled on `REJECTED`. `Experiment evidence` is blank.
- *Why:* The reviewer decides without seeing the actual diff. A dead or
  misleading Apply erodes trust in the safety barrier.
- *Solution:* Put a "Changes" summary first, built from `draft.diff`
  (`entity · field: old → new` with units, plus any evidence deltas). Move the
  tool log under "Timeline". Disable Apply/Reject unless the candidate is READY,
  and explain why. Add an empty state for evidence. Use sentence-case statuses
  with a coloured dot.
- *Impact:* High for the Agent workflow. *Complexity:* Medium.
  *Dependency:* None.

**R15. Names, not IDs; hide developer readouts and status chatter**
- *Problem:* `28 Arm position PI`, `Joint 17 : 15 - 7`, `PART ID 9`,
  `SURFACE: FEATURE 8 …`, `OK: ok`, `OK: verification definitions valid`.
- *Why:* Each one is small, but together they create most of the "developer tool"
  impression.
- *Solution:* Lists show names, with IDs in tooltips or the console. Joints read
  `Base ↔ Arm (revolute)`. The CAD readout reads `Top face · Extrude 1`, with
  the raw form behind an optional debug toggle. The footer shows only
  user-meaningful messages; routine `OK:` lines go to the console only.
- *Impact:* Medium–high. *Complexity:* Low. *Dependency:* None.

**R16. Enforce a minimum text size in dense panels**
- *Problem:* Labels, hints, legends and probes look about 10–11 px. Code gutter
  and pin numbers are smaller still.
- *Why:* Readability, especially on the 1× displays used here.
- *Solution:* Use `small_text` (13) as the floor for anything a user must read.
  Use proportional Inter for labels and prose, and keep Roboto Mono for aligned
  numbers and code. Raise gutter and pin-number contrast to the `muted` token.
- *Impact:* Medium. *Complexity:* Low for tokens, medium where fixed-position
  panels need re-flow. *Dependency:* None.

**R17. Replace free-text device type and duplicated material fields**
- *Problem:* In WIRE, a text field holding `resistor` looks like a button. Mat
  has two `Density` fields.
- *Why:* Discoverability is poor and the fields are ambiguous.
- *Solution:* Use a small device palette (`Resistor`, `Capacitor`, `Source`,
  `Motor`, `H-bridge` …) in place of the text field. Separate "Part material"
  (picker plus assign) from "New material…" (a collapsible form).
- *Impact:* Medium. *Complexity:* Low. *Dependency:* None.

### P2 — polish / later

- **R18. Text cleanup.** `DC solve`, `GPIO input`, `I/O`, `Export STL…`, `Run`
  (not `RUN`), `Add revolute joint`, sentence-case statuses. *Low.*
- **R19. BUILD viewport.** Remove the duplicate `Perspective` caption. Replace
  the elongated ground shadow with a soft contact shadow or none. Keep axis
  letters off geometry. Rename `Quality 1` to `Tessellation: Fine`. *Low.*
- **R20. CFD view.** Preserve the domain aspect ratio. Add arrowheads, or a scale
  arrow, to vectors. Turn mesh/FEM node dots off by default. *Low.*
- **R21. CODE.** Make Cmd+Enter validate and Enter insert a newline. Add a
  built-in function reference to the Inspector. Replace `Entity id` with a
  picker. *Low.*
- **R22. WIRE.** Auto-fit on first open. Add label collision offsets. Show the
  net hierarchy as a separate section. Raise pin-number size. *Low–medium.*
- **R23. AGENT.** Hide `Model`/`Endpoint` for providers that do not use them.
  Make the timeline scroll instead of page. Put the socket path behind
  `Copy API path`. *Low.*
- **R24. Result files.** Show a file name plus `Store…`/`Load…` (native panels
  already exist for Open) instead of a truncated absolute path in a button.
  *Low.*
- **R25. Plots.** Use nice-number ticks everywhere. Note "identical to compared
  run" when curves coincide. *Low.*
- **R26. Packaging (developer workflow, not end-user UI).**
  `tools/package_macos.py` overwrites `Contents/MacOS/lab` in place with
  `shutil.copy2`. If the app is running during `make app`, every later launch of
  the bundle is SIGKILLed by macOS (`Code Signature Invalid`, crash reports
  confirm). Remove the destination before copying. *Low.*

## 8. Priority summary

| ID | Item | Priority | Complexity |
|---|---|---|---|
| R1 | Clip viewport rendering | P0 | Low |
| R2 | Stale socket recovery + visible startup error | P0 | Low |
| R3 | Engineering field presentation from catalog metadata | P0 | Medium |
| R4 | Shared quantity/percent formatter | P0 | Low–medium |
| R5 | No overlaps / no truncation in FEM/CFD headers | P0 | Low |
| R6 | Single consistent domain switcher | P1 | Low–medium |
| R7 | Dark toolbar button surfaces | P1 | Low |
| R8 | Structural setup stepper + Advanced | P1 | Medium |
| R9 | SIMULATE = setup, ANALYZE = inspect | P1 | Medium |
| R10 | Legends with ticks, docked history plots | P1 | Medium |
| R11 | Warning callouts | P1 | Low–medium |
| R12 | Auto-load runs, truthful empty states | P1 | Low |
| R13 | Meaningful run/result labels | P1 | Low–medium |
| R14 | Agent diff-first review, gated actions | P1 | Medium |
| R15 | Names not IDs, quiet status | P1 | Low |
| R16 | Minimum text size | P1 | Low–medium |
| R17 | Device palette, material fields | P1 | Low |
| R18–R26 | Polish items | P2 | Low–medium |

## 9. New dependencies

None of the recommendations above needs a new library, font, toolkit or
frontend. Everything reuses `LabDesign` tokens, `LabLayout`, the existing
experiment-plot renderer, the generated field catalogs, and the existing Cocoa
layer for the one native alert.

## 10. Things I explicitly recommend NOT changing

- **The custom C UI on Sokol/Metal.** Nothing observed here would be fixed by
  Electron, a web frontend or a large GUI toolkit. The problems are presentation
  and layout decisions, not toolkit limits.
- **The six-workspace model over one shared project, and the top bar.** It is
  clear and fast. Fix SIMULATE/ANALYZE roles (R9) rather than merging or adding
  workspaces.
- **The three-column shell** (tree / viewport / Inspector) with fixed side panels.
- **The BUILD Inspector design.** Use it as the template for all Inspectors.
- **Explicit SI units, gauge/absolute labelling, frozen vs live revision labels
  and immutable experiments.** Present them better; do not hide or soften them.
- **The honest warning wording** (no accuracy percentages, explicit
  singularity/convergence caveats). Only make it more visible (R11).
- **The draft → review → apply Agent barrier** and its undoable single commit.
- **The palette, Inter/Roboto Mono and token-based theming**, including System
  mode. The perceptual colour map for fields is the right choice.
- **The hidden-by-default console and the footer Saved/Unsaved indicator.**
- **Command Core / record catalogs as the single source of truth.** R3 should be
  built from them, not as a parallel hand-maintained UI schema.

## 11. Top 10 changes by improvement per unit of effort

1. **R1 — Clip viewport rendering to the viewport.** Low effort; removes the most
   visible "broken" defect.
2. **R2 — Stale-socket recovery and a visible startup error.** Low effort; stops
   the app from silently refusing to open.
3. **R5 — Fix overlapping rows and truncated FEM/CFD buttons.** Low effort;
   immediate readability.
4. **R4 — One quantity/percent formatter with engineering prefixes.** Low–medium
   effort; fixes absurd values everywhere at once.
5. **R7 — Give dark-theme toolbar buttons a surface.** Very low effort; restores
   affordance in the default dark theme.
6. **R15 — Names instead of IDs; quiet the status line and CAD readout.** Low
   effort; removes much of the developer-tool feel.
7. **R3 — Enum/ID/version-aware field renderer from existing catalog
   descriptions.** Medium effort; the largest single UX gain for FEM/CFD.
8. **R12 — Auto-load saved runs and add truthful empty states.** Low effort;
   removes a pointless click and wrong guidance.
9. **R6 — One consistent domain switcher.** Low–medium effort; fixes the
   "where am I" problem across SIMULATE and ANALYZE.
10. **R10 — Legends with ticks and docked, axis-labelled history plots.** Medium
    effort; turns result pictures into readable scientific plots.
