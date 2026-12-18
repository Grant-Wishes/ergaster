#include "lab/kit.h"
#include <math.h>
#include <stdint.h>
#include <string.h>

LabTextStyle lab_kit_text_style(float size,bool bold,LabRole role){return (LabTextStyle){.size=size,.bold=bold,.role=role};}
LabTextStyle lab_kit_label_style(float size,LabWeight weight,LabRole role){return (LabTextStyle){.size=size,.weight=weight,.role=role};}
LabTextStyle lab_kit_body_medium(LabRole role){return lab_kit_label_style(lab_design()->t_body,LAB_WEIGHT_MEDIUM,role);}
LabTextStyle lab_kit_caption_medium(LabRole role){return lab_kit_label_style(lab_design()->t_caption,LAB_WEIGHT_MEDIUM,role);}
LabTextStyle lab_kit_body(LabRole role){return lab_kit_text_style(lab_design()->t_body,false,role);}
LabTextStyle lab_kit_caption(LabRole role){return lab_kit_text_style(lab_design()->t_caption,false,role);}
LabTextStyle lab_kit_headline(void){return lab_kit_text_style(lab_design()->t_headline,true,LAB_ROLE_TEXT);}
LabTextStyle lab_kit_title(void){return lab_kit_text_style(lab_design()->t_title,true,LAB_ROLE_TEXT);}
LabTextStyle lab_kit_display(void){return lab_kit_text_style(lab_design()->t_display,true,LAB_ROLE_TEXT);}
const char *lab_kit_state_word(LabState s){static const char *w[]={"Not set","Ready","Running","Done","Needs a look","Failed"};return s<=LAB_STATE_FAILED?w[s]:"";}
const char *lab_kit_trust_word(LabTrust t){static const char *w[]={"Verified","Reliable","Indicative","Doubtful"};return t<=LAB_TRUST_DOUBTFUL?w[t]:"";}

static unsigned leaf(LabTree *t,LabNodeSpec s){unsigned id=s.id?lab_tree_next_id(t,s.id,s.idx):0;lab_leaf(t,s);return id;}
unsigned lab_kit_label(LabTree *t,const char *id,unsigned idx,const char *text,LabTextStyle style,LabSize w){return leaf(t,(LabNodeSpec){.id=id,.idx=idx,.text=text,.ts=style,.w=w});}
unsigned lab_kit_spacer(LabTree *t,float weight){return leaf(t,(LabNodeSpec){.id="spacer",.w=LAB_GROW(weight>0?weight:1),.h=LAB_GROW(1),.flags=LAB_NODE_DECORATION});}
unsigned lab_kit_hairline(LabTree *t,bool vertical){return leaf(t,(LabNodeSpec){.id="hairline",.w=vertical?LAB_PX(1):LAB_FILL,.h=vertical?LAB_FILL:LAB_PX(1),.paint=LAB_PAINT_HAIRLINE,.flags=LAB_NODE_DECORATION});}

