#include "lab/platform.h"
#include "lab/agent_server.h"
#include "agent_internal.h"
#include "lab/json.h"
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/un.h>
#include <unistd.h>
#define CLIENTS 8
typedef struct {bool transaction;int fd;size_t used,out,sent;char input[LAB_JSON_BYTES],output[LAB_AGENT_RESPONSE_BYTES],session[33];double touched;} Client;
struct LabAgentServer {LabAgentHost *host;int fd;char path[108];Client clients[CLIENTS];};
unsigned lab_agent_server_clients(const LabAgentServer *s){unsigned n=0;if(s)for(unsigned i=0;i<CLIENTS;i++)n+=s->clients[i].fd>=0;return n;}
static void close_client(LabAgentServer *s,Client *c){if(c->fd>=0){if(c->transaction)lab_agent_disconnect(s->host,c->session);close(c->fd);}memset(c,0,sizeof *c);c->fd=-1;}

LabAgentServer *lab_agent_server_create(LabAgentHost *host,const char *path){
    if(!host||!path||strlen(path)>=sizeof(((struct sockaddr_un*)0)->sun_path))return NULL;
    LabAgentServer *s=calloc(1,sizeof *s);if(!s)return NULL;s->host=host;s->fd=-1;for(unsigned i=0;i<CLIENTS;i++)s->clients[i].fd=-1;
    int fd=socket(AF_UNIX,SOCK_STREAM,0);if(fd<0){free(s);return NULL;}s->fd=fd;fcntl(fd,F_SETFD,FD_CLOEXEC);fcntl(fd,F_SETFL,O_NONBLOCK);
    struct sockaddr_un addr={.sun_family=AF_UNIX};strcpy(addr.sun_path,path);mode_t mask=umask(0077);int bound=bind(fd,(struct sockaddr*)&addr,sizeof addr);umask(mask);
    if(bound<0&&errno==EADDRINUSE){
        struct stat before,after;
        if(!lstat(path,&before)&&S_ISSOCK(before.st_mode)&&before.st_uid==geteuid()){
            int probe=socket(AF_UNIX,SOCK_STREAM,0),error=0;
            if(probe>=0){fcntl(probe,F_SETFL,O_NONBLOCK);if(connect(probe,(struct sockaddr*)&addr,sizeof addr)<0)error=errno;close(probe);}
            if(error==ECONNREFUSED&&!lstat(path,&after)&&after.st_dev==before.st_dev&&after.st_ino==before.st_ino&&S_ISSOCK(after.st_mode)&&!unlink(path)){
                mask=umask(0077);bound=bind(fd,(struct sockaddr*)&addr,sizeof addr);umask(mask);
            }
        }
    }
    if(bound<0){close(fd);free(s);return NULL;}
    strcpy(s->path,path);if(chmod(path,0600)<0||listen(fd,8)<0){lab_agent_server_destroy(s);return NULL;}return s;
}
LabAgentServer *lab_agent_server_peers(LabAgentHost *host,const int *fds,unsigned count){
    if(!host||!fds||!count||count>CLIENTS)return NULL;
    LabAgentServer *s=calloc(1,sizeof *s);if(!s)return NULL;
    s->host=host;s->fd=-1;
    for(unsigned i=0;i<CLIENTS;i++)s->clients[i].fd=-1;
    for(unsigned i=0;i<count;i++){
        if(fcntl(fds[i],F_SETFD,FD_CLOEXEC)<0||fcntl(fds[i],F_SETFL,O_NONBLOCK)<0){free(s);return NULL;}
        s->clients[i].fd=fds[i];s->clients[i].touched=lab_agent_now();
    }
    return s;
}
void lab_agent_server_destroy(LabAgentServer *s){if(!s)return;for(unsigned i=0;i<CLIENTS;i++)close_client(s,s->clients+i);if(s->fd>=0)close(s->fd);if(s->path[0])unlink(s->path);free(s);}
/* Only displace a quiet peer after accepting a replacement. A partial frame,
   pending reply, queued input or owned transaction always keeps its connection. */
