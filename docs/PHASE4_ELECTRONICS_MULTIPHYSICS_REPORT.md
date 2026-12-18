# Phase 4 — Electronics and multiphysics completion

Implemented in `/data/lab` on `main`, continuing accepted Phase 3
`d5e952d131b6bc848d9ea82b615db00271c78afc`. No later sector was started.

## Electrical model and solver

Stable nets, device instances, owned terminals, controller pins, signals and
sensors share the existing indexed ID namespace and Command Core. Circuit cycles
are legal. Nets are authoritative; symbol coordinates and visual wires are
independent presentation definitions. Voltage is potential and current flows
into the positive terminal under the passive convention. Ground is explicit.

`src/electrical/` contains definitions/validation, persistence, device equations,
MNA assembly, dense LU, transient integration, coupling, interchange and model
cards. Devices stamp scalar residual/Jacobian callbacks, independent of matrix
storage. Deterministic MNA orders node voltages then auxiliary currents. Dense
LU uses scaled partial pivoting, finite checks and singularity detection.
Newton uses residual/Jacobian evaluation and decreasing-residual backtracking;
nonconverged results are rejected. Ideal-open switch constraints use current
residual units. Backward Euler, trapezoidal and variable-step BDF2 are implemented.
Step doubling estimates local error; rejection restores electrical history.
Known source and scheduled switching events bound accepted steps. Discontinuities
restart history with Backward Euler. Diagnostics expose time, accepted/rejected
steps, iterations, residual, dt, unknowns, timing, memory, warnings and failure.

Supported devices: R, C, L, independent voltage/current sources (DC, step, pulse,
sine), ideal/finite-resistance switch, protected Shockley diode, battery, DC motor,
lossless signed controlled bridge and DAC. Device power is total absorbed power;
for the ideal bridge it is zero, while reported voltage/current describe its
output port. Heat-generation channels are outputs, not a thermal model.

## Digital and functional controller

`src/controller/` implements a bounded event heap, 0/1/X/Z signals, NOT/AND/OR,
transport delay, comparator, GPIO, ADC, DAC and PWM. Equal-time ordering is
explicit. ADC clamps and quantizes its configured engineering range. PWM latches
signed duty at each period boundary and schedules real edges. Comparator crossing
is sampled, not root-located. Explicit bridge records prevent implicit analog /
digital conversion.

Restricted C-like source compiles to project-owned bytecode: arithmetic,
comparisons, select/min/max/abs/clamp, 16 state registers, simulation time/timers
and explicit gpio_read/write, adc_read, pwm_set and dac_set calls. Limits are
767 source bytes, 256 instructions and 64 stack entries. No native user code,
loops, pointers, files, network access, VM dependency or hardware MCU emulation.
Clock, pins, samples, duty, tick/instruction counts and failures are inspectable.
Reset/replay tests require exact deterministic event sequences.

## Battery, motor and coupling

Battery models: ideal source; source plus internal resistance; linear SOC-dependent
open-circuit voltage with coulomb counting. Capacity is in coulombs. SOC and
validity warnings are explicit. These are generic models, not certified cells.

Motor equations are `V=R I+L dI/dt+Ke omega` and `torque=Kt I`. R/L/Kt/Ke and
limit metadata are persistent. Rotor inertia is owned only by mechanics.
For each coupling interval the runtime samples joint speed, advances electrical
substeps and digital/controller events, averages motor current, applies equal and
opposite joint torques, then steps mechanics. Actual mechanics dt is the smaller
of configured mechanics dt and coupling interval. No strong coupling iteration
is claimed. Energy/work residuals expose partitioning error. Functional encoders
sample stable revolute-joint references; noise defaults off.

## Native UI and experiments

BUILD, WIRE, CODE, SIMULATE and ANALYZE are coordinated views of the existing
native application. WIRE creates devices/nets, connects terminals, highlights nets,
moves symbols, pans/zooms, solves DC and edits electrical settings/parameters.
Selection alone does not create a command. CODE edits and validates source,
controller timing, pin maps and sensor definitions. Device/entity associations
provide cross-selection. Persistent edits use shared commands, transactions and
undo; runtime edges and steps do not. Live values are labelled separately.

SIMULATE runs the mixed instance and exposes electrical diagnostics alongside
mechanics. ANALYZE adds electrical, battery, motor, controller and sensor channels,
with a second independently scaled plot and immutable experiment comparison.
Experiments retain a frozen definition, revision/hash, solver/model versions,
settings, initial conditions, external actions, mixed event log, results and
status. Result buffers remain bounded; completed records cannot be overwritten.
The arm acceptance proves CAD edit -> mass/inertia -> current/control rerun while
preserving the earlier experiment. Battery design edits also change the rerun.

## Persistence, interchange and model cards

| Meaning | Version |
|---|---:|
| Document / operations / simulation | 4 / 4 / 3 |
| Mechanics / mechanics solver / material interaction | 1 / 1 / 1 |
| Electrical / controller / coupling | 1 / 1 / 1 |
| Experiment metadata / binary series | 2 / 1 |

The full v1/v2/v3 -> v4 load chain remains supported without modifying source
files. Unknown versions fail. v4 round-trip preserves IDs, terminal topology,
programs and coupled references; unchanged canonical manifests compare byte for
byte. Earlier result metadata v1 remains loadable.

SPICE-like export supports the documented R/C/L, source and diode subset.
Import supports R/C/L and DC V/I as one undoable transaction. Unsupported devices,
directives, duplicate names or incompatible models fail clearly; no includes or
host commands are executed. SPICE is not the project format. Static model cards
for Battery, DCMotor, Diode, Controller and Coupling expose equations, assumptions,
parameters, references, validity and validation through the C API and `e.model`.

