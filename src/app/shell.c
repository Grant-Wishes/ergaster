#include "app.h"
#include "results.h"
#include "lab/platform.h"
#include "readable_ui.h"
#include <inttypes.h>
#include <ctype.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* The shell: the toolbar (project, the four chapters, Find or ask, undo, redo, settings), its popovers and the Find-or-ask palette. It is declared with the layout engine in two trees per frame: the base
   tree before the hosted editors draw (they need the rectangles the shell leaves them) and the overlay tree after them (popovers must be painted last). Nothing here is positioned by a coordinate. */
#define PALETTE_FIELD 0x80000001u
enum { ITEM_MAX=48 };
typedef enum { ITEM_OBJECT,ITEM_STUDY,ITEM_COMMAND,ITEM_SETTING,ITEM_ASK } ItemKind;
enum { A_SIMPLE=100,A_CHAPTER=1,A_SECTION,A_NEW_PART,A_NEW_SKETCH,A_UNDO,A_REDO,A_SAVE,A_OPEN,A_RELOAD,A_CONSOLE,A_FIT,A_FRAME_ALL,A_VIEW,A_PROJECTION,A_THEME,A_TEXT_SIZE,A_CONSTRUCTION,A_QUALITY,A_DISPLAY,A_SELECT_PART,A_SELECT_FEATURE,A_DEVICE,A_NET,A_CONTROLLER,A_STUDY,A_ASK };
typedef struct { ItemKind kind;unsigned action,arg;LabId id;LabStudyInfo study;char title[96],detail[96];int score; } PaletteItem;
struct LabShellState {
    unsigned model_workspace;                        /* the last Model section used: BUILD, WIRE or CODE */
    char query[128],last_query[128];unsigned selected,count;PaletteItem items[ITEM_MAX];bool palette_was_open;
};
static void close_sheet(LabApp *a,LabRect window);static void close_sheet_after(LabApp *a);
static const char *chapter_names[]={"Model","Study","Result","Assistant"};
bool lab_shell_init(LabApp *a){
    a->shell=calloc(1,sizeof *a->shell);a->tree=lab_tree_create();a->overlay_tree=lab_tree_create();
    if(!a->shell||!a->tree||!a->overlay_tree){lab_shell_destroy(a);return false;}
    a->shell->model_workspace=LAB_WORKSPACE_BUILD;return lab_model_init(a)&&lab_circuit_ui_init(a)&&lab_code_init(a)&&lab_study_init(a)&&lab_result_init(a)&&lab_assistant_init(a)&&lab_readable_init(a);
}
void lab_shell_destroy(LabApp *a){lab_readable_destroy(a);lab_assistant_destroy(a);lab_study_destroy(a);lab_result_destroy(a);lab_model_destroy(a);lab_circuit_ui_destroy(a);lab_code_destroy(a);free(a->shell);a->shell=NULL;lab_tree_destroy(a->tree);lab_tree_destroy(a->overlay_tree);a->tree=a->overlay_tree=NULL;}
bool lab_shell_palette_open(const LabApp *a){return lab_ui_overlay_is_open(&a->ui,lab_id("palette"));}

/* ---------- chapters ---------- */
LabChapter lab_app_chapter(const LabApp *a){
    switch(a->workspace){case LAB_WORKSPACE_SIMULATE:return LAB_CHAPTER_STUDY;case LAB_WORKSPACE_ANALYZE:return LAB_CHAPTER_RESULT;case LAB_WORKSPACE_AGENT:return LAB_CHAPTER_ASSISTANT;default:return LAB_CHAPTER_MODEL;}
}
LabSection lab_app_section(const LabApp *a){return a->workspace==LAB_WORKSPACE_WIRE?LAB_SECTION_CIRCUIT:a->workspace==LAB_WORKSPACE_CODE?LAB_SECTION_CODE:LAB_SECTION_SHAPE;}
void lab_app_open_section(LabApp *a,LabSection s){
    LabWorkspace w=s==LAB_SECTION_CIRCUIT?LAB_WORKSPACE_WIRE:s==LAB_SECTION_CODE?LAB_WORKSPACE_CODE:LAB_WORKSPACE_BUILD;
    if(w==LAB_WORKSPACE_BUILD){a->fluid_panel=false;a->thermal_panel=false;}
    a->simple=false;   /* a section is a page of the Model chapter (UI-4: under ⋯ → Advanced) */
    if(a->shell)a->shell->model_workspace=w;
    lab_app_switch_workspace(a,w);
}
void lab_app_open_chapter(LabApp *a,LabChapter c){
    LabWorkspace w=c==LAB_CHAPTER_STUDY?LAB_WORKSPACE_SIMULATE:c==LAB_CHAPTER_RESULT?LAB_WORKSPACE_ANALYZE:c==LAB_CHAPTER_ASSISTANT?LAB_WORKSPACE_AGENT:(LabWorkspace)(a->shell?a->shell->model_workspace:LAB_WORKSPACE_BUILD);
    /* Study and Result are the structural questions unless a hosted physics was chosen on purpose */
    if((c==LAB_CHAPTER_STUDY||c==LAB_CHAPTER_RESULT)&&!a->fluid_panel&&!a->thermal_panel&&!a->mechanics_domain&&!a->hosted_heat)a->structural_panel=true;
    a->simple=false;   /* UI-4: the chapters are the advanced view of the two-pane screen */
    lab_app_switch_workspace(a,w);
}
static bool reload_blocked(LabApp *a){
    if(lab_readable_dirty(a)||lab_readable_conflict(a)||lab_readable_notes_pending(a)||lab_in_transaction(a->editor)){
        LabResult reason={.code=LAB_CONFLICT,.message="Resolve pending text, notes or transaction before reloading"};
        lab_app_status(a,reason);lab_readable_say(a,reason.message,true);return true;
    }
    return false;
}
static void reload_saved(LabApp *a){
    if(reload_blocked(a))return;
    LabResult loaded=lab_load(a->editor,a->path);lab_app_status(a,loaded);
    if(loaded.code){lab_readable_say(a,loaded.message,true);return;}
    lab_fluid_ui_destroy(a);lab_hub_project_reloaded(a);lab_readable_restore_result(a);   /* C2: the results saved with it come back; the ones not saved are gone with the rest */
    a->saved_serial=lab_editor_content_serial(a->editor);a->selected=0;lab_assistant_reset(a);
}
void lab_app_reload(LabApp *a){
    if(reload_blocked(a))return;
    if(lab_app_unsaved(a)){
        a->confirm_reload=true;lab_ui_overlay_open(&a->ui,lab_id("close-asked"),LAB_LAYER_MODAL,true);return;
    }
    reload_saved(a);
}
static void project_name(const LabApp *a,char *out,size_t cap){
    const char *base=strrchr(a->path,'/');base=base?base+1:a->path;
    const char *shown=*base?base:"Untitled";size_t length=strlen(shown);if(length>=cap)length=cap-1;memcpy(out,shown,length);out[length]=0;
    size_t n=strlen(out);if(n>4&&!strcmp(out+n-4,".lab"))out[n-4]=0;
}

