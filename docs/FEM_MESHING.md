# Dedicated FEM meshing, version 1

`LabFemMesh` is an owned derived product of evaluated `LabBody` profiles/sweeps.
It is separate from `LabCadMesh` and collider definitions. Rendering quality
never enters the mesher. Local node indices identify this immutable mesh only;
project boundary conditions do not persist those indices.

Supported: native positive/negative/symmetric extrusions, bounded full/partial
revolutions, polygonal profiles with multiple holes/regions, and evaluated
linear/radial/mirror instances. Instance placements and entity world transforms
are applied to reference coordinates. A full revolution joins the periodic seam;
axis vertices collapse to shared nodes and repeated-vertex tets are omitted.
Other unsupported CAD/imported meshes return `MESH_UNSUPPORTED_GEOMETRY`.
Separate solids are separate structural components: touching/overlapping feature
outputs are **not** implicitly bonded. A continuous L bracket can instead be
made from one closed L profile, as in `examples/structural-l-bracket.labscript`.

The profile path samples analytic curves using the smaller of target edge size
and 0.2 rad angular increments. Hole bridges plus deterministic ear clipping
produce an interior triangulation. Strictly improving diagonal flips on convex
quadrilaterals reduce initial slivers; boundary edges remain fixed. Conforming
red refinement subdivides all profile triangles until the longest profile edge
meets the target. Layers subdivide extrusion distance/revolution arc length: `ceil(length / h)` of them; a study refined `refinement` times
(`h = size / 2^refinement`) gives a native extrusion `ceil(length / size) * 2^refinement` layers, the layers of its mesh at `size` doubled at every refinement,
so that a mesh ladder refines the sweep as it refines the profile (17 Dec 2026; [NUMERICAL_VERIFICATION.md](NUMERICAL_VERIFICATION.md), "ladders that refine every direction").
Each prism is split into three tetrahedra using a globally consistent profile
vertex ordering. Boundary facets are extracted from sorted tetra face incidence;
interior cracks and nonmanifold incidence fail. Orientation is made positive
according to the sweep placement, then checked for nondegeneracy.

Quality is `12 (3V)^(2/3) / sum(edge_length²)` (one for a regular tetrahedron).
Nonpositive volume or quality below 1e-8 fails; below 0.05 warns. Reports include
minimum volume, edge range, quality range, bad-element count, nodes and elements.
This is a bounded sweep mesher, not an arbitrary industrial tetrahedralizer.

**Graded sweeps (3 Dec 2026).** With a local refinement sphere (`local_x/y/z`, `local_radius`, `local_size`), a
native extrusion is graded in the sweep itself instead of bisecting the finished tetrahedra. The size field equals `local_size`
inside the sphere and grows by 0.3 per unit distance outside it, up to the study size h. The distance is measured from the centre
to the swept segment of each profile point.
- **Profile:** the ear-clipped base becomes the constrained Delaunay triangulation of its points by Lawson flips. Ruppert's
  refinement then inserts the circumcentre of every triangle that is larger than the field or badly shaped (normalized quality
  below 0.45, about a 25 degree smallest angle). If the circumcentre lies beyond a boundary edge, or in its diametral circle,
  that boundary edge is split instead, and a split on a circular arc puts the new point on the arc. Triangles under 0.15 of the
  local size are left alone, which ends the loop at small input angles.
  - A first version bisected longest edges (Rivara) and kept the slivers of the ear-clipped fan: 64 % of the NAFEMS LE1 profile
    was below 0.3. The Delaunay refinement reaches the same accuracy with about seven times fewer DOFs (NAFEMS_BENCHMARKS.md).
- **Slices:** they follow the same field along the axis, never closer than h/4. Slices cross the whole profile, so finer ones
  would flatten the elements far from the sphere.
- **Supports:** point supports get a slice at their axial position, like plane and box supports.
- **Not graded:** revolutions and thin-wall sweeps still bisect the finished tetrahedra.
- **Mesher version:** the mesher version (5) is unchanged, because the sphere fields are part of the mesh key. A result stored before
  3 Dec 2026 for a study with a sphere on an extrusion would not be flagged stale; the repository has none. Bumping the version
  would have invalidated every stored result, including the demo projects.
