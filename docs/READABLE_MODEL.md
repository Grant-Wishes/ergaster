# Readable model: the project as text, for people

Status: phase UI-4 (branch `ui4-leggibile`). Step 1 (generic layer) and step 2 (phrasing layer, readable faces) are implemented in `src/text/` and
tested by `tests/test_readable.c`. Step 3 (the text pane and the two-pane screen) is implemented in `src/ui/textdoc.c`, `src/ui/textpane.c` and
`src/app/readable_shell.c`, tested by `tests/test_textdoc.c`, `tests/test_ui_layout.c` and the native family `--readable-acceptance`. Step 4a (the look of
the mockups, folding, the scene that shows what the text says, the card of an object, the result in place, the + library) is in `src/app/readable_scene.c`,
`src/app/readable_library.c` and the pane; see "Step 4a". Step 4b (who changed what, an agent's draft as a diff, the notes sidecar and the comments, the phrases of the
other domains, the clipped stress scale, the top bar the owner asked for) is in `src/app/readable_review.c`, `src/app/readable_notes.c`, `src/text/comments.c` and
`src/text/phrase.c`; see "Step 4b". Step 4c (the owner's notes on 4b) and step 4e (the sketch mode of the scene; Agent changes that never finish an agent's session) follow
below. Nothing here changes the project format, the Engineering API, MCP or labscript.

## Purpose
The new interface has two panes. On the left is the project written as text: one line per thing, names instead of
IDs, units written out, defaults left out. On the right is the 3D scene with three buttons: ▶ to run, + to add, ⋯ for
more. See [the design system](DESIGN_SYSTEM.md) for typography and controls.

Two rules from the owner:
1. **Simple graphics, full capability.** Every record and field that exists stays reachable. Depth is opened on demand
   (see "Three levels"); none of it is removed.
2. **Coding agents keep their own path.** The Engineering API (322 tools), MCP and labscript are unchanged. The text
   is a view for people; agents never have to write it.

A third rule follows from the second: **the text always shows the live model, whoever changed it.** That covers a
person typing, the scene, the + menu, an agent through the API, labscript, and the built-in Assistant. Changes made by
others are highlighted and attributed.

## Source of truth
The project records stay the only truth: the `AgentRecord`/`AgentField` catalog with 57 types and 611 fields
(`src/agent/records.h`). The text is a translation in both directions:
- **records → text**, the *formatter* (`lab_readable_format`, `lab_readable_format_style`), runs after every revision of the project;
- **text → records**, the *parser* (`lab_readable_apply`), runs when the person pauses typing or presses Enter. It computes the difference to
  the live records and applies it as **one** undoable step: `lab_editor_fork`, then create/edit/delete per record, then
  `lab_editor_publish` with the expected revision.

Invalid text never reaches the model. The line shows an inline diagnostic (line, column, message), and the model stays at its last valid
state.

## Two layers of language
1. **Generic layer, generated, 100 % coverage.** Every record type has a keyword and every field a name:
   ```
   structural.load "load 1"
     study "Bracket bending"
     region "region 1"
     generator "Bracket arm"
     role end
     tolerance 1e-6 mm
     z -1.5 N
   ```
   It is produced from the catalog plus the metadata table (below). New record types get it for free.
2. **Phrasing layer, hand-written, for the common records** (step 2: CAD, materials, structural studies, supports, loads,
   convergence studies, questions; step 4b: circuits, mechanics, thermal, fluids):
   ```
   part "L bracket"
     thickness = 8 mm
     sketch "L profile" on XY: polygon (0, 0) (100 mm, 0) (100 mm, 10 mm) (10 mm, 10 mm) (10 mm, 50 mm) (0, 50 mm)
     extrude "Body" from "L profile" by thickness
   material "steel": density 7800 kg/m³, E 200 GPa, ν 0.3
   static study "Does it hold": T10, mesh 5 mm
     region "L bracket" in "steel" at 20 °C
     fixed left face of "L bracket"
     force 120 N down at side 2 of "Body"
     convergence "mesh check": mesh 16 mm, 3 levels, ratio 2, metric 0
   ask "how much does it bend?": displacement ≤ 0.5 mm of "L bracket" from "Does it hold" with evidence "mesh check"
   ask "light enough?": mass ≤ 1 kg of "L bracket"
   ```

For a displacement check, the bracket demo uses T10 with a 5 mm field and three mesh targets of 16, 8 and 4 mm for the verification.
The field legend uses element averages for displacement. The verification reports the maximum over nodes on the final mesh.
The target is a meshing input, not a measured element size. A refused refinement leaves the verification incomplete.

At 120 N the nodal maximum is about 0.436 mm (about 0.440 mm including the estimated numerical error).
Try 150 N on the same face. The maximum rises to about 0.545 mm and the displacement check fails.
This checks displacement under the specified load. Strength and local stresses need separate checks.

While edits are pending, even changes to comments, the scene hides results and verdicts until the text applies
(usually after a pause of 0.8 s). Resolve errors or undo unfinished edits before saving. Save refuses pending invalid text.
In the library, Clamped fixes all three translations on a solid, just like Fixed. Beams and shells also restrain rotations.

New static and modal solid phrases without an order use quadratic T10 elements. These cost more memory and time.
Specify `T4` to use linear tetrahedra. Old saved studies with order zero export as `legacy T4` and keep their original
settings. When importing older plain text, add `T4` explicitly to reproduce an implicit linear mesh. Generic records,
beams, shells and other study types retain their defaults.

For a beam, compare the section and length against the CAD volume before using the results. A full rectangle
on a hollow extrusion gives a warning even without a question. The API reports area and centroidal moments
for a single extrusion under `structural.study.assumptions` → `extrusion_profile`, in m² and m⁴. These use the sketch axes.
Check section orientation separately. Matching volume alone cannot establish equal bending stiffness.

### The rules of phrasing
- **A phrase is sugar.** Every phrased form parses to exactly the records its generic block gives. The tests build every example and demo
  project from its phrased text and from its generic text: the same bytes come back, and the same records field by field.
- **The formatter phrases a record only when the phrase states it exactly.** The fields a phrase states are its *covered* fields; every
  other field that differs from the default follows as an indented **detail line** in the generic syntax (`tolerance 1e-6 mm`,
  `preconditioner jacobi`). A record that does not fit its phrase (an enum value the phrase has no word for, a reference the phrase cannot
  name, an expression slot it does not show) keeps its generic block, written at the same place.
- **Both forms are always accepted, mixed.** A generic block may stand anywhere, also nested inside a phrase (its fields are then explicit).
  A detail line under a phrase overrides what the phrase states.
- **Nesting follows ownership.** Parameters and features are written inside their part; elements and constraints inside their sketch;
  regions, supports, loads and convergence studies inside their study; a material's one `structural.material` on the material's line. The
  owner a child is written inside is the record it references (`part`, `sketch`, `study`, `target`, `material`).
- **Order.** A text that builds a project must give every table its order. A kind of record is nested only while its nested order is the
  order of its table; otherwise every record of that kind (and the kinds nested in it) keeps its generic block at the place of its kind.
- **Handles.** A phrase writes its record's name, not a handle; the parser derives the handle from the names exactly as the formatter
  derives it (below), so a phrased text matches the live records by the same handles as a generic one. A record without a name field
  (element, constraint, region, support, load, structural material) has the generated handle of its position among its kind.
- **Rename.** A phrase whose name no live record has is a new record, except when it is the only new phrase of its kind and exactly one
  live record of that kind is not in the text, with the same type and owner: then it is that record renamed and keeps its ID.
- **Derived fields.** A value a phrase implies without stating it (the unit kept with a requirement's limit, the yield property of a limit
  `yield of …`) is the phrase's default for that field: it applies at the depth the field is shown, a detail line overrides it, and at a
  shallower depth the live value is kept.

### Grammar (step 2)
Words in `CAPITALS` are values; `[x]` is optional; `NAME` is a quoted string with the escapes of the generic layer. `EXPR` is a CAD
expression, written as it is when the phrase can find its end (not empty, no space at either end, no quote, colon or control character,
balanced parentheses, no comma outside parentheses inside a clause or a list) and quoted otherwise. `Q` is a quantity with its unit
(`8 mm`, `2 kN`, `200 GPa`, `20 °C`); a value of a length, an angle or a number may also be an expression of parameters. `REF` is a
reference: `"name"` looked up by name in the scope of the phrase (below), `type "handle"` (the generic form), or `none`.

