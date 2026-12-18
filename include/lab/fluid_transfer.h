#ifndef LAB_FLUID_TRANSFER_H
#define LAB_FLUID_TRANSFER_H
#include "lab/cfd.h"
#include "lab/thermal_fem.h"

typedef struct {
 LabFluidTransferEvidence evidence;
 size_t nodes;
 double *force,*heat; /* owned nodal N and W; immutable after successful map */
} LabFluidMappedLoad;
/* Supported exterior planar CFD walls must coincide with a complete semantic
   CAD surface. Midpoint traction quadrature preserves force and first moment.
   Reference pressure is subtracted before force transfer. No moving FSI. */
LabResult lab_cfd_map_surface(const LabCfd *c,const LabProject *p,LabCadCache *cad,
 LabId interface_id,LabFluidMappedLoad **out);
void lab_fluid_mapped_destroy(LabFluidMappedLoad *load);
LabResult lab_cfd_transfer_structure(const LabCfd *c,const LabProject *p,
 LabCadCache *cad,LabId interface_id,LabComputeBackend backend,
 LabStructuralResult **out,LabFluidTransferEvidence *evidence);
LabResult lab_cfd_transfer_heat(const LabCfd *c,const LabProject *p,
 LabCadCache *cad,LabId interface_id,LabComputeBackend backend,
 LabThermalFemResult **out,LabFluidTransferEvidence *evidence);
#endif
