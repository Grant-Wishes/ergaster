#include "lab/agent.h"
#include "lab/json.h"
#include "lab/cad.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
static char response[LAB_AGENT_RESPONSE_BYTES],token[33];
static LabJson answer;
static unsigned data(void){return lab_json_get(&answer,lab_json_get(&answer,1,"result"),"data");}
static bool call(LabAgentHost *h,const char *tool,const char *args){char request[8192];snprintf(request,sizeof request,"{\"jsonrpc\":\"2.0\",\"id\":1,\"method\":\"tools.call\",\"params\":{\"api_version\":2,\"session\":\"%s\",\"name\":\"%s\",\"arguments\":%s}}",token,tool,args);lab_json_free(&answer);assert(lab_agent_request(h,request,response,sizeof response));assert(lab_json_parse(&answer,response));return !lab_json_get(&answer,1,"error");}
static void start(LabAgentHost *h,unsigned permissions){char req[512];snprintf(req,sizeof req,"{\"jsonrpc\":\"2.0\",\"id\":1,\"method\":\"session.create\",\"params\":{\"api_version\":2,\"goal\":\"test\",\"permissions\":%u}}",permissions);lab_json_free(&answer);assert(lab_agent_request(h,req,response,sizeof response));assert(lab_json_parse(&answer,response));const char *s=lab_json_string(&answer,lab_json_get(&answer,lab_json_get(&answer,1,"result"),"session"));if(!s)puts(response);assert(s);strcpy(token,s);}
int main(void){
    const char *bad[]={"","{","[","{\"a\"","{\"a\":","{\"a\":1,}","[1,]","{\"x\":1,\"x\":2}","01","1e999","NaN","\"\\u0000\"","\"\\ud800\"","\"\\ud800\\u0001\"","\"\300\200\""};
    for(size_t i=0;i<sizeof bad/sizeof *bad;i++){LabJson j;assert(!lab_json_parse(&j,bad[i]));}
    const char *good="{\"a\":[true,false,null,-1.2e-3,\"\\ud83d\\ude80\"],\"id\":\"18446744073709551615\"}";
    LabJson j;assert(lab_json_parse(&j,good));uint64_t id;assert(lab_json_id(&j,lab_json_get(&j,1,"id"),&id)&&id==UINT64_MAX);lab_json_free(&j);
    for(size_t n=0;n<strlen(good);n++){char truncated[256];memcpy(truncated,good,n);truncated[n]=0;assert(!lab_json_parse(&j,truncated));}
    char deep[256];memset(deep,'[',100);memset(deep+100,']',100);deep[200]=0;assert(!lab_json_parse(&j,deep));
    LabEditor *e=lab_editor_create();assert(e);LabAgentHost *h=lab_agent_create(e,LAB_AGENT_ALL,"");assert(h);
    const char *over="{\"jsonrpc\":\"2.0\",\"id\":1,\"method\":\"session.create\",\"params\":{\"api_version\":2,\"goal\":\"test\",\"max_experiments\":32}}";
    assert(lab_agent_request(h,over,response,sizeof response)&&strstr(response,"max_experiments")&&strstr(response,"0 to 8"));
    start(h,LAB_AGENT_ALL);
    assert(!call(h,"part.create","{\"name\":\"unreviewed\"}"));assert(lab_entity_count(lab_project(e))==0);
    assert(call(h,"draft.create","{}"));
    assert(!call(h,"part.create","{\"name\":2}")&&strstr(response,"argument 'name'"));
    assert(call(h,"part.create","{\"name\":\"plate\"}"));assert(lab_entity_count(lab_project(e))==0);
    assert(call(h,"feature.set","{\"part\":\"1\",\"type\":0,\"name\":\"profile\"}"));
    assert(call(h,"element.set","{\"sketch\":\"2\",\"type\":2,\"fixed_mask\":15,\"expression\":[\"0 mm\",\"0 mm\",\"80 mm\",\"50 mm\"]}"));
    assert(call(h,"feature.set","{\"part\":\"1\",\"input\":\"2\",\"type\":1,\"name\":\"solid\",\"expression\":[\"8 mm\"]}"));
    assert(call(h,"part.inspect","{\"id\":\"1\"}"));double vol;assert(lab_json_number(&answer,lab_json_get(&answer,data(),"volume_m3"),&vol)&&vol>0);
    assert(call(h,"transaction.begin","{}"));assert(call(h,"entity.rename","{\"id\":\"1\",\"name\":\"temporary\"}"));assert(!call(h,"entity.reparent","{\"id\":\"1\",\"parent\":\"1\"}"));assert(call(h,"entity.inspect","{\"id\":\"1\"}"));assert(strstr(response,"plate")&&!strstr(response,"temporary"));
    assert(call(h,"draft.diff","{}"));assert(strstr(response,"CREATE"));assert(call(h,"draft.commit","{}"));assert(lab_entity_count(lab_project(e))==1);assert(lab_history_entries(e)==1);assert(!lab_undo(e).code&&lab_entity_count(lab_project(e))==0);assert(!lab_redo(e).code&&lab_feature_count(lab_project(e))==2);
    /* Phase 24A: a session reviews one candidate; once applied it is finished and the history it recorded cannot be rewritten (tests/test_agent_sessions.c has the whole table). */
    assert(!call(h,"draft.create","{}")&&strstr(response,"INVALID_SESSION_STATE"));assert(!call(h,"draft.discard","{}")&&strstr(response,"INVALID_SESSION_STATE"));assert(!call(h,"session.cancel","{}")&&strstr(response,"INVALID_SESSION_STATE"));
    start(h,LAB_AGENT_ALL);
    assert(call(h,"draft.create","{}"));LabCommand c={.kind=LAB_RENAME,.id=1,.name="human"};assert(!lab_apply(e,&c).code);assert(!call(h,"draft.commit","{}")&&strstr(response,"PROJECT_REVISION_CONFLICT"));assert(call(h,"draft.discard","{}"));
    assert(!call(h,"draft.create","{}")&&strstr(response,"INVALID_SESSION_STATE"));start(h,LAB_AGENT_ALL);
    assert(call(h,"draft.create","{}"));assert(call(h,"material.set","{\"name\":\"example\",\"density\":1000}"));
    assert(!call(h,"feature.set","{\"part\":1,\"name\":\"bad\"}"));assert(!call(h,"entity.rename","{\"id\":\"1\",\"name\":\"x\",\"shell\":\"echo bad\"}"));
    assert(call(h,"experiment.create","{}"));assert(call(h,"experiment.run","{\"id\":\"1\",\"steps\":10}"));lab_agent_tick(h,10);assert(call(h,"experiment.status","{\"id\":\"1\"}"));assert(strstr(response,"\"complete\":true"));assert(!call(h,"experiment.run","{\"id\":\"1\",\"steps\":1}"));
    assert(call(h,"experiment.create","{}"));assert(call(h,"experiment.run","{\"id\":\"2\",\"steps\":10}"));lab_agent_tick(h,10);assert(call(h,"experiment.compare","{\"a\":\"1\",\"b\":\"2\",\"channel\":1}"));
    assert(call(h,"session.permissions","{\"permissions\":1}"));assert(!call(h,"draft.commit","{}")&&strstr(response,"PERMISSION_DENIED"));assert(!call(h,"session.permissions","{\"permissions\":63}"));assert(call(h,"session.audit","{}"));
    start(h,LAB_AGENT_READ);assert(!call(h,"simulation.create","{}"));assert(!call(h,"part.create","{\"name\":\"x\"}"));assert(call(h,"model_cards.list","{}"));assert(call(h,"session.cancel","{}"));assert(!call(h,"project.inspect","{}")&&strstr(response,"CANCELLED"));
    start(h,LAB_AGENT_ALL);assert(call(h,"draft.create","{}"));assert(call(h,"transaction.begin","{}"));assert(call(h,"entity.rename","{\"id\":\"1\",\"name\":\"rollback unknown\"}"));assert(!call(h,"no.such.tool","{}"));assert(call(h,"entity.inspect","{\"id\":\"1\"}"));assert(!strstr(response,"rollback unknown"));
    for(unsigned i=0;i<512;i++) { assert(call(h,"draft.inspect","{}")); }
    assert(!call(h,"part.create","{\"name\":\"unlogged\"}")&&strstr(response,"BUDGET_EXHAUSTED"));
    char small[16];assert(!lab_agent_request(h,"{}",small,sizeof small));
    lab_json_free(&answer);lab_agent_destroy(h);lab_editor_destroy(e);puts("Agent API: JSON boundaries, typed CAD, draft isolation, transaction rollback, atomic undo/redo, revision conflict, experiments and permissions PASS");return 0;
}