- **Shape:** the graded LE1 runs and the LE10 run at 0.1 m have no tetrahedron below a scaled Jacobian of 0.02. Kirsch's
  smallest quality is 0.096. Slices still cross the whole profile, so a support slice inserted close to a graded slice makes a
  thin layer: LE10 at 0.06 m has such a layer at its mid-thickness point supports.
Uniform refinement can be inefficient around small holes. Curved boundaries are
chords; refine before interpreting local stress. No adaptive error estimator or
surface smoothing is used.

Limits per study: 150,000 nodes, 600,000 tetrahedra, 4,096 sweep intervals;
profile limits: 50,000 vertices, bounded refinement and 2,048 samples per curve.
Target `size / 2^refinement` must remain above `minimum_size`. Sizes are metres
in the native profile/sweep reference coordinates, before scene/instance scale.
Reported edge lengths, volumes and structural equations use transformed world
coordinates; scaled instances can therefore have different world edge sizes.
All allocation products are bounded before allocation. Excessive requests fail.

`LabFemCache` keys explicit evaluated curve/sweep values, placements, semantic
instance paths, region identity, settings and mesher version. CAD's cache-local
generation counters are deliberately **not** used as a cross-cache identity.
Material/load-only edits reuse geometry. Geometry/mesh changes replace the cache
only after successful generation. Results clone the mesh and remain immutable.
Fingerprints are deterministic FNV-1a identities for cache/integrity checks, not
cryptographic authentication. Independent result meshes retain their own hash.

## Thin-wall sweep mesh (Phase 23F; quality rule and similar near zones in Phase 23G, mesher version 5)

A solid study with `thin_layers` ≥ 2 replaces the uniform profile refinement and the uniform axial slices by a structured mesh for **prismatic thin walls**: a native extrusion whose profile is a rectilinear polygon
(box, I, channel, any axis-aligned straight-edged polygon with holes). Nothing else is supported (no curves, no fillets, no general 3D grading; a round or block-like section is refused with
`THIN_WALL_UNSUPPORTED`). It exists for the local T10 submodels of the certification, where the sweep mesh of Phases 20–23E (ear clipping and uniform red refinement of long thin triangles) gave 8 to 16
layers across the wall, an aspect ratio of 40 and more, a non-geometric sequence of effective meshes and elements 3 to 8 wall thicknesses long at the stress classification lines. Phase 23F graded the cells (growth 1.2 from
1.5 layer thicknesses up to 8) and kept the dihedral angles ≤ 90°, but its tetrahedra were still flat: 58 % of those of the 32 meshes of the four audited designs had a scaled Jacobian under 0.2 (899,000 near a classification line, 685,000 far), 18,872 under 0.02, the minimum 0.0118 against a documented limit of 0.015. The quality rule of Phase 23G changes the construction.

*The rule.* Scaled Jacobian (smallest of the four corners, |det| / product of the three edge lengths) **≥ 0.2 for every tetrahedron that comes within two wall thicknesses of any classification line** (grid and hotspot lines), **≥ 0.02 for every tetrahedron**. The tetrahedra are the six orthoscheme (Kuhn) tetrahedra of a box cell, whose smallest scaled Jacobian depends on the three sides only: with the thickness side 1 and the other two in [0.75, 1.5] it is ≥ 0.21 (0.408 for a cube, 0.183 at 1 : 1 : 2, 0.029 at 1 : 2 : 8), so the classification lines are surrounded by cells of about one layer thickness in every direction, and the far field is limited to an aspect of 1 : 1.5 : 4 (≥ 0.05).

*Section.* The distinct vertex coordinates cut the section into rectangular cells (a tensor grid; a cell belongs to the section when its centre is inside the polygon, even-odd on all loops, so no node is hanging). Each interval is
`THICK` (a wall thickness: `thin_layers` equal layers) or `LONG` (along a wall: `k · thin_layers` equal cells, `k = ceil(length / (thin_min · t))`, so a cell is between `thin_min/2` and `thin_min` layer thicknesses, 0.75–1.5 at the default 1.5). A section with `max/min` interval length ≤ 2.5 is compact (every interval is `THICK`:
a stout plate such as b/t = 1.5); otherwise the cut is the geometric mean of the shortest and the longest interval, a cell with two long sides or a wall shorter than two thicknesses is refused. The count `k` depends on the geometry only: the cells along the walls of the levels of a ladder in `layers` are **exactly similar**.

