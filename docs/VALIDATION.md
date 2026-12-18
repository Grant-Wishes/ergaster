# Validation record

This page began as the Phase 3 validation baseline and grew one section per phase.
Executable counts, formats and timings in each section are those of its phase.
The current Makefile lists 117 test and benchmark executables: 92 in `CORE_TESTS`
(five of them `bench_` programs), 13 in `FAULT_TESTS` and 12 in `APP_TESTS`. About
ten more test executables have their own rules.

The Phase 3 baseline was recorded on the repository's aarch64 Linux host with GCC, C17, double precision,
release `-O2`, no fast-math. These are regression results for the implemented
bounded model, not certification of a general-purpose engineering solver.
Tests abort on failed assertions; printed measurements alone are not a pass.

## Numerical cases

| Case | Setup / expected value | Observed release result |
|---|---|---|
| Free fall | 1 kg, g=9.80665 m/s², dt=1 ms, 1 s | position error 0.004903325 m; velocity error 1.49e-13 m/s |
| Box/cylinder/sphere inertia | CAD boundary/sweep moments vs analytic expressions | maximum relative error 4.63e-16 |
| Static friction | 2 N tangential load, static limit 4.903325 N | displacement 3.51e-21 m after 1 s |
| Sliding block | mu=0.4, initial 2 m/s, 0.2 s | expected and observed 1.215468 m/s; subsequently stops |
| Sphere collision | equal masses, opposite 1 m/s, e=0 and e=1 | final 0/0 and -1/+1 m/s; momentum error zero |
| Pendulum | 1 m, initial 0.05 rad, small rotational inertia | period 2.007 s vs 2.00640929 s point-mass theory |
| Free torque | 1 N·m, I=1/6 kg·m², 1 s | 6 rad/s, error below 1e-10 rad/s |
| Revolute actuator/limit | 0.1 N·m, upper limit 0.5 rad | 0.5 rad; zero anchor separation |
| Prismatic | axis X, transverse impulse and gravity | transverse displacement below 1e-8 m; X travel 0.5 m |
| Resting box | dt=1 ms, 48 iterations, 3 s | four contacts; vertical speed 1.09e-19 m/s |
| Five-box stack | 3 s, 48 iterations | 20 contacts; max penetration 9.99998e-6 m; top speed 1.30e-13 m/s |
| Shallow contact | box initially tilted 0.01 rad | settles; penetration 1e-5 m; vertical speed zero |

Semi-implicit Euler's free-fall position error is the expected
`g * dt * duration / 2`; it is not hidden by an oversized test tolerance.
The pendulum period includes a finite-body correction and timestep error. Joint
anchor error is now measured after integration, not one step before the sample.
Energy change includes dissipation, actuator work and Baumgarte stabilization;
it is not interpreted as pure numerical drift in driven/contact cases.

`test_contact_stability` additionally checks restitution=1 below the 0.05 m/s
threshold, sphere/plane resting contact, box jitter over a 0.5 s window, contact
lifetime, maximum vertical speed, penetration and energy change. Threshold
regressions cannot pass merely because the default restitution is zero.

## Integrated mechanisms and reproducibility

`examples/motorized-arm.labscript` creates CAD base/arm/ground, material, automatic
mass/inertia, generated collision bounds, revolute limit and torque actuator.
After a 2 s run, changing arm length from 300 to 400 mm changes mass, inertia,
collider size and final angle (-0.7 to about 0.64023 rad). The old result remains
unchanged. A semantic construction-plane anchor follows a 10 mm plane edit;
deleting that plane makes simulation creation return REFERENCE_MISSING.

`examples/two-wheel-assembly.labscript` uses a parametric chassis, two revolved
wheels, two driven revolute joints and ground friction. At 2 s: three contacts,
maximum anchor error 2.823e-7 m, penetration 1.021e-5 m, chassis travel 6.94 mm.
This validates a linked rolling/contact assembly, not a calibrated tire model.

Reset repeats body state bit-for-bit. Recorded events replay with exact equality
of every channel/sample on this architecture. Simulation stepping adds no undo
entries. Completed runtimes reject further steps/events/reset. CAD edits produce
distinct revisions and immutable A/B results. Storage round-trip preserves every
binary64 sample exactly and refuses run/CSV overwrite.