**Top level**
```
part "NAME"                                   entity of type part; its parameters and features inside
assembly "NAME"                               entity of type assembly
material "NAME"[: density Q][, E Q, ν N]      material; E and ν (also nu, poisson) are its structural.material
KIND study "NAME"[: CLAUSE {, CLAUSE}]        structural.study; KIND static | modal | nonlinear | buckling | transient (type 0..4)
                                              CLAUSE solid | beam | shell, T4 | T10 | legacy T4, mesh Q, refine N time(s), N mode(s)
ask "NAME": QUANTITY OP LIMIT [of REF] [from CASE {and CASE}]     requirement
  QUANTITY  stress | linearized stress | von Mises stress [along X|Y|Z]   (qualifier 0..2, axis)
            displacement [along X|Y|Z] | buckling factor | frequency | temperature | mass | collapse factor
  OP        ≤ (<=, <, at most) | ≥ (>=, >, at least)
  LIMIT     Q (the unit written is kept with the limit) | yield of REF / N (the yield of a structural material over a safety factor)
  CASE      REF [with evidence REF]            a structural or thermal FEM study, and its convergence study
```
**In a part**
```
[number|length|angle] NAME = EXPR             parameter; the kind word only when the expression implies another kind
                                              (an angle unit deg, rad, ° -> angle; any other letter -> length; else number)
sketch "NAME" on XY|XZ|YZ|REF [: ELEMENT-OR-CONSTRAINT]      a sketch with one element or constraint is written on one line
extrude "NAME" from REF by EXPR [, symmetric]
revolve "NAME" from REF by EXPR, about X|Y|Z
linear pattern "NAME" of REF along X|Y|Z, count EXPR, spacing EXPR
radial pattern "NAME" of REF about X|Y|Z, count EXPR, step EXPR
mirror "NAME" of REF across XY|XZ|YZ [, offset EXPR]
plane "NAME" on XY|XZ|YZ [, offset EXPR]
union "NAME" of REF with REF                  v0.1 Booleans (feature type 7..9): `of` A (input), `with` B (reference); one sweep only
cut "NAME" of REF with REF                    (docs/GEOMETRY.md, "Booleans"): e.g. cut "Drilled plate" of "Plate" with "Hole"
intersect "NAME" of REF with REF
```
References in a part are the features of that part, by name.

**In a sketch** (`V` is a value: `EXPR`, or `~EXPR` for a free value the solver moves, starting from `EXPR`; `~` alone is free with no start)
```
[construction] point (V, V)
[construction] line (V, V) to (V, V)
[construction] rectangle (V, V) size (V, V)
[construction] circle (V, V) radius V
[construction] arc (V, V) radius V, start V, sweep V
[construction] polygon (V, V) (V, V) ...      its points are new point elements, just before it
[construction] polygon E, E, ...              its points are existing point elements
TYPE E [end] [, E [end]] [= EXPR]             constraint: coincident horizontal vertical distance radius diameter angle parallel
                                              perpendicular equal concentric fillet chamfer; `end` is endpoint 1 of a line
fillet|chamfer E [end] [, E [end]] = EXPR     a corner (docs/GEOMETRY.md, "Corners"): `fillet point 4 = 5 mm` (a polygon vertex),
                                              `chamfer line 1 end, line 2 = 2 mm` (two lines), radius or setback
fillet|chamfer rectangle N corner K = EXPR    a corner of a rectangle, K = 1..4 from (x, y) counterclockwise (a_point K - 1)
  E         an element by its label: `circle 2` is the second circle of the sketch in order; or element "handle"
```
**In a study**
```
region REF in REF [at Q]                      structural.region: the part, its structural material (by the name of its material)
fixed [x y z rx ry rz | none] FACE            structural.bc; `fixed` alone fixes x y z
clamped FACE                                  structural.bc with all six degrees of freedom fixed
force VECTOR at FACE                          structural.load type 0; also traction (1), moment (4), line load (5), resultant force (6)
pressure Q on FACE                            type 2
gravity VECTOR on FACE                        type 3 (an acceleration)
convergence "NAME": KIND Q, N levels, ratio N, metric N      verification.study of this study; KIND mesh | time | tolerance | coupling | load step
  VECTOR    Q down | Q up | Q along +x|-x|+y|-y|+z|-z | (Q, Q, Q) [unit]
  FACE      ORIENTATION face of REF                     e.g. bottom face of "L bracket"  (see Faces)
            start face of REF | end face of REF         the caps of an extrude or revolve
            side faces of REF                           all its side walls
            side N [of E] of REF                        the side wall from side N of a profile element (E when the sketch has several)
            side 1 of fillet K of REF                   the face corner K made (fillet K, chamfer K: the K-th of its kind in the sketch)
            side N [of E] of REF in REF                 a wall a Boolean's tool made in a body: `side 1 of "Hole" in "Plate"` (E, N
                                                        in the tool's sketch; the second REF is the generator, the body's base feature)
            plane x|y|z = Q [± Q] of REF                a world construction plane and its tolerance (also +- and +/-)
            point (Q, Q, Q) [unit] [± Q] of REF
            box (Q, Q, Q) [unit] ± (Q, Q, Q) [unit] of REF
            whole region of REF
```
`of REF` after a face names the part; the support or load belongs to the region of the study with that part. After `start face`,
`end face` and `side`, `of REF` names the feature among the features of the parts of the study, and the region is the one of its part.
Sides are counted from 1 in the text (side 1 is the model's side 0: the edge from point 1 to point 2 of a polygon, the bottom edge of a
rectangle). The covered fields of a face are those its selector uses (surface: generator, element, role, side; plane: axis, coordinate,
tolerance; point: centre and tolerance; box: centre and half extents); the tolerance of a surface selector is a detail line.

**Scopes of names.** A feature in a part: the features of that part. An element in a sketch: its label. A part: every entity. A
structural material: the name of its material. A study: structural and thermal FEM studies. A convergence study: verification studies.
When no record of the scope has the name, the name is read as a handle; when several have it, it is a diagnostic.

### Grammar of the other domains (step 4b)
The same shape as step 2: a named record is `KEYWORD "NAME"[: CLAUSE {, CLAUSE}]`, a record without a name is written by what it joins
(`KEYWORD REF to REF[: ...]`, `KEYWORD on REF[: ...]`, `KEYWORD of REF[: ...]`); a clause is a word and its value, or the main value alone first.
The formatter writes a clause in brackets only when its field differs from the default, a clause without brackets always; in the text any clause may
be left out (its field is then the default) and the clauses of a phrase may come in any order. `REF` is `"name"` in the scope of the phrase,
`"handle"` for a record without a name (`"joint 1"`), or `type "handle"`, as in step 2. `V` is a number without a unit: a value whose unit the text
does not model (the target of an actuator, the X direction of a gas inlet) is its bare SI number. A range is `Q .. Q`.

**Circuits** (in `# electrical`)
```
net "NAME"[: ground]                                 net; `net "x"` alone is also its generic header (the same record)
KIND "NAME"[: Q {, Q}][, of REF][, on REF][, driven by CONTROL][, between NETS]          device; KIND resistor | capacitor | inductor |
                                                     voltage source | current source | switch | diode | battery | motor | bridge | dac (type 0..10)
  Q         the parameters of the device in order, each with the unit of its device type, up to the last that differs from the default of that type
            (the first is always written: `capacitor "C1": 1 µF`); `of` the part (entity), `on` the joint
  CONTROL   PIN N of REF (a pin of a controller by its kind and index: `pwm 2 of "PI"`) | "signal" | pin "handle"
  NETS      NET | NET and NET | NET, NET, ... and NET: the device's terminal records, the k-th with ordinal k; NET is a "net", net "handle" or none.
            Always the last clause. Written only when the terminals of the device, in table order, have the ordinals 0, 1, 2 ...
controller "NAME": every Q[, of REF]                 controller; `every` (its period) is always written; its source is a detail line
  PIN N [reads|drives SOURCE][: Q .. Q][, N bits][, Q]    a pin of the controller, written inside it; PIN gpio input | gpio output | adc | pwm | dac;
                                                     `reads` for inputs, `drives` for outputs (both are accepted, and `on`); the range is low .. high
                                                     (voltage), the last value its frequency; SOURCE a "net", "sensor" or "signal" by name
angle|speed sensor "NAME"[: on REF][, of REF]        sensor on a joint, of a part
signal "NAME"[: initially low|high|unknown|high impedance]
not|and|or|delay|comparator gate from REF [and REF] to REF[: delay Q][, threshold Q]     logic: inputs (a signal, or a net for a
                                                     comparator) and the output signal
symbol of REF: at (X, Y)[, rotation N]               the schematic symbol of a device
wire TERMINAL to TERMINAL                            TERMINAL: terminal N of "device" (ordinal + 1) | terminal "handle"; the bends are details
circuit settings                                     electrical_settings; its fields are detail lines
```
**Mechanics** (in `# mechanics`)
```
body of REF[: static|dynamic|kinematic][, Q][, plane|sphere|box|capsule|cylinder collider]
                                                     body of a part, its mass, and its one collider (written on the line when the body has exactly one
                                                     and the collider's centre is the default: `center` is a field of both, its detail line would be the body's)
fixed|revolute|prismatic|distance|spherical joint BODY to BODY[: about (X, Y, Z)][, limits Q .. Q]
  BODY      the name of the part of the body (unique among bodies) | body "handle" | none; `limits` states limited yes and the two limits in the
            unit of the joint (angle for revolute, length for prismatic); the anchors and references are detail lines
torque|force|velocity|servo actuator on REF[: target V][, max V][, gain V]
friction REF on REF[: static N][, dynamic N][, restitution N]       material_pair
link REF to REF                                      material_link: a part and the material it is made of
simulation settings                                  settings; its fields are detail lines
```
**Thermal** (in `# thermal`, `# thermal FEM`)
```
thermal properties of REF[: conductivity Q][, specific heat Q][, emissivity N]     thermal.material of a material
phase change of REF: Q .. Q, latent heat Q           thermal.phase: solidus .. liquidus
thermal node "NAME": Q[, from part mass][, of REF][, at Q][, max Q]     capacity, policy, part, initial and maximum temperature
conductance REF to REF: Q | ideal contact REF to REF | insulated REF to REF     thermal.connection type 0..2
heat source on REF: Q | fixed temperature on REF: Q | convection on REF: Q over Q at Q | radiation on REF: N over Q to Q
                                                     thermal.boundary type 0..3 (power; temperature; coefficient, area, temperature)
coupling REF to REF[: alpha Q][, reference Q][, min Q][, max Q]       thermal.coupling: a device's heat into a node
thermal settings                                     thermal.settings; its fields are detail lines
steady|transient thermal study "NAME": mesh of REF   thermal_fem.study on the mesh of a structural study; its conditions inside:
  fixed temperature Q at FACE | heat flux Q on FACE | convection Q at Q on FACE     thermal_fem.bc type 0..2
  FACE      as in a structural study, named on the regions of the mesh study (which must be written as phrases inside it): an orientation name,
            start/end face of, side N [of E] of, side faces of, plane x|y|z = Q [± Q] of, whole boundary of REF (selector 2)
```
**Fluids** (in `# fluid`)
```
fluid "NAME": density Q, viscosity Q[, specific heat Q][, conductivity Q][, at Q]    fluid.medium; its nodes inside:
  junction|reservoir|vented tank "NAME"              fluid.node of the medium; pressure, volume, area, ... are detail lines
pipe|minor loss|valve|pump "NAME" from REF to REF[: length Q][, diameter Q]          fluid.component; loss, opening, curve ... are details
flow study "NAME" of REF: laminar|SST|ideal gas, NX × NY [× NZ] cells              fluid.study (`x` for ×); its boundaries inside:
  wall | velocity inlet V | pressure outlet Q | slip | periodic at left|right|bottom|top|face N     fluid.bc; the inlet velocity is written
            in m/s (also accepted bare), and bare for an ideal-gas study where it is a direction; faces 4 and 5 of a 3D study are written by number
```
**Matching.** A record without a name is matched to the live records by its position among its kind, as in step 2, except three records whose owner
gives them a key: a terminal written in `between` (its device and ordinal), the collider on a body's line (its body) and a pin inside a controller (its
controller and index) are the live record of that owner with that key (`rd_phrase_match`). A device, a body or a pin written before the others therefore
does not move the others onto other records; a pin whose index is edited, with no live pin at the new index, stays the same pin.

