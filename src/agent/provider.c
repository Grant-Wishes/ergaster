#include "lab/platform.h"
#include "lab/agent_provider.h"
#include "agent_internal.h"
#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/types.h>
#include <sys/socket.h>
#include <sys/wait.h>
#include <unistd.h>
#define CONTEXT_BYTES 262144
struct LabAgentRuntime {
 LabAgentHost *host;AgentSession *session;LabProviderConfig config;pid_t pid;int input,output;
 char *send,*receive,*response;size_t send_length,sent,received;double deadline;
 bool done;unsigned retries;char status[96];
};
static const char instructions[]="You operate " LAB_PRODUCT_NAME " through its versioned Engineering API. Inspect before editing. Use exact schema types and SI units. Work in the existing review draft; do not commit or save. Validate changes. Run experiments for numerical claims and inspect model cards and warnings. Never invent results or bypass tools. Summarize measurable outcomes and limitations. Return strict JSON: {\"type\":\"tool_calls\",\"calls\":[{\"id\":\"unique\",\"name\":\"tool.name\",\"arguments\":{}}]} or {\"type\":\"final\",\"text\":\"summary\"}. Maximum 8 calls per turn. Experiments are asynchronous; poll status before measuring. A human applies or rejects your draft.";
static void close_process(LabAgentRuntime *r){LabProcess p={r->pid,r->input,r->output};lab_process_stop(&p);r->pid=0;r->input=r->output=-1;}
/* A finished runtime keeps its outcome, and the session takes it through the state machine: a session that is already applied, rejected or cancelled refuses it and stays as it is. */
static void finish(LabAgentRuntime *r,const char *status){if(r->done)return;snprintf(r->status,sizeof r->status,"%s",status);lab_agent_redact(r->status);(void)agent_session_move(r->session,!strcmp(r->status,"AWAITING_REVIEW")?AGENT_EVENT_FINAL:!strcmp(r->status,"CANCELLED")?AGENT_EVENT_CANCEL:AGENT_EVENT_END,r->status);r->done=true;close_process(r);if(r->session->draft&&lab_in_transaction(r->session->draft))(void)lab_rollback(r->session->draft);}
static bool api(LabAgentRuntime *r,const char *name,const char *arguments){char *request=malloc(LAB_JSON_BYTES);if(!request)return false;LabJsonWriter w={request,0,LAB_JSON_BYTES,false};lab_json_write(&w,"{\"jsonrpc\":\"2.0\",\"id\":1,\"method\":\"tools.call\",\"params\":{\"api_version\":2,\"session\":\"%s\",\"name\":",r->session->token);lab_json_quote(&w,name);lab_json_write(&w,",\"arguments\":%s}}",arguments);bool ok=!w.failed&&lab_agent_request(r->host,request,r->response,LAB_AGENT_RESPONSE_BYTES);free(request);return ok;}
static void begin_send(LabAgentRuntime *r,LabJsonWriter *w){lab_json_write(w,"\n");if(w->failed){finish(r,"CONTEXT_LIMIT");return;}r->send_length=w->size;r->sent=r->received=0;r->deadline=lab_agent_now()+r->config.timeout;}
static bool spawn(LabAgentRuntime *r){
    char helper[LAB_PATH_CAP];const char *python=getenv("LAB_PYTHON");if(!python||!*python)python="python3";
    const char *args[3]={r->config.executable,NULL,NULL};
    if(r->config.mode!=LAB_PROVIDER_LOCAL){if(!lab_resource_path(helper,sizeof helper,"tools/agent_provider.py"))return false;args[0]=python;args[1]=helper;}
    LabProcess p;if(!lab_process_start(&p,args))return false;r->pid=p.pid;r->input=p.input;r->output=p.output;return true;
}
LabAgentRuntime *lab_agent_runtime_create(LabAgentHost *h,const LabProviderConfig *config,const char *goal){
    if(!h||!config||!goal||strlen(goal)>=1024||config->mode==LAB_PROVIDER_EXTERNAL||config->timeout<=0||config->timeout>120)return NULL;
    if(config->mode==LAB_PROVIDER_LOCAL&&!config->executable[0])return NULL;
    LabAgentRuntime *r=calloc(1,sizeof *r);if(!r)return NULL;r->host=h;r->config=*config;r->input=r->output=-1;r->send=malloc(CONTEXT_BYTES);r->receive=malloc(LAB_JSON_BYTES);r->response=malloc(LAB_AGENT_RESPONSE_BYTES);if(!r->send||!r->receive||!r->response){lab_agent_runtime_destroy(r);return NULL;}
    LabJsonWriter w={r->send,0,CONTEXT_BYTES,false};lab_json_write(&w,"{\"jsonrpc\":\"2.0\",\"id\":1,\"method\":\"session.create\",\"params\":{\"api_version\":2,\"goal\":");lab_json_quote(&w,goal);lab_json_write(&w,",\"provider\":\"%s\",\"model\":",config->mode==LAB_PROVIDER_LOCAL?"local":config->mode==LAB_PROVIDER_OPENAI?"openai":"anthropic");lab_json_quote(&w,config->model);lab_json_write(&w,",\"permissions\":%u,\"max_calls\":%u,\"max_steps\":%u,\"max_iterations\":%u}}",config->permissions,config->max_calls,config->max_steps,config->max_iterations);
    if(w.failed||!lab_agent_request(h,r->send,r->response,LAB_AGENT_RESPONSE_BYTES)){lab_agent_runtime_destroy(r);return NULL;}LabJson j;if(!lab_json_parse(&j,r->response)){lab_agent_runtime_destroy(r);return NULL;}const char *token=lab_json_string(&j,lab_json_get(&j,lab_json_get(&j,1,"result"),"session"));if(token)for(size_t i=0;i<h->count;i++)if(!strcmp(h->sessions[i].token,token))r->session=h->sessions+i;lab_json_free(&j);if(!r->session){lab_agent_runtime_destroy(r);return NULL;}
    r->session->provider_owned=true; /* runtime holds a direct pointer */
    if((config->permissions&LAB_AGENT_EDIT)&&(!api(r,"draft.create","{}")||strstr(r->response,"\"error\":"))){finish(r,"DRAFT_FAILED");return r;}
    if(!spawn(r)){finish(r,"PROVIDER_SPAWN_FAILED");return r;}
    w=(LabJsonWriter){r->send,0,CONTEXT_BYTES,false};lab_json_write(&w,"{\"version\":1,\"provider\":\"%s\",\"model\":",config->mode==LAB_PROVIDER_LOCAL?"local":config->mode==LAB_PROVIDER_OPENAI?"openai":"anthropic");lab_json_quote(&w,config->model);lab_json_write(&w,",\"endpoint\":");lab_json_quote(&w,config->endpoint);lab_json_write(&w,",\"key_environment\":");lab_json_quote(&w,config->key_environment);lab_json_write(&w,",\"timeout\":%.9g,\"instructions\":",config->timeout);lab_json_quote(&w,instructions);lab_json_write(&w,",\"goal\":");lab_json_quote(&w,goal);lab_json_write(&w,",\"summary\":");api(r,"project.inspect","{}");lab_json_write(&w,"%s",r->response);lab_json_write(&w,",\"tools\":[");
    bool comma=false;for(unsigned offset=0;;offset+=8){char req[256];snprintf(req,sizeof req,"{\"jsonrpc\":\"2.0\",\"id\":1,\"method\":\"tools.list\",\"params\":{\"api_version\":2,\"offset\":%u,\"limit\":8}}",offset);lab_agent_request(h,req,r->response,LAB_AGENT_RESPONSE_BYTES);if(!lab_json_parse(&j,r->response)){w.failed=true;break;}unsigned page=lab_json_get(&j,1,"result"),items=lab_json_get(&j,page,"items");double total=0;lab_json_number(&j,lab_json_get(&j,page,"total"),&total);
        for(unsigned n=j.nodes[items].child;n;n=j.nodes[n].next){const char *name=lab_json_string(&j,lab_json_get(&j,n,"name"));if(!name||!strcmp(name,"draft.commit")||!strcmp(name,"project.save")||!strcmp(name,"project.undo")||!strcmp(name,"project.redo"))continue;double permission=0;lab_json_number(&j,lab_json_get(&j,n,"permissions"),&permission);if(((unsigned)permission&r->session->permissions)!=(unsigned)permission)continue;if(comma)lab_json_write(&w,",");comma=true;
            /* Model adapters consume this projection of the canonical registry.
               Output schemas/error catalogs remain discoverable, not repeated in every prompt. */
            lab_json_write(&w,"{");const char *fields[]={"name","description","input_schema","read_only"};
            for(unsigned k=0;k<sizeof fields/sizeof *fields;k++){if(k)lab_json_write(&w,",");lab_json_quote(&w,fields[k]);lab_json_write(&w,":");lab_json_emit(&w,&j,lab_json_get(&j,n,fields[k]));}
            lab_json_write(&w,"}");}
        lab_json_free(&j);if(offset+8>=total)break;
    }
    lab_json_write(&w,"],\"results\":[]}");strcpy(r->status,"WAITING_PROVIDER");(void)agent_session_move(r->session,AGENT_EVENT_START,NULL);begin_send(r,&w);return r;
}
static bool allowed(const char *name){return strcmp(name,"draft.commit")&&strcmp(name,"project.save")&&strcmp(name,"project.undo")&&strcmp(name,"project.redo");}
static bool envelope_fields(const LabJson *j,unsigned object,const char *a,const char *b,const char *c){
    if(j->nodes[object].type!=LJ_OBJECT)return false;
    for(unsigned n=j->nodes[object].child;n;n=j->nodes[n].next){const char *key=j->nodes[n].key;if(strcmp(key,a)&&strcmp(key,b)&&(!c||strcmp(key,c)))return false;}return true;
}
static void response(LabAgentRuntime *r){
    LabJson j;if(!lab_json_parse(&j,r->receive))goto malformed;unsigned type=lab_json_get(&j,1,"type");const char *kind=lab_json_string(&j,type);if(!kind){lab_json_free(&j);goto malformed;}
    if(!strcmp(kind,"final")){if(!envelope_fields(&j,1,"type","text",NULL)){lab_json_free(&j);goto malformed;}const char *text=lab_json_string(&j,lab_json_get(&j,1,"text"));if(!text||strlen(text)>=sizeof r->session->final){lab_json_free(&j);goto malformed;}strcpy(r->session->final,text);lab_agent_redact(r->session->final);lab_json_free(&j);finish(r,"AWAITING_REVIEW");return;}
    if(!strcmp(kind,"provider_error")){if(!envelope_fields(&j,1,"type","code",NULL)){lab_json_free(&j);goto malformed;}const char *code=lab_json_string(&j,lab_json_get(&j,1,"code"));char status[96];snprintf(status,sizeof status,"PROVIDER_ERROR: %.64s",code?code:"UNKNOWN");lab_json_free(&j);finish(r,status);return;}
    unsigned calls=lab_json_get(&j,1,"calls");if(!envelope_fields(&j,1,"type","calls",NULL)||strcmp(kind,"tool_calls")||!calls||j.nodes[calls].type!=LJ_ARRAY||!j.nodes[calls].child){lab_json_free(&j);goto malformed;}
    unsigned count=0;for(unsigned n=j.nodes[calls].child;n;n=j.nodes[n].next){const char *id=lab_json_string(&j,lab_json_get(&j,n,"id")),*name=lab_json_string(&j,lab_json_get(&j,n,"name"));unsigned a=lab_json_get(&j,n,"arguments");if(!envelope_fields(&j,n,"id","name","arguments")||++count>8||!id||strlen(id)>96||!name||strlen(name)>63||!a||j.nodes[a].type!=LJ_OBJECT){lab_json_free(&j);goto malformed;}for(unsigned q=j.nodes[calls].child;q!=n;q=j.nodes[q].next)if(!strcmp(id,lab_json_string(&j,lab_json_get(&j,q,"id")))){lab_json_free(&j);goto malformed;}}
    if(++r->session->iterations>r->session->max_iterations){lab_json_free(&j);finish(r,"ITERATION_BUDGET_EXHAUSTED");return;}
    LabJsonWriter w={r->send,0,CONTEXT_BYTES,false};lab_json_write(&w,"{\"version\":1,\"results\":[");bool comma=false;
    for(unsigned n=j.nodes[calls].child;n;n=j.nodes[n].next){const char *id=lab_json_string(&j,lab_json_get(&j,n,"id")),*name=lab_json_string(&j,lab_json_get(&j,n,"name"));char args[LAB_JSON_BYTES];LabJsonWriter aw={args,0,sizeof args,false};lab_json_emit(&aw,&j,lab_json_get(&j,n,"arguments"));if(!allowed(name))snprintf(r->response,LAB_AGENT_RESPONSE_BYTES,"{\"error\":{\"code\":\"REVIEW_REQUIRED\"}}");else if(aw.failed||!api(r,name,args))snprintf(r->response,LAB_AGENT_RESPONSE_BYTES,"{\"error\":{\"code\":\"ALLOCATION_OR_SIZE_FAILURE\"}}");
        if(comma)lab_json_write(&w,",");
        comma=true;lab_json_write(&w,"{\"id\":");lab_json_quote(&w,id);lab_json_write(&w,",\"name\":");lab_json_quote(&w,name);lab_json_write(&w,",\"result\":");if(strlen(r->response)>16384)lab_json_write(&w,"{\"omitted\":\"result exceeds model context page; repeat with smaller limit\"}");else lab_json_write(&w,"%s",r->response);lab_json_write(&w,"}");
    }
    lab_json_write(&w,"]}");lab_json_free(&j);r->retries=0;begin_send(r,&w);return;
 malformed:
    if(++r->retries>2){finish(r,"MALFORMED_PROVIDER_OUTPUT");return;}
    {LabJsonWriter w={r->send,0,CONTEXT_BYTES,false};lab_json_write(&w,"{\"version\":1,\"correction\":\"Return only the strict final/tool_calls envelope. Tool calls need unique id, name and object arguments. No action was executed.\",\"results\":[]}");begin_send(r,&w);}
}
void lab_agent_runtime_tick(LabAgentRuntime *r){
    if(!r||r->done)return;
    if(r->session->calls>=r->session->max_calls){finish(r,"TOOL_BUDGET_EXHAUSTED");return;}
    if(r->session->cancelled){finish(r,"CANCELLED");return;}if(lab_agent_now()>r->deadline){finish(r,"PROVIDER_TIMEOUT");return;}
    if(!r->sent){for(size_t k=0;k<r->session->run_count;k++)if(r->session->run_pending[k]){r->deadline=lab_agent_now()+r->config.timeout;return;}}
    if(r->sent<r->send_length){ssize_t n=lab_socket_send(r->input,r->send+r->sent,r->send_length-r->sent);if(n>0)r->sent+=(size_t)n;else if(n<0&&errno!=EAGAIN&&errno!=EWOULDBLOCK){finish(r,"PROVIDER_DISCONNECTED");return;}}
    ssize_t n=read(r->output,r->receive+r->received,LAB_JSON_BYTES-1-r->received);if(n>0){if(memchr(r->receive+r->received,0,(size_t)n)){finish(r,"MALFORMED_PROVIDER_OUTPUT");return;}r->received+=(size_t)n;r->receive[r->received]=0;char *end=memchr(r->receive,'\n',r->received);if(end){if((size_t)(end-r->receive)+1!=r->received){finish(r,"UNSOLICITED_PROVIDER_OUTPUT");return;}*end=0;response(r);}else if(r->received==LAB_JSON_BYTES-1)finish(r,"PROVIDER_MESSAGE_LIMIT");}
    else if(n==0)finish(r,"PROVIDER_DISCONNECTED");else if(errno!=EAGAIN&&errno!=EWOULDBLOCK)finish(r,"PROVIDER_IO_ERROR");
}
void lab_agent_runtime_cancel(LabAgentRuntime *r){if(!r||!r->session)return;api(r,"session.cancel","{}");finish(r,"CANCELLED");}
void lab_agent_runtime_destroy(LabAgentRuntime *r){if(!r)return;close_process(r);free(r->send);free(r->receive);free(r->response);free(r);}
const char *lab_agent_runtime_session(const LabAgentRuntime *r){return r&&r->session?r->session->token:"";}
const char *lab_agent_runtime_status(const LabAgentRuntime *r){return r?r->status:"NO_PROVIDER";}
bool lab_agent_runtime_done(const LabAgentRuntime *r){return !r||r->done;}

