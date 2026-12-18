#include "lab/platform.h"
#include "agent_ui.h"
#include "readable_ui.h"
#include "assistant_ui.h"
#include "results.h"
#include <inttypes.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/un.h>
#include <unistd.h>

/* The Engineering API host of the window: its lifecycle, its socket, the calls the Assistant makes on the person's behalf, the provider session of the settings, and the local run of a task. The
   drawing of the former AGENT panel was here; since UI-3 the Assistant chapter (assistant.c) and the Assistant settings (assistant_settings.c) draw everything, and this file holds only what they
   need from the host. */
/* v0.1: a session of the window's host may ask for up to 32 experiments (a four-level convergence study is four of them; the live GPT run spent its eight on two candidates); the default of a
   session stays 8 (docs/AGENT_SESSIONS.md, "Limits and resources": a client that wants more asks for it, e.g. tools/lab_mcp.py --max-experiments 32). */
static LabAgentHost *window_host(LabAgentHost *h){if(h){
    static const bool ask=false;h->window_auto_apply=&ask;
    (void)lab_agent_set_limits(h,&(LabAgentLimits){.max_sessions=LAB_AGENT_SESSIONS,.max_experiments=32});
}return h;}
static void note(LabApp *a,const char *message,bool failed){LabResult r={.code=failed?LAB_INVALID:LAB_OK};snprintf(r.message,sizeof r.message,"%.191s",message);lab_app_status(a,r);}
bool lab_agent_ui_init(LabApp *a){
    a->agent=calloc(1,sizeof *a->agent);if(!a->agent){return false;}struct LabAgentUi *u=a->agent;u->lock=-1;u->host=window_host(lab_agent_create(a->editor,LAB_AGENT_ALL,a->path));u->response=malloc(LAB_AGENT_RESPONSE_BYTES);u->config=(LabProviderConfig){.mode=LAB_PROVIDER_EXTERNAL,.timeout=30,.max_iterations=32,.max_calls=128,.max_steps=100000,.permissions=31};strcpy(u->budget,"128");strcpy(u->goal,"Inspect the project, propose a measurable engineering improvement in a draft, and report evidence.");
    char dir[LAB_PATH_CAP];if(!lab_state_path(dir,sizeof dir,"agent")||!lab_mkdirs(dir)||!lab_path_join(u->config_path,sizeof u->config_path,dir,"provider.json"))return false;
    (void)lab_provider_config_load(u->config_path,&u->config);
    return u->host&&u->response;
}
bool lab_agent_ui_listen(LabApp *a,const char *path){struct LabAgentUi *u=a->agent;if(!u){return false;}u->lock=lab_project_writer_lock(a->path);if(u->lock<0){note(a,"Project is already owned by another live editor",true);return false;}if(path){if(strlen(path)>=sizeof u->socket){note(a,"Local API socket path is too long; choose a shorter LAB_AGENT_SOCKET path",true);return false;}strcpy(u->socket,path);}else if(!lab_state_path(u->socket,sizeof u->socket,"agent/laboratory.sock")){return false;}if(strlen(u->socket)>=sizeof((struct sockaddr_un){0}.sun_path)){char m[200];snprintf(m,sizeof m,"The local API socket path is %zu bytes: a Unix socket allows %zu. Set LAB_AGENT_SOCKET to a shorter path",strlen(u->socket),sizeof((struct sockaddr_un){0}.sun_path)-1);note(a,m,true);return false;}   /* v0.1: said, not "already owned" */
    u->server=lab_agent_server_create(u->host,u->socket);if(!u->server){note(a,"Cannot start local API socket; path may already be owned",true);return false;}return true;}
void lab_agent_ui_destroy(LabApp *a){if(!a->agent){return;}struct LabAgentUi *u=a->agent;lab_agent_runtime_destroy(u->runtime);lab_agent_server_destroy(u->server);lab_agent_destroy(u->host);lab_json_free(&u->parsed);free(u->response);if(u->lock>=0){lab_project_writer_unlock(u->lock);}free(u);a->agent=NULL;}
/* An API `project.save` writes the whole project, the journal of the tasks included: from that moment nothing is unsaved. The serial is read here, in the frame the save was seen, on the one thread that
   writes it. */
