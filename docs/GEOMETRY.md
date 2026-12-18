# Parametric geometry (evaluator version 1)

Definitions are persisted parameters, features, sketch elements and constraints.
Evaluation produces solved sketches, analytic profiles and swept bodies. Tessellation
produces replaceable triangle meshes with semantic provenance. Neither meshes nor
solver working arrays enter project history or persistence.

A PART entity can own multiple feature branches. Sketches consume a built-in XY,
XZ or YZ plane, optionally an offset construction-plane feature. The plane bases
are respectively (X,Y,+Z), (X,Z,-Y), (Y,Z,+X), preserving handedness. Extrude and
Revolve consume sketches. Linear/radial patterns and mirrors consume solid outputs.
Union, Cut and Intersect (v0.1 Booleans, below) consume two solid outputs: `input`
(A) and `reference` (B).
Feature type/owner/evaluator version and element type/owner are immutable under
ordinary edit commands; changing them requires a new stable ID. Dependencies stay
within one Part and must form a DAG. Features have stable IDs
and an explicit evaluator version. Feature deletion rejects live dependents.

## Sketch solver

Point, Line, Rectangle, Circle, Arc and closed Polygon definitions use expressions.
Polygon vertices reference stable Point element IDs. Construction elements are
solved and displayed but excluded from profiles. A fixed-mask bit makes its
coordinate/dimension a driving expression; remaining values are solver variables.

The deterministic damped least-squares solver supports Coincident, Horizontal,
Vertical, Distance, Radius, Diameter, Angle, Parallel, Perpendicular, Equal and
Concentric. Fillet and Chamfer are constraint records too, but not equations: the
solver skips them and the profile applies them (Corners, below). Distance without a second element measures a line's endpoints. Angle
measures a line from the positive sketch X axis. Endpoint selectors are 0 or 1.
Expressions are evaluated before solving. Central differences form the Jacobian;
a pivoted rank calculation reports remaining DOF. Redundant equations are counted;
nonzero final residual reports conflict. This is a local solver, not a symbolic
proof of global uniqueness. Fixed coordinates intentionally remove DOF.

Bounds: 128 elements, 256 free coordinates, 256 constraints per sketch; 80 solver
iterations. Failure is reported rather than truncating. Degenerate solved lines, radii and rectangles report solve failure.
The scale-normalized
residual and iteration count remain available with the diagnostic result.

## Profiles and swept bodies

Closed boundaries retain analytic lines/circular arcs and generating element IDs.
Endpoint chains reject branches and open loops. Analytic line/circle intersections
reject self-intersections and touching boundaries. Containment gives outer loops,
holes and separate regions. Orientation is normalized: outer CCW, holes CW.
Green integrals compute area, first/second moments and perimeter independently
of tessellation. Long-double line orientation reduces cancellation.

## Corners: fillets and chamfers (v0.1)

A Fillet (radius r) or Chamfer (setback d on both lines) constraint replaces one
line-line corner of the profile after the loops are chained, in the order of the
constraint table, before the profile checks. The corner is named in the record
`{a, a_point, b, b_point, expression}`:

- a line end: `a` a Line, `a_point` 0/1; `b`, when given, the other Line and its end
  (a check: the two must meet at that corner of the profile);
- a polygon vertex: `a` the Point element of the polygon;
- a rectangle corner: `a` the Rectangle, `a_point` 0..3 (corner k is the start of
  side k: (x,y), (x+w,y), (x+w,y+h), (x,y+h)).

A fillet is the arc of radius r tangent to both lines (setback r/tan(phi/2), phi the
angle between the lines at the corner), on a convex corner it removes material, on a
concave one it adds; a chamfer is the line between the two points at distance d. The
new curve carries the constraint's ID as its element (side 0), so the face it sweeps
is a semantic face like any side; the trimmed lines keep theirs. A setback that eats a
whole line removes the line (four fillets r = a/2 on a square of side a make a circle).
Green moments stay exact (lines and arcs). Refused, with the reason in the message:
a radius/distance below 1 um or not a length, a setback longer than a line, a line left
shorter than 1 um, a corner on an arc or a circle (v0.1: line-line only), a point that
is not a vertex of the profile (a construction element, a corner already rounded), a
straight or folded corner, two lines that do not meet. Thin-wall meshing still refuses
profiles with arcs.

Extrude supports signed distance, symmetric extent, multiple regions and holes.
Volume, area and centroid are analytic. Revolve supports angles (0,360] degrees
about the plane's vertical origin axis (Y for XY, Z for XZ/YZ). Profiles must lie
at nonnegative local radius and have zero plane offset. Touching the axis is
supported; crossing it is rejected. Revolution uses analytic profile moments
for volume and centroid, and curve integrals for surface area. Bounds use analytic
profile envelopes; partial revolutions of nonrectangular profiles may have
conservative bounds.

Patterns retain body recipes and placements, never destructive mesh copies.
Linear/radial counts are integers 1..100; a compound is limited to 1000 bodies.
Mirror produces a reflected output. Linear spacing and plane offsets are bounded
to 1000 m; radial steps to +/-360 degrees. Multiple terminal branches form a compound.
Branches are not fused: volume/area sum component measurements, including any
overlap; a Boolean feature (below) is the only fusion. Part measurements are in Part-local SI coordinates, before scene display
transforms. These volume/centroid data can support a future material component;
no density, mass or dynamics is inferred.

## Booleans (v0.1): solid Booleans as profile Booleans