## Coverage and failure paths

The Phase 3 suite had 18 executables: core, parameters, CAD model, sketch, constraints,
profiles, CAD geometry, CAD parts, CAD failures, geometry/UI, core failures,
materials, mechanics, experiments, mechanics failures, mechanics assemblies,
broadphase, and contact stability. Existing Phase 1/2 cases remain active.

New coverage includes all five joint types, limits, four actuator modes, local
point force, kinematic target, all 32 ordered centered/offset finite primitive
pair cases, independent broadphase insert/remove/reuse/update/query and ten
128-proxy comparisons with brute-force overlap results. Material tests cover
transforms, far translations, round-trip and render-quality-independent
mass. Fault tests cover graph edits, mass evaluation, simulation allocation,
broadphase/contact buffers, experiment creation/sampling and result publication.

The mechanics failure suite exercises 153 allocation/storage failures, 512
mechanics-manifest mutations (489 rejected), 256 result-metadata mutations (237
rejected), binary NaN rejection and obsolete-format rejection. Accepted mutated
inputs still pass model validation. Existing suites retain 64 core and 102 CAD
allocation-failure sites, their mutation corpora, and 1000 expression mutations.

Native Sokol/X11/OpenGL acceptance under contained Xvfb checks real application
input paths and rendered framebuffer: Foundation 31, CAD 46, mechanics 58 checks.
The mechanics path runs, stores, changes CAD, reruns, compares and reloads the
actual application. There are no mock screenshots or alternate demo apps.

## Performance baseline

`make benchmark-mechanics`, 1 ms timestep, 16 iterations for body cases,
300 measured steps; wheeled example uses its own 32-iteration settings and 2000
steps. Scene construction is outside the timer. Timings include instrumentation
clock reads and are host-specific; no real-time guarantee is implied.

| Dynamic bodies / case | Steps/s | Broad ms/step | Narrow ms/step | Solver ms/step | Final contacts | Instance bytes |
|---|---:|---:|---:|---:|---:|---:|
| 100 separated | 30383.5 | 0.0144 | 0.0118 | 0.0001 | 0 | 2137504 |
| 500 separated | 5606.5 | 0.0895 | 0.0550 | 0.0001 | 0 | 12012576 |
| 100 stacked | 1575.5 | 0.0155 | 0.0166 | 0.5947 | 400 | 2137504 |
| 500 stacked | 215.7 | 0.1299 | 0.4905 | 3.9776 | 2000 | 12012576 |
| 3, jointed wheels | 36324.2 | 0.0006 | 0.0005 | 0.0259 | 3 | 98944 |

Peak process RSS in this run was 5976 KiB. Instance bytes include reserved
capacities, which can exceed resident pages actually touched. Pair capacity is
quadratic in the configured body count; this bounds memory and prevents timestep
allocation but is a scale limitation. SAP is efficient for coherent motion and
sparse scenes; dense scenes primarily cost constraint iterations. The same
suite under ASan/UBSan is much slower and is not the performance baseline.

## Completed build gates

Release and debug builds passed all 18 Phase 3 executables. The full ASan+UBSan CPU suite
and the additional contact-stability executable pass without suppressions.
Focused sanitizer checks after the static-body velocity correction cover
contacts, experiments, allocation/storage failure, both assemblies, integrated
UI and native mechanics acceptance. Saved nonzero initial velocities on a STATIC
body produce zero runtime/contact velocity. Native mechanics ASan+UBSan acceptance
passes all 58 checks. Vendor integrity verification also passes.

## Phase 4 electrical and coupled validation

The Phase 3 cases above remain regression gates. Phase 4 adds five test
executables (`test_electrical`, `test_controller`, `test_motor`,
`test_multiphysics`, `test_electrical_failures`), bringing `make test` to 23
executables. Tests check numeric bounds/invariants, not merely printed output.

