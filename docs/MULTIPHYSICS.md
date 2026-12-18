# Partitioned coupling model 1

A DC motor device references a stable revolute joint. Its electrical equation
is `V = R I + L dI/dt + Ke omega`; mechanical torque is `Kt I`. Positive current
enters the positive terminal. Positive torque follows the joint axis on body A
and applies the opposite reaction to body B. Rotor inertia is owned solely by
the mechanical bodies. SI energy reciprocity requires Kt = Ke; mismatch warns.

The runtime uses the smaller of the requested mechanical timestep and electrical
coupling interval as its actual mechanical timestep. Each interval samples
joint speed, holds back-EMF, advances the electrical/digital scheduler with
adaptive electrical substeps, averages motor current over the interval, applies
the resulting torque, then steps mechanics. All motors share the same circuit.
This explicit partitioned method does not iterate to strong convergence.
Reducing the coupling interval is necessary for fast feedback or stiff loads.
Intervals above five armature L/R time constants warn. Electrical history
restarts with Backward Euler after discontinuous controls or speed updates.

Electrical input, resistive heat, stored inductive energy, electrical conversion
work, and mechanical motor work are separate measurements. Their discrepancies
are numerical diagnostics, not invented heat or temperature. Speed/angle sensors
read semantic joint state, have deterministic optional angle quantization and
scale/offset, and add no noise. Controllers read them through explicit ADC pins.

Runtime state, digital events and timesteps do not enter project undo history.
Each simulation owns a frozen project definition. Reset uses a new instance for
an edited definition; completed experiment records retain the old revision.

Phase 8 adds an independent slower thermal clock and explicit electrical loss
links. Resistance feedback, heat-integral ownership, cadence rounding, pending
energy and limits are defined in THERMAL.md. No model with no thermal links changes
its physical equations. Warnings now propagate from electrical/mixed/thermal
runtime into Agent run summaries (thermal bits occupy bits 8–10).

## Fluid extension (Phase 10)

Hydraulic networks are a separate Simulation Instance domain. The thermal clock
(default 50 ms) solves hydraulics, advances mixed fluid volumes implicitly while
holding solid temperatures, then passes opposite exchange joules to the solid
thermal solve. Electrical microsteps and mechanics keep their prior clocks.
Resistor/motor/battery heat therefore reaches a cold plate and fluid stream;
new solid temperature feeds the existing winding-resistance model. No-fluid
projects retain the accepted path. Fluid source, reservoir, solid exchange and
stored energy are independently measured. Pump hydraulic power is not implicitly
charged to a battery or dissipated as heat.

CFD studies remain independent runtimes. Their public step interface can return
wall-exchange joules to a lumped solid solver (validated equal/opposite energy),
while UI/API bounded study runs hold supplied solid temperatures. This explicit
interface is not full spatial conjugate heat transfer or moving-body FSI.
See FLUID_THERMAL_COUPLING.md for ordering, assumptions and interval limits.

## Phase 11 optional coupling fidelity

Strong macro-step iteration is available for electrical-resistance/solid-temperature
and fluid/solid heat exchange, with checkpoint replay, under-relaxation and optional
Aitken acceleration. Mechanics remains partitioned. See STRONG_COUPLING.md; do not
interpret this as a universal strong electrical/mechanical/CFD solver.
Thermal FEM fields can be mapped into structural strain only on an identical
mesh identity; they do not replace lumped motor thermal state. See THERMAL_FEM.md.
Verification can refine macro/thermal coupling intervals at fixed physical duration.

`lab_cfd_strong_step` extends the existing configured strong-thermal macro-step
contract to a CFD/lumped-solid pair. It freezes each domain's starting state,
iterates the same dt with exchanged wall temperatures and integrated boundary
heat, uses configured under-relaxation/Aitken/tolerance/iteration limit, and
publishes both states only on convergence. Nonconvergence restores both domains.
CUDA CFD uses device checkpoints; solid temperatures and integrated heat are
small host exchanges. This is a partitioned, bounded lumped-wall coupling, not
spatial conjugate heat transfer or a monolithic GPU multiphysics solver.