/* ---------- toolbar ---------- */
static void toolbar(LabApp *a){
    LabTree *t=a->tree;char name[128];project_name(a,name,sizeof name);
    bool dirty=lab_app_unsaved(a);
    LabChapter chapter=lab_app_chapter(a);bool breadcrumb=chapter==LAB_CHAPTER_MODEL&&(a->fluid_panel||a->thermal_panel);   /* the networks are still hosted; Circuit and Code are sections of the source list */
    const char *crumb=a->fluid_panel?"‹ Shape · Fluid network":"‹ Shape · Thermal network";
    lab_open(t,(LabNodeSpec){.id="chrome",.axis=LAB_LAY_COLUMN,.h=LAB_PX(lab_design()->toolbar_h)});
    lab_open(t,(LabNodeSpec){.id="toolbar",.axis=LAB_LAY_ROW,.h=LAB_GROW(1),.padx=12,.gap=8,.cross=LAB_CROSS_CENTER,.paint=LAB_PAINT_SURFACE});
    lab_open(t,(LabNodeSpec){.id="left",.axis=LAB_LAY_ROW,.w=LAB_GROW(1),.gap=6,.cross=LAB_CROSS_CENTER});
    if(a->readable&&!a->shell_acceptance)lab_kit_button(t,"simple",0,"‹ Simple view",LAB_ICON_NONE,LAB_BUTTON_TERTIARY,LAB_KIT_COMPACT,LAB_FIT);   /* UI-4: the chapters are the advanced view of the two-pane screen */
    lab_open(t,(LabNodeSpec){.id="project",.axis=LAB_LAY_ROW,.w=((LabSize){LAB_SZ_FIT,0,0,300}),.h=LAB_PX(lab_design()->h_compact),.padx=8,.gap=8,.cross=LAB_CROSS_CENTER,.paint=LAB_PAINT_BUTTON_TERTIARY,.flags=LAB_NODE_INTERACTIVE,.label="Project",.tooltip="Project menu: save, open, reload"});
    lab_leaf(t,(LabNodeSpec){.id="name",.text=name,.ts={.size=lab_design()->t_headline,.role=LAB_ROLE_TEXT,.min_chars=6}});
    lab_leaf(t,(LabNodeSpec){.id="saved",.text=dirty?"Unsaved":"Saved",.ts=lab_kit_caption(dirty?LAB_ROLE_WARNING:LAB_ROLE_MUTED)});
    lab_close(t);
    if(breadcrumb)lab_kit_button(t,"back",0,crumb,LAB_ICON_NONE,LAB_BUTTON_TERTIARY,LAB_KIT_COMPACT,LAB_FIT);
    lab_close(t);
    lab_kit_segmented(t,"chapter",chapter_names,4,chapter,88,false);
    lab_open(t,(LabNodeSpec){.id="right",.axis=LAB_LAY_ROW,.w=LAB_GROW(1),.gap=4,.main=LAB_MAIN_END,.cross=LAB_CROSS_CENTER});
    lab_open(t,(LabNodeSpec){.id="find",.axis=LAB_LAY_ROW,.w=((LabSize){LAB_SZ_FIT,0,0,210}),.h=LAB_PX(lab_design()->h_compact),.padx=12,.gap=8,.cross=LAB_CROSS_CENTER,.paint=LAB_PAINT_CHIP,.flags=LAB_NODE_INTERACTIVE,.label="Find or ask",.tooltip="Find objects, studies and commands, or run one (⌘K)"});
    lab_leaf(t,(LabNodeSpec){.text="⌘K",.ts=lab_kit_text_style(lab_design()->t_caption,true,LAB_ROLE_MUTED)});
    lab_leaf(t,(LabNodeSpec){.text="Find or ask…",.ts={.size=lab_design()->t_caption,.role=LAB_ROLE_MUTED,.min_chars=4}});
    lab_close(t);
    lab_kit_icon_button(t,"undo",0,LAB_ICON_UNDO,"Undo",0);
    lab_kit_icon_button(t,"redo",0,LAB_ICON_REDO,"Redo",0);
    lab_kit_icon_button(t,"settings",0,LAB_ICON_SETTINGS,"View settings",lab_ui_overlay_is_open(&a->ui,lab_id("settings"))?LAB_NODE_SELECTED:0);
    lab_close(t);
    lab_close(t);
    lab_leaf(t,(LabNodeSpec){.id="rule",.h=LAB_PX(1),.paint=LAB_PAINT_HAIRLINE,.flags=LAB_NODE_DECORATION});
    lab_close(t);
}
void lab_shell_declare(LabApp *a,LabRect window,LabRect reserved){
    if(getenv("LAB_UX_SPECIMEN")){lab_specimen_declare(a,window,reserved,getenv("LAB_UX_SPECIMEN"));return;}
    lab_tree_begin(a->tree,window,reserved,a->display_scale>0?a->display_scale:1);
    lab_open(a->tree,(LabNodeSpec){.id="shell",.axis=LAB_LAY_COLUMN,.w=LAB_FILL,.h=LAB_FILL});
    if(lab_readable_active(a)&&!getenv("LAB_UX_GALLERY")){lab_readable_declare(a,window,reserved);lab_close(a->tree);lab_tree_layout(a->tree);return;}   /* UI-4: the two-pane screen has its own top bar */
    toolbar(a);
    if(getenv("LAB_UX_GALLERY"))lab_kit_gallery(a->tree);
    else if(lab_model_active(a)){LabShell sh=lab_shell_layout(window.w,window.h,a->navigation_width,a->inspector_width,a->console_visible);lab_model_declare(a,window,reserved,sh.left,sh.right);}
    else if(lab_study_active(a)){LabShell sh=lab_shell_layout(window.w,window.h,a->navigation_width,a->inspector_width,a->console_visible);lab_study_declare(a,window,reserved,sh.right);}
    else if(lab_result_active(a))lab_result_declare(a,window,reserved);
    else if(lab_assistant_active(a))lab_assistant_declare(a,window,reserved);
    else lab_leaf(a->tree,(LabNodeSpec){.id="body",.h=LAB_GROW(1),.flags=LAB_NODE_DECORATION});
    lab_close(a->tree);
    lab_tree_layout(a->tree);
}
void lab_shell_run(LabApp *a){
    LabTree *t=a->tree;lab_tree_run(t,&a->ui,&a->canvas);unsigned i;
    if(lab_readable_active(a)){lab_readable_after_run(a);lab_assistant_after_run(a);if(lab_clicked(t,"project"))lab_ui_overlay_open(&a->ui,lab_id("project"),LAB_LAYER_POPOVER,false);if(lab_clicked(t,"settings"))lab_ui_overlay_open(&a->ui,lab_id("settings"),LAB_LAYER_POPOVER,false);return;}
    lab_model_after_run(a);lab_study_after_run(a);lab_result_after_run(a);lab_assistant_after_run(a);
    if(lab_clicked(t,"simple"))lab_app_open_simple(a);
    if(lab_clicked_idx(t,"chapter",&i))lab_app_open_chapter(a,(LabChapter)i);
    if(lab_clicked(t,"back"))lab_app_open_section(a,LAB_SECTION_SHAPE);
    if(lab_clicked(t,"project"))lab_ui_overlay_open(&a->ui,lab_id("project"),LAB_LAYER_POPOVER,false);
    if(lab_clicked(t,"settings"))lab_ui_overlay_open(&a->ui,lab_id("settings"),LAB_LAYER_POPOVER,false);
    if(lab_clicked(t,"undo")){lab_app_status(a,lab_undo(a->editor));lab_readable_attribute(a,"undo","Undo");}
    if(lab_clicked(t,"redo")){lab_app_status(a,lab_redo(a->editor));lab_readable_attribute(a,"redo","Redo");}
    if(lab_clicked(t,"find")){lab_ui_overlay_open(&a->ui,lab_id("palette"),LAB_LAYER_MODAL,true);a->ui.next_focus=PALETTE_FIELD;a->shell->query[0]=0;}
}