void lab_agent_ui_tick(LabApp *a){
    if(!a->agent){return;}struct LabAgentUi *u=a->agent;uint64_t before=lab_project_revision(lab_project(a->editor));
    lab_agent_server_poll(u->server);
    if(u->observed_save_serial!=u->host->save_serial){a->saved_serial=lab_editor_content_serial(a->editor);u->observed_save_serial=u->host->save_serial;}
    lab_agent_tick(u->host,8);lab_agent_runtime_tick(u->runtime);
    if(u->known_sessions!=u->host->session_serial){
        u->known_sessions=u->host->session_serial;
        size_t left=agent_free_slots(u->host);
        if(left<=4){
            char msg[168];snprintf(msg,sizeof msg,"Agent sessions remaining: %zu. Export audits, save and reopen the project for more.",left);
            if(a->readable)lab_readable_warn(a,msg);else note(a,msg,false);
        }
    }
    /* UI-4 step 4b: a change of the live model through the API is the session's whose last call left the model at this revision, by the identity it declared */
    uint64_t after=lab_project_revision(lab_project(a->editor));
    if(after!=before){
        const AgentSession *by=NULL;for(size_t i=0;i<u->host->count;i++){const AgentSession *s=&u->host->sessions[i];if(s->audit_count&&s->audit[s->audit_count-1].after==after&&s->audit[s->audit_count-1].before!=after)by=s;}
        char who[64]="an agent",tip[240];if(by)as_session_who(by,who,sizeof who);
        snprintf(tip,sizeof tip,"Changed by %s through the Engineering API%s — declared by the client, not verified",who,by&&by->audit_count&&!strcmp(by->audit[by->audit_count-1].tool,"draft.commit")?" (its draft, committed)":"");
        lab_readable_attribute(a,who,tip);
    }
}
LabAgentHost *lab_app_agent_host(LabApp *a){return a->agent?a->agent->host:NULL;}
bool lab_app_owns_project(const LabApp *a){return a->agent&&a->agent->lock>=0;}
const char *lab_app_agent_socket(const LabApp *a){return a->agent&&a->agent->server?a->agent->socket:"";}
unsigned lab_app_agent_clients(const LabApp *a){return a->agent?lab_agent_server_clients(a->agent->server):0;}

/* ---------- calls on the person's behalf ---------- */
LabResult lab_app_agent_call(LabApp *a,size_t session,const char *tool,const char *arguments){
    struct LabAgentUi *u=a->agent;if(!u)return (LabResult){.code=LAB_NOT_FOUND,.message="no agent host"};
    const char *token=lab_agent_session_token(u->host,session);if(!token)return (LabResult){.code=LAB_NOT_FOUND,.message="No agent session selected"};
    char req[4096];snprintf(req,sizeof req,"{\"jsonrpc\":\"2.0\",\"id\":1,\"method\":\"tools.call\",\"params\":{\"api_version\":2,\"session\":\"%s\",\"name\":\"%s\",\"arguments\":%s}}",token,tool,arguments?arguments:"{}");
    lab_json_free(&u->parsed);lab_agent_local_request(u->host,req,u->response,LAB_AGENT_RESPONSE_BYTES);
    if(!lab_json_parse(&u->parsed,u->response))return (LabResult){.code=LAB_INVALID,.message="the API answered something that is not JSON"};
    unsigned error=lab_json_get(&u->parsed,1,"error");
    if(error){const char *message=lab_json_string(&u->parsed,lab_json_get(&u->parsed,error,"message"));LabResult r={.code=LAB_INVALID};snprintf(r.message,sizeof r.message,"%.191s",message?message:"API failure");return r;}
    return (LabResult){.code=LAB_OK,.message="ok"};
}