| Case | Observed release result |
|---|---|
| RC, BE / trapezoidal / BDF2 | endpoint voltage errors 8.50e-5 / 7.33e-6 / 2.22e-5 V |
| RL, BE / trapezoidal / BDF2 | current errors 8.42e-6 / 7.48e-7 / 2.23e-6 A |
| RLC, BE / trapezoidal / BDF2 | voltage errors 1.12e-4 / 1.92e-5 / 5.70e-5 V |
| Diode, 1 V through 1 kohm | 0.516890253 V, 0.483109773 mA, six Newton iterations |
| Diode, 100 V through 1 kohm | 0.654570309 V, 99.3454297 mA, eight iterations |
| Battery 12 V, 1 ohm internal, 5 ohm load | DC terminal voltage 10 V; ideal model 12 V |
| SOC, 2 C example capacity, 0.1 s | SOC 0.901239039; terminal 9.75321951 V |
| Ideal bridge, duty 0.5, 12 V, 3 ohm load | 6 V output; sum of device absorbed powers zero within 1e-12 W |
| PWM 1 kHz, 25% duty | ten measured 250 microsecond pulses in 10 ms; exact reset replay |
| ADC 12 bits, 0..3.3 V, input 1.65 V | 1.65040293 V (within one LSB) |
| Locked rotor, V=12 R=2 L=0.01 | 5.99999975 A vs 6 A at 0.1 s |
| Motor startup, J=0.01 Kt=Ke=0.1 | 5.57967702 vs 5.57931743 rad/s at 0.1 s |
| No load, 20 s | 119.994681 vs 120 rad/s |
| Constant load 0.2 Nm, 20 s | 79.9964496 vs 80 rad/s; 2.00017803 vs 2 A |
| Startup electrical energy residual | 0.000418763093 J |
| Startup partitioned coupling work residual | 0.000953466232 J |
| Encoder/ADC/PI, real switched PWM, target 60 rad/s | 60.0091271 final, 79.4074325 peak at 10 s |
| Coupled arm, position target 0.3 rad | 0.330375265 rad at 3 s under gravity |
| CAD arm length 0.3 -> 0.4 m | mass 0.18 -> 0.24 kg; increased inertia; changed current; old run immutable |
| Battery voltage/resistance edit | sampled bus RMS 11.9402467 -> 8.95533471 V |
| Two-wheel rover, 1 s | chassis x -0.317199 m; wheel speeds 6.70443 / 6.79474 rad/s |
| Rover final contact / joint error | penetration 4.98e-6 m; anchor error 2.00e-8 m |

The speed controller has visible startup overshoot; the test bounds it below
100 rad/s. It is an example PI tuning, not an optimized control design. Negative
rover X is forward for this wheel-axis construction. All quantities use SI.
Time-series sampling can alias PWM; edge timing is checked from the event log.

Failure coverage includes 328 injected allocations across definition commands,
MNA/simulation/controller/event workspaces, result growth and v4 loading; 512 v4
manifest mutations (490 rejected), 1000 controller source mutations (933
rejected), and 256 SPICE mutations (163 rejected). Accepted mutated input must
still validate. Singular/floating systems, minimum-step exhaustion, unsupported
models, malformed records, invalid bytecode and reference failures are explicit.
AND/OR truth tables include all 32 combinations of 0/1/X/Z inputs. Old document
obsolete versions are safely rejected; current project round-trips preserve definitions.

### Independent ngspice oracle

`tools/validation/ngspice_compare.py` uses optional pinned ngspice 42, outside
production. Thirty-two seeded resistor networks match within 4.26e-11 V.
Endpoint differences: RC 3.45e-6 V, RL 3.61e-6 V, RLC 1.20e-4 V,
diode 1.68e-7 V, PWM RC 6.90e-6 V. DC tolerance is 1e-7 relative to
max(1,abs(reference)); diode permits 1 microvolt to account for differing
thermal-voltage constants/model implementations. Transient tolerance is 3e-4
relative to max(1,abs(reference)). Both solvers must converge. Output precision
is explicitly increased; no nonconverged case is reported as a pass.

### Performance decision

Representative release measurements on this aarch64 host: 100-node linear DC
about 0.12 ms; 500-node linear DC about 2.6 ms (about 4.57 MB circuit workspace);
50-node resistor-fed diode chain about 0.08 ms, seven Newton iterations.
A 1 kHz PWM RC transient advances approximately 600,000 accepted electrical
steps/s. A switched controlled arm runs about 52,000 mechanical steps/s and
336,000 electrical steps/s; the two-motor contact rover about 18,000 mechanical
and 190,000 electrical steps/s. These are short local baselines, not performance
claims for arbitrary circuits or machines. Peak benchmark process RSS is about
8 MiB. Dense LU stays: acceptance circuits are small, and the measured 500-node
case is comfortably fast. Definition construction (about 1.44 s at 500 nodes)
still costs more than solving due to whole-definition validation/snapshots.

