# CPU rigid-body mechanics, model 1 / solver 1

Persistent body, collider, joint and actuator records share the project's stable
ID namespace and Command Core. Scene parenting does not connect bodies. A body
references an entity; its initial world transform is evaluated from the scene.
Dynamic bodies require positive mass and positive-definite COM inertia. Static
bodies do not integrate and have zero runtime velocity, even if editable initial
conditions were retained when changing motion type. Kinematic bodies integrate prescribed velocity and
transfer impulses through contacts without receiving impulses themselves.

## Integration and constraints

The integrator is semi-implicit Euler: velocity is updated from force, gravity,
and torque before position. Angular acceleration includes the gyroscopic term
`I^-1 (tau - omega cross (I omega))`. Orientation uses normalized double
quaternions, integrated from angular velocity. Quaternions describe rotation
relative to the initial world frame; no authoritative Euler-angle integration
occurs. Explicit linear/angular damping defaults to zero; configured damping
uses the stable factor `1/(1+d*dt)`.

Contacts use projected Gauss-Seidel sequential impulses with angular effective
mass. Normal impulses are nonnegative. Tangential impulses use a two-direction
Coulomb cone: static friction retains an impulse inside the static cone;
otherwise its magnitude is limited to dynamic friction times normal impulse.
Material pairs supply coefficients. Restitution activates only below the
configured incoming velocity threshold (default 0.05 m/s).

Baumgarte velocity bias corrects penetration beyond slop, default 10 micrometres,
with beta 0.15. This can add energy and is explicitly diagnostic, not an exact
energy-conserving collision method. The model does not implement CCD: choose a
timestep small relative to speed and smallest collision dimension.

Fixed, revolute, prismatic, distance and spherical joints share the impulse
framework. Point coincidence uses a coupled 3x3 effective-mass block to avoid
slow convergence at high mass/inertia ratios. Revolute allows twist about an
axis; prismatic allows translation along an axis; limits add unilateral rows.
Revolute angles are unwrapped between steps. Reaction vectors accumulate signed
impulses and are converted to force/torque by dt. Reactions are solver estimates.
Directly joint-connected bodies do not collide in model 1; unrelated bodies do.

Anchors use entity origins or stable construction-plane feature IDs plus local
coordinates. References are resolved when creating a simulation. An upstream
plane edit moves the reference. A deleted reference reports REFERENCE_MISSING;
a feature of an incompatible kind reports REFERENCE_AMBIGUOUS. Triangle indices
are never joint references.

Torque/force actuators apply bounded effort independently of the joint
constraint. Velocity mode uses gain*(target-velocity), bounded by maximum
effort. Servo mode uses gain*(target-position)-2*sqrt(gain)*velocity, similarly
bounded; it is a mechanical control law, not electrical motor physics. Joint
damping is explicit and uses an implicit scalar update.

## Collision

Collision shapes are independent of render tessellation: plane, sphere, oriented
box, capsule and cylinder. Generated policies enclose evaluated Part bounds;
these are visible approximations, not exact CAD collisions. Manual collider
sizes are SI; box dimensions are full lengths; curved shape size[0] is radius,
size[1] is axial length (capsule cylindrical segment); local Z is the axis.
Planes have local +Z normal and require a static body. Scene shear is rejected
for collision generation. Manual curved shapes require uniform scale.

The broad phase uses a persistent sweep-and-prune index, stable tie ordering,
three-axis AABB rejection and static-static filtering. It is simple and general
for the modest CPU scale, with cheap coherent motion updates. Pathological
all-overlapping scenes remain quadratic. A simulation snapshot rebuilds its
index when definitions change; production runtime does not mutate the scene.

Plane contacts and sphere/sphere are analytic. Box/box uses 15-axis SAT and
reference/incident face clipping, reducing to at most four spread points.
Parallel round primitives use analytic Minkowski sums of an axial segment,
disk and sphere. Other convex combinations use project-owned support mappings,
GJK and EPA. Iteration/capacity exhaustion is a structured evaluation failure;
contacts are never silently discarded on nonconvergence.
Curved contacts generally have one point; cylinder/capsule parallel plane
contacts use two axial points. Cached world-space proximity and normal alignment
preserve impulses and contact lifetime; a pair hash avoids all-contact scans.
This is not persistent industrial CAD topology.

Buffers are owned by a simulation instance and allocated before stepping.
Capacity is explicit (2000 bodies, bounded contacts). Capacity and nonfinite
state failures stop the instance; reset is required. State rollback preserves
pre-step body state on failed steps. Solver caches are discarded by reset.

The broad-phase module also exposes bounded insertion, removal, motion update,
overlap query and pair enumeration. Serialization order is independent of this
index. Generated capsules retain the complete bounds height as their cylindrical
segment, so their spherical ends conservatively enclose the source geometry.

Generalized joint coordinates and anchor errors are sampled after integration,
at the same time as body poses. Contact penetration describes the contact solve
before that integration. Reaction magnitudes use net signed accumulated impulses,
not the sum of absolute corrections across iterations.
