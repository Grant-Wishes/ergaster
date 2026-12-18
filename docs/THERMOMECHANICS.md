# One-way thermoelastic studies

Phase 11 adds compatible spatial temperature transfer from [thermal FEM](THERMAL_FEM.md). Mesh hashes and node counts must match. Thermal loads and stored input fields are evaluated spatially; lumped one-way temperatures remain supported.

The thermal network and rigid-body mechanics remain independent solvers.
A StructuralRegion may name a stable thermal node. A structural solve samples
its uniform temperature from an explicit Phase 8 thermal runtime/completed
experiment. Without a runtime, that node's initial temperature is used. A region
without a thermal node uses its explicit `temperature` field. Missing snapshot
nodes fail; temperatures are retained per element in the immutable result.

The constitutive equation is `sigma = D (B u - epsilon_thermal)`, where
`epsilon_thermal = alpha (T - Tref) [1,1,1,0,0,0]`. Equivalent nodal thermal load
is `integral B^T D epsilon_thermal dV`. Raw reported strain is total kinematic
strain; stress and elastic energy subtract the thermal eigenstrain.

This is a one-way quasi-static sample, not a monolithic thermoelastic solver.
No thermal gradient is invented within a lumped region. Distinct regions may
have different uniform temperatures; version 1 does not bond distinct Parts,
so a continuous multi-material/tied-region model is not implied. No deformation
feedback to the thermal network, thermoelastic heat source or E(T) is added.
Thermal material validity bounds produce structural warning bit 32.

Free expansion is solved with only the supports necessary to remove rigid
motion (for an origin-based box, ux=0 on x=0, uy=0 on y=0, uz=0 on z=0).
This is not an artificial spring. Axial restraint at both ends with lateral
contraction free validates `sigma_x=-E alpha deltaT`.

Tests include a 50 K rise with alpha=12e-6/K, a constrained bar, and a continuous
L bracket whose Phase 8 heat capacity is derived from CAD mass*cp. Its sampled
343.15 K field gives expansion error below 2e-14 m and sub-Pa numerical raw
von Mises stress versus a ~100 MPa constrained thermal scale. Results remain
unchanged when the thermal runtime is stepped again.

## Nonlinear material response and plastic heat

NONLINEAR_STATIC evaluates E(T), yield(T), alpha(T) and optionally nu(T) at each
integration point. Compatible thermal FEM nodal values are interpolated with the
same T4/T10 shape functions. Thermal expansion integrates alpha from the material
reference temperature; a table is not treated as a constant secant coefficient.

`thermal_fem.solve` accepts `plastic_result` and `duration_s`. It projects the
committed dissipative part Y0 delta-kappa with the configured heat fraction beta,
using the same quadrature and consistent thermal shape functions. The resulting
nodal power is applied uniformly over the explicitly supplied duration, which must
match the transient study duration. Source result geometry must match exactly.
Negative T10 nodal load coefficients can occur under consistent interpolation;
quadrature dissipation remains nonnegative and the integrated source is conserved.
Beta defaults to zero. Hardening energy is stored, not counted as dissipative heat.

This is a one-way, prescribed-duration pulse approximation. It does not establish
a time-resolved plastic-work rate. Strong spatial thermo-plastic iteration is not
implemented; existing electrical/fluid/thermal strong coupling is unchanged.