Native input acceptance adds 107 electrical/coupled checks plus two GPU
framebuffer checks. It exercises actual WIRE/CODE, device connections/edits,
symbol motion, controller compilation, v4 reload, simulation, CAD rerun,
immutable experiment storage and cross-domain plots without screenshots.

## Phase 8 thermal validation

`test_thermal` checks analytic constant heating, exponential cooling, two-node
conduction, steady equilibrium, ideal/fixed/insulated connections, invalid states,
derived geometry capacity, stable IDs/history and deterministic v5 persistence.
Observed Linux release errors: constant heat ramp 4.55e-12 K; backward-Euler
cooling 8.1863e-4 K (1 ms step, 1 s); two-node decay 1.1111e-3 K (1 ms, 1 s);
steady source/convection 0 K. These temporal errors are discretization error,
separate from the PCG residual in watts.

`test_thermal_coupling` checks resistor equilibrium with linear R(T), final partial
thermal ticks, channel storage, immutable design comparisons, free/locked motor
heating, battery heat, hot resistance/current consistency and deterministic reset.
Heated resistor equilibrium error is 2.5881e-5 K after 25.03 s; thermal energy
residual -7.67e-13 J. At 2 s, the same motor supply yields free winding 301.640739 K
versus locked 328.377242 K. Hot locked current is 2.47774134 A, matching its
resistance/back-EMF circuit. These are synthetic test parameters, not motor ratings.

`test_thermal_failures` exhausts 527 failed allocations across definitions,
transactions, derived geometry, solver/coupling buffers, results and v5 loading.
It also checks forced nonconvergence and nonfinite/negative-temperature rejection
without altering accepted thermal state. Of 512 thermal-record byte mutations,
475 reject; accepted variants must still satisfy all project invariants.

The public API controlled-arm example compares G=0.2 to 1 W/K over 4 s: winding
peak 309.755171 K versus 296.565630 K; final angle 0.317582 versus 0.315359 rad
for target 0.3 rad. Maximum thermal balance magnitude <4.6e-11 J. The first run
remains immutable through draft editing, publish, undo and redo. The native
thermal acceptance adds 21 checks including real fields, units, themes,
colormapping/legend, live runtime, cross-domain plots and reload. Solver equality
is same-host deterministic; future macOS comparisons use tolerances, not bit
identity. New thermal code has not been native-tested on macOS.

`make bench-thermal` is a modest scale baseline, not a hardware comparison. The
Linux release run measured 2000 network steps at 100 nodes in 14.15 ms (24,288
runtime bytes) and 500 nodes in 35.63 ms (120,288 bytes). Coupled arm: 8000
mechanical steps / 4 simulated seconds in 0.1605 wall seconds, with 80 thermal
solves taking 13 µs total. Peak process RSS 4272 KiB. Timing varies with machine
load. The matrix-free thermal solve needs no dense/sparse library and no per-step
allocations. Capacity/lookup validation outside the hot loop is not a claim of
constant-time project editing.

Finalization failure coverage also forces a last-partial-interval cooling solve
to fail: the run seals with failure status and remains immutable. A socket
regression discovered during final testing is covered deterministically: closing
an older reader cannot roll back a newer connection's transaction; competing
transaction calls conflict, and owner disconnect rolls back. The test waits for
observable rollback with a deadline rather than assuming a 30 ms scheduler delay.

## Phase 9 structural validation

`test_structural` exercises independent T4 patch mathematics; swept meshes with
holes, periodic/partial and axis-touching revolutions, patterns/mirrors and
negative extrusion; affine tension, pressure integrals, gravity reactions,
nonzero prescribed displacement, singular/reference failure, cache reuse and
CAD invalidation, immutable/checksummed storage, current-format round-trip,
thermal snapshots, convergence, L-bracket design changes and modal refinement.
Material constants below are synthetic validation inputs, not certified presets.

