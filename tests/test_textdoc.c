/* Phase UI-4 step 3: the document model of the text pane (include/lab/textdoc.h) and the pane's geometry (include/lab/textpane.h). Editing, the caret and the selection, word and
   line moves, the indentation kept on Enter and taken back by Backspace, Tab and Shift-Tab, the grouping of undo and redo, invalid input, a replacement from outside that keeps the
   caret, a very long text (no 1 KB limit, the line index, an edit and its undo in the middle of megabytes), and the pane: wrapped rows, the caret and a click agree, keys move the
   caret, diagnostics and notes take their rows, nothing drawn is cut, the pane takes the press of a click that began on it. */
#include "lab/textdoc.h"
#include "lab/textpane.h"
#include "lab/readable.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
static int checks;
#define CHECK(x) do { checks++; if(!(x)) { fprintf(stderr,"FAIL %s:%d: %s\n",__FILE__,__LINE__,#x); exit(1); } } while(0)
static bool is(const LabTextDoc *d,const char *s){return !strcmp(lab_textdoc_text(d),s)&&lab_textdoc_length(d)==strlen(s);}
static void typing(LabTextDoc *d,const char *s){char one[2]={0};for(;*s;s++){one[0]=*s;CHECK(lab_textdoc_insert(d,one));}}

