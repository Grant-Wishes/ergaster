#ifndef LAB_BROADPHASE_H
#define LAB_BROADPHASE_H
#include "lab/simulation.h"
typedef struct LabBroadphase LabBroadphase;
/* Fixed capacity. Handles are valid until removal, then may be reused. No allocation during updates/queries. */
LabBroadphase *lab_broadphase_create(size_t capacity);
void lab_broadphase_destroy(LabBroadphase *b);
LabResult lab_broadphase_insert(LabBroadphase *b,LabId id,LabAabb bounds,size_t *handle);
LabResult lab_broadphase_remove(LabBroadphase *b,size_t handle);
LabResult lab_broadphase_update(LabBroadphase *b,size_t handle,LabAabb bounds);
LabResult lab_broadphase_query(LabBroadphase *b,LabAabb bounds,LabId *ids,size_t capacity,size_t *count);
typedef bool (*LabBroadphasePair)(void *context,LabId a,LabId b);
LabResult lab_broadphase_pairs(LabBroadphase *b,LabBroadphasePair pair,void *context);
size_t lab_broadphase_bytes(const LabBroadphase *b);
#endif
