# Phase 16 — macOS product integration

Validation date: 15 October 2026. Status: **COMPLETE — READY FOR USER HANDS-ON
PRODUCT REVIEW**. The complete current application works coherently on native
Apple Silicon CPU with the Metal UI, within the model and product limits below.

## Host and baseline

The initial read-only audit confirmed the exact existing checkout
`<workspace>/laboratory-phase15`, clean `main`, at accepted commit
`40aa661fd9403a0623221e6d8f8674ae3d0871e4`. No duplicate checkout or history rewrite.

| Item | Observed |
|---|---|
| Computer | Mac mini Mac16,10; Apple M4, 10 CPU cores (4 performance + 6 efficiency), 10 GPU cores |
| Memory | 17,179,869,184 bytes / 16 GiB |
| OS | macOS 27.0.1, build 26A434; Darwin 27; arm64 |
| Compiler | Apple Clang 21.0.0, clang-2100.3.34.2 |
| Graphics | Actual Apple M4 Metal renderer; Metal 4 available |
| Displays | Samsung S22F350 and S24D330, each 1920×1080 at 60 Hz, logical 1920×1080 |
| Native scale | 1×; app reported 1280×800 logical and framebuffer |
| Real Retina 2× | **NOT AVAILABLE**; no simulated scale presented as physical validation |

## Build, regression and portability

Clean native builds were performed with Apple's toolchain; release `-O2`, debug
`-O0 -g3`, and combined AddressSanitizer/UndefinedBehaviorSanitizer `-O1`.
The final full matrix is rerun after the last source fix, without reused
checkpoints. Modes run sequentially because tests share ignored output paths.

One earlier release native structural run failed its mesh-field edit assertion.
Twelve isolated repetitions passed unchanged (37 checks each). The other manual
app was closed and the entire clean matrix restarted, without checkpoint reuse.
The harness also receives desktop events; interference is possible but was not
proven as the cause. The failed run is retained locally rather than reported as
a pass. Final matrix results below refer only to the subsequent complete run.

**PASS: 90/90 final matrix gates**, all with the same current source/test/tool
fingerprint. Each mode runs 62 C executables and 13 public workflows; native
acceptance contributes 24 release and eight each debug/sanitized executions.
Eight static/vendor/generated-source gates also pass.

| Mode | C executables | Public workflows | Native acceptance runs | C build/test elapsed | All mode gates elapsed | Result |
|---|---:|---:|---:|---:|---:|---|
| release | 62 | 13 | 24 | 353.7 s | 464.6 s | PASS |
| debug | 62 | 13 | 8 | 1551.9 s | 1824.9 s | PASS |
| sanitize | 62 | 13 | 8 | 1805.8 s | 2110.2 s | PASS |

Release `Ergaster.app` and its `labctl` are Mach-O arm64. Runtime system-info
reports Sokol/Metal, Engineering API 2 and only LAB 11 read/write. Dynamic linkage
is exclusively Apple system libraries/frameworks, with no CUDA dependency.
Both ASan and UBSan pass without project sanitizer suppressions.

Validated source/test/tool SHA-256:
`2baf62abc5b590bb1015692404b7df8c7dd39aed9678071b8dd9d0e0de67777d`.
Durations include compilation and tests, not solver-only performance.

Reproduction uses the current source and public fixtures, in this order:

```sh
sh tools/validate_macos.sh
build/release/test_sst 128 150 0 reference
build/release/test_sst --refinement
python3 tools/validation/sst_profile_compare.py
python3 tests/test_advanced_fluid_agent.py build/release/labctl --full
```

Do not clean `build` while producing the CSV profiles. A restarted clean matrix
removed the first profile during an earlier concurrent long run. The three
scientific solves themselves passed, but the downstream profile reader correctly
failed on the missing file. The complete long sequence was then rerun to produce
one intact final evidence set; no missing-profile result is counted as PASS.

