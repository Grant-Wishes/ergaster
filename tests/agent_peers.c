/* Headless socketpair fixture. The same poll loop and API as labctl serve. */
#include "lab/agent_server.h"
#include <signal.h>
#include <stdlib.h>
#include <time.h>
int main(int argc,char **argv){
    if(argc!=5)return 1;
    signal(SIGPIPE,SIG_IGN);
    int fds[]={atoi(argv[2]),atoi(argv[3]),atoi(argv[4])};
    LabEditor *e=lab_editor_create();
    if(!e||(*argv[1]&&lab_load(e,argv[1]).code))return 1;
    LabAgentHost *h=lab_agent_create(e,LAB_AGENT_ALL,argv[1]);
    LabAgentServer *s=lab_agent_server_peers(h,fds,3);if(!s)return 1;
    while(lab_agent_server_clients(s)){
        lab_agent_server_poll(s);lab_agent_tick(h,8);
        struct timespec delay={0,1000000};nanosleep(&delay,NULL);
    }
    lab_agent_server_destroy(s);lab_agent_destroy(h);lab_editor_destroy(e);
    return 0;
}