| Case | Observed Linux release error |
|---|---:|
| Single T4 constant-strain patch | 3.47e-18 strain |
| Assembled axial bar displacement | 7.81e-18 m |
| Axial force equilibrium | 7.22e-11 relative diagnostic |
| Gravity support reaction | 9.42e-12 N |
| Free thermal expansion | 3.01e-14 m; residual von Mises <0.55 Pa |
| Axially constrained thermal stress | 2.65e-9 relative |
| Prescribed displacement | 1.18e-14 m; reaction work 8 J = 2U |
| L-bracket thermal expansion from Phase 8 snapshot | 1.87e-14 m; raw VM <0.79 Pa |

Cantilever: L=150 mm, section 10×15 mm, E=200 GPa, nu=0.3,
density=7800 kg/m³. Distributed end traction integrates to 1.5 N. The slender
Euler–Bernoulli displacement reference is 3 µm. It does not represent exact
3D elasticity at the clamp, and T4 bending stiffness dominates coarse results.

| T4 | DOFs | Mean end deflection (m) | Reference error |
|---:|---:|---:|---:|
| 1,632 | 1,350 | 1.68592732e-6 | 43.8024% |
| 13,056 | 8,505 | 2.47572186e-6 | 17.4759% |
| 102,912 | 58,956 | 2.84065329e-6 | 5.31156% |

First weak-axis modal frequency: reference 363.551080 Hz. With lumped mass,
1,350 DOFs gives 531.470516 Hz (46.1887% error), and 8,505 DOFs gives
416.870296 Hz (14.6662%). This demonstrates a refinement trend, not a claim that
coarse T4 modal frequencies are engineering-converged. Eigen residual threshold
is 1e-6; all inner solves must independently converge. Frequencies and raw mode
vectors are stored separately from physical displacement.

The practical L-bracket uses a continuous six-vertex profile. Thickness 8→6 mm
changes mass 0.08736→0.06552 kg and maximum displacement
4.4830126e-7→9.4219991e-7 m under the same 1 N load. A remains immutable.
The public Engineering API loop uses three rectangular-bracket candidates,
15→14→13 mm, reducing mass 13.3333%. The accepted candidate's finer-mesh maximum
displacement is 3.42189799e-6 m, below the stated 6 µm bound. It tests inspect,
draft edit, remesh, solve, raw probe, comparison, publish, undo/redo and save;
it does not claim globally optimal design or converged peak stress.

`test_structural_failures` exhausts 240 failed allocations across commands,
mesher, sparse matrix, static/modal solver, snapshot and v6/result loading.
256 manifest mutations reject 192 invalid inputs; accepted variants validate.
128 binary/header/checksum mutations all reject. Additional cases force
nonconvergence, invalid material, size limits and reference failure. Failed
operations leave the prior definition/results intact.

At Phase 9, `tools/validate.py` ran the full 34-executable C suite in release,
debug and combined ASan/UBSan configurations; six Python protocol/provider/golden
and thermal/structural agent suites; and seven real native workflows, including
21 structural input/framebuffer checks. Release native checks cover Dark/Light.
Per-stage logs and durations are recorded under ignored `build/phase9-final-*`.
No native Mac validation is implied. Future compiler/OS comparisons should use
1e-6 relative + 1e-11 m for displacement, 1e-5 relative + 2 Pa for stress,
and 1e-4 relative for frequencies on the same generated mesh; do not require
bit-identical floating point. The binary format uses explicit little-endian
integer/binary64 fields independently of C padding.

Final Phase 9 Linux gates: release/debug and ASan+UBSan passed all 34 C executables,
six Python suites and seven native workflows; no sanitizer suppression or leak
check disablement. The final structural native path passes 21 checks including
explicit-newton input/undo. Benchmark total time: 0.04565 s (1,350 DOFs),
0.79957 s (8,505), 12.90646 s (58,956 / 102,912 T4); final true relative residual
8.07e-10, 3,807 Jacobi-PCG iterations, peak RSS 56,856 KiB. The baseline retains
Jacobi; IC(0) is deferred with these measured iteration costs documented.

## Phase 10 fluid validation

Network tests cover laminar pipe, series/parallel cycles, minor loss, partial and
closed valves, hydrostatic balance, Haaland reference, pump-curve intersection,
tank drain, heat transport, singular datum and persistence. Relative errors:
laminar flow 0; pump 2.22e-16; tank drain 2.90e-7. The heated stream gains
1.01859164 K as Q/(mass_flow cp), with energy residual -2.82e-8 J.