The single matrix now supports Linux and Darwin/arm64 and uses the actual
Cocoa/Metal harness on Mac. It includes 62 current C executables, 13 Python
public-interface/provider/golden workflows per mode, and eight native acceptance
families. Release runs Dark, Light and System; debug/sanitized native runs use
Dark. ASan stack-use-after-return detection and UBSan halt-on-error are enabled;
the runner also rejects sanitizer diagnostics even if a process exits zero.

A frame submission is not a pixel-readback claim: actual screenshots and native
interaction complement frame/canvas assertions. Historical tests sometimes print
old milestone names or “mock only”; only the actual Cocoa/Metal runs and manual
observations are counted as native UI evidence.

The portability guard, pinned vendor checks, shader/catalog generation checks
and runtime-path search cover the final code. No `/data`, `/home`, `/proc` or
Linux temporary path is compiled into production behavior. Objective-C remains
inside the existing platform layer. No core Cocoa/Metal imports, new GUI runtime,
Homebrew requirement, Rosetta, new physics or Metal compute implementation.

## Compute backend

CPU is available; explicit CPU works; AUTO resolves to CPU. Explicit CUDA returns
an unavailable diagnostic and preserves valid state. CPU builds do not invoke
nvcc or require CUDA headers/runtime libraries. The bundle links native system
frameworks for graphics. API/result compute metadata records CPU FP64 and zero
device allocations/transfers. Metal graphics and scientific CPU execution remain
separate. Native structural and fluid controls exercise CPU/CUDA/AUTO selection.

## Scientific cross-platform comparison

Engineering quantities are compared against the compact DGX references in
`tests/fixtures/numerics/phase11-reference.json`, `phase14-reference.json`, the
Phase 15 report and `tests/fixtures/portable/expected.json`. These archived scalar
references are evidence, not old project formats loaded by the application.
The cross-platform gates below supplement unchanged analytic/refinement gates.
They do not demand bit identity or loosen the original solver tolerances.
Printed values have finite precision: the J2 row uses its displayed precision;
the original material test still enforces the independent 1e-14 strain gate.

