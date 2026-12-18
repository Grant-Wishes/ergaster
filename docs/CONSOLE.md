# Console protocol v1

GUI console and `labctl` use `lab_console` and the same Command Core. Commands
are case-sensitive, one per line; quote names/paths with spaces. Escape quotes
and backslashes with backslash. All quantities are SI doubles; rotations radians.
The `help` command lists syntax. Core results have code, ID and message; console
renders `CODE id=N: message`. `list` and `inspect` render readable records.

```
entity.create box|generic|assembly "name" [parent_id]
entity.rename id "name"
entity.delete id
entity.reparent id parent_id
entity.move id x y z
entity.rotate id rx ry rz
entity.scale id sx sy sz
entity.size id width depth height
graph.create "name" cyclic|dag
graph.node graph_id entity_id
graph.port node_id "name"
graph.connect source_port_id destination_port_id
begin
commit
rollback
undo
redo
list
inspect id
save "directory.lab"
load "directory.lab"
help
```

Move/rotate/scale replace the indicated local values, preserving other transform
values. Create returns its allocated ID. New boxes are 1 m cubes. Parent defaults
to root. Delete removes a subtree, unless a domain graph references it. Reparent
preserves local coordinates. Any console error during a transaction rolls back
that transaction, including syntax errors. Nested transactions are unsupported.
Save/load and history operations require no active transaction. An empty commit
does not create history. Successful load clears history and adopts the saved
allocator namespace. No simulation commands are present.

`labctl [--load directory.lab] [--script commands.txt]` reads stdin when no script
is given, prints results, stops with nonzero status on the first failure and rolls
back an unfinished transaction at EOF. Lines starting with `#` are script comments.
In the native console, type `help` for a concise syntax reference.

## CAD protocol additions (operation model 2, evaluator 1)

`cad.help` prints the CAD syntax. All expression arguments with spaces must be
quoted. IDs printed by creation commands are authoritative. Examples assume a
blank project; existing projects will allocate different IDs.

```
part.create "Motor Mount"
param.set 1 width length "80 mm"
sketch.create 1 XY "Profile"
sketch.rect 3 "0" "0" "width" "50 mm"
sketch.circle 3 "20 mm" "25 mm" "2.5 mm"
feature.extrude 3 "8 mm" "Thickness"
cad.inspect 1
param.set 1 width length "100 mm"
cad.measure 1
stl.export 1 "build/mount.stl" 1 1000
```

`param.set PART NAME scalar|length|angle EXPR` creates or replaces a scoped
parameter by name; `PART=0` means global. `param.delete ID` validates dependents.
`sketch.create PART XY|XZ|YZ NAME [PLANE_ID]` creates a sketch; `plane.create
PART XY|XZ|YZ OFFSET NAME` creates a persistent offset plane.

Element commands are `sketch.point SKETCH X Y`, `sketch.line SKETCH X1 Y1 X2 Y2`,
`sketch.rect SKETCH X Y WIDTH HEIGHT`, `sketch.circle SKETCH CX CY RADIUS`,
`sketch.arc SKETCH CX CY RADIUS START SWEEP`, and `sketch.polygon SKETCH POINT_IDS...`.
Console polygons accept 3..14 point IDs (token bound); structured commands allow 32.
All created numeric values initially drive geometry. `element.set ID SLOT EXPR`
edits a zero-based value slot. `element.fixed ID MASK` sets driving bits; clear
bits make solver variables. `element.construction ID 0|1` changes profile usage.
`element.delete ID` rejects constraints/polygons still referencing the element.

`constraint.add SKETCH TYPE A ENDPOINT B ENDPOINT EXPR` accepts `coincident`,
`horizontal`, `vertical`, `distance`, `radius`, `diameter`, `angle`, `parallel`,
`perpendicular`, `equal`, `concentric`, and the corners `fillet` and `chamfer`
(expression: radius or setback; A a line end, a polygon point, or a rectangle with
ENDPOINT its corner 0..3; B the other line or 0). Set B=0 for single-element
constraints and use expression `"0"` for nondimensional relations. Endpoint indices
are 0/1.
`constraint.set ID EXPR` edits its value; `constraint.delete ID` removes it.

`feature.extrude SKETCH DISTANCE NAME [symmetric]`, `feature.revolve SKETCH AXIS
ANGLE NAME`, `feature.linear INPUT AXIS COUNT SPACING NAME`, `feature.radial INPUT
AXIS COUNT ANGULAR_STEP NAME`, `feature.mirror INPUT PLANE OFFSET NAME` and
`feature.union|cut|intersect A B NAME` (v0.1 Booleans: one sweep only, see
GEOMETRY.md) create features. Axes are X/Y/Z; planes XY/XZ/YZ. `feature.set ID SLOT EXPR` edits numeric
parameters (distance/angle/count slot 0, pattern spacing slot 1).
`feature.rename ID NAME` and `feature.delete ID` preserve/reject references normally.

`cad.inspect PART_OR_FEATURE` reports dependencies, diagnostics and parameters;
`cad.measure PART` reports Part-local SI measurements. `stl.export PART PATH
[QUALITY [UNITS_PER_METRE]]` exports binary STL; defaults quality 1 and 1000
(millimetres). All CAD commands participate in existing begin/commit/rollback,
undo/redo, and save/load. The document grammar is separate from this protocol.

See `examples/motor-mount.labscript` for a complete transactional part.


## Mechanics commands

`mech.help` lists the complete adapter syntax. Numeric mechanical arguments are
SI decimal values; CAD expressions continue accepting named quantities and units.

```
material.create "Generic example" 1000
material.assign ENTITY MATERIAL
material.edit MATERIAL DENSITY
material.pair MATERIAL_A MATERIAL_B MU_STATIC MU_DYNAMIC RESTITUTION
body.add ENTITY static|dynamic|kinematic
body.manual BODY MASS IXX IYY IZZ
body.velocity BODY VX VY VZ WX WY WZ
collider.set BODY plane|sphere|box|capsule|cylinder auto|manual [SIZE0 SIZE1 SIZE2]
joint.add fixed|revolute|prismatic|distance|spherical BODY_A BODY_B AX AY AZ
joint.anchor JOINT AX AY AZ BX BY BZ
joint.reference JOINT FEATURE_A FEATURE_B
joint.limits JOINT LOWER UPPER
joint.distance JOINT LENGTH
joint.delete JOINT
actuator.add JOINT torque|force|velocity|servo TARGET MAXIMUM GAIN
actuator.target ACTUATOR VALUE
sim.preset interactive|accurate|validation
sim.configure DT ITERATIONS GX GY GZ
mech.inspect
mech.mass BODY
mech.delete RECORD_ID
experiment.run DIRECTORY SECONDS [SAMPLE_STRIDE]
experiment.list DIRECTORY
experiment.status RUN_DIRECTORY
experiment.compare RUN_A RUN_B CHANNEL_INDEX
experiment.csv RUN_DIRECTORY NEW_FILE
```

Definitions support begin/commit/rollback and undo/redo. Experiments require
committed edits and do not create history entries. Runs capture their own frozen
definition and results. `body.add` updates an existing entity body when present;
material assignments and collider policies similarly upsert by owner. Joint B=0
anchors to world. A construction reference is a stable plane feature ID, not a
mesh index. See examples/motorized-arm.labscript and two-wheel-assembly.labscript.
