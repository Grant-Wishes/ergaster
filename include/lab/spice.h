#ifndef LAB_SPICE_H
#define LAB_SPICE_H
#include "lab/electrical.h"
/* Exclusive export (never overwrite); explicit supported-subset import is one
   transaction into a project with no electrical nets/devices. Source is read-only. */
LabResult lab_spice_export(const LabProject *project,const char *path);
LabResult lab_spice_import(LabEditor *editor,const char *path);
#endif
