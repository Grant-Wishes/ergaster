#ifndef LAB_MECHANICS_H
#define LAB_MECHANICS_H
#include "lab/evaluate.h"
#define LAB_MECHANICS_ACCESSORS(X) \
 X(material,LabMaterial) X(material_pair,LabMaterialPair) X(material_link,LabMaterialLink) \
 X(body,LabRigidBodyDefinition) X(collider,LabColliderDefinition) X(joint,LabJointDefinition) \
 X(actuator,LabActuatorDefinition) X(settings,LabSimulationSettings)
#define DECL(n,t) size_t lab_##n##_count(const LabProject *p); const t *lab_##n##_at(const LabProject *p,size_t i); const t *lab_##n(const LabProject *p,LabId id);
LAB_MECHANICS_ACCESSORS(DECL)
#undef DECL
LabSimulationSettings lab_simulation_preset(unsigned preset);
LabMaterialPair lab_material_interaction(const LabProject *p,LabId a,LabId b);
LabId lab_entity_material(const LabProject *p,LabId entity);
typedef struct { double volume,mass; LabVec3 center; double inertia[9]; bool analytic; double tolerance; } LabMassProperties;
/* Owned output has no allocations. Geometry integration is independent of render quality. */
LabResult lab_mass_properties(const LabProject *p,LabCadCache *cache,const LabRigidBodyDefinition *body,LabMassProperties *out);
#endif
