#ifndef LAB_INTERNAL_H
#define LAB_INTERNAL_H
#include "lab/core.h"
#define LAB_TABLES(X) X(structural_submodels,LabStructuralSubmodel) X(structural_boundaries,LabStructuralBoundary) X(entities,LabEntity) X(components,LabComponent) X(graphs,LabGraph) X(nodes,LabNode) X(ports,LabPort) X(connections,LabConnection) X(parameters,LabParameter) X(features,LabFeature) X(elements,LabSketchElement) X(constraints,LabSketchConstraint) X(materials,LabMaterial) X(material_pairs,LabMaterialPair) X(material_links,LabMaterialLink) X(bodies,LabRigidBodyDefinition) X(colliders,LabColliderDefinition) X(joints,LabJointDefinition) X(actuators,LabActuatorDefinition) X(settings,LabSimulationSettings) X(enets,LabElectricalNet) X(devices,LabElectricalDevice) X(terminals,LabElectricalTerminal) X(symbols,LabSchematicSymbol) X(wires,LabSchematicWire) X(controllers,LabControllerDefinition) X(pins,LabControllerPin) X(signals,LabDigitalSignal) X(logic,LabLogicDevice) X(sensors,LabSensorDefinition) X(esettings,LabElectricalSettings) X(thermal_materials,LabThermalMaterial) X(thermal_nodes,LabThermalNode) X(thermal_connections,LabThermalConnection) X(thermal_boundaries,LabThermalBoundary) X(thermal_couplings,LabThermalCoupling) X(thermal_settings,LabThermalSettings) X(structural_sections,LabStructuralSection) X(structural_idealizations,LabStructuralIdealization) X(structural_materials,LabStructuralMaterial) X(structural_studies,LabStructuralStudy) X(structural_regions,LabStructuralRegion) X(structural_bcs,LabStructuralBC) X(structural_loads,LabStructuralLoad) X(structural_plastics,LabStructuralPlastic) X(structural_properties,LabStructuralProperty) X(structural_nonlinears,LabStructuralNonlinear) X(structural_dynamics,LabStructuralDynamic) X(thermal_phases,LabThermalPhase) X(structural_paths,LabStructuralPath) X(structural_contacts,LabStructuralContact) X(fluid_mediums,LabFluidMedium) X(fluid_nodes,LabFluidNode) X(fluid_components,LabFluidComponent) X(fluid_studys,LabFluidStudy) X(fluid_bcs,LabFluidBC) X(fluid_interfaces,LabFluidInterface) X(thermal_fem_studys,LabThermalFemStudy) X(thermal_fem_bcs,LabThermalFemBC) X(verification_studys,LabVerificationDefinition) X(requirements,LabRequirement) X(variants,LabVariant) X(tasks,LabTask)
typedef enum { LAB_ID_ENTITY=1,LAB_ID_GRAPH,LAB_ID_NODE,LAB_ID_PORT,LAB_ID_CONNECTION,LAB_ID_PARAMETER,LAB_ID_FEATURE,LAB_ID_ELEMENT,LAB_ID_CONSTRAINT, LAB_ID_MATERIAL, LAB_ID_PAIR, LAB_ID_MATERIAL_LINK, LAB_ID_BODY, LAB_ID_COLLIDER, LAB_ID_JOINT, LAB_ID_ACTUATOR, LAB_ID_SETTINGS, LAB_ID_ENET, LAB_ID_DEVICE, LAB_ID_TERMINAL, LAB_ID_SYMBOL, LAB_ID_WIRE, LAB_ID_CONTROLLER, LAB_ID_PIN, LAB_ID_SIGNAL, LAB_ID_LOGIC, LAB_ID_SENSOR, LAB_ID_ESETTINGS, LAB_ID_TMAT, LAB_ID_TNODE, LAB_ID_TCONNECTION, LAB_ID_TBOUNDARY, LAB_ID_TCOUPLING, LAB_ID_TSETTINGS, LAB_ID_SSECTION,LAB_ID_SIDEALIZATION,LAB_ID_SMATERIAL,LAB_ID_SSTUDY,LAB_ID_SREGION,LAB_ID_SBC,LAB_ID_SLOAD,LAB_ID_SPLASTIC,LAB_ID_SPROPERTY,LAB_ID_SNONLINEAR,LAB_ID_SPATH,LAB_ID_SCONTACT, LAB_ID_FMEDIUM, LAB_ID_FNODE, LAB_ID_FCOMPONENT, LAB_ID_FSTUDY, LAB_ID_FBC,LAB_ID_FINTERFACE,LAB_ID_TFSTUDY,LAB_ID_TFBC,LAB_ID_SBOUNDARY,LAB_ID_SSUBMODEL,LAB_ID_VERIFICATION,LAB_ID_REQUIREMENT,LAB_ID_VARIANT,LAB_ID_TASK,LAB_ID_SDYNAMIC,LAB_ID_TPHASE } LabIdKind;
typedef struct { LabId id; LabIdKind kind; size_t index,component[3]; } LabIndexEntry;
struct LabProject {
    LabIndexEntry *index; size_t index_capacity; uint64_t revision;
    LabId next_id;
#define TABLE(name,type) type *name; size_t name##_count;
    LAB_TABLES(TABLE)
#undef TABLE
};
typedef struct LabSnapshot { LabProject project; struct LabSnapshot *next; } LabSnapshot;
/* Phase 24C. The task journal (task_types.h): runs and attempts, owned by the EDITOR - not cloned into snapshots, drafts or jobs, never in the history, never part of the revision. `pending` and
   `has_pending` are the definition line of a run while a manifest is being read. */
