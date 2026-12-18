# Electrical model 1

Electrical nets, devices and terminals are independent project records with stable
IDs. Cycles are legal. One net may be marked ground; its potential is exactly zero.
Every device owns stable terminals (positive ordinal 0, negative 1; the bridge has
supply 0/1 and output 2/3). Voltage is positive-terminal potential minus negative.
Current is positive INTO the positive device terminal. For two-terminal devices,
positive V*I is absorbed power. A delivering source therefore normally has negative current and power.

A disconnected terminal has net ID zero. Such an editable definition is permitted,
but analysis reports the unconnected device. Multiple reference nets are rejected.
A circuit requires an explicit ground; singular/floating networks fail rather
than being silently connected by artificial leakage. Schematic symbols and bend
points are separate records. Moving symbols never modifies topology. Changing a
terminal's net drops obsolete visual wire segments; nets remain authoritative.

## Device / assembly / solver boundaries

`device.h` defines a scalar residual/Jacobian callback interface. Device equations
see unknown values and integration history, but not matrix allocation or LU.
`circuit.c` assigns deterministic node-voltage and auxiliary-current indices and
assembles Modified Nodal Analysis. Node rows are KCL; branch rows are KVL/device
constitutive equations. Ground rows/columns are omitted. `linear.h` separates
linear solution from assembly. The initial backend owns a dense workspace and
uses scaled partial-pivot LU, with finite checks and explicit singularity errors.
The bounded dense backend accepts at most 2048 unknowns.

Newton solves J*delta=-F. Backtracking requires decreasing normalized residual;
iteration exhaustion and unsuccessful line search fail explicitly. KCL residuals
are normalized by current tolerance, branch residuals by voltage tolerance, except an ideal-open switch current
constraint, which uses current tolerance. No
unconverged iterate becomes accepted runtime state. Even zero residuals are
factored to detect singular zero-RHS networks.

## Models and parameters (SI)

| Model | Parameters in serialized order |
|---|---|
| Resistor | resistance |
| Capacitor | capacitance, initial_voltage |
| Inductor | inductance, initial_current |
| Voltage source | voltage |
| Current source | current |
| Switch | ron, roff, closed |
| Diode | is, n, vt, gmin |
| Battery | voltage, resistance, capacity (coulombs), soc, empty_voltage, model |
| DC motor | resistance, inductance, kt, ke, current_limit, voltage_limit, initial_current |
| Bridge | mode, duty |
| DAC | full-scale voltage |

Twelve fixed numeric slots are reserved per device; unused slots default to zero.
Names are exposed by `lab_device_parameter_name`. A device carries independent
model version 1. Definition edits use Commands. Runtime control and motor speed
are separate inputs to the circuit instance.

R uses I=V/R. Capacitors use I=C*dV/dt; inductors use V=L*dI/dt. DC capacitors
are open and DC inductors are short circuits. Sources support DC, step, pulse
(with optional finite ramps), and sine. The waveform has six explicit numbers;
see PROJECT_FORMAT.md for their order. Source breakpoints bound transient steps.

