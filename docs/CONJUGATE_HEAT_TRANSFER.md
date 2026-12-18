# CFD and spatial thermal FEM interfaces

The implemented spatial interface is currently **one-way CFD to thermal FEM**.
It is not a validated bidirectional conjugate-heat-transfer solver.
`fluid.interface` mode 1 maps the solved exterior wall heat flux to a complete,
coincident semantic CAD surface. Positive nodal heat enters the solid.

For fixed-temperature walls, flux into the solid is
`k_molecular (T_fluid_cell - T_wall)/(half_cell_width)`.
For a prescribed inward fluid flux it is the negative of that prescription.
Resolved SST uses molecular conductivity at the wall and turbulent transport
inside the fluid. Euler has no thermal wall flux and is explicitly rejected.
No arbitrary heat-transfer coefficient replaces the solved gradient.

The same T4/T10 surface interpolation used for traction conserves integrated
heat. The resulting nodal watts enter the existing steady/transient thermal FEM
source vector, with its normal convergence and balance checks. Provenance is
retained in the thermal result and exposed by the API. A snapshot heat rate is
held constant during a transient thermal solve; this is not a synchronized
transient CHT exchange.

Reverse spatial wall-temperature mapping, iterated spatial CFD/FEM coupling,
and interface coupling-refinement acceptance remain unimplemented. The earlier
laminar CFD/lumped-solid strong coupling remains available with its explicitly
specified h; it must not be confused with this gradient-derived spatial flux.
`fluid.result.wall_thermal` and the surface-transfer inspector calculate signed
wall heat, area-mean wall temperature, Re, Pr, effective h and Nu. The caller
must declare reference temperature, speed and length: h=Q/[A(T_wall-T_ref)],
Nu=h L/k, Re=rho U L/mu and Pr=mu cp/k. Q is positive into fluid. A near-zero
temperature difference returns `coefficient_defined=false`, never an infinite h.
Fixed-flux walls infer their face temperature from the same half-cell molecular
conduction relation used by the solver. These are postprocessed diagnostics,
not material constants or independent experimental measurements.
