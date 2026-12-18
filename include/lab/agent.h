#ifndef LAB_AGENT_H
#define LAB_AGENT_H
#include "lab/core.h"
#define LAB_ENGINEERING_API_VERSION 2
#define LAB_AGENT_RESPONSE_BYTES 262144
/* Phase 24D-E. CAPACITIES (static arrays of the host) and DEFAULTS (what a host admits unless it is told otherwise). The numbers 8 and 8 used to be both: they were never a resource limit,
   they were the size of two arrays. What really costs is the memory that the results held by sessions occupy for the life of the host, and that is now accounted (host.resources) against a budget
   (LabAgentLimits.retained_bytes). docs/AGENT_SESSIONS.md, "Limits and resources". */
#define LAB_AGENT_SESSIONS 64
#define LAB_AGENT_SESSIONS_DEFAULT 8
#define LAB_AGENT_EXPERIMENTS_DEFAULT 8
#define LAB_AGENT_CALLS 512
#define LAB_AGENT_RUNS 64
#define LAB_AGENT_READ 1u
#define LAB_AGENT_EDIT 2u
#define LAB_AGENT_SIMULATE 4u
#define LAB_AGENT_EXPERIMENT 8u
#define LAB_AGENT_RUNTIME 16u
#define LAB_AGENT_SAVE 32u
#define LAB_AGENT_ALL 63u
typedef struct LabAgentHost LabAgentHost;
/* Borrowed live editor, owned session/draft/runtime data. Single authoritative thread. */
LabAgentHost *lab_agent_create(LabEditor *live,unsigned permissions,const char *save_directory);
void lab_agent_destroy(LabAgentHost *host);
/* The limits of a host. 0 in a field keeps its default: sessions for the life of the host (<= LAB_AGENT_SESSIONS, default 8), experiments one session may run (<= LAB_AGENT_RUNS, default 8; a refinement
   level counts as one), and the budget in bytes for the results that sessions and the project hold in memory (default a quarter of the available memory when the host was created). Refused when a number
   is above its capacity or below what the host already uses. */
typedef struct {unsigned max_sessions,max_experiments;double retained_bytes;} LabAgentLimits;
LabResult lab_agent_set_limits(LabAgentHost *host,const LabAgentLimits *limits);
/* Bounded JSON-RPC v1 request/response, no I/O; false only when output cannot hold error. */
bool lab_agent_request(LabAgentHost *host,const char *request,char *response,size_t capacity);
/* Cooperative bounded work. Cancellation is processed between simulation steps. */
void lab_agent_tick(LabAgentHost *host,unsigned max_steps);
bool lab_agent_transaction_active(LabAgentHost *host,const char *session);
void lab_agent_disconnect(LabAgentHost *host,const char *session);
size_t lab_agent_session_count(const LabAgentHost *host);
const char *lab_agent_session_token(const LabAgentHost *host,size_t index);
/* UI-4 step 4e (docs/AGENT_SESSIONS.md, "The window applies a draft, the session goes on"): what the window's Accept and its "Apply automatically" do to an open session,
   and how a draft with nothing new follows the live project. Not tools: the Engineering API, its schemas and the session states are unchanged.
   lab_agent_draft_apply publishes what the draft of session `index` holds beyond its base into the live project as one undoable entry, copies the session's results that
   are current for it (as draft.commit does), and keeps the session open on the same draft, whose base becomes the new live revision: an agent that goes on calling tools
   never meets a finished session, and its own draft.commit (or draft.discard) still closes it. CONFLICT when the live project moved since the base (a stale draft: never
   forced) or a transaction is open; LAB_OK with *applied false when the draft holds nothing new.
   lab_agent_draft_follow: a draft with nothing new whose base is older than the live revision takes the live project (its revision moves on by one, as after an edit), so
   that what the agent does next is not made on an older model. lab_agent_draft_changes: the number of changes draft.diff lists (0: nothing new). */
typedef enum { LAB_DRAFT_NONE,LAB_DRAFT_CURRENT,LAB_DRAFT_FOLLOWED,LAB_DRAFT_STALE,LAB_DRAFT_BUSY } LabDraftState;
LabResult lab_agent_draft_apply(LabAgentHost *host,size_t index,bool *applied);
LabDraftState lab_agent_draft_follow(LabAgentHost *host,size_t index);
size_t lab_agent_draft_changes(LabAgentHost *host,size_t index);
#endif