/* ---------- the provider session of the settings ---------- */
LabProviderConfig *lab_app_provider_config(LabApp *a){return a->agent?&a->agent->config:NULL;}
char *lab_app_provider_goal(LabApp *a,size_t *capacity){if(capacity){*capacity=sizeof a->agent->goal;}return a->agent->goal;}
char *lab_app_provider_budget(LabApp *a,size_t *capacity){if(capacity){*capacity=sizeof a->agent->budget;}return a->agent->budget;}
bool lab_app_provider_running(const LabApp *a){return a->agent&&a->agent->runtime&&!lab_agent_runtime_done(a->agent->runtime);}
LabResult lab_app_provider_run(LabApp *a){
    struct LabAgentUi *u=a->agent;LabProviderConfig *c=&u->config;
    if(c->mode==LAB_PROVIDER_EXTERNAL)return (LabResult){.code=LAB_OK,.message="An agent you run yourself connects through the Engineering API: nothing is started here"};
    if(u->runtime&&!lab_agent_runtime_done(u->runtime))return (LabResult){.code=LAB_CONFLICT,.message="Cancel the current provider request first"};
    if((c->mode==LAB_PROVIDER_OPENAI||c->mode==LAB_PROVIDER_ANTHROPIC)&&(!*c->model||!getenv(c->mode==LAB_PROVIDER_OPENAI?"OPENAI_API_KEY":"ANTHROPIC_API_KEY")||!*getenv(c->mode==LAB_PROVIDER_OPENAI?"OPENAI_API_KEY":"ANTHROPIC_API_KEY")))
        return (LabResult){.code=LAB_INVALID,.message="Credentials are not configured: set a model and the API key first. Nothing was started."};   /* no session that says "Running" and cannot run (L18) */
    char *end;unsigned long budget=strtoul(u->budget,&end,10);if(*end||!budget||budget>512)return (LabResult){.code=LAB_INVALID,.message="Budget must be 1..512"};
    c->max_calls=(unsigned)budget;lab_agent_runtime_destroy(u->runtime);u->runtime=lab_agent_runtime_create(u->host,c,u->goal);
    if(!u->runtime)return (LabResult){.code=LAB_INVALID,.message="Provider not configured or session limit reached"};
    return (LabResult){.code=LAB_OK,.message="provider session started"};
}
void lab_app_provider_cancel(LabApp *a){if(a->agent&&a->agent->runtime)lab_agent_runtime_cancel(a->agent->runtime);}
LabResult lab_app_provider_save(LabApp *a){return lab_provider_config_save(a->agent->config_path,&a->agent->config);}

/* ---------- the local run of a task, and the claims of external agents ---------- */
LabResult lab_app_task_run(LabApp *a,LabId task,unsigned parallel,const LabTaskEvaluator *evaluator){
    LabAgentHost *h=lab_app_agent_host(a);if(!h)return (LabResult){.code=LAB_NOT_FOUND,.message="no agent host"};
    if(h->task_runner)return (LabResult){.code=LAB_CONFLICT,.id=h->task_runner_task,.message="another task is running on this Mac: one local run at a time"};
    if(!lab_task(lab_project(a->editor),task))return (LabResult){.code=LAB_NOT_FOUND,.id=task,.message="task not found"};
    LabTaskRunnerOptions options={.parallel=parallel?parallel:1,.backend=LAB_COMPUTE_CPU,.evaluator=evaluator};LabTaskRunner *runner=NULL;
    LabResult r=lab_task_runner_start(a->editor,task,&options,&runner);if(r.code)return r;
    h->task_runner=runner;h->task_runner_task=task;return (LabResult){.code=LAB_OK,.id=task,.message="task started"};
}
LabResult lab_app_task_cancel(LabApp *a,LabId task){
    LabAgentHost *h=lab_app_agent_host(a);if(!h)return (LabResult){.code=LAB_NOT_FOUND,.message="no agent host"};
    const LabTaskRun *run=lab_task_run(a->editor,task);if(!run)return lab_task_can(LAB_TASK_DRAFT,LAB_TASK_EVENT_CANCEL);
    LabResult can=lab_task_can((LabTaskState)run->state,LAB_TASK_EVENT_CANCEL);if(can.code)return can;
    if(h->task_runner&&h->task_runner_task==task){lab_task_runner_cancel(h->task_runner);return (LabResult){.code=LAB_OK,.id=task,.message="cancellation requested"};}
    /* an external agent's run: the person ends it, the host releases the claim at its next tick */
    LabTaskFinish f={.event=LAB_TASK_EVENT_CANCEL,.reason=LAB_TASK_CANCELLED_BY_USER,.note="cancelled by the user while an external client was working"};
    char summary[LAB_TASK_SUMMARY];lab_task_summary(a->editor,task,&f,summary,sizeof summary);f.summary=summary;
    return lab_task_run_finish(a->editor,task,&f);
}
LabId lab_app_task_running(LabApp *a,LabTaskProgress *progress){
    LabAgentHost *h=lab_app_agent_host(a);if(!h||!h->task_runner)return 0;
    if(progress)*progress=lab_task_runner_step(h->task_runner);   /* the same call task.inspect makes: it only advances the search */
    return h->task_runner_task;
}
bool lab_app_task_claimed(const LabApp *a,LabId task){
    const LabAgentHost *h=a->agent?a->agent->host:NULL;if(!h)return false;
    for(size_t i=0;i<LAB_TASK_LIMIT;i++)if(h->claims[i].active&&h->claims[i].task==task)return true;
    return false;
}