**Stays generic** (no phrase yet): `fluid.interface` (the coupling of a flow study to a structural or thermal FEM
study), an entity that is not a part or an assembly (`entity "Ground"`), and every record that does not fit its phrase (an enum value with no word,
terminals out of order, a thermal condition whose mesh study is not written as a phrase, a collider whose centre is not the default: then every
collider keeps its generic block, by the order rule). The phrases are in
`src/text/phrase.c` after the step-2 ones; `tests/test_readable.c` section 9 tests each of them (a text with every phrase, other spellings,
the fixpoint, diagnostics, phrased edits per domain), and the round trip of every example stays exact.

## Faces
Supports and loads reference surfaces semantically (generator feature, sketch element, side, role start/end/side; never triangle
indices; `include/lab/evaluate.h`, `src/structural/selection.h`). The text writes them as words:
- `start face` / `end face` of a feature for the roles (element 0: every cap triangle of the generator, pattern copies included);
- `side N` of a feature (with `of circle 2` when its sketch has more than one profile element), `side faces` for all its sides;
- `side 1 of fillet 2 of` a feature: the face a fillet or chamfer made (its element is the constraint's ID; a fillet is curved, so it is
  never named by an orientation);
- `side N of "Tool" in "Body"`: a wall a Boolean made from its tool (generator the base extrude "Body", element and side from the
  tool's sketch). The walls of every copy of a patterned tool are one face. In an ambiguous orientation the diagnostic lists such a wall
  in this form;
- **an orientation name** from the evaluated outward normal, when that name is unique on the part.

**Convention.** The world frame of the scene and of the plane selectors: +X right, +Y back (away from the viewer, "forward" in
`docs/PHASE1_FOUNDATION_REPORT.md`), +Z up. A face is named by its outward normal: `right` +x, `left` −x, `back` +y, `front` −y, `top` +z,
`bottom` −z. The normal is taken in the world frame, after the part's transform (a rotated wheel turns its flat side to the back).

**When a name is used.** The candidates of a part are the selections that pick one face: per generator its start cap, its end cap and each
side (element, side). A candidate is oriented when every triangle of its tessellation has the same axis-aligned outward normal (within
1e-9). An orientation names a candidate only when exactly one candidate of the part has it; the formatter writes the name only when the
record's reference is exactly that candidate's (`src/text/faces.c`).

**Parsing.** The name is resolved on the geometry the text describes: after every other record of the edit is applied to the draft, the
draft's CAD is evaluated and the name is mapped to the identical semantic reference. A name that fits no face, or several (two extrudes
starting on the same plane, the two right faces of an L profile), is a diagnostic that lists the candidates; nothing is applied. When the
model changes through another path so that a name is no longer unique, the formatter writes the semantic form (`start face of "Bracket
arm"`) instead. Supports and loads with a face to resolve are created after the faces are known, in text order.

## Three levels of depth
1. **The line**: the essentials of a thing (`LAB_DEPTH_LINE`).
2. **Indented details**: only the fields that differ from their default, one per line (`LAB_DEPTH_DETAIL`).
3. **All settings** (`LAB_DEPTH_ALL`, also the hidden model versions): clicking an object, or ⋯ → All settings, opens the full catalog
   form (`src/app/engineering_fields.c`). The former workspaces stay reachable under ⋯ → Advanced while they are migrated.

A text is read at the depth it was written: a field deeper than that keeps its live value. A phrase states its covered fields at every
depth.

**A literal a parameter drives** (v0.1, `driver_of` in `src/text/readable.c`). A section whose `width_parameter` (`height_parameter`, `web_parameter`, `flange_parameter`)
names a parameter, and an idealization whose `length_parameter` does, take that dimension from the parameter: the solver never reads the literal stored beside it, which
goes stale as soon as the parameter changes (the strut demo said `width 20 mm` / `height 3.5 mm` while `b` and `t` were 4.23 mm, and both agents and a person reading
it were misled). At the line and the detail depth the text does not write a driven literal; the parameter line says what the dimension is:
```
structural.section "Strut section"
  width_parameter "b"
  height_parameter "t"
```
The choice keeps the round trip exact without touching the records or the format: the parser keeps the live literal when the text does not write it and its parameter
still drives it (nothing to apply, nothing re-stamped); a literal the person writes is kept as written; a person who deletes the parameter line gets the literal the
parameter gave (the dimension the solver used), not the stale or the default one. **Every field** (`LAB_DEPTH_ALL`) still writes the stored literal: it is the record as
stored, like its IDs, and an empty project rebuilt from that text has the same records (`test_readable` checks both, `test_driven_literals`). Rejected: writing
`width b` (it would turn the section literal and change the record), and keeping the literal in step with the parameter (a hidden edit at every parameter change, in
the history and in the dependencies of results).

## Metadata table (does not touch the API)
`src/text/field_meta.inc`, generated by `tools/generate_field_meta.py` (`--check` in the generator gate), holds one entry per (record, field):
the unit kind (length, force, modulus, temperature with offset, …), enum labels (`0 static|1 modal|…`, `flags x|y|z`), the reference
target kind(s) and the depth (line, detail, hidden). The catalog descriptions are only read, so the frozen API schema digest does not
change. A test checks that every catalog field has an entry. Targets: `type` (written bare), `a|b` (each written with its type), `*`
(any, with its type), and `a+b`: `a` written bare, `b` with its type. The last is the `element` of a face selector (structural.bc,
structural.load, structural.contact, thermal_fem.bc, fluid.interface): a sketch element, or the fillet/chamfer constraint whose corner
made the face (`element constraint "constraint 1"` in a generic block).

**Defaults** are not written by hand. The default record of a type is the record the create branch of the Engineering API starts from
(`lab_agent_record_initial`, the code `lab_agent_record_apply` runs), with two corrections found where that branch alone does not give a
record the API would accept: for `structural.study`, `structural.nonlinear`, `structural.dynamic` and `fluid.study` the domain's own default
constructor (the one the editors and labscript use) replaces it; a model version still 0 takes the version the catalog description states
("model version 1"; thermal.phase, structural.material, fluid.medium, thermal_fem.study, verification.study). A device's default follows
its device type. Entities carry components (transform, box, display) the catalog does not list; their defaults come from an entity created
in a scratch editor.

## Numbers and units
- **Exact.** A value is written with the shortest decimal that parses back to **exactly** the same binary64 SI value. A unit that is a power
  of ten of the SI unit (mm, kN, MPa, ms, µF, …) is applied to the decimal text (`8 mm` is read as the decimal 8e-3), so every value has a
  shortest exact text in it. A unit with a factor or an offset (deg, °C, in, lbf, psi, rpm, …) is applied in binary64; the formatter searches
  the decimals near the converted value.
