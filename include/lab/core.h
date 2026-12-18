#ifndef LAB_CORE_H
#define LAB_CORE_H
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>

typedef uint64_t LabId;
#define LAB_DOCUMENT_VERSION 20
/* Phase 25B: a project with transient dynamics or phase-change records is written as LAB 21 (LAB 20 plus STRUCTURAL_DYNAMIC and
   THERMAL_PHASE lines); every
   other project stays LAB 20, so their files and hashes are unchanged. Both are read. */
#define LAB_DOCUMENT_VERSION_DYNAMIC 21
#define LAB_NAME_CAP 96
#define LAB_LIMIT 10000

typedef enum { LAB_OK, LAB_INVALID, LAB_NOT_FOUND, LAB_CONFLICT, LAB_MALFORMED,
    LAB_VERSION, LAB_OOM, LAB_INVARIANT, LAB_IO, LAB_REFERENCE_MISSING, LAB_REFERENCE_AMBIGUOUS, LAB_EVALUATION, LAB_FEM_MESH_FAILED, LAB_FEM_BAD_ELEMENT, LAB_FEM_SINGULAR, LAB_FEM_NONCONVERGENCE, LAB_FEM_INVALID_MATERIAL, LAB_FEM_RESULT_STALE, LAB_MESH_UNSUPPORTED, LAB_FLUID_NETWORK_NONCONVERGENCE, LAB_FLUID_SINGULAR_NETWORK, LAB_CFD_GRID_FAILED, LAB_CFD_INVALID_BOUNDARY, LAB_CFD_PRESSURE_NONCONVERGENCE, LAB_CFD_DIVERGED, LAB_CFD_CFL_EXCEEDED, LAB_CFD_MASS_IMBALANCE, LAB_CFD_STALE_RESULT, LAB_COMPUTE_BACKEND_UNAVAILABLE, LAB_GPU_ALLOCATION_FAILED, LAB_GPU_KERNEL_FAILED, LAB_GPU_UNSUPPORTED_OPERATION, LAB_CANCELLED, LAB_PROJECT_FORMAT_UNSUPPORTED, LAB_RESULT_FORMAT_UNSUPPORTED, LAB_NONLINEAR_NONCONVERGENCE, LAB_NONLINEAR_STEP_TOO_SMALL, LAB_NONLINEAR_MAX_ITERATIONS, LAB_NONLINEAR_INVALID_STATE, LAB_MATERIAL_RETURN_MAPPING_FAILED, LAB_CONTACT_NONCONVERGENCE, LAB_UNSUPPORTED_NONLINEAR_COMBINATION, LAB_TURBULENCE_NONCONVERGENCE, LAB_TURBULENCE_INVALID_STATE, LAB_TURBULENCE_WALL_RESOLUTION_INVALID, LAB_COMPRESSIBLE_INVALID_STATE, LAB_COMPRESSIBLE_NONCONVERGENCE, LAB_COMPRESSIBLE_CFL_EXCEEDED, LAB_COMPRESSIBLE_BOUNDARY_INVALID, LAB_COMPRESSIBLE_OUTSIDE_VALIDATED_REGIME, LAB_CHT_INTERFACE_MAPPING_FAILED, LAB_CHT_NONCONVERGENCE, LAB_FLUID_STRUCTURE_MAPPING_FAILED } LabCode;
typedef struct { LabCode code; LabId id; char message[192]; } LabResult;
const char *lab_code_name(LabCode code);
typedef enum { LAB_ERROR, LAB_WARN, LAB_INFO, LAB_DEBUG } LabLogLevel;
void lab_log(FILE *stream, LabLogLevel level, const char *message);

#include "lab/cad_types.h"
#include "lab/mechanics_types.h"
#include "lab/electrical_types.h"
#include "lab/thermal_types.h"
#include "lab/structural_types.h"
#include "lab/fluid_types.h"
#include "lab/verification_types.h"
#include "lab/requirement_types.h"
#include "lab/task_types.h"

