# Phase 3 — Materials, mechanics, simulation and experiments

Accepted starting point: `df4130dd4950808934ae391088f9c6090a817f99`, branch `main`.
All production capabilities are integrated into Ergaster's C17 core, console,
labctl and native custom UI. No external physics engine or new dependency was
introduced. Electronics and other subsequent sectors were not started.

## Materials and mass properties

Reusable, versioned stable-ID materials contain density and display RGB. Assignment
records connect materials to entities. Unordered material-pair overrides contain
static/dynamic friction and restitution; the documented fallback is 0.5/0.4/0.
All definitions use shared transactional commands and bounded undo/redo.

Automatic physical properties consume evaluated CAD boundary/sweep data. Polygon
moments and extrusion/revolution sweep formulas are analytic; circular boundary
moments use fixed 16-point Gauss-Legendre integration, explicitly labeled numerical
with relative target 1e-10. Transform Jacobians, centroid shifts and compound
placements are included. Render tessellation does not participate. Manual mass,
COM and full symmetric inertia overrides are supported. The maximum relative
error in box, cylinder and revolved-sphere analytic tests was 4.63e-16.
Overlapping compound regions remain additive, matching Phase 2 semantics.

## Runtime and mechanics graph

`mechanics_types.h`, `model.c`, `persistence.c` and `console.c` define persistent
materials, bodies, colliders, joints, actuators and settings. These are independent
of Scene Graph hierarchy. `mass.c` bridges evaluated CAD to physical properties.
`instance.c`, `math.c`, `collision.c`, `broadphase.c` and `solver.c` own runtime
state and solver work. `experiment.c` owns recording, immutable results and I/O.

A simulation owns a frozen project snapshot, independent double-precision body
and joint state, collision caches, runtime events and fixed-step clock. Multiple
instances can share the same source definition. STATIC, DYNAMIC and KINEMATIC
motion are implemented. Semi-implicit Euler updates velocity before position;
angular dynamics include the gyroscopic term and normalized quaternion integration.
Explicit damping defaults to zero. Definition edits and history never contain
solver timesteps. Reset reconstructs initial state; completed experiments seal
their runtime against later changes.

## Collision and constraints

The independent, bounded sweep-and-prune broad phase supports insert/remove,
motion updates and overlap queries, with deterministic ordering. This was chosen
for coherent modest CPU scenes; all-overlapping scenes and reserved pair capacity
remain quadratic. No external spatial index is used.

Plane, sphere, box, capsule and cylinder colliders have explicit generated/manual
policies. Generated shapes conservatively enclose CAD bounds. Plane/sphere and
parallel round primitives use analytic contacts; box/box uses 15-axis SAT and
clipped face manifolds. Other convex combinations use project-owned GJK/EPA.
Nonconvergence is a structured failure, never silently treated as separation.
Box contacts retain several spread points. A pair hash and proximity/normal
matching retain lifetime, normal impulse and friction impulse across steps.

Projected Gauss-Seidel sequential impulses solve normal contact, a two-tangent
Coulomb cone, restitution, joint rows and unilateral limits. Point coincidence
uses a coupled 3x3 effective-mass block. Stabilization uses configurable Baumgarte
bias (default 0.15) beyond 10 µm slop. Restitution is suppressed below 0.05 m/s.
This stabilization can add energy; diagnostics expose energy change and residual.

Fixed, revolute, prismatic, distance and spherical joints are implemented.
Revolute/prismatic limits, unwrapped revolute angle, velocity, reactions and
anchor errors are inspectable. Stable construction-plane/origin references are
resolved at instance creation; missing/ambiguous references fail explicitly.
Torque, force, velocity and position/servo actuators are distinct from joints.
They are mechanical effort/control laws, with explicit gain/maximum parameters.
Directly connected bodies do not collide in model 1.

## Simulation, experiments and analysis

Presets expose dt/iterations: INTERACTIVE 2 ms/16, ACCURATE 1 ms/32, VALIDATION
0.5 ms/64. Run/Pause/Step/Reset and speed controls use a fixed clock independent
of rendering. Runtime forces, point forces, torque, impulses, actuator targets,
kinematic targets and pause events are recorded separately from Project Commands.

