# Phase 2 — Parametric CAD & Geometry

Completed in `/data/lab` on `main`, from accepted Foundation baseline
`f931e74d1348ba4e992a82feef0571c98fbe8a6d`.

## Architecture

The C17 definition/command core remains independent of UI, rendering and
simulation state. Scene hierarchy, domain graphs, stable uint64 IDs, SI doubles,
right-handed +X right / +Y forward / +Z up, and the isolated Sokol adapter remain.
No physics, electronics or AI integration was added.

Native Parts are PART entities owning scoped parameters and an independent
acyclic Feature Graph. Features, elements and constraints share the stable ID
namespace. Ordinary edits cannot change a feature's type/owner/evaluator version
or an element's type/owner under the same ID. Dependencies validate before edits
publish; deleting a referenced upstream feature is rejected.

Three geometry levels are implemented:

1. Authoritative expressions, feature definitions, sketch elements and constraints.
2. Solved sketches, analytic line/arc profiles, swept-body recipes, placements,
   bounds, volume, surface area, centroid and evaluation diagnostics.
3. Independently cached tessellation and picking triangles with semantic references.

Evaluated geometry and meshes never enter definition snapshots or project files.
Dirty evaluation follows dependency order using definition/expression fingerprints
and dependency generations. Unchanged frame updates do not regenerate geometry.
Failed allocation during cache reconstruction hides derived views until retry.

Provenance identifies Part, output/generating feature, sketch element/side,
start/end/side surface role, and an exact path of pattern/mirror feature IDs and
copy ordinals. Missing and ambiguous references have distinct status codes.
Nested pattern count edits cannot silently renumber another body into a reference.
No persistent triangle/face array index is used as an engineering identity.

Main module additions:

| Module | Responsibility |
|---|---|
| `src/cad/parameters.c` | Dimensional expression parser |
| `src/cad/model.c`, `persistence.c` | Read APIs, definition validation/commands, v2 records |
| `src/cad/solver.c`, `profile.c` | Constraint solve, profile topology and analytic integrals |
| `src/cad/evaluate.c`, `tessellate.c` | Cached feature evaluation, analytic bodies, derived meshes |
| `src/cad/console.c`, `stl.c` | Shared textual CAD protocol and binary STL export |
| `src/core/index.c` | Stable-ID and component lookup index |
| `src/app/cad_editor.c`, `cad_acceptance.c` | Integrated custom workspace and acceptance events |

## Parameters and units

Scalar, length and angle parameters support m, cm, mm, um, in, ft, rad and deg.
Expressions support named parameters, arithmetic, unary signs and parentheses.
Addition/subtraction require compatible dimensions; multiplication/division track
length/angle exponents. Part names shadow global parameters. Cycles, missing names,
incompatible dimensions, division by zero and nonfinite results fail clearly.
Expression model 1 is fixed by operation model 2. Definitions remain expressions;
values are evaluated in SI. See PARAMETERS_AND_UNITS.md for grammar and bounds.

## Sketches and constraints

Elements: Point, Line, Rectangle, Circle, Arc, closed Polygon. Construction
geometry is distinct from profile geometry. Multiple outer regions, holes and
nested islands are supported. Persistent planes include XY/XZ/YZ and offset-plane
features; origin axes have stable semantic enum identities.

Constraints: Coincident, Horizontal, Vertical, Distance/Length, Radius, Diameter,
Angle, Parallel, Perpendicular, Equal and Concentric. Driving expression bits
remove coordinates from solver DOF; free coordinates use deterministic damped
least squares. Rank, remaining DOF, redundant equations, residual and iterations
are exposed. Conflicts, degeneracy and capacity failures are reported.

Profile extraction checks endpoint chains, branches, self-intersections, touching
loops, open loops and zero area. Analytic Green integrals supply profile moments;
line predicates use long-double intermediates. Practical dimensions, finite-value
requirements and tolerances are documented in GEOMETRY.md.

## Features and measurements

Extrude supports signed distance, symmetric extent, multiple regions and holes.
Revolve supports full and partial positive revolution around the sketch's vertical
origin axis, including profiles touching the axis and annular profiles.
Linear Pattern, Radial Pattern and Mirror preserve parametric body recipes.
Multiple terminal branches form an explicit compound; no arbitrary 3D Boolean
operation or implicit fusion is performed.

