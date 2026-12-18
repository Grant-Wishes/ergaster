#include "lab/agent_provider.h"
#include "lab/cad.h"
#include "lab/experiment.h"
#include "lab/json.h"
#include <math.h>
#include <sys/stat.h>
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
static void run(LabAgentHost *h,LabAgentRuntime *r){for(unsigned i=0;i<20000&&!lab_agent_runtime_done(r);i++){lab_agent_tick(h,32);lab_agent_runtime_tick(r);struct timespec t={0,1000000};nanosleep(&t,NULL);}assert(lab_agent_runtime_done(r));}
int main(void){
    (void)mkdir(".local",0700);(void)mkdir(".local/agent",0700);
    LabProviderConfig saved={.mode=LAB_PROVIDER_OPENAI,.model="contract-model",.endpoint="http://127.0.0.1:1234/responses",.key_environment="LAB_TEST_SECRET"},loaded={0};assert(!lab_provider_config_save(".local/agent/test-provider.json",&saved).code);assert(!lab_provider_config_load(".local/agent/test-provider.json",&loaded).code);assert(!strcmp(saved.model,loaded.model)&&loaded.mode==saved.mode);
    FILE *bad=fopen(".local/agent/test-provider.json","w");assert(bad);fputs("{\"version\":1,\"api_key\":\"forbidden\"}",bad);fclose(bad);assert(lab_provider_config_load(".local/agent/test-provider.json",&loaded).code==LAB_MALFORMED);assert(!strcmp(saved.model,loaded.model));
    LabEditor *e=lab_editor_create();LabAgentHost *h=lab_agent_create(e,63,"");assert(h);
    LabProviderConfig config={.mode=LAB_PROVIDER_LOCAL,.executable="./tests/fixtures/agent/provider.py",.timeout=2,.max_iterations=16,.max_calls=100,.max_steps=1000,.permissions=31};
    LabAgentRuntime *r=lab_agent_runtime_create(h,&config,"success");assert(r);run(h,r);if(strcmp(lab_agent_runtime_status(r),"AWAITING_REVIEW"))puts(lab_agent_runtime_status(r));assert(!strcmp(lab_agent_runtime_status(r),"AWAITING_REVIEW"));assert(lab_entity_count(lab_project(e))==0);lab_agent_runtime_destroy(r);
    r=lab_agent_runtime_create(h,&config,"malformed");assert(r);run(h,r);assert(!strcmp(lab_agent_runtime_status(r),"MALFORMED_PROVIDER_OUTPUT"));lab_agent_runtime_destroy(r);
    setenv("LAB_AGENT_SECRET","SYNTHETIC",1);r=lab_agent_runtime_create(h,&config,"error");assert(r);run(h,r);assert(!strstr(lab_agent_runtime_status(r),"SYNTHETIC")&&strstr(lab_agent_runtime_status(r),"*********"));lab_agent_runtime_destroy(r);unsetenv("LAB_AGENT_SECRET");
    config.timeout=.1;r=lab_agent_runtime_create(h,&config,"timeout");assert(r);run(h,r);assert(!strcmp(lab_agent_runtime_status(r),"PROVIDER_TIMEOUT"));lab_agent_runtime_destroy(r);
    r=lab_agent_runtime_create(h,&config,"timeout");assert(r);lab_agent_runtime_cancel(r);assert(!strcmp(lab_agent_runtime_status(r),"CANCELLED"));lab_agent_runtime_destroy(r);
    config.timeout=2;r=lab_agent_runtime_create(h,&config,"forbidden");assert(r);run(h,r);assert(!strcmp(lab_agent_runtime_status(r),"AWAITING_REVIEW"));assert(lab_entity_count(lab_project(e))==0);lab_agent_runtime_destroy(r);
    lab_agent_destroy(h);lab_editor_destroy(e);
    e=lab_editor_create();FILE *script=fopen("examples/two-wheel-rover.labscript","r");assert(script);char line[2048],out[65536];while(fgets(line,sizeof line,script)){if(line[0]=='#'||line[0]=='\n'||!strncmp(line,"save ",5))continue;LabResult result=lab_console(e,line,out,sizeof out);if(result.code)puts(out);assert(!result.code);}fclose(script);
    LabExperiment *manual=NULL;assert(!lab_experiment_create(lab_project(e),5,&manual).code);for(unsigned step=0;step<100;step++)assert(!lab_experiment_step(manual).code);assert(!lab_experiment_finish(manual).code);LabChannelStatistics expected;assert(!lab_experiment_statistics(manual,1,&expected).code);LabExperiment *retained=lab_experiment_retain(manual);assert(retained==manual);lab_experiment_destroy(manual);assert(lab_experiment_complete(retained));lab_experiment_destroy(retained);
    h=lab_agent_create(e,63,"");assert(h);r=lab_agent_runtime_create(h,&config,"rover");assert(r);run(h,r);if(strcmp(lab_agent_runtime_status(r),"AWAITING_REVIEW"))puts(lab_agent_runtime_status(r));assert(!strcmp(lab_agent_runtime_status(r),"AWAITING_REVIEW"));
    char req[512];snprintf(req,sizeof req,"{\"jsonrpc\":\"2.0\",\"id\":1,\"method\":\"tools.call\",\"params\":{\"api_version\":2,\"session\":\"%s\",\"name\":\"experiment.measure\",\"arguments\":{\"id\":\"1\",\"channel\":1}}}",lab_agent_runtime_session(r));assert(lab_agent_request(h,req,out,sizeof out));LabJson json;assert(lab_json_parse(&json,out));unsigned result=lab_json_get(&json,1,"result"),data=lab_json_get(&json,result,"data");double actual;assert(lab_json_number(&json,lab_json_get(&json,data,"final"),&actual));assert(actual==expected.final);lab_json_free(&json);
    snprintf(req,sizeof req,"{\"jsonrpc\":\"2.0\",\"id\":1,\"method\":\"tools.call\",\"params\":{\"api_version\":2,\"session\":\"%s\",\"name\":\"session.audit\",\"arguments\":{}}}",lab_agent_runtime_session(r));assert(lab_agent_request(h,req,out,sizeof out));assert(!strstr(out,"\"failed\":true"));
    snprintf(req,sizeof req,"{\"jsonrpc\":\"2.0\",\"id\":1,\"method\":\"tools.call\",\"params\":{\"api_version\":2,\"session\":\"%s\",\"name\":\"draft.commit\",\"arguments\":{}}}",lab_agent_runtime_session(r));assert(lab_agent_request(h,req,out,sizeof out));assert(!strstr(out,"\"error\":"));uint64_t revision=lab_project_revision(lab_project(e));assert(!lab_undo(e).code);assert(!lab_redo(e).code);assert(lab_project_revision(lab_project(e))>revision);
    lab_agent_runtime_destroy(r);lab_agent_destroy(h);lab_editor_destroy(e);puts("Agent runtime: local process, strict malformed retry, provider error, timeout, cancel, review barrier, coupled rover loop/compare/commit/undo/redo PASS; configuration, retained results and exact manual/API numerical equivalence");return 0;
}
