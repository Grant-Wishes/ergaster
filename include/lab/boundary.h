#ifndef LAB_BOUNDARY_H
#define LAB_BOUNDARY_H
#include "lab/reduced_structural.h"
typedef struct {LabVec3 force,moment;} LabResultant;
typedef struct {LabResultant requested,applied,reaction;double force_error,moment_error,measure,equilibrium_force,equilibrium_moment;size_t nodes;} LabBoundaryEvidence;
typedef struct {LabId region,source;double lo[3],hi[3];unsigned support;} LabBoundaryZone;
LabResult lab_boundary_zones(const LabStructuralResult *r,LabBoundaryZone *zones,size_t capacity,size_t *count);
unsigned lab_boundary_zone_at(const LabBoundaryZone *zones,size_t count,LabId region,LabVec3 point);
double lab_boundary_rigid_residual(const LabVec3 *points,const double *weights,const double *displacements,size_t count);
typedef enum {LAB_HOTSPOT_UNCLASSIFIED,LAB_HOTSPOT_GLOBAL,LAB_HOTSPOT_LOAD,LAB_HOTSPOT_SUPPORT,LAB_HOTSPOT_NOTCH,LAB_HOTSPOT_CUT} LabHotspotClass;
const char *lab_hotspot_name(LabHotspotClass value);
const LabStructuralBoundary *lab_boundary_for_source(const LabProject *p,LabId source);
/* Consistent quadrature, never arbitrary equal nodal splitting. */
LabResult lab_boundary_load(const LabStructuralResult *r,const LabStructuralLoad *load,const LabStructuralBoundary *boundary,double *force,LabBoundaryEvidence *evidence);
LabResult lab_boundary_select(const LabStructuralResult *r,LabId source,unsigned char *selected);
LabResult lab_boundary_support(const LabStructuralBoundary *boundary,const LabStructuralBC *bc,const LabVec3 *nodes,size_t count,unsigned components,const unsigned char *selected,unsigned char *fixed,double *u);
LabResultant lab_resultant(const LabVec3 *nodes,size_t count,unsigned components,const double *values,const unsigned char *selected,LabVec3 reference);
LabResult lab_boundary_inspect(const LabStructuralResult *r,LabId boundary,LabBoundaryEvidence *out);
/* Region ownership is tied to a real source selection plus its explicit physical reach. */
LabHotspotClass lab_boundary_classify(const LabStructuralResult *r,LabId region,LabVec3 point,LabId *source);
/* Does the point lie in a tetrahedron that carries a node of the artificial (cut) boundary of a submodel? */
bool lab_boundary_cut_owner(const LabStructuralResult *r,LabId region,LabVec3 point);
LabResult lab_boundary_mode_participation(const LabStructuralResult *r,unsigned mode,double *load,double *support,double *structural);
#endif