- **SI fallback (deg, °C and the other factor units).** The SI unit is written instead when no decimal of 17 significant digits or fewer
  maps back exactly, or when the decimal in the display unit is more than 3 significant digits longer than the SI one: `-0.7 rad` rather
  than `-40.10704565915762 deg`, `250 K` rather than `-23.14999999999998 °C`, but `126.85 °C` for 400 K.
- **Display units and ladders.** Each kind has a display unit, or a ladder by magnitude (the largest magnitude of a tuple; zero takes the
  display unit): length mm; angle deg; temperature °C; stress MPa; **modulus** (Young's modulus, hardening, a temperature table of E) MPa
  below 1 GPa, GPa from 1 GPa; pressure Pa, kPa from 1e3, MPa from 1e6, GPa from 1e9; force N, kN from 1e3, MN from 1e6; moment N·m, kN·m,
  MN·m; line load N/m, kN/m from 1e3; mass g below 1 kg, kg; time ns below 1 µs, µs below 1 ms, ms below 1 s, s; power W, kW, MW; voltage µV,
  mV, V, kV; current pA … kA; resistance mΩ, Ω, kΩ, MΩ, GΩ; capacitance pF, nF, µF, mF, F; inductance nH, µH, mH, H; conductance pS … S;
  the other kinds their SI unit. A requirement's limit is written in the unit stored with it.
- **One parser** for text input knows the SI prefixes, mm/in/ft, N/kN/lbf, Pa/MPa/GPa/bar/psi, °C/K with offset, kg/g/lb, Hz/rpm, deg/rad,
  spellings without middle dots or superscripts (`N.m`, `kg/m3`, `W/m2K`, `kohm`, `uF`), and parameter expressions (`thickness + 2 mm`,
  through `lab_expression`). A dimensional value needs a unit, except zero (a temperature always needs one).

## Names and handles
- **Handles.** A record is referenced by its handle: its name when that name is unique within its type (and shorter than 128 bytes), else
  `<short type name> <position>` (`load 2`, `feature 3`), with a suffix `.2`, `.3` … when that would equal a name. Phrases derive the handles
  of their records the same way from the names written in the text, in text order (`rd_handles_of_names`).
- **Duplicate names.** Two parts may both have a sketch `"WheelSection"`: nested in their parts, each phrase is written by its name and
  references resolve in the part's scope; their handles (`feature 3`, `feature 5`) appear only where a generic block references them.
- **Positions.** Records without names (elements, constraints, regions, supports, loads) are matched by their position among their kind.
  Deleting one of them edits the following ones of that kind in place (the same records, shifted IDs); an element label (`circle 2`) or a
  generic handle (`load 3`) means the record at that position in the text as written.

## Live sync and attribution (step 3 onwards)
- **Done in step 3.** After every revision made elsewhere (the scene, an agent through the API, labscript, the Assistant, the
  chapters, undo) the text is formatted again and merged into the pane block by block. A *block* is a line written at column 0
  and the lines under it, keyed by its words up to the first `:` outside quotes (`static study "Does it hold"`). Four texts are
  kept: the model's text at the last agreement (BASE), what the pane said then (AGREED), the pane now (DOCUMENT) and the model's
  text now (THEIRS). A block the model changed (THEIRS ≠ BASE) takes the model's version, in the person's place and with the
  person's blank lines; every other block keeps the person's version, so comments and the person's own layout survive. The
  formatter's section headings (`# CAD`, …) are never added by a merge. A revision that does not change the text (an undo and its
  redo, the journal of a task) changes nothing. The caret stays at the same place of the same block; the scroll is kept.
- Lines changed elsewhere glow for about three seconds and keep a mark in the gutter for nine; since step 4b they say who changed
  them (see "Step 4b": the identity an API session declared, the Assistant, a script, the scene, undo and redo, the chapters).
- While a person has unapplied edits in a block (DOCUMENT ≠ AGREED) and the model changes **that** block, nothing is
  overwritten: a banner names the block, with "Use the new version" and "Keep mine"; applying waits for the choice. Outside
  changes to other blocks are merged at once, under the person's edits.
- The person's text is applied on a pause of 0.8 s, on Enter, on Save and when the pane loses the keyboard: `lab_readable_apply`
  at the depth the pane shows, then `lab_editor_publish` as one undo step (nothing is published when the difference is empty).
  An invalid text shows its diagnostics in the pane and the model keeps its last valid state; the same text is not tried again
  until it changes. Cmd-Z in the focused pane is the text's own undo; outside it, the model's.
- **Agent drafts** (the existing isolated drafts) are shown as a diff in the text, green and red, with Accept and
  Reject, before they touch the live model (step 4b).
- Comments a person writes are kept in a sidecar `readable.notes` in the project directory, attached to the next
  record. It stays outside the model hash and the format (step 4b, "Notes and comments").

## Interface (replaces the four chapters; step 3)
Implemented in step 3 (`src/app/readable_shell.c`): a person starts on this screen; the scripted families of the earlier phases and
the UI scripts start on the chapters they were written for. The top bar holds the project and its saved state (its menu: save,
open, reload, export), Save, Share (export of the selected part; sharing a project comes later), the agent (`Agent: This Mac ·
no AI` / `an external agent`, the same setting as "Runs on" in the Assistant) and the appearance. The left pane can be resized
with the divider (40 % by default; the assistant tab takes at least half). ▶ runs structural studies through the background solves of
the Study chapter (`lab_hub_solve_question`). ■ stops them. Mass is evaluated directly. Run thermal studies separately.
While edits are pending, verdicts are paused. On applied text each `ask` line ends with the core's verdict and the governing
margin (`meets · 1.6×`, `fails · 0.8×`, `undetermined · <why>`, `out of date: press ▶`), never a number the core did not give.
+ is a placeholder list of templates (part, two materials, a static study, a mass question) that go into the text; ⋯ holds
"All settings for the selection" (the Model chapter's inspector with its Details), the depth of the text (what differs / every
field), the four chapters under ADVANCED, and the console. The chapters have "‹ Simple view" to come back. Notes are kept by the
window only until the sidecar of step 4.

- **Top bar** (since step 4b): Ergaster, SAVE ▾ (save, open, reload and export in one menu), the project and its saved
  state, the agent (`Agent: None` / `Agent: API`, `Agent: API · auto` when its changes apply automatically; the words of ui6, before them `Agent: none` / `Agent: external`). Docs, the appearance and
  Agent changes are under ⋯ → SETTINGS.
- **Left**: tabs `model` (the text), `notes`, `assistant`.
- **Right**: the scene, plus the three buttons. **+** is a searchable library generated from the catalog and grouped by
  domain, with templates. Clicking an object opens a small popover with the line-level fields, "Details", and
  "All settings".
- **Results** appear in place. Each ask-line gets its verdict (`✓ holds · 1.6×`); the scene shows the field with one
  summary card; history and comparison are under ⋯.
- The study and result views become states of this one screen, not separate chapters.

## Step 4a: the scene and progressive disclosure
- **The look of the mockups** (tokens of their CSS in `LabSimpleStyle`, `src/app/readable_shell.c`): a charcoal top bar (Ergaster,
  SAVE as the project menu, the project and its saved state, the agent; step 4b removed SHARE and moved Docs and the appearance under ⋯), a white text pane with flat tabs, monospaced 14/25 with
  the grammar's colours (keywords bold), a white scene without a floor grid, flat round buttons and a grey hint, a view cube at the top right (step 4c; it
  replaced an `ISO` chip at the bottom right). No status bar and no footer on this screen: a sentence is said for a few seconds on the scene's bottom line only for
  what the person did not see happen (step 4c; the status bar comes back with the console). The window
  opens at 1440 × 900 when the screen has room; `LAB_UX_SIZE` asks for an exact size and keeps the window floating above a tiling window manager (which had
  tiled the step-3 captures to 954 points).
- **Folding** is a view state of the pane (`include/lab/textpane.h`). `lab_readable_lines` (the reader of `lab_readable_apply`, applying nothing) says which
  lines are details of which line: the detail lines of a phrase and the detail-depth fields of a generic block. By default they are hidden behind `▸ N more`
  at the end of their line; a click on it, the chevron in the gutter, Cmd-Alt-] / Cmd-Alt-[ or ⋯ → Unfold all open them. The caret or a diagnostic in a folded
  block opens it until they leave (or the pane loses the keyboard); Enter and the arrows go around hidden details. The text, its undo and the round trip are
  untouched (`tests/test_textdoc.c`, "folding").
- **The scene shows the text**: the parts in a neutral grey with soft shading, thin edges, a contact shadow and the tint of their region's material; a support
  as a hatched plate behind its face (hatching on the face when it looks at the camera); a load as a pink arrow with its size in the words of the text, a
  pressure as small arrows over its face. Faces are the triangles of the tessellation the record's selector picks (the FEM mesh's rule). A click on a glyph or a
  part selects its line (scrolled to and marked) and opens a card with the fields of its phrase (size, direction, where, material), Details (the block
  opened in the text) and All settings (the Study chapter's form for supports and loads, the Model chapter's Details for a part). An edit in the card is one
  `LAB_SET_STRUCTURAL_*` command: one undo step, the text follows through the live sync. The caret on a line selects its object in the scene.