CFD: Couette maximum errors 7.23e-12/5.33e-15 m/s (8²/16²); Poiseuille
0.001953125/0.00048828125 m/s. Re100 Ghia cavity selected centerline L2 falls
0.02870656→0.0144679352 at 16²→32²; fine maximum error 0.0226667471 m/s and
vortex (0.609375,0.75) versus reference (0.6172,0.7344). Pure thermal diffusion
max error falls 0.0960292→0.0239046 K at 8²→16². Heated channel predicts
0.399999998 K outlet rise against 0.4 K; imbalance 6.04e-15 kg/s and thermal
residual -2.35e-10 J. These are discretization validations within their stated
laminar scope. CAD obstacle tests check classification, positive drag,
continuity and cache invalidation after a parameter edit.

Same-definition reruns, slip velocity preservation, CFL rejection, frozen-result
round trips, solid-wall equal/opposite energy, cooling-loop result reload/reset,
allocation exhaustion and malformed manifests/field files are separate checks.
`tests/test_fluid_agent.py` records a public-protocol three-candidate cooling
tradeoff with immutable A/B/C results, draft commit, undo/redo and CFD remesh.
The ten-second motor temperature difference is small (~0.00335 K); it is not
reported as a large cooling improvement. Full matrix evidence is in the Phase10
report and ignored `build/phase10-validation.json`.

## Phase 11 numerical fidelity

At Phase 11 the complete Linux matrix, `tools/validate.py`, ran 50 C regression
executables, nine public protocol/provider/domain Python workflows, native eight-
workspace acceptance (Dark/Light release, Dark debug and ASan/UBSan), vendor and
platform isolation checks, and all record/shader generators. Numerical tests use
production core APIs. No Mac-native claim is made.

New suites cover the verification kernel and isolated study execution; T10 patch,
loads, refinement and modal residuals; T4/T10 spatial heat and spatial thermal
strain; general CSR GMRES/ILU and MNA comparisons; mechanics timestep sensitivity;
3D MAC flow/heat and limited scalar transport; strong exchange and replay; and
allocation rollback. `tests/fixtures/numerics/phase11-reference.json` is the compact
scientific archive. Equations, units, tolerances and solver versions accompany
measured values; full test sources define each synthetic case.

The external ngspice 42 development oracle now checks 85 circuits/time samples,
including 520-node sparse DC, diode networks, a 10,000:1 RC timescale separation,
RLC and switched pulses under BE/trapezoidal/BDF2. Max sampled discrepancy across
the expanded cases is 2.780e-4 V; error/RMS and exact solver settings are retained
in `build/ngspice-comparison/` and summarized in the Phase 11 report. It is neither
a production dependency nor a blanket validation of unsupported devices.

The API v2 request/error corpus is retained. New thermal-FEM and verification
registries have separate frozen schema digests; additive numerical settings update
the relevant existing digest after version review. At Phase 11 the Engineering API
version was 1; the Phase 13 compatibility reset set API v2 and project format 9.
Today the API is v2 and the format is LAB 20 (LAB 21 with dynamics or phase-change
records); see [PROJECT_FORMAT.md](PROJECT_FORMAT.md).
Historical migration checks are replaced by
unsupported-version rejection and populated current CAD/physics golden fixtures.

New failure tests cover 492 single allocation failures, including checkpointing,
mesh/field assembly, GMRES, evidence and result loading. Binary mutation tests add
128 corrupt evidence files, 128 thermal fields and 128 3D CFD fields, plus truncation,
wrong references/versions and existing T10/manifest mutations. Failed operations
must preserve accepted project/runtime state or return no published result.

## Phase 12 backend equivalence

GPU_VALIDATION.md defines CPU/CUDA field tolerances and canonical workloads.
Original analytic assertions remain unchanged, including the refined T10
cantilever and modal benchmarks. Native device memory checking supplements,
rather than replaces, CPU ASan/UBSan. Performance measurements include setup,
transfers and result refresh and record the CPU IC(0)/CUDA Jacobi distinction.
See the Phase 12 report for measured status and limits of the validated GPU.

## Advanced structural validation