unsigned lab_kit_button(LabTree *t,const char *id,unsigned idx,const char *label,LabIcon icon,LabButtonKind kind,unsigned flags,LabSize w){
    const LabDesign *d=lab_design();bool dis=flags&LAB_NODE_DISABLED;
    float h=(flags&LAB_KIT_COMPACT)?d->h_compact:kind==LAB_BUTTON_PRIMARY?d->h_primary:d->h_control;
    LabPaint paint=kind==LAB_BUTTON_PRIMARY?LAB_PAINT_BUTTON_PRIMARY:kind==LAB_BUTTON_TERTIARY?LAB_PAINT_BUTTON_TERTIARY:kind==LAB_BUTTON_DANGER?LAB_PAINT_BUTTON_DANGER:LAB_PAINT_BUTTON_SECONDARY;
    LabRole role=dis?LAB_ROLE_DISABLED:kind==LAB_BUTTON_PRIMARY?LAB_ROLE_ON_PRIMARY:kind==LAB_BUTTON_DANGER?LAB_ROLE_ERROR:(flags&LAB_NODE_SELECTED)?LAB_ROLE_ACCENT:LAB_ROLE_TEXT;
    unsigned nid=lab_tree_next_id(t,id,idx);
    lab_open(t,(LabNodeSpec){.id=id,.idx=idx,.axis=LAB_LAY_ROW,.w=w,.h=LAB_PX(h),.padx=14,.gap=6,.main=LAB_MAIN_CENTER,.cross=LAB_CROSS_CENTER,.paint=paint,.flags=(flags&~LAB_KIT_COMPACT)|LAB_NODE_INTERACTIVE,.label=label});
    if(icon)lab_leaf(t,(LabNodeSpec){.icon=icon,.icon_size=16,.ts={.role=role}});
    if(label&&*label)lab_leaf(t,(LabNodeSpec){.text=label,.ts=lab_kit_body_medium(role)});
    lab_close(t);return nid;
}
unsigned lab_kit_icon_button(LabTree *t,const char *id,unsigned idx,LabIcon icon,const char *help,unsigned flags){
    const LabDesign *d=lab_design();bool dis=flags&LAB_NODE_DISABLED;unsigned nid=lab_tree_next_id(t,id,idx);
    lab_open(t,(LabNodeSpec){.id=id,.idx=idx,.axis=LAB_LAY_ROW,.w=LAB_PX(d->h_compact),.h=LAB_PX(d->h_compact),.main=LAB_MAIN_CENTER,.cross=LAB_CROSS_CENTER,.paint=LAB_PAINT_BUTTON_TERTIARY,.flags=flags|LAB_NODE_INTERACTIVE,.tooltip=help,.label=help});
    lab_leaf(t,(LabNodeSpec){.icon=icon,.icon_size=16,.ts={.role=dis?LAB_ROLE_DISABLED:(flags&LAB_NODE_SELECTED)?LAB_ROLE_ACCENT:LAB_ROLE_MUTED}});
    lab_close(t);return nid;
}
unsigned lab_kit_segmented(LabTree *t,const char *id,const char *const *labels,unsigned count,unsigned selected,float min_segment,bool fill){
    unsigned nid=lab_tree_next_id(t,"track",0);
    lab_open(t,(LabNodeSpec){.id="track",.axis=LAB_LAY_ROW,.pad=2,.gap=2,.h=LAB_PX(lab_design()->h_control),.w=fill?LAB_FILL:LAB_FIT,.cross=LAB_CROSS_STRETCH,.paint=LAB_PAINT_SEGMENT_TRACK});
    for(unsigned i=0;i<count;i++){
        lab_open(t,(LabNodeSpec){.id=id,.idx=i,.axis=LAB_LAY_ROW,.w=fill?LAB_GROW(1):((LabSize){LAB_SZ_FIT,0,min_segment,0}),.padx=14,.main=LAB_MAIN_CENTER,.cross=LAB_CROSS_CENTER,.paint=LAB_PAINT_SEGMENT,.flags=LAB_NODE_INTERACTIVE|(i==selected?LAB_NODE_SELECTED:0),.label=labels[i]});
        lab_leaf(t,(LabNodeSpec){.text=labels[i],.ts=i==selected?lab_kit_text_style(lab_design()->t_body,true,LAB_ROLE_ACCENT):lab_kit_body_medium(LAB_ROLE_TEXT)});
        lab_close(t);
    }
    lab_close(t);return nid;
}
unsigned lab_kit_chip(LabTree *t,const char *id,unsigned idx,const char *label,unsigned flags,bool chevron){
    bool dis=flags&LAB_NODE_DISABLED,ghost=flags&LAB_NODE_DASHED;unsigned nid=lab_tree_next_id(t,id,idx);
    LabRole role=dis?LAB_ROLE_DISABLED:ghost?LAB_ROLE_MUTED:(flags&LAB_NODE_SELECTED)?LAB_ROLE_ACCENT:LAB_ROLE_TEXT;
    lab_open(t,(LabNodeSpec){.id=id,.idx=idx,.axis=LAB_LAY_ROW,.h=LAB_PX(lab_design()->h_compact),.padx=12,.gap=6,.cross=LAB_CROSS_CENTER,.paint=LAB_PAINT_CHIP,.flags=flags|LAB_NODE_INTERACTIVE,.label=label});
    lab_leaf(t,(LabNodeSpec){.text=label,.ts=lab_kit_caption_medium(role)});
    if(chevron)lab_leaf(t,(LabNodeSpec){.icon=LAB_ICON_DOWN,.icon_size=12,.ts={.role=LAB_ROLE_MUTED}});
    lab_close(t);return nid;
}
unsigned lab_kit_pill(LabTree *t,const char *id,unsigned idx,const char *label,LabPillKind kind){
    static const LabPaint paints[]={LAB_PAINT_PILL_NEUTRAL,LAB_PAINT_PILL_SUCCESS,LAB_PAINT_PILL_WARNING,LAB_PAINT_PILL_ERROR,LAB_PAINT_PILL_INFO};
    static const LabRole roles[]={LAB_ROLE_MUTED,LAB_ROLE_SUCCESS,LAB_ROLE_WARNING,LAB_ROLE_ERROR,LAB_ROLE_INFO};
    unsigned nid=lab_tree_next_id(t,id,idx);
    lab_open(t,(LabNodeSpec){.id=id,.idx=idx,.axis=LAB_LAY_ROW,.h=LAB_PX(lab_design()->h_pill),.padx=10,.cross=LAB_CROSS_CENTER,.paint=paints[kind]});
    lab_leaf(t,(LabNodeSpec){.text=label,.ts=lab_kit_caption_medium(roles[kind])});lab_close(t);return nid;
}
unsigned lab_kit_card_begin(LabTree *t,const char *id,unsigned idx,LabSize w,bool interactive,unsigned flags){
    unsigned nid=lab_tree_next_id(t,id,idx);
    lab_open(t,(LabNodeSpec){.id=id,.idx=idx,.axis=LAB_LAY_COLUMN,.w=w,.pad=12,.gap=4,.paint=LAB_PAINT_CARD,.flags=flags|(interactive?LAB_NODE_INTERACTIVE:0)});return nid;
}
void lab_kit_card_end(LabTree *t){lab_close(t);}
unsigned lab_kit_section_title(LabTree *t,const char *text){return leaf(t,(LabNodeSpec){.id="section",.text=text,.ts=lab_kit_text_style(lab_design()->t_caption,true,LAB_ROLE_MUTED),.pady=4});}
unsigned lab_kit_quantity(LabTree *t,const char *id,unsigned idx,double *value,const char *unit,LabSize w){
    return leaf(t,(LabNodeSpec){.id=id,.idx=idx,.leaf=LAB_LEAF_FIELD,.w=w.kind?w:LAB_PX(132),.h=LAB_PX(lab_design()->h_control),.quantity=lab_tree_alloc_double(t,*value),.unit=unit});
}
unsigned lab_kit_text_field(LabTree *t,const char *id,unsigned idx,const char *value,LabSize w){
    return leaf(t,(LabNodeSpec){.id=id,.idx=idx,.leaf=LAB_LEAF_FIELD,.text=value?value:"",.w=w.kind?w:LAB_PX(180),.h=LAB_PX(lab_design()->h_control)});
}
unsigned lab_kit_row_quantity(LabTree *t,const char *id,unsigned idx,const char *label,double *value,const char *unit){
    unsigned out;lab_open(t,(LabNodeSpec){.id="row",.idx=idx,.axis=LAB_LAY_ROW,.gap=12,.cross=LAB_CROSS_CENTER,.h=LAB_PX(lab_design()->h_control)});
    leaf(t,(LabNodeSpec){.id="label",.text=label,.w=LAB_GROW(1),.ts=lab_kit_body(LAB_ROLE_TEXT)});
    out=lab_kit_quantity(t,id,idx,value,unit,LAB_PX(132));lab_close(t);return out;
}
unsigned lab_kit_row_text(LabTree *t,const char *id,unsigned idx,const char *label,const char *value){
    unsigned out;lab_open(t,(LabNodeSpec){.id="row",.idx=idx,.axis=LAB_LAY_ROW,.gap=12,.cross=LAB_CROSS_CENTER,.h=LAB_PX(lab_design()->h_control)});
    leaf(t,(LabNodeSpec){.id="label",.text=label,.w=LAB_GROW(1),.ts=lab_kit_body(LAB_ROLE_TEXT)});
    out=lab_kit_text_field(t,id,idx,value,LAB_PX(180));lab_close(t);return out;
}
unsigned lab_kit_row_value(LabTree *t,const char *id,unsigned idx,const char *label,const char *value,LabRole role){
    unsigned nid=lab_tree_next_id(t,id,idx);
    lab_open(t,(LabNodeSpec){.id=id,.idx=idx,.axis=LAB_LAY_ROW,.gap=12,.cross=LAB_CROSS_CENTER,.h=LAB_PX(lab_design()->h_row)});
    leaf(t,(LabNodeSpec){.id="label",.text=label,.w=LAB_GROW(1),.ts=lab_kit_body(LAB_ROLE_MUTED)});
    leaf(t,(LabNodeSpec){.id="value",.text=value,.w=((LabSize){LAB_SZ_FIT,0,0,200}),.ts={.size=lab_design()->t_body,.weight=LAB_WEIGHT_MEDIUM,.role=role,.align=LAB_TEXT_RIGHT}});
    lab_close(t);return nid;
}
unsigned lab_kit_metric(LabTree *t,const char *id,unsigned idx,const char *value,const char *caption){
    unsigned nid=lab_tree_next_id(t,id,idx);
    lab_open(t,(LabNodeSpec){.id=id,.idx=idx,.axis=LAB_LAY_COLUMN,.w=LAB_GROW(1),.pad=12,.gap=2,.paint=LAB_PAINT_CARD});
    lab_leaf(t,(LabNodeSpec){.text=value,.ts=lab_kit_text_style(lab_design()->t_title,true,LAB_ROLE_TEXT)});
    lab_leaf(t,(LabNodeSpec){.text=caption,.ts=lab_kit_caption(LAB_ROLE_MUTED)});lab_close(t);return nid;
}
unsigned lab_kit_banner(LabTree *t,const char *id,LabBannerKind kind,const char *title,const char *text){
    static const LabPaint paints[]={LAB_PAINT_BANNER_INFO,LAB_PAINT_BANNER_SUCCESS,LAB_PAINT_BANNER_WARNING,LAB_PAINT_BANNER_ERROR};
    static const LabRole roles[]={LAB_ROLE_INFO,LAB_ROLE_SUCCESS,LAB_ROLE_WARNING,LAB_ROLE_ERROR};
    unsigned nid=lab_tree_next_id(t,id,0);
    lab_open(t,(LabNodeSpec){.id=id,.axis=LAB_LAY_COLUMN,.pad=12,.gap=4,.paint=paints[kind]});
    lab_leaf(t,(LabNodeSpec){.text=title,.ts=lab_kit_text_style(lab_design()->t_headline,true,roles[kind])});
    if(text&&*text)lab_leaf(t,(LabNodeSpec){.text=text,.ts={.size=lab_design()->t_body,.role=LAB_ROLE_TEXT,.overflow=LAB_TEXT_WRAP}});
    lab_close(t);return nid;
}
/* The glyph of a work state, from the icon set: a dotted ring (not set), a ring with its dot (ready), the arc of a spinner (running), the check in a disc (done), the warning triangle,
   the cross in a square (failed); the marks inside are holes, so the surface shows through on any theme. */
