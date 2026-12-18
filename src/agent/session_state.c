#include "agent_internal.h"
#include "internal.h"
#include <stdio.h>
#include <string.h>

/* Phase 24A. The one place that writes the state of an agent session. A session reviews ONE candidate: it is open (READY, RUNNING, AWAITING_REVIEW) until its draft is applied,
   rejected or abandoned, and then it is finished for good. APPLIED, REJECTED, CANCELLED and ENDED (a provider failure or an exhausted budget) are terminal: nothing leaves them, so the
   history a client reads says what happened (before this module `session.cancel`, `draft.discard`, `draft.create` and the budget timer all rewrote an APPLIED session).
   Every caller asks for an event; a refused event returns LAB_CONFLICT "INVALID_SESSION_STATE: ..." and leaves the session untouched. The table is the specification: docs/AGENT_SESSIONS.md. */
enum {NO=-1,STAY=-2};
static const signed char table[AGENT_STATE_COUNT][AGENT_EVENT_COUNT]={
 /*                      CREATE EDIT START           FINAL                     COMMIT          DISCARD         CANCEL          END          SIM_FAILED DISCONNECT */
 [AGENT_READY]         ={STAY,  STAY, AGENT_RUNNING, NO,                       AGENT_APPLIED,  AGENT_REJECTED, AGENT_CANCELLED,AGENT_ENDED, STAY,      STAY},
 [AGENT_RUNNING]       ={STAY,  STAY, NO,            AGENT_AWAITING_REVIEW,    AGENT_APPLIED,  AGENT_REJECTED, AGENT_CANCELLED,AGENT_ENDED, STAY,      STAY},
 [AGENT_AWAITING_REVIEW]={STAY, STAY, NO,            NO,                       AGENT_APPLIED,  AGENT_REJECTED, AGENT_CANCELLED,AGENT_ENDED, NO,        NO},
 [AGENT_APPLIED]       ={NO,    NO,   NO,            NO,                       NO,             NO,             NO,             NO,          NO,        NO},
 [AGENT_REJECTED]      ={NO,    NO,   NO,            NO,                       NO,             NO,             NO,             NO,          NO,        NO},
 [AGENT_CANCELLED]     ={NO,    NO,   NO,            NO,                       NO,             NO,             NO,             NO,          NO,        NO},
 [AGENT_ENDED]         ={NO,    NO,   NO,            NO,                       NO,             NO,             NO,             NO,          NO,        NO},
};
static const char *const state_names[AGENT_STATE_COUNT]={"READY","RUNNING","AWAITING_REVIEW","APPLIED","REJECTED","CANCELLED","ENDED"};
static const char *const event_names[AGENT_EVENT_COUNT]={"draft.create","edit","provider start","provider final","draft.commit","draft.discard","session.cancel","end of the session","simulation failure","disconnect"};
const char *agent_state_name(AgentState state){return (unsigned)state<AGENT_STATE_COUNT?state_names[state]:"UNKNOWN";}
bool agent_state_terminal(AgentState state){return state>=AGENT_APPLIED;}
/* The wire value of `status`: the state, the advisory notice of an open READY/RUNNING session, or the reason an ended session carries. */
static void publish(AgentSession *s){
 const char *text=state_names[s->state];
 if(s->state==AGENT_ENDED)text=s->reason[0]?s->reason:"ENDED";
 else if((s->state==AGENT_READY||s->state==AGENT_RUNNING)&&s->notice==AGENT_NOTICE_SIMULATION_FAILED)text="SIMULATION_FAILED";
 else if((s->state==AGENT_READY||s->state==AGENT_RUNNING)&&s->notice==AGENT_NOTICE_DISCONNECTED)text="DISCONNECTED_TRANSACTION_ROLLED_BACK";
 snprintf(s->status,sizeof s->status,"%s",text);
 s->cancelled=s->state==AGENT_CANCELLED;
}
void agent_session_init(AgentSession *s){s->state=AGENT_READY;s->notice=AGENT_NOTICE_NONE;s->reason[0]=0;publish(s);}
LabResult agent_session_can(const AgentSession *s,AgentEvent event){
 if((unsigned)s->state>=AGENT_STATE_COUNT||(unsigned)event>=AGENT_EVENT_COUNT)return lab_result(LAB_INVARIANT,0,"INVALID_SESSION_STATE: unknown state or event");
 if(table[s->state][event]!=NO)return lab_result(LAB_OK,0,"transition allowed");
 char message[192];
 if(agent_state_terminal(s->state))snprintf(message,sizeof message,"INVALID_SESSION_STATE: %.24s refused, the session is %.40s and finished; its outcome is final (open a new session for another candidate)",event_names[event],s->state==AGENT_ENDED?s->reason:state_names[s->state]);
 else snprintf(message,sizeof message,"INVALID_SESSION_STATE: %.24s is not allowed while the session is %.20s",event_names[event],state_names[s->state]);
 return lab_result(LAB_CONFLICT,0,message);
}
LabResult agent_session_move(AgentSession *s,AgentEvent event,const char *reason){
 LabResult r=agent_session_can(s,event);if(r.code)return r;
 signed char next=table[s->state][event];
 if(event==AGENT_EVENT_SIMULATION_FAILED||event==AGENT_EVENT_DISCONNECTED){s->notice=event==AGENT_EVENT_DISCONNECTED?AGENT_NOTICE_DISCONNECTED:AGENT_NOTICE_SIMULATION_FAILED;publish(s);return r;}
 if(next!=STAY){s->state=(AgentState)next;s->notice=AGENT_NOTICE_NONE;if(s->state==AGENT_ENDED)snprintf(s->reason,sizeof s->reason,"%.63s",reason&&reason[0]?reason:"ENDED");publish(s);}
 return r;
}
