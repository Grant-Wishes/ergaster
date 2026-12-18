#include "readable_ui.h"
#include "questions.h"
#include "../agent/records.h"
#include "../text/faces.h"
#include "lab/material_library.h"
#include "lab/utf8.h"
#include <ctype.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* Phase UI-4 step 4a: the + library. A searchable list grouped by domain: the common things first, as phrases (a block, a cylinder, a
   profile, a support, a force, a pressure, the materials of the built-in library, a study, the usual questions), then every record type of the catalog (57), so that everything
   the Engineering API can create is reachable here too. Picking an item writes it: a phrase goes into the text at its place (a part after the parts, a line of a study at the
   end of its block) and is applied like typed text; a support or a load is created on a first face of its part through the records (one undo step: the text shows it at
   once) and the scene then waits for a click on the face it belongs to; a material of the library is applied as the library applies it (its own provenance). */
static struct LabReadableUi *R(const LabApp *a){return a->readable;}
static LabSize px(float v){return LAB_PX(v);}

typedef enum { G_SHAPES,G_HOLD,G_MATERIALS,G_QUESTIONS,G_CIRCUITS,G_MECHANICS,G_COUNT } Group;
static const char *const group_names[G_COUNT]={"SHAPES","HOLD & LOAD","MATERIALS","STUDIES & QUESTIONS","CIRCUITS · FLUIDS","MECHANICS · HEAT"};
typedef enum { K_BLOCK,K_CYLINDER,K_PROFILE,K_REVOLVE,K_PART,K_FIXED,K_CLAMPED,K_ROLLER,K_FORCE,K_PRESSURE,K_MOMENT,K_GRAVITY,K_LIBRARY,K_STATIC,K_MODAL,K_BUCKLING,
    K_ASK_HOLD,K_ASK_BEND,K_ASK_MASS,K_CONVERGENCE,K_RECORD } Kind;
