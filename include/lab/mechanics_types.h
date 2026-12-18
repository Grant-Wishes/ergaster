#ifndef LAB_MECHANICS_TYPES_H
#define LAB_MECHANICS_TYPES_H
/* Persistent definitions only. SI units; no solver state or cached geometry. */
#define LAB_MECHANICS_VERSION 1
#define LAB_SOLVER_VERSION 1
typedef struct { LabId id; char name[96]; unsigned version; double density,color[3]; } LabMaterial;
typedef struct { LabId id,a,b; double static_friction,dynamic_friction,restitution; } LabMaterialPair;
typedef struct { LabId id,entity,material; } LabMaterialLink;
typedef enum { LAB_STATIC,LAB_DYNAMIC,LAB_KINEMATIC } LabMotionType;
typedef enum { LAB_MASS_AUTO,LAB_MASS_MANUAL } LabMassPolicy;
typedef enum { LAB_COLLIDER_PLANE,LAB_COLLIDER_SPHERE,LAB_COLLIDER_BOX,LAB_COLLIDER_CAPSULE,LAB_COLLIDER_CYLINDER } LabColliderType;
typedef struct {
    LabId id,entity; unsigned version,motion,mass_policy;
    double mass,center[3],inertia[6]; /* xx yy zz xy xz yz, COM body frame */
    double velocity[3],angular_velocity[3],linear_damping,angular_damping;
} LabRigidBodyDefinition;
typedef struct {
    LabId id,body; unsigned type,automatic;
    double center[3],size[3]; /* full box extents; sphere radius; capsule/cylinder radius, axial length */
} LabColliderDefinition;
typedef enum { LAB_JOINT_FIXED,LAB_JOINT_REVOLUTE,LAB_JOINT_PRISMATIC,LAB_JOINT_DISTANCE,LAB_JOINT_SPHERICAL } LabJointType;
typedef struct {
    LabId id,a,b,reference_a,reference_b; /* body B=0: world; references=0: entity origin */
    unsigned type,limited; double anchor_a[3],anchor_b[3],axis[3],lower,upper,distance,damping;
} LabJointDefinition;
typedef enum { LAB_ACTUATOR_TORQUE,LAB_ACTUATOR_FORCE,LAB_ACTUATOR_VELOCITY,LAB_ACTUATOR_SERVO } LabActuatorType;
typedef struct { LabId id,joint; unsigned type; double target,maximum,gain; } LabActuatorDefinition;
typedef struct {
    LabId id; unsigned version,iterations; double dt,gravity[3],slop,bias,restitution_threshold;
    unsigned integration,substeps; /* 0 semi-implicit; 1 smooth midpoint when no constraints/colliders; 0/1 substeps = one */
    double maximum_rotation; /* rad/substep; 0 disables deterministic angular subdivision */
} LabSimulationSettings;
#endif