static Client *available_client(LabAgentServer *s){
    Client *oldest=NULL;
    for(unsigned i=0;i<CLIENTS;i++){
        Client *c=s->clients+i;
        if(c->fd<0)return c;
        if(c->used||c->out||c->transaction||lab_agent_now()-c->touched<=30)continue;
        char byte;
        if(recv(c->fd,&byte,1,MSG_PEEK|MSG_DONTWAIT)>0)continue;
        if(!oldest||c->touched<oldest->touched)oldest=c;
    }
    return oldest;
}
void lab_agent_server_poll(LabAgentServer *s){
    if(!s)return;
    for(unsigned i=0;s->fd>=0&&i<CLIENTS;i++){
        Client *c=available_client(s);if(!c)break;
        int fd=accept(s->fd,NULL,NULL);if(fd<0)break;
        if(fcntl(fd,F_SETFD,FD_CLOEXEC)<0||fcntl(fd,F_SETFL,O_NONBLOCK)<0){close(fd);break;}
        close_client(s,c);c->fd=fd;c->touched=lab_agent_now();
    }
    for(unsigned i=0;i<CLIENTS;i++){
        Client *c=s->clients+i;if(c->fd<0)continue;double idle=lab_agent_now()-c->touched;
        if(idle>30){
            /* Allow thinking time only between complete requests for an existing session. */
            bool known=false;
            if(!c->used&&!c->out&&!c->transaction&&c->session[0]&&idle<3600)
                for(size_t k=0;k<lab_agent_session_count(s->host);k++)
                    if(!strcmp(c->session,lab_agent_session_token(s->host,k))){known=true;break;}
            if(!known){close_client(s,c);continue;}
        }
        if(c->out){ssize_t n=lab_socket_send(c->fd,c->output+c->sent,c->out-c->sent);if(n>0){c->sent+=(size_t)n;c->touched=lab_agent_now();if(c->sent==c->out)c->sent=c->out=0;}else if(n<0&&errno!=EAGAIN&&errno!=EWOULDBLOCK)close_client(s,c);continue;}
        if(!memchr(c->input,'\n',c->used)){
            ssize_t n=recv(c->fd,c->input+c->used,sizeof c->input-1-c->used,0);
            if(n==0){close_client(s,c);continue;}if(n<0&&errno!=EAGAIN&&errno!=EWOULDBLOCK){close_client(s,c);continue;}
            if(n>0){if(memchr(c->input+c->used,0,(size_t)n)){close_client(s,c);continue;}c->used+=(size_t)n;c->touched=lab_agent_now();}
        }
        c->input[c->used]=0;
        char *end=memchr(c->input,'\n',c->used);if(!end){if(c->used==sizeof c->input-1)close_client(s,c);continue;}*end=0;
        if(c->transaction&&!lab_agent_transaction_active(s->host,c->session))c->transaction=false;
        bool conflict=false;LabJson j;if(lab_json_parse(&j,c->input)){
            unsigned p=lab_json_get(&j,1,"params");const char *token=lab_json_string(&j,lab_json_get(&j,p,"session"));
            if(token&&strlen(token)==32){
                if(c->transaction&&strcmp(c->session,token))conflict=true;
                for(unsigned k=0;k<CLIENTS;k++){Client *owner=s->clients+k;
                    if(owner!=c&&owner->transaction&&!strcmp(owner->session,token)&&lab_agent_transaction_active(s->host,token))conflict=true;
                }
                if(!conflict)strcpy(c->session,token);
            }
            if(conflict){LabJsonWriter w={c->output,0,sizeof c->output-1,false};lab_json_write(&w,"{\"jsonrpc\":\"2.0\",\"id\":");lab_json_emit(&w,&j,lab_json_get(&j,1,"id"));lab_json_write(&w,",\"error\":{\"code\":-32000,\"message\":\"Transaction belongs to another connection; finish or disconnect its owner\",\"data\":{\"code\":\"CONFLICT\"}}}");}
            lab_json_free(&j);
        }
        if(!conflict){
            uint64_t before=s->host->session_serial;
            double start=lab_agent_now();
            lab_agent_request(s->host,c->input,c->output,sizeof c->output-1);
            /* A synchronous solve also prevented every other peer from making
               progress. Count only the time the event loop could serve them. */
            double busy=lab_agent_now()-start;
            for(unsigned k=0;k<CLIENTS;k++)if(s->clients[k].fd>=0)s->clients[k].touched+=busy;
            if(!c->transaction&&s->host->session_serial!=before)
                snprintf(c->session,sizeof c->session,"%s",lab_agent_session_token(s->host,s->host->newest));
            c->transaction=lab_agent_transaction_active(s->host,c->session);
        }
        c->touched=lab_agent_now(); /* computation time is not idle time */
        c->out=strlen(c->output);c->output[c->out++]='\n';size_t consumed=(size_t)(end-c->input)+1;memmove(c->input,c->input+consumed,c->used-consumed);c->used-=consumed;
    }
}