- **The result in place**: when ▶'s solves end, the field of the asked question (the caret's ask line, else the first answered) is drawn with the Result
  chapter's drawing (`lab_result_view_draw`), with a legend, a label at the peak (its value and the face next to it, in the words of the text), one card with
  the core's verdicts, values, limits and margins (and the core's sentence when it cannot decide), and a bottom line that switches stress / deformation ×N /
  the model. A safety-factor field is not offered: no result carries one.
- **The + library** (`src/app/readable_library.c`): searchable, grouped (Shapes, Hold & load, Materials, Studies & questions, Circuits · fluids, Mechanics ·
  heat), the common phrases first, the built-in material library, then every record type of the catalog behind "N record types of the catalog" (all of them
  when searching). A shape or a question goes into the text at its place and is applied as typed; a material of the library is applied as the library applies
  it; a support or a load is created on a first face and the scene waits for a click on the face it belongs to (Esc keeps the first face); a record type is
  written as its generic block with its defaults, for the person to complete.

## Step 4b: who changed what, agent drafts, notes, the other domains
- **Who changed it** (`src/app/readable_review.c`). Every path that changes the live model outside the text says so right after its change
  (`lab_readable_attribute(app, who, sentence)`): an API session by the identity it **declared** (its model, else the client it named when it took a task
  over, else its provider; never verified, and the sentence says so), `Assistant` (a task's proposal accepted), `script` (a labscript command of the
  console), `scene` (the card of an object, a face picked for + ), `undo` and `redo`, `chapters` (a change made while ⋯ → Advanced is on show; recorded
  for the revisions no path named). The API host compares the live revision before and after it serves its sockets: the session whose last call left
  the model at that revision is the author. The live sync then marks the changed lines with that word: in the gutter, in place of the line number of
  the first line of each run (the smallest size the canvas draws; a long identity is shortened with "…"), and the whole sentence in the tooltip over the
  gutter of any of its lines (`lab_textpane_mark_changed_by`). Changes no path named stay "Changed elsewhere". ⋯ → **Recent changes** lists the last
  twelve (who, when, how many lines; a click scrolls to the block, found again by its key after edits).
- **An agent's draft as a diff.** The newest API session with an open isolated draft (`draft.create`; READY or AWAITING_REVIEW) is shown in the model
  tab: the draft is formatted, merged with the person's text exactly as the live sync would merge it (comments and layout kept), and the two texts are
  compared line by line (longest common subsequence between the common head and tail). The pane shows a read-only text: unchanged lines with their
  numbers, removed lines red with `−`, added lines green with `+` and no number, a changed line both. A slim bar over it: "GPT proposes 3 changes ·
  Hide · Reject · Accept" (a change is a run of lines that differ; a draft whose changes the text does not show at this depth says so with the
  number of record changes). In this step **Accept** used `draft.commit` (changed in step 4e) and **Reject** used `draft.discard`, with the Assistant's
  rule (`as_session_applicable`): a draft made on an older live revision can only be rejected, one whose experiments or verification are not done
  cannot be applied, and the bar says why. Nothing touches the live model before the click; an accepted draft is one undo step and its lines glow
  with the agent's name. A person who is typing when a draft appears is not interrupted: the bar offers "Show".
- **Notes and comments** (`src/text/comments.c`, `src/app/readable_notes.c`). The notes tab and the person's comments are kept in `readable.notes` in
  the project directory, beside the manifest; `lab_save` writes only its manifest and results, so the file stays, and it is never part of the
  model hash, the project format or the API. It is written 0.8 s after the last change (and when the window closes or another project opens), and
  read when a project opens. **The anchoring rule:** a comment is a run of lines starting with `#` (not the formatter's own headings, the comment
  lines its text writes at column 0); it is attached to the next line that writes a record, by that record's **ID** when the model has it (a
  rename, a reformatting, a reload or an edit from elsewhere does not move it), else by the words of that line up to its first `:` and their
  occurrence (a record typed but not applied yet); with no record after it, to the end of the text. Whenever the text is written again (a depth
  switch, a project opened, a block the model changed in the live sync) every comment is put back directly above its record at that line's
  indentation (a top-level one after a blank line), unless it is already there; a comment whose record was deleted moves to the end of the text,
  so nothing is lost. The list is taken again from the person's text before every apply and every merge.
- **The phrases of the other domains**: see "Grammar of the other domains (step 4b)".
- **The stress colours are clipped** (`result_view.h`, `LabFieldView.clip`; `LAB_STRESS_CLIP` 0.98 in `readable_ui.h`). On the scene the von Mises
  colours of a solid end at the **98th percentile of the element values** (nearest rank, each element counted once): one singular corner (1.27 GPa
  on the demo bracket) no longer turns the rest of the part blue. Values above it are drawn in the top colour; a small cap on the ramp marks it, the
  top label reads `≥ <value>`, a note under the legend says `scale to 98th pct · peak 1.273 GPa`, the label on the part keeps the true peak, and the
  card adds `field peak … · colours to the 98th percentile (…)`. The data are never altered; the chapters keep their full-range scale; shell and
  beam results (drawn by `reduced_structural_view.c`) are not clipped yet.
- **The top bar the owner asked for**: no SHARE; SAVE ▾ is the one menu for saving and exporting (Save, Open project…, Reload saved project; Export:
  the selected part as STL, STEP and a report later); the agent keeps its word, `Agent: none` (since step 4c) or `Agent: external`, and its menu lists
  the agents connected now as they declared themselves; Docs and the appearance (System, Dark, Light) moved to ⋯ → SETTINGS, a set-once preference;
  the wordmark uses `LAB_PRODUCT_NAME` from `include/lab/platform.h`, just like the window title.
- Tests: `test_textdoc` (who in the gutter and the tooltip, the marks going, a read-only pane, the lines of a diff), `test_readable` (the phrases of the
  domains; comments attached by ID through reformatting at both depths, a rename, a deletion, a save and a load), `test_ui_layout` (the proposal shown,
  hidden and made on an older model, the lines changed by an agent and their tooltip, the recent changes, the agent menu with an agent connected, the
  SAVE menu), and `--readable-acceptance` (holds for `tmp/ui4c`: the clipped stress map, a draft as a diff accepted with its attribution, the recent
  changes, a second draft rejected, the notes and comments back after a save and a reopen and after a full re-render, the controlled arm's circuit
  in phrases).

