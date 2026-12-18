# Materials and mass properties

Model version 1 uses reusable stable-ID material objects with a name, density
(kg/m³), and linear display RGB. No built-in value is engineering-certified.
An independent assignment record links an entity to a material. All edits use
Command Core and participate in transactions and bounded undo history.

Unordered material pairs override static friction, dynamic friction and
restitution. Unspecified pairs use the explicit common fallback (0.5, 0.4, 0).
This is a solver default, not an inferred property of either material. There
is no hidden averaging of material constants. Dynamic friction must not exceed
static friction. Restitution is bounded to [0,1].

Automatic mass properties consume CAD profiles and sweep definitions, never
render triangles. Green boundary integrals yield area moments through degree
three; analytic sweep integrals produce volume, first moments and second
moments. Polygon integrals are polynomial-exact. Circular arcs use deterministic
16-point Gauss-Legendre integration over intervals no larger than π/4, with a
relative target of 1e-10. Curved-profile results are explicitly approximate;
this target is not an interval-arithmetic error certificate.

Transforms apply volume Jacobians and transform second moments. Centered
accumulation avoids cancellation caused by world translation. The public result
contains initial world-space COM and inertia about COM, kg·m². Manual overrides
supply entity-local COM and a symmetric positive-definite inertia tensor;
rotation is applied, while manual mass/inertia do not scale with CAD dimensions.

Compounds retain the Phase 2 additive-region semantics: overlapping solids count
multiple times. There is no Boolean union. Render quality has no mass effect.
Neither materials nor automatic mass evaluation create simulation state.

## Thermal extension

`LabThermalMaterial` references a reusable Material by stable ID. It records
specific heat J/(kg K), conductivity W/(m K), emissivity metadata, temperature
validity range and provenance text; model version 1. It is a separate component
record separating thermal properties from mass/contact properties. Missing
specific heat is unavailable, never silently filled from a preset. Examples are
explicitly generic/unverified. Nodes derive `C = geometry-derived mass * cp` or
choose a manual J/K override. The evaluated-geometry integration's analytic versus
approximate classification is preserved. Conductivity and emissivity do not
implicitly create contacts, convection or radiation; network conductance and
boundary coefficients remain explicit. See [THERMAL.md](THERMAL.md).

## Structural extension (Phase 9)

A `LabStructuralMaterial` is a stable-ID, versioned extension referencing an
existing Material for density. It supplies E (Pa), nu, alpha (1/K), reference
temperature (K) and a provenance/status description. It does not assign elastic
properties to rigid-body collision or silently replace thermal material data.
Invalid E/nu fail transactionally. Generic UI values are labeled unverified.
Yield/ultimate strength and anisotropy are not implemented in model version 1;
future constitutive extensions must use explicit versions.

Phase 25B: the [material library](MATERIAL_LIBRARY.md) creates these records, the J2 plastic data and the
thermal material from named standards and datasheets in one transaction (`material.library.apply`). Strength
beyond the J2 yield (tensile strength, elongation) stays library information shown by `material.library.describe`.
