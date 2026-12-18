#ifndef LAB_UI3_FIXTURE_H
#define LAB_UI3_FIXTURE_H
/* UI-3: what the Assistant tests share (test_ui_assistant, test_ui_layout, test_ui_rules). The strip of tests/fixtures/task (a beam, a four-level ladder in 0.15 s) and the demo project with the persisted tasks of
   the Box are the two projects; an evaluator that can be HELD (a run that stays at its Nth attempt, for as long as a state has to be looked at) replaces the solves where a state, not a verdict, is the subject.
   The includer defines CHECK and has included app.h, assistant_ui.h and questions.h. */
#include "../src/app/assistant_ui.h"
#include "task_support.h"
#include <inttypes.h>
#include <stdlib.h>
#include <unistd.h>
/* The strip is only ever opened as a copy of the process: a project has one writer, and opening the fixture in place would leave its lock in the repository. */
#include <sys/socket.h>
/* The UI scenarios call the host directly. On a runner without bind(2), exercise
   normal polling and a disconnect through a local peer. */
static inline void ui3_listen(LabApp *a,const char *path){
    if(!getenv("LAB_TEST_SOCKETPAIR")){CHECK(lab_agent_ui_listen(a,path));return;}
    int fd[2];CHECK(!socketpair(AF_UNIX,SOCK_STREAM,0,fd));
    a->agent->lock=lab_project_writer_lock(a->path);CHECK(a->agent->lock>=0);
    snprintf(a->agent->socket,sizeof a->agent->socket,"%s",path);
    a->agent->server=lab_agent_server_peers(a->agent->host,fd,1);CHECK(a->agent->server);
    close(fd[1]);
}
static char ui3_strip_path[160];
static inline void ui3_strip_cleanup(void){char cmd[600];snprintf(cmd,sizeof cmd,"rm -rf %.160s %.160s.writer.lock",ui3_strip_path,ui3_strip_path);if(system(cmd)){}}
static inline const char *ui3_strip_copy(void){
    if(!ui3_strip_path[0]){char word[16]={0};unsigned long pid=(unsigned long)getpid();for(unsigned i=0;i<12&&pid;i++,pid/=26)word[i]=(char)('a'+pid%26);   /* letters, not digits: the name of a project is drawn and R5 counts digits */
        snprintf(ui3_strip_path,sizeof ui3_strip_path,"build/ui3_fixture_%s.lab",word);char cmd[600];snprintf(cmd,sizeof cmd,"rm -rf %.160s %.160s.writer.lock && cp -R tests/fixtures/task/strip.lab %.160s",ui3_strip_path,ui3_strip_path,ui3_strip_path);CHECK(system(cmd)==0);atexit(ui3_strip_cleanup);}
    return ui3_strip_path;
}
static inline LabId ui3_parameter(LabApp *a,const char *name){const LabProject *p=lab_project(a->editor);for(size_t i=0;i<lab_parameter_count(p);i++){if(!strcmp(lab_parameter_at(p,i)->name,name)){return lab_parameter_at(p,i)->id;}}return 0;}
static inline LabId ui3_requirement(LabApp *a,const char *name){const LabProject *p=lab_project(a->editor);for(size_t i=0;i<lab_requirement_count(p);i++){if(!strcmp(lab_requirement_at(p,i)->name,name)){return lab_requirement_at(p,i)->id;}}return 0;}
/* The sentence of the thin strip: the lightest t that keeps the buckling factor at least 2 and the mass at most 1 kg, a larger t being safer (when `safer`). */
static inline void ui3_say(LabApp *a,bool safer,unsigned engine){
    AsCompose *c=&AS(a)->compose;c->param[0]=ui3_parameter(a,"t");c->param_count=1;c->req[0]=ui3_requirement(a,"Buckling factor at least 2");c->req[1]=ui3_requirement(a,"Mass at most 1 kg");c->req_count=2;
    c->safer=safer?1:0;c->sense=AS_SENSE_LIGHT;c->range_set=false;c->defaults_key=0;c->engine=engine;
}
/* ---- the Engineering API of the window, as an external client calls it ---- */
static char ui3_reply[LAB_AGENT_RESPONSE_BYTES];
static inline const char *ui3_call(LabApp *a,const char *session,const char *name,const char *arguments){
    char req[4096];snprintf(req,sizeof req,"{\"jsonrpc\":\"2.0\",\"id\":1,\"method\":\"tools.call\",\"params\":{\"api_version\":2,\"session\":\"%s\",\"name\":\"%s\",\"arguments\":%s}}",session,name,arguments);
    lab_agent_request(lab_app_agent_host(a),req,ui3_reply,sizeof ui3_reply);return ui3_reply;
}
static inline void ui3_open_session(LabApp *a,char token[33],const char *goal){
    char req[512];snprintf(req,sizeof req,"{\"jsonrpc\":\"2.0\",\"id\":1,\"method\":\"session.create\",\"params\":{\"api_version\":2,\"goal\":\"%s\",\"permissions\":63}}",goal);
    lab_agent_request(lab_app_agent_host(a),req,ui3_reply,sizeof ui3_reply);const char *at=strstr(ui3_reply,"\"session\":\"");CHECK(at);memcpy(token,at+11,32);token[32]=0;
}
/* ---- an evaluator that works like the real one, in a fixed number of polls, and that can be held ---- */
static bool ui3_hold;static Analytic ui3_analytic;static AnalyticBinding ui3_binding;static LabTaskEvaluator ui3_evaluator;
static inline bool ui3_poll(void *user,void *handle,LabRequirementOutcome outcomes[LAB_TASK_REQUIREMENTS],char *failure,size_t capacity,bool *cancelled){
    if(ui3_hold&&!((AnalyticHandle *)handle)->cancelled){*cancelled=false;failure[0]=0;return false;}
    return bound_poll(user,handle,outcomes,failure,capacity,cancelled);
}
static inline void ui3_use_held(LabApp *a,unsigned delay){
    ui3_hold=false;ui3_analytic=(Analytic){.band=.005,.delay=delay,.lambda_scale=1};LabTaskEvaluator inner=support_evaluator(&ui3_analytic,&ui3_binding);
    ui3_evaluator=(LabTaskEvaluator){.begin=inner.begin,.poll=ui3_poll,.cancel=inner.cancel,.end=inner.end,.user=inner.user};lab_assistant_use_evaluator(a,&ui3_evaluator);
}
/* Delegates the strip's task on the held evaluator and holds the run at its Nth attempt. */
static inline LabId ui3_running_at(LabApp *a,unsigned attempts,unsigned width,unsigned height){
    ui3_use_held(a,4);ui3_say(a,true,LAB_TASK_ENGINE_LOCAL);lab_app_open_chapter(a,LAB_CHAPTER_ASSISTANT);lab_app_frame(a,(int)width,(int)height);
    LabResult r=lab_assistant_delegate(a);CHECK(!r.code);LabId id=r.id;
    for(unsigned i=0;i<4000;i++){lab_app_frame(a,(int)width,(int)height);const LabTaskRun *run=lab_task_run(a->editor,id);if(run&&run->attempts>=attempts)break;}
    ui3_hold=true;CHECK(lab_task_state(a->editor,id)==LAB_TASK_RUNNING);return id;
}
#endif