static void editing(void){
    LabTextDoc *d=lab_textdoc_create();CHECK(d);
    CHECK(is(d,"")&&lab_textdoc_lines(d)==1&&lab_textdoc_line_start(d,0)==0&&lab_textdoc_line_end(d,0)==0&&!lab_textdoc_can_undo(d));
    /* typing is grouped by words: "hi" and " yo" */
    typing(d,"hi yo");CHECK(is(d,"hi yo")&&lab_textdoc_cursor(d)==5);
    CHECK(lab_textdoc_undo(d)&&is(d,"hi")&&lab_textdoc_cursor(d)==2);CHECK(lab_textdoc_undo(d)&&is(d,""));CHECK(!lab_textdoc_undo(d));
    CHECK(lab_textdoc_redo(d)&&is(d,"hi"));CHECK(lab_textdoc_redo(d)&&is(d,"hi yo"));CHECK(!lab_textdoc_redo(d));
    /* a run of Backspace is one step; a move of the caret closes a group */
    CHECK(lab_textdoc_backspace(d,false)&&lab_textdoc_backspace(d,false)&&is(d,"hi "));CHECK(lab_textdoc_undo(d)&&is(d,"hi yo"));
    lab_textdoc_set_cursor(d,0,false);CHECK(lab_textdoc_delete(d,false)&&lab_textdoc_delete(d,false)&&is(d," yo"));CHECK(lab_textdoc_undo(d)&&is(d,"hi yo"));
    typing(d,"x");lab_textdoc_move(d,LAB_MOVE_DOC_END,false);typing(d,"z");CHECK(is(d,"xhi yoz"));CHECK(lab_textdoc_undo(d)&&is(d,"xhi yo"));CHECK(lab_textdoc_undo(d)&&is(d,"hi yo"));
    /* a new edit after an undo drops the redo branch */
    CHECK(lab_textdoc_cursor(d)==0);typing(d,"!");CHECK(is(d,"!hi yo")&&!lab_textdoc_can_redo(d));
    /* selection: replace, delete, copy */
    lab_textdoc_select(d,1,3);char *c=lab_textdoc_copy(d);CHECK(c&&!strcmp(c,"hi"));free(c);
    CHECK(lab_textdoc_insert(d,"HELLO")&&is(d,"!HELLO yo"));CHECK(lab_textdoc_undo(d)&&is(d,"!hi yo"));
    lab_textdoc_select_all(d);size_t lo,hi;lab_textdoc_selection(d,&lo,&hi);CHECK(lo==0&&hi==lab_textdoc_length(d));CHECK(lab_textdoc_backspace(d,false)&&is(d,""));CHECK(lab_textdoc_undo(d)&&lab_textdoc_length(d)>0);
    /* input is cleaned: no carriage return, no control character, a tab is two spaces; invalid UTF-8 changes nothing */
    lab_textdoc_select_all(d);CHECK(lab_textdoc_insert(d,"a\r\nb\tc\x01"));CHECK(is(d,"a\nb  c"));
    uint64_t r=lab_textdoc_revision(d);CHECK(!lab_textdoc_insert(d,"\xff\xfe")&&lab_textdoc_revision(d)==r&&is(d,"a\nb  c"));
    /* UTF-8: a codepoint is one step of the caret and of Backspace */
    lab_textdoc_select_all(d);CHECK(lab_textdoc_insert(d,"ν ≤ 3 °C"));lab_textdoc_move(d,LAB_MOVE_DOC_START,false);lab_textdoc_move(d,LAB_MOVE_RIGHT,false);CHECK(lab_textdoc_cursor(d)==2);
    lab_textdoc_move(d,LAB_MOVE_DOC_END,false);CHECK(lab_textdoc_backspace(d,false)&&lab_textdoc_backspace(d,false)&&is(d,"ν ≤ 3 "));
    lab_textdoc_set_cursor(d,1,false);CHECK(lab_textdoc_cursor(d)==0);   /* never inside a codepoint */
    lab_textdoc_destroy(d);
}
static void moves_and_indentation(void){
    LabTextDoc *d=lab_textdoc_create();CHECK(d);
    CHECK(lab_textdoc_insert(d,"static study \"S\": mesh 5 mm\n  force 2 kN down at top_face"));
    size_t end=lab_textdoc_length(d);CHECK(lab_textdoc_cursor(d)==end&&lab_textdoc_lines(d)==2&&lab_textdoc_line_of(d,end)==1);
    lab_textdoc_move(d,LAB_MOVE_WORD_LEFT,false);CHECK(!strcmp(lab_textdoc_text(d)+lab_textdoc_cursor(d),"top_face"));
    lab_textdoc_move(d,LAB_MOVE_WORD_LEFT,false);lab_textdoc_move(d,LAB_MOVE_WORD_LEFT,false);CHECK(!strncmp(lab_textdoc_text(d)+lab_textdoc_cursor(d),"down",4));
    lab_textdoc_move(d,LAB_MOVE_WORD_RIGHT,true);size_t lo,hi;lab_textdoc_selection(d,&lo,&hi);CHECK(hi-lo==4);
    /* Home goes to the text after the indentation, then to the column 0 */
    lab_textdoc_move(d,LAB_MOVE_LINE_START,false);size_t s1=lab_textdoc_line_start(d,1);CHECK(lab_textdoc_cursor(d)==s1+2);
    lab_textdoc_move(d,LAB_MOVE_LINE_START,false);CHECK(lab_textdoc_cursor(d)==s1);
    lab_textdoc_move(d,LAB_MOVE_LINE_END,false);CHECK(lab_textdoc_cursor(d)==end);
    /* Enter keeps the indentation; Backspace in it goes back one stop of two spaces */
    CHECK(lab_textdoc_newline(d));CHECK(!strcmp(lab_textdoc_text(d)+end,"\n  ")&&lab_textdoc_cursor(d)==end+3);
    typing(d,"  tolerance 1 mm");CHECK(lab_textdoc_newline(d)&&!strcmp(lab_textdoc_text(d)+lab_textdoc_length(d)-5,"\n    "));
    CHECK(lab_textdoc_backspace(d,false)&&!strcmp(lab_textdoc_text(d)+lab_textdoc_length(d)-3,"\n  "));CHECK(lab_textdoc_backspace(d,false)&&lab_textdoc_text(d)[lab_textdoc_length(d)-1]=='\n');
    /* the word around an offset, for a double click */
    lab_textdoc_word_at(d,4,&lo,&hi);CHECK(lo==0&&hi==6);
    /* Tab and Shift-Tab: every line of the selection, one step each, the lines stay selected */
    lab_textdoc_select_all(d);CHECK(lab_textdoc_insert(d,"a\n  b\nc"));lab_textdoc_select(d,0,lab_textdoc_length(d));
    CHECK(lab_textdoc_indent(d,false)&&is(d,"  a\n    b\n  c"));lab_textdoc_selection(d,&lo,&hi);CHECK(lo==0&&hi==lab_textdoc_length(d));
    CHECK(lab_textdoc_indent(d,true)&&is(d,"a\n  b\nc"));CHECK(lab_textdoc_indent(d,true)&&is(d,"a\nb\nc"));CHECK(!lab_textdoc_indent(d,true));
    CHECK(lab_textdoc_undo(d)&&is(d,"a\n  b\nc"));CHECK(lab_textdoc_undo(d)&&is(d,"  a\n    b\n  c"));
    lab_textdoc_set_cursor(d,0,false);CHECK(lab_textdoc_indent(d,false)&&!strncmp(lab_textdoc_text(d),"    a",5));   /* a caret: two spaces at the caret */
    lab_textdoc_destroy(d);
}
static void replacement(void){
    LabTextDoc *d=lab_textdoc_create();CHECK(d);
    CHECK(lab_textdoc_insert(d,"part \"A\"\n  t = 8 mm\nmaterial \"steel\""));lab_textdoc_set_cursor(d,lab_textdoc_line_start(d,1)+6,false);
    CHECK(lab_textdoc_can_undo(d));
    CHECK(lab_textdoc_replace(d,"part \"A\"\n  t = 10 mm\nmaterial \"steel\"\n"));
    CHECK(lab_textdoc_line_of(d,lab_textdoc_cursor(d))==1&&lab_textdoc_cursor(d)-lab_textdoc_line_start(d,1)==6);   /* same line, same column */
    CHECK(!lab_textdoc_can_undo(d));   /* the history's offsets no longer apply */
    lab_textdoc_set_cursor(d,lab_textdoc_line_end(d,2),false);CHECK(lab_textdoc_replace(d,"x"));CHECK(lab_textdoc_cursor(d)==1);   /* a line that is gone: the last line, clamped */
    CHECK(!lab_textdoc_replace(d,"\xc3"));CHECK(is(d,"x"));
    lab_textdoc_destroy(d);
}
static void long_text(void){
    /* six megabytes, a hundred thousand lines: no limit, the index answers, an edit in the middle and its undo are exact */
    enum { LINES=100000 };const char *row="  force 2 kN down at side 2 of \"Body\" (a line of sixty bytes)\n";size_t rl=strlen(row);
    char *big=malloc(rl*LINES+1);CHECK(big);for(size_t i=0;i<LINES;i++)memcpy(big+i*rl,row,rl);big[rl*LINES]=0;
    LabTextDoc *d=lab_textdoc_create();CHECK(d);clock_t t0=clock();
    CHECK(lab_textdoc_insert(d,big));CHECK(lab_textdoc_length(d)==rl*LINES&&lab_textdoc_lines(d)==LINES+1);
    for(size_t k=0;k<1000;k++){size_t line=(k*7919)%LINES;CHECK(lab_textdoc_line_start(d,line)==line*rl&&lab_textdoc_line_of(d,line*rl+5)==line&&lab_textdoc_line_end(d,line)==line*rl+rl-1);}
    size_t mid=(LINES/2)*rl+4;lab_textdoc_set_cursor(d,mid,false);for(unsigned i=0;i<50;i++){typing(d,"x");}
    CHECK(lab_textdoc_length(d)==rl*LINES+50&&lab_textdoc_line_of(d,mid+50)==LINES/2);
    CHECK(lab_textdoc_undo(d)&&lab_textdoc_length(d)==rl*LINES&&!memcmp(lab_textdoc_text(d),big,rl*LINES));
    lab_textdoc_select_all(d);char *all=lab_textdoc_copy(d);CHECK(all&&strlen(all)==rl*LINES);free(all);
    CHECK(lab_textdoc_backspace(d,false)&&lab_textdoc_length(d)==0&&lab_textdoc_undo(d)&&lab_textdoc_length(d)==rl*LINES);
    double seconds=(double)(clock()-t0)/CLOCKS_PER_SEC;CHECK(seconds<5);
    lab_textdoc_destroy(d);free(big);
    /* thousands of separate edits: the oldest are dropped, the newest stay undoable */
    d=lab_textdoc_create();CHECK(d);for(unsigned i=0;i<6000;i++){CHECK(lab_textdoc_insert(d,"\n"));}
    unsigned undone=0;while(lab_textdoc_undo(d))undone++;CHECK(undone>=3000&&undone<6000&&lab_textdoc_length(d)==6000-undone);
    printf("long text: %zu bytes, %zu lines, insert + index + edit + undo in %.3f s; %u of 6000 separate edits undoable\n",rl*LINES,(size_t)LINES+1,seconds,undone);
    lab_textdoc_destroy(d);
}
static void pane(void){
    CHECK(lab_font_acquire());
    LabCanvas canvas;CHECK(lab_canvas_init(&canvas,1<<20));LabUi ui;memset(&ui,0,sizeof ui);
    LabTextPane *p=lab_textpane_create(7400,LAB_TEXTPANE_READABLE,"Model text");CHECK(p);LabTextDoc *d=lab_textpane_doc(p);
    const char *text="# the part\npart \"L bracket\"\n  thickness = 8 mm\n  sketch \"L profile\" on XY: polygon (0, 0) (100 mm, 0) (100 mm, 10 mm) (10 mm, 10 mm) (10 mm, 50 mm) (0, 50 mm)\n"
        "  extrude \"Body\" from \"L profile\" by thickness\nmaterial \"steel\": density 7800 kg/m³, E 200 GPa, ν 0.3\nask \"light?\": mass ≤ 1 kg of \"L bracket\"\n";
    CHECK(lab_textdoc_replace(d,text));LabRect r={20,60,420,500};
    for(int frame=0;frame<2;frame++){
        LabTextLog log={0};lab_canvas_reset(&canvas,1280,800);canvas.scale=2;lab_text_log_begin(&canvas,&log,(LabRect){0,756,1280,44});lab_ui_begin(&ui);
        lab_textpane_draw(p,&ui,&canvas,r,1.0);lab_text_log_end(&canvas);lab_ui_end(&ui);
        CHECK(!log.cut&&!log.outside_window&&log.count>8);free(log.items);
    }
    size_t lines=lab_textdoc_lines(d),rows=lab_textpane_rows(p);CHECK(rows>lines);   /* the long sketch line wraps */
    /* the caret and a click agree, on every row */
    for(size_t off=0;off<lab_textdoc_length(d);off+=7){
        while(off<lab_textdoc_length(d)&&(lab_textdoc_text(d)[off]&0xc0)==0x80)off++;
        lab_textdoc_set_cursor(d,off,false);LabRect c;CHECK(lab_textpane_caret_rect(p,&c));
        size_t back=lab_textpane_offset_at(p,c.x+.5f,c.y+c.h*.5f);CHECK(back==off||(lab_textdoc_text(d)[off]=='\n'&&back==off));
    }
    /* a click that began on the pane is the pane's: the keyboard, then the caret where it was clicked */
    lab_textdoc_set_cursor(d,0,false);LabRect c;lab_textdoc_set_cursor(d,lab_textdoc_line_start(d,2)+4,false);CHECK(lab_textpane_caret_rect(p,&c));lab_textdoc_set_cursor(d,0,false);
    lab_ui_event(&ui,&(LabEvent){.kind=LAB_EVENT_MOVE,.x=c.x+1,.y=c.y+4});lab_ui_event(&ui,&(LabEvent){.kind=LAB_EVENT_DOWN,.button=0,.x=c.x+1,.y=c.y+4});
    lab_canvas_reset(&canvas,1280,800);lab_ui_begin(&ui);lab_textpane_draw(p,&ui,&canvas,r,2.0);CHECK(ui.claimed);lab_ui_end(&ui);
    lab_ui_event(&ui,&(LabEvent){.kind=LAB_EVENT_UP,.button=0,.x=c.x+1,.y=c.y+4});
    CHECK(lab_textpane_focused(p,&ui)&&lab_textdoc_cursor(d)==lab_textdoc_line_start(d,2)+4);
    /* keys: Down keeps the column, typing edits, Cmd-Z takes it back, Enter keeps the indentation */
    LabTextPaneResult res;size_t before=lab_textdoc_cursor(d);
    CHECK(lab_textpane_event(p,&ui,&(LabEvent){.kind=LAB_EVENT_KEY,.key=LAB_KEY_DOWN},&res)&&!res.edited);CHECK(lab_textdoc_line_of(d,lab_textdoc_cursor(d))==3&&lab_textdoc_cursor(d)-lab_textdoc_line_start(d,3)==before-lab_textdoc_line_start(d,2));
    CHECK(lab_textpane_event(p,&ui,&(LabEvent){.kind=LAB_EVENT_KEY,.key=LAB_KEY_UP},&res));CHECK(lab_textdoc_cursor(d)==before);
    CHECK(lab_textpane_event(p,&ui,&(LabEvent){.kind=LAB_EVENT_TEXT,.character='Q'},&res)&&res.edited);CHECK(lab_textdoc_text(d)[before]=='Q');
    CHECK(lab_textpane_event(p,&ui,&(LabEvent){.kind=LAB_EVENT_KEY,.key='Z',.ctrl=true},&res)&&res.edited);CHECK(!strcmp(lab_textdoc_text(d),text));
    lab_textdoc_set_cursor(d,lab_textdoc_line_end(d,2),false);CHECK(lab_textpane_event(p,&ui,&(LabEvent){.kind=LAB_EVENT_KEY,.key=LAB_KEY_ENTER},&res)&&res.enter&&res.edited);
    CHECK(!strncmp(lab_textdoc_text(d)+lab_textdoc_line_start(d,3),"  \n",3));
    CHECK(lab_textpane_event(p,&ui,&(LabEvent){.kind=LAB_EVENT_KEY,.key='A',.ctrl=true},&res));CHECK(lab_textpane_event(p,&ui,&(LabEvent){.kind=LAB_EVENT_KEY,.key='C',.ctrl=true},&res)&&res.clipboard&&strlen(res.clipboard)==lab_textdoc_length(d));free(res.clipboard);
    CHECK(lab_textpane_event(p,&ui,&(LabEvent){.kind=LAB_EVENT_KEY,.key='Z',.ctrl=true},&res));CHECK(!strcmp(lab_textdoc_text(d),text));
    CHECK(!lab_textpane_event(p,&ui,&(LabEvent){.kind=LAB_EVENT_KEY,.key='K',.ctrl=true},&res));   /* the window's own shortcuts pass */
    /* a diagnostic and a note take their rows; nothing is cut */
    LabTextDiagnostic g={.line=2,.column=14};snprintf(g.message,sizeof g.message,"a length needs a unit: \"8\" has none, write 8 mm");lab_textpane_set_diagnostics(p,&g,1);
    LabTextNote n={.line=6,.icon=LAB_ICON_CHECK,.role=LAB_ROLE_SUCCESS};snprintf(n.text,sizeof n.text,"meets · 1.6×");lab_textpane_set_notes(p,&n,1);
    LabTextLog log={0};lab_canvas_reset(&canvas,1280,800);canvas.scale=1;lab_text_log_begin(&canvas,&log,(LabRect){0,756,1280,44});lab_ui_begin(&ui);lab_textpane_draw(p,&ui,&canvas,r,3.0);lab_text_log_end(&canvas);lab_ui_end(&ui);
    CHECK(lab_textpane_rows(p)==rows+2);   /* the diagnostic has a row of its own; the note does not fit after its line at this width, it takes a row below */
    bool message=false,note=false;for(unsigned i=0;i<log.count;i++){if(strstr(log.items[i].text,"a length needs"))message=true;if(strstr(log.items[i].text,"meets"))note=true;}
    CHECK(message&&note&&!log.cut&&!log.outside_window);free(log.items);
    /* a wider pane: the note fits after its line */
    log=(LabTextLog){0};lab_canvas_reset(&canvas,1280,800);lab_text_log_begin(&canvas,&log,(LabRect){0,756,1280,44});lab_ui_begin(&ui);lab_textpane_draw(p,&ui,&canvas,(LabRect){20,60,900,500},3.5);lab_text_log_end(&canvas);lab_ui_end(&ui);
    CHECK(!log.cut&&!log.outside_window);free(log.items);size_t wide=lab_textpane_rows(p);
    lab_textpane_set_notes(p,NULL,0);lab_textpane_set_diagnostics(p,NULL,0);lab_canvas_reset(&canvas,1280,800);lab_ui_begin(&ui);lab_textpane_draw(p,&ui,&canvas,(LabRect){20,60,900,500},3.6);lab_ui_end(&ui);
    CHECK(lab_textpane_rows(p)+1==wide);lab_textpane_set_notes(p,&n,1);lab_textpane_set_diagnostics(p,&g,1);
    /* a narrow pane, scrolled: nothing cut */
    lab_textpane_set_scroll(p,37);log=(LabTextLog){0};lab_canvas_reset(&canvas,1280,800);lab_text_log_begin(&canvas,&log,(LabRect){0,756,1280,44});lab_ui_begin(&ui);lab_textpane_draw(p,&ui,&canvas,(LabRect){20,60,260,180},4.0);lab_text_log_end(&canvas);lab_ui_end(&ui);
    CHECK(!log.cut&&!log.outside_window&&lab_textpane_scroll(p)==37);free(log.items);
    /* changed lines glow, then the mark goes */
    lab_textpane_mark_changed(p,1,10.0);CHECK(lab_textpane_changed_count(p,11.0)==1&&lab_textpane_changed_count(p,30.0)==0);
    lab_textpane_destroy(p);lab_canvas_destroy(&canvas);lab_font_release();
}
/* UI-4 step 4a: folding, a view state of the pane. The structure comes from the readable layer (lab_readable_lines): the detail lines of the bracket are folded behind their
   phrase by default; the text, its undo and the round trip are untouched; the caret or a diagnostic in a folded block opens it, and it folds again when they leave; an
   explicit choice follows its line through edits; Enter and the arrows go around hidden details; the marker and the keys open and fold. */