| Quantity | DGX / analytic reference | macOS CPU | Absolute delta | Relative delta | Allowed abs + rel×reference | Result |
|---|---:|---:|---:|---:|---:|---|
| T10 cantilever fine (m) | 3.00340009e-06 | 3.00340009e-06 | 0 | 0 | 1e-12 + 1e-06×ref | PASS |
| T10 first modal frequency (Hz) | 364.217379 | 364.21738 | 1e-06 | 2.75e-09 | 1e-05 + 1e-06×ref | PASS |
| Thermal spatial fine RMS error (K) | 0.010248707 | 0.0102487069 | 1e-10 | 9.76e-09 | 1e-09 + 1e-06×ref | PASS |
| Thermal timestep fine error (K) | 0.57586968 | 0.57586968 | 0 | 0 | 1e-07 + 1e-06×ref | PASS |
| Electrical DC 10V equal resistor divider (V) | 5 | 5 | 0 | 0 | 1e-12 + 0×ref | PASS |
| Laminar Ghia Re100 32 minmod RMS (m/s) | 0.00254444251 | 0.00254444251 | 0 | 0 | 1e-10 + 1e-06×ref | PASS |
| 3D square duct fine RMS (m/s) | 0.0014325892 | 0.00143258916 | 4e-11 | 2.79e-08 | 1e-10 + 1e-06×ref | PASS |
| Nonlinear refined cantilever tip (m) | 0.0410427848 | 0.0410427848 | 0 | 0 | 1e-09 + 1e-06×ref | PASS |
| J2 permanent strain, H=3GPa (printed precision) (1) | 0.008620689655 | 0.00862068966 | 4.83e-12 | 5.6e-10 | 5e-12 + 0×ref | PASS |
| Radiation 600K equilibrium absolute error (K) | 1.1475e-08 | 1.1475322e-08 | 3.22e-13 | 2.81e-05 | 1e-10 + 0×ref | PASS |
| SST channel 128 bulk (m/s) | 15.9902197 | 15.9902197 | 0 | 0 | 1e-06 + 1e-06×ref | PASS |
| SST channel 192 bulk (m/s) | 15.8469202 | 15.8469202 | 0 | 0 | 1e-06 + 1e-06×ref | PASS |
| SST channel 256 bulk (m/s) | 15.7229531 | 15.7229531 | 0 | 0 | 1e-06 + 1e-06×ref | PASS |
| SST CTD thermal Nusselt (1) | 12.9267651 | 12.9267651 | 0 | 0 | 1e-06 + 1e-06×ref | PASS |
| Compressible 128 acoustic normalized RMS (1) | 0.004575845 | 0.00457584536 | 3.6e-10 | 7.87e-08 | 1e-09 + 1e-06×ref | PASS |
| Portable 17:30 joint_position final (rad) | 0.2314612023 | 0.2314612023 | 3.75e-15 | 1.62e-14 | 1e-05 + 0.002×ref | PASS |
| Portable 17:30 joint_position rms (rad) | 0.1266616918 | 0.1266616918 | 1.36e-15 | 1.07e-14 | 1e-05 + 0.002×ref | PASS |
| Portable 17:31 joint_velocity final (rad/s) | 2.403648371 | 2.403648371 | 3.55e-14 | 1.48e-14 | 1e-05 + 0.002×ref | PASS |
| Portable 17:31 joint_velocity rms (rad/s) | 2.406454077 | 2.406454077 | 4.44e-14 | 1.85e-14 | 1e-05 + 0.002×ref | PASS |
| Portable 30:111 device_current final (A) | -1.659621453 | -1.659621453 | 2.44e-14 | 1.47e-14 | 1e-05 + 0.002×ref | PASS |
| Portable 30:111 device_current rms (A) | 1.204763404 | 1.204763404 | 1.71e-14 | 1.42e-14 | 1e-05 + 0.002×ref | PASS |
| Portable 30:115 back_emf final (V) | 0.4822926019 | 0.4822926019 | 1.53e-14 | 3.18e-14 | 1e-05 + 0.002×ref | PASS |
| Portable 30:115 back_emf rms (V) | 0.4800945816 | 0.4800945816 | 8.49e-15 | 1.77e-14 | 1e-05 + 0.002×ref | PASS |
| Portable 25:110 device_voltage final (V) | 11.99997817 | 11.99997817 | 0 | 0 | 1e-05 + 0.002×ref | PASS |
| Portable 25:110 device_voltage rms (V) | 11.71079206 | 11.71079206 | 0 | 0 | 1e-05 + 0.002×ref | PASS |

The electrical oracle includes a 10 V, equal-resistor divider with an exact 5 V
assertion from Kirchhoff's law, plus archived motor/circuit channel comparisons.
An independent ngspice executable was not available on this Mac; the historical
85-sample ngspice run is **not** claimed as rerun. No dependency was installed.

Long release checks also run the full SST 128/192/256 channel refinement and
Re_tau=180, Pr=.71 cross-stream heat reference, plus the converged public-API
cooling candidate comparison. Their wall times are validation durations under
concurrent testing, not uncontended performance numbers.

All final long checks **PASS**: sst-canonical 80.8 s, sst-refinement 1220.8 s, cooling-agent-full 147.0 s.

The SST refinement is MONOTONIC/GOOD, with final relative change
0.00782279115. Original-DNS profile L2 errors are 128: 2.44268%, 192: 1.71301%, 256: 1.32080%, all below the unchanged
10% model-comparison bound. The CTD thermal case gives Nu=12.9267651 versus
12.0385206 (7.37835% discrepancy, unchanged 15% bound), with 1.67e-15 J energy
residual. These compare engineering models, not bit-level equivalence.

| Cooling candidate acceleration | Heat at 320 K | Pump power | Estimated component equilibrium | CFD energy residual | Flow/wall validity |
|---|---:|---:|---:|---:|---|
| 0.8 m/s² | 5034.190322 W | 22.495961 W | 321.056018 K | -4.51882e-12 J | PASS |
| 1 m/s² | 5565.683960 W | 32.104372 W | 319.045278 K | 2.04665e-11 J | PASS |

