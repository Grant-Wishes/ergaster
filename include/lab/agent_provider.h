#ifndef LAB_AGENT_PROVIDER_H
#define LAB_AGENT_PROVIDER_H
#include "lab/agent.h"
typedef enum { LAB_PROVIDER_LOCAL,LAB_PROVIDER_OPENAI,LAB_PROVIDER_ANTHROPIC,LAB_PROVIDER_EXTERNAL } LabProviderMode;
typedef struct {
 LabProviderMode mode;char executable[512],model[96],endpoint[512],key_environment[96];
 double timeout;unsigned max_iterations,max_calls,max_steps,permissions;
} LabProviderConfig;
typedef struct LabAgentRuntime LabAgentRuntime;
LabResult lab_provider_config_load(const char *path,LabProviderConfig *config);
LabResult lab_provider_config_save(const char *path,const LabProviderConfig *config);
/* Process is a trusted, explicitly configured adapter; models get only API tools. */
LabAgentRuntime *lab_agent_runtime_create(LabAgentHost *host,const LabProviderConfig *config,const char *goal);
void lab_agent_runtime_tick(LabAgentRuntime *runtime);
void lab_agent_runtime_cancel(LabAgentRuntime *runtime);
void lab_agent_runtime_destroy(LabAgentRuntime *runtime);
const char *lab_agent_runtime_session(const LabAgentRuntime *runtime);
const char *lab_agent_runtime_status(const LabAgentRuntime *runtime);
bool lab_agent_runtime_done(const LabAgentRuntime *runtime);
#endif
