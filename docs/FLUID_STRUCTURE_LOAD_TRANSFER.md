# One-way CFD wall loads

A `fluid.interface` definition selects the source study/exterior Cartesian
wall, destination study and semantic CAD region/generator/element/role/side.
It stores pressure/shear toggles, explicit opposing reference pressure and
matching tolerance. Raw mesh facet indices are never authoritative references.

The current mapping supports a complete coincident planar exterior surface.
It rejects missing or partial coverage and stale source definitions. A facet
bounding-box raster lookup finds wall-cell midpoint samples. T4 barycentric or
T10 quadratic surface shape functions distribute the sample load to FEM nodes.
Partition of unity and linear reproduction preserve resultant force and moment
about the global origin to roundoff. Midpoint traction quadrature still requires
CFD grid refinement; force conservation does not guarantee a resolved stress
field. Two-dimensional results use the defined extrusion depth and one depth
sample; resolve the depth with 3D CFD for nonuniform structural loading.

Fluid force on the solid is pressure times the fluid outward normal plus the
molecular resolved-wall tangential shear. Gas pressure is absolute, so an
explicit opposing ambient pressure is normally required. Euler contributes no
viscous shear. No moving geometry or two-way FSI is implied.

`lab_cfd_map_surface` returns owned nodal force/heat arrays and evidence.
`lab_cfd_transfer_structure` maps and runs the existing LINEAR_STATIC solver.
The source CFD result remains immutable. Nonlinear and modal target solves are
not silently substituted. Evidence records source time, study/definition/grid,
interface, destination mesh, resultant force/moment, mapping errors and timing.
Structural results store this evidence in the current `fluid-transfer.bin`
sidecar; API summaries expose it as `fluid_source`.

API v2: `fluid.interface.set/list/inspect`, `fluid.interface.preview` and
`fluid.interface.transfer`. The runtime calls take a CFD **result** `id` and an
`interface` definition ID. The transfer returns a normal structural result ID
for existing stress/displacement/evidence tools. Persistent changes use Command
Core. The Fluid UI surface-transfer panel previews resultant loads and adopts
the solved result into Structural Analyze.