typedef struct { Group group;Kind kind;const char *title,*detail,*words;LabColor tile;LabIcon icon;size_t index; } Item;   /* icon: white on the tile of its colour (the mockup ../bozze-icone, 2-libreria) */   /* index: of the library entry or of the record type */
#define HEX(h) {((h>>16)&255)/255.f,((h>>8)&255)/255.f,(h&255)/255.f,1}
static const LabColor shape_tile=HEX(0x495057),hold_tile=HEX(0x5f6b7a),study_tile=HEX(0x7048e8),circuit_tile=HEX(0x2f9e44),fluid_tile=HEX(0x1c7ed6),heat_tile=HEX(0xe8590c);
static const Item common[]={
    {G_SHAPES,K_BLOCK,"Block","a box: a rectangle extruded","box cube",HEX(0x495057),LAB_ICON_PART,0},
    {G_SHAPES,K_CYLINDER,"Cylinder","a circle extruded","round rod",HEX(0x495057),LAB_ICON_CYLINDER,0},
    {G_SHAPES,K_PROFILE,"Profile (sketch)","draw it in the scene","sketch draw l bracket polygon line rectangle circle fillet",HEX(0x495057),LAB_ICON_SKETCH,0},
    {G_SHAPES,K_REVOLVE,"Revolve","a profile turned about an axis","ring turn",HEX(0x495057),LAB_ICON_REVOLVE,0},
    {G_SHAPES,K_PART,"Part","empty, to sketch on","entity",HEX(0x495057),LAB_ICON_ADD,0},
    {G_HOLD,K_FIXED,"Fixed","holds a face: x y z","support wall",HEX(0x5f6b7a),LAB_ICON_FIXED,0},
    {G_HOLD,K_CLAMPED,"Clamped","holds a face and its rotations","support",HEX(0x5f6b7a),LAB_ICON_CLAMPED,0},
    {G_HOLD,K_ROLLER,"Pin / roller","holds one direction only","support roller pin",HEX(0x5f6b7a),LAB_ICON_ROLLER,0},
    {G_HOLD,K_FORCE,"Force","2 kN down on a face","load",HEX(0xd6336c),LAB_ICON_FORCE,0},
    {G_HOLD,K_PRESSURE,"Pressure","on a face, inwards","load",HEX(0xd6336c),LAB_ICON_PRESSURE,0},
    {G_HOLD,K_MOMENT,"Moment","a torque on a face","load torque",HEX(0xd6336c),LAB_ICON_MOMENT,0},
    {G_HOLD,K_GRAVITY,"Gravity","its own weight","load weight",HEX(0xd6336c),LAB_ICON_GRAVITY,0},
    {G_QUESTIONS,K_ASK_HOLD,"Does it hold?","stress ≤ yield / 1.5","ask question stress",HEX(0x7048e8),LAB_ICON_SAFETY,0},
    {G_QUESTIONS,K_ASK_BEND,"How much does it bend?","displacement ≤ 1 mm","ask question deflection",HEX(0x7048e8),LAB_ICON_DEFLECTION,0},
    {G_QUESTIONS,K_ASK_MASS,"Is it light enough?","mass ≤ 1 kg","ask question weight",HEX(0x7048e8),LAB_ICON_MASS,0},
    {G_QUESTIONS,K_STATIC,"Static study","how it holds a load","analysis",HEX(0x7048e8),LAB_ICON_STATIC,0},
    {G_QUESTIONS,K_MODAL,"Modal study","how it vibrates","analysis frequency",HEX(0x7048e8),LAB_ICON_MODAL,0},
    {G_QUESTIONS,K_BUCKLING,"Buckling study","when it buckles","analysis",HEX(0x7048e8),LAB_ICON_BUCKLING,0},
    {G_QUESTIONS,K_CONVERGENCE,"Mesh check","the answer at finer meshes","convergence evidence verification",HEX(0x7048e8),LAB_ICON_CONVERGENCE,0},
};
enum { COMMON=sizeof common/sizeof *common };
static Group group_of_record(const char *r){
    static const char *shapes[]={"entity","parameter","feature","element","constraint"};
    static const char *hold[]={"structural.bc","structural.load","thermal_fem.bc","fluid.bc","structural.boundary"};
    static const char *mats[]={"material","structural.material","thermal.material","structural.plastic","material_pair","material_link","fluid.medium","structural.property","thermal.phase"};
    static const char *circuits[]={"net","device","terminal","symbol","wire","controller","pin","signal","logic","sensor","electrical_settings","fluid.node","fluid.component","fluid.interface","fluid.study"};
    static const char *mech[]={"body","collider","joint","actuator","settings","thermal.node","thermal.connection","thermal.boundary","thermal.coupling","thermal.settings","thermal_fem.study"};
    for(size_t i=0;i<sizeof shapes/sizeof *shapes;i++)if(!strcmp(r,shapes[i]))return G_SHAPES;
    for(size_t i=0;i<sizeof hold/sizeof *hold;i++)if(!strcmp(r,hold[i]))return G_HOLD;
    for(size_t i=0;i<sizeof mats/sizeof *mats;i++)if(!strcmp(r,mats[i]))return G_MATERIALS;
    for(size_t i=0;i<sizeof circuits/sizeof *circuits;i++)if(!strcmp(r,circuits[i]))return G_CIRCUITS;
    for(size_t i=0;i<sizeof mech/sizeof *mech;i++)if(!strcmp(r,mech[i]))return G_MECHANICS;
    return G_QUESTIONS;
}
static LabColor tile_of_record(const char *r){
    if(!strncmp(r,"fluid",5))return fluid_tile;if(!strncmp(r,"thermal",7))return heat_tile;
    switch(group_of_record(r)){case G_SHAPES:return shape_tile;case G_HOLD:return hold_tile;case G_MATERIALS:return (LabColor)HEX(0x868e96);case G_CIRCUITS:return circuit_tile;case G_MECHANICS:return heat_tile;default:return study_tile;}
}
/* The icon of a record type of the catalog: what it is, else the icon of its group. */
static LabIcon icon_of_record(const char *r){
    static const struct { const char *name;LabIcon icon; } named[]={{"entity",LAB_ICON_PART},{"parameter",LAB_ICON_MEASURE},{"feature",LAB_ICON_EXTRUDE},{"element",LAB_ICON_MESH},{"constraint",LAB_ICON_DIMENSION},
        {"body",LAB_ICON_PART},{"collider",LAB_ICON_ASSEMBLY},{"joint",LAB_ICON_JOINT},{"actuator",LAB_ICON_MOTOR},{"settings",LAB_ICON_SETTINGS},{"device",LAB_ICON_BATTERY},{"controller",LAB_ICON_CODE},{"logic",LAB_ICON_CODE},
        {"electrical_settings",LAB_ICON_SETTINGS},{"thermal.phase",LAB_ICON_TEMPERATURE},{"thermal.boundary",LAB_ICON_TEMPERATURE},{"thermal.settings",LAB_ICON_SETTINGS},{"structural.study",LAB_ICON_STATIC},
        {"structural.region",LAB_ICON_MESH},{"structural.bc",LAB_ICON_FIXED},{"structural.boundary",LAB_ICON_FIXED},{"structural.load",LAB_ICON_FORCE},{"structural.nonlinear",LAB_ICON_DEFLECTION},
        {"structural.dynamic",LAB_ICON_MODAL},{"structural.path",LAB_ICON_CHART},{"structural.contact",LAB_ICON_JOINT},{"structural.section",LAB_ICON_PROFILE},{"structural.idealization",LAB_ICON_MESH},
        {"structural.submodel",LAB_ICON_INTERSECT},{"fluid.medium",LAB_ICON_FLUID},{"fluid.component",LAB_ICON_PUMP},{"fluid.interface",LAB_ICON_PIPE},{"fluid.bc",LAB_ICON_FLUID},{"thermal_fem.study",LAB_ICON_TEMPERATURE},
        {"thermal_fem.bc",LAB_ICON_TEMPERATURE},{"verification.study",LAB_ICON_CONVERGENCE},{"requirement",LAB_ICON_ASK},{"variant",LAB_ICON_PATTERN}};
    for(size_t i=0;i<sizeof named/sizeof *named;i++)if(!strcmp(r,named[i].name))return named[i].icon;
    if(!strncmp(r,"fluid",5))return LAB_ICON_FLUID;if(!strncmp(r,"thermal",7))return LAB_ICON_FLAME;
    switch(group_of_record(r)){case G_SHAPES:return LAB_ICON_PART;case G_HOLD:return LAB_ICON_FIXED;case G_MATERIALS:return LAB_ICON_MATERIAL;case G_CIRCUITS:return LAB_ICON_WIRE;case G_MECHANICS:return LAB_ICON_SPRING;default:return LAB_ICON_ASK;}
}
/* The whole list: the common items, the library's materials, then every record type, in the order of their group. */
static Item items[COMMON+64+80];static size_t item_count;static char record_titles[64][48];
static void build(void){
    if(item_count)return;size_t n=0;
    for(unsigned g=0;g<G_COUNT;g++){
        for(size_t i=0;i<COMMON;i++)if(common[i].group==(Group)g)items[n++]=common[i];
        if(g==G_MATERIALS)for(size_t i=0;i<lab_material_library_count()&&n<sizeof items/sizeof *items;i++){const LabLibraryMaterial *e=lab_material_library_at(i);
            items[n++]=(Item){G_MATERIALS,K_LIBRARY,e->name,e->standard,lab_material_library_class_name(e->kind),{(float)e->color[0],(float)e->color[1],(float)e->color[2],1},LAB_ICON_MATERIAL,i};}
        for(size_t i=0;i<lab_agent_record_count()&&i<64&&n<sizeof items/sizeof *items;i++){const AgentRecord *r=lab_agent_record_at(i);if(group_of_record(r->name)!=(Group)g)continue;
            char *t=record_titles[i];snprintf(t,48,"%s",r->name);for(char *c=t;*c;c++)if(*c=='.'||*c=='_')*c=' ';t[0]=(char)toupper((unsigned char)t[0]);
            items[n++]=(Item){(Group)g,K_RECORD,t,r->name,"record",tile_of_record(r->name),icon_of_record(r->name),i};}
    }
    item_count=n;
}
size_t lab_readable_library_count(void){build();return item_count;}
static bool contains_ci(const char *hay,const char *needle){if(!needle||!*needle)return true;if(!hay)return false;size_t n=strlen(needle);for(const char *p=hay;*p;p++){size_t k=0;while(k<n&&p[k]&&tolower((unsigned char)p[k])==tolower((unsigned char)needle[k]))k++;if(k==n)return true;}return false;}
static bool matches(const Item *x,const char *q){
    if(!q||!*q)return true;char word[64];const char *s=q;   /* every word of the query is somewhere in the item */
    while(*s){while(*s==' ')s++;size_t n=0;while(s[n]&&s[n]!=' '&&n+1<sizeof word){word[n]=s[n];n++;}word[n]=0;s+=n;if(!n)continue;
        if(!contains_ci(x->title,word)&&!contains_ci(x->detail,word)&&!contains_ci(x->words,word)&&!contains_ci(group_names[x->group],word))return false;}
    return true;
}
static const char *query(const LabApp *a){return a->ui.focus==LAB_LIBRARY_FIELD?a->ui.edit:R(a)->add_query;}
/* The items on show: those that match the query; without a query the record types of a group only when the group is opened ("N more records"). */
static size_t shown_items(const LabApp *a,size_t *out,size_t cap){build();size_t n=0;const char *q=query(a);
    for(size_t i=0;i<item_count&&n<cap;i++){if(!*q&&items[i].kind==K_RECORD&&!(R(a)->add_expanded&(1u<<items[i].group)))continue;if(matches(&items[i],q))out[n++]=i;}return n;}
