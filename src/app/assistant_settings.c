#include "lab/platform.h"
#include "readable_ui.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>

/* Assistant settings (advanced), UI-3 B2. What used to be the first thing the AGENT workspace showed (the provider, the model, the goal, the budget, Run, Cancel, Save) is here, behind the settings of the
   toolbar, with what leaves this Mac said for every choice. It is not the surface of the Assistant: a task is run by the deterministic engine of the core, with no model and no network, unless the person
   hands it to an agent of their own. The "provider session" below is the old capability kept whole: a program on this Mac, or a hosted model, working through the same API with a goal in words, whose
   session then appears in the activity of the Assistant. */
static LabSize px(float v){return LAB_PX(v);}
void lab_assistant_settings_open(LabApp *a){lab_ui_overlay_open(&a->ui,lab_id("assistant-settings"),LAB_LAYER_MODAL,true);}
bool lab_assistant_settings_is_open(const LabApp *a){return lab_ui_overlay_is_open(&a->ui,lab_id("assistant-settings"));}
/* ui6 (the owner's review): short labelled rows, one control each; what a choice means, and what leaves this Mac, is the tooltip of its row. Nothing wraps, nothing can run off the sheet. */
#define LABEL_W 104
static void row_begin(LabTree *t,const char *id,const char *label,const char *tooltip){
    lab_open(t,(LabNodeSpec){.id=id,.axis=LAB_LAY_ROW,.w=LAB_FILL,.gap=12,.cross=LAB_CROSS_CENTER,.h=px(lab_design()->h_control),.tooltip=tooltip});
    lab_leaf(t,(LabNodeSpec){.id="label",.text=label,.w=px(LABEL_W),.ts={.size=lab_design()->t_body,.role=LAB_ROLE_MUTED,.min_chars=5}});
}
static void text_field(LabTree *t,unsigned id,const char *label,const char *value){
    row_begin(t,"row",label,NULL);
    lab_leaf(t,(LabNodeSpec){.id="field",.idx=id,.leaf=LAB_LEAF_FIELD,.field_id=id,.text=value,.w=LAB_GROW(1),.h=px(lab_design()->h_control)});lab_close(t);
}
static void value_row(LabTree *t,const char *id,const char *label,const char *value,const char *tooltip,LabRole role,LabFontFace face){
    row_begin(t,id,label,tooltip);
    lab_leaf(t,(LabNodeSpec){.id="value",.text=value,.w=LAB_GROW(1),.ts={.size=lab_design()->t_body,.role=role,.face=face,.min_chars=6}});lab_close(t);
}
/* What leaves this Mac, for every mode: the facts of docs/AI_PROVIDERS.md and docs/AGENT_SECURITY.md (the tooltip), and in a few words (the row). */
static const char *leaves(LabProviderMode mode){
    switch(mode){
    case LAB_PROVIDER_LOCAL:return "A program on this Mac that you choose receives the goal, a compact summary of the project, the tool descriptions and the result of every call. " LAB_PRODUCT_NAME " opens no connection for it; what the program does with them is its own. It is not a sandbox: choose only programs you trust.";
    case LAB_PROVIDER_OPENAI:return "Experimental. The goal, a compact summary of the project and the result of every call leave this Mac for OpenAI (https). It needs a model name and OPENAI_API_KEY in the environment: the key is never stored in the project or on a command line. Not tested against the live service.";
    case LAB_PROVIDER_ANTHROPIC:return "Experimental. The goal, a compact summary of the project and the result of every call leave this Mac for Anthropic (https). It needs a model name and ANTHROPIC_API_KEY in the environment: the key is never stored in the project or on a command line. Not tested against the live service.";
    default:return "Nothing leaves this Mac. An agent that you run yourself connects to the local socket of the Engineering API; what it does with what it reads is its own. " LAB_PRODUCT_NAME " starts nothing for it.";
    }
}
static const char *leaves_short(LabProviderMode mode){
    switch(mode){case LAB_PROVIDER_LOCAL:return "To the program you choose";case LAB_PROVIDER_OPENAI:return "To OpenAI (https)";case LAB_PROVIDER_ANTHROPIC:return "To Anthropic (https)";default:return "Nothing";}
}
void lab_assistant_settings_overlay(LabApp *a,LabRect window){
    if(!lab_assistant_settings_is_open(a))return;
    LabTree *t=a->overlay_tree;LabProviderConfig *cfg=lab_app_provider_config(a);if(!cfg){return;}unsigned oid=lab_id("assistant-settings");struct LabAssistantUi *u=AS(a);
    lab_layer_begin(t,(LabLayerSpec){.layer=LAB_LAYER_MODAL,.overlay=oid,.id="assistant-settings"});
    lab_open(t,(LabNodeSpec){.id="top",.axis=LAB_LAY_COLUMN,.h=LAB_FILL,.pad_t=56,.pad_b=24,.padx=24});
    lab_open(t,(LabNodeSpec){.id="sheet",.axis=LAB_LAY_COLUMN,.w=px(fminf(600,window.w-48)),.h=((LabSize){LAB_SZ_FIT,0,0,window.h-56-24}),.pad=16,.gap=8,.paint=LAB_PAINT_POPOVER});
    lab_open(t,(LabNodeSpec){.id="header",.axis=LAB_LAY_ROW,.gap=8,.cross=LAB_CROSS_CENTER});
    lab_leaf(t,(LabNodeSpec){.id="title",.text="Assistant settings",.w=LAB_GROW(1),.ts={.size=lab_design()->t_title,.bold=true,.role=LAB_ROLE_TEXT,.min_chars=8}});
    lab_kit_button(t,"settings-close",0,"Close",LAB_ICON_CLOSE,LAB_BUTTON_SECONDARY,0,LAB_FIT);lab_close(t);
    lab_open(t,(LabNodeSpec){.id="body",.axis=LAB_LAY_COLUMN,.gap=8,.h=((LabSize){LAB_SZ_FIT,0,0,window.h-56-24-140}),.flags=LAB_NODE_SCROLL_Y});
    lab_kit_section_title(t,"AGENT");
    {static const char *const engines[]={"None","API"};row_begin(t,"engine-row","Agent","None: the built-in engine of this Mac runs a task, no AI. API: an external agent you run yourself takes it over through the local Engineering API; its identity is what it declares, not verified.");
     lab_kit_segmented(t,"settings-engine",engines,2,u->compose.engine==LAB_TASK_ENGINE_EXTERNAL?1:0,0,true);lab_close(t);}
    if(a->readable){static const char *const modes[]={"Ask before applying","Apply automatically"};row_begin(t,"changes-row","Changes","Ask before applying: an agent's draft waits for your Accept or Reject. Apply automatically: its changes go in when it pauses, one undo step each; one made on an older model waits for you.");
     lab_kit_segmented(t,"settings-changes",modes,2,lab_readable_auto_apply(a)?1:0,0,true);lab_close(t);}
    {const char *socket=lab_app_agent_socket(a);row_begin(t,"api-row","API path",socket[0]?socket:"The Engineering API is not listening in this window");
     lab_leaf(t,(LabNodeSpec){.id="socket",.text=socket[0]?socket:"not listening",.w=LAB_GROW(1),.ts={.size=lab_design()->t_caption,.face=LAB_FONT_MONO,.role=socket[0]?LAB_ROLE_TEXT:LAB_ROLE_MUTED,.min_chars=6}});
     lab_kit_button(t,"copy-api",0,"Copy",LAB_ICON_NONE,LAB_BUTTON_SECONDARY,LAB_KIT_COMPACT|(socket[0]?0:LAB_NODE_DISABLED),LAB_FIT);lab_close(t);}
    lab_kit_section_title(t,"PROVIDER SESSION");
    {const char *modes[]={"Program","OpenAI","Anthropic","External"};row_begin(t,"provider-row","Provider","A session in which a program or a hosted model works through the same API towards a goal you write; its candidate waits in the Assistant for your review.");
     lab_kit_segmented(t,"provider-mode",modes,4,(unsigned)cfg->mode,0,true);lab_close(t);}
    value_row(t,"leaves","Sends",leaves_short(cfg->mode),leaves(cfg->mode),LAB_ROLE_TEXT,LAB_FONT_UI);
    if(cfg->mode==LAB_PROVIDER_OPENAI||cfg->mode==LAB_PROVIDER_ANTHROPIC)text_field(t,AS_FIELD_MODEL,"Model",cfg->model);
    if(cfg->mode!=LAB_PROVIDER_EXTERNAL)text_field(t,AS_FIELD_ENDPOINT,cfg->mode==LAB_PROVIDER_LOCAL?"Program":"Endpoint",cfg->mode==LAB_PROVIDER_LOCAL?cfg->executable:cfg->endpoint);
    if(cfg->mode==LAB_PROVIDER_OPENAI||cfg->mode==LAB_PROVIDER_ANTHROPIC){const char *name=cfg->mode==LAB_PROVIDER_OPENAI?"OPENAI_API_KEY":"ANTHROPIC_API_KEY";const char *key=getenv(name);char tip[160];
        snprintf(tip,sizeof tip,"Read from %s in the environment; never stored in the project. Without it nothing is sent.",name);
        value_row(t,"key","Key",key&&*key?"Configured":"Not configured",tip,key&&*key?LAB_ROLE_TEXT:LAB_ROLE_WARNING,LAB_FONT_UI);}
    if(cfg->mode!=LAB_PROVIDER_EXTERNAL){
        size_t cap;text_field(t,AS_FIELD_GOAL,"Goal",lab_app_provider_goal(a,&cap));text_field(t,AS_FIELD_BUDGET,"Tool budget",lab_app_provider_budget(a,&cap));
        const char *permissions[]={"Read only","Draft + run"};row_begin(t,"access-row","Access",NULL);lab_kit_segmented(t,"provider-permissions",permissions,2,cfg->permissions==1?0:1,0,true);lab_close(t);
    }
    lab_close(t);   /* the body scrolls; what decides does not */
    if(cfg->mode!=LAB_PROVIDER_EXTERNAL){
        if(u->message[0])lab_kit_banner(t,"provider-message",LAB_BANNER_WARNING,"Not done",u->message);
        lab_open(t,(LabNodeSpec){.id="provider-actions",.axis=LAB_LAY_ROW,.gap=8,.cross=LAB_CROSS_CENTER});lab_kit_spacer(t,1);
        lab_kit_button(t,"provider-cancel",0,"Cancel",LAB_ICON_NONE,LAB_BUTTON_SECONDARY,lab_app_provider_running(a)?0:LAB_NODE_DISABLED,LAB_FIT);
        lab_kit_button(t,"provider-save",0,"Save settings",LAB_ICON_NONE,LAB_BUTTON_SECONDARY,0,LAB_FIT);
        lab_kit_button(t,"provider-run",0,"Run",LAB_ICON_PLAY,LAB_BUTTON_PRIMARY,lab_app_provider_running(a)?LAB_NODE_DISABLED:0,LAB_FIT);lab_close(t);
    }
    lab_close(t);lab_close(t);lab_layer_end(t);
}
void lab_assistant_settings_overlay_after(LabApp *a){
    if(!lab_assistant_settings_is_open(a))return;
    LabTree *t=a->overlay_tree;LabProviderConfig *cfg=lab_app_provider_config(a);if(!cfg){return;}unsigned i;char text[1024];
    if(lab_clicked(t,"settings-close")){lab_ui_overlay_close(&a->ui,lab_id("assistant-settings"));lab_ui_clear_focus(&a->ui);}
    if(lab_clicked_idx(t,"provider-mode",&i)&&i<4)cfg->mode=(LabProviderMode)i;
    if(lab_clicked_idx(t,"provider-permissions",&i))cfg->permissions=i==0?1:31;
    if(lab_clicked_idx(t,"settings-engine",&i)&&i<2)AS(a)->compose.engine=i?LAB_TASK_ENGINE_EXTERNAL:LAB_TASK_ENGINE_LOCAL;
    if(lab_clicked_idx(t,"settings-changes",&i)&&i<2&&a->readable){LabResult r=lab_readable_set_auto_apply(a,i==1,true);if(r.code)as_say(a,r);}
    if(lab_field_result(t,AS_FIELD_MODEL,text,sizeof text)){if(strlen(text)<sizeof cfg->model)strcpy(cfg->model,text);else as_say(a,(LabResult){.code=LAB_INVALID,.message="Field too long"});}
    if(lab_field_result(t,AS_FIELD_ENDPOINT,text,sizeof text)){char *dst=cfg->mode==LAB_PROVIDER_LOCAL?cfg->executable:cfg->endpoint;size_t cap=cfg->mode==LAB_PROVIDER_LOCAL?sizeof cfg->executable:sizeof cfg->endpoint;if(strlen(text)<cap)strcpy(dst,text);else as_say(a,(LabResult){.code=LAB_INVALID,.message="Field too long"});}
    if(lab_field_result(t,AS_FIELD_GOAL,text,sizeof text)){size_t cap;char *dst=lab_app_provider_goal(a,&cap);if(strlen(text)<cap)strcpy(dst,text);else as_say(a,(LabResult){.code=LAB_INVALID,.message="Field too long"});}
    if(lab_field_result(t,AS_FIELD_BUDGET,text,sizeof text)){size_t cap;char *dst=lab_app_provider_budget(a,&cap);if(strlen(text)<cap)strcpy(dst,text);}
    if(lab_clicked(t,"provider-save")){LabResult r=lab_app_provider_save(a);lab_app_status(a,r);as_say(a,r);}
    if(lab_clicked(t,"provider-cancel"))lab_app_provider_cancel(a);
    if(lab_clicked(t,"provider-run")){
        size_t before=lab_agent_session_count(lab_app_agent_host(a));LabResult r=lab_app_provider_run(a);as_say(a,r);lab_app_status(a,r);
        if(!r.code&&lab_agent_session_count(lab_app_agent_host(a))>before){lab_assistant_select_session(a,lab_agent_session_count(lab_app_agent_host(a))-1);lab_ui_overlay_close(&a->ui,lab_id("assistant-settings"));lab_ui_clear_focus(&a->ui);}
    }
    if(lab_clicked(t,"copy-api"))snprintf(a->clipboard_request,sizeof a->clipboard_request,"%s",lab_app_agent_socket(a));
}