Current suites add `test_plasticity`, `test_nonlinear`, `test_radiation`, and
`test_nonlinear_failures`. Their analytic targets include radial-return consistency,
consistent tangent finite differences, uniaxial loading/unloading, total-Lagrangian
objectivity/axial stretch/elastica, contact closure/separation, and radiation ODE
refinement. The nonlinear suite compares separate mesh and increment resolutions.
The API workflow exercises geometry candidates, load-step evidence, hot yield and
unloading. Its separate bounded sessions exercise plastic-zone mesh and Newton
tolerance refinement; unresolved mesh warnings keep candidates provisional.
Native structural acceptance covers nonlinear controls and result maps.
Compact Phase 14 reference equations, values and tolerances are in
`tests/fixtures/numerics/phase14-reference.json`.
No older project/result migration is tested; unsupported versions are rejected.
Detailed measured results and limits are in PHASE14_ADVANCED_STRUCTURAL_PHYSICS_REPORT.md.

## Advanced fluid validation

Current tests add `test_sst`, `test_compressible`, `test_fluid_transfer`,
`test_fluid_transfer_fault`, and CUDA `test_sst_cuda`. Quantitative SST coverage
is wall-resolved plane-channel flow near Re_tau 178–180, including three-grid
refinement and a constant-temperature-difference heat-transfer reference.
Compressible references cover smooth subsonic ideal-gas Euler waves and a
characteristic-boundary uniform duct. Separate checks conserve mapped force,
moment and heat into T4/T10; these are one-way interfaces, not spatial CHT.
The current API workflows are `test_advanced_fluid_agent.py` and
`test_fluid_transfer_agent.py`. Long reference commands are in DEVELOPMENT.md.

Release/debug measurements use GCC 13.3; the final complete CPU sanitizer matrix
uses Clang 18.1.3 with matching compiler-rt, ASan, UBSan and explicit
stack-use-after-return detection. GCC sanitizer C successes and long Agent
timeouts remain documented; no suppression was introduced. CUDA device checks
remain separate. Exact errors, timings, toolchain provenance and unsupported
regimes are recorded in
[the Phase15 report](PHASE15_ADVANCED_FLUID_PHYSICS_REPORT.md).

## Standard benchmarks

Published benchmarks are run through the Engineering API by the scripts in `tools/validation/`. Method, sources, convergence
columns, the comparison with commercial codes and the levels that need a larger host are in
[NAFEMS_BENCHMARKS.md](NAFEMS_BENCHMARKS.md). Current results (Mac M4, December 2026):

| Case | Script | Result |
|---|---|---|
| NAFEMS LE1, elliptic membrane | `nafems_le.py` | σyy at D 92.90 MPa vs 92.7 (+0.21 %), Delaunay-graded mesh, 48,390 DOFs |
| NAFEMS LE10, thick plate under pressure | `nafems_le.py` | σyy at D −5.421 and −5.501 MPa vs −5.38 on two graded meshes (56,880 and 77,622 DOFs, 0.76 % and 2.25 %). Uniform mesh at 294,219 DOFs gives −5.881 MPa (9.31 %). No demonstrated convergence |
| NAFEMS T4, 2D heat transfer with convection | `nafems_t4.py` | 18.255 °C vs 18.25 °C at E (+0.005 K) |
| NAFEMS FV32, tapered membrane | `nafems_fv32.py` | first six frequencies within 0.04 %, 149,769 DOFs |
| Lamé thick cylinder (exact) | `lame_cylinder.py` | σθ +0.68 % at the bore, −0.28 % at mid-wall (0.01 m); outer corner −3.2 %, first order |
| Kirsch plate with a hole | `kirsch_hole.py` | K_t 2.995 vs 3.008 (−0.42 %), plane stress, graded at the hole |
| Lid-driven cavity, Re 400 and 1000 (Ghia et al.) | `ghia_cavity.py` | 128²: centreline rms 0.0016 and 0.0040 (max 0.0043 and 0.0103) of the lid speed; vortex within 0.0006 and 0.0035, ψ min −0.37 % and −0.34 % |

The older uniform LE10 run (3 Dec 2026, 228,837 DOFs, 9.0 %) used an earlier mesh. The current 0.25 m run is in the table above. The uniform LE1 run used 380,457 DOFs for +2.5 %.