static size_t records_in(Group g){size_t n=0;for(size_t i=0;i<item_count;i++)n+=items[i].group==g&&items[i].kind==K_RECORD;return n;}

/* ---------- drawing ---------- */
static void draw_search(LabTree *t,const LabLayNode *n,LabCanvas *c,void *user){
    (void)t;LabApp *a=user;const LabSimpleStyle *k=lab_simple_style();LabRect r=lab_node_box(n);float size=lab_design()->t_body;bool focused=a->ui.focus==LAB_LIBRARY_FIELD;
    if(a->ui.next_focus==LAB_LIBRARY_FIELD){a->ui.focus=LAB_LIBRARY_FIELD;a->ui.next_focus=0;a->ui.edit[0]=0;a->ui.cursor=a->ui.anchor=0;a->ui.select_all=false;focused=true;}   /* + gives the search the keyboard */
    if(focused)a->ui.focus_seen=true;
    const char *q=query(a);float y=r.y+(r.h-size)*.5f-1,tx=r.x+28;
    lab_icon(c,LAB_ICON_SEARCH,(LabRect){r.x+4,r.y+(r.h-16)*.5f,16,16},k->menu_muted);   /* the magnifier, then the words */
    if(*q)lab_text_size(c,tx,y,q,k->menu_text,size,LAB_FONT_UI);else lab_text_size(c,tx,y,"Search: force, steel, motor…",k->menu_muted,size,LAB_FONT_UI);
    if(focused&&fmod(lab_monotonic_seconds(),1.0)<.6){float x=tx+(*q?lab_font_width(LAB_FONT_UI,q,size):0);lab_rect(c,(LabRect){x+1,r.y+5,1.5f,r.h-10},k->menu_text);}
    lab_rect(c,(LabRect){r.x,r.y+r.h-1,r.w,1},k->menu_rule);
    if(lab_ui_press(&a->ui,c,r)){a->ui.claimed=true;a->ui.focus=LAB_LIBRARY_FIELD;}
}
static void draw_tile(LabTree *t,const LabLayNode *n,LabCanvas *c,void *user){
    (void)t;const Item *x=user;LabRect r=lab_node_box(n);lab_round_rect(c,r,5,x->tile);
    lab_icon(c,x->icon,(LabRect){r.x+r.w*.5f-8,r.y+r.h*.5f-8,16,16},(LabColor){1,1,1,1});   /* white, its holes the colour of the tile (a material: its own colour) */
}
void lab_readable_library(LabApp *a,LabRect anchor){
    struct LabReadableUi *r=R(a);LabTree *t=a->overlay_tree;const LabSimpleStyle *k=lab_simple_style();const LabDesign *d=lab_design();unsigned oid=lab_id("hud-add");
    if(!lab_ui_overlay_is_open(&a->ui,oid))return;build();
    if(a->ui.focus==LAB_LIBRARY_FIELD&&strcmp(r->add_query,a->ui.edit)){snprintf(r->add_query,sizeof r->add_query,"%s",a->ui.edit);r->add_selected=0;}
    size_t shown[COMMON+64+80];size_t n=shown_items(a,shown,sizeof shown/sizeof *shown);if(r->add_selected>=n)r->add_selected=n?(unsigned)n-1:0;
    float height=fminf(700,fmaxf(240,a->viewport.h-90));
    lab_layer_begin(t,(LabLayerSpec){.layer=LAB_LAYER_POPOVER,.place=LAB_PLACE_BELOW,.anchor=anchor,.overlay=oid,.id="hud-add",.w=px(340),.offset_y=6});
    lab_open(t,(LabNodeSpec){.id="panel",.axis=LAB_LAY_COLUMN,.w=LAB_FILL,.h=LAB_FIT_MAX(height),.paint=LAB_PAINT_POPOVER,.fill=k->menu,.radius=6});
    lab_open(t,(LabNodeSpec){.id="search-row",.axis=LAB_LAY_ROW,.padx=12,.pad_t=10,.pad_b=8});
    lab_leaf(t,(LabNodeSpec){.id="search",.w=LAB_FILL,.h=px(d->h_control),.draw=draw_search,.user=a,.label="Search the library"});
    lab_close(t);
    lab_open(t,(LabNodeSpec){.id="list",.axis=LAB_LAY_COLUMN,.w=LAB_FILL,.h=LAB_GROW(1),.flags=LAB_NODE_SCROLL_Y,.pad_b=6});
    bool searching=*query(a);
    for(unsigned g=0;g<G_COUNT;g++){
        size_t in=0;for(size_t j=0;j<n;j++)in+=items[shown[j]].group==(Group)g;bool collapsed=!searching&&!(r->add_expanded&(1u<<g))&&records_in((Group)g);
        if(!in&&!collapsed)continue;
        lab_open(t,(LabNodeSpec){.id="category",.idx=g,.axis=LAB_LAY_ROW,.h=px(28),.padx=14,.cross=LAB_CROSS_CENTER,.fill=k->menu_category});
        lab_leaf(t,(LabNodeSpec){.text=group_names[g],.ts={.size=fmaxf(11,d->t_caption-1),.weight=LAB_WEIGHT_SEMIBOLD,.color=k->menu_muted,.min_chars=4}});lab_close(t);
        for(size_t j=0;j<n;j++){const Item *x=&items[shown[j]];if(x->group!=(Group)g)continue;bool sel=j==r->add_selected;
            lab_open(t,(LabNodeSpec){.id="item",.idx=(unsigned)shown[j],.axis=LAB_LAY_ROW,.h=px(40),.padx=14,.gap=12,.cross=LAB_CROSS_CENTER,.fill=sel?k->menu_hover:(LabColor){0},.fill_hover=k->menu_hover,.flags=LAB_NODE_INTERACTIVE,.label=x->title});
            lab_leaf(t,(LabNodeSpec){.id="tile",.w=px(26),.h=px(26),.draw=draw_tile,.user=(void *)x,.flags=LAB_NODE_DECORATION});
            lab_leaf(t,(LabNodeSpec){.text=x->title,.w=LAB_GROW(1),.ts={.size=d->t_body,.weight=LAB_WEIGHT_MEDIUM,.color=k->menu_text,.min_chars=6}});
            if(x->detail&&*x->detail)lab_leaf(t,(LabNodeSpec){.text=x->detail,.w=LAB_FIT_MAX(190),.ts={.size=fmaxf(11,d->t_caption-2),.color=k->menu_muted,.align=LAB_TEXT_RIGHT,.min_chars=4,.face=x->kind==K_RECORD?LAB_FONT_MONO:LAB_FONT_UI}});
            lab_close(t);}
        if(collapsed){char more[64];snprintf(more,sizeof more,"%zu record types of the catalog",records_in((Group)g));   /* everything the catalog can create, one click away */
            lab_open(t,(LabNodeSpec){.id="more-records",.idx=g,.axis=LAB_LAY_ROW,.h=px(30),.padx=14,.gap=8,.cross=LAB_CROSS_CENTER,.fill_hover=k->menu_hover,.flags=LAB_NODE_INTERACTIVE,.label=more});
            lab_leaf(t,(LabNodeSpec){.icon=LAB_ICON_CHEVRON,.icon_size=11,.ts={.color=k->menu_muted}});
            lab_leaf(t,(LabNodeSpec){.text=more,.ts={.size=fmaxf(11,d->t_caption-1),.color=k->menu_muted,.min_chars=6}});lab_close(t);}
    }
    if(!n)lab_leaf(t,(LabNodeSpec){.id="nothing",.text="Nothing matches",.padx=14,.pady=10,.ts={.size=d->t_caption,.color=k->menu_muted,.min_chars=6}});
    lab_close(t);
    lab_close(t);lab_layer_end(t);
}

