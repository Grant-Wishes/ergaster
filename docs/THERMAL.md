# Lumped thermal networks

All temperatures are kelvin. A node is isothermal; spatial gradients inside it
are not solved. A scene parent is not a thermal contact. Thermal material records
extend reusable Materials by stable material ID: specific heat J/(kg K),
conductivity W/(m K), emissivity metadata and a declared temperature validity
interval/provenance. No certified presets are supplied. Conductivity does not
silently generate network conductances. Surface-to-large-ambient radiation is boundary type 3; see THERMAL_RADIATION.md.

A node chooses manual capacity J/K or full-Part derived capacity `C = mass cp`.
Derived mass uses the existing evaluated-geometry mass integration, with its
analytic/approximate status, never a render mesh. Missing geometry/material/cp
is a structured creation error; no invented capacity. Multiple manual nodes may
represent a winding and case. Two full-Part automatic nodes for the same Part
are rejected to avoid counting its mass twice.

Finite contacts specify W/K (`G = 1/R` for resistance in K/W); insulated contacts
carry no heat. Ideal contacts form exact equal-temperature groups by deterministic
union, not a large fictitious conductance. Their capacities sum. Different initial
temperatures equilibrate at their capacity-weighted mean before time zero. A fixed
temperature boundary sets the group's initial condition; conflicting prescribed
temperatures in one ideal group fail. Individual internal ideal-link flows are
not uniquely defined in cyclic ideal networks; use group/node balances.

Boundaries are constant heat power W into a node, fixed temperature K, or ambient
convection `Q_out = h A (T - T_ambient)`. Negative heat sources are prescribed
cooling, not a refrigeration model. Convection is a user-prescribed lumped
coefficient, not CFD. A connected component without a sink is valid transiently,
but its steady-state problem is rejected even when its right hand side is zero.

The network equation is `C dT/dt = Q + sum G(T_neighbor - T) - hA(T-T_ambient)`.
Backward Euler solves `(C/dt + L + H) T_new = C T_old/dt + Q + H T_ambient`.
Fixed-temperature rows are eliminated symmetrically. A project-owned matrix-free
Jacobi-preconditioned conjugate-gradient solve uses O(nodes + links) workspace.
The true residual is recomputed before accepting. Defaults: 4096 iterations,
scaled algebraic tolerance 1e-10, thermal interval 0.05 s. No allocations occur in
a solve. Invalid input, nonconvergence or invalid kelvin temperatures leave the
previous thermal state intact. The network limit is 4096 nodes.

Positive capacity/conductance makes transient backward Euler unconditionally
stable for the linear network; accuracy still depends on timestep. A warning is
raised when `dt * outgoing_conductance / C > 0.25`. Capacity, temperature and
coefficient limits are checked and finite. Node temperature and material validity
warnings latch until reset. Threshold time is the first accepted sample beyond
the threshold, not an interpolated exact crossing.

For transient accounting, heat entering is positive; environment loss is positive
outward (negative when ambient heats a colder body). Stored energy is relative to
the reset state. Fixed boundaries report the reaction heat needed to hold their
prescribed temperature. The diagnostic balance is
`stored_energy - accumulated_source_energy + accumulated_environment_energy`.
Finite connection flow is positive from connection A to B. Ideal-group node
powers are apportioned by capacity fraction; group balance is authoritative.
Steady solutions have no elapsed-time energy history.

Definition/model, solver and coupling versions begin at 1. Runtime buffers and
results never enter editing history. All records use Command Core; GUI, console
and Engineering API share those operations. Console `thermal.help` describes the
record commands; their field order is the v5 PROJECT_FORMAT schema.

References for the model family and engineering assumptions:
[NASA Thermal Network Modelling Handbook, NASA-CR-144418](https://ntrs.nasa.gov/citations/19750022410)
and [NASA Passive Thermal Control Engineering Guidebook](https://ntrs.nasa.gov/citations/20230013900).
The solver implementation is project-owned; no source or numerical library was
copied from those references. Analytic validation is in `tests/test_thermal.c`.

## Electro-thermo-mechanical scheduling

A Simulation Instance owns a thermal runtime alongside mechanics/mixed signal.
At the start of each mechanical coupling step, held node temperatures set
`R = R_ref [1 + alpha (T - T_ref)]` for explicitly linked resistor, motor or
battery internal resistance. The electrical solver restarts integration history
when resistance changes, retaining its own adaptive substeps and energy integrals.
Motor torque and back-EMF still use the existing electromechanical coupling.

After each mechanical step, differences in cumulative electrical I²R heat energy
are added to node energy buffers. Every `ceil(requested_thermal_interval/dt)`
mechanical steps, backward Euler consumes that energy over the elapsed thermal
interval. The effective interval is rounded up, never forces the electrical dt,
and is recorded in result metadata. Temperature is held between ticks. The final
partial interval is flushed before Experiment completion. Pending heat and thermal
time are separate measurement channels so held temperatures are not presented as
newly solved values each mechanical step. Reset clears both heat buffers and
resistance feedback. Pure Phase 1–7 projects take the no-thermal fast path.

This describes the loose partitioned mode. Optional strong electrical/fluid/thermal iteration is documented in STRONG_COUPLING.md. Refine the
thermal/coupling interval to assess feedback accuracy. A nonpositive resistance
factor fails the runtime; validity warnings do not silently clamp physical state.
Only linked electrical losses are deposited. Battery support includes internal
resistance loss, not electrochemistry/aging/temperature-dependent SOC curves.
Mechanical friction/damping heat is not inferred. Electrical input, motor work,
electrical heat, stored heat, pending heat and environmental exchange retain
separate channels; their residuals should be interpreted within these assumptions.

The PCG unknown is the **temperature increment**, preventing a large absolute
kelvin baseline times C/dt from relaxing small heat-flow convergence. Residual
scale is based on net heat forcing in watts. Steady-state analysis is separate:
reset before transient stepping from a steady query. Ideal internal-link flow
queries return unavailable (NaN); such nonunique flows are not experiment channels.

`examples/thermal-motor.labscript` is a parametric controlled arm with switched
PWM, encoder feedback, winding/case contact, case convection, temperature-dependent
copper resistance and battery heating. Its thermal constants are deliberately
labelled generic/synthetic examples, not hardware ratings.
