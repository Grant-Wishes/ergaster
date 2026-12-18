# Spatial thermal FEM

This solver complements lumped thermal networks. `LabThermalFemStudy` references
a dedicated FEM mesh study and uses each region's base density and thermal-material
conductivity/specific heat. No render or collision mesh is used. Persistent
`thermal_fem.study.set` and `thermal_fem.bc.set` use Command Core and stable IDs.

Steady: `K T = f`. Transient: `(M/dt + K) T_next = f + M T_old/dt`, Backward Euler.
`Kij = integral k grad(Ni)·grad(Nj)`; `Mij = integral rho cp Ni Nj`.
T4 and affine T10 are supported, with consistent capacity matrices. T10 conduction
uses four-point volume quadrature; mass is integrated exactly. Boundaries support
fixed temperature, inward heat flux and convection to prescribed ambient.
Convection contributes `integral h Ni Nj` and `integral h Tamb Ni` with a
positive nine-point triangle rule. The study's source is uniform W/m³.

Selections use semantic CAD surfaces, world planes, or whole region boundaries.
Missing selections and conflicting temperatures fail. Every disconnected steady
component needs a fixed temperature or nonzero convection reference. Transient
insulated components are valid. CG convergence, iterations, balance, elapsed time,
Kelvin extrema and material validity warnings are returned. No unconverged result
is published. The solver rejects nonfinite/nonpositive absolute temperatures.

Results own a frozen definition, mesh, final nodal temperature, boundary reaction
heat rates, and energy diagnostics. Transient heat accounting includes prescribed
boundary heat. Transient studies can melt and solidify materials with a `thermal.phase` record (Phase 25B,
[THERMAL_PHASE_CHANGE.md](THERMAL_PHASE_CHANGE.md)). Initial temperatures are uniform; time-dependent boundaries and
spatially varying conductivity are not yet implemented.

The structural workspace provides New heat study, Solve heat, and Thermal stress;
Heat / FEM toggles the field view. The generated example boundaries/material data
must be replaced with engineering data. Heat study and Heat BC inspector tabs use
the shared record editor. ANALYZE shows Kelvin range and numerical diagnostics.
The API exposes solve, list, summary and node probe; `structural.solve` accepts
`thermal_fem_result` for explicit field transfer.

Mapping requires identical mesh hashes and node counts. Temperatures are evaluated
with the receiving element shape functions; stale/incompatible meshes are rejected.
Thermoelastic loads use degree-three-exact volume quadrature and thermal self-energy
uses exact consistent mass moments. Raw integration-point stresses and a frozen
copy of the input temperature field remain distinct from centroid/recovered values.
No spatial gradient is inferred from a lumped temperature.

Initial synthetic validation:

- Steady 1 m bar, 300→400 K: maximum errors 6.33e−10 K (T4), 4.46e−9 K (T10).
- Convective end (`k=1`, `h=2`, ambient 450 K) reproduces the same linear gradient.
- Slab heating at 0.1 s: errors 2.1685, 1.1243, 0.5759 K at dt 0.01, 0.005,
  0.0025 s; all use the same 3,267-node mesh. Energy imbalance is below 1.6e−10 J.
- Spatial linear temperature gradient with minimally constrained free expansion:
  displacement error 4.41e−13 m, maximum stress 5.29e−6 Pa against the compatible
  quadratic analytic displacement. Incompatible mesh identities fail.

Separate steady spatial refinement with a uniform volumetric source gives centroid
RMS temperature errors 0.164, 0.04096, 0.01025 K for T4. A transverse temperature
gradient reproduces compatible free thermal bending to 3.15e-12 m. Axially
restrained expansion at nu=0 gives the analytic variable axial stress to 2.1e-6 Pa.
These are analytic synthetic cases, not hardware material certification.

Immutable result storage `LABHTF03` records the final field and reactions, solver
metadata and mesh identity in explicit little-endian binary64/uint64. Its frozen
project regenerates the mesh; hash/count mismatch, nonfinite fields, invalid length,
truncation and checksum corruption fail. Transient intermediate temperature fields
are not archived; time refinement reruns the defined study.
