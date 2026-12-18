# Fluid networks — model 1

Phase 11 preserves the hydraulic formulation and adds optional strongly iterated fluid–solid thermal exchange with convergence/energy diagnostics; see [STRONG_COUPLING.md](STRONG_COUPLING.md). Density and viscosity remain constant in this model. Verification studies can refine the actual thermal exchange interval.

Fluid media, nodes and oriented two-port components are independent stable-ID
project objects. All edits use `LabCommand`, including console `fluid.*` and
schema-discovered Engineering API record tools. Positive flow is from `a` to `b`;
pressure is gauge Pa, volume flow m³/s, mass flow kg/s. Each component
has two typed fluid ports, identified by its stable ID plus terminal a/b; both
reference stable node IDs. Separate graphical line segments are not topology. Connectivity is unrelated
to the Scene Graph. Document/operation version 7 retains v1–6 loading.

The steady unknowns are junction pressures and branch volume flows. Continuity
is assembled with signed incidence; each branch imposes
`p_a-p_b = rho g (z_b-z_a) + loss(Q) - pumpRise(Q)`.
A scaled Newton solve with finite-difference branch derivative, pivoted LU and
residual-decreasing line search accepts only the final residual. Missing pressure
datums, disconnected closed-valve regions and ideal source loops fail explicitly.
The bounded dense network system currently permits 2,048 unknowns.

Circular pipes use `128 mu L Q/(pi D^4)` below Re=2300. Above Re=4000 they use
Darcy–Weisbach with the [Haaland correlation](https://doi.org/10.1115/1.3240948).
Between these limits the **pressure loss**, not friction factor, is linearly
blended and a transition warning is emitted. Minor losses are `K rho v|v|/2`.
Valves use `K/opening²`; zero opening imposes exactly zero flow. Pump rise is
`p0 - curve Q|Q|`, with zero curve allowing an ideal pressure source. Reverse
flow uses this explicit bidirectional extension; no check valve is implied.

Reservoirs fix pressure and inlet temperature. Vented tanks add hydrostatic
head `rho g volume/area` and update volume using the interval's net flow.
Networks are quasisteady; no water hammer, fluid inertia or acoustic propagation
is represented. A drained tank produces an error, not a negative volume.

Mixed node volumes use backward Euler thermal storage with conservative signed
upwind enthalpy fluxes. Explicit solid exchange is `hA(Tsolid-Tfluid)` with
solid temperature held during the interval. Equal and opposite joules enter the
existing thermal solver. This is an explicit partitioned coupling: interval
refinement is required when solid thermal time constants approach the coupling
interval. Pump hydraulic work is measured; it is not silently added as heat.

Limits and diagnostics: at most 1024 nodes and 1024 components, with at most
2048 hydraulic unknowns. Residual scales are 1e-5 m³/s and 1e5 Pa; Newton accepts
scaled infinity norm below 1e-13, with at most 100 iterations and 30 line-search
halvings. Pressure and continuity residuals are also returned in physical units.
The dense pivoted LU backend is shared with electrical algebra, not its device
models. Tested 500-component loops are small enough to retain this baseline;
CFD pressure uses sparse algebra. Flow reversal transports upstream enthalpy from
the actual donor. Node thermal volume is explicit; pipe lengths do not silently
add another storage volume. Wall transfer belongs to nodes. Fluid conductivity
is available to CFD diffusion; a network's hA is explicitly supplied.

Valve opening and pump parameters are persistent definition edits. A controller
runtime valve-actuation bridge is not implemented. Tank level is a quasisteady
storage state, not a solved free surface. No cavitation, boiling, acoustic wave,
compressibility or temperature-dependent medium law is claimed. Valid SI values
can still describe a physically inappropriate incompressible model; users must
choose parameters and pressure ranges consistent with the model cards.