static const char *const bracket=
    "# the part\npart \"L bracket\"\n  thickness = 8 mm\n  sketch \"L profile\" on XY: polygon (0, 0) (100 mm, 0) (100 mm, 10 mm) (10 mm, 10 mm) (10 mm, 50 mm) (0, 50 mm)\n"
    "  extrude \"Body\" from \"L profile\" by thickness\nmaterial \"steel\": density 7800 kg/m³, E 200 GPa, ν 0.3\n  expansion 0.000012 1/K\n  reference_temperature 20 °C\n"
    "  provenance \"handbook values\"\n# how it is held and loaded\nstatic study \"Does it hold\": mesh 5 mm\n  region \"L bracket\" in \"steel\" at 20 °C\n  fixed left face of \"L bracket\"\n"
    "    tolerance 0.001 mm\n  force 2 kN down at side 2 of \"Body\"\n    tolerance 0.001 mm\n  convergence \"mesh check\": mesh 10 mm, 3 levels, ratio 2, metric 0\n    duration 1 s\n"
    "    absolute_tolerance 1e-9\n    relative_tolerance 0.03\n# what we want to know\nask \"light enough?\": mass ≤ 1 kg of \"L bracket\"\n";
static const LabProject *fold_project;
static void owners(void *user,const char *text,size_t lines,int *owner){
    (void)user;LabReadableLine *l=calloc(lines?lines:1,sizeof *l);CHECK(l);size_t n=lab_readable_lines(fold_project,text,l,lines);
    for(size_t i=0;i<lines&&i<n;i++)owner[i]=l[i].kind==LAB_LINE_DETAIL?l[i].owner:-1;free(l);
}
static size_t line_of(const LabTextDoc *d,const char *needle){const char *t=lab_textdoc_text(d),*at=strstr(t,needle);CHECK(at);return lab_textdoc_line_of(d,(size_t)(at-t));}
static void draw(LabTextPane *p,LabUi *ui,LabCanvas *c,double now,LabTextLog *log){lab_canvas_reset(c,1440,900);c->scale=1;if(log){*log=(LabTextLog){0};lab_text_log_begin(c,log,(LabRect){0,900,1440,0});}lab_ui_begin(ui);lab_textpane_draw(p,ui,c,(LabRect){0,80,1200,800},now);if(log)lab_text_log_end(c);lab_ui_end(ui);}
static void folding(void){
    /* the project of the text, made from it */
    LabEditor *e=lab_editor_create();CHECK(e);LabReadableReport rep;LabEditor *draft=lab_readable_apply(e,bracket,LAB_DEPTH_DETAIL,&rep);
    if(!draft)fprintf(stderr,"%s\n",rep.diagnostic_count?rep.diagnostic[0].message:"?");CHECK(draft);CHECK(!lab_editor_publish(e,draft,lab_project_revision(lab_project(e))).code);lab_editor_destroy(draft);fold_project=lab_project(e);
    /* the structure */
    LabReadableLine l[32];size_t n=lab_readable_lines(fold_project,bracket,l,32);CHECK(n==23);   /* 22 lines and the empty one after the last line break */
    CHECK(l[5].kind==LAB_LINE_RECORD&&!strcmp(l[5].record,"material")&&l[5].live==0);
    CHECK(l[6].kind==LAB_LINE_DETAIL&&l[6].owner==5&&l[7].owner==5&&l[8].owner==5);
    CHECK(l[11].kind==LAB_LINE_RECORD&&!strcmp(l[11].record,"structural.region")&&l[12].kind==LAB_LINE_RECORD&&!strcmp(l[12].record,"structural.bc")&&l[12].live==0&&l[14].live==0&&!strcmp(l[14].record,"structural.load"));
    CHECK(l[13].kind==LAB_LINE_DETAIL&&l[13].owner==12&&l[15].owner==14&&l[17].owner==16&&l[19].owner==16);
    CHECK(l[0].kind==LAB_LINE_COMMENT&&l[2].kind==LAB_LINE_RECORD&&!strcmp(l[2].record,"parameter")&&l[3].kind==LAB_LINE_RECORD&&!strcmp(l[3].record,"feature"));
    /* the pane: the eight detail lines are hidden, the text is the same */
    CHECK(lab_font_acquire());LabCanvas canvas;CHECK(lab_canvas_init(&canvas,1<<20));LabUi ui;memset(&ui,0,sizeof ui);LabTextLog log;
    LabTextPane *p=lab_textpane_create(7400,LAB_TEXTPANE_READABLE,"Model text");CHECK(p);LabTextDoc *d=lab_textpane_doc(p);CHECK(lab_textdoc_replace(d,bracket));
    lab_textpane_set_folding(p,owners,NULL);
    size_t mat=line_of(d,"material \"steel\""),fixed=line_of(d,"fixed left"),tol=fixed+1,conv=line_of(d,"convergence");
    CHECK(lab_textpane_hidden_lines(p)==8&&lab_textpane_folded(p,mat)&&lab_textpane_details(p,mat)==3&&lab_textpane_folded(p,fixed)&&lab_textpane_details(p,conv)==3&&lab_textpane_line_hidden(p,tol));
    CHECK(!strcmp(lab_textdoc_text(d),bracket)&&!lab_textdoc_can_undo(d));
    draw(p,&ui,&canvas,1.0,&log);CHECK(!log.cut&&!log.outside_window);free(log.items);
    size_t rows=lab_textpane_rows(p);LabRect marker;CHECK(lab_textpane_fold_marker(p,mat,&marker)&&marker.w>20&&lab_textpane_fold_marker(p,fixed,&marker));
    /* the round trip of the text the pane shows folded: nothing to apply */
    LabEditor *again=lab_readable_apply(e,lab_textdoc_text(d),LAB_DEPTH_DETAIL,&rep);CHECK(again&&!rep.created&&!rep.edited&&!rep.deleted);lab_editor_destroy(again);
    /* every block open, and folded again */
    lab_textpane_unfold_all(p,true);CHECK(lab_textpane_hidden_lines(p)==0);draw(p,&ui,&canvas,1.1,NULL);CHECK(lab_textpane_rows(p)==rows+8);
    lab_textpane_unfold_all(p,false);CHECK(lab_textpane_hidden_lines(p)==8);
    /* the caret in a folded detail (an undo, a move) opens its block; it folds again when the caret leaves it, or when the pane loses the keyboard */
    lab_textpane_focus(p,&ui);lab_textdoc_set_cursor(d,lab_textdoc_line_start(d,tol)+4,false);CHECK(!lab_textpane_line_hidden(p,tol)&&!lab_textpane_folded(p,fixed));
    lab_textdoc_set_cursor(d,0,false);CHECK(lab_textpane_line_hidden(p,tol));
    lab_textdoc_set_cursor(d,lab_textdoc_line_start(d,tol),false);CHECK(!lab_textpane_line_hidden(p,tol));ui.focus=0;draw(p,&ui,&canvas,1.2,NULL);CHECK(lab_textpane_line_hidden(p,tol));
    /* a diagnostic on a folded detail opens its block while it is there */
    lab_textdoc_set_cursor(d,0,false);LabTextDiagnostic g={.line=tol,.column=4};snprintf(g.message,sizeof g.message,"a problem");lab_textpane_set_diagnostics(p,&g,1);CHECK(!lab_textpane_line_hidden(p,tol));
    lab_textpane_set_diagnostics(p,NULL,0);CHECK(lab_textpane_line_hidden(p,tol));
    /* an explicit choice follows its line: a line written above it moves it down */
    lab_textpane_set_fold(p,mat,true);CHECK(!lab_textpane_folded(p,mat));lab_textpane_focus(p,&ui);lab_textdoc_set_cursor(d,0,false);CHECK(lab_textdoc_insert(d,"# a note\n"));
    CHECK(!lab_textpane_folded(p,mat+1)&&lab_textpane_details(p,mat+1)==3&&lab_textpane_folded(p,fixed+1));CHECK(lab_textdoc_undo(d)&&!strcmp(lab_textdoc_text(d),bracket));
    lab_textpane_set_fold(p,mat,false);CHECK(lab_textpane_folded(p,mat));
    /* Right at the end of a folded line goes past its hidden details; Enter there writes the new line after them, at the owner's indentation */
    LabTextPaneResult res;lab_textdoc_set_cursor(d,lab_textdoc_line_end(d,mat),false);CHECK(lab_textpane_event(p,&ui,&(LabEvent){.kind=LAB_EVENT_KEY,.key=LAB_KEY_RIGHT},&res));
    CHECK(lab_textdoc_cursor(d)==lab_textdoc_line_start(d,mat+4)&&lab_textpane_folded(p,mat));
    lab_textdoc_set_cursor(d,lab_textdoc_line_end(d,fixed),false);CHECK(lab_textpane_event(p,&ui,&(LabEvent){.kind=LAB_EVENT_KEY,.key=LAB_KEY_ENTER},&res)&&res.enter);
    CHECK(strstr(lab_textdoc_text(d),"  fixed left face of \"L bracket\"\n    tolerance 0.001 mm\n  \n  force")&&lab_textpane_folded(p,fixed));
    CHECK(lab_textdoc_undo(d)&&!strcmp(lab_textdoc_text(d),bracket));
    /* Cmd-Alt-] opens the block of the caret, Cmd-Alt-[ folds it; a click on the marker opens it */
    lab_textdoc_set_cursor(d,lab_textdoc_line_start(d,mat),false);CHECK(lab_textpane_event(p,&ui,&(LabEvent){.kind=LAB_EVENT_KEY,.key=']',.ctrl=true,.alt=true},&res)&&!lab_textpane_folded(p,mat));
    CHECK(lab_textpane_event(p,&ui,&(LabEvent){.kind=LAB_EVENT_KEY,.key='[',.ctrl=true,.alt=true},&res)&&lab_textpane_folded(p,mat));
    draw(p,&ui,&canvas,1.3,NULL);CHECK(lab_textpane_fold_marker(p,fixed,&marker));
    ui.clicked=true;ui.down=true;ui.click_x=ui.mouse_x=marker.x+marker.w*.5f;ui.click_y=ui.mouse_y=marker.y+marker.h*.5f;draw(p,&ui,&canvas,1.4,NULL);ui.down=false;
    CHECK(!lab_textpane_folded(p,fixed)&&!strcmp(lab_textdoc_text(d),bracket));
    lab_textpane_destroy(p);lab_canvas_destroy(&canvas);lab_font_release();lab_editor_destroy(e);
}
/* UI-4 step 4b: who changed a line (the word in the gutter of the first line of a run, the tooltip over any of its lines, gone with the mark), a read-only pane (an agent's
   proposal: it can be read, moved through and copied, never edited) and the lines of a diff (added and removed, their own numbers and signs). */