static LabResult config_result(LabCode code,const char *text){LabResult r={.code=code};snprintf(r.message,sizeof r.message,"%s",text);return r;}
LabResult lab_provider_config_load(const char *path,LabProviderConfig *config){
    int fd=open(path,O_RDONLY|O_NOFOLLOW|O_CLOEXEC);if(fd<0)return config_result(LAB_IO,"local provider config unavailable");char text[4096];ssize_t n=read(fd,text,sizeof text-1);close(fd);if(n<=0||n==(ssize_t)sizeof text-1)return config_result(LAB_MALFORMED,"invalid provider config size");text[n]=0;LabJson j;if(!lab_json_parse(&j,text))return config_result(LAB_MALFORMED,"invalid provider config JSON");
    LabProviderConfig c=*config;bool ok=true;double d;unsigned node=lab_json_get(&j,1,"version");if(!lab_json_number(&j,node,&d)||d!=1)ok=false;
    struct {const char *key;char *value;size_t cap;} fields[]={{"executable",c.executable,sizeof c.executable},{"model",c.model,sizeof c.model},{"endpoint",c.endpoint,sizeof c.endpoint},{"key_environment",c.key_environment,sizeof c.key_environment}};
    for(unsigned a=j.nodes[1].child;a;a=j.nodes[a].next){const char *key=j.nodes[a].key;if(!key){ok=false;break;}bool known=false;for(size_t k=0;k<sizeof fields/sizeof *fields;k++)if(!strcmp(key,fields[k].key)){known=true;const char *s=lab_json_string(&j,a);if(!s||strlen(s)>=fields[k].cap)ok=false;else strcpy(fields[k].value,s);}
        if(!strcmp(key,"version"))known=true;
        if(!strcmp(key,"mode")){known=true;if(!lab_json_number(&j,a,&d)||d<0||d>3||d!=(unsigned)d)ok=false;else c.mode=(LabProviderMode)(unsigned)d;}
        if(!known)ok=false;
    }
    lab_json_free(&j);if(!ok)return config_result(LAB_MALFORMED,"unknown or invalid local config field (credentials are forbidden)");*config=c;return config_result(LAB_OK,"local provider configuration loaded");
}
LabResult lab_provider_config_save(const char *path,const LabProviderConfig *c){
    char text[4096],temp[1024];LabJsonWriter w={text,0,sizeof text,false};lab_json_write(&w,"{\"version\":1,\"mode\":%u,\"executable\":",c->mode);lab_json_quote(&w,c->executable);lab_json_write(&w,",\"model\":");lab_json_quote(&w,c->model);lab_json_write(&w,",\"endpoint\":");lab_json_quote(&w,c->endpoint);lab_json_write(&w,",\"key_environment\":");lab_json_quote(&w,c->key_environment);lab_json_write(&w,"}\n");
    if(w.failed||snprintf(temp,sizeof temp,"%s.tmp.%ld",path,(long)getpid())>=(int)sizeof temp)return config_result(LAB_INVALID,"config exceeds size limit");
    int fd=open(temp,O_WRONLY|O_CREAT|O_EXCL|O_NOFOLLOW|O_CLOEXEC,0600);if(fd<0)return config_result(LAB_IO,"cannot create local config");bool ok=write(fd,text,w.size)==(ssize_t)w.size;if(lab_sync_file(fd))ok=false;if(close(fd))ok=false;if(ok&&rename(temp,path))ok=false;if(!ok)unlink(temp);return config_result(ok?LAB_OK:LAB_IO,ok?"local configuration saved (no credentials)":"local config save failed");
}
