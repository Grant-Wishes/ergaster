/* Type specimen: the same real contexts of the application (toolbar, inspector with values and units, chips, small cards, numeric fields, labels on the model, a paragraph of explanation) in one narrow column,
   drawn by the real renderer on the real display. LAB_UX_SPECIMEN=<heading> shows it instead of the shell; LAB_UX_SPECIMEN_NOTE adds a second line. It is the sheet the owner compares variants with
   (tools/ui_specimen.py captures it per variant and joins the windows). It uses only the kit, so it can be built into an older tree to show how that tree drew the same screen. */
#include "app.h"
#include "lab/kit.h"
#include <math.h>
#include <stdlib.h>

static void label_pill(LabCanvas *c,const LabDesign *d,float x,float y,const char *text){
    float size=d->t_caption,w=lab_font_width(LAB_FONT_UI,text,size)+16,h=roundf(size*1.3f)+8;LabRect r={roundf(x),roundf(y),ceilf(w),h};
    lab_round_rect(c,r,h*.5f,d->border_strong);lab_round_rect(c,(LabRect){r.x+1,r.y+1,r.w-2,r.h-2},h*.5f-1,d->raised);lab_text_size(c,r.x+8,r.y+(h-size)*.5f-1,text,d->text,size,LAB_FONT_UI);
}
static void model_view(LabTree *t,const LabLayNode *n,LabCanvas *c,void *user){
    (void)t;(void)user;const LabDesign *d=lab_design();LabRect r=lab_node_box(n);
    lab_round_rect(c,r,d->r_card,d->viewport);
    float x0=r.x+r.w*.16f,y0=r.y+r.h*.74f,x1=r.x+r.w*.78f,y1=r.y+r.h*.34f;
    lab_line_2d(c,x0,y0,x1,y1,7,d->solid);lab_line_2d(c,x0,y0-4,x1,y1-4,1.5f,d->edge);lab_line_2d(c,x0,y0+4,x1,y1+4,1.5f,d->edge);
    lab_line_2d(c,x0,y0,x0,y0-40,1.5f,d->axis[2]);lab_line_2d(c,x0,y0,x0+34,y0+12,1.5f,d->axis[0]);
    lab_line_2d(c,r.x+r.w*.47f,r.y+r.h*.42f,r.x+r.w*.47f,r.y+r.h*.26f,1,d->muted);label_pill(c,d,r.x+r.w*.47f-26,r.y+r.h*.26f-26,"250 mm");
    lab_line_2d(c,x0+8,y0-10,x0+8,y0-30,1,d->muted);label_pill(c,d,x0+14,y0-52,"51.4 mm");
    lab_line_2d(c,x1,y1+4,x1+12,y1+22,1,d->muted);label_pill(c,d,x1+10,y1+22,"25 mm");
}
void lab_specimen_declare(LabApp *a,LabRect window,LabRect reserved,const char *heading){
    LabTree *t=a->tree;const LabDesign *d=lab_design();static double length=250e-3,width=25e-3,young=210e9,poisson=.3;
    lab_tree_begin(t,window,reserved,a->display_scale>0?a->display_scale:1);
    lab_open(t,(LabNodeSpec){.id="specimen",.axis=LAB_LAY_COLUMN,.w=LAB_FILL,.h=LAB_FILL,.pad=16,.gap=8,.paint=LAB_PAINT_SURFACE,.flags=LAB_NODE_SCROLL_Y});
    lab_leaf(t,(LabNodeSpec){.id="heading",.text=heading&&*heading?heading:"Specimen",.ts=lab_kit_text_style(d->t_headline,true,LAB_ROLE_ACCENT)});
    const char *note=getenv("LAB_UX_SPECIMEN_NOTE");if(note&&*note)lab_leaf(t,(LabNodeSpec){.id="note",.text=note,.ts=lab_kit_caption(LAB_ROLE_MUTED)});
    lab_kit_section_title(t,"TOOLBAR");
    {static const char *chapters[]={"Model","Study","Result"};lab_kit_segmented(t,"chapter",chapters,3,0,64,true);}
    lab_open(t,(LabNodeSpec){.id="toolbar",.axis=LAB_LAY_ROW,.gap=8,.cross=LAB_CROSS_CENTER});
    lab_kit_chip(t,"find",0,"⌘K  Find or ask…",0,false);lab_kit_spacer(t,1);lab_kit_icon_button(t,"undo",0,LAB_ICON_UNDO,"Undo",0);lab_kit_icon_button(t,"redo",0,LAB_ICON_REDO,"Redo",0);lab_kit_icon_button(t,"settings",0,LAB_ICON_SETTINGS,"Settings",0);
    lab_close(t);
    lab_kit_section_title(t,"INSPECTOR");
    lab_open(t,(LabNodeSpec){.id="head",.axis=LAB_LAY_ROW,.cross=LAB_CROSS_CENTER});
    lab_leaf(t,(LabNodeSpec){.id="title",.text="Box 139.104 g",.w=LAB_GROW(1),.ts=lab_kit_title()});lab_kit_pill(t,"kind",0,"Part",LAB_PILL_NEUTRAL);lab_close(t);
    lab_kit_row_quantity(t,"length",0,"Length",&length,"m");lab_kit_row_quantity(t,"width",0,"Width",&width,"m");
    lab_open(t,(LabNodeSpec){.id="tiles",.axis=LAB_LAY_ROW,.gap=8});lab_kit_metric(t,"volume",0,"51.52 cm³","Volume");lab_kit_metric(t,"mass",0,"139.1 g","Mass");lab_close(t);
    lab_kit_section_title(t,"CHIPS AND SMALL CARDS");
    lab_open(t,(LabNodeSpec){.id="chips",.axis=LAB_LAY_ROW,.gap=8,.cross=LAB_CROSS_CENTER});
    lab_kit_chip(t,"chip",0,"Steel",0,true);lab_kit_chip(t,"chip",1,"Load: not set",LAB_NODE_DASHED,true);lab_kit_chip(t,"chip",2,"Fixed end",LAB_NODE_SELECTED,true);lab_close(t);
    lab_open(t,(LabNodeSpec){.id="cards",.axis=LAB_LAY_ROW,.gap=8});
    lab_kit_card_begin(t,"card",0,LAB_GROW(1),true,0);lab_leaf(t,(LabNodeSpec){.text="Axial compression",.ts={.size=d->t_body,.bold=true,.role=LAB_ROLE_TEXT,.min_chars=8}});lab_kit_status(t,"state",0,LAB_STATE_DONE,"Solved");lab_kit_card_end(t);
    lab_kit_card_begin(t,"card",1,LAB_GROW(1),true,0);lab_leaf(t,(LabNodeSpec){.text="Lateral tip load",.ts={.size=d->t_body,.bold=true,.role=LAB_ROLE_TEXT,.min_chars=8}});lab_kit_status(t,"state",1,LAB_STATE_NOT_SET,"Not solved");lab_kit_card_end(t);
    lab_close(t);
    lab_kit_section_title(t,"NUMERIC FIELDS WITH UNITS");
    lab_open(t,(LabNodeSpec){.id="fields",.axis=LAB_LAY_ROW,.gap=8,.cross=LAB_CROSS_CENTER});
    lab_leaf(t,(LabNodeSpec){.text="E",.ts=lab_kit_body(LAB_ROLE_MUTED)});lab_kit_quantity(t,"young",0,&young,"Pa",LAB_GROW(1));
    lab_leaf(t,(LabNodeSpec){.text="ν",.ts=lab_kit_body(LAB_ROLE_MUTED)});lab_kit_quantity(t,"poisson",0,&poisson,"",LAB_GROW(1));lab_close(t);
    lab_kit_section_title(t,"LABELS ON THE MODEL");
    lab_leaf(t,(LabNodeSpec){.id="view",.w=LAB_FILL,.h=LAB_PX(96),.draw=model_view});
    lab_leaf(t,(LabNodeSpec){.id="paragraph",.text="The strip buckles when the load reaches 1.005 times the applied load. Check the clamped end before trusting the result: the mesh is coarse near the fillet.",.w=LAB_FILL,.ts={.size=d->t_body,.role=LAB_ROLE_TEXT,.overflow=LAB_TEXT_WRAP}});
    lab_close(t);
    lab_tree_layout(t);
}