## Validation and performance

All 23 test executables pass in release, debug and combined ASan/UBSan builds.
Supplemental sanitizer runs cover the final electrical power/interop changes.
Native GPU acceptance under sanitizers passes Foundation 31, CAD 46, mechanics
58 and electronics/coupling 109 checks, without sanitizer suppressions. The
isolated Sokol/Mesa/Xvfb strategy is unchanged. No screenshot package was created.

Representative measured results:

- RC/RL/RLC analytic tests pass for all three methods, including step rejection.
- Diode operating points converge at 1 V and 100 V supplies through 1 kohm.
- Locked rotor: 5.99999975 A versus 6 A. Startup: 5.57967702 versus 5.57931743 rad/s.
- No load: 119.994681 versus 120 rad/s; loaded: 79.9964496 versus 80 rad/s.
- Startup electrical energy residual 0.000419 J; coupling work residual 0.000953 J.
- Switched-PWM speed PI: target 60, final 60.0091271, peak 79.4074325 rad/s.
- Controlled arm: 0.330375265 rad at 3 s for a 0.3 rad target under gravity.
- Arm length edit: mass 0.18 -> 0.24 kg, inertia/current change, old results intact.
- Rover: 0.317199 m travel in 1 s; final penetration 4.98e-6 m, joint error 2.00e-8 m.
- 328 allocation failures exercised; 512 v4, 1000 controller and 256 SPICE
  mutations tested. Rejections respectively 490, 933 and 163; accepted inputs
  must still satisfy invariants. Failed transactions/loads preserve definitions.

Optional ngspice 42 oracle: 37 circuits pass, including 32 seeded resistor
networks (maximum difference 4.26e-11 V), RC/RL/RLC, diode and PWM comparisons.
It was extracted locally from pinned Ubuntu arm64 package 42+ds-3build1, never
system-installed or used by production. Exact archive hash, provenance, licenses
and offline reproduction are in DEPENDENCIES.md. New production dependencies: NONE.

Final short release benchmark on this arm64 host:

| Case | Result |
|---|---|
| 100-node linear DC | 0.071 ms; 274,168 bytes circuit workspace |
| 500-node linear DC | 2.427 ms; 4,568,568 bytes; definition construction 1.40 s |
| 50-node resistor-fed diode network | 0.078 ms; seven Newton iterations |
| 1 kHz PWM RC | 613,872 accepted steps/s; 802 rejected steps in 0.1 simulated s |
| Controlled arm | 52,143 mechanics steps/s; 335,543 electrical steps/s |
| Two-motor contact rover | 18,251 mechanics steps/s; 190,757 electrical steps/s |
| Rover runtime estimate / peak benchmark process RSS | 2,546,968 bytes / 7,756 KiB |

Rover LU cost was 11.68 ms, coupling 26.31 ms, controller 0.48 ms and event handling
0.94 ms for 1000 mechanical steps. These are local baselines, not generalized
throughput guarantees. Dense LU remains appropriate at acceptance scale; sparse
implementation is deliberately deferred. Detailed equations, tolerances, commands
and cases are maintained in ELECTRONICS, CONTROLLERS, MULTIPHYSICS, SIMULATION,
EXPERIMENTS, PROJECT_FORMAT, DEVELOPMENT and VALIDATION documents.

## Limits

Dense MNA is bounded to 2048 unknowns and can reject severely ill-conditioned or
badly scaled systems. Models exclude advanced semiconductors and parasitics.
Coupling is explicit and requires timestep refinement for stiff feedback.
The bridge is ideal; battery SOC is linear; controller code is a small bounded
language, not a hardware MCU or full C compiler. CODE uses basic append/backspace
editing, not an IDE. The schematic uses deterministic net lines and symbol cards,
not routed physical wiring. Comparator timing is sampled; ADC has idealized
quantization. Initial algebraic values are a reset snapshot until the first
accepted electrical solve. Result sampling can alias PWM: use sufficiently small
coupling dt/stride and inspect the edge log or integrated quantities. Completed
series are immutable and bounded in memory; file-to-runtime replay is not yet a
UI convenience. SPICE import is narrower than export. No thermal state, AI,
advanced semiconductor solver or MCU emulation was added.

## Git and preservation

Four coherent local commits comprise Phase 4, including this completion report:

1. `730afafa1f1e197270be1d3a2d483406d51ddc08` — electrical graph and MNA/transient core.
2. `7a1ec900410f96f8ff5307df9fce141ec192d69b` — controller, coupling, WIRE/CODE.
3. `1fbaa4fe67e180990aa7a8af3a3ede4c80801bca` — integrated acceptance, interchange,
   model cards and hardening; final implementation commit.
4. The completion documentation commit containing this report. Its exact hash is
   resolved by `git log -1 --format=%H -- docs/PHASE4_ELECTRONICS_MULTIPHYSICS_REPORT.md`
   and printed in the final terminal summary (a commit cannot contain its own hash).

Branch: main. Final working tree: clean YES after report commit. All source,
artifacts, caches, validation tools and runtime files remain under `/data/lab`.
No task writes touched `/data/ai` or `/data/monitoring`. No repository/branch,
remote push, model download or global package installation was performed.

## Next sector (recommendation only)

A bounded thermal/material-property sector can consume the existing resistive and
motor copper-loss channels. Before increasing fidelity, retain these regression
cases and refine coupled energy convergence and measurement sampling. No next
sector implementation is included or authorized by this report.