The second candidate satisfies the explicit 5,300 W isothermal-component
estimate: equilibrium below 320 K and pump power below 34 W. Both flows are
converged and wall-valid; the first misses the temperature constraint. This is
a scaled constant-property CFD conductance/lumped estimate, not spatial CHT.
The original 1e-8 J CFD energy gate is unchanged; earlier snapshots are immutable.

## CAD / BUILD

The native mouse workflow created a Part, sketch, rectangle, dimensional edit
and extrusion; 80×30×8 mm produced 19,200 mm³. Save and application reopen preserved
the project. The actual native CAD harness additionally exercises constraints,
revolution, linear pattern, upstream parameter reevaluation, analytic volume,
STL export, persistent IDs, gizmo transaction and undo. Material assignment is
exercised in the shared mechanics inspector. The review project's bracket thickness
was edited by native clipboard from 13 to 14 mm, with volume changing from
19,500 to 21,000 mm³; Command Undo/Redo restored each value, then 13 mm was saved.

## Linear structural and modal

T4/T10 patch, cantilever, support/load balance, sparse solves, immutable result
storage and modal tests run natively. The live review bracket uses T10, an
isotropic material, semantic end support and traction; native Solve FEM,
deformation, von Mises, reactions and three-level verification were inspected.
The quality panel reports convergence and balance separately from mesh quality.

Native modal acceptance solves three modes, renders mode shapes and animation,
and retains the arbitrary-amplitude label. The independent fine T10 first
frequency is compared above with the DGX scalar and the beam oracle. No modal
amplitude is presented as a physical forced response.

## Nonlinear / plasticity / contact

The full nonlinear suite covers adaptive increments, Newton force/correction
criteria, line search, elastic finite rotation, J2 isotropic hardening,
load/unload and permanent strain. Native acceptance creates nonlinear and J2
definitions, solves yielding material, and renders plastic strain, yielded
history, dissipation and force/displacement history. API tests probe authoritative
quadrature state and reject/discard candidates whose evidence is only FAIR.

A separate public-API contact fixture was solved and loaded into the native
ANALYZE workspace. It uses a 40×10×10 mm elastic bar, a fixed frictionless plane,
10 µm initial gap and 2e14 Pa/m penalty. Closure gives positive pressure and
negative gap, with free equilibrium residual 2.9591e-12. Load/unload separates
without tensile pressure. The canonical test also checks prescribed contact at
three increment sizes and global resultant balance. Screenshots inspect actual
pressure and gap maps, the reaction/displacement history, frozen/live revision
labels, and the explicit warning that local contact peaks need mesh verification.
Unsupported geometric-plastic/contact combinations remain rejected.

## Thermal

The full native CPU matrix covers lumped heat capacity, conduction/convection,
component heat sources, thermal/electrical feedback, spatial T4/T10 heat fields,
transient refinement and frozen thermoelastic transfer. Radiation includes
nonlinear ambient exchange, the 600 K equilibrium oracle and an independent
RK4 transient reference; energy residuals remain enforced. Native controls expose
radiation emissivity as dimensionless, temperatures in K and spatial thermal
setup in the shared inspector. API acceptance solves a 293.15–393.15 K field and
uses it in a structural solve. Stored heat fields require current provenance.

## Electronics / controller / rigid body

The review assembly combines battery, bridge, motor, PI controller, revolute
mechanical load, winding/case/battery thermal nodes and cooling. WIRE and CODE
were inspected in the real window. Native and public workflows check current,
voltage, angular speed, torque, controller execution and recorded channels.
The C suite covers MNA DC/transients, switching/PWM, singular and rejected steps,
rigid-body contacts/joints, deterministic reset, and coupling. The portable golden
corpus checks 130 channels and independently decodes 21 binary64 samples.

## Fluid network and laminar CFD

The cooling network exercises pipe, pump, valve and thermal transport; native
network solve and graph view use the shared project. Canonical tests check mass
balance, pressure drop, pump operating point and advective energy accounting.
The bounded 2D/3D laminar workflows cover grid, boundary conditions, obstacle
geometry, pressure projection, velocity/temperature fields, streamlines, probes,
refinement and result persistence. Ghia and square-duct comparisons appear above.

