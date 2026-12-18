# Explicit structural idealization

CAD geometry, beam line mesh, shell surface mesh, solid tetrahedral mesh, render mesh, and collision mesh are distinct representations. A structural study chooses Solid (0), Beam (1), or Shell (2). Nothing silently changes the representation because a part looks thin.

Every reduced-model region references an explicit idealization: CAD Part through the existing structural region, section record, span or CAD length parameter, global origin, span axis, and section-y orientation. The origin is the bounding-section center at the start of the span. The beam line follows the computed section centroid. Coordinates are global SI; this is an explicit prismatic interpretation, not universal midsurface extraction. CAD must evaluate successfully. Unsupported solid-facet references are rejected; idealization region/end/wall and construction selections are available.

Rectangle maps to a beam section or a flat shell strip of width w and thickness h. Box maps to four connected midsurface walls. I maps to flanges split at the web junction and a web; channel maps to three connected walls. Junction nodes are shared within a region, while separate regions remain disconnected. There is no implicit weld/tie/contact across Parts.

Box midsurface wall areas preserve the sharp-corner material volume exactly. The I idealization uses the physical clear web of height H−2tf, with full flanges centered at z=±(H−tf)/2; H is the outer height. Shared junction DOFs remain at flange midsurfaces. Explicit rigid offsets connect the physical web endpoints to those reference lines, preserving virtual work and removing duplicated material. See [the offset derivation and validation](PHASE23B_IBEAM_JUNCTION_CLOSURE_HANDOFF.md). Channel wall lengths account for the half-web offset. Shell mass is computed from its actual area and thickness, not copied from CAD or beam mass.

One design-parameter record can drive CAD, Section, and Idealization span. Meshes are regenerated from current definitions and own all their arrays. A result owns a frozen project definition and its derived mesh. Changes to dimensions, frame, material, thickness, loads, or solver settings cannot mutate an earlier result.

Project format is now LAB 20 (LAB 21 with dynamics or phase-change records) only; there is no migration from older formats. Current result storage is FEM format 7 (`LABFEM06`), with one backend-neutral framing and explicit solid/beam/shell payload. Old formats are rejected. The Engineering API remains v2.

## Load introduction and equivalent loading (Phase 19)

A resultant applied as equal shares to the end nodes of a thin box pushes about half of it through the flanges
as out-of-plane point loads. The shell then reports flange bowing as its "maximum displacement" and a
logarithmic stress singularity under each load node, while beam and solid report something else — this was
the whole Phase 18 candidate B discrepancy (0.96 mm shell against 0.51 mm solid against 0.48 mm beam). Equivalent
loading states the **resultant** (load type 6) and a selection of the **shear-carrying walls** (selector 4, a
box): webs for the vertical load, flanges for the lateral load. The solver spreads it uniformly over the
selected edge length (shell) or facet area (solid); a beam applies it at the section station (the box is
tested against the span station only because a beam node stands for its whole section). A box that selects
nothing is a reference error. Whatever fitting really introduces the load is not modeled and its zone is not
certified; see [Cross-fidelity verification](CROSS_FIDELITY_VERIFICATION.md).
