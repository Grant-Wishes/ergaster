#include "lab/task.h"
#include "internal.h"
#include "task_internal.h"
#include <stdio.h>
#include <string.h>

/* Phase 24C. The state machine of a task, in the style of the sessions of Phase 24A (src/agent/session_state.c): ONE table, ONE writer. Only this file assigns the state of a run (the table
   below is the specification; docs/TASKS.md explains each row); the journal, the engine, the API and the loader ask for an event and never write a state themselves (a source test enforces it).
   A refused event returns LAB_CONFLICT "INVALID_TASK_STATE: ..." and changes nothing. Terminal states (NO_SOLUTION, CANCELLED, ACCEPTED, REJECTED) never leave: a task is run once, and "run
   again" is a copy of the template (a new task), so that what a finished run says stays what happened.
   `-` refused, STAY allowed with the state unchanged (the call has its own effect), a state name is the result. */
enum {NO=-1,STAY=-2};
static const signed char table[LAB_TASK_STATES][LAB_TASK_EVENTS]={
 /*                         EDIT  RUN               CLAIM             ATTEMPT PROPOSE                 NO_SOLUTION          CANCEL               ACCEPT              REJECT              DELETE */
 [LAB_TASK_DRAFT]         ={STAY, LAB_TASK_RUNNING, LAB_TASK_RUNNING, NO,     NO,                     NO,                  NO,                  NO,                 NO,                 STAY},
 [LAB_TASK_RUNNING]       ={NO,   NO,               NO,               STAY,   LAB_TASK_PROPOSAL_READY,LAB_TASK_NO_SOLUTION,LAB_TASK_CANCELLED, NO,                 NO,                 NO},
 [LAB_TASK_PROPOSAL_READY]={NO,   NO,               NO,               NO,     NO,                     NO,                  NO,                  LAB_TASK_ACCEPTED,  LAB_TASK_REJECTED,  STAY},
 [LAB_TASK_NO_SOLUTION]   ={NO,   NO,               NO,               NO,     NO,                     NO,                  NO,                  NO,                 NO,                 STAY},
 [LAB_TASK_CANCELLED]     ={NO,   NO,               NO,               NO,     NO,                     NO,                  NO,                  NO,                 NO,                 STAY},
 [LAB_TASK_ACCEPTED]      ={NO,   NO,               NO,               NO,     NO,                     NO,                  NO,                  NO,                 NO,                 STAY},
 [LAB_TASK_REJECTED]      ={NO,   NO,               NO,               NO,     NO,                     NO,                  NO,                  NO,                 NO,                 STAY},
};
static const char *const state_names[LAB_TASK_STATES]={"DRAFT","RUNNING","PROPOSAL_READY","NO_SOLUTION","CANCELLED","ACCEPTED","REJECTED"};
static const char *const event_names[LAB_TASK_EVENTS]={"edit","run","claim","attempt","propose","no solution","cancel","accept","reject","delete"};
static const char *const reason_names[LAB_TASK_REASONS]={"NONE","SEARCH_COMPLETE","BUDGET_EXHAUSTED","TIME_EXHAUSTED","NO_ADMISSIBLE_POINT","NOT_DETERMINABLE","CANCELLED_BY_USER","INTERRUPTED","CLIENT_CLOSED","BASELINE_ADMISSIBLE"};
static const char *const end_names[LAB_TASK_ENDS]={"NONE","OPTIMUM","BRACKETED","FRONTIER","LOCAL"};
const char *lab_task_state_name(LabTaskState s){return (unsigned)s<LAB_TASK_STATES?state_names[s]:"UNKNOWN";}
const char *lab_task_event_name(LabTaskEvent e){return (unsigned)e<LAB_TASK_EVENTS?event_names[e]:"unknown";}
const char *lab_task_reason_name(LabTaskReason r){return (unsigned)r<LAB_TASK_REASONS?reason_names[r]:"UNKNOWN";}
const char *lab_task_end_name(LabTaskEnd e){return (unsigned)e<LAB_TASK_ENDS?end_names[e]:"UNKNOWN";}
const char *lab_task_engine_name(unsigned engine){return engine==LAB_TASK_ENGINE_LOCAL?"local":engine==LAB_TASK_ENGINE_EXTERNAL?"external":"unknown";}
const char *lab_task_sense_name(unsigned sense){return sense==LAB_TASK_REACH?"reach":sense==LAB_TASK_MINIMIZE?"minimize":sense==LAB_TASK_MAXIMIZE?"maximize":"unknown";}
bool lab_task_state_terminal(LabTaskState s){return s>=LAB_TASK_NO_SOLUTION;}

LabResult lab_task_can(LabTaskState state,LabTaskEvent event){
 if((unsigned)state>=LAB_TASK_STATES||(unsigned)event>=LAB_TASK_EVENTS)return lab_result(LAB_INVARIANT,0,"INVALID_TASK_STATE: unknown state or event");
 if(table[state][event]!=NO)return lab_result(LAB_OK,0,"transition allowed");
 char message[192];
 if(lab_task_state_terminal(state))snprintf(message,sizeof message,"INVALID_TASK_STATE: %.16s refused, the task is %.16s and finished; its outcome is final (copy the task to run it again)",event_names[event],state_names[state]);
 else snprintf(message,sizeof message,"INVALID_TASK_STATE: %.16s is not allowed while the task is %.16s",event_names[event],state_names[state]);
 return lab_result(LAB_CONFLICT,0,message);
}
LabTaskState lab_task_next(LabTaskState state,LabTaskEvent event){
 if((unsigned)state>=LAB_TASK_STATES||(unsigned)event>=LAB_TASK_EVENTS||table[state][event]==NO)return LAB_TASK_STATES;
 return table[state][event]==STAY?state:(LabTaskState)table[state][event];
}
/* The one writer. `reason` is recorded with the event that ends a run (PROPOSE, NO_SOLUTION, CANCEL). */
LabResult lab_task_run_move(LabTaskRun *run,LabTaskEvent event,LabTaskReason reason){
 LabResult r=lab_task_can((LabTaskState)run->state,event);if(r.code)return r;
 signed char next=table[run->state][event];
 if(next!=STAY){run->state=(unsigned)next;run->reason=(unsigned)reason;}
 return r;
}
/* The loader's way in: a state read from a manifest is assigned here, validated, and nowhere else. */
bool lab_task_run_restore(LabTaskRun *run,unsigned state){
 if(state>=LAB_TASK_STATES)return false;
 run->state=state;return true;
}