## RANS and compressible

SST closure, k, omega, turbulent viscosity, wall distance, y+, wall shear and
transport convergence are validated independently. Native field selectors expose
the turbulence maps and validity messages. Long channel refinement is not
replaced by the short startup smoke. Solver convergence and wall/model validity
remain separate flags; a converged state with invalid wall resolution is not an
accepted engineering candidate. Unequal refinement ratios correctly prevent
Richardson/GCI extrapolation rather than manufacturing an order estimate.

Subsonic ideal-gas Euler cases cover density, pressure, temperature, velocity,
Mach, mass/total energy and adaptive CFL. Acoustic and isentropic refinement,
positivity failures and 3D uniform flow are included. Unsupported regimes are
rejected/warned by existing prepared failure cases; no shock/viscous gas support
is inferred from these bounded tests.

## Multiphysics transfer

The semantic one-way CFD→structural and CFD→thermal suites run on Mac CPU and
through API v2. They check frozen source provenance, integrated wall pressure and
shear, mapped resultant/moment, support reaction and heat accounting. Representative
T10 mapping gives approximately 100 N load and 7.99969 W heat with small balance
residuals. Checksummed current transfer sidecars are mandatory, including explicit
empty records. This is one-way transfer; no bidirectional spatial CHT/FSI claim.

## Experiments and Numerical Evidence

The live A/B comparison records 10,000 steps, 215 channels and 101 samples in each
completed experiment, with status OK and zero runtime warnings. Completed A
statistics and structural/evidence results remain immutable after B. Structural
mass/displacement are compared alongside motor/cooling experiments. Bracket
thickness has no rigid-body runtime link in this illustrative assembly; unchanged
motor/thermal channels are expected, not evidence of improved motor performance.

The full matrix and public workflows execute structural mesh, CFD grid,
nonlinear load-step, mesh/tolerance and thermal timestep refinement. Convergence,
residual thresholds, measured balances, trends, quality confidence and warnings
are asserted. Richardson/GCI is available only where its prerequisites hold.
Bad verification, failed nonlinear increments, unconverged CFD, invalid y+ and
unsupported combinations are not accepted as verified candidates.

## Engineering API v2 and active Codex test

The public acceptance covers stdio, private Unix socket, labctl, paginated
discovery (238 tools), record/schema inspection, drafts, mutation, scientific
solves, experiments, evidence, commit/discard and revision-checked undo/redo.
The native external client runs in a separate process. An added acceptance checks
that public project.save clears the native dirty flag and a later UI edit makes
it dirty again. Tokens remain local and are excluded from the review archive.

Codex connected directly to the running native app's public socket, discovered
v2, inspected the assembly, created a parametric T10 bracket through public
commands, and compared 15 mm against 13 mm thickness in an isolated draft. Mass
fell from 0.1755 to 0.1521 kg (13.3333%). Three-level evidence was GOOD/MONOTONIC;
finest displacement was 3.99801 µm, below the explicit 6 µm constraint. All levels
converged and passed balance criteria. Baseline results stayed immutable. Commit,
undo, redo, a separate discarded 12 mm draft and save were verified; the actual
BUILD inspector reflected the accepted 13 mm design.

After the final full regression, long scientific gates and performance runs,
Codex repeated the live public-interface workflow from 13 mm to **12.5 mm**.
Mass fell from 0.152100 to 0.146250 kg, a further **3.846154%** reduction.
Finest-grid displacement was **4.321811 µm < 6 µm**, with GOOD/MONOTONIC
evidence. All six A/B refinement levels converged and satisfied their residual
and measured-balance tolerances. The public comparison reported different
engineering designs with equally qualified evidence; completed A results and
experiment statistics remained immutable.

Two public sessions respected the existing eight-solve-unit limit: the first
performed two static solves and two three-level verifications; the second
recorded the same A/B parameters in an isolated draft and discarded that draft.
No budget or validation rule was changed. The primary session committed 12.5 mm,
verified undo to 13 mm and redo to 12.5 mm, discarded a separate 12 mm draft,
and saved. Stored experiments **Run 4 / Run 5** each contain 101 samples from
10,000 steps across 215 channels, with zero runtime warnings.