/* ---------- writing what was picked ---------- */
static const LabEntity *first_part(const LabProject *p){for(size_t i=0;i<lab_entity_count(p);i++)if(lab_entity_at(p,i)->type==LAB_PART)return lab_entity_at(p,i);return NULL;}
static void unique(LabApp *a,const char *stem,char *out,size_t cap){const char *t=lab_textdoc_text(lab_readable_doc(a));for(unsigned n=1;n<1000;n++){snprintf(out,cap,"%s %u",stem,n);char q[160];snprintf(q,sizeof q,"\"%s\"",out);if(!strstr(t,q))return;}}
/* The offset after the block of the last top-level line of one of the records `kinds` ("entity|material"); the end of the text when there is none. */
static size_t after_block(LabApp *a,const char *kinds,bool *found){
    const LabTextStructure *s=lab_readable_structure(a);LabTextDoc *d=lab_readable_doc(a);const char *t=lab_textdoc_text(d);long last=-1;*found=false;
    for(size_t i=0;i<s->count;i++){if(s->line[i].kind!=LAB_LINE_RECORD||!s->line[i].record||t[lab_textdoc_line_start(d,i)]==' ')continue;
        char want[64];size_t m=strlen(s->line[i].record);const char *k=kinds;while(*k){size_t n=0;while(k[n]&&k[n]!='|'&&n+1<sizeof want){want[n]=k[n];n++;}want[n]=0;if(n==m&&!strcmp(want,s->line[i].record))last=(long)i;k+=n;if(*k=='|')k++;}}
    if(last<0)return lab_textdoc_length(d);
    size_t end=(size_t)last;for(size_t i=(size_t)last+1;i<lab_textdoc_lines(d);i++){size_t ls=lab_textdoc_line_start(d,i),le=lab_textdoc_line_end(d,i);if(ls==le)continue;if(t[ls]!=' ')break;end=i;}
    *found=true;return lab_textdoc_line_end(d,end);
}
/* Writes `text` (whole lines) at `at`, a line end or the end of the text; the caret goes to its first line, which is applied as if typed and Enter pressed. */
static void write_at(LabApp *a,size_t at,const char *text,bool blank_before){
    struct LabReadableUi *r=R(a);LabTextDoc *d=lab_readable_doc(a);size_t len=lab_textdoc_length(d);const char *t=lab_textdoc_text(d);
    lab_textdoc_set_cursor(d,at,false);size_t first;
    if(at==len){if(len&&t[len-1]!='\n')lab_textdoc_insert(d,"\n");if(len&&blank_before)lab_textdoc_insert(d,"\n");first=lab_textdoc_cursor(d);
        size_t n=strlen(text);char *copy=malloc(n+1);if(!copy)return;memcpy(copy,text,n+1);if(n&&copy[n-1]=='\n')copy[n-1]=0;lab_textdoc_insert(d,copy);free(copy);}
    else{size_t n=strlen(text);char *copy=malloc(n+3);if(!copy)return;size_t k=0;copy[k++]='\n';if(blank_before)copy[k++]='\n';memcpy(copy+k,text,n+1);if(n&&copy[k+n-1]=='\n')copy[k+n-1]=0;lab_textdoc_insert(d,copy);free(copy);first=at+(blank_before?2:1);}
    lab_textdoc_break_undo(d);lab_textdoc_set_cursor(d,first,false);
    r->tab=0;lab_textpane_focus(r->model,&a->ui);lab_textpane_reveal(r->model);r->apply_now=true;
    size_t line=lab_textdoc_line_of(d,first);lab_textpane_mark_changed(r->model,line,lab_monotonic_seconds());
}
static LabId study_for(LabApp *a,bool create,LabQuestionKind kind){
    const LabProject *p=lab_project(a->editor);LabSceneObject s=R(a)->selected;LabId study=0;
    if(s.kind==SEL_STUDY&&s.index>=0&&(size_t)s.index<lab_structural_study_count(p))study=lab_structural_study_at(p,(size_t)s.index)->id;
    if(!study&&lab_structural_study_count(p))study=lab_structural_study_at(p,0)->id;
    if(!study&&create){LabId part=lab_question_default_part(a);if(!part){lab_readable_say(a,"There is no part to hold or load yet: add a shape first",true);return 0;}
        LabResult res=lab_question_create(a,kind,part,&study);if(res.code){lab_readable_say(a,res.message,true);return 0;}}
    return study;
}
static const LabStructuralRegion *region_of(const LabProject *p,LabId study){for(size_t i=0;i<lab_structural_region_count(p);i++)if(lab_structural_region_at(p,i)->study==study)return lab_structural_region_at(p,i);return NULL;}
/* A first face for a new support or load: the part's first named face, else its first face (the scene then asks for the right one). */
static bool first_face(LabApp *a,LabId part,LabNamedFace *out){
    LabNamedFace *faces=NULL;size_t n=0;if(lab_part_faces(a->cad,lab_project(a->editor),part,&faces,&n).code||!n){free(faces);return false;}
    size_t pick=0;for(size_t i=0;i<n;i++)if(faces[i].orientation>=0&&lab_face_by_orientation(faces,n,faces[i].orientation)==(int)i){pick=i;break;}
    *out=faces[pick];free(faces);return true;
}
static void add_hold_or_load(LabApp *a,Kind kind){
    lab_readable_apply_now(a);if(R(a)->failed){lab_readable_say(a,"The text has a problem: fix it first",true);return;}
    LabId study=study_for(a,kind!=K_MOMENT,LAB_Q_STATIC);
    if(!study){if(kind==K_MOMENT)lab_readable_say(a,"Add a beam or shell study before adding a moment.",true);return;}
    const LabProject *p=lab_project(a->editor);const LabStructuralRegion *reg=region_of(p,study);
    if(!reg){lab_readable_say(a,"The study has no part yet: write a region line in it",true);return;}
    const LabStructuralStudy *s=lab_structural_study(p,study);
    if(kind==K_MOMENT&&s&&!s->idealization){lab_readable_say(a,"Moment needs a beam or shell. Use a force couple on a solid.",true);return;}
    LabNamedFace f;bool face=kind!=K_GRAVITY&&first_face(a,reg->part,&f);LabResult res;LabSceneObject o={SEL_NONE,-1,0};
    if(kind==K_FIXED||kind==K_CLAMPED||kind==K_ROLLER){
        LabStructuralBC b={.study=study,.region=reg->id,.selector=face?0u:2u,.tolerance=1e-6,.mask=kind==K_CLAMPED&&s&&s->idealization?63u:kind==K_ROLLER?4u:7u};if(face){b.generator=f.generator;b.element=f.element;b.role=f.role;b.side=f.side;}
        res=lab_apply(a->editor,&(LabCommand){.kind=LAB_SET_STRUCTURAL_BC,.structural_bc=b});if(!res.code){const AgentRecord *rec=lab_agent_record("structural.bc");p=lab_project(a->editor);for(size_t i=0;i<rec->count(p);i++)if(*(const LabId*)rec->at(p,i)==res.id)o=(LabSceneObject){SEL_SUPPORT,(long)i,res.id};}
    }else{
        LabStructuralLoad l={.study=study,.region=reg->id,.selector=face?0u:2u,.tolerance=1e-6,.type=kind==K_PRESSURE?2u:kind==K_MOMENT?4u:kind==K_GRAVITY?3u:0u};if(face){l.generator=f.generator;l.element=f.element;l.role=f.role;l.side=f.side;}
        if(kind==K_FORCE)l.z=-2000;else if(kind==K_PRESSURE)l.pressure=1e5;else if(kind==K_MOMENT)l.z=10;else if(kind==K_GRAVITY)l.z=-9.80665;
        res=lab_apply(a->editor,&(LabCommand){.kind=LAB_SET_STRUCTURAL_LOAD,.structural_load=l});if(!res.code){const AgentRecord *rec=lab_agent_record("structural.load");p=lab_project(a->editor);for(size_t i=0;i<rec->count(p);i++)if(*(const LabId*)rec->at(p,i)==res.id)o=(LabSceneObject){SEL_LOAD,(long)i,res.id};}
    }
    if(res.code){lab_readable_say(a,res.message,true);return;}
    R(a)->selected=o;R(a)->select_from_scene=true;
    if(kind!=K_GRAVITY){char hint[120];snprintf(hint,sizeof hint,"Click the face it %s · Esc keeps the first face",kind<=K_ROLLER?"holds":"acts on");lab_readable_scene_start_pick(a,o,hint);}
}
/* Worst case: each byte in a stored name needs one escape. */
static const char *escaped_name(char out[2*LAB_NAME_CAP],const char *name){
    char *p=out;
    while(*name){if(*name=='"'||*name=='\\')*p++='\\';*p++=*name++;}
    *p=0;return out;
}
static void add_text(LabApp *a,Kind kind){
    const LabProject *p=lab_project(a->editor);char text[1200]="",name[80],a1[2*LAB_NAME_CAP],a2[2*LAB_NAME_CAP],a3[2*LAB_NAME_CAP];bool found;size_t at;const LabEntity *part=first_part(p);
    switch(kind){
    case K_BLOCK:unique(a,"Block",name,sizeof name);snprintf(text,sizeof text,"part \"%s\"\n  sketch \"%s profile\" on XY: rectangle (0, 0) size (40 mm, 20 mm)\n  extrude \"%s body\" from \"%s profile\" by 10 mm\n",name,name,name,name);break;
    case K_CYLINDER:unique(a,"Cylinder",name,sizeof name);snprintf(text,sizeof text,"part \"%s\"\n  sketch \"%s profile\" on XY: circle (0, 0) radius 10 mm\n  extrude \"%s body\" from \"%s profile\" by 40 mm\n",name,name,name,name);break;
    case K_REVOLVE:unique(a,"Ring",name,sizeof name);snprintf(text,sizeof text,"part \"%s\"\n  sketch \"%s section\" on XZ: rectangle (20 mm, 0) size (6 mm, 10 mm)\n  revolve \"%s body\" from \"%s section\" by 360 deg, about Z\n",name,name,name,name);break;
    case K_PART:unique(a,"Part",name,sizeof name);snprintf(text,sizeof text,"part \"%s\"\n",name);break;
    case K_ASK_MASS:if(!part){lab_readable_say(a,"There is no part to weigh yet: add a shape first",true);return;}unique(a,"light enough?",name,sizeof name);
        snprintf(text,sizeof text,"ask \"%s\": mass ≤ 1 kg of \"%s\"\n",name,escaped_name(a1,part->name));break;
    case K_ASK_HOLD:case K_ASK_BEND:{LabId study=study_for(a,true,LAB_Q_STATIC);if(!study)return;p=lab_project(a->editor);const LabStructuralStudy *s=lab_structural_study(p,study);const LabStructuralRegion *reg=region_of(p,study);
        const LabEntity *e=reg?lab_entity(p,reg->part):part;escaped_name(a1,e?e->name:"");escaped_name(a2,s?s->name:"");
        if(kind==K_ASK_HOLD){const LabStructuralMaterial *sm=reg?lab_structural_material(p,reg->material):NULL;const LabMaterial *m=sm?lab_material(p,sm->material):NULL;unique(a,"does it hold?",name,sizeof name);
            if(m)snprintf(text,sizeof text,"ask \"%s\": von Mises stress ≤ yield of \"%s\" / 1.5 of \"%s\" from \"%s\"\n",name,escaped_name(a3,m->name),a1,a2);
            else snprintf(text,sizeof text,"ask \"%s\": von Mises stress ≤ 150 MPa of \"%s\" from \"%s\"\n",name,a1,a2);}
        else{unique(a,"how much does it bend?",name,sizeof name);snprintf(text,sizeof text,"ask \"%s\": displacement ≤ 1 mm of \"%s\" from \"%s\"\n",name,a1,a2);}
        break;}
    case K_CONVERGENCE:{LabId study=study_for(a,false,LAB_Q_STATIC);if(!study){lab_readable_say(a,"A mesh check belongs to a study: add a static study first",true);return;}
        long line=lab_readable_line_of(a,"structural.study",(long)0);for(size_t i=0;i<lab_structural_study_count(p);i++)if(lab_structural_study_at(p,i)->id==study)line=lab_readable_line_of(a,"structural.study",(long)i);
        if(line<0){lab_readable_say(a,"Apply the text first: the study is not written yet",true);return;}
        LabTextDoc *d=lab_readable_doc(a);const char *t=lab_textdoc_text(d);size_t end=(size_t)line;for(size_t i=(size_t)line+1;i<lab_textdoc_lines(d);i++){size_t ls=lab_textdoc_line_start(d,i),le=lab_textdoc_line_end(d,i);if(ls==le)continue;if(t[ls]!=' ')break;end=i;}
        unique(a,"mesh check",name,sizeof name);snprintf(text,sizeof text,"  convergence \"%s\": mesh 10 mm, 3 levels, ratio 2, metric 0\n",name);write_at(a,lab_textdoc_line_end(d,end),text,false);return;}
    default:return;
    }
    bool shape=kind<=K_PART;at=shape?after_block(a,"entity",&found):lab_textdoc_length(lab_readable_doc(a));if(!shape)found=false;
    write_at(a,at,text,true);(void)found;
}
static void add_record(LabApp *a,size_t index){
    const AgentRecord *r=lab_agent_record_at(index);if(!r)return;char stem[48];snprintf(stem,sizeof stem,"%s",strchr(r->name,'.')?strchr(r->name,'.')+1:r->name);for(char *c=stem;*c;c++)if(*c=='_')*c=' ';
    char name[80],text[160];unique(a,stem,name,sizeof name);snprintf(text,sizeof text,"%s \"%s\"\n",r->name,name);
    write_at(a,lab_textdoc_length(lab_readable_doc(a)),text,true);   /* the problems of the text say what it still needs */
}
static void add_library(LabApp *a,size_t index){
    const LabLibraryMaterial *e=lab_material_library_at(index);if(!e)return;lab_readable_apply_now(a);if(R(a)->failed){lab_readable_say(a,"The text has a problem: fix it first",true);return;}
    LabLibraryApplied out;LabResult res=lab_material_library_apply(a->editor,e,&out);if(res.code)lab_readable_say(a,res.message,true);   /* a routine edit the person sees in the text: no sentence */
}
static void pick(LabApp *a,size_t index){
    build();if(index>=item_count)return;const Item *x=&items[index];lab_ui_overlay_close(&a->ui,lab_id("hud-add"));if(a->ui.focus==LAB_LIBRARY_FIELD)lab_ui_clear_focus(&a->ui);R(a)->add_query[0]=0;
    switch(x->kind){
    case K_FIXED:case K_CLAMPED:case K_ROLLER:case K_FORCE:case K_PRESSURE:case K_MOMENT:case K_GRAVITY:add_hold_or_load(a,x->kind);break;
    case K_STATIC:case K_MODAL:case K_BUCKLING:{lab_readable_apply_now(a);LabId part=lab_question_default_part(a);if(!part){lab_readable_say(a,"A study needs a part with a shape: add one first",true);break;}LabId s;
        LabResult res=lab_question_create(a,x->kind==K_MODAL?LAB_Q_MODAL:x->kind==K_BUCKLING?LAB_Q_BUCKLING:LAB_Q_STATIC,part,&s);
        if(res.code)lab_readable_say(a,res.message,true);
        else if(strstr(res.message,"Full rectangular beam"))lab_readable_warn(a,res.message);
        break;}
    case K_LIBRARY:add_library(a,x->index);break;
    case K_PROFILE:lab_readable_sketch_begin(a,0);break;   /* step 4e: drawn in the scene, on a plane or a face */
    case K_RECORD:add_record(a,x->index);break;
    default:add_text(a,x->kind);break;
    }
}
void lab_readable_library_after(LabApp *a){unsigned i;if(lab_clicked_idx(a->overlay_tree,"item",&i))pick(a,i);if(lab_clicked_idx(a->overlay_tree,"more-records",&i)&&i<G_COUNT)R(a)->add_expanded|=1u<<i;}
bool lab_readable_library_key(LabApp *a,const LabEvent *e){
    struct LabReadableUi *r=R(a);if(e->kind!=LAB_EVENT_KEY||!lab_ui_overlay_is_open(&a->ui,lab_id("hud-add")))return false;
    size_t shown[COMMON+64+80];size_t n=shown_items(a,shown,sizeof shown/sizeof *shown);
    if(e->key==LAB_KEY_ESCAPE){lab_ui_overlay_close(&a->ui,lab_id("hud-add"));lab_ui_clear_focus(&a->ui);return true;}
    if(e->key==LAB_KEY_DOWN){if(r->add_selected+1<n)r->add_selected++;return true;}
    if(e->key==LAB_KEY_UP){if(r->add_selected)r->add_selected--;return true;}
    if(e->key==LAB_KEY_ENTER){if(n&&r->add_selected<n)pick(a,shown[r->add_selected]);return true;}
    return false;
}
/* Tests and the acceptance: pick the first item whose title is `title`. */
bool lab_readable_library_pick(LabApp *a,const char *title){build();for(size_t i=0;i<item_count;i++)if(!strcmp(items[i].title,title)){lab_ui_overlay_open(&a->ui,lab_id("hud-add"),LAB_LAYER_POPOVER,false);pick(a,i);return true;}return false;}
