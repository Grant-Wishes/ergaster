#include "lab/agent.h"
#include "lab/agent_server.h"
#include "lab/agent_provider.h"
#include "lab/json.h"
#include "lab/cad.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
static long fail_after=-1;static unsigned faults;
void *__real_malloc(size_t);void *__real_calloc(size_t,size_t);void *__real_realloc(void *,size_t);
static bool fail(void){if(fail_after<0)return false;if(fail_after--==0){fail_after=-1;faults++;return true;}return false;}
void *__wrap_malloc(size_t n){return fail()?NULL:__real_malloc(n);}void *__wrap_calloc(size_t n,size_t z){return fail()?NULL:__real_calloc(n,z);}void *__wrap_realloc(void *p,size_t n){return fail()?NULL:__real_realloc(p,n);}
static char out[LAB_AGENT_RESPONSE_BYTES],token[33];
static void call(LabAgentHost *h,const char *tool,const char *args){char req[2048];snprintf(req,sizeof req,"{\"jsonrpc\":\"2.0\",\"id\":1,\"method\":\"tools.call\",\"params\":{\"api_version\":2,\"session\":\"%s\",\"name\":\"%s\",\"arguments\":%s}}",token,tool,args);assert(lab_agent_request(h,req,out,sizeof out));}
static void session(LabAgentHost *h){assert(lab_agent_request(h,"{\"jsonrpc\":\"2.0\",\"id\":1,\"method\":\"session.create\",\"params\":{\"api_version\":2,\"goal\":\"faults\"}}",out,sizeof out));const char *t=lab_agent_session_token(h,0);assert(t);strcpy(token,t);}
int main(void){
 for(unsigned op=0;op<7;op++)for(long n=0;n<45;n++){
    LabEditor *e=lab_editor_create();assert(e);LabAgentHost *h=lab_agent_create(e,63,"");assert(h);session(h);
    if(op>0){call(h,"draft.create","{}");assert(!strstr(out,"\"error\":"));}
    if(op>1){call(h,"part.create","{\"name\":\"keep\"}");assert(!strstr(out,"\"error\":"));}
    uint64_t rev=lab_project_revision(lab_project(e));
    fail_after=n;
    switch(op){case 0:call(h,"draft.create","{}");break;case 1:call(h,"part.create","{\"name\":\"new\"}");break;case 2:call(h,"draft.commit","{}");break;case 3:call(h,"transaction.begin","{}");break;case 4:call(h,"experiment.create","{}");break;case 5:call(h,"draft.diff","{}");break;default:call(h,"entity.inspect","{\"id\":\"1\"}");break;}
    fail_after=-1;assert(!lab_validate(lab_project(e)).code);if(op!=2)assert(lab_project_revision(lab_project(e))==rev);else if(strstr(out,"\"error\":"))assert(lab_project_revision(lab_project(e))==rev);
    LabJson j;assert(lab_json_parse(&j,out));lab_json_free(&j);lab_agent_destroy(h);lab_editor_destroy(e);
 }
 for(long n=0;n<12;n++){LabEditor *e=lab_editor_create();assert(e);fail_after=n;LabAgentHost *h=lab_agent_create(e,63,"");if(h)lab_agent_request(h,"{\"jsonrpc\":\"2.0\",\"id\":1,\"method\":\"session.create\",\"params\":{\"api_version\":2,\"goal\":\"fault\"}}",out,sizeof out);fail_after=-1;assert(!lab_validate(lab_project(e)).code);lab_agent_destroy(h);lab_editor_destroy(e);}
 for(long n=0;n<120;n++){LabEditor *definition=lab_editor_create();assert(definition);LabAgentHost *host=lab_agent_create(definition,63,"");assert(host);LabProviderConfig config={.mode=LAB_PROVIDER_LOCAL,.executable="./tests/fixtures/agent/provider.py",.timeout=1,.max_iterations=8,.max_calls=32,.max_steps=100,.permissions=31};fail_after=n;LabAgentRuntime *runtime=lab_agent_runtime_create(host,&config,"success");fail_after=-1;lab_agent_runtime_destroy(runtime);assert(!lab_validate(lab_project(definition)).code&&!lab_entity_count(lab_project(definition)));lab_agent_destroy(host);lab_editor_destroy(definition);}
 LabEditor *e=lab_editor_create();LabAgentHost *h=lab_agent_create(e,63,"");assert(h);session(h);
 unsigned rng=5;const char *valid="{\"jsonrpc\":\"2.0\",\"id\":1,\"method\":\"api.info\",\"params\":{\"api_version\":2}}";for(unsigned n=0;n<2000;n++){char mutated[256];strcpy(mutated,valid);rng=1664525*rng+1013904223;size_t at=rng%strlen(mutated);rng=1664525*rng+1013904223;mutated[at]=(char)(1+rng%126);assert(lab_agent_request(h,mutated,out,sizeof out));LabJson j;assert(lab_json_parse(&j,out));lab_json_free(&j);assert(!lab_entity_count(lab_project(e)));}
 setenv("OPENAI_API_KEY","synthetic-secret-123",1);call(h,"draft.create","{}");call(h,"part.create","{\"name\":\"synthetic-secret-123\"}");call(h,"session.audit","{}");assert(!strstr(out,"synthetic-secret-123"));unsetenv("OPENAI_API_KEY");
 fail_after=0;LabAgentServer *server=lab_agent_server_create(h,".local/agent/fault.sock");fail_after=-1;assert(!server);assert(!lab_validate(lab_project(e)).code);
 lab_agent_destroy(h);lab_editor_destroy(e);printf("Agent failure suite: %u allocation failures, 2000 protocol mutations, secret redaction, stable project invariants PASS\n",faults);return 0;
}
