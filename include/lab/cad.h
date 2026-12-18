#ifndef LAB_CAD_H
#define LAB_CAD_H
#include "lab/core.h"
#include "lab/geometry.h"
size_t lab_feature_count(const LabProject *p);
const LabFeature *lab_feature_at(const LabProject *p,size_t index);
const LabFeature *lab_feature(const LabProject *p,LabId id);
size_t lab_parameter_count(const LabProject *p);
const LabParameter *lab_parameter_at(const LabProject *p,size_t index);
const LabParameter *lab_parameter(const LabProject *p,LabId id);
size_t lab_element_count(const LabProject *p);
const LabSketchElement *lab_element_at(const LabProject *p,size_t index);
const LabSketchElement *lab_element(const LabProject *p,LabId id);
size_t lab_constraint_count(const LabProject *p);
const LabSketchConstraint *lab_constraint_at(const LabProject *p,size_t index);
const LabSketchConstraint *lab_constraint(const LabProject *p,LabId id);
LabExpressionResult lab_project_expression(const LabProject *p,LabId part,const char *expression,LabUnitKind kind);
LabResult lab_parameter_value(const LabProject *p,LabId parameter,LabQuantity *out);
unsigned lab_element_value_count(LabElementType type);
LabUnitKind lab_element_value_kind(LabElementType type,unsigned slot);
void lab_history_limits(LabEditor *editor,size_t entries,size_t bytes);
size_t lab_history_entries(const LabEditor *editor);
size_t lab_history_bytes(const LabEditor *editor);
const char *lab_feature_type_name(LabFeatureType type);
/* An ID the element of a face reference may carry: a sketch element, or a fillet or chamfer constraint (the face its corner makes). */
bool lab_cad_face_element(const LabProject *p,LabId id);
#endif