The packaged native app was then closed and reopened with the saved project.
BUILD showed 12.5 mm, 18,750 mm³ and Saved. Native Solve FEM and Verify study
again produced GOOD/MONOTONIC quality, with finest displacement 4.321811 µm.
ANALYZE loaded all five stored runs; Run 5 versus Run 4 displayed matching motor
current traces as expected for this independent static-bracket change. The final
BUILD view shows the assembly with the accepted bracket selected. The retained
Agent screenshot's REJECTED heading refers to the final intentionally discarded
12 mm draft; its timeline records successful commit and undo/redo. It does not
describe the accepted, saved 12.5 mm project.

## Persistence and caches

The current project format is **LAB 11**, determined from `LAB_DOCUMENT_VERSION`,
not an assumed milestone. Only Engineering API v2 is supported. Current save/load,
byte-stable Unicode golden save, roundtrip, malformed input, rollback and obsolete
format rejection are covered. No migration or legacy reader was restored.

Experiment metadata is LAB_EXPERIMENT 6 / LABTS001; structural publication 4 uses
LABFEM03 (and current nonlinear history where present); CFD publication 3 uses
LABCFD03; spatial heat uses LABHTF03. Current compute/transfer sidecars are
LABCMP01/LABXFR01. Structural/nonlinear/thermal/laminar/SST/gas results are stored,
reloaded and corruption-checked using prepared tests. Derived mesh/grid/cache
reuse, invalidation after definition changes and regeneration are tested. Frozen
results retain their own snapshots and show stale revision information.

## UI / Metal, themes, input and Retina

Actual Cocoa/Metal rendering was inspected, including CAD solids and selection,
FEM mesh/deformation, reaction vectors, scientific legends, contact pressure/gap,
experiment plots, fluid field/streamline controls and the AGENT timeline. Native
frame acceptance covers additional thermal/SST/gas maps and newer inspectors.
Dark, Light and System were inspected again on the final source build in BUILD,
SIMULATE, ANALYZE and AGENT (12 saved screenshots); the corrected fluid toolbar
and successful network solve were also inspected. System
matched the host's effective light appearance. Native window zoom changed the
content from 1280×800 to 1920×921 logical points and back without corruption.

Mouse selection, wheel zoom, standard views, framing, scrolling, native text
entry/clipboard, explicit mm fields, focus, Cmd+A/S/Z/Shift+Z/O were exercised.
The native Open panel successfully opened the current contact project. Orbit,
pan and gizmo transactions are asserted by the real native frame/event harness;
this is distinguished from physical mouse-drag inspection. Complex-script IME is
not certified. True Retina 2× remains NOT AVAILABLE.

Engineering units remain explicit: native CAD/FEM quantity fields accept `mm`
and `N`, while results use authoritative SI labels (displacement m, stress Pa,
temperature K, velocity m/s and heat flux W/m²). Fluid legends distinguish gauge
from absolute pressure; k is m²/s², omega 1/s, eddy viscosity m²/s, and y+/Mach are
dimensionless. Fluid record editors currently require finite SI numbers and expose
unit tooltips; they do not share the CAD quantity-expression parser.

## Performance and memory — Apple M4 CPU

| Workload | Median internal elapsed / throughput | Whole-process peak RSS |
|---|---:|---:|
| Rigid body, 100 separated bodies, 300 steps | 39877.7 steps/s | 14.11 MiB |
| 500-node linear electrical DC | 0.001271 s | 11.39 MiB |
| 500-node thermal network, 2,000 steps | 57.027 ms | 6.25 MiB |
| Structural T10, 94503 DOF / 20736 elements | 26.3448 s | 257.70 MiB |
| Thermal T10, 4131 nodes / 2400 elements, 20 steps | 0.086983 s | 257.70 MiB |
| Nonlinear, 29403 DOF / 6144 elements | 15.0868 s | 77.20 MiB |
| Fluid network, 500 components, solve | 0.004336 s | 40.31 MiB |
| 2D CFD 128×128, mean startup projection step | 0.0751688 s/step | 40.31 MiB |
| Laminar 3D 24³, 20 measured startup steps | 0.0226096 s/step | 6.00 MiB |
| SST 3D 24³, 20 measured startup steps | 0.0299709 s/step | 8.08 MiB |
| Compressible 3D 32³, 20 measured startup steps | 0.0529283 s/step | 5.92 MiB |
| Three-level T10 verification including snapshots and evidence | 1.86002 s | 29.78 MiB |