/* ---------- palette ---------- */
static void lower(const char *s,char *out,size_t cap){size_t i=0;for(;s[i]&&i+1<cap;i++)out[i]=(char)tolower((unsigned char)s[i]);out[i]=0;}
static int match_score(const char *query,const char *title,const char *detail){
    char q[128],t[128],d[128],hay[260];lower(query,q,sizeof q);lower(title,t,sizeof t);lower(detail,d,sizeof d);snprintf(hay,sizeof hay,"%s %s",t,d);
    int score=0;char *save=NULL;char copy[128];snprintf(copy,sizeof copy,"%s",q);
    for(char *tok=strtok_r(copy," ",&save);tok;tok=strtok_r(NULL," ",&save)){
        const char *at=strstr(t,tok);if(at){score+=(int)(at-t)*2+(at==t?0:5);continue;}
        at=strstr(hay,tok);if(!at)return -1;score+=40+(int)(at-hay);
    }
    return score+(int)strlen(t)/8;
}
static void add_item(struct LabShellState *s,const char *query,ItemKind kind,unsigned action,unsigned arg,LabId id,const char *title,const char *detail,const LabStudyInfo *study){
    if(s->count>=ITEM_MAX)return;
    int score=*query?match_score(query,title,detail):(int)s->count;
    if(score<0)return;
    PaletteItem *it=&s->items[s->count++];*it=(PaletteItem){.kind=kind,.action=action,.arg=arg,.id=id,.score=score};
    snprintf(it->title,sizeof it->title,"%s",title);snprintf(it->detail,sizeof it->detail,"%s",detail);if(study)it->study=*study;
}
static const struct { const char *title,*detail;unsigned action,arg;bool setting; } commands[]={
    {"Simple view","The model as text and the scene",A_SIMPLE,0,false},{"Go to Model","Shape, circuit and code",A_CHAPTER,0,false},{"Go to Study","Ask a question of the model",A_CHAPTER,1,false},{"Go to Result","Read the answers",A_CHAPTER,2,false},{"Go to Assistant","Delegate work and review proposals",A_CHAPTER,3,false},
    {"Open Shape","Parts, sketches and features",A_SECTION,0,false},{"Open Circuit","Electrical devices and nets",A_SECTION,1,false},{"Open Code","Controllers and I/O",A_SECTION,2,false},
    {"New part","Add an empty part to the model",A_NEW_PART,0,false},{"New sketch","On the selected part",A_NEW_SKETCH,0,false},
    {"Undo","⌘Z",A_UNDO,0,false},{"Redo","⇧⌘Z",A_REDO,0,false},{"Save project","⌘S",A_SAVE,0,false},{"Open project…","⌘O",A_OPEN,0,false},{"Reload saved project","Discard unsaved changes",A_RELOAD,0,false},{"Show console","Commands and the log · ⌘L",A_CONSOLE,0,false},
    {"Fit selection","F",A_FIT,0,false},{"Frame all","⇧F",A_FRAME_ALL,0,false},
    {"View: Front","Standard view 1",A_VIEW,0,false},{"View: Back","Standard view 2",A_VIEW,1,false},{"View: Left","Standard view 3",A_VIEW,2,false},{"View: Right","Standard view 4",A_VIEW,3,false},{"View: Top","Standard view 5",A_VIEW,4,false},{"View: Bottom","Standard view 6",A_VIEW,5,false},{"View: Isometric","Standard view 7",A_VIEW,6,false},
    {"Toggle perspective / orthographic","O",A_PROJECTION,0,false},
    {"Appearance: System","Follow macOS",A_THEME,LAB_THEME_SYSTEM,true},{"Appearance: Dark","",A_THEME,LAB_THEME_DARK,true},{"Appearance: Light","",A_THEME,LAB_THEME_LIGHT,true},
    {"Text size: Standard","Body 14 pt",A_TEXT_SIZE,LAB_TEXT_STANDARD,true},{"Text size: Large","Body 16 pt, taller controls",A_TEXT_SIZE,LAB_TEXT_LARGE,true},
    {"Show or hide construction geometry","Reference lines of sketches",A_CONSTRUCTION,0,true},
    {"Display quality: Draft","Fastest tessellation",A_QUALITY,0,true},{"Display quality: Normal","",A_QUALITY,1,true},{"Display quality: Fine","Slowest, smoothest",A_QUALITY,2,true},
    {"Display: Shaded","",A_DISPLAY,0,true},{"Display: Shaded with edges","",A_DISPLAY,1,true},{"Display: Wireframe","",A_DISPLAY,2,true},
};
static int compare_items(const void *x,const void *y){const PaletteItem *a=x,*b=y;return a->score-b->score;}
static void rebuild(LabApp *a){
    struct LabShellState *s=a->shell;const LabProject *p=lab_project(a->editor);const char *q=s->query;s->count=0;
    if(*q){
        for(size_t i=0;i<lab_entity_count(p);i++){const LabEntity *e=lab_entity_at(p,i);add_item(s,q,ITEM_OBJECT,A_SELECT_PART,0,e->id,e->name,e->type==LAB_ASSEMBLY?"Assembly":"Part",NULL);}
        for(size_t i=0;i<lab_feature_count(p);i++){const LabFeature *f=lab_feature_at(p,i);const LabEntity *e=lab_entity(p,f->part);add_item(s,q,ITEM_OBJECT,A_SELECT_FEATURE,0,f->id,f->name,e?e->name:"Feature",NULL);}
        for(size_t i=0;i<lab_parameter_count(p);i++){const LabParameter *pa=lab_parameter_at(p,i);char d[96];snprintf(d,sizeof d,"Parameter · %.60s",pa->expression);add_item(s,q,ITEM_OBJECT,A_SELECT_PART,0,pa->part,pa->name,d,NULL);}
        for(size_t i=0;i<lab_device_count(p);i++){const LabElectricalDevice *d=lab_device_at(p,i);add_item(s,q,ITEM_OBJECT,A_DEVICE,0,d->id,d->name,"Circuit device",NULL);}
        for(size_t i=0;i<lab_enet_count(p);i++){const LabElectricalNet *n=lab_enet_at(p,i);add_item(s,q,ITEM_OBJECT,A_NET,0,n->id,n->name,"Circuit net",NULL);}
        for(size_t i=0;i<lab_controller_count(p);i++){const LabControllerDefinition *c=lab_controller_at(p,i);add_item(s,q,ITEM_OBJECT,A_CONTROLLER,0,c->id,c->name,"Controller",NULL);}
    }
    LabStudyInfo studies[24];size_t n=lab_app_studies(a,studies,24);
    for(size_t i=0;i<n;i++)add_item(s,q,ITEM_STUDY,A_STUDY,0,studies[i].id,studies[i].name,studies[i].word,&studies[i]);
    for(size_t i=0;i<sizeof commands/sizeof *commands;i++){
        if(!*q&&i>=12)break; /* nothing typed: a short list of the usual commands, not the whole catalogue */
        add_item(s,q,commands[i].setting?ITEM_SETTING:ITEM_COMMAND,commands[i].action,commands[i].arg,0,commands[i].title,commands[i].detail,NULL);
    }
    qsort(s->items,s->count,sizeof s->items[0],compare_items);
    if(*q&&s->count<ITEM_MAX){char title[128];snprintf(title,sizeof title,"Ask the Assistant: %.90s",q);PaletteItem *it=&s->items[s->count++];*it=(PaletteItem){.kind=ITEM_ASK,.action=A_ASK,.score=9999};snprintf(it->title,sizeof it->title,"%.95s",title);snprintf(it->detail,sizeof it->detail,"Opens the Assistant; nothing is sent");}
    if(s->selected>=s->count)s->selected=s->count?s->count-1:0;
}
static void activate(LabApp *a,const PaletteItem *it){
    const LabProject *p=lab_project(a->editor);
    lab_ui_overlay_close(&a->ui,lab_id("palette"));lab_ui_clear_focus(&a->ui);
    switch(it->action){
    case A_SIMPLE:lab_app_open_simple(a);break;
    case A_CHAPTER:lab_app_open_chapter(a,(LabChapter)it->arg);break;
    case A_SECTION:lab_app_open_section(a,(LabSection)it->arg);break;
    case A_NEW_PART:lab_app_open_section(a,LAB_SECTION_SHAPE);lab_cad_new_part(a);break;
    case A_NEW_SKETCH:lab_app_open_section(a,LAB_SECTION_SHAPE);lab_cad_new_sketch(a);break;
    case A_UNDO:lab_app_status(a,lab_undo(a->editor));lab_readable_attribute(a,"undo","Undo");break;
    case A_REDO:lab_app_status(a,lab_redo(a->editor));lab_readable_attribute(a,"redo","Redo");break;
    case A_SAVE:a->save_requested=true;break;
    case A_OPEN:a->open_requested=true;break;
    case A_RELOAD:lab_app_reload(a);break;
    case A_CONSOLE:a->console_visible=true;a->ui.next_focus=200;break;
    case A_FIT:lab_app_frame_selection(a,false);break;
    case A_FRAME_ALL:lab_app_frame_selection(a,true);break;
    case A_VIEW:lab_app_standard_view(a,it->arg);break;
    case A_PROJECTION:a->camera.orthographic=!a->camera.orthographic;a->camera.free_ortho=true;break;
    case A_THEME:{LabThemeMode m=(LabThemeMode)it->arg;lab_theme_set(m,lab_design()->dark);if(!lab_theme_save(m))lab_app_status(a,(LabResult){.code=LAB_IO,.message="Could not save appearance preference"});break;}
    case A_TEXT_SIZE:{LabTextSize m=(LabTextSize)it->arg;lab_text_size_set(m);if(!lab_text_size_save(m))lab_app_status(a,(LabResult){.code=LAB_IO,.message="Could not save text size preference"});break;}
    case A_CONSTRUCTION:a->show_construction=!a->show_construction;break;
    case A_QUALITY:a->quality=it->arg;break;
    case A_DISPLAY:a->view_mode=it->arg;break;
    case A_SELECT_PART:lab_app_open_section(a,LAB_SECTION_SHAPE);a->selected=it->id;a->selected_feature=0;break;
    case A_SELECT_FEATURE:{lab_app_open_section(a,LAB_SECTION_SHAPE);const LabFeature *f=lab_feature(p,it->id);if(f){a->selected=f->part;a->selected_feature=f->id;a->selected_element=a->selected_constraint=0;}break;}
    case A_DEVICE:lab_app_open_section(a,LAB_SECTION_CIRCUIT);a->electrical_selected=it->id;a->net_selected=0;break;
    case A_NET:lab_app_open_section(a,LAB_SECTION_CIRCUIT);a->net_selected=it->id;a->electrical_selected=0;break;
    case A_CONTROLLER:lab_app_open_section(a,LAB_SECTION_CODE);a->controller_selected=it->id;break;
    case A_STUDY:lab_app_open_study(a,&it->study,it->study.phase==LAB_STATE_DONE||it->study.phase==LAB_STATE_WARNING);break;
    case A_ASK:lab_app_open_chapter(a,LAB_CHAPTER_ASSISTANT);lab_assistant_new_task(a);break;
    }
}

