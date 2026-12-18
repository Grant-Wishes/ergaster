# Fluid / thermal coupling — version 1

The existing Simulation Instance owns a separately allocated fluid network with
its frozen project definition. Hydraulic/thermal fluid steps run at the solid
thermal interval (default 50 ms), independently of electrical substeps and
mechanical integration. Projects with no fluid records retain their prior solver
path and numerical results.

At each interval:

1. Solve the quasisteady hydraulic network at current tank levels.
2. Hold solid-node temperatures. Solve mixed fluid volumes with backward Euler
   enthalpy transport, explicit sources and `hA(Tsolid - Tfluid_new)` exchange.
3. Add equal/opposite exchange joules to the solid thermal energy accumulator.
4. Advance the thermal network using those joules plus integrated electrical
   losses. The next electrical interval samples the updated winding resistance.

This is partitioned, not strongly iterated. Reservoirs prescribe pressure and
inlet temperature; heat exchange belongs on finite fluid nodes. Tanks retain
varying fluid mass and corresponding enthalpy. Stored energy, sources, solid
exchange, and reservoir transport have separately inspectable channels. Pump
hydraulic power is an output, not an implicit electrical motor or heat source.
No tank free surface shape or acoustic transient is solved.

CFD walls optionally exchange `hA(Tsolid-Tcell)` with a lumped solid node. The
public step API returns opposite joules for the existing thermal solver. The
coefficient is explicitly supplied, not inferred from a boundary layer. Thermal
snapshots supplied to a bounded CFD run are held fixed. This is **not full
conjugate heat transfer**. Refinement of the coupling interval is necessary for
short solid time constants.

`examples/fluid-motor.labscript` extends the accepted motorized-arm model with a
pump, cold plate, radiator, reservoir and pipes. Generic fluid/material values
are synthetic examples. `tests/test_fluid_agent.py` uses only the public API to
inspect, edit a draft, run three coupled experiments, compare temperature/pump
power, commit, undo and redo. Ten-second cooling effects are small and recorded
as such; the example does not establish a validated real motor cooling design.

CFD uses conservative explicit upwind temperature advection and central
diffusion. Boundary flux and stored fluid energy are accumulated independently;
their residual is reported in joules. No fabricated temperature-dependent fluid
properties or viscous heating are enabled.

The release benchmark also runs both diameters for 50 simulated seconds under
the same motor load. With winding-to-case conductance 1 W/K, 2 mm versus 6 mm
tubing gives winding temperatures 297.423931 versus 297.298652 K, and case
294.032982 versus 293.908322 K. Pump power rises from 1.9513 µW to 105.565 µW.
This 0.125279 K difference is measured in the synthetic fixture, not a hardware
prediction. The radiator/cold-plate stream temperatures and energy residuals
are recorded in the benchmark alongside motor current and copper heat.