typedef struct {LabTaskRun *runs;size_t run_count;LabTaskAttempt *attempts;size_t attempt_count;uint64_t serial;LabTask pending;bool has_pending;unsigned result_read;double (*clock)(void *user);void *clock_user;} LabTaskJournal;
/* Phase 24D. The store of the results of the project (result_store.h): owned by the EDITOR like the journal, behind a pointer so that a save of a const editor can update its bookkeeping. */
typedef struct LabResultStore LabResultStore;
struct LabEditor { LabProject project; LabSnapshot *undo, *redo, *transaction; bool changed; size_t history_limit,history_byte_limit; uint64_t revision; LabTaskJournal journal; LabResultStore *results; };
LabResultStore *lab_results_create(void);
void lab_results_free(LabResultStore *s);
LabResult lab_results_check(const LabResultStore *s);
void lab_results_loaded(LabResultStore *s,const char *directory,uint64_t revision,uint64_t journal);
LabResult lab_results_publish(const LabResultStore *s,const char *directory);
void lab_results_committed(LabResultStore *s,const char *directory,uint64_t revision,uint64_t journal);
void lab_results_mark_new(LabResultStore *s,uint64_t revision);
void lab_task_journal_free(LabTaskJournal *journal);
LabResult lab_result(LabCode code, LabId id, const char *message);
void lab_project_free(LabProject *p);
uint64_t lab_definition_hash(const LabProject *p);
bool lab_project_clone(LabProject *dst, const LabProject *src);
void lab_history_free(LabSnapshot *s);
#define DECLARE_APPEND(name,type) LabResult lab_append_##name(LabProject *project,const type *item);
LAB_TABLES(DECLARE_APPEND)
#undef DECLARE_APPEND
LabResult lab_reindex(LabProject *p);
const LabIndexEntry *lab_index(const LabProject *p,LabId id);
LabResult lab_cad_validate(const LabProject *p);
LabResult lab_cad_mutate(LabProject *p,const LabCommand *command);
LabResult lab_mechanics_validate(const LabProject *p);
LabResult lab_mechanics_mutate(LabProject *p,const LabCommand *c);
LabResult lab_electrical_validate(const LabProject *p);
LabResult lab_electrical_mutate(LabProject *p,const LabCommand *c);
LabResult lab_requirement_validate(const LabProject *p);
LabResult lab_requirement_mutate(LabProject *p,const LabCommand *c);
LabResult lab_task_validate(const LabProject *p);
LabResult lab_task_mutate(LabProject *p,const LabCommand *c);
LabResult lab_verification_validate(const LabProject *p);
LabResult lab_verification_mutate(LabProject *p,const LabCommand *c);
LabResult lab_thermal_fem_validate(const LabProject *p);
LabResult lab_thermal_fem_mutate(LabProject *p,const LabCommand *c);
LabResult lab_thermal_validate(const LabProject *p);
LabResult lab_thermal_mutate(LabProject *p,const LabCommand *c);
LabResult lab_fluid_validate(const LabProject *p);
LabResult lab_fluid_mutate(LabProject *p,const LabCommand *c);
LabResult lab_structural_validate(const LabProject *p);
LabResult lab_structural_mutate(LabProject *p,const LabCommand *c);
void lab_history_trim(LabEditor *e);
size_t lab_project_bytes(const LabProject *p);
bool lab_name_valid(const char *name);
#endif