An experiment owns a frozen definition and initial state, project revision/hash,
model/solver/settings metadata, step-indexed event stream, sampled channels and
completion/failure status. Each stored run receives a new project-local ID.
Results are immutable; publication refuses overwrite. Inspectable metadata and
snapshot files accompany versioned little-endian binary64 time series, outside
the project manifest. CSV export is explicit. Comparison provides min, max,
final, absolute peak, RMS, final absolute/percent difference and RMS difference.

Channels include body pose/velocity, kinetic/potential energy and energy change,
joint coordinate/velocity, actuator effort, reaction force/torque, contact impulse
summaries and numerical diagnostics. Requested sampling stride is separate from
dt. A final off-stride sample is retained. The API exposes scalar statistics and
the native ANALYZE workspace plots and compares selected channels.

## Native UI

BUILD is retained. SIMULATE provides the same world viewport, scene selection,
a separate mechanics joint list, material/body/collider/joint/actuator inspector
tabs, run controls, quality/speed controls, recording and live diagnostics.
Persistent edits use Command Core; live values are labeled separately.

Optional debug groups show COM, collision shapes, AABBs, contacts/normals/normal
impulses, joint anchors/axes/limits, applied forces/torques and velocities.
ANALYZE provides experiment history, channel selection, custom line plots and
comparison statistics. No UI or plotting toolkit was added. Console and labctl
can create the same definitions, run fixed-duration experiments and inspect or
export their results. Advanced tensor/pair/reference edits remain in the shared
console/structured API rather than dedicated inspector widgets.

## Validation and acceptance

Release and debug builds pass all 18 test executables. Existing Phase 1/2 suites
remain active. Numerical results and conditions are recorded in VALIDATION.md:

- Free fall at 1 ms for 1 s: 0.004903325 m position error (expected semi-implicit
  discretization), velocity error 1.49e-13 m/s.
- Sliding block: 1.215468 m/s, matching the Coulomb prediction after 0.2 s.
- Equal-mass collisions: zero momentum error for restitution 0 and 1.
- Pendulum period: 2.007 s vs 2.00640929 s; final anchor error 4.43e-10 m.
- Free torque: 6 rad/s as predicted; revolute limit reaches 0.5 rad.
- Five-box stack: 20 contacts, penetration 9.99998e-6 m, top speed 1.30e-13 m/s.
- Restitution 1 below threshold: zero final-window jitter and vertical speed;
  energy change -5e-5 J equals removal of initial approach kinetic energy.

Tests cover all joint/actuator types, 32 primitive pair configurations, independent
broadphase queries, deterministic reset/event replay, history separation, semantic
reference reevaluation, immutable A/B results and exact binary round-trip.
Mechanics fault injection covers 153 allocation/storage failures; mutations cover
512 mechanics manifests and 256 result metadata inputs plus binary NaN rejection.
Existing core/CAD fault injection and expression/parser mutation suites also pass.

Native real-application acceptance passes 31 Foundation, 46 CAD and 58 mechanics
checks, including framebuffer checks, under contained Xvfb with Mesa llvmpipe.
The native mechanics path also passes ASan+UBSan. No screenshot package was made.
The full CPU suite passes AddressSanitizer and UndefinedBehaviorSanitizer with
no suppressions. Focused sanitizer reruns after the static-body velocity fix also
pass, including contact stability, assemblies, experiment/storage faults, UI and
native acceptance. The added eighteenth contact-stability executable passes all
three build configurations.

Both acceptance assemblies are committed as scripts using shared commands:

- Motorized parametric arm: material/automatic mass, ground, revolute joint,
  limit and actuator. Length 300→400 mm changes mass, inertia, collider and
  final response; experiment A remains unchanged while B is compared.
- Two-wheel assembly: parametric chassis, revolved wheels, driven joints and
  frictional ground. At 2 s it moves 6.94 mm with 2.823e-7 m anchor error and
  1.021e-5 m maximum penetration.

## Performance