The switch uses explicit on/off resistance; ron=0 is an ideal closed branch and
roff=0 is an ideal open branch. Defaults are 0.01 ohm and 1e9 ohm. The model is not
a MOSFET. The diode uses I=Is*(exp(V/(n*Vt))-1)+gmin*V. Defaults are Is=1e-12 A,
n=1, Vt=0.02585 V, gmin=0. Above exponent 40 the exponential is continued linearly
with matching derivative and emits a validity warning. No avalanche breakdown,
charge storage, temperature evolution or industrial semiconductor model is implied.
These equations are a deliberately narrower model than the [ngspice diode
reference](https://ngspice.sourceforge.io/docs/ngspice-46-manual.pdf), section 7.2.

Battery model 0 is an ideal voltage source; model 1 adds resistance; model 2 uses
linear SOC interpolation between empty/full open-circuit voltages, resistance,
and coulomb counting. Discharge current is negative under the passive convention.
SOC is clamped to [0,1]; reaching empty emits a warning. This is not chemistry.

The motor equation is V=R*I+L*dI/dt+Ke*omega, with torque Kt*I. Rotor inertia
belongs exclusively to the linked mechanical body; the electrical model adds
none. Current/voltage limits are warning metadata, not hidden current limiting.
Kt differing from Ke in coherent SI units emits an energy-validity warning.
The bridge is a lossless controlled transformer: Vout=duty*Vin and
Iin=-duty*Iout (branch-current convention). Its voltage/current outputs describe
the output port; its total absorbed device power is zero, since it is lossless. It supports signed duty and explicit
averaged/switched mode. Runtime PWM scheduling and mechanics coupling are separate
from device equations.

## Transient methods

Backward Euler is the robust first-order baseline. Trapezoidal uses previous
voltage/current history. Variable-step BDF2 uses ratio r=h/h_previous and
coefficients `(1+2r)/(1+r)/h, -(1+r)/h, r²/(1+r)/h`. Startup uses Backward Euler.
Transients start from declared reactive initial conditions; they do not silently
run DC first. Reset is required to switch from a DC inspection to transient.

Adaptive integration compares a full step with two half steps, accepts the two
half-step solution and estimates error using absolute voltage/current plus
relative tolerances. Failed Newton solves or excessive local error reject the
step and restore history. Step sizes are bounded by dt_min/dt_max, target times
and known source breakpoints. Failure at dt_min stops with diagnostics. Accepted
steps expose counts, min/max dt, normalized residual and stage costs. Error
control is local, not a certificate of accumulated global error.

Electrical heat outputs include resistor I²R and motor copper loss. Energy
integrals use sampled powers/current; no temperature is invented. DC inspection
and transient analysis are available through `e.dc` / `e.transient` in the common
console and labctl. Production does not invoke an external electrical solver.

## Interoperability and numerical limits

`e.spice.export FILE` writes an exclusive, deterministic SPICE-like netlist for
R/C/L, independent DC/pulse/sine sources and Shockley diodes. Source terminal order
preserves passive signs. Positive finite pulse edges are required because SPICE
replaces zero edges with analysis-dependent defaults. Pulse flat width is native
width minus rise time. Unsupported controlled/coupled devices, incompatible diode
temperatures/gmin, step sources and delayed nonzero-phase sines fail explicitly.
The exporter never approximates an unsupported model or overwrites a file.

`e.spice.import FILE` imports the narrower R/C/L and DC V/I subset as one undoable
transaction into an empty electrical graph. First line is a title; subsequent
records are `Rname N+ N- value`, `Cname ... value [IC=value]`, `Lname ... value
[IC=value]`, or `Vname/Iname N+ N- [DC] value`. `*` comments and a final `.end` are
supported. Ground is node `0`; node names are case-insensitive. Values accept
SI scientific notation or exact suffixes `meg,k,m,u,n,p,f` (case-insensitive;
`M` means milli, not mega). Other directives/devices fail and roll back. There
are no includes, executable commands or external model resolution. Limits are
128 KiB, 511 characters per line, 512 devices and 1024 nets.

Dense LU remains the baseline after measurement: a 500-node resistor network
solves in approximately 2.6 ms on the development arm64 host; acceptance motor
circuits are much smaller. No sparse dependency/backend was added. Very badly
scaled systems can fail strict absolute residual/pivot criteria; errors are
reported rather than accepting an unconverged result. A directly imposed 1 V
Shockley junction with Is=1e-12 demands tens of kiloamps; it is not the bounded
resistor-fed diode benchmark. Diode-network benchmarks include series resistance.

Initial transient history uses declared C voltage/L current, with other algebraic
values initially zero until the first accepted solve. The initial experiment
sample is therefore a reset snapshot, not a claimed DC operating point. Sampled
waveforms can alias PWM: use sufficiently small coupling dt and sample stride 1
for pulse shape inspection. Integrated energy/charge and the edge event log are
available independently of the result sampling rate. Thermal state is created only for explicitly defined thermal nodes/couplings; see THERMAL.md.

## Phase 11 numerical backend

The Device Model API remains unchanged. MNA assembly can now target CSR and
restarted GMRES/ILU(0) with structural row matching and row/column equilibration.
Dense pivoted LU remains the small-system baseline; automatic selection uses 512
unknowns. Physical Newton residuals remain authoritative after the scaled linear
solve. Potential-reference connectivity and a reported binary64 backward-error
floor improve failure/convergence diagnosis. See [SOLVER_MATURITY.md](SOLVER_MATURITY.md)
for equations, limits and the expanded ngspice development-only comparisons.