Volume, surface area and centroid use analytic profile/sweep formulas. Bounds
come from analytic envelopes. Quality presets use 24/64/128 segments per circle;
changing quality changes only derived meshes. Tests compare plate, cylinder,
annular wheel, torus and rectangular extrusions to known results and check mesh
winding/watertightness for representative closed solids.

Volume and centroid are available to a future material system. No density, mass
or simulation result is fabricated.

## Commands and history

GUI, console and labctl share structured Part/parameter/feature/element/constraint
create, edit and delete commands, plus retained Foundation commands. Invalid edits
roll back an active transaction. Sketch sessions and scripted part creation can
be single undoable transactions. CAD undo/redo preserves definition IDs and
reevaluates geometry. New committed edits invalidate redo.

History defaults to 64 entries and 64 MiB across undo/redo, configurable through
`lab_history_limits`. The active definition and one transaction snapshot sit
outside this history budget. No geometry caches are copied into snapshots.
Entities, features, elements and other IDs use an open-addressed project-owned
index. Serialization order remains independent of hash iteration order.

## Native UI

The default BUILD CAD workspace integrates a Part/Feature Tree, sketch mode,
unit-aware inspector, diagnostic markers, measurements and console. The retained
Entities view exposes the Foundation scene hierarchy and Box/component inspector.
Sketch drawing includes previews, grid/endpoint/midpoint/center snapping, element
selection, driving expressions, construction visibility, constraints, Finish and
Cancel. Sketch views align orthographically to their local plane.

The viewport supports orbit/pan/zoom, semantic surface picking, cross-selection,
shaded/edge/wire views, quality presets and reference visibility. Translation
X/Y/Z gizmos issue SetTransform commands in a drag transaction. A two-point
measurement tool reports coordinates/distance; surface-point measurements clearly
identify their tessellated approximation. Analytic dimensions/volume/area are
shown separately. Rotation gizmos are not implemented.

## Persistence and interoperability

Document format **2**, operation model **2**, simulation model **1**, geometry
evaluator **1**. The canonical text manifest adds parameters, features, elements,
polygon point references and constraints. Save/load is deterministic for unchanged
definitions. Unknown document/operation/simulation/evaluator versions fail.

Explicit v1 loading preserves IDs, hierarchy, names, transforms, allocator and
legacy Box definitions. It does not rewrite the source. An explicit save writes
v2. Migration and allocation-failure tests verify the original v1 bytes remain.

Binary STL export is implemented, with explicit output scale (default millimetres),
quality selection, correct winding/normals and atomic replacement. It exports
Part-local evaluated output, not the authoritative project definition.
**STL import is not implemented.** There are no imported assets falsely represented
as native feature histories.

## Performance baseline

`make benchmark`: 250 Parts, 500 features, 1250 sketch elements, 103000 triangles.
One release run on the existing host:

| Operation | Result |
|---|---:|
| Setup through validated commands | 0.703 s |
| Save / load | 0.0227 s / 0.00164 s |
| 750000 indexed entity/feature/element lookups | 0.00207 s |
| Analytic evaluation | 0.00409 s |
| Initial mesh preparation | 1.590 s |
| One upstream edit, exactly two features rebuilt | 0.00209 s |
| 100000 unchanged cache updates | 0.00287 s |
| Peak process RSS | 42616 KiB |
| Four retained history entries | 8685440 bytes |

Mesh preparation dominates initial work. Geometry stays cached during unrelated
mouse motion. This is a development baseline, not a portable GPU throughput claim.

## Validation

All **11 C test executables pass** in release, debug and combined ASan/UBSan builds:
`test_core`, `test_geometry_ui`, `test_failures`, `test_parameters`, `test_cad_model`,
`test_sketch`, `test_cad_geometry`, `test_cad_failures`, `test_cad_parts`,
`test_constraints`, `test_profiles`.

