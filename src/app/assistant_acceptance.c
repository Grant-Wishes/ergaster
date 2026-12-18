#include "assistant_ui.h"
#include "readable_ui.h"
#include "lab/platform.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <sys/wait.h>

/* Native acceptance of the Assistant chapter on the real window (UI-3), the four scenarios of the brief:
   (2) the task of the Box that the demo already holds (the thinnest wall, buckling at least 3), shown from the data the project persisted, nothing run again;
   (3) the task of the demo that ends NOT_DETERMINABLE, with the core's own text and the ways forward;
   (1) a quick task made and run live on the strip (a beam, a four-level ladder in a fraction of a second): sentence -> Delegate -> the engine works while the window draws -> proposal -> Compare -> Accept -> Undo,
       the unsaved journal and the question on closing;
   (4) an external agent, scripted without a language model, that takes a task over through the public socket while the window shows who it is (declared, not verified), what it tried and what it proposes.
   Each scenario holds the window at the moments of interest (LAB_ACCEPTANCE_HOLD_DIR: the screenshots of the report are taken from these). */
static void check(LabApp *a,bool ok,const char *message){a->acceptance_checks++;printf("%s assistant acceptance: %s\n",ok?"PASS":"FAIL",message);if(!ok)a->failed=true;}
static bool find(LabApp *a,const char *label){return lab_ui_find(&a->ui,label,0,&(LabRect){0});}
static unsigned pause_frames;
static void press(LabApp *a,const char *label){if(!find(a,label)){printf("FAIL assistant acceptance: no control '%s'\n",label);a->failed=true;return;}lab_acceptance_control(a,label,0);pause_frames=1;}
static void escape(LabApp *a){lab_app_event(a,&(LabEvent){.kind=LAB_EVENT_KEY,.key=LAB_KEY_ESCAPE});pause_frames=1;}
static LabId task_with(LabApp *a,const char *part){const LabProject *p=lab_project(a->editor);for(size_t i=0;i<lab_task_count(p);i++){if(strstr(lab_task_at(p,i)->name,part)){return lab_task_at(p,i)->id;}}return 0;}
static LabId named(LabApp *a,const char *name){const LabProject *p=lab_project(a->editor);for(size_t i=0;i<lab_task_count(p);i++){if(!strcmp(lab_task_at(p,i)->name,name)){return lab_task_at(p,i)->id;}}return 0;}
static void say_the_strip_task(LabApp *a,unsigned *step,const char *engine_item){
    /* the sentence, clicked as a person does: what changes, the requirements, the direction that is safer; the step is the one the sentence returns to */
    switch((*step)++){
    case 0:if(engine_item){press(a,"This Mac · no AI");}break;
    case 1:if(engine_item){press(a,engine_item);}break;
    case 2:press(a,"what changes");break;
    case 3:press(a,"t");break;
    case 4:escape(a);break;
    case 5:press(a,"the requirements");break;
    case 6:press(a,"Buckling factor at least 2");break;
    case 7:press(a,"Mass at most 1 kg");break;
    case 8:escape(a);break;
    case 9:press(a,"larger or smaller?");break;
    case 10:press(a,"larger");break;
    }
}
void lab_assistant_acceptance_tick(LabApp *a){
    static char demo_path[96],strip_path[96];
    static bool previous_auto,worker_mode;
    static uint64_t before_task;
    static unsigned stage,sentence;static double last_tick,longest_gap,started,run_started;static uint64_t serial0;static size_t runs0;static LabId task;static LabProcess child={.input=-1,.output=-1};static unsigned frames_in_run,seen_attempts,working;
    if(a->failed){
        if(worker_mode){
            lab_process_stop(&child);
            (void)lab_readable_set_auto_apply(a,previous_auto,false);
        }
        a->quit=true;return;
    }
    if(lab_acceptance_resizing(a))return;   /* v0.1: the window manager resized the window this frame: the controls are elsewhere (acceptance.c) */
    if(pause_frames){pause_frames--;return;}
    double now=lab_monotonic_seconds();double gap=last_tick?now-last_tick:0;last_tick=now;char cmd[600];
    switch(stage++){
    /* ---------- scenarios 2 and 3: the Box of the demo, from what the project persisted ---------- */
    case 0:{bool copied=lab_acceptance_project(demo_path,true,false);check(a,copied,"copy of the demo project");if(!copied)return;
        a->saved_serial=lab_editor_content_serial(a->editor);LabResult r=lab_app_open_project(a,demo_path);check(a,!r.code,r.message);break;}
    case 1:press(a,"Assistant");break;
    case 2:check(a,lab_assistant_active(a)&&a->workspace==LAB_WORKSPACE_AGENT,"the Assistant is a chapter of its own, not a panel of connectors");
        serial0=lab_editor_content_serial(a->editor);runs0=lab_task_run_count(a->editor);check(a,lab_task_count(lab_project(a->editor))==2&&runs0==2,"the project holds two tasks and their runs, as it persisted them");
        {LabId proposal=task_with(a,"two tip-load cases");const LabTaskRun *run=lab_task_run(a->editor,proposal);check(a,run&&run->state==LAB_TASK_PROPOSAL_READY&&run->has_proposal&&run->attempts==9&&run->summary[0],"the persisted run: a proposal of the core, nine attempts, its summary");
            check(a,lab_assistant_view(a)==LAB_ASSISTANT_TASK&&lab_assistant_task(a)==proposal,"the proposal that waits for a decision is the one on screen");}
        check(a,find(a,"Accept")&&find(a,"Reject")&&find(a,"Compare"),"the card offers to accept, reject or compare");check(a,lab_hub_active(a,0)==0&&!lab_app_task_running(a,NULL),"nothing was run again: the data shown is the persisted journal");
        check(a,!lab_app_unsaved(a),"a project that was only opened is not unsaved");break;
    case 3:lab_acceptance_hold(a,"assistant-proposal-persisted");break;
    case 4:{LabId none=task_with(a,"every load case");snprintf(cmd,sizeof cmd,"%s",lab_task(lab_project(a->editor),none)->name);press(a,cmd);break;}
    case 5:{LabId none=task_with(a,"every load case");const LabTaskRun *run=lab_task_run(a->editor,none);
        check(a,lab_assistant_task(a)==none&&run&&run->state==LAB_TASK_NO_SOLUTION&&run->reason==LAB_TASK_NOT_DETERMINABLE,"the other task ended NOT_DETERMINABLE, which the column does not call a solution that does not exist");
        check(a,strstr(run->summary,"NOT evidence that no solution exists")!=NULL,"and the core's text, which the card draws whole, says it is not evidence that none exists");
        check(a,find(a,"Widen the range")&&find(a,"Run again as a copy")&&find(a,"See its answer")&&find(a,"Open its question"),"what can be done: widen the range, review the requirement that could not be judged, open the question that blocks it");
        check(a,lab_editor_content_serial(a->editor)==serial0,"looking at it changed nothing");}break;
    case 6:lab_acceptance_hold(a,"assistant-not-determinable");break;
    case 7:press(a,"See its answer");break;
    case 8:check(a,a->workspace==LAB_WORKSPACE_ANALYZE&&lab_result_active(a),"\"See its answer\" opens the Result of the requirement that could not be judged");lab_acceptance_hold(a,"assistant-to-result");break;
    case 9:press(a,"Assistant");break;
    /* ---------- scenario 1: a quick task, made and run live ---------- */
    case 10:{bool copied=lab_acceptance_project(strip_path,false,true);check(a,copied,"copy of the strip: a beam whose four-level ladder takes a fraction of a second");if(!copied)return;
        a->saved_serial=lab_editor_content_serial(a->editor);LabResult r=lab_app_open_project(a,strip_path);check(a,!r.code,r.message);sentence=0;break;}
    case 11:check(a,lab_assistant_active(a)&&lab_task_count(lab_project(a->editor))==0,"a project with no task opens on the sentence");check(a,find(a,"what changes")&&find(a,"the requirements")&&find(a,"larger or smaller?"),"\"Make [..] so that [..] stay met, a [..] value is safer\": what is missing is a dashed chip");
        {LabResult r=lab_assistant_compose_check(a,NULL);check(a,r.code&&strstr(r.message,"Choose what changes"),"Delegate waits: the sentence says what is missing");}break;
    case 12:say_the_strip_task(a,&sentence,NULL);if(sentence<11){stage--;}break;
    case 13:{LabTask t;LabResult r=lab_assistant_compose_check(a,&t);check(a,!r.code&&t.variable[0].safer==LAB_TASK_SAFER_UP&&t.requirement_count==2,"the sentence is a task of 24C: one variable, its range and its step, safer up, two requirements");
        check(a,fabs(t.variable[0].step-2e-5)<1e-12&&lab_task_points(&t.variable[0])==51,"the range holds a whole number of steps of 20 µm around the current wall");}
        lab_acceptance_hold(a,"assistant-sentence");break;
    case 14:press(a,"Delegate");break;
    case 15:task=named(a,"Lightest t");check(a,task&&lab_task_state(a->editor,task)==LAB_TASK_RUNNING,"Delegate creates the task and the engine starts on this Mac");check(a,find(a,"Cancel"),"the run can be cancelled");
        run_started=now;longest_gap=0;frames_in_run=0;a->frame_ms_max=0;break;
    case 16:if(lab_task_state(a->editor,task)==LAB_TASK_RUNNING){frames_in_run++;if(gap>longest_gap){longest_gap=gap;}if(now-run_started>120){check(a,false,"the run ended in time");return;}stage--;return;}
        printf("window during the run: %u frames in %.1f s, longest wait between two frames %.1f ms\n",frames_in_run,now-run_started,longest_gap*1000);
        check(a,longest_gap<.25,"the window kept drawing while the engine worked (no wait of a quarter of a second)");check(a,lab_task_state(a->editor,task)==LAB_TASK_PROPOSAL_READY,"the run proposes");pause_frames=2;break;
    case 17:{const LabTaskRun *run=lab_task_run(a->editor,task);check(a,run&&run->has_proposal&&run->attempts>=4&&run->engine==LAB_TASK_ENGINE_LOCAL&&!strncmp(run->client,"local-deterministic",19),"the attempts are the journal's; the engine is the deterministic one, no model");
        check(a,find(a,"Accept")&&find(a,"Compare")&&find(a,"Reject"),"the proposal card: parameters before and after, the verdicts of the core, Reject, Compare, Accept");check(a,lab_app_unsaved(a),"the project is unsaved: a run and its attempts are content, though no revision moved");}
        lab_acceptance_hold(a,"assistant-proposal-live");break;
    case 18:press(a,"Compare");break;
    case 19:check(a,a->workspace==LAB_WORKSPACE_ANALYZE&&lab_result_compare(a)&&lab_result_variant(a)==lab_task_run(a->editor,task)->proposal_variant,"Compare opens the Result in Compare on the variant that was proposed");lab_acceptance_hold(a,"assistant-compare");break;
    case 20:press(a,"Assistant");break;
    case 21:lab_assistant_select_task(a,task);pause_frames=2;break;
    case 22:press(a,"Accept");break;
    case 23:{const LabTaskRun *run=lab_task_run(a->editor,task);check(a,run->state==LAB_TASK_ACCEPTED&&lab_task_proposal_in_baseline(a->editor,run),"Accept promotes the proposal to the baseline, in one undoable step");check(a,find(a,"Undo")&&lab_assistant_events(a,&(LabAssistantEvent){0},1)==1,"the person is told, with Undo at hand, and the history remembers what, when and by which engine");}
        lab_acceptance_hold(a,"assistant-applied");break;
    case 24:press(a,"Undo");break;
    case 25:check(a,lab_task_state(a->editor,task)==LAB_TASK_ACCEPTED&&!lab_task_proposal_in_baseline(a->editor,lab_task_run(a->editor,task)),"Undo restores the model; the task still says it was applied, and the page says it was undone");lab_acceptance_hold(a,"assistant-undone");break;
    case 26:press(a,"Redo");break;
    case 27:check(a,lab_task_proposal_in_baseline(a->editor,lab_task_run(a->editor,task)),"Redo applies it again");check(a,!lab_app_request_close(a),"closing the window now would lose the run: the window asks first");break;
    case 28:check(a,find(a,"Save and close")&&find(a,"Keep working"),"the question has its three answers");lab_acceptance_hold(a,"assistant-close-asked");break;
    case 29:press(a,"Keep working");break;
    case 30:check(a,!a->quit&&lab_app_unsaved(a),"\"Keep working\" keeps everything");a->save_requested=true;pause_frames=3;break;
    case 31:check(a,!lab_app_unsaved(a)&&lab_app_request_close(a),"saved: the journal is in the project and nothing is asked on closing");sentence=0;break;
    /* ---------- scenario 4: an external agent, scripted, through the public socket ---------- */
    case 32:
        check(a,lab_acceptance_agent_socket(a,strip_path)[0],"a local API socket is listening for the scripted task");
        if(!a->failed)press(a,"+ New task");
        break;
    case 33:say_the_strip_task(a,&sentence,as_engine_label(LAB_TASK_ENGINE_EXTERNAL));if(sentence<11){stage--;}break;
    case 34:press(a,"Delegate");break;
    case 35:task=0;{const LabProject *p=lab_project(a->editor);for(size_t i=0;i<lab_task_count(p);i++)if(lab_task_at(p,i)->engine==LAB_TASK_ENGINE_EXTERNAL)task=lab_task_at(p,i)->id;}
        check(a,task&&lab_task_state(a->editor,task)==LAB_TASK_DRAFT,"a task for an external agent waits for one");check(a,find(a,"Copy the API path")&&lab_app_agent_socket(a)[0],"the card gives the path of the local API to hand to an agent");
        lab_acceptance_hold(a,"assistant-waiting-agent");break;
    case 36:{
        /* Keep Ask through the local decision, even with Auto saved. */
        before_task=lab_project_revision(lab_project(a->editor));
        previous_auto=lab_readable_auto_apply(a);
        worker_mode=!lab_readable_set_auto_apply(a,false,false).code;
        check(a,worker_mode&&!lab_readable_auto_apply(a),"the scripted worker starts in Ask");
        if(a->failed)return;
        const char *python=getenv("LAB_PYTHON");char script[LAB_PATH_CAP];bool path=lab_resource_path(script,sizeof script,"tests/fixtures/agent/task_agent.py");
        const char *args[]={python&&*python?python:"python3",script,lab_app_agent_socket(a),"0.5","--ask",NULL};check(a,path&&lab_process_start(&child,args),"a scripted agent without a language model is started as a separate process, on the public socket");seen_attempts=0;working=0;started=now;}break;
    case 37:{int status;pid_t done=waitpid(child.pid,&status,WNOHANG);const LabTaskRun *run=lab_task_run(a->editor,task);
        if(run&&run->state==LAB_TASK_RUNNING&&run->engine==LAB_TASK_ENGINE_EXTERNAL){
            if(run->attempts>seen_attempts){seen_attempts=run->attempts;check(a,true,"the window shows an attempt the agent has just recorded");}
            if(working==0&&run->attempts>=1){check(a,find(a,"Stop it")&&find(a,"Session 1 · External agent"),"while it works: the task says an agent is working, with a way to stop it, and the session is listed");working=1;pause_frames=3;stage--;return;}   /* three frames, so that the photograph shows the attempt */
            if(working==1){lab_acceptance_hold(a,"assistant-agent-working");working=2;}}
        if(!done){if(now-started>240){lab_process_stop(&child);check(a,false,"the scripted agent finished in time");return;}stage--;return;}
        bool success=done==child.pid&&WIFEXITED(status)&&WEXITSTATUS(status)==0;child.pid=0;lab_process_stop(&child);
        check(a,success,"the scripted agent finished its work through the API");pause_frames=3;}break;
    case 38:{const LabTaskRun *run=lab_task_run(a->editor,task);check(a,run&&run->state==LAB_TASK_PROPOSAL_READY&&run->engine==LAB_TASK_ENGINE_EXTERNAL&&run->attempts==2&&run->has_proposal,"the agent proposed: two attempts, judged by the core, one proposal");
        if(a->failed)return;
        check(a,!run->proposal_variant&&!lab_task_proposal_in_baseline(a->editor,run)&&lab_project_revision(lab_project(a->editor))==before_task,
              "the proposal waits in the journal without publishing a variant or changing the baseline");
        check(a,!strncmp(run->client,"scripted-bisection-agent",24),"its identity is what it declared");lab_assistant_select_task(a,task);}pause_frames=3;break;
    case 39:check(a,find(a,"Accept")&&find(a,"Reject"),"the task card offers the person the decision");lab_acceptance_hold(a,"assistant-agent-proposed");break;
    case 40:press(a,"Session 1 · External agent");break;
    case 41:check(a,lab_assistant_view(a)==LAB_ASSISTANT_SESSION,"the session of the agent opens in the chapter");check(a,AS(a)->changes[0].valid&&AS(a)->changes[0].count>=1,"what it changed in its own draft, in words, not records");check(a,find(a,"Reject")&&find(a,"Apply"),"its draft is reviewed with Apply and Reject");lab_acceptance_hold(a,"assistant-agent-session");break;
    case 42:press(a,"Reject");break;
    case 43:{LabAssistantEvent ev[8];size_t n=lab_assistant_events(a,ev,8);check(a,n>=1&&ev[0].kind==LAB_EVENT_SESSION_REJECTED,"Reject discards the draft; the session says Rejected and the history keeps it");}lab_acceptance_hold(a,"assistant-agent-rejected");break;
    case 44:{snprintf(cmd,sizeof cmd,"%s",lab_task(lab_project(a->editor),task)->name);lab_assistant_select_task(a,task);}pause_frames=3;break;
    case 45:
        check(a,!lab_readable_auto_apply(a)&&lab_task_state(a->editor,task)==LAB_TASK_PROPOSAL_READY&&lab_project_revision(lab_project(a->editor))==before_task,
              "rejecting the working draft leaves the task proposal pending in Ask");
        if(!a->failed)press(a,"Accept");
        break;
    case 46:{LabAssistantEvent ev[16];size_t n=lab_assistant_events(a,ev,16);bool declared=false;for(size_t i=0;i<n;i++)if(ev[i].kind==LAB_EVENT_TASK_ACCEPTED&&strstr(ev[i].engine,"declared by the client, not verified"))declared=true;
        check(a,lab_task_state(a->editor,task)==LAB_TASK_ACCEPTED&&declared&&lab_task_proposal_in_baseline(a->editor,lab_task_run(a->editor,task)),"the person accepts; the history attributes it to the identity the agent declared, not verified");}lab_acceptance_hold(a,"assistant-agent-applied");break;
    case 47:
        check(a,!lab_readable_set_auto_apply(a,previous_auto,false).code&&lab_readable_auto_apply(a)==previous_auto,
              "the original approval mode is restored after the local decision");
        worker_mode=false;
        check(a,!a->canvas.overflow,"the frames stayed within the canvas budget");{LabAssistantEvent ev[1];(void)ev;}a->quit=true;break;
    default:a->quit=true;break;
    }
}
