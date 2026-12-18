#ifndef LAB_AGENT_SERVER_H
#define LAB_AGENT_SERVER_H
#include "lab/agent.h"
typedef struct LabAgentServer LabAgentServer;
/* Local Unix listener, mode 0600. Does not unlink someone else's socket. */
LabAgentServer *lab_agent_server_create(LabAgentHost *host,const char *socket_path);
/* Drive already connected local peers without a filesystem listener (headless tests).
   On success the server owns all descriptors. */
LabAgentServer *lab_agent_server_peers(LabAgentHost *host,const int *fds,unsigned count);
void lab_agent_server_poll(LabAgentServer *server);
void lab_agent_server_destroy(LabAgentServer *server);
/* UI-4 v0.1: the programs connected to the socket now (an MCP bridge keeps its connection for as long as its agent runs). */
unsigned lab_agent_server_clients(const LabAgentServer *server);
/* Advisory exclusive project ownership. Caller closes returned descriptor. */
int lab_project_writer_lock(const char *project_directory);
int lab_agent_cli(int argc,char **argv);
#endif
