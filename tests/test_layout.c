/* UI-1 layout engine: geometry, shrink and ellipsis, wrapping, scroll, layers and click-through, Retina snapping, and the A3 invariants on a representative screen at five window sizes and two scales.
   A mutation fixture proves that the audit can fail. */
#include "lab/layout.h"
#include "lab/kit.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
static int checks;
#define CHECK(x) do { checks++; if(!(x)) { fprintf(stderr,"FAIL %s:%d: %s\n",__FILE__,__LINE__,#x); exit(1); } } while(0)
#define NEAR(a,b) (fabsf((a)-(b))<.51f)
static LabTree *tree;static LabCanvas canvas;static LabUi ui;

static LabNodeSpec text(const char *id,const char *s,LabRole role){return (LabNodeSpec){.id=id,.text=s,.ts={.role=role}};}
static void button(const char *id,unsigned idx,const char *label){
    lab_open(tree,(LabNodeSpec){.id=id,.idx=idx,.axis=LAB_LAY_ROW,.padx=12,.pady=4,.cross=LAB_CROSS_CENTER,.paint=LAB_PAINT_BUTTON_SECONDARY,.flags=LAB_NODE_INTERACTIVE});
    lab_leaf(tree,(LabNodeSpec){.text=label,.ts={.role=LAB_ROLE_TEXT}});lab_close(tree);
}
static void frame_begin(float w,float h,float status,float scale){
    lab_canvas_reset(&canvas,(int)w,(int)h);canvas.scale=scale;lab_ui_begin(&ui);
    lab_tree_begin(tree,(LabRect){0,0,w,h},(LabRect){0,h-status,w,status},scale);
}
static void frame_end(void){lab_tree_run(tree,&ui,&canvas);lab_ui_end(&ui);}
static LabRect rect_of(unsigned id){LabRect r={0};if(!lab_node_rect(tree,id,&r))fprintf(stderr,"missing node %08x of %u\n",id,lab_tree_node_count(tree));CHECK(lab_node_rect(tree,id,&r));return r;}
static void click(float x,float y){lab_ui_event(&ui,&(LabEvent){.kind=LAB_EVENT_MOVE,.x=x,.y=y});lab_ui_event(&ui,&(LabEvent){.kind=LAB_EVENT_DOWN,.button=0,.x=x,.y=y});}

