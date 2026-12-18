# Iterated electrical–thermal–fluid coupling

Thermal settings `coupling_mode=0` preserve the loose, multirate baseline.
`coupling_mode=1` selects strong exchange **within each mechanical macro step**.
It does not iterate rigid-body motion or implement a monolithic multiphysics solve.
The coupling algorithm has independent semantics version 1; experiment format 5
records the selected mode, tolerance, iteration bound and relaxation.

Each macro interval follows this sequence:

1. Retain the accepted electrical/controller, fluid and thermal checkpoints.
2. Guess endpoint solid temperatures, initially the preceding temperatures.
3. Restore electrical/controller state and integrate to the same endpoint using
   `R=Rref*(1+alpha*(Tguess-Tref))` and held mechanical speed/sensor values.
4. Restore fluid state and perform its implicit mixed-volume thermal step with
   the guessed solid temperatures. Transfer equal/opposite interval joules.
5. Restore the solid thermal state and integrate once with electrical loss
   integrals and fluid exchange. Form `r=Ttrial-Tguess`.
6. Accept only if `max |ri|/max(1 K,|Ttrial_i|)` is within tolerance. Otherwise
   update the guess and repeat. Accepted checkpoints are swapped atomically.

Fixed under-relaxation uses `Tguess += omega*r`. Optional vector Aitken updates
`omega_next = -omega * dot(r_previous,r-r_previous)/||r-r_previous||²`, clipped
to [0.01,1]. A near-zero denominator retains the preceding factor. This is a
bounded fixed-point accelerator, not a guarantee that every coupling converges.

Controller ticks, PWM events, electrical history and heat integrals are replayed
from the checkpoint on every trial. They are not repeatedly committed. Failure,
allocation exhaustion or the iteration limit leaves accepted domain states intact
and marks the simulation failed; reset is required. There is no silent loose-mode
fallback. Diagnostics expose iterations, residual, relaxation and convergence.
Experiment channels 404–407 record these quantities; 400–403 record mechanical
substeps, integration choice and separate contact/friction convergence quantities.

For a synthetic heated resistor, `C=0.01 J/K`, `V=10 V`, `Rref=10 ohm`,
`alpha=0.2/K`, no cooling, the analytic rise satisfies
`theta + 0.1 theta² = 1000*t`. At 0.1 s, loose dt=0.01 gives 2.28028 K error;
strong gives 1.14619 K. Strong dt=.005/.0025 gives .60058/.30926 K. Strong
iteration resolves exchange at that step; it does **not** remove time-discretization
error. Aitken reduces total trials from 232 to 53 at dt=.01 for this case.

Two capacities of 1 J/K joined by 10 W/K reproduce the implicit two-temperature
solution at dt=.01 to 1e-6 K, with total-energy mismatch below 1e-8 J. In the
motor/controller/cooling example, loose/strong winding temperatures at .5 s are
299.48405/299.59254 K; both execute exactly 501 controller ticks. This difference
is numerical sensitivity, not proof that either simplified model describes a
particular motor. The strong run is about ten times slower at this small scale
because checkpoints and domain workspaces are rebuilt each macro interval.

Limitations: constant thermal capacities/fluid properties; electrical resistance
feedback only; mechanics remains loose; no strong spatial FEM/CFD interface.
Full controller logs are copied, so long histories can increase checkpoint cost.
The bounded verification runner can refine coupling intervals; strong mode refines
the macro interval, whereas loose mode refines its separate thermal interval.