/* Prepare the new model and acquire ownership before replacing the live host. */
LabResult lab_app_open_project(LabApp *a,const char *path){
    if(!path||strlen(path)>=sizeof a->path)return (LabResult){.code=LAB_INVALID,.message="Project path too long"};
    if(lab_in_transaction(a->editor)||lab_app_unsaved(a))return (LabResult){.code=LAB_CONFLICT,.message="Save your changes before opening another project"};   /* the journal of the tasks is part of them */
    int lock=lab_project_writer_lock(path);if(lock<0)return (LabResult){.code=LAB_CONFLICT,.message="Project is already open in another editor"};
    LabEditor *editor=lab_editor_create();LabCadCache *cad=lab_cad_cache_create();LabAgentHost *host=NULL;LabResult r={.code=LAB_OOM,.message="Cannot allocate project view"};
    if(!editor||!cad)goto failed;
    r=lab_load(editor,path);if(r.code)goto failed;
    r=lab_cad_update(cad,lab_project(editor));if(r.code)goto failed;
    host=window_host(lab_agent_create(editor,LAB_AGENT_ALL,path));if(!host){r=(LabResult){.code=LAB_OOM,.message="Cannot create project API host"};goto failed;}
    struct LabAgentUi *u=a->agent;LabAgentServer *server=NULL;
    if(u->server){lab_agent_server_destroy(u->server);u->server=NULL;server=lab_agent_server_create(host,u->socket);if(!server){u->server=lab_agent_server_create(u->host,u->socket);r=(LabResult){.code=LAB_IO,.message="Cannot reopen project API socket"};goto failed;}}
    lab_fluid_ui_destroy(a);a->fluid_panel=false;a->wire_fitted=false;
    lab_hub_reset(a);lab_structural_ui_destroy(a);a->structural_panel=false;lab_assistant_reset(a);
    lab_mechanics_destroy(a);a->run=NULL;a->simulation_cad=NULL;a->experiment_count=0;a->experiment_selected=a->compare_selected=0;a->simulation_running=false;a->simulation_accumulator=0;
    lab_agent_runtime_destroy(u->runtime);u->runtime=NULL;lab_agent_destroy(u->host);lab_project_writer_unlock(u->lock);
    lab_editor_destroy(a->editor);lab_cad_cache_destroy(a->cad);a->editor=editor;a->cad=cad;u->host=host;if(a->readable)host->window_auto_apply=&a->readable->auto_apply;u->server=server;u->lock=lock;u->known_sessions=0;u->observed_save_serial=0;
    strcpy(a->path,path);a->saved_serial=lab_editor_content_serial(editor);a->selected=a->selected_feature=a->selected_element=a->selected_constraint=0;a->electrical_selected=a->controller_selected=a->mechanics_selected=a->net_selected=a->pin_selected=0;a->inspector_scroll=0;a->tree_scroll=0;lab_ui_clear_focus(&a->ui);lab_app_frame_selection(a,true);
    return (LabResult){.message="Project opened"};
failed:lab_agent_destroy(host);lab_editor_destroy(editor);lab_cad_cache_destroy(cad);lab_project_writer_unlock(lock);return r;
}