static void glyph_state(LabTree *t,const LabLayNode *n,LabCanvas *c,void *user){
    (void)t;const LabDesign *d=lab_design();LabState s=(LabState)(uintptr_t)user;LabRect r=lab_node_box(n);
    static const LabIcon icons[]={LAB_ICON_NOT_EVALUATED,LAB_ICON_READY,LAB_ICON_SOLVING,LAB_ICON_MEETS,LAB_ICON_WARNING,LAB_ICON_FAILS};
    LabColor colors[]={d->ghost,d->muted,d->accent,d->success,d->warning,d->error};
    if(s<=LAB_STATE_FAILED)lab_icon(c,icons[s],r,colors[s]);
}
unsigned lab_kit_status(LabTree *t,const char *id,unsigned idx,LabState state,const char *label){
    unsigned nid=lab_tree_next_id(t,id,idx);
    lab_open(t,(LabNodeSpec){.id=id,.idx=idx,.axis=LAB_LAY_ROW,.gap=6,.cross=LAB_CROSS_CENTER});
    lab_leaf(t,(LabNodeSpec){.id="glyph",.w=LAB_PX(14),.h=LAB_PX(14),.draw=glyph_state,.user=(void *)(uintptr_t)state});
    lab_leaf(t,(LabNodeSpec){.id="word",.text=label&&*label?label:lab_kit_state_word(state),.ts=lab_kit_caption_medium(state==LAB_STATE_FAILED?LAB_ROLE_ERROR:state==LAB_STATE_WARNING?LAB_ROLE_WARNING:state==LAB_STATE_NOT_SET?LAB_ROLE_MUTED:LAB_ROLE_TEXT)});
    lab_close(t);return nid;
}
unsigned lab_kit_state_glyph(LabTree *t,const char *id,unsigned idx,LabState state){return leaf(t,(LabNodeSpec){.id=id,.idx=idx,.w=LAB_PX(14),.h=LAB_PX(14),.draw=glyph_state,.user=(void *)(uintptr_t)state,.flags=LAB_NODE_DECORATION});}
static void glyph_trust(LabTree *t,const LabLayNode *n,LabCanvas *c,void *user){
    (void)t;const LabDesign *d=lab_design();LabTrust level=(LabTrust)(uintptr_t)user;LabRect r=lab_node_box(n);
    unsigned filled=4-level;LabColor color=level<=LAB_TRUST_RELIABLE?d->success:level==LAB_TRUST_INDICATIVE?d->warning:d->error;
    for(unsigned i=0;i<4;i++){LabRect b={r.x+i*8,r.y+(r.h-12)*.5f,6,12};lab_round_rect(c,b,1.5f,i<filled?color:d->border);}
}
unsigned lab_kit_trust(LabTree *t,const char *id,unsigned idx,LabTrust trust,const char *label){
    unsigned nid=lab_tree_next_id(t,id,idx);
    lab_open(t,(LabNodeSpec){.id=id,.idx=idx,.axis=LAB_LAY_ROW,.gap=8,.cross=LAB_CROSS_CENTER});
    lab_leaf(t,(LabNodeSpec){.id="meter",.w=LAB_PX(30),.h=LAB_PX(14),.draw=glyph_trust,.user=(void *)(uintptr_t)trust});
    lab_leaf(t,(LabNodeSpec){.id="word",.text=label&&*label?label:lab_kit_trust_word(trust),.ts=lab_kit_caption(LAB_ROLE_TEXT)});
    lab_close(t);return nid;
}
/* ---------- UI-2: verdict, confidence, progress ---------- */
/* The four looks of a verdict, from the icon set: a green disc with the check cut out, a red square with the cross cut out, an amber diamond with the question mark cut out, a dotted ring
   with a dash; each in its own colour and no other. */