/* ---------- overlays ---------- */
static void menu_row(LabTree *t,const char *id,const char *label,const char *shortcut,bool danger){
    lab_open(t,(LabNodeSpec){.id=id,.axis=LAB_LAY_ROW,.h=LAB_PX(32),.padx=10,.gap=12,.cross=LAB_CROSS_CENTER,.paint=LAB_PAINT_ROW,.flags=LAB_NODE_INTERACTIVE,.label=label});
    lab_leaf(t,(LabNodeSpec){.text=label,.w=LAB_GROW(1),.ts=lab_kit_body(danger?LAB_ROLE_ERROR:LAB_ROLE_TEXT)});
    if(shortcut&&*shortcut)lab_leaf(t,(LabNodeSpec){.text=shortcut,.ts=lab_kit_caption(LAB_ROLE_MUTED)});
    lab_close(t);
}
static void settings_popover(LabApp *a,LabRect anchor){
    LabTree *t=a->overlay_tree;
    if(!lab_kit_popover_begin(t,&a->ui,"settings",anchor,LAB_PLACE_BELOW,340))return;
    lab_kit_section_title(t,"APPEARANCE");
    const char *themes[]={"System","Dark","Light"};lab_kit_segmented(t,"theme",themes,3,(unsigned)lab_theme_mode(),0,true);
    lab_kit_section_title(t,"TEXT SIZE");
    const char *sizes[]={"Standard","Large"};lab_kit_segmented(t,"textsize",sizes,2,(unsigned)lab_text_size_mode(),0,true);
    lab_kit_section_title(t,"VIEW");
    const char *projection[]={"Perspective","Orthographic"};lab_kit_segmented(t,"projection",projection,2,a->camera.orthographic?1:0,0,true);
    const char *display[]={"Shaded","Edges","Wireframe"};lab_kit_segmented(t,"display",display,3,a->view_mode,0,true);
    const char *quality[]={"Draft","Normal","Fine"};lab_kit_segmented(t,"quality",quality,3,a->quality,0,true);
    lab_kit_chip(t,"construction",0,a->show_construction?"Construction geometry shown":"Construction geometry hidden",a->show_construction?LAB_NODE_SELECTED:0,false);
    lab_kit_section_title(t,"ASSISTANT");
    lab_kit_button(t,"assistant-advanced",0,"Assistant settings (advanced)",LAB_ICON_AGENT,LAB_BUTTON_SECONDARY,0,LAB_FILL);
    lab_leaf(t,(LabNodeSpec){.text="Who runs a task, how to connect an agent, and what leaves this Mac for each choice.",.ts={.size=lab_design()->t_caption,.role=LAB_ROLE_MUTED,.overflow=LAB_TEXT_WRAP}});
    lab_leaf(t,(LabNodeSpec){.text="F frame selection · ⇧F frame all · 1–7 standard views · O orthographic",.ts={.size=lab_design()->t_caption,.role=LAB_ROLE_MUTED,.overflow=LAB_TEXT_WRAP}});
    lab_kit_popover_end(t);
}
static void project_popover(LabApp *a,LabRect anchor){
    LabTree *t=a->overlay_tree;
    if(!lab_kit_popover_begin(t,&a->ui,"project",anchor,LAB_PLACE_BELOW,260))return;
    menu_row(t,"save","Save","⌘S",false);menu_row(t,"open","Open project…","⌘O",false);menu_row(t,"reload","Reload saved project","",false);
    menu_row(t,"export","Export selected part as STL","",false);
    lab_kit_popover_end(t);
}
static void palette_sheet(LabApp *a,LabRect window){
    LabTree *t=a->overlay_tree;struct LabShellState *s=a->shell;unsigned oid=lab_id("palette");
    snprintf(s->query,sizeof s->query,"%.127s",a->ui.focus==PALETTE_FIELD?a->ui.edit:"");
    if(strcmp(s->query,s->last_query)){snprintf(s->last_query,sizeof s->last_query,"%s",s->query);s->selected=0;}
    rebuild(a);
    lab_layer_begin(t,(LabLayerSpec){.layer=LAB_LAYER_MODAL,.overlay=oid,.id="palette"});
    lab_open(t,(LabNodeSpec){.id="top",.axis=LAB_LAY_COLUMN,.h=LAB_FILL,.pad_t=96,.pad_b=24,.padx=24});
    lab_open(t,(LabNodeSpec){.id="sheet",.axis=LAB_LAY_COLUMN,.w=LAB_PX(fminf(600,window.w-48)),.h=((LabSize){LAB_SZ_FIT,0,0,window.h-96-24}),.pad=12,.gap=8,.paint=LAB_PAINT_POPOVER});
    lab_open(t,(LabNodeSpec){.id="query",.axis=LAB_LAY_ROW,.gap=8,.cross=LAB_CROSS_CENTER,.h=LAB_PX(lab_design()->h_primary)});
    lab_leaf(t,(LabNodeSpec){.icon=LAB_ICON_SEARCH,.icon_size=18,.ts={.role=LAB_ROLE_MUTED}});
    lab_leaf(t,(LabNodeSpec){.id="field",.leaf=LAB_LEAF_FIELD,.field_id=PALETTE_FIELD,.text="",.w=LAB_GROW(1),.h=LAB_PX(lab_design()->h_primary)});
    lab_close(t);
    lab_kit_hairline(t,false);
    lab_open(t,(LabNodeSpec){.id="results",.axis=LAB_LAY_COLUMN,.h=((LabSize){LAB_SZ_FIT,0,0,380}),.gap=2,.flags=LAB_NODE_SCROLL_Y});
    if(!s->count)lab_leaf(t,(LabNodeSpec){.text="Nothing matches. Press Enter to ask the Assistant instead.",.ts=lab_kit_body(LAB_ROLE_MUTED),.pad=8});
    static const char *tags[]={"Object","Study","Command","Setting","Ask"};
    for(unsigned i=0;i<s->count;i++){
        const PaletteItem *it=&s->items[i];
        lab_open(t,(LabNodeSpec){.id="result",.idx=i,.axis=LAB_LAY_ROW,.h=LAB_PX(36),.padx=10,.gap=10,.cross=LAB_CROSS_CENTER,.paint=LAB_PAINT_ROW,.flags=LAB_NODE_INTERACTIVE|(i==s->selected?LAB_NODE_SELECTED:0),.label=it->title});
        lab_leaf(t,(LabNodeSpec){.text=tags[it->kind],.w=LAB_PX(64),.ts=lab_kit_caption(LAB_ROLE_MUTED)});
        lab_leaf(t,(LabNodeSpec){.text=it->title,.w=LAB_GROW(1),.ts={.size=lab_design()->t_body,.role=LAB_ROLE_TEXT,.min_chars=8}});
        if(*it->detail)lab_leaf(t,(LabNodeSpec){.text=it->detail,.w=((LabSize){LAB_SZ_FIT,0,0,220}),.ts={.size=lab_design()->t_caption,.role=LAB_ROLE_MUTED,.align=LAB_TEXT_RIGHT}});
        lab_close(t);
    }
    lab_close(t);
    lab_leaf(t,(LabNodeSpec){.text="↑↓ move · Enter open · Esc close",.ts=lab_kit_caption(LAB_ROLE_MUTED),.pady=2});
    lab_close(t);lab_close(t);lab_layer_end(t);
}
void lab_shell_overlays(LabApp *a,LabRect window,LabRect reserved){
    LabTree *t=a->overlay_tree;LabRect anchor={0};
    lab_tree_begin(t,window,reserved,a->display_scale>0?a->display_scale:1);
    if(lab_node_rect_named(a->tree,"settings",0,&anchor))settings_popover(a,anchor);
    if(!lab_readable_active(a)&&lab_node_rect_named(a->tree,"project",0,&anchor))project_popover(a,anchor);   /* the two-pane screen draws its own SAVE menu */
    lab_readable_overlays(a,window);lab_model_overlays(a,window);lab_study_overlays(a);lab_result_overlays(a);lab_assistant_overlays(a);lab_assistant_settings_overlay(a,window);if(lab_ui_overlay_is_open(&a->ui,lab_id("close-asked")))close_sheet(a,window);
    if(lab_shell_palette_open(a))palette_sheet(a,window);
    lab_tree_run(t,&a->ui,&a->canvas);
    unsigned i;lab_readable_overlays_after(a);lab_model_overlays_after(a);lab_study_overlays_after(a);lab_result_overlays_after(a);lab_assistant_overlays_after(a);lab_assistant_settings_overlay_after(a);close_sheet_after(a);
    /* the settings and the project popovers act and stay open (settings) or close (menu) */
    if(lab_clicked_idx(t,"theme",&i)){lab_theme_set((LabThemeMode)i,lab_design()->dark);if(!lab_theme_save((LabThemeMode)i))lab_app_status(a,(LabResult){.code=LAB_IO,.message="Could not save appearance preference"});}
    if(lab_clicked_idx(t,"textsize",&i)){lab_text_size_set((LabTextSize)i);if(!lab_text_size_save((LabTextSize)i))lab_app_status(a,(LabResult){.code=LAB_IO,.message="Could not save text size preference"});}
    if(lab_clicked_idx(t,"projection",&i)){a->camera.orthographic=i==1;a->camera.free_ortho=true;}
    if(lab_clicked_idx(t,"display",&i))a->view_mode=i;
    if(lab_clicked_idx(t,"quality",&i))a->quality=i;
    if(lab_clicked(t,"construction"))a->show_construction=!a->show_construction;
    if(lab_clicked(t,"assistant-advanced")){lab_ui_overlay_close(&a->ui,lab_id("settings"));lab_assistant_settings_open(a);}
    if(lab_clicked(t,"save")){a->save_requested=true;lab_ui_overlay_close(&a->ui,lab_id("project"));}
    if(lab_clicked(t,"open")){a->open_requested=true;lab_ui_overlay_close(&a->ui,lab_id("project"));}
    if(lab_clicked(t,"reload")){lab_app_reload(a);lab_ui_overlay_close(&a->ui,lab_id("project"));}
    if(lab_clicked(t,"export")){
        char file[80],stem[LAB_PATH_CAP],path[LAB_PATH_CAP];
        snprintf(file,sizeof file,"part-%" PRIu64,a->selected);
        LabResult result=lab_state_path(stem,sizeof stem,file)?lab_stl_export_new(a->cad,a->selected,a->quality,1000,stem,path,sizeof path):
            (LabResult){.code=LAB_IO,.message="Cannot resolve STL export directory"};
        if(!result.code)snprintf(result.message,sizeof result.message,"STL saved to %.170s",path);
        lab_app_status(a,result);lab_readable_say(a,result.message,result.code!=LAB_OK);
        lab_ui_overlay_close(&a->ui,lab_id("project"));}
    if(lab_clicked_idx(t,"result",&i)&&i<a->shell->count)activate(a,&a->shell->items[i]);
}