static void geometry(void){
    frame_begin(800,600,40,1);
    unsigned a,b,c,d;
    lab_open(tree,(LabNodeSpec){.id="row",.axis=LAB_LAY_ROW,.w=LAB_FILL,.h=LAB_PX(40),.gap=10,.pad=10});
    a=lab_tree_next_id(tree,"a",0);lab_leaf(tree,(LabNodeSpec){.id="a",.w=LAB_PX(100)});
    b=lab_tree_next_id(tree,"b",0);lab_leaf(tree,(LabNodeSpec){.id="b",.w=LAB_GROW(1)});
    c=lab_tree_next_id(tree,"c",0);lab_leaf(tree,(LabNodeSpec){.id="c",.w=LAB_GROW(2)});
    d=lab_tree_next_id(tree,"d",0);lab_leaf(tree,(LabNodeSpec){.id="d",.w=LAB_PX(50)});
    lab_close(tree);
    lab_tree_layout(tree);
    /* 800 - 20 padding - 30 gaps - 150 fixed = 600, shared 1:2 */
    CHECK(NEAR(rect_of(a).x,10)&&NEAR(rect_of(a).w,100));
    CHECK(NEAR(rect_of(b).w,200)&&NEAR(rect_of(c).w,400)&&NEAR(rect_of(d).x,740)&&NEAR(rect_of(d).w,50));
    CHECK(NEAR(rect_of(b).h,20));  /* cross axis stretches inside the padding */
    LabAudit au;lab_tree_audit(tree,&au);CHECK(au.total==0);
    frame_end();
}
static void toolbar_centre(void){
    /* two growing sides of different content beside a content-sized centre: the centre stays centred */
    for(float w=900;w<=1500;w+=300){
        frame_begin(w,400,0,1);
        lab_open(tree,(LabNodeSpec){.id="bar",.axis=LAB_LAY_ROW,.h=LAB_PX(44),.padx=12,.gap=8,.cross=LAB_CROSS_CENTER});
        lab_open(tree,(LabNodeSpec){.id="left",.axis=LAB_LAY_ROW,.w=LAB_GROW(1)});lab_leaf(tree,text("t","A fairly long project name 123.456 g",LAB_ROLE_TEXT));lab_close(tree);
        unsigned centre=lab_tree_next_id(tree,"centre",0);
        lab_open(tree,(LabNodeSpec){.id="centre",.axis=LAB_LAY_ROW,.w=LAB_PX(360)});lab_leaf(tree,text("t","Model Study",LAB_ROLE_TEXT));lab_close(tree);
        lab_open(tree,(LabNodeSpec){.id="right",.axis=LAB_LAY_ROW,.w=LAB_GROW(1),.main=LAB_MAIN_END});lab_leaf(tree,text("t","k",LAB_ROLE_TEXT));lab_close(tree);
        lab_close(tree);lab_tree_layout(tree);
        LabRect r=rect_of(centre);CHECK(NEAR(r.x+r.w*.5f,w*.5f));
        LabAudit au;lab_tree_audit(tree,&au);CHECK(au.total==0);frame_end();
    }
}
static void shrink_and_ellipsis(void){
    frame_begin(300,200,0,1);
    lab_open(tree,(LabNodeSpec){.id="row",.axis=LAB_LAY_ROW,.w=LAB_PX(300),.h=LAB_PX(30),.gap=6});
    unsigned t1=lab_tree_next_id(tree,"x",0);
    lab_leaf(tree,(LabNodeSpec){.id="x",.text="A very long label that cannot possibly fit in three hundred points together",.ts={.role=LAB_ROLE_TEXT}});
    lab_leaf(tree,(LabNodeSpec){.id="y",.text="Second quite long label",.ts={.role=LAB_ROLE_TEXT}});
    lab_leaf(tree,(LabNodeSpec){.id="z",.w=LAB_PX(40)});
    lab_close(tree);lab_tree_layout(tree);
    LabRect r=rect_of(t1);CHECK(r.w<300&&r.w>=24);
    LabAudit au;lab_tree_audit(tree,&au);CHECK(au.total==0&&au.texts==2);
    frame_end();
    /* below any readable minimum the audit reports it instead of clipping silently */
    frame_begin(300,200,0,1);
    lab_open(tree,(LabNodeSpec){.id="row",.axis=LAB_LAY_ROW,.w=LAB_PX(60),.h=LAB_PX(30),.gap=6});
    lab_leaf(tree,(LabNodeSpec){.id="x",.text="Overflowing label one",.ts={.role=LAB_ROLE_TEXT,.min_chars=12}});
    lab_leaf(tree,(LabNodeSpec){.id="y",.text="Overflowing label two",.ts={.role=LAB_ROLE_TEXT,.min_chars=12}});
    lab_close(tree);lab_tree_layout(tree);lab_tree_audit(tree,&au);
    CHECK(au.counts[LAB_AUDIT_CHILD_ESCAPES]>0||au.counts[LAB_AUDIT_OVERLAP]>0||au.counts[LAB_AUDIT_MIN_VIOLATION]>0);
    frame_end();
}
static void wrapping(void){
    frame_begin(400,400,0,1);
    lab_open(tree,(LabNodeSpec){.id="col",.axis=LAB_LAY_COLUMN,.w=LAB_PX(160),.pad=8});
    unsigned n=lab_tree_next_id(tree,"para",0);
    lab_leaf(tree,(LabNodeSpec){.id="para",.text="Perfect-geometry linear buckling is an upper bound and not a collapse strength.",.ts={.role=LAB_ROLE_MUTED,.overflow=LAB_TEXT_WRAP}});
    lab_close(tree);lab_tree_layout(tree);
    LabRect r=rect_of(n);CHECK(r.h>=3*17&&r.w<=144.5f);
    LabAudit au;lab_tree_audit(tree,&au);CHECK(au.total==0);frame_end();
    /* max_lines ellipsizes the last line and is not reported as a cut */
    frame_begin(400,400,0,1);
    lab_open(tree,(LabNodeSpec){.id="col",.axis=LAB_LAY_COLUMN,.w=LAB_PX(160),.pad=8});
    n=lab_tree_next_id(tree,"para",0);
    lab_leaf(tree,(LabNodeSpec){.id="para",.text="Perfect-geometry linear buckling is an upper bound and not a collapse strength.",.ts={.overflow=LAB_TEXT_WRAP,.max_lines=2}});
    lab_close(tree);lab_tree_layout(tree);CHECK(NEAR(rect_of(n).h,2*roundf(14*lab_design()->lead)));
    lab_tree_audit(tree,&au);CHECK(au.counts[LAB_AUDIT_TEXT_CUT]==0);frame_end();
}
static void scrolling(void){
    unsigned list=0;
    for(int pass=0;pass<3;pass++){
        frame_begin(400,300,0,1);
        list=lab_tree_next_id(tree,"list",0);
        lab_open(tree,(LabNodeSpec){.id="list",.axis=LAB_LAY_COLUMN,.w=LAB_PX(200),.h=LAB_PX(100),.gap=4,.flags=LAB_NODE_SCROLL_Y});
        for(unsigned i=0;i<20;i++)button("row",i,"Row");
        lab_close(tree);
        if(pass==1)ui.wheel_pending=true,ui.wheel=-3,ui.wheel_x=50,ui.wheel_y=50;
        frame_end();
        LabAudit au;lab_tree_audit(tree,&au);CHECK(au.total==0);
        if(pass==0){CHECK(rect_of(list).h==100);}
        if(pass==2){LabUiScroll *s=lab_ui_scroll(&ui,list);CHECK(s->y>0&&s->y<=20*(30)+80);}
    }
    /* the offset is clamped to the content */
    LabUiScroll *s=lab_ui_scroll(&ui,list);s->y=1e6f;frame_begin(400,300,0,1);
    lab_open(tree,(LabNodeSpec){.id="list",.axis=LAB_LAY_COLUMN,.w=LAB_PX(200),.h=LAB_PX(100),.gap=4,.flags=LAB_NODE_SCROLL_Y});
    for(unsigned i=0;i<20;i++)button("row",i,"Row");
    lab_close(tree);frame_end();CHECK(lab_ui_scroll(&ui,list)->y<20*40);
    /* a long list does not overflow the registry silently */
    CHECK(!ui.controls_overflow);
}
static void layers_and_input(void){
    memset(&ui,0,sizeof ui);
    /* frame 1: a button at (20..120, 20..50) under nothing; click it */
    for(int pass=0;pass<4;pass++){
        frame_begin(400,300,0,1);
        lab_open(tree,(LabNodeSpec){.id="bar",.axis=LAB_LAY_ROW,.pad=20,.gap=10,.cross=LAB_CROSS_START});button("under",0,"Under");lab_close(tree);
        LabRect anchor={0};if(!lab_node_rect(tree,lab_tree_next_id(tree,"x",0),&anchor)){}
        bool open=lab_ui_overlay_is_open(&ui,lab_id("pop"));
        if(open){
            lab_layer_begin(tree,(LabLayerSpec){.layer=LAB_LAYER_POPOVER,.place=LAB_PLACE_WINDOW,.anchor={10,10,0,0},.overlay=lab_id("pop"),.id="pop"});
            lab_open(tree,(LabNodeSpec){.id="panel",.axis=LAB_LAY_COLUMN,.w=LAB_PX(260),.pad=12,.gap=8,.paint=LAB_PAINT_POPOVER});
            lab_leaf(tree,text("title","Popover title",LAB_ROLE_TEXT));button("inside",0,"Inside");lab_close(tree);lab_layer_end(tree);
        }
        if(pass==0){click(40,30);}
        frame_end();
        if(pass==0)CHECK(lab_clicked(tree,"under"));
        if(pass==0)lab_ui_overlay_open(&ui,lab_id("pop"),LAB_LAYER_POPOVER,false);
        if(pass==1){
            /* the overlay was opened after the frame; now it is drawn and its blocker recorded */
            CHECK(ui.next_blocker_count==0);
        }
        if(pass==2)CHECK(ui.blocker_count==1||ui.next_blocker_count==1);
    }
    /* click-through: the "under" button is hidden by the popover; a press on the popover's empty title area goes nowhere */
    frame_begin(400,300,0,1);
    lab_open(tree,(LabNodeSpec){.id="bar",.axis=LAB_LAY_ROW,.pad=20,.gap=10,.cross=LAB_CROSS_START});button("under",0,"Under");lab_close(tree);
    lab_layer_begin(tree,(LabLayerSpec){.layer=LAB_LAYER_POPOVER,.place=LAB_PLACE_WINDOW,.anchor={10,10,0,0},.overlay=lab_id("pop"),.id="pop"});
    lab_open(tree,(LabNodeSpec){.id="panel",.axis=LAB_LAY_COLUMN,.w=LAB_PX(260),.pad=12,.gap=8,.paint=LAB_PAINT_POPOVER});
    lab_leaf(tree,text("title","Popover title",LAB_ROLE_TEXT));button("inside",0,"Inside");lab_close(tree);lab_layer_end(tree);
    lab_ui_event(&ui,&(LabEvent){.kind=LAB_EVENT_MOVE,.x=40,.y=30});
    lab_ui_event(&ui,&(LabEvent){.kind=LAB_EVENT_DOWN,.button=0,.x=40,.y=30});
    CHECK(ui.consumed);  /* an open overlay takes the press away from the event-time cascades */
    frame_end();
    CHECK(!lab_clicked(tree,"under"));
    /* UP and MOVE are never swallowed */
    lab_ui_event(&ui,&(LabEvent){.kind=LAB_EVENT_UP,.button=0,.x=40,.y=30});CHECK(!ui.consumed);
    lab_ui_event(&ui,&(LabEvent){.kind=LAB_EVENT_MOVE,.x=300,.y=250});CHECK(!ui.consumed);
    /* a press outside the popover closes it at the start of the next frame and is swallowed */
    lab_ui_event(&ui,&(LabEvent){.kind=LAB_EVENT_DOWN,.button=0,.x=380,.y=290});
    frame_begin(400,300,0,1);CHECK(!lab_ui_overlay_is_open(&ui,lab_id("pop"))&&!ui.clicked);
    lab_open(tree,(LabNodeSpec){.id="bar",.axis=LAB_LAY_ROW,.pad=20});button("under",0,"Under");lab_close(tree);frame_end();CHECK(!lab_clicked(tree,"under"));
    /* Escape closes the topmost overlay first and does not reach the application */
    lab_ui_overlay_open(&ui,lab_id("pop"),LAB_LAYER_POPOVER,false);
    lab_ui_event(&ui,&(LabEvent){.kind=LAB_EVENT_KEY,.key=LAB_KEY_ESCAPE});CHECK(ui.consumed&&!lab_ui_overlay_is_open(&ui,lab_id("pop")));
    lab_ui_event(&ui,&(LabEvent){.kind=LAB_EVENT_KEY,.key=LAB_KEY_ESCAPE});CHECK(!ui.consumed);
    /* a modal also takes the keyboard from the old handlers */
    lab_ui_overlay_open(&ui,lab_id("sheet"),LAB_LAYER_MODAL,true);
    lab_ui_event(&ui,&(LabEvent){.kind=LAB_EVENT_KEY,.key='F'});CHECK(ui.consumed);
    lab_ui_overlay_close(&ui,lab_id("sheet"));
}
static void legacy_widgets_respect_layers(void){
    memset(&ui,0,sizeof ui);lab_canvas_reset(&canvas,400,300);
    LabRect r={20,20,100,30};
    ui.blockers[0]=(LabUiBlocker){.rect={0,0,400,300},.panel={0,0,400,300},.layer=2};ui.blocker_count=1;
    click(40,30);CHECK(!lab_ui_icon_button(&ui,&canvas,r,LAB_ICON_NONE,"Hidden","Hidden",false));
    lab_ui_end(&ui);ui.blocker_count=0;
    click(40,30);CHECK(lab_ui_icon_button(&ui,&canvas,r,LAB_ICON_NONE,"Visible","Visible",false));lab_ui_end(&ui);
    /* a press is tested at the point where it began, not where the mouse is now */
    click(40,30);lab_ui_event(&ui,&(LabEvent){.kind=LAB_EVENT_MOVE,.x=300,.y=200});
    CHECK(lab_ui_icon_button(&ui,&canvas,r,LAB_ICON_NONE,"Moved","Moved",false));lab_ui_end(&ui);
    /* the registry prefers a control that can be clicked */
    lab_canvas_reset(&canvas,400,300);lab_ui_begin(&ui);
    canvas.clip=(LabRect){0,0,10,10};lab_ui_icon_button(&ui,&canvas,(LabRect){200,200,50,20},LAB_ICON_NONE,"Twin","Twin",false);
    canvas.clip=(LabRect){0,0,400,300};lab_ui_icon_button(&ui,&canvas,(LabRect){20,200,50,20},LAB_ICON_NONE,"Twin","Twin",false);
    LabRect found;CHECK(lab_ui_find(&ui,"Twin",0,&found)&&found.x==20);
}
static void pixel_grid(void){
    /* thirds and halves at 2x land on device pixels; neighbours stay adjacent */
    frame_begin(1001,300,0,2);
    unsigned ids[7];
    lab_open(tree,(LabNodeSpec){.id="row",.axis=LAB_LAY_ROW,.h=LAB_PX(33),.gap=3});
    for(unsigned i=0;i<7;i++){ids[i]=lab_tree_next_id(tree,"c",i);lab_leaf(tree,(LabNodeSpec){.id="c",.idx=i,.w=LAB_GROW(1)});}
    lab_close(tree);lab_tree_layout(tree);
    LabAudit au;lab_tree_audit(tree,&au);CHECK(au.total==0);
    for(unsigned i=0;i+1<7;i++){LabRect a=rect_of(ids[i]),b=rect_of(ids[i+1]);CHECK(fabsf((b.x-(a.x+a.w))-3)<.51f&&b.x>=a.x+a.w);}
    frame_end();
}

