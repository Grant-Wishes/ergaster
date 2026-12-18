#include "lab/platform.h"
#include "lab/agent_server.h"
#include "lab/json.h"
#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <poll.h>
#include <time.h>
#include <unistd.h>
static volatile sig_atomic_t stopping;
static void stop(int sig){(void)sig;stopping=1;}
static int client(const char *path,const char *request){
    if(strlen(path)>=sizeof(((struct sockaddr_un*)0)->sun_path)||strlen(request)>=LAB_JSON_BYTES-1)return 1;
    int fd=socket(AF_UNIX,SOCK_STREAM,0);if(fd<0)return 1;struct sockaddr_un a={.sun_family=AF_UNIX};strcpy(a.sun_path,path);if(connect(fd,(struct sockaddr*)&a,sizeof a)<0){perror("connect");close(fd);return 1;}
    size_t left=strlen(request),offset=0;while(left){ssize_t n=lab_socket_send(fd,request+offset,left);if(n<=0){close(fd);return 1;}left-=(size_t)n;offset+=(size_t)n;}if(lab_socket_send(fd,"\n",1)!=1){close(fd);return 1;}
    char *response=malloc(LAB_AGENT_RESPONSE_BYTES);if(!response){close(fd);return 1;}size_t used=0;int code=1;
    while(used<LAB_AGENT_RESPONSE_BYTES-1){struct pollfd p={fd,POLLIN,0};int ready=poll(&p,1,10000);if(ready<=0){if(!ready)fputs("No response for 10 s. The operation may have completed. Check its status before retrying.\n",stderr);else perror("poll");break;}ssize_t n=recv(fd,response+used,LAB_AGENT_RESPONSE_BYTES-1-used,0);if(n<=0)break;used+=(size_t)n;if(memchr(response,'\n',used)){response[used]=0;fputs(response,stdout);LabJson j;if(lab_json_parse(&j,response)){code=lab_json_get(&j,1,"error")?1:0;lab_json_free(&j);}else code=0;break;}}
    free(response);close(fd);return code;
}
int lab_agent_cli(int argc,char **argv){
    if(argc>=4&&!strcmp(argv[1],"request"))return client(argv[2],argv[3]);
    if(argc>=3&&(!strcmp(argv[1],"api-info")||!strcmp(argv[1],"tools")||!strcmp(argv[1],"describe-tool")||!strcmp(argv[1],"call")||!strcmp(argv[1],"session"))){
        char request[LAB_JSON_BYTES];LabJsonWriter w={request,0,sizeof request,false};const char *method=!strcmp(argv[1],"api-info")?"api.info":!strcmp(argv[1],"tools")?"tools.list":!strcmp(argv[1],"describe-tool")?"tools.describe":!strcmp(argv[1],"session")?"session.create":"tools.call";
        lab_json_write(&w,"{\"jsonrpc\":\"2.0\",\"id\":1,\"method\":");lab_json_quote(&w,method);lab_json_write(&w,",\"params\":{\"api_version\":2");
        if(!strcmp(method,"tools.call")){if(argc<6)return 1;LabJson args;if(!lab_json_parse(&args,argv[5]))return 1;lab_json_free(&args);lab_json_write(&w,",\"session\":");lab_json_quote(&w,argv[3]);lab_json_write(&w,",\"name\":");lab_json_quote(&w,argv[4]);lab_json_write(&w,",\"arguments\":%s",argv[5]);if(argc>=7&&strcmp(argv[6],"--json")){lab_json_write(&w,",\"expected_revision\":");lab_json_quote(&w,argv[6]);}}
        else if(!strcmp(method,"tools.describe")){if(argc<4)return 1;lab_json_write(&w,",\"name\":");lab_json_quote(&w,argv[3]);}
        else if(!strcmp(method,"session.create")){if(argc<4)return 1;lab_json_write(&w,",\"goal\":");lab_json_quote(&w,argv[3]);}
        else if(!strcmp(method,"tools.list")&&argc>=4&&strcmp(argv[3],"--json")){char *end;unsigned long off=strtoul(argv[3],&end,10);if(*end||off>10000)return 1;lab_json_write(&w,",\"offset\":%lu",off);}
        lab_json_write(&w,"}}");return w.failed?1:client(argv[2],request);
    }
    if(argc<2||strcmp(argv[1],"serve")){fputs("labctl serve [--load DIR] [--socket PATH|--stdio] [--read-only] [--max-sessions N] [--max-experiments N] [--results-memory-mb N]\nlabctl api-info|tools|describe-tool|session|call SOCKET ... [--json]\nlabctl request SOCKET JSON\n",stderr);return 1;}
    const char *path=NULL,*directory="";bool stdio=false;unsigned permissions=LAB_AGENT_ALL;LabAgentLimits limits={0};
    for(int i=2;i<argc;i++){if(!strcmp(argv[i],"--socket")&&i+1<argc)path=argv[++i];else if(!strcmp(argv[i],"--load")&&i+1<argc)directory=argv[++i];else if(!strcmp(argv[i],"--stdio"))stdio=true;else if(!strcmp(argv[i],"--read-only"))permissions=LAB_AGENT_READ;
        else if(!strcmp(argv[i],"--max-sessions")&&i+1<argc){char *end;unsigned long v=strtoul(argv[++i],&end,10);if(*end||v<1||v>LAB_AGENT_SESSIONS)return 1;limits.max_sessions=(unsigned)v;}
        else if(!strcmp(argv[i],"--max-experiments")&&i+1<argc){char *end;unsigned long v=strtoul(argv[++i],&end,10);if(*end||v<1||v>LAB_AGENT_RUNS)return 1;limits.max_experiments=(unsigned)v;}
        else if(!strcmp(argv[i],"--results-memory-mb")&&i+1<argc){char *end;double v=strtod(argv[++i],&end);if(*end||!(v>=0.001))return 1;limits.retained_bytes=v*1048576.0;}else return 1;}
    if((path!=NULL)==stdio)return 1;
    int lock=-1;if(directory[0]&&(lock=lab_project_writer_lock(directory))<0){fputs("PROJECT_BUSY: project already owned or lock unavailable\n",stderr);return 1;}
    LabEditor *e=lab_editor_create();if(!e){if(lock>=0)lab_project_writer_unlock(lock);return 1;}if(directory[0]){LabResult r=lab_load(e,directory);if(r.code){fprintf(stderr,"%s: %s\n",lab_code_name(r.code),r.message);lab_editor_destroy(e);if(lock>=0)lab_project_writer_unlock(lock);return 1;}}
    LabAgentHost *h=lab_agent_create(e,permissions,directory);if(h){LabResult set=lab_agent_set_limits(h,&limits);if(set.code){fprintf(stderr,"%s: %s\n",lab_code_name(set.code),set.message);lab_agent_destroy(h);lab_editor_destroy(e);if(lock>=0)lab_project_writer_unlock(lock);return 1;}}LabAgentServer *server=path?lab_agent_server_create(h,path):NULL;int result=0;if(!h||(path&&!server)){result=1;goto done;}
    signal(SIGTERM,stop);signal(SIGINT,stop);signal(SIGPIPE,SIG_IGN);
    if(stdio){
        char *line=malloc(LAB_JSON_BYTES),*out=malloc(LAB_AGENT_RESPONSE_BYTES);size_t used=0,pending=0,sent=0;
        if(!line||!out){free(line);free(out);result=1;goto done;}
        int in_flags=fcntl(STDIN_FILENO,F_GETFL),out_flags=fcntl(STDOUT_FILENO,F_GETFL);
        fcntl(STDIN_FILENO,F_SETFL,in_flags|O_NONBLOCK);fcntl(STDOUT_FILENO,F_SETFL,out_flags|O_NONBLOCK);
        while(!stopping){
            struct pollfd fds[2]={{STDIN_FILENO,pending?0:POLLIN,0},{STDOUT_FILENO,pending?POLLOUT:0,0}};
            int ready=poll(fds,2,1);lab_agent_tick(h,8);if(ready<0&&errno==EINTR)continue;if(ready<0){result=1;break;}
            if(pending){if(fds[1].revents&POLLOUT){ssize_t n=write(STDOUT_FILENO,out+sent,pending-sent);if(n>0){sent+=(size_t)n;if(sent==pending)pending=sent=0;}else if(errno!=EAGAIN){result=1;break;}}continue;}
            char *end=memchr(line,'\n',used);
            if(!end){if(!(fds[0].revents&(POLLIN|POLLHUP)))continue;ssize_t n=read(STDIN_FILENO,line+used,LAB_JSON_BYTES-1-used);if(n<=0){if(n<0&&errno==EAGAIN)continue;if(used)result=1;break;}if(memchr(line+used,0,(size_t)n)){result=1;break;}used+=(size_t)n;end=memchr(line,'\n',used);if(!end){if(used==LAB_JSON_BYTES-1){result=1;break;}continue;}}
            *end=0;lab_agent_request(h,line,out,LAB_AGENT_RESPONSE_BYTES-1);pending=strlen(out);out[pending++]='\n';size_t consumed=(size_t)(end-line)+1;memmove(line,line+consumed,used-consumed);used-=consumed;
        }
        fcntl(STDIN_FILENO,F_SETFL,in_flags);fcntl(STDOUT_FILENO,F_SETFL,out_flags);free(line);free(out);
    }
    else while(!stopping){lab_agent_server_poll(server);lab_agent_tick(h,8);struct timespec pause={0,1000000};nanosleep(&pause,NULL);}
 done:lab_agent_server_destroy(server);lab_agent_destroy(h);lab_editor_destroy(e);if(lock>=0)lab_project_writer_unlock(lock);return result;
}
