# Experiments and result storage

A recording owns an independent simulation snapshot. Completed or failed runs
are immutable. Recording again allocates a different experiment. Editing the
project cannot change completed samples. The native UI records runs, stores them
with Finish/Store, loads saved history and compares channels in ANALYZE.

Storage is below `<project>/runs/000001/` (monotonic, project-local experiment
IDs, a separate namespace from editable record IDs):

- `definition.lab/manifest`: exact frozen project, including initial conditions.
- `metadata`: inspectable ID, editing revision, FNV-1a64 canonical manifest
  identity, simulation/mechanics/solver/interaction versions, actual solver
  settings, completion/failure status, sample/channel counts and channel list.
- `events.txt`: `LAB_EVENTS 2`, then step, event kind, target ID, value XYZ,
  point XYZ, scalar. Step indices identify ordering before the next integration.
- `series.bin`: bytes `LABTS001`, little-endian uint64 channel count, uint64
  sample count, then sample-major little-endian IEEE754 binary64 values.

Channel zero is time in seconds. Channel descriptors bind quantities to stable
body/joint IDs and units. Requested default channels include position,
quaternion, linear/angular velocity, body/system kinetic energy, gravitational
potential, joint coordinate/velocity, effort, reaction force/torque and numerical
diagnostics, total energy change, summed normal contact impulse and summed
friction impulse magnitudes. Recording stride controls sampling independently of mechanics dt.
The final state is sampled even when it is not on a stride boundary.

A private run directory is written and files synced before publication. An
exclusive publication lock and existence check prohibit replacing an existing
run. Failed writes can leave an ignored private directory for diagnosis; they
do not expose a partial run under a public run ID. If the final directory sync
fails after publication, the API reports the I/O error but retains the assigned
ID so retry cannot duplicate the published run. Private staging names are unique
and a failed write does not prevent a fresh retry. The definition hash is
an identity aid, not a cryptographic authentication guarantee.

Current metadata begins with `LAB_EXPERIMENT 6`, then ID, REVISION,
DEFINITION_FNV1A64, MODELS, SOLVER, ELECTRICAL, THERMAL, NUMERICS, STATUS,
SAMPLES and CHANNELS, followed by `CHANNEL source kind name unit` per column.
MODELS identifies document 9 and current solver/model versions. STATUS is a
LabCode (0 complete). Older metadata versions are unsupported.
Series reads bound allocation, require matching counts/file size, finite values
and increasing sample times. CSV export is explicit and refuses overwrite.

Comparison reports min/max/final/absolute peak/RMS for each channel and final
absolute/percent and RMS differences. Percent is undefined for a zero baseline.
Statistics are sample-weighted, not time-weighted. Different sample grids are
compared by summaries; there is no implicit interpolation. UI comparisons match
quantity, source and units. Results have a 16-million-value memory bound; the UI
holds at most 32 completed runs. Streaming storage is a future extension.

The loader enforces exact record arity, known units, bounded identifiers, supported
versions and regular non-symlink files. Limits are 40,000 channels, one million
samples and 16 million values. Binary64 assumptions are checked explicitly.
Tests replay a recorded runtime event stream against the same frozen definition
and require exact equality of every measurement sample. There is not yet a UI
command that reconstructs a replay from files; the stored snapshot and event log
are the documented inputs for that future convenience operation.

## Mixed-domain results

Current metadata records the independent model versions, electrical settings
and coupling timestep. Only metadata version 6 is supported.

Mixed instances append net voltage, device voltage/current/power/heat/SOC,
back-EMF, torque, charge and energy integrals; pin outputs/samples/levels;
controller ticks/instructions/time/warnings; sensors; and electrical/coupling
diagnostics. Names, stable source IDs and SI units accompany each channel.
`mixed-events.txt` begins `LAB_MIXED_EVENTS 1` and records simulation time,
sequence, stable target, event kind and value. `events.txt` version 2 includes
externally requested digital inputs. Completed runs remain immutable.


Mixed event rows are `time sequence target kind value`. Kinds are 0 signal,
1 controller tick, 2 PWM edge, 3 output command, 4 ADC sample. External runtime
`events.txt` rows remain `step type target vx vy vz px py pz scalar`; type 9 is
a digital input action, with the target signal and scalar logic state. Logs and
the frozen controller program/settings contain reproducibility inputs; loading
a completed run reads immutable series, not executable user code.

Electrical channel kinds: 40..49 diagnostic globals, 100 net voltage,
110..121 device voltage/current/power/heat/SOC/back-EMF/torque/electrical energy/
heat energy/conversion energy/stored energy/charge, 130..132 pin output/ADC/level,
140..143 controller ticks/instructions/time/warnings, 150 sensor value.
A second independently scaled native plot permits current versus angle/speed
inspection without mixing amperes and radians on an unlabelled common axis.

Agent sessions create the same experiments through Engineering API, with bounded
cooperative scheduling. `experiment.measure/compare` report statistics of stored
samples, not guaranteed extrema between samples. Model warning bits accompany
run inspection. `experiment.store` requires save permission and publishes only
under the host's selected project directory. The activity of an agent in the Assistant chapter can retain
completed immutable runs in ANALYZE; reference ownership prevents freeing a run
while either view still uses it. Agent tool calls do not change solver equations.

## Thermal results

The THERMAL record stores requested/effective interval, tolerance and iteration
limit. NUMERICS stores current integration and strong-coupling controls.
The current LABTS001 payload uses little-endian uint64 dimensions and binary64 samples.

Kinds 200–209: thermal time, stored/source/environment energy, energy residual,
maximum temperature, warnings, accepted thermal steps, pending heat, algebraic
residual. Kinds 210–217 per thermal node: temperature K, generated/conducted/
environment power W, stored energy J, peak K, first threshold time s (-1 means
not reached), capacity J/K. Kind 230 is oriented finite/insulated connection heat
flow W. Ideal contact flows are nonunique and excluded. Finalization synchronizes
thermal state to final simulation time before sealing; no completed run is edited.

## Fluid experiments and field snapshots

Network runs add signed flow, pressure, temperature, volume/level, Reynolds,
pump power and energy channels without changing existing channel identities.
Fluid runs record metadata v4 and three independent fluid version words; prior
experiment metadata remains loadable. CFD studies own immutable portable field
snapshots and bounded diagnostic history rather than bloating time-series or
project manifests. Details and limits are in PROJECT_FORMAT.md and CFD.md.

## Phase 11 numerical evidence

Current runs write metadata 5, retaining readers 1–4 and unchanged portable
LABTS001 samples. NUMERICS records integration/substeps/angular limit and strong
coupling mode/iteration bound/Aitken/tolerance/relaxation. Channels 400–407 expose
actual mechanical substeps, smooth integration eligibility, contact velocity
residual, friction impulse increment, coupling trials/residual/relaxation/status.
These are runtime results and never create persistent edit history.

Verification definitions freeze a project and generate a separate immutable
NumericalEvidence result (container `LABVER04`; LABVER01 when introduced). Refinements do not overwrite original runs.
Comparison explicitly identifies known numerical-setting changes separately from
engineering design changes and exposes unequal qualification. Raw sampled results,
warning flags and model versions remain available even when a metric has not met
its refinement criterion. Spatial heat fields use LABHTF03; FEM publication format 4 / CFD format 3
carry quadratic/3D data with explicit portable encoding.