/* A screen shaped like the Model chapter: toolbar, source list, centre with a floating palette, inspector with label | field rows, questions strip. Built from long, hostile strings. */
static void screen(float w,float h,float scale,bool long_text){
    const char *project=long_text?"A very long project name that goes on and on 139.104 g with more words":"Box 139.104 g";
    frame_begin(w,h,44,scale);
    lab_open(tree,(LabNodeSpec){.id="shell",.axis=LAB_LAY_COLUMN});
    lab_open(tree,(LabNodeSpec){.id="toolbar",.axis=LAB_LAY_ROW,.h=LAB_PX(44),.padx=12,.gap=8,.cross=LAB_CROSS_CENTER,.paint=LAB_PAINT_SURFACE});
    lab_open(tree,(LabNodeSpec){.id="name",.axis=LAB_LAY_ROW,.w=LAB_GROW(1),.gap=8});lab_leaf(tree,text("n",project,LAB_ROLE_TEXT));lab_leaf(tree,text("s","Saved",LAB_ROLE_MUTED));lab_close(tree);
    lab_open(tree,(LabNodeSpec){.id="chapters",.axis=LAB_LAY_ROW,.padx=2,.pady=2,.gap=2,.paint=LAB_PAINT_SEGMENT_TRACK});
    const char *names[]={"Model","Study","Result","Assistant"};for(unsigned i=0;i<4;i++){lab_open(tree,(LabNodeSpec){.id="chapter",.idx=i,.padx=14,.pady=4,.paint=LAB_PAINT_SEGMENT,.flags=LAB_NODE_INTERACTIVE|(i==0?LAB_NODE_SELECTED:0)});lab_leaf(tree,text("t",names[i],LAB_ROLE_TEXT));lab_close(tree);}
    lab_close(tree);
    lab_open(tree,(LabNodeSpec){.id="tools",.axis=LAB_LAY_ROW,.w=LAB_GROW(1),.main=LAB_MAIN_END,.gap=8,.cross=LAB_CROSS_CENTER});
    lab_open(tree,(LabNodeSpec){.id="find",.axis=LAB_LAY_ROW,.w=LAB_FIT_MAX(200),.padx=10,.pady=4,.paint=LAB_PAINT_CHIP,.flags=LAB_NODE_INTERACTIVE});lab_leaf(tree,text("t","⌘K  Find or ask…",LAB_ROLE_MUTED));lab_close(tree);
    button("undo",0,"Undo");button("redo",0,"Redo");lab_close(tree);
    lab_close(tree);
    lab_open(tree,(LabNodeSpec){.id="body",.axis=LAB_LAY_ROW,.h=LAB_GROW(1)});
    lab_open(tree,(LabNodeSpec){.id="source",.axis=LAB_LAY_COLUMN,.w=((LabSize){LAB_SZ_FIXED,236,0,0}),.pad=8,.paint=LAB_PAINT_SURFACE,.flags=LAB_NODE_SCROLL_Y});
    for(unsigned i=0;i<(long_text?40u:6u);i++){lab_open(tree,(LabNodeSpec){.id="item",.idx=i,.axis=LAB_LAY_ROW,.h=LAB_PX(30),.padx=8,.gap=8,.cross=LAB_CROSS_CENTER,.paint=LAB_PAINT_ROW,.flags=LAB_NODE_INTERACTIVE});
        char label[96];snprintf(label,sizeof label,"%s %u",long_text?"Extrude with a really long feature name":"Extrude",i);lab_leaf(tree,text("t",label,LAB_ROLE_TEXT));lab_leaf(tree,(LabNodeSpec){.id="n",.text="2 features",.ts={.role=LAB_ROLE_MUTED}});lab_close(tree);}
    lab_close(tree);
    lab_open(tree,(LabNodeSpec){.id="centre",.axis=LAB_LAY_STACK,.w=LAB_GROW(1),.cross=LAB_CROSS_STRETCH});
    lab_leaf(tree,(LabNodeSpec){.id="viewport"});
    lab_close(tree);
    lab_open(tree,(LabNodeSpec){.id="inspector",.axis=LAB_LAY_COLUMN,.w=((LabSize){LAB_SZ_FIXED,330,0,0}),.pad=16,.gap=8,.paint=LAB_PAINT_SURFACE,.flags=LAB_NODE_SCROLL_Y});
    lab_leaf(tree,(LabNodeSpec){.id="title",.text=long_text?"Extrude · a feature whose name is far too long for the inspector header":"Extrude · box wall",.ts={.size=20,.bold=true}});
    for(unsigned i=0;i<8;i++){lab_open(tree,(LabNodeSpec){.id="row",.idx=i,.axis=LAB_LAY_ROW,.gap=8,.cross=LAB_CROSS_CENTER});
        lab_leaf(tree,(LabNodeSpec){.id="l",.text=long_text?"Distance between the two faces":"Length",.w=LAB_GROW(1),.ts={.role=LAB_ROLE_MUTED}});
        lab_leaf(tree,(LabNodeSpec){.id="f",.w=LAB_PX(120),.h=LAB_PX(32),.paint=LAB_PAINT_FIELD});lab_close(tree);}
    lab_close(tree);
    lab_close(tree);
    lab_open(tree,(LabNodeSpec){.id="strip",.axis=LAB_LAY_ROW,.h=LAB_PX(84),.pad=12,.gap=8,.paint=LAB_PAINT_SECONDARY});
    for(unsigned i=0;i<3;i++){lab_open(tree,(LabNodeSpec){.id="card",.idx=i,.axis=LAB_LAY_COLUMN,.w=((LabSize){LAB_SZ_FIT,0,0,220}),.pad=8,.gap=4,.paint=LAB_PAINT_CARD,.flags=LAB_NODE_INTERACTIVE});
        lab_leaf(tree,text("t",long_text?"Lateral tip load with an unreasonably long title":"Axial compression",LAB_ROLE_TEXT));lab_leaf(tree,text("v","Holds ×29.5",LAB_ROLE_SUCCESS));lab_close(tree);}
    lab_leaf(tree,(LabNodeSpec){.id="gap",.w=LAB_GROW(1)});
    button("ask",0,"Ask a question");
    lab_close(tree);
    lab_close(tree);
    lab_layer_begin(tree,(LabLayerSpec){.layer=LAB_LAYER_HUD,.place=LAB_PLACE_INSIDE_BOTTOM,.anchor={236,44,w-236-330,h-44-44-84},.id="palette"});
    lab_open(tree,(LabNodeSpec){.id="palette",.axis=LAB_LAY_ROW,.pad=4,.gap=2,.paint=LAB_PAINT_HUD});
    const char *tools[]={"Sketch","Extrude","Revolve","Pattern","Measure"};for(unsigned i=0;i<5;i++){lab_open(tree,(LabNodeSpec){.id="tool",.idx=i,.padx=12,.pady=6,.paint=LAB_PAINT_SEGMENT,.flags=LAB_NODE_INTERACTIVE});lab_leaf(tree,text("t",tools[i],LAB_ROLE_TEXT));lab_close(tree);}
    lab_close(tree);lab_layer_end(tree);
    frame_end();
}
static void invariants_on_a_screen(void){
    const float sizes[][2]={{1024,640},{1280,800},{1440,900},{1920,1080},{2560,1440}};
    for(unsigned theme=1;theme<=2;theme++){
        lab_theme_set(theme==1?LAB_THEME_DARK:LAB_THEME_LIGHT,theme==1);
        for(unsigned s=0;s<5;s++)for(unsigned scale=1;scale<=2;scale++)for(unsigned hard=0;hard<2;hard++){
            LabTextLog log={0};lab_text_log_begin(&canvas,&log,(LabRect){0,sizes[s][1]-44,sizes[s][0],44});
            screen(sizes[s][0],sizes[s][1],(float)scale,hard);
            lab_text_log_end(&canvas);
            LabAudit au;lab_tree_audit(tree,&au);
            if(au.total){fprintf(stderr,"audit %.0fx%.0f scale %u hard %u:",sizes[s][0],sizes[s][1],scale,hard);for(unsigned i=0;i<au.first_count&&i<4;i++)fprintf(stderr," [%s %s]",lab_audit_name(au.first[i].kind),au.first[i].text);fputc('\n',stderr);}
            CHECK(au.total==0&&au.nodes>60&&au.texts>20&&!canvas.overflow);
            if(!(log.count>20&&log.cut==0&&log.outside_window==0&&log.under_reserved==0)){fprintf(stderr,"log %.0fx%.0f scale %u hard %u: n=%u cut=%u out=%u res=%u\n",sizes[s][0],sizes[s][1],scale,hard,log.count,log.cut,log.outside_window,log.under_reserved);for(unsigned i=0;i<log.count;i++)if(log.items[i].cut)fprintf(stderr,"  cut '%s' x=%.1f y=%.1f w=%.1f clip=%.1f,%.1f,%.1f,%.1f\n",log.items[i].text,log.items[i].x,log.items[i].y,log.items[i].w,log.items[i].clip.x,log.items[i].clip.y,log.items[i].clip.w,log.items[i].clip.h);}
            CHECK(log.count>20&&log.cut==0&&log.outside_window==0&&log.under_reserved==0);
            free(log.items);
        }
    }
}
static void gallery(void){
    /* the reference sheet: every component in its states, audited at every size and scale; exactly one primary button */
    const float sizes[][2]={{1024,640},{1280,800},{1920,1080},{2560,1440}};
    for(unsigned s=0;s<4;s++)for(unsigned scale=1;scale<=2;scale++){
        LabTextLog log={0};lab_text_log_begin(&canvas,&log,(LabRect){0,sizes[s][1]-44,sizes[s][0],44});
        frame_begin(sizes[s][0],sizes[s][1],44,(float)scale);lab_kit_gallery(tree);frame_end();lab_text_log_end(&canvas);
        LabAudit au;lab_tree_audit(tree,&au);
        if(au.total){fprintf(stderr,"gallery %.0fx%.0f scale %u:",sizes[s][0],sizes[s][1],scale);for(unsigned i=0;i<au.first_count&&i<4;i++)fprintf(stderr," [%s '%s']",lab_audit_name(au.first[i].kind),au.first[i].text);fputc('\n',stderr);}
        CHECK(au.total==0&&au.nodes>80&&au.texts>30&&log.cut==0);free(log.items);
    }
}
static void mutation_fixture(void){
    /* the audit must be able to fail: a child wider than its parent, overlapping siblings, a clipped text, a node below the status bar */
    frame_begin(400,300,44,1);
    lab_open(tree,(LabNodeSpec){.id="bad",.axis=LAB_LAY_ROW,.w=LAB_PX(100),.h=LAB_PX(30)});
    lab_leaf(tree,(LabNodeSpec){.id="a",.w=LAB_PX(80),.h=LAB_PX(20)});lab_leaf(tree,(LabNodeSpec){.id="b",.w=LAB_PX(80),.h=LAB_PX(20)});
    lab_close(tree);
    lab_open(tree,(LabNodeSpec){.id="low",.w=LAB_PX(50),.h=LAB_PX(50)});lab_close(tree);
    lab_leaf(tree,(LabNodeSpec){.id="cut",.h=LAB_PX(6),.text="Cut text",.ts={.role=LAB_ROLE_TEXT}});
    lab_tree_layout(tree);
    LabAudit au;lab_tree_audit(tree,&au);
    CHECK(au.counts[LAB_AUDIT_CHILD_ESCAPES]>0);CHECK(au.counts[LAB_AUDIT_TEXT_CUT]>0);CHECK(au.total>=2);
    frame_end();
    /* and the draw log sees a cut where text is drawn past its clip */
    LabTextLog log={0};lab_text_log_begin(&canvas,&log,(LabRect){0,256,400,44});canvas.clip=(LabRect){0,0,30,30};
    lab_text_size(&canvas,10,10,"A text that is much wider than its clip",(LabColor){1,1,1,1},14,LAB_FONT_UI);
    canvas.clip=(LabRect){0,0,400,300};lab_text_size(&canvas,10,270,"Under the status bar",(LabColor){1,1,1,1},14,LAB_FONT_UI);
    lab_text_log_end(&canvas);CHECK(log.cut>=1&&log.under_reserved==1);free(log.items);canvas.clip=(LabRect){0,0,400,300};
}
int main(void){
    lab_theme_set(LAB_THEME_DARK,true);
    CHECK(lab_canvas_init(&canvas,1<<20));tree=lab_tree_create();CHECK(tree);
    geometry();toolbar_centre();shrink_and_ellipsis();wrapping();scrolling();layers_and_input();legacy_widgets_respect_layers();pixel_grid();invariants_on_a_screen();gallery();mutation_fixture();
    CHECK(!lab_tree_overflowed(tree));
    lab_tree_destroy(tree);lab_canvas_destroy(&canvas);
    printf("PASS: layout engine, %d assertions (5 window sizes x 2 scales x 2 themes x 2 content sets audited)\n",checks);return 0;
}
