#ifndef LAB_AGENT_UI_H
#define LAB_AGENT_UI_H
/* UI-3. What the window keeps of the Engineering API host (agent_host.c): the host itself, its socket, the provider runtime of a session started from the settings, and the provider configuration the
   settings sheet edits. The drawing of the old AGENT panel is gone: the Assistant chapter (assistant.c, assistant_agents.c) and the Assistant settings (assistant_settings.c) cover its capabilities. */
#include "app.h"
#include "lab/agent_server.h"
#include "lab/agent_provider.h"
#include "../agent/agent_internal.h"
struct LabAgentUi {
    LabAgentHost *host;LabAgentServer *server;LabAgentRuntime *runtime;LabProviderConfig config;
    size_t known_sessions;uint64_t observed_save_serial;int lock;char goal[1024],budget[32],socket[108];
    char config_path[LAB_PATH_CAP];char *response;LabJson parsed;
};
/* The Engineering API host of the window, for the Assistant and for the tests. */
LabAgentHost *lab_app_agent_host(LabApp *app);
/* One tool call of the Engineering API on behalf of the person, in the session `session` (an index): the same call an external client makes. LAB_OK or the API's own error. */
LabResult lab_app_agent_call(LabApp *app,size_t session,const char *tool,const char *arguments);
const char *lab_app_agent_socket(const LabApp *app);
unsigned lab_app_agent_clients(const LabApp *app);   /* v0.1: programs connected to the Engineering API socket now */
/* The provider session of the settings (a local program, OpenAI, Anthropic): the same checks and the same words as the panel it replaces. */
LabProviderConfig *lab_app_provider_config(LabApp *app);
char *lab_app_provider_goal(LabApp *app,size_t *capacity);
char *lab_app_provider_budget(LabApp *app,size_t *capacity);
LabResult lab_app_provider_run(LabApp *app);
void lab_app_provider_cancel(LabApp *app);
LabResult lab_app_provider_save(LabApp *app);
bool lab_app_provider_running(const LabApp *app);
/* Tasks on the host: the window's local run is the host's one local run, stepped by lab_agent_tick like a run started through the API, so that the two can never run at once. */
LabResult lab_app_task_run(LabApp *app,LabId task,unsigned parallel,const LabTaskEvaluator *evaluator);
LabResult lab_app_task_cancel(LabApp *app,LabId task);
/* The task the host is running locally (0: none) and where its search is; stepping it is idempotent. */
LabId lab_app_task_running(LabApp *app,LabTaskProgress *progress);
/* Is an external agent working on this task (a claim that is active)? */
bool lab_app_task_claimed(const LabApp *app,LabId task);
#endif