RSS belongs to the complete benchmark process; shared FEM and fluid rows therefore have the same peak. It includes setup and every size in that process, rather than isolating one solver buffer.

| Complete benchmark process | Median wall time | Maximum RSS |
|---|---:|---:|
| rigid-body | 1.49568 s | 14.11 MiB |
| electrical | 1.57575 s | 11.39 MiB |
| thermal-network | 0.236268 s | 6.25 MiB |
| T10-thermal-FEM | 42.8772 s | 257.70 MiB |
| nonlinear | 15.0924 s | 77.20 MiB |
| network-2D-CFD | 6.90024 s | 40.31 MiB |
| laminar-3D | 0.506461 s | 6.00 MiB |
| SST-3D | 0.676802 s | 8.08 MiB |
| compressible-3D | 1.16911 s | 5.92 MiB |
| verification | 1.87069 s | 29.78 MiB |

Largest measured process peak: **270,221,312 bytes / 257.70 MiB**, in the
combined T10/thermal-FEM benchmark. The 94,503-DOF case reports about 111.7 MB
of active solver buffers; process RSS additionally includes allocation/runtime
overhead. The measured 3D, SST and nonlinear cases remain comfortably bounded
on this 16 GiB host. This is representative peak RSS, not a claim about all
possible user-specified workloads.

Release timings use practical bounded workloads, one discarded warmup process and
three sequential measured repeats. Long regressions/scientific checks finish
before timing begins. Peak RSS is measured with macOS /usr/bin/time in **bytes**;
benchmarks now label the platform-dependent rusage unit correctly. Internal
active-buffer estimates and whole-process RSS are different quantities.
3D/SST throughput fixtures include two warmup steps and report setup separately;
startup throughput is not a steady/model-valid result. The 24³ laminar fixture
uses the current advanced-fluid benchmark setup with the 1 m/s moving lid also
applied to model 0; only that local workload boundary condition differs, not
the production solver. SST uses 24³ and periodic ideal-gas transport uses 32³
at 50 m/s. No M4 CPU versus DGX CUDA speedup claim is made.

The default CFD study remains 32×32, nz=0 (2D), 4,000 pressure iterations and
bounded explicit CPU execution. Larger user sizes remain available; validation
caps still apply. FEM defaults are bounded and scale with user mesh size. No
DGX-sized allocation is selected by default, so no hardware-name special case or
capability reduction was introduced.

## Fixes and product coherence

1. Preserve the exact eight-byte LABXFR01 signature with an explicit byte array;
   Apple Clang 21 rejected the old nonterminated string initializer under Werror.
2. Include the Darwin declaration of mkdtemp in seven existing test sources.
3. Make labctl system-info report the current project-format macro (11), with an
   API protocol regression assertion, instead of a stale hardcoded 10.
4. Correct verification-kind discovery: parameter-unit metadata no longer
   overwrites this enum, and nonlinear load-step refinement is described.
5. Separate CFD Compute/Verify/Quality/Cancel hit rectangles and assert they do
   not overlap. After failed CFD work or unavailable backend setup, destroy the active candidate so the last
   completed result is visible again. Native failure and cancellation checks
   verify that no invalid result is published and the last gas field is retained.
6. Reserve the domain-control row: remove obscured dynamics/thermal/analysis
   captions; move BUILD fluid control clear of Inspector and avoid a perspective
   caption on the fluid toolbar. Before/after screenshots document these defects.
