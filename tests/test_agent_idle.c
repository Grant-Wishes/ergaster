/* Exercise the actual server with a deterministic clock. No wall-clock sleep. */
#include "lab/agent_server.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include <sys/socket.h>
#include <unistd.h>

static double now;
static double test_now(void){return now;}
static bool slow_request(LabAgentHost *host,const char *in,char *out,size_t cap){
    now+=45;
    return lab_agent_request(host,in,out,cap);
}
#define lab_agent_now test_now
#define lab_agent_request slow_request
#include "../src/agent/server.c"

static void pressure(LabAgentHost *host){
    int fds[CLIENTS],remote[CLIENTS];
    for(unsigned i=0;i<CLIENTS;i++){
        int p[2];assert(!socketpair(AF_UNIX,SOCK_STREAM,0,p));fds[i]=p[0];remote[i]=p[1];
    }
    LabAgentServer *s=lab_agent_server_peers(host,fds,CLIENTS);assert(s);
    assert(!available_client(s));now+=31;
    s->clients[0].transaction=true;s->clients[1].out=1;s->clients[2].used=1;
    assert(write(remote[3],"x",1)==1);
    assert(available_client(s)==s->clients+4);
    s->clients[6].touched-=1;assert(available_client(s)==s->clients+6);
    assert(lab_agent_server_clients(s)==CLIENTS);
    for(unsigned i=0;i<CLIENTS;i++)close(remote[i]);
    lab_agent_server_destroy(s);
}
int main(void){
    LabEditor *editor=lab_editor_create();assert(editor);
    LabAgentHost *host=lab_agent_create(editor,LAB_AGENT_ALL,"");assert(host);
    pressure(host);
    int pair[2],other[2];assert(!socketpair(AF_UNIX,SOCK_STREAM,0,pair));
    assert(!socketpair(AF_UNIX,SOCK_STREAM,0,other));
    int peers[]={pair[0],other[0]};
    LabAgentServer *s=lab_agent_server_peers(host,peers,2);assert(s);
    char request[512]="{\"jsonrpc\":\"2.0\",\"id\":1,\"method\":\"session.create\",\"params\":{\"api_version\":2,\"goal\":\"test\"}}\n";
    const char info[]="{\"jsonrpc\":\"2.0\",\"id\":1,\"method\":\"api.info\",\"params\":{\"api_version\":2}}\n";
    assert(write(other[1],info,sizeof info-1)==sizeof info-1);
    for(unsigned i=0;i<3;i++){
        if(i)snprintf(request,sizeof request,"{\"jsonrpc\":\"2.0\",\"id\":2,\"method\":\"tools.call\",\"params\":{\"api_version\":2,\"session\":\"%s\",\"name\":\"project.inspect\",\"arguments\":{}}}\n",lab_agent_session_token(host,0));
        assert(write(pair[1],request,strlen(request))==(ssize_t)strlen(request));
        lab_agent_server_poll(s);lab_agent_server_poll(s);
        char reply[8192];ssize_t n=recv(pair[1],reply,sizeof reply-1,MSG_DONTWAIT);
        assert(n>0);reply[n]=0;assert(strstr(reply,"\"result\"")&&strchr(reply,'\n'));
        if(!i){
            n=recv(other[1],reply,sizeof reply-1,MSG_DONTWAIT);assert(n>0);reply[n]=0;
            assert(strstr(reply,"engineering_api_version"));close(other[1]);
        }
        if(i<2){now+=35;lab_agent_server_poll(s);assert(lab_agent_server_clients(s)==1);}
    }
    assert(write(pair[1],"{",1)==1);lab_agent_server_poll(s);now+=31;
    lab_agent_server_poll(s);assert(!lab_agent_server_clients(s));
    close(pair[1]);lab_agent_server_destroy(s);lab_agent_destroy(host);lab_editor_destroy(editor);
    puts("PASS long response, idle session and partial-frame expiry");
    return 0;
}