*Axis.* The planes of the supports and of the loads (the faces of the box supports and loads of the region, selector 4, and the plane selectors, selector 1, that are inside the body) have **near zones**: the free side over `thin_flat_axial` thicknesses of the thickest wall (the certification sets it per zone: the distance from the plane to the far end of the admitted window plus the radius `2 t` of the neighbourhoods, in thicknesses), the sleeve side over `thin_flat_plane` (2; none at an end of the body), half a thickness more each. Inside the union of the near zones every segment between two forced stations is cut into `k · thin_layers` equal cells, `k` the smallest integer (try `k0, k0+1, k0−1, k0+2, k0−2` from `k0 = ceil(length / (thin_min · t_min))`) whose cell makes tetrahedra above 0.21 with **every cell of the section** (the exact list of the (width, height) pairs of the section is used: for walls of different thickness a segment may admit no such `k`). The forced stations are the planes, the ends of the union of the zones (soft: replaced by a line plane that is too close), and **the planes `k t_i` (k = 1, 3) of every distinct wall thickness `t_i` on the free side** — where the classification lines are, so that the traction components of their sections can be taken from the nodal forces; thinnest wall first, and a plane closer than 0.75 `delta_max` to a forced station, or whose neighbouring segment admits no acceptable `k`, is not provided (the lines of that wall are then not on a mesh plane). Outside the zones the size grows by `thin_growth` per cell from `thin_min · delta_min` up to `thin_max · delta_min` (inversion of the integral of 1/size). The pad edge of a load is a mesh plane.

*Elements.* Every cell is cut with the diagonal that puts the right angle at the middle node number; extruded and cut into three tetrahedra by the ordered node numbers (the diagonal of a lateral face depends only on the
numbers of its edge, so neighbouring prisms agree) every tetrahedron is an **orthoscheme**: all dihedral angles ≤ 90° (measured 90.00° in every mesh). Measured on the 32 meshes of the four audited designs (4 designs × support and load zone × 2, 3, 4, 6 layers; the lines of the 23F audit including their hotspots): no tetrahedron under 0.2 within `2 t_max` of a line, none under 0.02 anywhere; scaled Jacobian near the lines ≥ 0.214, far ≥ 0.058; aspect ratio 4.5–6; smallest dihedral angle ≥ 14°. T10 nodes are straight mid-edge nodes. `lab_fem_mesh_quality`, `structural.mesh.inspect` (aspect ratio, dihedral angles, scaled Jacobian) and `structural.mesh.quality {id, lines, radius, near_threshold, far_threshold}` (the scaled Jacobian against a set of lines, exact segment–tetrahedron distance) report it.

*Defaults* (study fields at 0): growth 1.2, `thin_min` 1.5, `thin_max` 4, `thin_flat_axial` 5, `thin_flat_plane` 2. The fields keep their names and their persistence (project format `LAB 15`); their meaning changed with the mesher version (5, forward-only: a result stored by mesher 4 loads, a project is meshed by the current mesher). The
certification ladder is `thin_layers` 2, 3, 4, 6. The meshes are larger than those of Phase 23F (tetrahedra at 6 layers: Box 182 g 1.31 M support / 1.48 M load, Box 139 g 1.18 M / 1.52 M, I-beams 0.70–0.85 M): isotropic cells of one layer thickness over the whole wall width and the admitted window are what a scaled Jacobian of 0.2 costs.

*Limits.* The uniform 150,000-node / 600,000-tetrahedron / 24M-nonzero constants are gone: they were allocation bounds, not a resource model. Sanity caps keep the index arithmetic safe
(4,000,000 nodes, 16,000,000 tetrahedra, 1.5 billion nonzeros); whether a solve may run is decided by an estimate of its memory (exact sparsity pattern, `64 B/nonzero + 200 B/dof + 1500 B/element + 64 MiB`) against a
budget (half of the available memory by default, `LAB_SOLVE_MEMORY_MB`, `LAB_SOLVE_MEMORY_FRACTION` or `memory_budget_mb`), refused explicitly before the matrix is allocated. The MINRES / GMRES solvers of the nonlinear
path keep their own 450,000-dof / 24M-nonzero checks.