Release aarch64 baseline, 1 ms/16 iterations for body tests:

| Case | Steps/s | Contacts | Reserved instance bytes |
|---|---:|---:|---:|
| 100 separated bodies | 30383.5 | 0 | 2137504 |
| 500 separated bodies | 5606.5 | 0 | 12012576 |
| 100 stacked bodies | 1575.5 | 400 | 2137504 |
| 500 stacked bodies | 215.7 | 2000 | 12012576 |
| Two-wheel mechanism, 32 iterations | 36324.2 | 3 | 98944 |

Peak benchmark RSS was 5976 KiB. Dense 500-body solver time was 3.9776 ms/step;
broad phase 0.1299 ms and narrow phase 0.4905 ms. Measurements include timing
instrumentation and are not real-time guarantees. No timestep allocation is
required. Hot vector operations are inline with external C symbols preserved;
contact cache lookup and body lookup are indexed. CAD is not reevaluated every
simulation/render frame. Sanitizer builds are substantially slower on this host.

## Persistence and dependencies

Document format 3, operation model 3, simulation model 2; mechanics, solver and
interaction semantics version 1. Loaders retain v1 and v2 compatibility through
explicit additive migration; source files are untouched until explicit save.
Mechanics round-trip and deterministic save pass. Experiment storage is version
1 and is independent of the document manifest. Unknown versions fail clearly.

New dependencies: NONE. Existing Sokol revision
`401f21f8b7039258c35fef75c11d9a8a0e616771`, zlib/libpng license, stays isolated in
the platform adapter; offline vendor hash verification passes. No system packages,
models, external physics engine, plotting framework or AI integration were added.

## Limitations

- Discrete collision only: no CCD, convex-hull authoring or arbitrary triangle
  mesh collision. Fast/small bodies need an appropriately small timestep.
- Curved contacts generally use one point (parallel plane/axial cases use two);
  proximity-based manifold persistence is not industrial contact topology.
- Generated colliders are inspectable bounds approximations. Scene shear is
  rejected for colliders; manual curved shapes require uniform scale.
- No sleeping, adaptive timestep or GPU physics. Capacity is 2000 bodies;
  reserved broad-phase pairs are quadratic. Dense stacks can be slower than
  wall clock even with a 1 ms configured timestep.
- Actuators are bounded mechanical control laws, not calibrated electric motors.
  Reaction values and stabilization are iterative solver estimates.
- Mass integration's stated curved-boundary target is not a certified error
  bound; overlapping CAD compounds double-count shared volume.
- Anchor provenance covers entity origins and construction planes. There is no
  automatic surface-index attachment. Principal-inertia-axis overlays are absent.
- The custom inspector/plot UI is deliberately small. Results are memory-backed
  (16 million values, 32 completed UI runs); no streaming recorder or file-based
  replay button yet. Stored snapshots/events document reproducibility inputs.

## Git and preservation

Four coherent Phase 3 commits on `main`:

1. `bb582bf` — materials, CAD mass moments and versioned definitions.
2. `4b3501f` — rigid-body mechanics, experiments and native workspaces.
3. `b457817d4a0eadbfbbbbfff8f6cd2f0a7bb04dc1` — collision, result and validation hardening.
4. The report commit containing this file — completed validation documentation.

Final source validation commit: `b457817d4a0eadbfbbbbfff8f6cd2f0a7bb04dc1`.
Resolve the final report commit with
`git log -1 --format=%H -- docs/PHASE3_MECHANICS_REPORT.md`; its exact hash is also
printed in the terminal completion summary, avoiding an impossible embedded
self-hash. Working tree at completion: **clean YES**, except ignored build/runtime
artifacts. The final check is performed after committing this report.

All project writes remain under `/data/lab`. `/data/ai` and `/data/monitoring`
were not modified. No remote push. Ignored builds, runtime projects/results and
validation logs remain local.

## Next sector

Perform the planned hands-on application review and extend numerical regression
coverage as real mechanisms expose new cases. The next domain can be electronics
with explicit mechanical actuator coupling, after separate authorization. No
work on that sector was started.
