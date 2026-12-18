# Phase 8 — thermal multiphysics

2026-10-13, NVIDIA DGX Spark / Linux ARM64. Scope: lumped thermal networks and
explicit electro-thermo-mechanical coupling. No FEM, CFD, new AI model, external
thermal solver, source branch, remote publication or screenshot package.

## Phase 7 handoff

The DGX started on clean `main` at
`6ad5717ffcc9b0a74f0bf8d7b49daf14fbfde793`. Git verified the transferred
`.local/import/laboratory-phase7-ready.bundle`, including the authoritative main
`338dbd7769ea1e506211e2e1b09e1fa07b2e4182`. Ancestry was verified and main
fast-forwarded without a merge or source-file copying. Existing ignored runtime
state was preserved.

Before thermal work, release/debug and all 29 preceding C executables passed,
as did combined ASan/UBSan, public protocol/provider contracts, portability,
fonts/vendor/shader checks, and five native workflows in both Dark and Light.
GCC portability fixes separated misleading one-line statements, sized WIRE names
with LAB_NAME_CAP and checked theme-file reads. No design assets or tokens were
replaced. See PHASE7_DGX_HANDOFF.md for the gate and evidence.

## Model and ownership

Six independent stable-ID definition tables represent thermal material extensions,
nodes, connections, boundaries, electrical heat/feedback links and solver settings.
They use existing indexed lookup, Command Core validation, snapshot transactions,
bounded history, drafts and canonical serialization. Scene hierarchy is not
thermal connectivity. `src/thermal` owns the model, solver, coupling, console and
persistence interfaces; `src/app/thermal_editor.c` supplies shared native controls.

A Simulation Instance owns its thermal runtime and heat buffers alongside its
existing mechanics/mixed-signal runtimes. Temperatures never mutate Project
Definition or enter undo history. Each Experiment retains its frozen revision;
subsequent geometry/material/controller/contact edits require a new run/reset.

Thermal Materials reference reusable Materials and hold cp, conductivity,
emissivity metadata, temperature validity and provenance. Full-Part derived
capacity uses evaluated geometry mass × cp, retaining analytic/integrated status;
manual J/K capacity is supported. Missing data is an error, not an invented value.
Duplicate automatic whole-Part capacity is rejected. Conductivity does not
implicitly create contacts. Sample values are explicitly generic/synthetic.

## Solver and boundaries

Network equation:

`C dT/dt = Q + sum G(T_neighbor - T) - h A (T - T_ambient)`.

Project-owned backward Euler uses a matrix-free, Jacobi-preconditioned conjugate-
gradient solve with O(nodes + links) buffers and no solve-time allocation. It
solves temperature increments, checks the true residual in watts and rejects
nonfinite/nonpositive temperatures or nonconvergence without changing accepted
thermal state. Default interval 50 ms, tolerance 1e-10, iteration limit 4096;
maximum 4096 nodes. A standalone steady solve requires a sink in every connected
component and does not advance simulation time.

Supported: positive conductance W/K, exact ideal contacts, insulation, constant
positive/negative heat power, fixed temperature and ambient convection. Ideal
contacts collapse to equal-temperature capacity-weighted groups. Their internal
link flows are nonunique and excluded from recorded channels; group/node powers
are capacity-fraction attributed. Fixed-temperature boundaries include reaction
heat in environmental accounting. Radiation is not implemented; emissivity is
metadata only. No mechanical contact silently implies thermal contact.

## Electrical, motor and battery coupling

Each linked electrical device has one thermal heat owner. Resistor loss, motor
copper loss and battery internal-resistance loss deposit their actual cumulative
I²R energy differences. No loss is inferred from arbitrary mechanical damping,
friction, numerical stabilization or rendering meshes.

Held temperature sets `R(T) = R_ref [1 + alpha (T - T_ref)]` in the runtime
device equations. Electrical integration history restarts on a resistance change.
The existing current-to-torque and speed-to-back-EMF path remains intact; rotor
inertia is still mechanical. Battery support adds internal heating/optional linear
R(T), not temperature-dependent electrochemistry or aging.

Thermal ticks occur every `ceil(requested_interval / mechanical_dt)` steps,
without changing electrical adaptive timing or controller events. Accumulated
heat is consumed over the elapsed interval; a final partial tick is flushed at
Experiment completion. Actual cadence and semantic versions are recorded. This
is explicit partitioned coupling, not strong nonlinear iteration. Users must
refine the coupling interval when feedback is fast. Invalid R stops the run.

## Experiments, energy and warnings

