# Simulation instances

A simulation owns a frozen Project Definition copy, derived mass/colliders,
double body state, joint state, contact caches, runtime events and a fixed-step
clock. Editing, stepping and resetting are distinct operations. Two instances
can be created from the same project and stepped independently. Simulation
steps never call Command Core or add undo entries.

Presets expose actual settings:

| Preset | dt (s) | PGS iterations |
|---|---:|---:|
| INTERACTIVE | 0.002 | 16 |
| ACCURATE | 0.001 | 32 |
| VALIDATION | 0.0005 | 64 |

All presets use gravity (0,0,-9.80665) m/s², 10 µm penetration slop, bias 0.15,
and restitution threshold 0.05 m/s. Settings are editable project definitions.
The UI uses a wall-time accumulator with a bounded work budget per frame;
physics dt never comes from render frequency. Dense scenes can run slower than
wall time. Reset creates an instance from current editing definitions; continuing
an old run continues its frozen definition, with a visible stale-design notice.

Runtime force, point-force, torque, impulse, angular impulse, actuator target,
kinematic target and pause events have a separate API and a step-indexed log.
Force and torque last one step. Actuator targets persist until changed. A
kinematic target specifies a next-step position, converted to prescribed
velocity. An impulse includes its world point. Physics single-step is allowed
while paused. Same initial state/settings/event ordering is deterministic on
the same architecture; cross-platform bit identity is not promised.

Diagnostics include time, steps, bodies, pairs, contacts, joints, maximum
penetration, anchor error, mixed solver residual, energy and per-stage timing.
The mixed residual combines normal impulse updates and joint velocity residuals;
it is a convergence indicator, not one physical-unit norm.

Local-point force events interpret the point in entity-local coordinates and the
force vector in world coordinates. Kinematic position targets last one step;
subsequent velocity becomes zero. Definition velocities remain prescribed when
no target is submitted. Completing an experiment seals its runtime: even a
previously borrowed pointer cannot step, reset or submit events afterward.

Energy change is total kinetic plus gravitational potential energy minus the
initial value. It includes actuator work, friction and stabilization, so it is
not automatically an integrator error. A failed step restores body state and
stops the instance; reset reconstructs its solver caches. Runtime limits and
finite checks reject unrepresentable state instead of continuing with NaN/Inf.

## Phase 4 multirate extension

A mixed simulation additionally owns the circuit state/history, compiled
functional controllers, digital event heap, pin state and coupling accumulators.
The circuit borrows the simulation's frozen definition. No device references
mutable editor storage. Multiple independent simulations remain possible.

Actual mechanics dt is `min(mechanics.dt, electrical.coupling_interval)` and is
shown in SIMULATE and recorded in result metadata. Electrical integration uses
adaptive dt_min..dt_max and stops at source breakpoints, scheduled digital/PWM
edges, controller ticks and coupling boundaries. Controller time is tick times
period; PWM time is integer cycle/frequency. Equal-time event ordering is
signal, controller, PWM start, PWM fall, then insertion sequence. Clock values
within eight machine epsilons of the time scale are coalesced to avoid artificial
sub-ULP timesteps. Render time only determines how much simulation work is
requested; it never sets the physical integration timestep.

Run/Pause, single Step and Reset serve all domains. Pause stops the wall-time
advance path; explicit Step is still permitted while paused. Reset clears
controller registers, edge queues and electrical histories. Failed coupled
steps stop the instance: body poses are restored, but electrical/controller
work already performed in that failed interval is not a reusable checkpoint.
A reset is required. Completed/failed experiments remain sealed, and failure
status identifies that their last accepted sample precedes the failed interval.
See MULTIPHYSICS.md for equations, partitioning and energy assumptions.

## Thermal domain clock

The v4 simulation model adds a separate thermal runtime (thermal model/solver/
coupling semantics each v1). It consumes accumulated linked electrical heat at
an integer multiple of the mechanical step, default requested period 50 ms.
Electrical adaptive steps, controller events and mechanical steps retain their
own scheduling. A final partial thermal interval is flushed when sealing a run.
Temperatures are held between thermal ticks, with separate pending-energy and
thermal-time measurements. Reset reconstructs the initial temperatures and
resistance factors. The simulation definition is immutable during a run; edits
require Reset/new Experiment. No thermal state enters project undo history.

Heat flows and resistance feedback are explicit links. A failed thermal solve
preserves its last valid temperature/accounting; the overall coupled runtime
stops and requires Reset because another domain may already have advanced.
Temperature validity/limit and timestep-accuracy warnings propagate through
Experiments and Engineering API. See [THERMAL.md](THERMAL.md) for equations,
residual conventions and partitioned coupling limitations.

## Phase 11 fidelity controls

`sim.preset fidelity` selects four mechanics substeps, .1-rad maximum estimated
angular increments and smooth integration eligibility. Existing presets retain
their original defaults. Unconstrained simulations can use exact held-force/damped
translation and midpoint angular orientation; contact/joint systems keep the
sequential impulse path with explicit substeps. Actual substeps are observable.
Optional strong electrical/thermal/network exchange is configured independently;
see [STRONG_COUPLING.md](STRONG_COUPLING.md). It iterates endpoint temperatures and
replays controller/electrical checkpoints, while mechanics remains partitioned.
Verification studies use simulation time, not wall time, and report effective
coupling intervals after scheduler rounding.
