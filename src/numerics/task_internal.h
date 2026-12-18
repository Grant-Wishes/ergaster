#ifndef LAB_TASK_INTERNAL_H
#define LAB_TASK_INTERNAL_H
#include "lab/task.h"
/* Phase 24C. Shared by task_state.c, task_journal.c, task_model.c and task_persistence.c; not a public contract. */
LabResult lab_task_run_move(LabTaskRun *run,LabTaskEvent event,LabTaskReason reason);   /* the only writer of the state of a run (task_state.c) */
bool lab_task_run_restore(LabTaskRun *run,unsigned state);                              /* the loader's way in, validated */
#endif
