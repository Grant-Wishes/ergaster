#ifndef LAB_FLUID_TRANSFER_STORAGE_H
#define LAB_FLUID_TRANSFER_STORAGE_H
#include "lab/core.h"
/* Mandatory current result sidecar, including an explicit empty record. */
LabResult lab_fluid_transfer_io(const char *directory,bool read,LabFluidTransferEvidence *e,
 const LabProject *definition,LabId target,uint64_t mesh);
#endif
