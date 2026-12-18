#ifndef LAB_SUBMODEL_H
#define LAB_SUBMODEL_H
#include "lab/boundary.h"
#define LAB_SUBMODEL_TRANSFER_VERSION 4u
typedef struct {unsigned incident_branches;double projection_residual,correction,core_radius,weight;} LabJunctionEvidence;
LabResult lab_submodel_junction(const LabStructuralResult *global,LabId region,LabVec3 point,LabVec3 original,LabVec3 *out,LabJunctionEvidence *evidence);
typedef struct LabSubmodelEvidence {
 LabId definition,global_study;uint64_t global_revision,global_mesh_hash,global_definition_hash,transfer_hash;
 unsigned version;size_t mapped_nodes;double maximum_offset,mapping_seconds;
 LabResultant local_interface[2],global_interface[2];double force_discrepancy[2],moment_discrepancy[2];
 bool interface_measured[2],balanced;
 /* Diagnostic only: competing nonparallel shell-wall reconstructions, in metres. */
 size_t junction_nodes;double maximum_mapping_disagreement;
 size_t projected_nodes,released_dofs;unsigned maximum_incident_branches,cut_policy;
 double interface_work[2];LabResultant interface_traction[2];
 double maximum_projection_residual,maximum_projection_correction,maximum_junction_radius;
 double cut_zone_fraction[2];bool discrete_interface[2];
 LabResultant centroid_interface[2];
} LabSubmodelEvidence;
const char *lab_submodel_diagnostic_status(const LabSubmodelEvidence *evidence);
const LabStructuralSubmodel *lab_submodel_for_study(const LabProject *p,LabId study);
uint64_t lab_submodel_parent_hash(const LabProject *p,LabId study);
/* Flat rectangular Shell: bilinear u0 + theta x (P-P_mid); Beam: linear generalized fields.
   Only points inside the parent footprint/section are accepted. No nearest-node fallback. */
LabResult lab_submodel_map_diagnostic(const LabStructuralResult *global,LabId region,LabVec3 point,double tolerance,LabVec3 *u,double *offset,double *disagreement,bool *junction);
LabResult lab_submodel_map_point(const LabStructuralResult *global,LabId region,LabVec3 point,double tolerance,LabVec3 *u,double *offset);
LabResult lab_submodel_apply(const LabProject *p,const LabStructuralResult *global,LabStructuralResult *local,unsigned char *fixed);
LabResult lab_submodel_equilibrium(const LabStructuralResult *global,LabStructuralResult *local);
LabResult lab_submodel_solve(const LabProject *p,LabCadCache *cad,LabId submodel,const LabStructuralResult *global,LabComputeBackend backend,LabComputeCancel cancel,void *user,LabStructuralResult **out);
/* Internal solver entry; ordinary local-study solve refuses missing parent data. */
LabResult lab_structural_solve_submodel(const LabProject *p,LabCadCache *cad,LabId study,const LabStructuralResult *global,LabComputeBackend backend,LabComputeCancel cancel,void *user,LabStructuralResult **out);
LabResult lab_submodel_storage(LabStructuralResult *r,const char *directory,bool read);
LabResult lab_submodel_verify(const LabStructuralResult *const *results,size_t count,unsigned metric,const double lo[3],const double hi[3],double tolerance,LabVerificationStudy *study,LabNumericalEvidence *evidence);
/* NumericalEvidence of ONE stress classification line at a fixed physical position across refined local results (metric 4: equivalent
   stress of membrane + in-plane bending, the larger face; metric 5: equivalent stress of the membrane). `axial` points away from the load/support
   discontinuity (wall frame, shared-face ownership). The line is the same in every level; the series is classified like a stress (CONVERGED,
   HOTSPOT_SENSITIVE, SINGULARITY_SUSPECTED, UNVERIFIED) and carries no moving-maximum logic. */
LabResult lab_submodel_verify_scl(const LabStructuralResult *const *results,size_t count,unsigned metric,const double start[3],const double end[3],const double axial[3],double tolerance,LabVerificationStudy *study,LabNumericalEvidence *evidence);
#endif