/* ---------- closing the window with something unsaved ---------- */
/* Unsaved is the content serial, not the revision: a run of the Assistant and its attempts live in the journal of the editor, which moves no revision and is lost when the project is closed without a save (24C). */
bool lab_app_unsaved(const LabApp *a){return a->saved_serial!=lab_editor_content_serial(a->editor)||lab_readable_dirty(a)||lab_readable_conflict(a)||lab_readable_notes_pending(a);}
bool lab_app_request_close(LabApp *a){
    a->confirm_reload=false;if(!lab_app_unsaved(a))return true;
    lab_ui_overlay_open(&a->ui,lab_id("close-asked"),LAB_LAYER_MODAL,true);return false;
}
static void close_sheet(LabApp *a,LabRect window){
    LabTree *t=a->overlay_tree;unsigned oid=lab_id("close-asked");
    lab_layer_begin(t,(LabLayerSpec){.layer=LAB_LAYER_MODAL,.overlay=oid,.id="close-asked"});
    lab_open(t,(LabNodeSpec){.id="top",.axis=LAB_LAY_COLUMN,.h=LAB_FILL,.pad_t=120,.pad_b=24,.padx=24});
    lab_open(t,(LabNodeSpec){.id="sheet",.axis=LAB_LAY_COLUMN,.w=LAB_PX(fminf(520,window.w-48)),.pad=16,.gap=10,.paint=LAB_PAINT_POPOVER});
    lab_leaf(t,(LabNodeSpec){.text="This project has unsaved changes",.ts={.size=lab_design()->t_title,.bold=true,.role=LAB_ROLE_TEXT,.overflow=LAB_TEXT_WRAP}});
    uint64_t journal=lab_task_journal_serial(a->editor);
    lab_leaf(t,(LabNodeSpec){.text=journal?"Edits of the model, and the runs and attempts of the Assistant, would be lost: they are kept in the project only when it is saved.":"Unsaved edits to the model, text or notes would be lost.",.ts={.size=lab_design()->t_body,.role=LAB_ROLE_MUTED,.overflow=LAB_TEXT_WRAP}});
    lab_open(t,(LabNodeSpec){.id="actions",.axis=LAB_LAY_ROW,.gap=8,.cross=LAB_CROSS_CENTER});lab_kit_spacer(t,1);
    lab_kit_button(t,"close-cancel",0,"Keep working",LAB_ICON_NONE,LAB_BUTTON_SECONDARY,0,LAB_FIT);
    lab_kit_button(t,"close-discard",0,a->confirm_reload?"Discard and reload":"Close without saving",LAB_ICON_NONE,LAB_BUTTON_DANGER,0,LAB_FIT);
    if(!a->confirm_reload)lab_kit_button(t,"close-save",0,"Save and close",LAB_ICON_NONE,LAB_BUTTON_PRIMARY,0,LAB_FIT);lab_close(t);
    lab_close(t);lab_close(t);lab_layer_end(t);
}
static void close_sheet_after(LabApp *a){
    LabTree *t=a->overlay_tree;if(!lab_ui_overlay_is_open(&a->ui,lab_id("close-asked")))return;
    if(lab_clicked(t,"close-cancel"))lab_ui_overlay_close(&a->ui,lab_id("close-asked"));
    if(lab_clicked(t,"close-discard")){lab_ui_overlay_close(&a->ui,lab_id("close-asked"));if(a->confirm_reload)reload_saved(a);else a->quit=true;}
    if(lab_clicked(t,"close-save")){lab_ui_overlay_close(&a->ui,lab_id("close-asked"));a->save_requested=true;a->quit_after_save=true;}
}