static bool logged(const LabTextLog *log,const char *text){for(unsigned i=0;i<log->count;i++)if(!strcmp(log->items[i].text,text))return true;return false;}
static void attribution_and_diff(void){
    CHECK(lab_font_acquire());LabCanvas canvas;CHECK(lab_canvas_init(&canvas,1<<20));LabUi ui;memset(&ui,0,sizeof ui);LabTextLog log;
    LabTextPane *p=lab_textpane_create(7400,LAB_TEXTPANE_READABLE,"Model text");CHECK(p);LabTextDoc *d=lab_textpane_doc(p);
    CHECK(lab_textdoc_replace(d,"part \"L bracket\"\n  thickness = 12 mm\n  sketch \"L profile\" on XY: rectangle (0, 0) size (100 mm, 10 mm)\n  extrude \"Body\" from \"L profile\" by thickness\nmaterial \"steel\"\n"));
    const char *tip="GPT — declared by the client, not verified · its proposal, accepted by you";
    for(size_t l=1;l<=3;l++)lab_textpane_mark_changed_by(p,l,10.0,"GPT",tip);
    lab_textpane_mark_changed_by(p,4,10.0,"undo","Undo");lab_textpane_mark_changed(p,0,10.0);
    char who[40],t[200];CHECK(lab_textpane_changed_by(p,2,10.5,who,sizeof who,t,sizeof t)&&!strcmp(who,"GPT")&&!strcmp(t,tip));
    CHECK(lab_textpane_changed_by(p,4,10.5,who,sizeof who,t,sizeof t)&&!strcmp(who,"undo"));
    CHECK(!lab_textpane_changed_by(p,0,10.5,who,sizeof who,NULL,0));   /* marked, but no path said who: "Changed elsewhere" */
    draw(p,&ui,&canvas,10.5,&log);CHECK(!log.cut&&!log.outside_window&&logged(&log,"GPT")&&logged(&log,"undo"));
    CHECK(!logged(&log,"2")&&logged(&log,"3")&&logged(&log,"1"));   /* the word stands in place of the number of the first line of the run; the others keep theirs */
    free(log.items);
    LabRect box;CHECK(lab_textpane_author_rect(p,1,&box)&&lab_textpane_author_rect(p,4,&box)&&!lab_textpane_author_rect(p,2,&box)&&!lab_textpane_author_rect(p,0,&box));
    /* the tooltip over the gutter of any line of the run */
    LabRect first;CHECK(lab_textpane_author_rect(p,1,&first));ui.mouse_x=first.x+4;ui.mouse_y=first.y+first.h*1.5f;   /* the gutter of the next line, same author */
    lab_canvas_reset(&canvas,1440,900);canvas.scale=1;lab_ui_begin(&ui);lab_textpane_draw(p,&ui,&canvas,(LabRect){0,80,1200,800},10.6);CHECK(!strcmp(ui.tooltip,tip));lab_ui_end(&ui);
    ui.mouse_x=first.x+4;ui.mouse_y=first.y-first.h*.5f;lab_canvas_reset(&canvas,1440,900);lab_ui_begin(&ui);lab_textpane_draw(p,&ui,&canvas,(LabRect){0,80,1200,800},10.6);CHECK(!strcmp(ui.tooltip,"Changed elsewhere"));lab_ui_end(&ui);
    /* the marks go after nine seconds, the numbers come back */
    CHECK(!lab_textpane_changed_by(p,2,19.5,who,sizeof who,NULL,0));draw(p,&ui,&canvas,19.5,&log);CHECK(logged(&log,"2")&&!logged(&log,"GPT"));free(log.items);CHECK(!lab_textpane_author_rect(p,1,&box));
    /* an edit by the person clears the marks: the lines are theirs now */
    lab_textpane_mark_changed_by(p,1,20.0,"GPT",tip);lab_textpane_focus(p,&ui);LabTextPaneResult res;CHECK(lab_textpane_event(p,&ui,&(LabEvent){.kind=LAB_EVENT_TEXT,.character='x'},&res)&&res.edited);
    CHECK(!lab_textpane_changed_by(p,1,20.1,who,sizeof who,NULL,0));CHECK(lab_textpane_event(p,&ui,&(LabEvent){.kind=LAB_EVENT_KEY,.key='Z',.ctrl=true},&res));
    /* read-only: typing, Backspace, Enter, Cmd-X, Cmd-V and undo change nothing; the arrows move, Cmd-C copies */
    lab_textpane_set_readonly(p,true);char *before=strdup(lab_textdoc_text(d));lab_textdoc_set_cursor(d,3,false);
    CHECK(lab_textpane_event(p,&ui,&(LabEvent){.kind=LAB_EVENT_TEXT,.character='q'},&res)&&!res.edited);
    CHECK(lab_textpane_event(p,&ui,&(LabEvent){.kind=LAB_EVENT_KEY,.key=LAB_KEY_BACKSPACE},&res)&&!res.edited);
    CHECK(lab_textpane_event(p,&ui,&(LabEvent){.kind=LAB_EVENT_KEY,.key=LAB_KEY_ENTER},&res)&&!res.edited&&!res.enter);
    CHECK(lab_textpane_event(p,&ui,&(LabEvent){.kind=LAB_EVENT_KEY,.key='X',.ctrl=true},&res)&&!res.edited&&!res.clipboard);
    CHECK(!lab_textpane_paste(p,&ui,"pasted"));CHECK(!strcmp(lab_textdoc_text(d),before));
    CHECK(lab_textpane_event(p,&ui,&(LabEvent){.kind=LAB_EVENT_KEY,.key=LAB_KEY_RIGHT},&res)&&lab_textdoc_cursor(d)==4);
    lab_textdoc_select(d,0,4);CHECK(lab_textpane_event(p,&ui,&(LabEvent){.kind=LAB_EVENT_KEY,.key='C',.ctrl=true},&res)&&res.clipboard&&!strcmp(res.clipboard,"part"));free(res.clipboard);
    free(before);lab_textpane_set_readonly(p,false);
    /* a diff: the lines of the live text keep their numbers, an added line has none; + and − in the gutter */
    CHECK(lab_textdoc_replace(d,"part \"L bracket\"\n  thickness = 10 mm\n  thickness = 12 mm\nmaterial \"steel\"\n"));
    const unsigned char kind[]={LAB_DIFF_SAME,LAB_DIFF_REMOVED,LAB_DIFF_ADDED,LAB_DIFF_SAME,LAB_DIFF_SAME};const unsigned number[]={1,2,0,3,4};
    lab_textpane_set_diff(p,kind,number,5);draw(p,&ui,&canvas,30.0,&log);
    CHECK(!log.cut&&logged(&log,"+")&&logged(&log,"\xE2\x88\x92")&&logged(&log,"1")&&logged(&log,"2")&&logged(&log,"3")&&!logged(&log,"5"));free(log.items);
    lab_textpane_set_diff(p,NULL,NULL,0);draw(p,&ui,&canvas,30.1,&log);CHECK(logged(&log,"5")&&!logged(&log,"+"));free(log.items);
    lab_textpane_destroy(p);lab_canvas_destroy(&canvas);lab_font_release();
}
int main(void){
    editing();moves_and_indentation();replacement();long_text();pane();folding();attribution_and_diff();
    printf("PASS text pane: editing, selection, word and line moves, indentation, undo groups, replacement, very long text, wrapped rows, caret and click, keys, diagnostics and notes, folding as a view state, who changed a line, read-only, a diff (%d assertions)\n",checks);
    return 0;
}
