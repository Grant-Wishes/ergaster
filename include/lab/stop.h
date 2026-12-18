#ifndef LAB_STOP_H
#define LAB_STOP_H
#include <stdbool.h>
/* Phase 24B-E. The cooperative stop of the loops that have no callback of their own: the incomplete and the direct factorizations, which can run for seconds on a large matrix. A solve worker
   (src/numerics/job.c) installs, for its own thread, the function that says whether the job was cancelled or its deadline passed; the loop polls lab_stop_requested() every few dozen rows, frees
   what it owns and returns LAB_CANCELLED. On any other thread nothing is installed and the answer is always false, so the synchronous paths and every test that links the factorizations alone
   (test_arc_toy) are unchanged and need nothing but this small object. */
typedef bool (*LabStopPoll)(void *user);
void lab_stop_install(LabStopPoll poll,void *user);     /* this thread only; NULL removes it */
bool lab_stop_requested(void);
#endif