7. Synchronize successful API saves to the native saved revision using an observed
   save serial; subsequent UI edits retain their unsaved state. Reset observation
   when opening another project. Native separate-process regression added.
8. Release fluid fields, network state and caches when opening another project;
   the native workflow verifies that no previous project state survives.
9. Correct 2D thermal accumulation: preserve sub-ULP temperature increments with
   compensated updates and publish the correction only with accepted fields.
   Immutable continuations copy the runtime correction; frozen stored fields
   remain the current physical-temperature format. A short regression reproduces
   lost heat before the fix (0 stored versus 6e-8 J applied), then verifies
   6.00409e-8 J stored, 4.09e-11 J balance and identical cloned continuation.
   The unchanged long 5300 W cooling gate is rerun; its 1e-8 J threshold is retained.
10. Run the full current native matrix on Mac and correct RSS benchmark units.
   Update only current documentation whose claims became stale.

No solver equation, physical tolerance, project compatibility policy or backend
capability was changed.

## Known limitations

- True 2× hardware was unavailable. No Retina PASS is claimed.
- Structural/thermal authoritative solves are synchronous; large CPU solves can
  block UI interaction until return. Bounded tested solves return valid state.
  CFD is incrementally advanced and cancellation/failure restores the last result.
  This phase does not introduce a new async architecture.
- Some expert inspectors still expose numeric enum/record fields and abbreviated
  buttons. Tooltips and explicit scientific warning text remain important; this
  is a usable development product, not a general-purpose commercial CAD/CAE UI.
- Nonlinear history plots occupy part of the viewport. Mesh/local peak verification
  remains necessary; numerical convergence does not certify the material model.
- Imported result framing follows the live project view; opening its associated
  project gives appropriate scale. Frozen/live revision labels remain visible.
- A frozen static result can retain its original mesh-convergence warning after
  a separate verification completes. Inspect the separate Numerical Quality
  evidence (GOOD for the handoff) rather than treating that unchanged warning as
  a failed verification. Agent session headings describe the latest draft state,
  including a deliberately discarded draft after a successful earlier commit.
- The representative bracket is a separate static component in the shared project,
  not a dynamic motor-load or full coupled FSI model.
- No Mac ngspice rerun, CUDA execution, Metal compute, distribution signing,
  notarization, Keychain integration or complex-script IME certification is claimed.

## Git, export and user handoff

Work remains on `main`, with the accepted baseline preserved in history.
Implementation commits are `75dc729` (native macOS validation through Phase 15)
and `dcbe69e733ce82ed815ef7ad25023444682ce0f5` (workflow state and small CFD heat
increments). A final documentation commit records this report and current-doc
corrections. Its exact hash is recorded in the final terminal summary and export
manifest, avoiding a self-referential hash in the committed report.

The final validated source/test/tool fingerprint is
`2baf62abc5b590bb1015692404b7df8c7dd39aed9678071b8dd9d0e0de67777d`.
The final documentation commit does not change that tested source. Export is
performed only after all validation, native handoff and the clean-tree commit:

- `.local/export/laboratory-phase16-ready.bundle`: full Git history, verified
  with `git bundle verify` and checked to contain the final `main` head.
- `.local/export/laboratory-phase16-mac-review.tar.gz`: compact report,
  performance/scientific summaries, validation/live-test summaries, selected
  screenshots and a checksum manifest; no source duplication or build cache.

The native packaged app remains open for manual review, with the accepted
**12.5 mm** bracket selected, the full assembly framed and Saved displayed.

The handoff project is `.local/phase16/Motor-Cooling-Review.lab`. Open the packaged
`build/Ergaster.app` with that path. BUILD shows the assembly and verified
bracket parameter. SIMULATE → Structural → Solve FEM / Verify study recreates
structural fields and quality evidence. ANALYZE → Load saved runs reloads immutable
motor/cooling experiments; Motor current and Joint speed select useful channels.
The cooling graph is under Fluids. Stored structural/evidence artifacts remain
inside the project. All final files are current-format and the handoff is not an
intentionally failing model. Phase 17 is not started.