Union, Cut and Intersect take A (`input`: an Extrude, a Revolve or another Boolean,
one body in its sketch frame) and B (`reference`: any solid output of the same Part,
one body or several, e.g. a pattern of holes). The result is evaluated only when it
is again one sweep, as the sweep of the 2D Boolean of the profiles:

- two extrusions on the same sketch plane (XY, XZ or YZ). Each body of B is brought
  into A's sketch frame; its placement must be a rigid motion that keeps the plane (a
  move or turn in the plane, a mirror across a plane perpendicular to it, a flip of the
  extrusion direction). Along the extrusion, with w the coordinate along the normal:
  union needs B over the same w-range as A; cut needs B to span all of A's range (a
  through cut); intersection takes the common range (equal for every copy of B);
- two coaxial revolutions (the same plane, so the same axis): B may be moved along the
  axis, and turned or mirrored about it only when both are whole turns; union needs the
  same angle, cut a B angle at least A's, intersection takes the smaller angle.

Everything else is refused with a message that says why: a blind pocket or a boss of
another height ("v0.2"), bodies sketched on different planes, an extrusion with a
revolution, a copy turned out of the plane, non-overlapping extents, a partial groove,
an empty result, a result that touches itself at a point, a result edge shorter than
1 um, boundaries that nearly (not exactly) coincide. Validation refuses an A that is
not an Extrude/Revolve/Boolean, a B that is a sketch or plane, A = B, and expressions.

The 2D Boolean (src/cad/boolean.c) is an arrangement of the boundaries: exact
line-line (robust orientation), line-circle and circle-circle intersections, collinear
and co-circular overlaps split at their ends, tangencies as one point, vertices closer
than 1e-9 m merged; pieces classified by a closed-form winding number (no ray) or as
coincident (same or opposite direction); union keeps A out + B out + A on-same,
intersection A in + B in + A on-same, difference A out + B in (reversed) + A
on-opposite; pieces of one source curve that end up consecutive are merged back. The
result passes the same checks as an extracted profile. Loop nesting uses the winding
number too (a ray through an aligned vertex or circle seam misjudged a hole).

**Generator of the result.** The result body keeps A's generator and copy path. Its
caps are A's start/end faces; the sides that come from A keep A's (element, side) on
every piece, so a support or load written on a face of A before the cut still selects
the same face after it (selection is by generator, role, element, side). The sides that
come from B carry B's sketch element and side: element IDs are unique in the project,
so they are unique faces (the walls of all copies of a pattern share one reference).
The readable model names such a wall `side N [of E] of "Tool" in "Body"`.
A and B stop being terminal: the Part's compound, the meshes, STL, mass, CFD and the
FEM sweep mesher see only the Boolean's body. The result profile is owned by the
Boolean feature (`LabEvaluatedFeature.profile`); patterns of a Boolean copy it by
reference as for any sweep.

Drawing them (UI-4 step 4e, docs/READABLE_MODEL.md): the sketch mode of the scene writes these same records (elements with driving
expressions, `polygon` of point elements, `fillet`/`chamfer` corners, `distance` constraints for a dimension of a line) on a plane parallel
to XY, XZ or YZ (a face gets an offset plane feature), and makes a solid with an Extrude, a Revolve or a through Cut; the limits it says
are the ones above: 128 elements per sketch, 32 polygon points, axis-aligned planes.

## Cache, tessellation and references

A presentation-owned cache follows project revisions. Definition/evaluated-expression
fingerprints plus dependency generations drive deterministic dependency-order
reevaluation. Unchanged branches retain evaluations. UI frame rendering uses cached
outputs. Geometry arrays are excluded from undo snapshots. An interrupted cache
rebuild (for example OOM after replacing a sketch) hides all derived views until
a successful retry, preventing stale borrowed profiles from reaching rendering.
A cache belongs to one editor lifetime and is destroyed before that editor.

Quality presets 0/1/2 use 24/64/128 segments per full circle, with proportional arc
subdivision. Quality changes only mesh generation. Caps bridge holes then ear-clip;
sides use matching boundary vertices. Partial revolution has caps, full revolution
has a closed seam. Reflections reverse winding. Allocation/size/triangulation
failures return errors, not partial meshes.

Triangles carry Part, output feature, generating feature, sketch element/side,
surface role (start/end/side), and an exact copy path of (pattern/mirror feature ID, zero-based copy ordinal),
up to eight nested levels. Changing a parent pattern count cannot renumber another
copy into an existing reference. Deeper repetition returns an evaluation error.
Persistent references must
use these semantics, never triangle indices. Resolution reports missing or
ambiguous references. A reference without an instance cannot silently pick one
of several pattern instances.

Binary STL export uses Part-local coordinates and an explicit output scale
(default adapter choice is 1000 units/metre, i.e. millimetres). STL is unitless;
the header records the chosen convention. Export is a derived product, not a
replacement for the project definition.

## Numerical policy

All authoritative values are finite doubles in SI. Linear tolerance is 1e-9 m,
angular tolerance 1e-9 rad, relative comparison policy 1e-10. Practical individual
lengths span 1e-6 to 1e3 m. Smaller edges/radii/dimensions and zero-area profiles
are rejected. This bounded analytic swept-solid evaluator is not an industrial
B-Rep kernel. Booleans exist only where the result is one sweep, fillets and chamfers
only on line-line profile corners (edges along the sweep); there are no general B-Rep
Booleans, 3D edge fillets, NURBS or automatic mesh repair.
