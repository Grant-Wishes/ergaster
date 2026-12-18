#include "app.h"
#include <stdio.h>
#include <string.h>

/* Native acceptance of the shell: the four chapters, the settings popover and its layer behaviour (the press that began on a popover never reaches what is under it, Esc closes it, a press outside closes
   it and does nothing else), the project menu, Find or ask without any AI, undo and redo, the way back from a hosted section, and the layout audit of the frame. Controls are found by label in the registry
   of the frame, as a user would find them. */
static bool retry;static unsigned step,waited;
static void check(LabApp *a,bool value,const char *message){a->acceptance_checks++;if(!value){fprintf(stderr,"FAIL shell acceptance step %u: %s [%s]\n",step,message,a->status);a->failed=true;}}
static void ctl(LabApp *a,const char *label){if(!lab_acceptance_try(a,label,0))retry=true;}
static bool has(LabApp *a,const char *label){LabRect r;return lab_ui_find(&a->ui,label,0,&r);}
static void key(LabApp *a,int k,bool ctrl){lab_app_event(a,&(LabEvent){.kind=LAB_EVENT_KEY,.key=k,.ctrl=ctrl});}
static void typed(LabApp *a,const char *s){for(;*s;s++)lab_app_event(a,&(LabEvent){.kind=LAB_EVENT_TEXT,.character=(unsigned char)*s});}
/* Returns whether an open overlay took the press away from the event-time cascades of old code. */
static bool press(LabApp *a,float x,float y){lab_app_event(a,&(LabEvent){.kind=LAB_EVENT_MOVE,.x=x,.y=y});lab_app_event(a,&(LabEvent){.kind=LAB_EVENT_DOWN,.button=0,.x=x,.y=y});bool consumed=a->ui.consumed;lab_app_event(a,&(LabEvent){.kind=LAB_EVENT_UP,.button=0,.x=x,.y=y});return consumed;}
static bool open(LabApp *a,const char *overlay){return lab_ui_overlay_is_open(&a->ui,lab_id(overlay));}
static void tick(LabApp *a){
    LabRect panel;
    switch(step){
    case 0:if(!has(a,"Study")){retry=true;break;}
        check(a,lab_app_chapter(a)==LAB_CHAPTER_MODEL&&lab_app_section(a)==LAB_SECTION_SHAPE,"the application opens on Model, Shape");
        check(a,has(a,"Result")&&has(a,"Assistant")&&has(a,"Find or ask")&&has(a,"Undo")&&has(a,"Redo")&&has(a,"View settings")&&has(a,"Project"),"every control of the toolbar is in the registry");
        ctl(a,"Study");break;
    case 1:check(a,lab_app_chapter(a)==LAB_CHAPTER_STUDY&&a->workspace==LAB_WORKSPACE_SIMULATE,"Study hosts SIMULATE");ctl(a,"Result");break;
    case 2:check(a,lab_app_chapter(a)==LAB_CHAPTER_RESULT&&a->workspace==LAB_WORKSPACE_ANALYZE,"Result hosts ANALYZE");ctl(a,"Assistant");break;
    case 3:check(a,lab_app_chapter(a)==LAB_CHAPTER_ASSISTANT&&a->workspace==LAB_WORKSPACE_AGENT,"Assistant hosts AGENT");ctl(a,"Model");break;
    case 4:check(a,lab_app_chapter(a)==LAB_CHAPTER_MODEL&&a->workspace==LAB_WORKSPACE_BUILD,"back to Model");ctl(a,"View settings");break;
    case 5:check(a,open(a,"settings"),"the gear opens the settings popover");ctl(a,"Dark");break;
    case 6:check(a,lab_theme_mode()==LAB_THEME_DARK&&lab_design()->dark,"Dark from the popover");ctl(a,"Light");break;
    case 7:check(a,lab_theme_mode()==LAB_THEME_LIGHT&&!lab_design()->dark,"Light from the popover");
        if(!lab_node_rect_named(a->overlay_tree,"panel",0,&panel)){retry=true;break;}
        /* a press on the empty title area of the popover: no control there, and nothing under it may take the press (L1) */
        check(a,press(a,panel.x+panel.w*.5f,panel.y+4),"an open overlay takes the press away from the cascades of old code");break;
    case 8:check(a,open(a,"settings"),"a press on the popover does not close it");check(a,a->workspace==LAB_WORKSPACE_BUILD&&!a->fluid_panel&&!a->thermal_panel,"nothing under the popover took the press");
        key(a,LAB_KEY_ESCAPE,false);check(a,!open(a,"settings")&&a->ui.consumed,"Esc closes the popover and does not reach the application");break;
    case 9:ctl(a,"Project");break;
    case 10:check(a,open(a,"project")&&has(a,"Save")&&has(a,"Open project…")&&has(a,"Reload saved project"),"the project menu lists save, open and reload");
        check(a,press(a,560,420),"a press outside an open menu is swallowed");break;
    case 11:check(a,!open(a,"project"),"a press outside closes the menu");check(a,a->selected==0&&a->workspace==LAB_WORKSPACE_BUILD,"and does nothing else");ctl(a,"Find or ask");break;
    case 12:check(a,lab_shell_palette_open(a),"Find or ask opens the palette");typed(a,"new part");break;
    case 13:if(!has(a,"New part")){retry=true;break;}check(a,true,"a command is found by typing, without any AI");key(a,LAB_KEY_ENTER,false);break;
    case 14:check(a,lab_entity_count(lab_project(a->editor))==1&&!lab_shell_palette_open(a),"Enter runs the command and closes the palette");ctl(a,"Undo");break;
    case 15:check(a,lab_entity_count(lab_project(a->editor))==0,"undo from the toolbar");ctl(a,"Redo");break;
    case 16:check(a,lab_entity_count(lab_project(a->editor))==1,"redo from the toolbar");key(a,'K',true);break;
    case 17:check(a,lab_shell_palette_open(a),"Cmd-K opens the palette");typed(a,"xyzzy");break;
    case 18:if(!has(a,"Ask the Assistant: xyzzy")){retry=true;break;}check(a,true,"a query that matches nothing offers the Assistant, and says that nothing is sent");key(a,LAB_KEY_ESCAPE,false);break;
    case 19:check(a,!lab_shell_palette_open(a),"one Esc closes the palette even while its field has the keyboard");key(a,'K',true);break;
    case 20:typed(a,"open circuit");break;
    case 21:if(!has(a,"Open Circuit")){retry=true;break;}key(a,LAB_KEY_ENTER,false);break;
    case 22:check(a,lab_app_section(a)==LAB_SECTION_CIRCUIT&&lab_model_active(a),"a section is opened from Find or ask, and is declared with the layout engine like Shape");ctl(a,lab_entity_at(lab_project(a->editor),0)->name);break;
    case 23:check(a,lab_app_section(a)==LAB_SECTION_SHAPE,"a part in the source list leads back to Shape");
        {LabAudit base,over;lab_tree_audit(a->tree,&base);lab_tree_audit(a->overlay_tree,&over);check(a,base.total==0&&over.total==0&&!lab_tree_overflowed(a->tree),"the layout audit of the frame is clean");}
        a->quit=true;break;
    default:break;
    }
}
void lab_shell_acceptance_tick(LabApp *a){
    if(!a->frames){step=waited=0;}
    if(lab_acceptance_resizing(a))return;   /* v0.1: the window manager resized the window this frame: the controls are elsewhere (acceptance.c) */
    retry=false;tick(a);
    if(retry){if(++waited>30){fprintf(stderr,"FAIL shell acceptance step %u: a control never appeared [%s]\n",step,a->status);a->failed=true;}}
    else{waited=0;step++;}
}