Thermal channels include node temperature, capacity, generated/conducted/
environment power, stored energy, peak temperature, sampled threshold time,
connection flow, pending heat, thermal clock/steps, residual and warning bits.
They join voltage/current/power, motor speed/torque, controller and mechanical
energy on the same timeline. Completed samples and prior experiments remain
immutable across edits and publish/undo/redo.

Thermal balance is `stored - source + environment`; pending energy is explicit
between ticks. Electrical input/conversion/heat and mechanical work retain their
own channels and discretization residuals. The system does not claim perfect
conservation across intentionally simplified partitioned domains. Limit/validity
warnings latch; dt × outgoing conductance / capacity > 0.25 warns about accuracy.
A failed final partial solve seals a failed experiment; it cannot remain an
apparently running record or later be edited into success.

## UI and Engineering API

BUILD/SIMULATE share a contextual Thermal Inspector with six record tabs,
selection, create/delete, stable reference IDs, unit-suffixed fields and live
state distinct from persistent values. All edits use Commands. Temperature
visualization uses a sequential blue/teal/yellow scale, Kelvin legend, auto/manual
range, attached-node markers and directional finite-contact flow arrows. A Part
uses its hottest attached node's color; labels are screen annotations, not
spatially resolved temperatures. ANALYZE's existing dual plots and experiment
comparison accept thermal channels without a separate workspace.

Inter, Roboto Mono, stb_truetype, 36 icons, design tokens, Dark/Light/System,
shared layouts and the six accepted workspaces remain. Thermal native acceptance
covers actual fields, undo/redo, run/store/reload, both themes, color/legend and
temperature/current plotting (21 checks including framebuffer readback).

Engineering API v1 adds 20 tools: list/inspect/set for six thermal record types,
`thermal.inspect` and `thermal.delete`. The 126 pre-thermal schemas retain their
frozen digest; the additive set has its own corpus. Thermal mutations inherit
permissions, revision guards, drafts, structured diffs and undoable publication.
Warnings and model cards propagate to agents. No model/provider configuration is
required. Socket hardening binds explicit transactions to their owning connection:
an unrelated short-connection close cannot roll one back, and competing calls
receive a conflict. Owner disconnect still rolls back.

## Acceptance and numerical validation

The checked-in `examples/thermal-motor.labscript` is a parametric controlled arm
with material/automatic mass, revolute joint, battery, switched PWM, functional
controller and encoder, winding heat capacity, case conduction/convection,
resistance feedback and battery heating. It is a synthetic acceptance model.

The public stdio client creates a draft and runs two four-second experiments.
The objective is winding below 300 K while tracking 0.3 rad. The public
`candidate.evaluate` threshold check rejects A and accepts B. Increasing
winding-to-case G from 0.2 to 1 W/K produces:

| Quantity | A | B |
|---|---:|---:|
| Peak winding temperature | 309.755171 K | 296.565630 K |
| Final arm angle (target 0.3 rad) | 0.317582 rad | 0.315359 rad |
| Motor RMS current | 1.178625 A | 1.181886 A |
| Peak absolute thermal energy residual | 4.59e-11 J | 2.09e-11 J |

The bounded public interface workflow inspects, drafts, edits, runs, measures,
compares, publishes, undoes/redoes and saves. Old A is checked unchanged. Its
observable audit is `build/thermal-agent-audit.json` (ignored). No private project
file editing or private test hooks implement this agent loop.

| Analytic case | Observed error/result |
|---|---|
| Constant heating ramp | 4.55e-12 K |
| Ambient exponential, dt=1 ms, t=1 s | 8.1863e-4 K |
| Two-node conduction, dt=1 ms, t=1 s | 1.1111e-3 K |
| Prescribed source/convection steady state | 0 K |
| Coupled resistor R(T) equilibrium, t=25.03 s | 2.5881e-5 K |
| Resistor thermal energy residual | -7.67e-13 J |
| Motor free / locked winding at 2 s | 301.640739 / 328.377242 K |
| Hot locked current | 2.47774134 A, consistent with hot R |

Additional tests cover ideal/fixed/insulated contacts, missing capacity,
CAD size→capacity regeneration, singular steady systems, warnings, deterministic
reset, final partial ticks, failure sealing and result round-trip. Temporal
errors are distinct from algebraic convergence tolerance.

## Performance

Linux ARM64 release, recorded before parallel sanitizer load; not a comparative
hardware benchmark:

| Case | Time | Thermal buffers |
|---|---:|---:|
| 100 nodes, 2000 steps | 14.15 ms | 24,288 B |
| 500 nodes, 2000 steps | 35.63 ms | 120,288 B |
| Coupled arm, 8000 mechanical steps / 4 s | 0.1605 s | 976 B |

