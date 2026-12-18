#include "assistant_ui.h"
#include "readable_ui.h"
#include "lab/platform.h"
#include "lab/agent.h"
#include "lab/json.h"
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <unistd.h>
#include <sys/wait.h>
extern LabAgentHost *lab_app_agent_host(LabApp *a);
static void check(LabApp *a,bool ok,const char *message){a->acceptance_checks++;if(!ok){a->failed=true;fprintf(stderr,"FAIL agent acceptance: %s\n",message);}else printf("PASS agent: %s\n",message);}
static void edit(LabApp *a,const char *text){lab_app_event(a,&(LabEvent){.kind=LAB_EVENT_KEY,.key='A',.ctrl=true});for(const char *p=text;*p;p++)lab_app_event(a,&(LabEvent){.kind=LAB_EVENT_TEXT,.character=(unsigned char)*p});lab_app_event(a,&(LabEvent){.kind=LAB_EVENT_KEY,.key=LAB_KEY_ENTER});}
void lab_agent_acceptance_tick(LabApp *a){
    static uint64_t before_external;static bool previous_auto,testing_ask;
    static unsigned stage,wait,settle;static bool draft_created;static LabProcess child={.input=-1,.output=-1};static char token[33];char req[1024],out[8192];LabAgentHost *h=lab_app_agent_host(a);
    if(a->failed){
        if(child.pid>0)lab_process_stop(&child);
        if(testing_ask)(void)lab_readable_set_auto_apply(a,previous_auto,false);
        a->quit=true;return;
    }
    if(lab_acceptance_resizing(a))return;   /* v0.1: the window manager resized the window: the controls are elsewhere this frame (acceptance.c) */
    /* UI-3: the former AGENT panel is gone. The same capabilities are used where they live now: the provider session in the Assistant settings (advanced), the review of its candidate in the Assistant, in the activity of the agents. */
    if(stage==0){lab_acceptance_control(a,"Assistant",0);stage++;}
    else if(stage==1){check(a,a->workspace==LAB_WORKSPACE_AGENT&&lab_assistant_active(a),"the Assistant chapter replaces the AGENT panel");lab_acceptance_control(a,"View settings",0);stage++;}
    else if(stage==2){if(settle++<2)return;settle=0;lab_acceptance_control(a,"Assistant settings (advanced)",0);stage++;}
    else if(stage==3){if(settle++<2)return;settle=0;check(a,lab_assistant_settings_is_open(a),"the provider configuration is in the Assistant settings, with what leaves this Mac");lab_acceptance_control(a,"Program",0);stage++;}
    else if(stage==4){if(settle++<2)return;settle=0;lab_acceptance_control(a,NULL,AS_FIELD_ENDPOINT);stage++;}
    else if(stage==5){edit(a,"./tests/fixtures/agent/provider.py");stage++;}
    else if(stage==6){lab_acceptance_control(a,NULL,AS_FIELD_GOAL);stage++;}
    else if(stage==7){edit(a,"success");stage++;}
    else if(stage==8){lab_acceptance_control(a,"Run",0);stage++;}
    else if(stage==9){if(!lab_agent_session_count(h)){if(wait++>120)check(a,false,"provider session started");return;}strcpy(token,lab_agent_session_token(h,0));snprintf(req,sizeof req,"{\"jsonrpc\":\"2.0\",\"id\":1,\"method\":\"tools.call\",\"params\":{\"api_version\":2,\"session\":\"%s\",\"name\":\"session.inspect\",\"arguments\":{}}}",token);lab_agent_request(h,req,out,sizeof out);if(!strstr(out,"AWAITING_REVIEW")){if(wait++>600)check(a,false,"local provider completed");return;}check(a,lab_entity_count(lab_project(a->editor))==0,"provider draft did not mutate live scene");check(a,lab_assistant_view(a)==LAB_ASSISTANT_SESSION&&!lab_assistant_settings_is_open(a),"the session of the provider is on screen, for review");stage++;}
    else if(stage==10){if(settle++<3)return;settle=0;check(a,AS(a)->changes[0].valid&&AS(a)->changes[0].count>=1,"its candidate is listed in words");lab_acceptance_control(a,"Apply",0);stage++;}
    else if(stage==11){check(a,lab_entity_count(lab_project(a->editor))==1,"Apply publishes candidate");lab_acceptance_control(a,"Undo",0);stage++;}
    else if(stage==12){check(a,lab_entity_count(lab_project(a->editor))==0,"Undo applied agent change");lab_acceptance_control(a,"Redo",0);stage++;}
    else if(stage==13){if(draft_created){if(settle++<3)return;   /* frames for the pane to follow the new session */
            lab_acceptance_control(a,"Reject",0);stage++;return;}check(a,lab_entity_count(lab_project(a->editor))==1,"Redo applied agent change");
        /* Phase 24A: a session reviews one candidate and the first one is APPLIED, so the new external candidate gets its own session (the pane follows the newest session while the shown one is finished). */
        lab_agent_request(h,"{\"jsonrpc\":\"2.0\",\"id\":1,\"method\":\"session.create\",\"params\":{\"api_version\":2,\"goal\":\"external review candidate\",\"permissions\":63}}",out,sizeof out);const char *at=strstr(out,"\"session\":\"");check(a,at!=NULL,"new external review session");if(at){memcpy(token,at+11,32);token[32]=0;}
        snprintf(req,sizeof req,"{\"jsonrpc\":\"2.0\",\"id\":1,\"method\":\"tools.call\",\"params\":{\"api_version\":2,\"session\":\"%s\",\"name\":\"draft.create\",\"arguments\":{}}}",token);lab_agent_request(h,req,out,sizeof out);check(a,!strstr(out,"\"error\":"),"new external review draft");draft_created=true;}
    else if(stage==14){snprintf(req,sizeof req,"{\"jsonrpc\":\"2.0\",\"id\":1,\"method\":\"tools.call\",\"params\":{\"api_version\":2,\"session\":\"%s\",\"name\":\"draft.inspect\",\"arguments\":{}}}",token);lab_agent_request(h,req,out,sizeof out);check(a,strstr(out,"\"draft\":false")!=NULL,"Reject discards review draft");stage++;}
    else if(stage==15){
        check(a,a->canvas.count>1000,"the activity of the agents, the review and the history rendered");
        before_external=lab_project_revision(lab_project(a->editor));
        const char *socket=lab_acceptance_agent_socket(a,NULL);
        check(a,socket[0],"this window owns the external client's API socket");
        if(a->failed)return;
        /* The negative calls must be made in Ask even when a previous run
           saved Auto. Do not write the person's preference. */
        previous_auto=lab_readable_auto_apply(a);
        testing_ask=!lab_readable_set_auto_apply(a,false,false).code;
        check(a,testing_ask&&!lab_readable_auto_apply(a),"external candidate requires local approval");
        if(a->failed)return;
        const char *python=getenv("LAB_PYTHON");char script[LAB_PATH_CAP];
        bool paths=lab_resource_path(script,sizeof script,"tests/fixtures/agent/external_client.py");
        const char *args[]={python&&*python?python:"python3",script,socket,NULL};
        check(a,paths&&lab_process_start(&child,args),"spawn independent public socket client");wait=0;stage++;
    }
    else if(stage==16){
        int status;pid_t done=waitpid(child.pid,&status,WNOHANG);
        if(!done){if(wait++>600){lab_process_stop(&child);check(a,false,"external client timeout");}return;}
        bool success=done==child.pid&&WIFEXITED(status)&&WEXITSTATUS(status)==0;
        child.pid=0;lab_process_stop(&child);
        check(a,success,"external client compared experiments and confirmed Ask refused commit and save");
        if(!success)return;
        check(a,lab_agent_session_count(h)==3,"external session visible in the activity of the agents");
        if(a->failed)return;
        lab_assistant_select_session(a,2);settle=0;stage++;
    }
    else if(stage==17){
        if(settle++<3)return;
        const LabProject *p=lab_project(a->editor);
        check(a,lab_project_revision(p)==before_external&&lab_entity_count(p)==1&&lab_app_unsaved(a),
              "external draft left the live model and its unsaved changes intact");
        check(a,AS(a)->session==2&&AS(a)->changes[2].valid&&AS(a)->changes[2].count>0,
              "external draft is available for review after disconnect");
        if(a->failed)return;
        lab_acceptance_control(a,"Apply",0);stage++;
    }
    else if(stage==18){
        const LabProject *p=lab_project(a->editor);
        const LabEntity *part=lab_entity_count(p)==2?lab_entity_at(p,1):NULL;
        check(a,part&&!strcmp(part->name,"External API Part")&&h->sessions[2].state==AGENT_APPLIED,
              "local Apply published the external candidate");
        check(a,lab_app_unsaved(a),"approval alone did not save the project");
        if(a->failed)return;
        lab_acceptance_control(a,"Save",0);stage++;
    }
    else if(stage==19){
        check(a,!a->status_error&&!lab_app_unsaved(a),"local Save clears native unsaved state");
        lab_acceptance_control(a,"Undo",0);stage++;
    }
    else if(stage==20){
        check(a,lab_entity_count(lab_project(a->editor))==1&&lab_app_unsaved(a),"Undo removes the approved change and marks the project unsaved");
        lab_acceptance_control(a,"Redo",0);stage++;
    }
    else if(stage==21){
        check(a,lab_entity_count(lab_project(a->editor))==2,"Redo restores the approved change");
        check(a,a->canvas.count>1000,"the calls of the external client rendered in plain words");
        check(a,!lab_readable_set_auto_apply(a,previous_auto,false).code&&lab_readable_auto_apply(a)==previous_auto,
              "the original approval mode is restored");
        testing_ask=false;a->quit=true;
    }
}