static void glyph_verdict(LabTree *t,const LabLayNode *n,LabCanvas *c,void *user){
    (void)t;const LabDesign *d=lab_design();LabVerdictLook look=(LabVerdictLook)(uintptr_t)user;LabRect r=lab_node_box(n);
    switch(look){
    case LAB_LOOK_MEETS:lab_icon(c,LAB_ICON_MEETS,r,d->success);break;
    case LAB_LOOK_FAILS:lab_icon(c,LAB_ICON_FAILS,r,d->error);break;
    case LAB_LOOK_UNDETERMINED:lab_icon(c,LAB_ICON_UNDETERMINED,r,d->warning);break;
    case LAB_LOOK_NOT_EVALUATED:lab_icon(c,LAB_ICON_NOT_EVALUATED,r,d->muted);break;
    case LAB_LOOK_NONE:break;
    }
}
unsigned lab_kit_verdict(LabTree *t,const char *id,unsigned idx,LabVerdictLook look,const char *label){
    unsigned nid=lab_tree_next_id(t,id,idx);
    lab_open(t,(LabNodeSpec){.id=id,.idx=idx,.axis=LAB_LAY_ROW,.gap=6,.cross=LAB_CROSS_CENTER});
    if(look!=LAB_LOOK_NONE)lab_leaf(t,(LabNodeSpec){.id="glyph",.w=LAB_PX(14),.h=LAB_PX(14),.draw=glyph_verdict,.user=(void *)(uintptr_t)look});
    if(label&&*label)lab_leaf(t,(LabNodeSpec){.id="word",.text=label,.ts=lab_kit_caption_medium(look==LAB_LOOK_MEETS?LAB_ROLE_SUCCESS:look==LAB_LOOK_FAILS?LAB_ROLE_ERROR:look==LAB_LOOK_UNDETERMINED?LAB_ROLE_WARNING:LAB_ROLE_MUTED)});
    lab_close(t);return nid;
}
static void glyph_confidence(LabTree *t,const LabLayNode *n,LabCanvas *c,void *user){
    (void)t;const LabDesign *d=lab_design();unsigned bars=(unsigned)(uintptr_t)user;LabRect r=lab_node_box(n);
    for(unsigned i=0;i<3;i++){LabRect b={r.x+i*10,r.y+(r.h-12)*.5f,8,12};lab_round_rect(c,b,1.5f,i<bars?d->accent:d->border);}
}
unsigned lab_kit_confidence(LabTree *t,const char *id,unsigned idx,unsigned bars,const char *label){
    unsigned nid=lab_tree_next_id(t,id,idx);
    lab_open(t,(LabNodeSpec){.id=id,.idx=idx,.axis=LAB_LAY_ROW,.gap=8,.cross=LAB_CROSS_CENTER});
    lab_leaf(t,(LabNodeSpec){.id="meter",.w=LAB_PX(30),.h=LAB_PX(14),.draw=glyph_confidence,.user=(void *)(uintptr_t)(bars>3?3:bars)});
    lab_leaf(t,(LabNodeSpec){.id="word",.text=label,.ts=lab_kit_caption_medium(LAB_ROLE_TEXT)});
    lab_close(t);return nid;
}
static void draw_progress(LabTree *t,const LabLayNode *n,LabCanvas *c,void *user){
    (void)t;const LabDesign *d=lab_design();LabRect r=lab_node_box(n);float f=(float)(intptr_t)user/10000.f;f=fmaxf(0,fminf(1,f));
    lab_round_rect(c,r,r.h*.5f,d->border);if(f>0)lab_round_rect(c,(LabRect){r.x,r.y,fmaxf(r.h,r.w*f),r.h},r.h*.5f,d->accent);
}
unsigned lab_kit_progress(LabTree *t,const char *id,unsigned idx,double fraction,LabSize w){
    return leaf(t,(LabNodeSpec){.id=id,.idx=idx,.w=w.kind?w:LAB_FILL,.h=LAB_PX(6),.draw=draw_progress,.user=(void *)(intptr_t)(long)(fmax(0,fmin(1,fraction))*10000),.flags=LAB_NODE_DECORATION});
}
bool lab_kit_popover_begin(LabTree *t,LabUi *ui,const char *overlay,LabRect anchor,LabPlace place,float width){
    unsigned oid=lab_id(overlay);if(!lab_ui_overlay_is_open(ui,oid))return false;
    lab_layer_begin(t,(LabLayerSpec){.layer=LAB_LAYER_POPOVER,.place=place,.anchor=anchor,.overlay=oid,.id=overlay,.w=width>0?LAB_PX(width):LAB_FIT});
    lab_open(t,(LabNodeSpec){.id="panel",.axis=LAB_LAY_COLUMN,.w=LAB_FILL,.pad=12,.gap=8,.paint=LAB_PAINT_POPOVER});return true;
}
void lab_kit_popover_end(LabTree *t){lab_close(t);lab_layer_end(t);}

