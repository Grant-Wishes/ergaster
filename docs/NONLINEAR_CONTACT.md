# Bounded deformable contact

A `structural.contact` record selects a source boundary using the same semantic
feature/plane/region mechanism as structural supports. The target is an explicitly
specified fixed construction plane n dot x = offset with unit normal n. This is
a deformable solid against a rigid target, not arbitrary body-to-body contact.

Gap g = n dot (X+u) - offset is positive when open. A negative gap activates a
normal penalty: pressure = -k g, with a consistent k A n tensor n tangent.
There is no tensile force when open. A positive reference boundary area is
lumped equally over face nodes. This nodal surface integration is intentionally
bounded and may show mesh-dependent contact pressure, especially on T10 faces;
raw values are not smoothed. The default k = 10 E / minimum mesh edge length
has units Pa/m; explicit override is available. Penalty energy is k A g^2/2.

Only frictionless fixed planar targets and small/moderate sliding are intended.
Supports must already remove rigid-body modes. Contact cannot stabilize an
otherwise free-floating part. Plastic contact and geometric-contact combinations are rejected. No self-contact,
friction, mortar, moving target or general large-sliding claim is made.

The runtime records nodal signed gap, compressive pressure and penalty energy.
Current validation checks gap closure, compressive equilibrium, open contact and three prescribed-increment sizes. Overlapping source selections are rejected; unselected output nodes use zero gap/pressure and are inactive.
Step and mesh sensitivity must be inspected before using peak pressure.

Penetration above 1% of the minimum reference edge warns (bit 1024); penalty
above 10,000 E/h warns about conditioning (bit 2048). These are screening thresholds,
not a proof of contact discretization accuracy.