Coverage includes 13 explicit constraint scenarios, 12 profile scenarios, a
64-variable solve, analytic solid/mesh checks, feature cycles, stable IDs, selective
reevaluation, nested-copy provenance, bounded history, deterministic persistence,
legacy migration and failure recovery. Fault injection exercises **102 CAD** and
**64 Foundation** allocation-failure sites. Mutation corpora: **1000 expressions**,
**512 CAD manifests** (493 rejected), **256 Foundation manifests** (247 rejected).
Accepted mutated documents still validate and CAD definitions are evaluated.

The actual Sokol/X11/OpenGL native application passed **44 integrated CAD UI checks
plus 2 GPU framebuffer checks**, in release and ASan/UBSan builds, using the
contained authenticated Xvfb strategy and Mesa llvmpipe. No sanitizer errors, leak
suppressions or disabled sanitizer checks were used. Native input tests inject
project-owned events at the platform boundary; they do not emulate mouse hardware.
No screenshot/review package was generated.

Acceptance parts all pass through the common command protocol, all tessellation
presets, v2 round-trip and STL export:

- Mounting plate: parametric rectangle, two holes, extrusion, upstream width edit.
- Revolved wheel/shaft: annular and axis-touching profiles, analytic measurements.
- Parametric bracket: base and upright branches sharing an editable width.
- Pattern part: radial pattern, mirror, linear repetition and stable nested references.

Scripts are in `examples/`; generated projects, exports, logs and benchmarks stay
in ignored `build/` or `.local/`. Living architecture, format, development,
dependency, geometry, unit and console documentation has been updated.

## Dependencies and preservation

No new third-party dependency. Existing Sokol revision
`401f21f8b7039258c35fef75c11d9a8a0e616771`, zlib/libpng license, remains unchanged
and passes the vendor hash check. No CAD kernel, UI toolkit, C++ core, physics
engine, AI runtime or model download was introduced.

All retained project work is under `/data/lab`. `/data/ai` and `/data/monitoring`
were not modified by this task. No global packages, repositories, branches,
remotes or pushes were created. Build tools now explicitly use repository-local
TMPDIR, and the native runners retain their contained runtime/cache paths.

## Limitations

- This is an analytic swept-solid/compound evaluator, not a general B-Rep kernel.
  Booleans, fillets/chamfers, NURBS and STEP/IGES remain outside the implemented scope.
- Compounds are not fused. Area/volume sum bodies, including overlaps or touching
  internal surfaces. Measurements are Part-local, before scene display transforms.
- Revolve uses the local vertical origin axis and zero plane offset. Partial sweeps
  and transformed nonrectangular bodies may have conservative envelope bounds.
- The local sketch solver is bounded to 128 elements, 256 free coordinates and
  256 constraints. It reports local rank/residual, not global uniqueness proofs.
- Patterns allow 1..100 copies, 1000 bodies and eight semantic nesting levels.
- UI constraint shortcuts cover the common unary relations; all implemented
  relations are accessible through the console/structured API. The bitmap UI
  retains ASCII/end-editing, no clipboard/caret editor, no autosave/close prompt.
- Surface distance uses the selected tessellation. Large edge-overlay scenes can
  exceed the bounded canvas; they report capacity failure. STL import and rotation
  gizmos remain unimplemented.

## Git

Five coherent task commits, all on `main`:

1. `1a973ed` — dimensional definitions, indexed IDs, bounded history, v2 persistence.
2. `d5c4b6d` — constrained sketches, swept solids and cached patterns.
3. `6553ad1` — native CAD workspace, shared console and acceptance workflow.
4. `8ffa1a449d4b048ff05329d69b1c405ee509ff6f` — provenance, limits, failure recovery and scale validation.
5. The report commit containing this file — completion documentation.

Final code validation commit: `8ffa1a449d4b048ff05329d69b1c405ee509ff6f`.
The final repository commit is the report commit itself; resolve its exact hash
with `git log -1 --format=%H -- docs/PHASE2_PARAMETRIC_CAD_REPORT.md`. The exact hash
is also printed in the completion summary. This avoids an impossible self-hash
inside a committed file. Working tree at completion: **clean YES**, with only
ignored build/runtime artifacts. No remote push.

## Next sector

First perform the planned hands-on CAD review. A logical subsequent sector is
material definitions and validated mass properties over evaluated geometry,
keeping simulation instances separate. Nothing from that sector was implemented
or started automatically.