/* Every component once, in its states: the reference sheet of the visual language (tests/test_layout.c audits it at every size; LAB_UX_GALLERY=1 shows it in the application for the screenshots of the report). */
void lab_kit_gallery(LabTree *t){
    static double value=250e-3;
    lab_open(t,(LabNodeSpec){.id="gallery",.axis=LAB_LAY_COLUMN,.w=LAB_FILL,.h=LAB_FILL,.pad=24,.gap=16,.paint=LAB_PAINT_SURFACE,.flags=LAB_NODE_SCROLL_Y});
    lab_leaf(t,(LabNodeSpec){.text="Components",.ts=lab_kit_title()});
    lab_kit_section_title(t,"BUTTONS · one primary per surface");
    lab_open(t,(LabNodeSpec){.id="buttons",.axis=LAB_LAY_ROW,.gap=8,.cross=LAB_CROSS_CENTER});
    lab_kit_button(t,"g-primary",0,"Run",LAB_ICON_PLAY,LAB_BUTTON_PRIMARY,0,LAB_FIT);lab_kit_button(t,"g-secondary",0,"Compare",LAB_ICON_NONE,LAB_BUTTON_SECONDARY,0,LAB_FIT);
    lab_kit_button(t,"g-tertiary",0,"Details",LAB_ICON_NONE,LAB_BUTTON_TERTIARY,0,LAB_FIT);lab_kit_button(t,"g-danger",0,"Reject",LAB_ICON_NONE,LAB_BUTTON_DANGER,0,LAB_FIT);
    lab_kit_button(t,"g-disabled",0,"Disabled",LAB_ICON_NONE,LAB_BUTTON_SECONDARY,LAB_NODE_DISABLED,LAB_FIT);lab_close(t);
    lab_kit_section_title(t,"SEGMENTED CONTROL, ASSUMPTION CHIPS");
    lab_open(t,(LabNodeSpec){.id="chips",.axis=LAB_LAY_ROW,.gap=8,.cross=LAB_CROSS_CENTER});
    { static const char *chapters[]={"Model","Study","Result","Assistant"};lab_kit_segmented(t,"g-segments",chapters,4,1,84,false); }
    lab_kit_chip(t,"g-chip",0,"Steel",0,true);lab_kit_chip(t,"g-chip",1,"Load: not set",LAB_NODE_DASHED,true);lab_kit_chip(t,"g-chip",2,"Fixed end",LAB_NODE_SELECTED,true);lab_close(t);
    lab_kit_section_title(t,"STATUS, VERDICT AND CONFIDENCE · always a word, and a shape");
    lab_open(t,(LabNodeSpec){.id="states",.axis=LAB_LAY_ROW,.gap=20,.cross=LAB_CROSS_CENTER});
    for(unsigned i=0;i<6;i++)lab_kit_status(t,"g-state",i,(LabState)i,NULL);
    lab_close(t);
    lab_open(t,(LabNodeSpec){.id="trusts",.axis=LAB_LAY_ROW,.gap=20,.cross=LAB_CROSS_CENTER});
    for(unsigned i=0;i<4;i++)lab_kit_trust(t,"g-trust",i,(LabTrust)i,NULL);
    lab_close(t);
    lab_open(t,(LabNodeSpec){.id="verdicts",.axis=LAB_LAY_ROW,.gap=20,.cross=LAB_CROSS_CENTER});
    { static const char *words[]={"MEETS","FAILS","UNDETERMINED","NOT_EVALUATED"};for(unsigned i=0;i<4;i++)lab_kit_verdict(t,"g-verdict",i,(LabVerdictLook)i,words[i]); }
    lab_close(t);
    lab_open(t,(LabNodeSpec){.id="confidences",.axis=LAB_LAY_ROW,.gap=20,.cross=LAB_CROSS_CENTER});
    { static const char *words[]={"NOT_ASSESSED","INDICATIVE","CONVERGED","VERIFIED"};for(unsigned i=0;i<4;i++)lab_kit_confidence(t,"g-confidence",i,i,words[i]); }
    lab_kit_progress(t,"g-progress",0,.6,LAB_PX(120));
    lab_close(t);
    lab_open(t,(LabNodeSpec){.id="pills",.axis=LAB_LAY_ROW,.gap=8,.cross=LAB_CROSS_CENTER});
    lab_kit_pill(t,"g-pill",0,"No limit set",LAB_PILL_NEUTRAL);lab_kit_pill(t,"g-pill",1,"Saved",LAB_PILL_SUCCESS);lab_kit_pill(t,"g-pill",2,"Needs a look",LAB_PILL_WARNING);lab_kit_pill(t,"g-pill",3,"Could not run",LAB_PILL_ERROR);lab_kit_pill(t,"g-pill",4,"Selected",LAB_PILL_INFO);lab_close(t);
    lab_kit_section_title(t,"CARD, METRIC TILES, FIELDS WITH UNITS");
    lab_open(t,(LabNodeSpec){.id="cards",.axis=LAB_LAY_ROW,.gap=12});
    lab_kit_card_begin(t,"g-card",0,((LabSize){LAB_SZ_GROW,1,200,320}),true,0);lab_leaf(t,(LabNodeSpec){.text="Axial compression",.ts={.size=lab_design()->t_body,.bold=true,.role=LAB_ROLE_TEXT,.min_chars=8}});lab_kit_status(t,"g-card-state",0,LAB_STATE_DONE,"Solved");lab_kit_card_end(t);
    lab_open(t,(LabNodeSpec){.id="tiles",.axis=LAB_LAY_ROW,.w=LAB_GROW(1),.gap=8});lab_kit_metric(t,"g-mass",0,"139.1 g","Mass");lab_kit_metric(t,"g-volume",0,"17.8 cm³","Volume");lab_close(t);
    lab_close(t);
    lab_kit_row_quantity(t,"g-length",0,"Length",&value,"m");lab_kit_row_text(t,"g-name",0,"Name","Wall section");lab_kit_row_value(t,"g-value",0,"Bounding box","250 mm × 25 mm × 51.4 mm",LAB_ROLE_TEXT);
    lab_kit_section_title(t,"BANNERS");
    lab_kit_banner(t,"g-b1",LAB_BANNER_INFO,"Information","What the model does, in one sentence.");lab_kit_banner(t,"g-b2",LAB_BANNER_SUCCESS,"Project saved","Every change is on disk.");
    lab_kit_banner(t,"g-b3",LAB_BANNER_WARNING,"This feature needs a look","The sketch has no closed profile.");lab_kit_banner(t,"g-b4",LAB_BANNER_ERROR,"The solve stopped","The solver ran out of memory at the finest level.");
    lab_close(t);
}
