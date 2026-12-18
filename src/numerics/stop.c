#include "lab/stop.h"
/* Phase 24B-E. See stop.h. The only state is per thread. */
static _Thread_local LabStopPoll poll_function;
static _Thread_local void *poll_user;
void lab_stop_install(LabStopPoll poll,void *user){poll_function=poll;poll_user=user;}
bool lab_stop_requested(void){return poll_function&&poll_function(poll_user);}