typedef enum { LAB_GENERIC, LAB_PART, LAB_ASSEMBLY } LabEntityType;
typedef struct { LabId id, parent; LabEntityType type; char name[LAB_NAME_CAP]; } LabEntity;
typedef struct { double position[3], rotation[3], scale[3]; } LabTransform;
typedef struct { double size[3]; } LabBox;
typedef struct { double color[3]; bool visible; } LabDisplay;
typedef enum { LAB_TRANSFORM=1, LAB_GEOMETRY, LAB_DISPLAY } LabComponentType;
typedef struct {
    LabId entity;
    LabComponentType type;
    union { LabTransform transform; LabBox box; LabDisplay display; } value;
} LabComponent;
typedef struct { LabId id; bool acyclic; char name[LAB_NAME_CAP]; } LabGraph;
typedef struct { LabId id, graph, entity; } LabNode;
typedef struct { LabId id, node; char name[LAB_NAME_CAP]; } LabPort;
typedef struct { LabId id, from, to; } LabConnection;
typedef struct LabProject LabProject;
typedef struct LabEditor LabEditor;
/* Borrowed read-only views; invalidated by any editing/history/load operation. */
const LabProject *lab_project(const LabEditor *editor);
size_t lab_entity_count(const LabProject *project);
const LabEntity *lab_entity_at(const LabProject *project, size_t index);
const LabEntity *lab_entity(const LabProject *project, LabId id);
const LabComponent *lab_component(const LabProject *project, LabId id, LabComponentType type);
size_t lab_children(const LabProject *project, LabId parent, LabId *ids, size_t capacity);
LabId lab_next_id(const LabProject *project);
uint64_t lab_project_revision(const LabProject *project);
size_t lab_graph_count(const LabProject *project);
const LabGraph *lab_graph_at(const LabProject *project, size_t index);
size_t lab_node_count(const LabProject *project);
const LabNode *lab_node_at(const LabProject *project, size_t index);
size_t lab_port_count(const LabProject *project);
const LabPort *lab_port_at(const LabProject *project, size_t index);
size_t lab_connection_count(const LabProject *project);
const LabConnection *lab_connection_at(const LabProject *project, size_t index);
LabResult lab_validate(const LabProject *project);
LabTransform lab_transform_identity(void);

typedef enum { LAB_CREATE, LAB_DELETE, LAB_RENAME, LAB_SET_TRANSFORM, LAB_REPARENT,
    LAB_SET_BOX, LAB_SET_DISPLAY, LAB_GRAPH_CREATE, LAB_NODE_CREATE,
    LAB_PORT_CREATE, LAB_CONNECT, LAB_CREATE_PART, LAB_SET_PARAMETER, LAB_DELETE_PARAMETER,
    LAB_CREATE_FEATURE, LAB_EDIT_FEATURE, LAB_DELETE_FEATURE, LAB_ADD_ELEMENT,
    LAB_EDIT_ELEMENT, LAB_DELETE_ELEMENT, LAB_ADD_CONSTRAINT, LAB_EDIT_CONSTRAINT,
    LAB_DELETE_CONSTRAINT, LAB_SET_MATERIAL, LAB_SET_MATERIAL_PAIR, LAB_ASSIGN_MATERIAL,
    LAB_SET_RIGID_BODY, LAB_SET_COLLIDER, LAB_SET_JOINT, LAB_DELETE_JOINT, LAB_SET_ACTUATOR,
    LAB_CONFIGURE_SIMULATION, LAB_DELETE_MECHANICS,
    LAB_SET_ENET, LAB_SET_DEVICE, LAB_SET_TERMINAL, LAB_SET_SYMBOL, LAB_SET_WIRE,
    LAB_SET_CONTROLLER, LAB_SET_PIN, LAB_SET_SIGNAL, LAB_SET_LOGIC, LAB_SET_SENSOR,
    LAB_CONFIGURE_ELECTRICAL, LAB_DELETE_ELECTRICAL,
    LAB_SET_THERMAL_MATERIAL, LAB_SET_THERMAL_NODE, LAB_SET_THERMAL_CONNECTION,
    LAB_SET_THERMAL_BOUNDARY, LAB_SET_THERMAL_COUPLING, LAB_CONFIGURE_THERMAL, LAB_DELETE_THERMAL, LAB_SET_STRUCTURAL_MATERIAL, LAB_SET_STRUCTURAL_STUDY, LAB_SET_STRUCTURAL_REGION, LAB_SET_STRUCTURAL_BC, LAB_SET_STRUCTURAL_LOAD, LAB_SET_STRUCTURAL_PLASTIC,LAB_SET_STRUCTURAL_PROPERTY,LAB_SET_STRUCTURAL_NONLINEAR,LAB_SET_STRUCTURAL_PATH,LAB_SET_STRUCTURAL_CONTACT, LAB_SET_STRUCTURAL_SECTION, LAB_SET_STRUCTURAL_IDEALIZATION, LAB_SET_STRUCTURAL_BOUNDARY, LAB_SET_STRUCTURAL_SUBMODEL, LAB_DELETE_STRUCTURAL, LAB_SET_FLUID_MEDIUM, LAB_SET_FLUID_NODE, LAB_SET_FLUID_COMPONENT, LAB_SET_FLUID_STUDY, LAB_SET_FLUID_BC, LAB_SET_FLUID_INTERFACE, LAB_DELETE_FLUID, LAB_SET_THERMAL_FEM_STUDY, LAB_SET_THERMAL_FEM_BC, LAB_DELETE_THERMAL_FEM, LAB_SET_VERIFICATION, LAB_DELETE_VERIFICATION,
    LAB_SET_REQUIREMENT, LAB_DELETE_REQUIREMENT, LAB_SET_VARIANT, LAB_DELETE_VARIANT, LAB_PROMOTE_VARIANT,
    LAB_SET_TASK, LAB_DELETE_TASK, LAB_SET_STRUCTURAL_DYNAMIC, LAB_SET_THERMAL_PHASE } LabCommandKind;