Coupled run: 80 thermal ticks, approximately 13 µs total thermal solver time.
Peak process RSS 4272 KiB. Creation 0.016/0.037 ms for 100/500-node networks.
No dense matrix or new sparse dependency is needed at these scales. These buffers
exclude definition/history and other domain runtimes; process RSS includes them.

## Persistence and portability

New document `LAB 5 5 4`; v1–v4 remain readable with explicit non-destructive
migration to an initially empty thermal graph. New saves are canonical v5.
Thermal model/solver/coupling each version 1. Experiment metadata v3 records these
versions and cadence; legacy metadata v1/v2 remain readable. `LABTS001` series
retain explicit little-endian uint64/binary64, without struct packing. UTF-8 and
stable IDs survive save/load. Generated record code is reproducibly checked.

Linux source boundaries, shader artifacts and pinned vendors pass. Linux Clang
also builds the native app and passes all three thermal C executables. New code is
shared C17; no platform fork. Phase 8 macOS native execution has not been tested
on this DGX. MACOS_VALIDATION_PLAN.md includes the exact additional checks.

## Validation gate

Release/debug: all 32 C executables PASS. Phase 1–7 workflows and numerical
regressions remain green, including Phase 6 portability and Phase 7's 95 design
assertions. Native Foundation/CAD/mechanics/electrical/Agent/thermal: PASS in
Dark and Light; sanitized native workflows also PASS. Public socket/stdio,
legacy/additive schema corpus, portable project/result corpus and provider
contract regressions are run without cloud credentials or models.

Thermal failure coverage: 527 allocation failures across commands, rollback,
material/graph/solver/coupling, experiments/storage and v5 loader. Thermal parser:
512 mutations, 475 rejected; accepted variants must validate. Forced solver
failure leaves accepted state intact. Finalization and socket ownership have
explicit regression tests. No sanitizer suppression or disabled leak checks.

Final ASan/UBSan aggregate: **PASS, all 32 C executables** via `make -j4 sanitize`.
Sanitized native workflows and public protocol/thermal candidate loop also pass.
Release and debug each pass all 32. Linux Clang release/thermal checks pass.
The final sanitizer run exits zero; no suppressions, disabled leak checks or
relaxed physical assertions were used.

Ignored evidence includes `build/phase8-final-release.log`,
`phase8-final-debug.log`, `phase8-sanitize-complete.log`, `phase8-final-native.log`,
`phase8-native-postfix.log`, `phase8-public-threshold-final.log`,
`phase8-public-threshold-sanitize.log`, `phase8-final-provider-contracts.log`,
`phase8-clang-portability.log` and `phase8-benchmark.log` (all beneath `build/`).

## Dependencies, Git and preservation

New dependencies: **none**. No Sokol/font/icon revision change. All project work,
fixtures, ignored builds, runtime files and evidence remain beneath `/data/lab`.
No writes to `/data/ai` or `/data/monitoring`, and no model downloads.

Milestones after the Phase 7 fast-forward:

- `d67d2534101b9b2d78934ce14914e878f6256fff`: DGX handoff/GCC portability.
- `1b428f0ded769636a508a0746deb21453daad6a6`: thermal definitions/network/v5.
- `bd0b0842a00b141bdd6e41625e785b5dfcdf3481`: multirate coupling/experiments.
- `6ad4dfa384a3263e06a68a3a8f60b046fff3d562`: Inspector/overlays/API acceptance.
- Final hardening/report commit: the commit containing this report, resolved by
  `git log -1 --format=%H -- docs/PHASE8_THERMAL_MULTIPHYSICS_REPORT.md`.

Five substantial local commits after the imported Phase 7 commit, on `main`.
Final tree: clean after the report/hardening commit (verified at task closure).
The full final hash is printed in the terminal summary; the command above resolves
it without embedding a self-referential commit hash into its own contents.

## Actual limitations and next sector

Isothermal lumped nodes only; constant cp and conductances; user-defined heat
paths/convection; no radiation, spatial FEM/CFD or automatic geometry/contact
conductance. Temperature-dependent electrical resistance is linear within
explicit validity metadata. Coupling is partitioned with held temperatures;
threshold times are sample-based. Ideal internal flows are nonunique. Mechanical
loss-to-heat conversion and battery electrochemistry are not implemented. UI
reference editing uses IDs; it is not a spatial thermal mesh editor. New thermal
macOS native testing remains pending.

Next recommendation: native Mac thermal regression and hands-on review, then
calibrated material/model data and numerical-convergence studies before deciding
on spatial thermal discretization. No next scientific sector was started.
