#ifndef LAB_SPD_STORAGE_H
#define LAB_SPD_STORAGE_H
#include "lab/spd.h"
#include "binary_stream.h"
/* 53 portable words, shared by structural results and refinement evidence. */
void lab_spd_evidence_stream(LabBinaryStream *stream,LabSpdEvidence *evidence);
#endif