typedef struct {
    LabCommandKind kind;
    LabId id, parent, other;
    LabEntityType entity_type;
    char name[LAB_NAME_CAP];
    LabTransform transform;
    LabBox box;
    LabDisplay display;
    bool acyclic;
    LabParameter parameter;
    LabFeature feature;
    LabSketchElement element;
    LabSketchConstraint constraint;
    LabMaterial material; LabMaterialPair pair; LabMaterialLink material_link;
    LabRigidBodyDefinition body; LabColliderDefinition collider; LabJointDefinition joint;
    LabActuatorDefinition actuator; LabSimulationSettings simulation;
    LabElectricalNet enet; LabElectricalDevice device; LabElectricalTerminal terminal;
    LabSchematicSymbol symbol; LabSchematicWire wire; LabControllerDefinition controller;
    LabControllerPin pin; LabDigitalSignal signal; LabLogicDevice logic;
    LabSensorDefinition sensor; LabElectricalSettings electrical;
    LabStructuralPlastic structural_plastic;
    LabStructuralProperty structural_property;
    LabStructuralNonlinear structural_nonlinear;LabStructuralDynamic structural_dynamic;
    LabStructuralPath structural_path;
    LabStructuralContact structural_contact;
    LabThermalMaterial thermal_material;LabThermalPhase thermal_phase;LabThermalNode thermal_node;
    LabThermalConnection thermal_connection;LabThermalBoundary thermal_boundary;
    LabThermalCoupling thermal_coupling;LabThermalSettings thermal_settings;
    LabStructuralBoundary structural_boundary;LabStructuralSubmodel structural_submodel;LabStructuralSection structural_section;LabStructuralIdealization structural_idealization;LabStructuralMaterial structural_material;LabStructuralStudy structural_study;LabStructuralRegion structural_region;LabStructuralBC structural_bc;LabStructuralLoad structural_load;
    LabFluidMedium fluid_medium;
    LabFluidNode fluid_node;
    LabFluidComponent fluid_component;
    LabFluidStudy fluid_study;
    LabVerificationDefinition verification;LabThermalFemStudy thermal_fem_study;LabThermalFemBC thermal_fem_bc;
    LabFluidBC fluid_bc;
    LabFluidInterface fluid_interface;
    LabTask task;
    LabRequirement requirement;LabVariant variant; /* LAB_PROMOTE_VARIANT: id = the variant, other = 1 keeps the former baseline as the variant "Baseline r<revision>" */
} LabCommand;
/* Editor owns project, transaction snapshot and history. NULL on allocation failure. */
LabEditor *lab_editor_create(void);
void lab_editor_destroy(LabEditor *editor);
/* Independent candidate editor; no runtime caches or history shared. */
LabEditor *lab_editor_fork(const LabEditor *source);
/* Validated atomic publication through Command Core; one undo entry. */
LabResult lab_editor_publish(LabEditor *live,const LabEditor *draft,uint64_t expected_revision);
LabResult lab_apply(LabEditor *editor, const LabCommand *command);
LabResult lab_begin(LabEditor *editor);
LabResult lab_commit(LabEditor *editor);
LabResult lab_rollback(LabEditor *editor);
LabResult lab_undo(LabEditor *editor);
LabResult lab_redo(LabEditor *editor);
bool lab_in_transaction(const LabEditor *editor);
/* Reentrant within the authoritative thread; cross-process exclusive ownership. */
int lab_project_writer_lock(const char *directory);
void lab_project_writer_unlock(int descriptor);
LabResult lab_save(const LabEditor *editor, const char *directory);
/* Successful load replaces project and clears history; failure leaves editor intact. */
LabResult lab_load(LabEditor *editor, const char *directory);
/* Same adapter used by the native console and labctl. */
LabResult lab_console(LabEditor *editor, const char *line, char *output, size_t capacity);
/* Runtime mechanics and experiment ownership are defined in simulation.h / experiment.h. */
#endif