/* ---------- keyboard ---------- */
bool lab_shell_event(LabApp *a,const LabEvent *e){
    if(e->kind!=LAB_EVENT_KEY)return false;
    struct LabShellState *s=a->shell;unsigned oid=lab_id("palette");bool open=lab_ui_overlay_is_open(&a->ui,oid);
    if(e->key==LAB_KEY_ESCAPE&&lab_assistant_settings_is_open(a)){lab_ui_overlay_close(&a->ui,lab_id("assistant-settings"));lab_ui_clear_focus(&a->ui);return true;}
    if(e->key==LAB_KEY_ESCAPE&&lab_ui_overlay_is_open(&a->ui,lab_id("close-asked"))){lab_ui_overlay_close(&a->ui,lab_id("close-asked"));return true;}
    if(e->ctrl&&e->key=='K'){
        if(open){lab_ui_overlay_close(&a->ui,oid);lab_ui_clear_focus(&a->ui);}
        else{lab_ui_overlay_open(&a->ui,oid,LAB_LAYER_MODAL,true);a->ui.next_focus=PALETTE_FIELD;s->query[0]=0;s->last_query[0]=0;s->selected=0;}
        return true;
    }
    if(!open)return false;
    if(e->key==LAB_KEY_ESCAPE){lab_ui_overlay_close(&a->ui,oid);lab_ui_clear_focus(&a->ui);return true;}
    if(e->key==LAB_KEY_DOWN){if(s->selected+1<s->count)s->selected++;}
    else if(e->key==LAB_KEY_UP){if(s->selected)s->selected--;}
    else if(e->key==LAB_KEY_ENTER){if(s->selected<s->count){PaletteItem it=s->items[s->selected];activate(a,&it);}else lab_ui_overlay_close(&a->ui,oid);return true;}
    else return false;
    /* keep the selected row in view */
    unsigned list=lab_node_id_named(a->overlay_tree,"results",0);LabRect rect;
    if(list&&lab_node_rect_named(a->overlay_tree,"results",0,&rect)){LabUiScroll *sc=lab_ui_scroll(&a->ui,list);float top=s->selected*38.0f,bottom=top+36;if(top<sc->y)sc->y=top;if(bottom>sc->y+rect.h)sc->y=bottom-rect.h;}
    return true;
}