## Step 4c: the owner's notes on 4b
- **Agent changes, two modes** (`src/app/readable_review.c`), chosen in the Agent menu of the top bar (CHANGES FROM AN AGENT) and in ⋯ → SETTINGS ("Changes from
  an agent"), kept per user beside the appearance (`agent_changes.txt` in the state directory): **Ask before applying** (the default: the diff and its bar,
  Accept, Reject, as in 4b) and **Apply automatically** (like the "auto" of Claude Code or Codex). Automatically, nothing of an agent's draft is on show while the
  agent works; once its session has been quiet for `AUTO_SETTLE` (1.5 s: its burst of edits is over) the host makes the call the person's Accept would make,
  `draft.commit`, when the rule of Apply (`as_session_applicable`) allows it (**replaced in step 4e**: the host applies the draft and the session goes on). The change then glows with its author in the gutter (the tooltip says "applied
  automatically"), is in ⋯ → Recent changes (marked `auto`) and is one undo step, like an accepted one. A draft made on an older model is never forced: it is
  discarded (`draft.discard`), a note says why at the bottom of the scene ("Not applied: Claude's draft was made on an older model, so it was rejected") and an
  entry stays in the recent changes ("Claude · not applied"; a click says the note again). A draft that is not complete (its experiments or verification not
  finished) waits, shows the bar with why once the agent is quiet, and applies by itself when it becomes complete. The person's unapplied typing is applied first,
  on its pause. A session that has committed is finished (one candidate per session, `docs/AGENT_SESSIONS.md`): an agent that goes on after the commit opens a new
  session, as after its own `draft.commit`. The Engineering API, its schemas, MCP and labscript are unchanged: the host does what the click would do.
- **"Agent: none"**: with no AI agent the selector reads exactly `Agent: none`; inside its menu the choice is "None — the built-in engine, no AI". The built-in
  engine is unchanged. (v0.1: a program connected to the Engineering API socket now, such as Codex or Claude Code through `tools/lab_mcp.py`, is an AI in use: the
  selector then reads `Agent: external`, `· auto` in Apply automatically, whatever "Runs on" says.)
- **The bottom of the scene.** The application's status messages are no longer mirrored there (only its errors). A sentence is said only for what the person did
  not see happen: an agent's change or the Assistant's, applied ("Applied (GPT): thickness 10 mm → 12 mm, force 3 kN → 2.5 kN and 1 more", "Applied
  automatically (GPT): force 2.5 kN → 3 kN"), undo and redo ("Undone: …"), a draft rejected, a refusal. The words come from the text: per changed block, the
  first changed line before and after, the words that differ with their unit and the word they belong to (`displacement 0.5 mm → 0.8 mm`), else "<line> changed".
  Edits the person makes in the text, the card of an object, + or the console say nothing. A sentence is on show 2.5 s and fades in 0.6 s (an error or a note:
  6 s); with nothing to say the line is empty. The orbit hint moved to Docs.
- **The view cube** (`readable_scene.c`) replaces the `ISO ▾` chip, at the top right of the scene as in most 3D tools: the six sides of the model (Front, Back,
  Left, Right, Top, Bottom), turned as the camera turns and drawn with the 2D canvas (a word is written on a side only when it fits at the canvas's 13 points).
  A click on a side looks from that side (`lab_app_standard_view`) and frames the model; the tooltip is "View", or the side under the pointer; **▾** under it
  lists Iso, Front, Back, Left, Right, Top, Bottom and Fit everything. The card of verdicts and the legend of a result moved under the cube; the sentence after
  the round buttons leaves room for it.
- Tests (4c; the agent tests are updated by step 4e): `test_ui_layout` (the agent menu with "Apply automatically" and `Agent: external · auto`, `Agent: none` with no AI, a draft applied by itself once the
  session is quiet and not before, a stale draft rejected with its note in the recent changes, the sentence of an undo, no sentence for a change no path named,
  the cube clicked on its top), and `--readable-acceptance` (holds for `tmp/ui4d`: the agent menu with both modes, a draft applied automatically with its glow and
  its sentence and no bar on the way, the stale draft rejected and listed, ⋯ → Settings back to Ask before applying, the cube's top and its views; the bottom of
  the scene empty after the person's typing and after an edit in a card).

## Step 4e: the sketch mode of the scene, and agents that go on
**Sketch mode** (`src/app/readable_sketch.c`, the pure geometry in `src/app/sketch_tools.c`). The v0.1 scope "A": a profile drawn in the scene, written in the text.
- **Entry**: + → Shapes → **Profile (sketch)**; **edit sketch**, a link at the end of the line of the sketch the caret is in (a clickable note of the pane,
  `LabTextNote.action`, `lab_textpane_take_action`); **Sketch ✎** on the card of a part opened from a face (the sketch whose profile made that face).
- **The plane first**: a bar in place of ▶ + ⋯ — `Sketch on XY · XZ · YZ`, the plane features of the target part, `in a new part ▾` (a chip that cycles through
  the parts), and "or click a flat face". In an empty model the three base planes are drawn as squares through the origin (the one under the pointer or its chip in
  the colour of the selection; a click inside one takes it); with parts only the plane of the chip under the pointer is drawn, and the face under the pointer is
  highlighted (amber when it cannot hold a sketch). A face must be flat and parallel to XY, XZ or YZ in its part's frame (v0.1, said when it is not); it gets an
  offset plane of its own (`plane "top of Extrude 1" on XY, offset 10 mm`, named by its side and its solid). The camera eases (0.45 s) to look straight at the plane
  (orthographic, its normal towards the eye, sketch x to the right) and the rest of the model is dimmed; Done or Esc ease it back and frame what is there.
- **The bar of tools**: round buttons in the look of ▶ + ⋯ (a flat disc, a white glyph drawn with the canvas; blue when chosen): Done (green), Cancel, **Line**
  (a polyline: each click a point; a click on its first point closes it into one `polygon (…)` of up to 32 points; Enter, Esc or a click on the last point end an
  open chain of `line`s), **Rectangle** (two corners), **Circle** (centre, a point), **Arc** (start, end, a point on it: the counterclockwise arc through the three),
  **Fillet** and **Chamfer** (a click on a corner — a rectangle's, a polygon's vertex, two lines that meet — then its size in a popover: the corner constraints of
  docs/GEOMETRY.md, `fillet rectangle 1 corner 3 = 8 mm`), **Dimension** (a click on a line, a side or a circle, then its value in a popover with a quantity or an
  expression of the part's parameters: a rectangle's width or height and a radius edit the element's expression; a line or a polygon side becomes a `distance`
  constraint with its far end freed, so that the solver moves it along the side), **Construction** (what is drawn next guides and is not profile; drawn dashed). A
  bar narrower than its buttons wraps onto two rows. The hint under the bar says what the next click does.
- **Snapping** (`lab_sketch_snap`, priority in that order, 9 points around the pointer): the points of the sketch and the ones just clicked, line and arc ends,
  rectangle corners, the origin and the outline of the face drawn on (the ends of its profile's curves when it is a cap of the solid, its box otherwise) — a square
  marker; centres of circles, arcs and of the face — a ringed cross; middles of lines and sides — a triangle; else the vertical and the horizontal through such a point
  (dashed guides across the scene, a × marker), and the grid. The grid step reads well (1, 2 or 5 × 10ⁿ mm, about 36 points a cell) and a point on it is exactly the
  value its text has: `45 mm` in an expression is strtod("45") × 0.001, and the grid gives that double (`lab_sketch_grid_round`); a size computed from two such points
  is put back on its short decimal (`lab_sketch_tidy`, at most 0.1 pm), so the text reads `size (64 mm, 40 mm)`, never `63.99999999999999 mm`.
- **Typed values**: while a line, a rectangle or a circle is being drawn, typing opens a small box at the pointer: `length 100|` (Tab: `angle`), `width` / `height`,
  `radius`; a bare number is mm (deg for the angle), an expression of parameters is allowed; Enter places the point (a size typed is the size written, exactly).
- **Validity, live**: the bottom line of the scene says what `lab_profile_extract` (and the solver) say of the draft: `✓ Closed profile · 1 region · 2546.3 mm²`, or
  `Not a closed profile yet: <its message>` (an open chain, a self-intersection, a fillet too large for its corner…), in the colour of a warning. A fillet, a chamfer or a
  dimension that would break a valid profile is not kept: the popover says why.
- **The records path**: the session is a list of finished actions replayed on a fork of the live model (`lab_editor_fork`, the commands the text's apply uses:
  `LAB_CREATE_PART`, `LAB_CREATE_FEATURE` for the plane and the sketch, `LAB_ADD_ELEMENT`, `LAB_ADD_CONSTRAINT`, `LAB_EDIT_ELEMENT` / `LAB_EDIT_CONSTRAINT`). One action
  is one step of the session's undo (Cmd-Z / Shift-Cmd-Z rebuild the draft without it); when the live model moves while the person draws (an agent, the text) the draft
  is rebuilt on the newest model. **Done** publishes it as one undo step (`lab_editor_publish`); the text shows the sketch in its phrases through the live sync (marked
  `scene`). **Esc** ends what is being drawn, then (twice, when something was drawn) the session: nothing reaches the model. The live model and the text never see a
  half-drawn sketch.
- **After Done**, a card at the top left: `Extrude…` (default 10 mm, out of the face it was drawn on), `Revolve…` (360 deg about the plane's vertical axis), and, for a
  sketch drawn on a face of a solid, `Cut through <the solid>` (the v0.1 Boolean: an extrude of the profile into the solid by its depth along the plane's normal, then
  `cut "Cut 1" of "<solid>" with "Hole 1"`), with a field for the distance, the angle or the depth (an expression of parameters allowed). It is evaluated on a fork first:
  a refusal (`a blind pocket is v0.2`, an unknown parameter) is said in the card and nothing is published; otherwise it is one undo step. "Not now" keeps the sketch.
- **Limits, said where they bite**: 128 elements per sketch (`A sketch holds at most 128 elements: this one is full`), 32 points per polygon (the polyline stops there and
  says so), planes parallel to XY, XZ or YZ only (the plane bar says it; a slanted face says it when clicked).
- Gate: `test_ui_layout` — the unit tests of the geometry (anchors, every kind of snap and its exact value, the grid step, the polyline becoming a polygon or open lines
  and the 32-point limit, the arc through three points), an end-to-end run headless (a rectangle with a filleted corner on XY made a solid, a circle on its top face cut
  through: the text and the volume exactly, the session's undo and redo, Done as one undo step, a refused fillet, a refused solid, Esc twice), and the surfaces `simple:
  sketch, …` and `popover: simple, sketch dimension` at every size, appearance, scale and text size; `--readable-acceptance` (holds `ui4e-s1` … `ui4e-s11` for `tmp/ui4e`).

**Agent changes that never finish an agent's session** (`lab_agent_draft_apply`, `lab_agent_draft_follow`, include/lab/agent.h; `src/app/readable_review.c`). In 4c,
Apply automatically (and Accept) made the host call `draft.commit`, so the session became APPLIED: an agent that paused for more than 1.5 s and went on got
`INVALID_SESSION_STATE` and had to open a new session (eight per host by default), which changed its workflow. Now the window applies an open draft **without finishing
the session**: what the draft holds beyond its base is published into the live model as one undo step (the session's current results are copied as `draft.commit` copies
them) and the session stays open on the same draft, whose base becomes the new live revision. The agent never notices: its next edit goes into the same draft and is
applied at its next pause or proposed again in Ask. In Ask, an external `draft.commit` returns `PERMISSION_DENIED` immediately.
The person reviews the pending edits. Reject discards only those edits and ends the session. A session whose provider said it is finished (AWAITING_REVIEW) is still committed on Accept. A draft with
nothing new follows the live model when it moves (the person typed, undid, another session applied): it takes the live model as one edit of the draft, so what the agent
does next is made on the newest model. A draft whose own changes were made on an older model is never forced and **no longer discarded by itself**: the bar shows it
(`made on an older model: it is never forced. Reject it, or let the agent go on and decide then`), the agent can go on calling tools, and only the person's Reject ends
it. In Apply automatically, a person who starts typing gets the agent's current changes first (they merge in the text under the person's edits instead of the draft
going stale). The Engineering API, its tools, schemas, states and MCP are unchanged (the frozen schema digest holds); the docs of the sessions say what the host does
(docs/AGENT_SESSIONS.md, "The window applies a draft, the session goes on").
- Tests: `test_ui_layout` — in Ask the person accepts two successive changes and rejects the third. The first two remain.
  In Auto the agent commits after two automatic approvals. The surfaces include
  "applied automatically by an agent" (the session open after the apply, the next edit after a pause applied too), "a stale draft waits for the person" (not discarded,
  the agent goes on) and "accepted, the agent goes on"; `--readable-acceptance` (the same in the window: an agent applied automatically, a five-second pause, its next
  change applied in the same session, its own `draft.commit`; a stale draft that waits for Reject; holds `ui4e-n2`, `ui4e-n3`).

## v0.1: the three gaps
**Results that survive a save and a reopen (C2).** The results of ▶ are the project's: kept in the store of the editor, saved with the project, read again when it opens
([RESULT_STORE.md](RESULT_STORE.md) §9). A project reopened shows the verdicts of its ask lines and the field of its question with its card at once, without a solve; an edit
says `out of date: press ▶` and hides the field; a result that cannot be read is left out and said once on the scene. No format change. Window shots: `tmp/ui5/c2-solve`
(▶ then Cmd-S), `tmp/ui5/c2-reopen` (the reopened project: `meets · 2.68×` on the ask line, the field and the card; the edit `t = 3 mm` out of date).

**Live agent sessions** (GPT through the Codex CLI, Claude through Claude Code; setup in [AGENTS_QUICKSTART.md](AGENTS_QUICKSTART.md)). The task, on a demo made for it
(`build/ui5-strut.lab`, from the text of the strip fixture: a 1 m steel strut, 20 × 3.5 mm, a beam buckling study with a four-level ladder, `ask "does it buckle?": buckling
factor ≥ 2 … with evidence "mesh check"` and a mass question): *make the strut as light as possible while the buckling question still meets*. The L bracket was tried
first and set aside: its solid T4 bending ladder diverges at every affordable mesh (0.11, 0.27, 0.62 mm for 10, 5, 2.5 mm), so the core answers UNDETERMINED at every
thickness and no candidate can meet; a beam bending arm meets at 12 mm but the beam is exact at every level and the ladder's trend reads DIVERGING (UNDETERMINED at 9.5 mm
with a margin of 1.07): both are findings about the demo, not about the agents. Each run is under a minute; the window runs on its own workspace and photographs itself
(`LAB_CAPTURE_SELF`, below). What happened:

| run | mode in the window | what the agent did | window |
|---|---|---|---|
| GPT 1 (`tmp/ui5/gpt-ask-run1`) | Ask before applying | read the model (parts, parameters, requirements, studies, assumptions), made the section **square** (b = t; the strip buckles about its thin side), two candidates with the ladder, then ran out of experiments | "gpt-6.3-astra proposes 1 change" (b, t 4.25 mm as a diff); Accept: the lines glow `gpt-…`, "Applied (gpt-6.3-astra): b 20 mm → 4.25 mm" |
| Claude 1 (`tmp/ui5/claude-run1`) | Ask, the person **Rejects** its first proposal (4.3 mm), then Apply automatically | squared the section too; after the Reject it opened a new session by itself; its next drafts were applied at its pauses (4.3, then 4.24 mm) | "claude-opus proposes 1 change"; Reject; "Applied automatically (claude-opus): b 20 mm → 4.3 mm"; ⋯ → Recent changes: two `auto` entries; the ask line `meets · 1.01×` from its own ladder, no ▶ |
| GPT 2 (`tmp/ui5/gpt-ask`), after the fixes below | Ask before applying | no refused call; 4 candidates, b = t = 4.229498 mm (factor 2.000001, MEETS, mass 549.5 → 140.4 g) | `Agent: external` while connected; Accept; the ask line `meets · 1×` with the agent's evidence |
| Claude 2 (`tmp/ui5/claude`), after the fixes | as Claude 1 | its call after the Reject was refused by the bridge with "this session is finished (REJECTED): the person rejected its draft in the Ergaster window"; it started again in a new session: 4.25, then 4.23 mm square (factor 2.001, MEETS, 140 g) | `Agent: external` and `Agent: external · auto`; "Rejected: claude-opus's draft is discarded, the model is unchanged"; "Applied automatically (claude-opus): b 20 mm → 4.25 mm"; the ask line `meets · 1×` |

**What the agents found confusing** (their own words, in their reports) and what was changed, on the host and docs side only (no tool, schema or state of the API changed;
the frozen digest holds):
- GPT: "each four-level convergence study consumed four of eight experiments, limiting testing to two completed candidates". The window's host now lets a session ask for up
  to 32 experiments (the default stays 8, the policy of AGENT_SESSIONS.md), the quickstart starts the bridge with `--max-experiments 32`, and the bridge adds to a budget
  refusal why it happened and what to do.
- GPT and Claude: the first edit is refused without `draft_create`. The bridge opens the draft at that refusal and repeats the edit (MCP.md).
- Claude: "the first draft was rejected while I worked, and the session went final without telling me. My next verification run then quietly solved the live model". The
  bridge now reads the session before each call and reports a session the window finished, once, as the refusal of that call; the next call opens a new session.
- Claude (both runs): after an automatic apply, `draft_diff` showed 0 changes and "live and draft drift apart without any signal". The bridge adds `bridge_note` to the
  next result: the project moved under the draft (the window applied it) and `draft_diff` lists only what is new (checked with a scripted MCP client on the window in Apply
  automatically; not yet seen by a live agent: the second Claude run predates it).
- Claude 2: a Reject carries no reason ("I couldn't tell whether the rejection was about the change itself"): the window has no field for one; left for a later step.
- Reported then, fixed since (17 Dec 2026): GPT on the rounding of the verdict titles (both 1.99982 and 2.000001 read "2" next to the limit 2): the value, the ends of its
  band and a margin are shown with the digits that keep them on their side of the limit (`lab_format_against`, [DISPLAY_FORMATTING.md](DISPLAY_FORMATTING.md)), and the core's
  sentences too ("the conservative end 2.000001 meets the limit 2"); the generic block `structural.section` kept its stored `width 20 mm` / `height 3.5 mm` while `b` and `t`
  drove the section: the text now writes the parameter lines and not the stale literals ("A literal a parameter drives", above); the load of the strut read
  `6.579736267392906 N` on its arrow: the labels of the scene go through the display formatter (`6.58 N`; the text keeps the exact number); the beam whose ladder read
  DIVERGING because it is exact at every level reads STATIONARY (zero changes), and the L bracket's displacement converges with T10, its mesh ladders refining the thickness too
  ([NUMERICAL_VERIFICATION.md](NUMERICAL_VERIFICATION.md), "Zero changes, growing ladders and ladders that refine every direction"); with T4 its ladder is honestly not
  converging, and the reason says why. Still open: Claude on the `MODE_ORDER_CHANGED` warning of a square section (two equal modes) that does not say whether it counts.
  `Agent: none` was shown while an agent was connected (fixed then: `Agent: external`).

**The legacy CAD acceptance** (`--cad-acceptance`) failed at a different frame each run (2, 7 or 9: "New Sketch opens aligned transactional edit mode"): since step 4a the
window opens at 1440 × 900, and a tiling window manager (OmniWM) resizes it to 954 × 1013 a few frames later, so a click at a control found in the previous frame's registry
landed elsewhere. The acceptance now waits a frame whenever the size changed, and reaches the old flow as a person does: it starts on the two-pane screen and opens ⋯ →
ADVANCED → Model (52 checks, six runs in Dark, Light and System: all pass). The two-pane screen is unchanged.

**Development aids.** `LAB_CAPTURE_SELF=1`: the holds of the acceptance and the `shot` of `LAB_UX_SCRIPT` draw the frame a second time into an offscreen target and write it
as a PNG (`lab_native_save_texture_png`, Metal; nothing on Linux): a window that the window manager keeps on a hidden workspace is not drawn by the system, so `screencapture`
returned a stale picture. `LAB_UX_SCRIPT` gained `simple`, `changes ask|auto`, `until "Label" S`, `until-file PATH S`, `until-said WORDS S` (the script waits, the window keeps
serving the API).

## ui6: the owner's hands-on review (no useless text)
The rule: short labels only; no grey sublines under menu items, no disclaimers, no prose in settings; what a choice means is its tooltip, the rest is in Docs; every capability stays
reachable. The font is unchanged (a later decision, with the icon set).
- **The view cube** (`readable_scene.c`). The layout engine takes the press on the cube; what it becomes is decided by what follows (`lab_readable_cube_event`): a press that moves more
  than `CUBE_DRAG` (4 points) **orbits** the camera with the pointer (the cube turns with it) and its release snaps nothing; less is a **click**, which looks from the face, the **edge**
  or the **corner** under it (on a face, the outer bands beyond `CUBE_EDGE` = 0.6 of its half-width are its edges, two bands its corners; the hover lights the region a click would take)
  with an eased turn of `VIEW_EASE` (0.35 s, ease-out). Seen from the top only the top face is visible, and its edge bands lead out of it. A second click at once (0.4 s, the same point),
  or **⌂** under the cube, goes home to the iso view; **▾** lists the views (eased too). Nothing locks: a turn under way gives up as soon as anything else moves the camera (a drag of the
  scene, the wheel, a pan), and after a snap the scene orbits, pans and zooms as before. An edge or a corner is not a named view (`standard_view` 7).
- **Tooltips** (`src/ui/ui.c`, for every control of the application): a press, or a menu that opens, hides the tooltip of the control under the pointer until the pointer has left that
  control and come back (then the usual delay); nothing is shown while a button is held. A press before the pointer rested anywhere holds the tooltip that comes up under it.
- **The Agent menu**: `None` and `API` (an external agent through the Engineering API), then `Ask before applying` and `Apply automatically`, the agents connected now (their identity
  "declared, not verified" in the tooltip) and Agent settings; no sublines, no disclaimer. The top bar reads `Agent: None`, `Agent: API`, `Agent: API · auto`.
- **Assistant settings**: short labelled rows: Agent (None | API), Changes (ask | automatic), API path (one line, Copy), then the provider session (Provider, Sends: a few words, the full
  account of what leaves this Mac in the tooltip, Model, Program or Endpoint, Key, Goal, Tool budget, Access, Cancel, Save, Run). Nothing wraps or runs off the sheet.
- **The assistant tab** (`assistant.c`, `lab_assistant_declare_pane`): a list of one-line rows (the tasks, then the agents, each with the glyph and the word of its state, the full name in
  the tooltip), New task, Connect an agent, History (folded), Assistant settings. A row opens one task or session: ‹ Assistant, its title, its state, one card with what decides (the change,
  one line per verdict with the core's word and value, Reject and Accept; the core's reason and summary when nothing is proposed; Run or Cancel), **Details** for everything the chapter
  shows (what was asked, the verdicts with their scope and confidence, the summary, the attempts), and **⋯** for the rest (Compare, Edit, Run again as a copy, Delete the variant, Delete
  this task, Stop this session, Open its completed runs, In the Assistant chapter). A new task is the sentence with its range, budget and name behind Details. The Assistant chapter
  (⋯ → Advanced) is unchanged.
- **Delegated tasks in Ask.** The agent records attempts and proposes a point. Review the values and evidence
  in the task card and choose Accept or Reject there. The working draft can hold a different trial point.
  Rejecting that draft leaves the task proposal pending. The journal counts as unsaved work. A proposal by
  attempt creates no project variant until Accept. Compare requires a variant that already exists.
- **Removed** from the menus and popovers of the two-pane screen: the SAVE note "STEP and a report come later…" (and "select a part first"); under ⋯ the sublines of Unfold all, Text: every
  field, the four chapters and Docs (Recent changes keeps its count); "the 3D view" under Iso; the recent changes' long empty sentence; the + library's "Anything can also be written in the
  text"; the proposal bar's long reason (a short word, the reason in the tooltip); the captions of the task sentence's menus and of Connect an agent (tooltips now); "(v0.1)" in the
  sketch mode's messages.
- Gate: `test_ui_layout` — the units `cube_gestures` (the threshold, an orbit that never snaps, a face, an edge, a corner, orbit, pan and zoom after a snap, a turn given up, home by the
  button and by a double click) and `tooltips_after_a_press` (⋯, + with no rest, an old icon button), and the surfaces of the cube along an edge, ⋯ clicked with the pointer on it, the
  assistant tab (a proposal, Details, a run that could not judge, ⋯, a new task, Details of a new task, an agent's session, the history) and the Assistant settings opened from the two-pane
  screen (external, a local program, a hosted model); `test_ui_assistant` (the settings' short rows, what leaves this Mac in the tooltip); `--readable-acceptance` (holds `ui6-*` for `tmp/ui6`).

## ui7: the icon set and the fonts chosen by the owner
Icons **B, pieno arrotondato** and **Inter + JetBrains Mono** (bundled under `assets/icons` and `assets/fonts`).
- **Icons** (`assets/icons`, `tools/generate_icons.py` → `src/ui/icons.generated.h`, `src/ui/icons.c`; DESIGN_SYSTEM.md): every glyph of the two-pane screen is a shape of the set drawn
  at the exact device size: ▶ ■ + ⋯ on the round buttons (22), the sketch bar (tools 20, Done and Cancel 22), the menus ⋯, SAVE and Agent (16: settings, unfold or fold, code, history,
  part, static study, result chart, assistant, console, sun or moon, agent, docs; save, open, reload, export), the library (16, white on its tile, holes in the tile's colour: block,
  cylinder, sketch, revolve, part; fixed, clamped, roller, force, pressure, moment, gravity; material; the questions and studies; a record type by what it is), the magnifier of its
  search, the chevrons (bar 12, folds 11), ⌂ and ▾ under the cube (12), the verdict notes of the text (14: meets, fails, undetermined, out of date, not evaluated, solving) with the ▶ of
  "press ▶" as the run icon, the pills of the result card, the ✓ of "Closed profile", the glyphs of the assistant tab (draft, proposal, applied, rejected, ⋯), and the kit's states and
  verdicts. The earlier names of `LabIcon` draw the new glyph of the same meaning, so the chapters (⋯ → Advanced) have the new icons too.
- **Fonts**: the text of the model, fields and code in JetBrains Mono (static Regular, Medium and SemiBold, its own file per weight; same 0.6 em advance as Roboto Mono, so no line
  moves); the interface stays Inter, whose weights are still synthesised from the variable file (static Inter files would be picked up as they are). Every character the interface
  writes is drawn by one of the two faces at every weight (`test_design`, `faces`).
- **A load's label** in the scene is in the unit of its text ("force 2 kN down": 2 kN, it read 2000 N; `load_words`, `test_ui_layout` `scene_labels`).
- Screenshots: `tmp/ui7` (`LAB_UX_SIZE=1440x900 LAB_CAPTURE_SELF=1 lab --readable-acceptance`); the + library unfiltered is `ui7-library-open`. A hold whose step acts at once
  (the library, the dark theme) holds alone (`hold_alone`): the window photographs the frame after the tick.

## Code
- `include/lab/readable.h`: the public functions (format in a style, apply, handles, defaults, quantities).
- `src/text/readable.c`: the catalog index, the generic layer, the reader (indentation, nested generic blocks, detail lines), the
  difference and its application; `src/text/readable_internal.h` shares it with the phrasing layer.
- `src/text/phrase.c`: every phrase in both directions, written next to each other.
- `src/text/faces.c`: the candidates of a part and their orientation.
- `src/text/quantity.c`: exact quantities; `src/text/field_meta.inc` and `tools/generate_field_meta.py`: the metadata.
- `include/lab/textdoc.h`, `src/ui/textdoc.c`: the document model of the pane (any length, line index, caret and selection, word
  and line moves, indentation kept on Enter, Tab/Shift-Tab, grouped undo, replacement that keeps the caret).
- `include/lab/textpane.h`, `src/ui/textpane.c`: the widget, a custom leaf of the layout engine (soft-wrapped rows, gutter,
  scroll, mouse and keyboard, the grammar's colours, inline diagnostics, end-of-line notes, the glow).
- `src/app/readable_shell.c`: the two-pane screen, live sync and merge, apply on pause, the round buttons and their popovers;
  `src/app/readable_acceptance.c`: the native family `--readable-acceptance` (holds for `tools/mac_window_shots.py`).
- `src/app/readable_review.c` (step 4b): who changed the model, the recent changes, an agent's draft as a diff and its bar; Agent changes, ask or apply
  automatically (step 4c), the session going on (step 4e);
- `src/app/readable_sketch.c` (step 4e): the sketch mode of the scene; `src/app/sketch_tools.c`: its geometry (snapping, the grid, polylines, arcs), tested on its own;
  `src/app/readable_notes.c`: the sidecar `readable.notes`; `src/text/comments.c`: the comments of a text and where they go when it is written again.

## Order of work
1. Metadata table, formatter, round-trip test on every example and demo project. **Done.**
2. Parser and diff-apply; the inline diagnostics; the phrasing layer and readable faces. **Done.**
3. A text-buffer widget with a real document model, replacing the 1 KB `lab_ui_textarea` for this pane, and the
   two-pane layout (today the left column is capped at 25 %). **Done.**
4. Buttons, the + library, popovers, results in place (**4a done**); attribution, agent drafts as a diff, the notes sidecar, the phrases of circuits,
   mechanics, thermal and fluids, the clipped stress scale (**4b done**); the owner's notes on 4b: Agent changes (ask / apply automatically), `Agent: none`, a quiet
   bottom line, the view cube (**4c done**); the sketch mode of the scene (v0.1 scope "A") and agent sessions that go on after the window applies them (**4e done**).
5. The v0.1 gaps (**done**, see "v0.1: the three gaps"):
   - persistent results (C2);
   - live GPT and Claude agent sessions;
   - the legacy CAD acceptance flow.
