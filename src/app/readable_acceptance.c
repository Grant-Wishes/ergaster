#include "readable_ui.h"
#include "results.h"
#include "questions.h"
#include "lab/utf8.h"
#include "lab/agent.h"
#include "agent_ui.h"
#include <inttypes.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* Native acceptance of the two-pane screen (UI-4 steps 3 and 4a), on the real window: a new empty project; the bracket of the mockup typed into the text pane line by line, as a person
   types it (Enter keeps the indentation, Backspace goes back one stop), applied on the pauses; the 3D part appears; a typo becomes a diagnostic and leaves the model as it was;
   Cmd-Z in the pane takes it back; ⋯ and + open; ▶ runs structural studies in the background and the verdicts land at the end of the ask lines; a change made elsewhere (as an agent
   would) re-renders the text with a glow; an unapplied edit in the block that changed shows the banner instead of being overwritten; the chapters stay one click away. It holds the
   window at each of those moments (LAB_ACCEPTANCE_HOLD_DIR: tools/mac_window_shots.py takes the screenshots there). */
static const char *const bracket[]={
    "# the part",
    "part \"L bracket\"",
    "  thickness = 8 mm",
    "  sketch \"L profile\" on XY: polygon (0, 0) (100 mm, 0) (100 mm, 10 mm) (10 mm, 10 mm) (10 mm, 50 mm) (0, 50 mm)",
    "  extrude \"Body\" from \"L profile\" by thickness",
    "material \"steel\": density 7800 kg/m³, E 200 GPa, ν 0.3",
    "  expansion 0.000012 1/K",
    "  reference_temperature 20 °C",
    "  provenance \"handbook values\"",
    "# how it is held and loaded",
    "static study \"Does it hold\": T10, mesh 5 mm",
    "  region \"L bracket\" in \"steel\" at 20 °C",
    "  fixed left face of \"L bracket\"",
    "    tolerance 0.001 mm",
    "  force 120 N down at side 2 of \"Body\"",
    "    tolerance 0.001 mm",
    "  convergence \"mesh check\": mesh 16 mm, 3 levels, ratio 2, metric 0",
    "    duration 1 s",
    "    absolute_tolerance 1e-9",
    "    relative_tolerance 0.03",
    "# what we want to know",
    "ask \"how much does it bend?\": displacement ≤ 0.5 mm of \"L bracket\" from \"Does it hold\" with evidence \"mesh check\"",
    "ask \"light enough?\": mass ≤ 1 kg of \"L bracket\"",
};
const char *const *lab_readable_bracket_demo(size_t *lines){
    *lines=sizeof bracket/sizeof *bracket;return bracket;
}
static void check(LabApp *a,bool ok,const char *message){a->acceptance_checks++;printf("%s readable acceptance: %s\n",ok?"PASS":"FAIL",message);if(!ok)a->failed=true;}
static void key(LabApp *a,int k,bool ctrl,bool shift){lab_app_event(a,&(LabEvent){.kind=LAB_EVENT_KEY,.key=k,.ctrl=ctrl,.shift=shift});}
static void type(LabApp *a,const char *s){size_t n=strlen(s);for(size_t i=0;i<n;){uint32_t cp;size_t b=lab_utf8_decode(s+i,n-i,&cp);if(!b)break;lab_app_event(a,&(LabEvent){.kind=LAB_EVENT_TEXT,.character=cp});i+=b;}}
static unsigned indent_of(const char *s){unsigned n=0;while(s[n]==' ')n++;return n;}
static LabTextDoc *doc(LabApp *a){return lab_textpane_doc(lab_readable_pane(a,0));}
static bool has(LabApp *a,const char *s){return strstr(lab_textdoc_text(doc(a)),s)!=NULL;}
static LabId study_named(LabApp *a,const char *name){const LabProject *p=lab_project(a->editor);for(size_t i=0;i<lab_structural_study_count(p);i++)if(!strcmp(lab_structural_study_at(p,i)->name,name))return lab_structural_study_at(p,i)->id;return 0;}

static long line_with(LabApp *a,const char *needle){const LabTextDoc *d=doc(a);const char *t=lab_textdoc_text(d),*at=strstr(t,needle);return at?(long)lab_textdoc_line_of(d,(size_t)(at-t)):-1;}
static unsigned count_of(LabApp *a,const char *needle){unsigned n=0;for(const char *t=lab_textdoc_text(doc(a));(t=strstr(t,needle))!=NULL;t++)n++;return n;}
static void press(LabApp *a,float x,float y,bool down){lab_app_event(a,&(LabEvent){.kind=LAB_EVENT_MOVE,.x=x,.y=y});lab_app_event(a,&(LabEvent){.kind=down?LAB_EVENT_DOWN:LAB_EVENT_UP,.button=0,.x=x,.y=y});}


/* UI-4 step 4b: an agent in this process, through the same JSON-RPC an external client sends to the socket (tests/fixtures/agent/task_agent.py does the same over the socket) */
static char agent_reply[LAB_AGENT_RESPONSE_BYTES];
static const char *agent_call(LabApp *a,const char *session,const char *name,const char *arguments){
    char req[2048];snprintf(req,sizeof req,"{\"jsonrpc\":\"2.0\",\"id\":1,\"method\":\"tools.call\",\"params\":{\"api_version\":2,\"session\":\"%s\",\"name\":\"%s\",\"arguments\":%s}}",session,name,arguments);
    lab_agent_request(lab_app_agent_host(a),req,agent_reply,sizeof agent_reply);return agent_reply;
}
static bool agent_open(LabApp *a,char token[33],const char *model){
    char req[512];snprintf(req,sizeof req,"{\"jsonrpc\":\"2.0\",\"id\":1,\"method\":\"session.create\",\"params\":{\"api_version\":2,\"goal\":\"make the bracket stiffer\",\"model\":\"%s\",\"permissions\":63}}",model);
    lab_agent_request(lab_app_agent_host(a),req,agent_reply,sizeof agent_reply);const char *at=strstr(agent_reply,"\"session\":\"");if(!at)return false;memcpy(token,at+11,32);token[32]=0;
    return !strstr(agent_call(a,token,"draft.create","{}"),"\"error\"");
}
static LabId parameter_named(LabApp *a,const char *name){const LabProject *p=lab_project(a->editor);for(size_t i=0;i<lab_parameter_count(p);i++)if(!strcmp(lab_parameter_at(p,i)->name,name))return lab_parameter_at(p,i)->id;return 0;}
static bool no_edit_message(LabApp *a,double startup_warning){
    char said[200];LabColor color;lab_readable_bottom_line(a,said,sizeof said,&color);
    const struct LabReadableUi *r=a->readable;
    return !said[0]||(startup_warning&&r->said_at==startup_warning&&r->said_error&&!strcmp(said,r->said));
}
/* A mesh target can have the same value as a proposed thickness. Check
   both the live parameter and the line the person sees, before and after Reject. */
static bool kept_thickness(LabApp *a){
    LabQuantity q={0};
    return !lab_parameter_value(lab_project(a->editor),parameter_named(a,"thickness"),&q).code&&
        fabs(q.value-.014)<1e-12&&has(a,"thickness = 14 mm")&&!has(a,"thickness = 16 mm");
}

static bool marked_by(LabApp *a,const char *needle,const char *who,char *tooltip,size_t capacity){long l=line_with(a,needle);char w[40];return l>=0&&lab_textpane_changed_by(lab_readable_pane(a,0),(size_t)l,lab_monotonic_seconds(),w,sizeof w,tooltip,capacity)&&!strcmp(w,who);}

/* UI-4 step 4e, on the real window and a new project: + → Profile (sketch), the plane XY, a rectangle drawn with two clicks, a line started to show the snap and its guides
   (Esc ends it), a dimension that makes the width 64 mm, a fillet of 8 mm on a corner, Done (the text shows the sketch in phrases, one undo step), Extrude 10 mm; a second sketch
   on the top face (an offset plane, the rest of the model dimmed), a circle of radius 6 mm typed, Done, Cut through: the text and the volume exactly; "edit sketch" at the end of
   the sketch's line opens it again. Holds for tmp/ui4e. */
static LabSketchSession *sketch_of(LabApp *a){return &a->readable->sketch;}
static bool sketch_point(LabApp *a,double x_mm,double y_mm,float *x,float *y){return lab_readable_sketch_screen(a,(LabVec2){x_mm*1e-3,y_mm*1e-3},x,y);}
static double volume_of(LabApp *a){const LabProject *p=lab_project(a->editor);for(size_t i=0;i<lab_entity_count(p);i++){LabMeasurements m;if(!lab_cad_measure(a->cad,lab_entity_at(p,i)->id,&m).code&&m.bodies)return m.volume;}return 0;}
static bool sketch_acceptance(LabApp *a,double now){
    static char sketch_path[96];
    static unsigned st,pause;static double t0;static float gx,gy;static uint64_t revision;LabSketchSession *s=sketch_of(a);struct LabReadableUi *r=a->readable;
    if(pause){pause--;return false;}
#define SNEXT() do{st++;t0=now;pause=1;}while(0)
#define SWAIT(cond,limit,msg) do{if(!(cond)){if(now-t0<(limit))return false;check(a,false,msg);return false;}}while(0)
    double area0=64*40-(1-LAB_PI/4)*64;
    switch(st){
    case 0:{a->saved_serial=lab_editor_content_serial(a->editor);if(!lab_acceptance_project(sketch_path,false,false)){check(a,false,"private sketch path");return false;}LabEditor *e=lab_editor_create();LabResult sv=e?lab_save(e,sketch_path):(LabResult){.code=LAB_OOM};lab_editor_destroy(e);
        LabResult rr=!sv.code?lab_app_open_project(a,sketch_path):(LabResult){.code=LAB_IO};check(a,!rr.code,"a new empty project for the sketch mode");
        if(!lab_readable_active(a))lab_app_open_simple(a);lab_theme_set(LAB_THEME_LIGHT,false);a->camera=lab_camera_default();lab_ui_clear_focus(&a->ui);SNEXT();pause=3;break;}
    case 1:lab_acceptance_control(a,"Add",0);SNEXT();break;
    case 2:check(a,lab_ui_find(&a->ui,"Profile (sketch)",0,&(LabRect){0}),"+ → Shapes → Profile (sketch)");lab_acceptance_control(a,"Profile (sketch)",0);SNEXT();pause=2;break;
    case 3:{check(a,s->stage==SKETCH_PLANE&&lab_ui_find(&a->ui,"XY",0,&(LabRect){0})&&lab_ui_find(&a->ui,"Cancel sketch",0,&(LabRect){0}),"the plane first: XY, XZ, YZ, a plane of the part, or a flat face");
        LabRect xy;if(lab_ui_find(&a->ui,"XY",0,&xy))lab_app_event(a,&(LabEvent){.kind=LAB_EVENT_MOVE,.x=xy.x+xy.w*.5f,.y=xy.y+xy.h*.5f});SNEXT();pause=2;break;}
    case 4:SWAIT(!s->easing,5,"an empty model: the camera eases to the three planes");lab_acceptance_hold(a,"ui4e-s1-plane");lab_acceptance_control(a,"XY",0);SNEXT();break;
    case 5:SWAIT(s->stage==SKETCH_DRAW&&!s->easing,5,"the camera eases to look straight at XY");
        check(a,fabs(a->camera.pitch-LAB_PI/2)<1e-3&&a->camera.orthographic,"it looks straight at the plane, orthographic");
        check(a,lab_ui_find(&a->ui,"Line",0,&(LabRect){0})&&lab_ui_find(&a->ui,"Rectangle",0,&(LabRect){0})&&lab_ui_find(&a->ui,"Fillet",0,&(LabRect){0})&&lab_ui_find(&a->ui,"Dimension",0,&(LabRect){0})&&lab_ui_find(&a->ui,"Construction",0,&(LabRect){0})&&lab_ui_find(&a->ui,"Done",0,&(LabRect){0}),
            "a bar of round buttons: line, rectangle, circle, arc, fillet, chamfer, dimension, construction, Done");
        lab_acceptance_control(a,"Rectangle",0);SNEXT();break;
    case 6:check(a,s->tool==TOOL_RECT&&sketch_point(a,0,0,&gx,&gy),"the rectangle tool, the origin on the screen");press(a,gx,gy,true);SNEXT();pause=0;break;
    case 7:press(a,gx,gy,false);SNEXT();break;
    case 8:check(a,s->clicks==1,"the first corner");sketch_point(a,60,40,&gx,&gy);press(a,gx,gy,true);SNEXT();pause=0;break;
    case 9:press(a,gx,gy,false);SNEXT();break;
    case 10:{check(a,s->acts==1&&s->profile_ok,"two clicks: a rectangle, a closed profile");char note[200];bool bad;check(a,lab_readable_sketch_note(a,note,sizeof note,&bad)&&!bad&&strstr(note,"Closed profile"),"the bottom of the scene says the profile is closed");
        lab_acceptance_control(a,"Line",0);SNEXT();break;}   /* a control and a press of the scene never in one frame: the press is where the frame looks */
    case 11:check(a,s->tool==TOOL_LINE,"the line tool");sketch_point(a,20,55,&gx,&gy);press(a,gx,gy,true);SNEXT();pause=0;break;
    case 12:press(a,gx,gy,false);SNEXT();break;
    case 13:check(a,s->clicks==1,"a line started above the rectangle");sketch_point(a,60.3,55.2,&gx,&gy);lab_app_event(a,&(LabEvent){.kind=LAB_EVENT_MOVE,.x=gx,.y=gy});SNEXT();pause=2;break;
    case 14:lab_acceptance_hold(a,"ui4e-s2-snap-guides");key(a,LAB_KEY_ESCAPE,false,false);SNEXT();break;
    case 15:check(a,s->clicks==0&&s->acts==1,"Esc ends it: nothing added");lab_acceptance_control(a,"Dimension",0);SNEXT();break;
    case 16:check(a,s->tool==TOOL_DIMENSION,"the dimension tool");sketch_point(a,30,0,&gx,&gy);press(a,gx,gy,true);SNEXT();pause=0;break;
    case 17:press(a,gx,gy,false);SNEXT();pause=2;break;
    case 18:check(a,s->popping&&lab_ui_overlay_is_open(&a->ui,lab_id("sketch-pop"))&&!strcmp(s->pending.expression,"60 mm"),"a click on the bottom side: its width, 60 mm, in a field");
        lab_acceptance_hold(a,"ui4e-s3-dimension");type(a,"64 mm");key(a,LAB_KEY_ENTER,false,false);SNEXT();pause=2;break;
    case 19:SWAIT(!s->popping&&s->acts==2,5,"the width typed is applied");check(a,s->profile_ok&&fabs(s->profile.maximum.x-.064)<1e-12,"the rectangle is 64 mm wide");
        lab_acceptance_control(a,"Fillet",0);SNEXT();break;
    case 20:check(a,s->tool==TOOL_FILLET,"the fillet tool");sketch_point(a,64,40,&gx,&gy);press(a,gx,gy,true);SNEXT();pause=0;break;
    case 21:press(a,gx,gy,false);SNEXT();pause=2;break;
    case 22:check(a,s->popping&&s->pending.kind==ACT_CORNER&&s->pending.a_point==2,"a click on the corner: the fillet asks its radius");type(a,"8 mm");key(a,LAB_KEY_ENTER,false,false);SNEXT();pause=3;break;
    case 23:{SWAIT(!s->popping&&s->acts==3,5,"the fillet is applied");char note[200];bool bad;check(a,s->profile_ok&&lab_readable_sketch_note(a,note,sizeof note,&bad)&&!bad,"the corner is rounded, the profile still closed");
        check(a,fabs(s->profile.area-area0*1e-6)<=1e-12*area0*1e-6,"its area is 64 × 40 − (1 − π/4) · 8² mm², exactly");
        sketch_point(a,48,30,&gx,&gy);lab_app_event(a,&(LabEvent){.kind=LAB_EVENT_MOVE,.x=gx,.y=gy});SNEXT();pause=2;break;}
    case 24:lab_acceptance_hold(a,"ui4e-s4-fillet");revision=lab_project_revision(lab_project(a->editor));lab_acceptance_control(a,"Done",0);SNEXT();pause=3;break;
    case 25:{check(a,s->stage==SKETCH_DONE&&lab_project_revision(lab_project(a->editor))==revision+1,"Done: one step of the model");
        check(a,has(a,"sketch \"Sketch 1\" on XY")&&has(a,"rectangle (0, 0) size (64 mm, 40 mm)")&&has(a,"fillet rectangle 1 corner 3 = 8 mm"),"the text shows the sketch in its phrases");
        if(!has(a,"fillet rectangle 1 corner 3 = 8 mm"))printf("text:\n%s\n",lab_textdoc_text(doc(a)));
        check(a,lab_ui_find(&a->ui,"Make it solid",0,&(LabRect){0})&&lab_ui_find(&a->ui,"Revolve…",0,&(LabRect){0}),"a prompt: Extrude…, Revolve…, with a field");
        lab_acceptance_hold(a,"ui4e-s5-done-prompt");lab_acceptance_control(a,"Make it solid",0);SNEXT();pause=3;break;}
    case 26:SWAIT(s->stage==SKETCH_OFF&&!s->easing&&volume_of(a)>0,5,"Extrude 10 mm, then the camera back to the model");
        {double want=area0*10*1e-9,v=volume_of(a);check(a,fabs(v-want)<=1e-12*want,"the solid's volume is exact");if(fabs(v-want)>1e-12*want)printf("volume %.17g want %.17g\n",v,want);
         check(a,has(a,"extrude \"Extrude 1\" from \"Sketch 1\" by 10 mm"),"and its line in the text");}
        lab_acceptance_control(a,"Add",0);SNEXT();break;
    case 27:lab_acceptance_control(a,"Profile (sketch)",0);SNEXT();pause=2;break;
    case 28:{double x=0,y=0;check(a,s->stage==SKETCH_PLANE&&lab_camera_project(&a->camera,a->viewport,lab_vec(.032,.02,.01),&x,&y),"a point of the top face on the screen");gx=(float)x;gy=(float)y;
        lab_app_event(a,&(LabEvent){.kind=LAB_EVENT_MOVE,.x=gx,.y=gy});SNEXT();pause=2;break;}
    case 29:SWAIT(!s->easing,5,"the camera is still");lab_acceptance_hold(a,"ui4e-s6-face-pick");press(a,gx,gy,true);SNEXT();pause=0;break;
    case 30:press(a,gx,gy,false);SNEXT();break;
    case 31:SWAIT(s->stage==SKETCH_DRAW&&!s->easing,5,"a click on the top face: an offset plane, the camera turned to it");
        check(a,s->new_plane&&s->under&&!strcmp(s->plane_name,"top of Extrude 1"),"the face gets a plane of its own: top of Extrude 1");
        lab_acceptance_control(a,"Circle",0);SNEXT();break;
    case 32:check(a,s->tool==TOOL_CIRCLE&&sketch_point(a,32,20,&gx,&gy),"the circle tool");press(a,gx,gy,true);SNEXT();pause=0;break;
    case 33:press(a,gx,gy,false);SNEXT();break;
    case 34:check(a,s->clicks==1,"the centre of the hole");sketch_point(a,37,24,&gx,&gy);lab_app_event(a,&(LabEvent){.kind=LAB_EVENT_MOVE,.x=gx,.y=gy});type(a,"6");SNEXT();pause=2;break;
    case 35:check(a,s->typing&&!strcmp(s->typed[0],"6"),"its radius typed: 6 (mm)");lab_acceptance_hold(a,"ui4e-s7-typed-radius");key(a,LAB_KEY_ENTER,false,false);SNEXT();pause=2;break;
    case 36:check(a,s->acts==1&&s->profile_ok&&s->solved.count==1&&s->solved.elements[0].value[2]==6*0.001,"a circle of radius 6 mm exactly");lab_acceptance_control(a,"Done",0);SNEXT();pause=3;break;
    case 37:check(a,s->stage==SKETCH_DONE&&lab_ui_find(&a->ui,"Cut through Extrude 1",0,&(LabRect){0}),"the prompt offers to cut it through the part under it");lab_acceptance_control(a,"Cut through Extrude 1",0);SNEXT();pause=2;break;
    case 38:check(a,s->done_kind==2&&!strcmp(s->done_value,"10 mm"),"through: the depth of the part, 10 mm");lab_acceptance_hold(a,"ui4e-s8-cut-prompt");revision=lab_project_revision(lab_project(a->editor));lab_acceptance_control(a,"Make it solid",0);SNEXT();pause=3;break;
    case 39:{SWAIT(s->stage==SKETCH_OFF&&!s->easing,5,"Cut through, then the camera back");
        double want=(area0-LAB_PI*36)*10*1e-9,v=volume_of(a);check(a,fabs(v-want)<=1e-12*want,"the volume with the hole is exact: (64 × 40 − (1 − π/4) · 64 − π · 36) mm² × 10 mm");if(fabs(v-want)>1e-12*want)printf("volume %.17g want %.17g\n",v,want);
        check(a,lab_project_revision(lab_project(a->editor))==revision+1,"the cut is one undo step");
        check(a,has(a,"plane \"top of Extrude 1\" on XY, offset 10 mm")&&has(a,"sketch \"Sketch 2\" on \"top of Extrude 1\": circle (32 mm, 20 mm) radius 6 mm")&&has(a,"extrude \"Hole 1\" from \"Sketch 2\" by -10 mm")&&has(a,"cut \"Cut 1\" of \"Extrude 1\" with \"Hole 1\""),
            "the text: the plane of the face, the sketch, the tool and the cut, in phrases");
        if(!has(a,"cut \"Cut 1\""))printf("text:\n%s\n",lab_textdoc_text(doc(a)));
        lab_ui_clear_focus(&a->ui);SNEXT();pause=3;break;}
    case 40:{lab_acceptance_hold(a,"ui4e-s9-through-hole");long l=line_with(a,"sketch \"Sketch 1\"");lab_textpane_focus(lab_readable_pane(a,0),&a->ui);if(l>=0)lab_textdoc_set_cursor(lab_readable_doc(a),lab_textdoc_line_start(doc(a),(size_t)l)+4,false);SNEXT();pause=3;break;}
    case 41:{long l=line_with(a,"sketch \"Sketch 1\"");LabRect note;check(a,l>=0&&lab_textpane_note_rect(lab_readable_pane(a,0),(size_t)l,&note),"the caret on the sketch's line: \"edit sketch\" at its end");
        if(l>=0&&lab_textpane_note_rect(lab_readable_pane(a,0),(size_t)l,&note)){gx=note.x+note.w*.5f;gy=note.y+note.h*.5f;lab_app_event(a,&(LabEvent){.kind=LAB_EVENT_MOVE,.x=gx,.y=gy});}SNEXT();pause=2;break;}
    case 42:lab_acceptance_hold(a,"ui4e-s10-edit-link");lab_app_event(a,&(LabEvent){.kind=LAB_EVENT_DOWN,.button=0,.x=gx,.y=gy});SNEXT();pause=0;break;
    case 43:lab_app_event(a,&(LabEvent){.kind=LAB_EVENT_UP,.button=0,.x=gx,.y=gy});SNEXT();pause=2;break;
    case 44:SWAIT(s->stage==SKETCH_DRAW&&s->editing&&!s->easing,5,"a click on it opens the sketch in the scene");lab_acceptance_hold(a,"ui4e-s11-edit-sketch");lab_ui_clear_focus(&a->ui);key(a,LAB_KEY_ESCAPE,false,false);SNEXT();pause=2;break;
    case 45:check(a,s->stage==SKETCH_OFF&&has(a,"fillet rectangle 1 corner 3 = 8 mm"),"Esc with nothing changed: back, the sketch as it was");(void)r;
        a->saved_serial=lab_editor_content_serial(a->editor);return true;
    default:return true;
    }
#undef SNEXT
#undef SWAIT
    return false;
}
/* ui6, the owner's hands-on review: the view cube (a drag below the threshold is nothing, beyond it orbits and never snaps; a click on the top snaps with an eased turn; a click on the
   band of an edge looks along it; the scene still orbits and zooms after a snap; the home button), the tooltip of ⋯ hidden once it is clicked while the pointer rests on it, back
   after the pointer leaves and returns, the Agent menu with None and API and its settings sheet, the assistant tab (the list, a new task, an agent's session). Holds for tmp/ui6. */
static void move_to(LabApp *a,float x,float y){LabEvent e={.kind=LAB_EVENT_MOVE,.x=x,.y=y,.dx=x-a->ui.mouse_x,.dy=y-a->ui.mouse_y};lab_app_event(a,&e);}
static bool center_of(LabApp *a,const char *label,float *x,float *y){LabRect b;if(!lab_ui_find(&a->ui,label,0,&b))return false;*x=b.x+b.w*.5f;*y=b.y+b.h*.5f;return true;}
static void click_at(LabApp *a,float x,float y){move_to(a,x,y);lab_app_event(a,&(LabEvent){.kind=LAB_EVENT_DOWN,.button=0,.x=x,.y=y});lab_app_event(a,&(LabEvent){.kind=LAB_EVENT_UP,.button=0,.x=x,.y=y});}
static bool ui6_acceptance(LabApp *a,double now){
    static unsigned st,pause;static double t0;static float cx,cy;static LabCamera c0;LabRect cube;
    if(pause){pause--;return false;}
#define UNEXT() do{st++;t0=now;pause=1;}while(0)
#define UWAIT(cond,limit,msg) do{if(!(cond)){if(now-t0<(limit))return false;check(a,false,msg);return true;}}while(0)
    switch(st){
    case 0:lab_ui_clear_focus(&a->ui);check(a,lab_node_rect_named(a->tree,"view-cube",0,&cube),"the view cube is at the top right of the scene");
        cx=cube.x+cube.w*.5f;cy=cube.y+cube.h*.5f;c0=a->camera;move_to(a,cx,cy);lab_app_event(a,&(LabEvent){.kind=LAB_EVENT_DOWN,.button=0,.x=cx,.y=cy});UNEXT();break;
    case 1:move_to(a,cx+2,cy+1);check(a,a->camera.yaw==c0.yaw&&a->camera.pitch==c0.pitch,"a press on the cube that moves less than the threshold turns nothing");UNEXT();break;
    case 2:move_to(a,cx+34,cy+18);
        check(a,a->camera.yaw!=c0.yaw&&a->camera.pitch!=c0.pitch&&!lab_readable_view_easing(a),"dragged beyond it, the cube orbits the camera freely (and turns with it)");lab_acceptance_hold(a,"ui6-cube-drag");UNEXT();break;
    case 3:{LabCamera c1=a->camera;lab_app_event(a,&(LabEvent){.kind=LAB_EVENT_UP,.button=0,.x=cx+34,.y=cy+18});
        check(a,a->camera.yaw==c1.yaw&&a->camera.pitch==c1.pitch&&!lab_readable_view_easing(a)&&a->standard_view==7,"its release does not snap to a face");UNEXT();pause=3;break;}
    case 4:{float x,y;check(a,lab_readable_cube_point(a,4,&x,&y),"the cube shows its top");click_at(a,x,y);UNEXT();break;}
    case 5:UWAIT(!lab_readable_view_easing(a),3,"the turn to the top ends");check(a,a->standard_view==4&&fabs(a->camera.pitch-LAB_PI/2)<1e-3,"a click on the top looks from the top, after a short eased turn");
        lab_acceptance_hold(a,"ui6-cube-snap-top");UNEXT();pause=3;break;
    case 6:{const int edge[3]={0,-1,1};float x,y;check(a,lab_readable_cube_point_dir(a,edge,&x,&y),"seen from the top, the band of its front edge is there to click");click_at(a,x,y);UNEXT();break;}
    case 7:UWAIT(!lab_readable_view_easing(a),3,"the turn to the edge ends");
        check(a,fabs(a->camera.pitch-LAB_PI/4)<1e-3&&fabs(remainder(a->camera.yaw+LAB_PI/2,2*LAB_PI))<1e-3,"a click on the band of an edge looks along it: out of the top view without the ▾ menu");
        lab_acceptance_hold(a,"ui6-cube-snap-edge");UNEXT();pause=2;break;
    case 8:{LabRect v=a->viewport;c0=a->camera;cx=v.x+40;cy=v.y+v.h-70;move_to(a,cx,cy);lab_app_event(a,&(LabEvent){.kind=LAB_EVENT_DOWN,.button=0,.x=cx,.y=cy});UNEXT();break;}
    case 9:for(int k=1;k<=6;k++)move_to(a,cx+8*k,cy-3*k);lab_app_event(a,&(LabEvent){.kind=LAB_EVENT_UP,.button=0,.x=cx+48,.y=cy-18});
        check(a,a->camera.yaw!=c0.yaw&&a->camera.pitch!=c0.pitch,"after a snap the scene still orbits: nothing is locked");
        {double d=a->camera.distance;LabRect v=a->viewport;move_to(a,v.x+v.w*.5f,v.y+v.h*.5f);lab_app_event(a,&(LabEvent){.kind=LAB_EVENT_SCROLL,.x=v.x+v.w*.5f,.y=v.y+v.h*.5f,.scroll=2});check(a,a->camera.distance<d,"and zooms");}
        UNEXT();break;
    case 10:lab_acceptance_control(a,"Home view",0);UNEXT();break;
    case 11:UWAIT(!lab_readable_view_easing(a),3,"the turn home ends");check(a,a->standard_view==6&&fabs(a->camera.pitch-.62)<1e-3,"the home button under the cube goes back to the iso view");
        lab_acceptance_hold(a,"ui6-cube-home");UNEXT();break;
    case 12:check(a,center_of(a,"More",&cx,&cy),"⋯ is on the scene");move_to(a,cx,cy);UNEXT();break;
    case 13:if(now-t0<.9)return false;check(a,a->ui.tooltip_shown&&!strcmp(a->ui.tooltip,"All settings, the chapters, the console"),"resting on ⋯ shows its tooltip");
        lab_app_event(a,&(LabEvent){.kind=LAB_EVENT_DOWN,.button=0,.x=cx,.y=cy});lab_app_event(a,&(LabEvent){.kind=LAB_EVENT_UP,.button=0,.x=cx,.y=cy});UNEXT();break;
    case 14:if(now-t0<.9)return false;   /* the pointer still on ⋯, longer than the delay of a tooltip */
        check(a,lab_ui_overlay_is_open(&a->ui,lab_id("hud-more"))&&!a->ui.tooltip_shown,"clicked, ⋯ opens its menu and its tooltip is gone: nothing covers the menu");
        lab_acceptance_hold(a,"ui6-more-after-click");move_to(a,cx+1,cy+1);UNEXT();break;
    case 15:if(now-t0<.9)return false;check(a,!a->ui.tooltip_shown,"it does not come back while the pointer stays on the button");{LabRect v=a->viewport;move_to(a,v.x+v.w*.5f,v.y+v.h-30);}UNEXT();break;
    case 16:move_to(a,cx,cy);UNEXT();break;
    case 17:if(now-t0<.9)return false;check(a,a->ui.tooltip_shown,"once the pointer has left and come back, it shows again");
        lab_app_event(a,&(LabEvent){.kind=LAB_EVENT_KEY,.key=LAB_KEY_ESCAPE});UNEXT();break;
    case 18:lab_acceptance_control(a,"Agent",0);UNEXT();pause=2;break;
    case 19:check(a,lab_ui_find(&a->ui,"None",0,&(LabRect){0})&&lab_ui_find(&a->ui,"API",0,&(LabRect){0})&&lab_ui_find(&a->ui,"Agent settings",0,&(LabRect){0}),"the Agent menu: None and API, the agents connected now, Agent settings");
        lab_acceptance_hold(a,"ui6-agent-menu");lab_acceptance_control(a,"Agent settings",0);UNEXT();pause=3;break;
    case 20:check(a,lab_assistant_settings_is_open(a)&&lab_ui_find(&a->ui,"Copy",0,&(LabRect){0}),"Agent settings: short labelled rows (the agent, its changes, the API path, a provider session)");
        lab_acceptance_hold(a,"ui6-assistant-settings");lab_acceptance_control(a,"Program",0);UNEXT();pause=3;break;
    case 21:lab_acceptance_hold(a,"ui6-assistant-settings-program");lab_acceptance_control(a,"External",0);UNEXT();break;
    case 22:lab_acceptance_control(a,"Close",0);UNEXT();break;
    case 23:check(a,!lab_assistant_settings_is_open(a),"closed");lab_acceptance_control(a,"assistant",0);UNEXT();pause=3;break;
    case 24:check(a,lab_assistant_active(a)&&lab_readable_active(a)&&!lab_assistant_pane_detail(a)&&lab_ui_find(&a->ui,"New task",0,&(LabRect){0})&&lab_ui_find(&a->ui,"Connect an agent",0,&(LabRect){0}),
            "the assistant tab: a list of one-line rows, the tasks and the agents with their state");
        lab_acceptance_hold(a,"ui6-assistant");lab_acceptance_control(a,"New task",0);UNEXT();pause=3;break;
    case 25:check(a,lab_assistant_pane_detail(a)&&lab_assistant_view(a)==LAB_ASSISTANT_COMPOSE&&lab_ui_find(&a->ui,"Delegate",0,&(LabRect){0}),"New task: the sentence, its range and budget behind Details");
        lab_acceptance_hold(a,"ui6-assistant-new");lab_acceptance_control(a,"‹ Assistant",0);UNEXT();break;
    case 26:check(a,!lab_assistant_pane_detail(a),"‹ Assistant goes back to the list");lab_acceptance_control(a,"Claude",0);UNEXT();pause=3;break;
    case 27:check(a,lab_assistant_pane_detail(a)&&lab_assistant_view(a)==LAB_ASSISTANT_SESSION&&lab_ui_find(&a->ui,"More actions",0,&(LabRect){0}),"an agent's session: who it says it is, its state, what it changed; the rest under ⋯ and Details");
        lab_acceptance_hold(a,"ui6-assistant-session");lab_acceptance_control(a,"‹ Assistant",0);UNEXT();break;
    case 28:lab_acceptance_control(a,"model",0);UNEXT();pause=3;break;
    default:return true;
    }
#undef UNEXT
#undef UWAIT
    return false;
}

/* UI-4 step 4a, on the real window: the bracket typed as before; then the details folded behind "▸ N more" (a view state: the text is the same unfolded), the scene with
   the plate of the support and the arrow of the force, a click on the arrow that selects its line and opens its card, an edit in the card that is one undo step and shows
   in the text, the caret selecting in the scene, the + library searched and a force added from it on a face clicked in the scene, ▶ and the field on the part with its
   legend, its peak and the card of verdicts; then the live sync, the conflict, the tabs, the dark appearance and the chapters as in step 3.
   UI-4 step 4b: the stress colours clipped at the 98th percentile; an agent's draft (a session that declares itself GPT, in this process, through the JSON-RPC of the API)
   shown as a diff and accepted, the lines it changed carrying GPT in the gutter and in the tooltip, the recent changes under ⋯; a second agent's draft rejected; the notes
   and the comments saved in readable.notes, the project reopened with them, a full re-render keeping them; the controlled arm's circuit in phrases.
   The owner's notes on 4b: "Agent: none"; Agent changes set to Apply automatically in the Agent menu (kept for the user), an agent's draft applied by itself once the agent
   pauses (no bar, its glow, the recent changes, one undo step, a sentence at the bottom of the scene); step 4e: the session goes on (a pause of five seconds, the next change
   in the same session applied too, the agent's own draft.commit), a stale draft that waits for the person's Reject instead of being thrown away; back to Ask before applying
   from ⋯ → Settings; no status line for what the person did; the view cube at the top right (a click on its top, ▾ and its views); then the sketch mode (sketch_acceptance).
   Holds for tmp/ui4e. */
/* A hold whose photograph must not show what the step does next: with LAB_CAPTURE_SELF the window photographs the frame drawn after this tick, so the step holds and returns here, and does
   the rest at its next tick (true: the hold was just made). With the hold directory alone (an external capture) it makes no difference. */
static bool hold_alone(LabApp *a,const char *name){static bool held;held=!held;if(held)lab_acceptance_hold(a,name);return held;}
void lab_readable_acceptance_tick(LabApp *a){
    static char readable_path[96],circuit_path[96];
    static double startup_warning;
    static unsigned stage,line,pause;static bool saw_bar;static double t0;static uint64_t revision;static float gx,gy;static char *kept;static size_t loads;static char token[33];
    if(a->failed){a->quit=true;return;}
    if(pause){pause--;return;}
    double now=lab_monotonic_seconds();struct LabReadableUi *r=a->readable;LabTextPane *pane=lab_readable_pane(a,0);
#define NEXT() do{stage++;t0=now;pause=1;}while(0)
#define WAIT(cond,limit,msg) do{if(!(cond)){if(now-t0<(limit))return;check(a,false,msg);return;}}while(0)
    if(!stage&&getenv("LAB_READABLE_SKETCH_ONLY")){stage=82;lab_readable_set_auto_apply(a,false,false);}   /* development: the sketch mode alone */
    switch(stage){
    case 0:{bool created=lab_acceptance_project(readable_path,false,false);check(a,created,"a clean place for the project");if(!created)return;
        LabEditor *e=lab_editor_create();LabResult s=e?lab_save(e,readable_path):(LabResult){.code=LAB_OOM};lab_editor_destroy(e);check(a,!s.code,"an empty project");
        a->saved_serial=lab_editor_content_serial(a->editor);LabResult rr=lab_app_open_project(a,readable_path);check(a,!rr.code,rr.message);
        lab_theme_set(LAB_THEME_LIGHT,false);a->camera=lab_camera_default();check(a,!lab_readable_set_auto_apply(a,false,true).code,"Agent changes start at the default, Ask before applying");NEXT();break;}
    case 1:check(a,lab_readable_active(a)&&!lab_model_active(a),"a person starts on the two-pane screen, not on the chapters");
        check(a,lab_ui_find(&a->ui,"Run structural studies",0,&(LabRect){0})&&lab_ui_find(&a->ui,"Add",0,&(LabRect){0})&&lab_ui_find(&a->ui,"More",0,&(LabRect){0}),"three round buttons on the scene: run, add, more");
        check(a,lab_ui_find(&a->ui,"model",0,&(LabRect){0})&&lab_ui_find(&a->ui,"notes",0,&(LabRect){0})&&lab_ui_find(&a->ui,"assistant",0,&(LabRect){0}),"the tabs model, notes, assistant");
        check(a,lab_readable_status_hidden(a)&&a->viewport.y+a->viewport.h>=a->height-1,"no status bar: the scene goes down to the bottom of the window");
        lab_acceptance_control(a,"Model text",0);NEXT();break;
    case 2:
        /* An existing startup warning can still be fading while the person types.
           A fresh message, even with identical text, must fail the checks below. */
        if(!lab_app_agent_socket(a)[0]&&r->said_error&&strstr(r->said,"Local API unavailable"))startup_warning=r->said_at;
        check(a,lab_textpane_focused(pane,&a->ui),"a click in the text gives it the keyboard");line=0;NEXT();pause=0;break;
    case 3:{   /* one line per frame, as typed: the indentation comes from Enter, Backspace goes back one stop */
        const char *s=bracket[line];unsigned want=indent_of(s),have=0;
        if(line){const LabTextDoc *d=doc(a);size_t c=lab_textdoc_cursor(d),ls=lab_textdoc_line_start(d,lab_textdoc_line_of(d,c));have=(unsigned)(c-ls);}
        while(have>want){key(a,LAB_KEY_BACKSPACE,false,false);have=have>=2?have-2:0;}
        while(have<want){type(a," ");have++;}
        type(a,s+want);
        if(++line<sizeof bracket/sizeof *bracket)key(a,LAB_KEY_ENTER,false,false);
        else{NEXT();}
        break;}
    case 4:WAIT(!lab_readable_dirty(a)&&!lab_readable_problems(a)&&lab_requirement_count(lab_project(a->editor))==2,20,"the typed text is applied once the person pauses");
        {const LabProject *p=lab_project(a->editor);check(a,lab_entity_count(p)==1&&lab_feature_count(p)==2&&lab_structural_study_count(p)==1&&lab_verification_study_count(p)==1,"the model is the text: a part with its sketch and extrusion, a study, its convergence study, two questions");
            check(a,lab_undo(a->editor).code==LAB_OK&&lab_redo(a->editor).code==LAB_OK,"the edits from the text are steps of the model's undo");}
        lab_ui_clear_focus(&a->ui);lab_app_standard_view(a,6);lab_app_frame_selection(a,true);NEXT();pause=20;break;
    case 5:{check(a,has(a,"part \"L bracket\"")&&has(a,"force 120 N down at side 2 of \"Body\""),"the pane shows the live model");
        long mat=line_with(a,"material \"steel\""),fixed=line_with(a,"fixed left face");
        check(a,mat>=0&&lab_textpane_folded(pane,(size_t)mat)&&lab_textpane_details(pane,(size_t)mat)==3,"the details of the material are folded behind \"3 more\"");
        check(a,fixed>=0&&lab_textpane_folded(pane,(size_t)fixed)&&lab_textpane_hidden_lines(pane)>=8,"and the tolerances of the support and the load, the settings of the mesh check");
        LabRect m;check(a,mat>=0&&lab_textpane_fold_marker(pane,(size_t)mat,&m),"the marker is drawn at the end of the line");
        float x,y;check(a,lab_readable_glyph_point(a,SEL_SUPPORT,0,&x,&y)&&lab_readable_glyph_point(a,SEL_LOAD,0,&x,&y),"the scene shows the support and the force of the text, on their faces");
        free(kept);kept=strdup(lab_textdoc_text(doc(a)));
        check(a,no_edit_message(a,startup_warning),"typing adds no message at the bottom of the scene");
        check(a,lab_ui_find(&a->ui,"View",0,&(LabRect){0})&&lab_ui_find(&a->ui,"More views",0,&(LabRect){0}),"the view cube at the top right, with ▾ for the views");
        lab_acceptance_hold(a,"ui4e-a1-model");NEXT();break;}
    case 6:lab_acceptance_control(a,"More",0);NEXT();break;
    case 7:check(a,lab_ui_find(&a->ui,"Recent changes",0,&(LabRect){0})&&lab_ui_find(&a->ui,"Docs",0,&(LabRect){0})&&lab_ui_find(&a->ui,"Dark",0,&(LabRect){0}),"⋯ holds the recent changes and the settings set once: the appearance and Docs");
        lab_acceptance_hold(a,"ui4e-a1b-more");lab_acceptance_control(a,"Unfold all",0);NEXT();break;
    case 8:check(a,lab_textpane_hidden_lines(pane)==0&&lab_textpane_all_unfolded(pane),"⋯ → Unfold all shows every detail line");
        check(a,kept&&!strcmp(kept,lab_textdoc_text(doc(a)))&&!lab_readable_dirty(a),"folding is a view state: the text is the same, nothing to apply");
        lab_acceptance_hold(a,"ui4e-a2-unfolded");lab_acceptance_control(a,"More",0);NEXT();break;
    case 9:lab_acceptance_control(a,"Fold the details",0);NEXT();break;
    case 10:{check(a,lab_textpane_hidden_lines(pane)>=8,"and folds them again");
        /* a mistake inside a folded detail line (an agent's text, a paste): its block opens to show the diagnostic */
        long tol=line_with(a,"tolerance 0.001 mm");check(a,tol>=0&&lab_textpane_line_hidden(pane,(size_t)tol),"the tolerance line is hidden");
        if(tol<0)break;const LabTextDoc *d=doc(a);size_t at=lab_textdoc_line_start(d,(size_t)tol)+strlen("    tolerance 0.001 ");lab_textpane_focus(pane,&a->ui);lab_textdoc_select(lab_readable_doc(a),at,at+2);type(a,"kQ");
        revision=lab_project_revision(lab_project(a->editor));NEXT();break;}
    case 11:WAIT(lab_readable_problems(a)>0,10,"an invalid detail line shows a diagnostic");
        {long tol=line_with(a,"tolerance 0.001 kQ");check(a,tol>=0&&!lab_textpane_line_hidden(pane,(size_t)tol),"the folded block opened: the diagnostic is on show");
            check(a,lab_project_revision(lab_project(a->editor))==revision,"and the model keeps its last valid state");}
        pause=4;NEXT();break;
    case 12:key(a,'Z',true,false);key(a,'Z',true,false);NEXT();break;
    case 13:WAIT(!lab_readable_problems(a)&&!lab_readable_dirty(a)&&has(a,"tolerance 0.001 mm"),10,"Cmd-Z in the pane takes the mistake back");
        lab_ui_clear_focus(&a->ui);NEXT();pause=3;break;
    case 14:check(a,lab_textpane_hidden_lines(pane)>=8,"and the block folds again once the caret has left it");
        check(a,lab_readable_glyph_point(a,SEL_LOAD,0,&gx,&gy),"the arrow of the force is on the scene");press(a,gx,gy,true);NEXT();pause=0;break;
    case 15:press(a,gx,gy,false);NEXT();break;
    case 16:{long f=line_with(a,"force 120 N");check(a,r->selected.kind==SEL_LOAD&&r->selected.index==0,"a click on the arrow selects the force");
        check(a,f>=0&&lab_textdoc_line_of(doc(a),lab_textdoc_cursor(doc(a)))==(size_t)f,"and its line in the text");
        check(a,lab_ui_overlay_is_open(&a->ui,lab_id("scene-object"))&&lab_ui_find(&a->ui,"Turn the direction: down, up, along an axis",0,&(LabRect){0})&&lab_ui_find(&a->ui,"All settings",0,&(LabRect){0}),"its card: size, direction, where, Details, All settings");
        lab_acceptance_hold(a,"ui4e-a3-popover");revision=lab_project_revision(lab_project(a->editor));lab_acceptance_control(a,"Turn the direction: down, up, along an axis",0);NEXT();pause=3;break;}
    case 17:check(a,has(a,"force 120 N up at side 2 of \"Body\"")&&lab_textpane_changed_count(pane,now)>0,"an edit in the card is in the text at once, and glows");
        check(a,no_edit_message(a,startup_warning),"the card edit adds no status message");
        check(a,lab_undo(a->editor).code==LAB_OK,"it is one step of the undo");NEXT();pause=3;break;
    case 18:{check(a,has(a,"force 120 N down at side 2 of \"Body\""),"and the undo takes it back");
        long fl=line_with(a,"fixed left face");lab_ui_overlay_close(&a->ui,lab_id("scene-object"));lab_textpane_focus(pane,&a->ui);if(fl>=0)lab_textdoc_set_cursor(lab_readable_doc(a),lab_textdoc_line_start(doc(a),(size_t)fl)+4,false);NEXT();break;}
    case 19:check(a,r->selected.kind==SEL_SUPPORT&&r->selected.index==0,"the caret on the support's line selects the support in the scene");
        lab_ui_clear_focus(&a->ui);lab_acceptance_control(a,"Add",0);NEXT();break;
    case 20:if(hold_alone(a,"ui7-library-open")){check(a,lab_ui_overlay_is_open(&a->ui,lab_id("hud-add"))&&lab_ui_find(&a->ui,"Force",0,&(LabRect){0})&&lab_ui_find(&a->ui,"Block",0,&(LabRect){0}),"+ opens the library: shapes, holds and loads first");
        check(a,lab_readable_library_count()>=19+57,"every record type of the catalog is in it, after the common things");break;}
        type(a,"steel");NEXT();pause=3;break;
    case 21:if(hold_alone(a,"ui4e-a4-library")){check(a,lab_ui_find(&a->ui,"Structural steel S235JR, t <= 16 mm",0,&(LabRect){0})&&!lab_ui_find(&a->ui,"Force",0,&(LabRect){0}),"the search keeps what matches: the steels of the material library");break;}
        key(a,LAB_KEY_ESCAPE,false,false);NEXT();break;
    case 22:loads=lab_structural_load_count(lab_project(a->editor));check(a,lab_readable_library_pick(a,"Force"),"+ → Force");NEXT();pause=3;break;
    case 23:check(a,lab_structural_load_count(lab_project(a->editor))==loads+1&&count_of(a,"force ")>=2&&r->picking,"a force is added on a first face, and the scene waits for the face it acts on");
        lab_acceptance_hold(a,"ui4e-a5-pick");
        {const LabProject *p=lab_project(a->editor);check(a,lab_entity_count(p)&&lab_readable_part_point(a,lab_entity_at(p,0)->id,&gx,&gy),"a point on the part");}press(a,gx,gy,true);NEXT();pause=0;break;
    case 24:press(a,gx,gy,false);NEXT();pause=3;break;
    case 25:{const LabProject *p=lab_project(a->editor);const LabStructuralLoad *l=lab_structural_load_count(p)>loads?lab_structural_load_at(p,loads):NULL;
        check(a,!r->picking&&l&&l->selector==0,"the click on the part puts the force on the face clicked");
        check(a,lab_undo(a->editor).code==LAB_OK&&lab_undo(a->editor).code==LAB_OK,"two undo steps take the new force away");NEXT();pause=3;break;}
    case 26:check(a,lab_structural_load_count(lab_project(a->editor))==loads&&count_of(a,"force ")==1,"the text is as it was");
        lab_acceptance_control(a,"Run structural studies",0);NEXT();break;
    case 27:if(!lab_hub_active(a,0))printf("status after ▶: %s\n",a->status);
        check(a,lab_hub_active(a,0)>0&&lab_ui_find(&a->ui,"Stop",0,&(LabRect){0}),"▶ starts the solves in the background, and becomes ■");NEXT();break;
    case 28:WAIT(!lab_hub_active(a,0),600,"the solves end");
        {const LabVerdicts *v=lab_hub_verdicts(a);check(a,v->valid&&v->count==2&&v->outcomes[0].verdict!=LAB_VERDICT_NOT_EVALUATED,"the core judged the question that needed a solve");
            printf("verdicts: %s, %s\n",lab_verdict_name(v->outcomes[0].verdict),lab_verdict_name(v->outcomes[1].verdict));}
        pause=12;NEXT();break;   /* the field, then its card, then the legend under the card: a few frames */
    case 29:{static unsigned settled;   /* the field, then its card, then the legend under the card: a few frames after the field appears */
        WAIT(lab_readable_result_shown(a)&&r->legend.valid&&r->card_bottom>0,10,"the field of the answer is drawn");if(settled++<4)return;settled=0;
        LabRect card;check(a,lab_readable_result_shown(a)&&r->legend.valid&&r->peak_valid,"the field of the answer is on the part, with its legend and its peak");
        check(a,r->legend.clipped&&r->legend.hi<r->legend.peak&&r->legend.peak==r->peak_value&&lab_node_rect_named(a->tree,"clip-scale",0,&(LabRect){0}),"one singular peak does not set the colours: the scale ends at the 98th percentile, the legend says so, the peak keeps its true value");
        check(a,lab_node_rect_named(a->tree,"verdict-card",0,&card),"one card with the verdicts at the top right");
        check(a,lab_ui_find(&a->ui,"deformation",0,&(LabRect){0}),"the line at the bottom offers the deformation");
        lab_acceptance_hold(a,"ui4e-4-stress-clipped");lab_acceptance_control(a,"deformation",0);NEXT();pause=4;break;}
    case 30:check(a,r->field==1&&r->legend.valid&&r->legend.exaggeration>0,"the deformation, magnified and said so");lab_acceptance_hold(a,"ui4e-a7-deformation");lab_acceptance_control(a,"the model",0);NEXT();break;
    case 31:check(a,!lab_readable_result_shown(a),"and back to the model");NEXT();break;
    case 32:{   /* a change made elsewhere, as an agent would make it through the API: the thickness */
        const LabProject *p=lab_project(a->editor);LabParameter edited={0};bool found=false;for(size_t i=0;i<lab_parameter_count(p);i++)if(!strcmp(lab_parameter_at(p,i)->name,"thickness")){edited=*lab_parameter_at(p,i);found=true;}
        check(a,found,"the thickness is a parameter of the part");strcpy(edited.expression,"10 mm");check(a,!lab_apply(a->editor,&(LabCommand){.kind=LAB_SET_PARAMETER,.id=edited.id,.parameter=edited}).code,"an outside edit");NEXT();pause=3;break;}
    case 33:check(a,has(a,"thickness = 10 mm")&&lab_textpane_changed_count(pane,now)>0,"the text follows a change made elsewhere, and the changed line glows");NEXT();break;
    case 34:{   /* an unapplied edit in the study, and at the same moment a change of the same block elsewhere */
        const char *t=lab_textdoc_text(doc(a)),*at=strstr(t,"mesh 5 mm");check(a,at!=NULL,"the study line is in the text");if(!at)break;
        size_t off=(size_t)(at-t)+5;lab_textpane_focus(pane,&a->ui);lab_textdoc_select(lab_readable_doc(a),off,off+1);type(a,"4");
        check(a,!lab_question_set_force(a,study_named(a,"Does it hold"),3000).code,"the load changed elsewhere");NEXT();break;}
    case 35:check(a,lab_readable_conflict(a)&&has(a,"mesh 4 mm")&&!has(a,"3 kN"),"an unapplied edit in a block that changed elsewhere is not overwritten: a banner asks");
        lab_acceptance_control(a,"Use the new version",0);NEXT();break;
    case 36:WAIT(!lab_readable_conflict(a)&&!lab_readable_dirty(a),10,"the person chose");
        check(a,has(a,"3 kN")&&has(a,"mesh 5 mm"),"the new version of the block is in the text");NEXT();break;
    case 37:{   /* UI-4 step 4b: an agent works in its isolated draft: three changes, none of them in the model yet */
        const LabProject *p=lab_project(a->editor);char args[200];bool ok=agent_open(a,token,"GPT");check(a,ok,"an agent session (it declares itself GPT) with its isolated draft");if(!ok)break;
        snprintf(args,sizeof args,"{\"id\":\"%" PRIu64 "\",\"expression\":\"12 mm\"}",parameter_named(a,"thickness"));ok=!strstr(agent_call(a,token,"parameter.set",args),"\"error\"");
        snprintf(args,sizeof args,"{\"id\":\"%" PRIu64 "\",\"z\":-2500}",lab_structural_load_at(p,0)->id);ok=ok&&!strstr(agent_call(a,token,"structural.load.set",args),"\"error\"");
        snprintf(args,sizeof args,"{\"id\":\"%" PRIu64 "\",\"limit\":0.0008}",lab_requirement_at(p,0)->id);ok=ok&&!strstr(agent_call(a,token,"requirement.set",args),"\"error\"");
        check(a,ok,"it changes the thickness, the force and a limit in its draft");revision=lab_project_revision(lab_project(a->editor));lab_ui_clear_focus(&a->ui);NEXT();pause=3;break;}
    case 38:WAIT(lab_readable_reviewing(a)&&r->review.changes==3,10,"the draft appears in the text as a diff");
        {const char *t=lab_textdoc_text(lab_textpane_doc(lab_readable_pane(a,3)));
            check(a,strstr(t,"thickness = 10 mm")&&strstr(t,"thickness = 12 mm")&&strstr(t,"force 2.5 kN down")&&strstr(t,"≤ 0.8 mm"),"the proposal shows each changed line twice: what is (red) and what it would be (green)");
            check(a,has(a,"thickness = 10 mm")&&lab_project_revision(lab_project(a->editor))==revision,"the live model is untouched until the person decides");
            check(a,lab_ui_find(&a->ui,"Accept",0,&(LabRect){0})&&lab_ui_find(&a->ui,"Reject",0,&(LabRect){0})&&!strcmp(r->review.who,"GPT"),"a slim bar: GPT proposes 3 changes · Accept · Reject");}
        lab_acceptance_hold(a,"ui4e-1-diff");lab_acceptance_control(a,"Accept",0);t0=now;NEXT();pause=0;break;
    case 39:{WAIT(!lab_readable_reviewing(a)&&has(a,"thickness = 12 mm")&&has(a,"force 2.5 kN"),10,"Accept applies the draft");
        char tip[200]="";check(a,marked_by(a,"thickness = 12 mm","GPT",tip,sizeof tip)&&marked_by(a,"force 2.5 kN","GPT",NULL,0),"the lines it changed glow and carry who changed them");
        check(a,strstr(tip,"declared by the client, not verified")!=NULL,"the tooltip says the identity is the one the agent declared, not verified");
        if(!strstr(r->said,"Applied (GPT): thickness 10 mm → 12 mm, force 3 kN → 2.5 kN and 1 more"))printf("said: %s\n",r->said);
        check(a,strstr(r->said,"Applied (GPT): thickness 10 mm → 12 mm, force 3 kN → 2.5 kN and 1 more")!=NULL,"the bottom of the scene says what was applied, in the words of the text");
        check(a,lab_undo(a->editor).code==LAB_OK&&lab_redo(a->editor).code==LAB_OK,"the proposal is one undo step");
        long l=line_with(a,"thickness = 12 mm");LabRect box;check(a,l>=0&&lab_textpane_author_rect(lab_readable_pane(a,0),(size_t)l,&box),"GPT is written in the gutter");
        if(l>=0&&lab_textpane_author_rect(lab_readable_pane(a,0),(size_t)l,&box))lab_app_event(a,&(LabEvent){.kind=LAB_EVENT_MOVE,.x=box.x+box.w*.5f,.y=box.y+box.h*.5f});NEXT();pause=0;break;}
    case 40:WAIT(now-t0>1.2,5,"the tooltip");lab_acceptance_hold(a,"ui4e-2-attribution");
        {bool listed=false;for(size_t k=0;k<r->recent_count;k++)listed|=!strcmp(r->recent[k].who,"GPT");check(a,listed,"the change is in the recent changes");}lab_acceptance_control(a,"More",0);NEXT();break;
    case 41:lab_acceptance_control(a,"Recent changes",0);NEXT();break;
    case 42:{check(a,lab_ui_overlay_is_open(&a->ui,lab_id("recent")),"⋯ → Recent changes lists who changed what and when");size_t k=0;while(k+1<r->recent_count&&strcmp(r->recent[k].who,"GPT"))k++;
        char label[96];snprintf(label,sizeof label,"%.40s · %zu line%s",r->recent[k].who,r->recent[k].lines,r->recent[k].lines==1?"":"s");lab_acceptance_hold(a,"ui4e-3-recent");lab_acceptance_control(a,label,0);NEXT();break;}
    case 43:{long l=line_with(a,"part \"L bracket\"");size_t c=lab_textdoc_line_of(doc(a),lab_textdoc_cursor(doc(a)));check(a,l>=0&&c>=(size_t)l&&c<(size_t)l+4,"a click on it scrolls the text there");
        bool ok=agent_open(a,token,"Claude");char args[200];snprintf(args,sizeof args,"{\"id\":\"%" PRIu64 "\",\"expression\":\"20 mm\"}",parameter_named(a,"thickness"));ok=ok&&!strstr(agent_call(a,token,"parameter.set",args),"\"error\"");
        check(a,ok,"a second agent proposes another thickness");lab_ui_clear_focus(&a->ui);revision=lab_project_revision(lab_project(a->editor));NEXT();pause=3;break;}
    case 44:WAIT(lab_readable_reviewing(a)&&!strcmp(r->review.who,"Claude"),10,"its proposal is on show");lab_acceptance_control(a,"Reject",0);NEXT();pause=2;break;
    case 45:WAIT(!lab_readable_reviewing(a),10,"Reject closes the proposal");
        check(a,has(a,"thickness = 12 mm")&&!has(a,"20 mm")&&lab_project_revision(lab_project(a->editor))==revision,"and leaves the model as it was");NEXT();break;
    case 46:{   /* the owner's notes on 4b and ui6: the agent selector reads "Agent: None" when no AI is used; its menu holds None and API and the two modes of Agent changes */
        char words[64];lab_readable_agent_words(a,words,sizeof words);check(a,!strcmp(words,"Agent: None"),"no AI agent: the selector reads exactly \"Agent: None\"");
        lab_acceptance_control(a,"Agent",0);NEXT();break;}
    case 47:check(a,lab_ui_overlay_is_open(&a->ui,lab_id("runs-on"))&&lab_ui_find(&a->ui,"None",0,&(LabRect){0})&&lab_ui_find(&a->ui,"API",0,&(LabRect){0})&&lab_ui_find(&a->ui,"Ask before applying",0,&(LabRect){0})&&lab_ui_find(&a->ui,"Apply automatically",0,&(LabRect){0})&&!r->auto_apply,
            "the Agent menu: None or API, and its changes asked before applying (the default) or applied automatically");
        lab_acceptance_hold(a,"ui4e-n1-agent-menu");lab_acceptance_control(a,"Apply automatically",0);NEXT();break;
    case 48:{check(a,r->auto_apply&&lab_readable_auto_load()&&!lab_ui_overlay_is_open(&a->ui,lab_id("runs-on")),"Apply automatically is chosen, and kept for this user");
        bool ok=agent_open(a,token,"GPT");char args[200];snprintf(args,sizeof args,"{\"id\":\"%" PRIu64 "\",\"z\":-3000}",lab_structural_load_at(lab_project(a->editor),0)->id);ok=ok&&!strstr(agent_call(a,token,"structural.load.set",args),"\"error\"");
        check(a,ok,"an agent changes the force in its draft");saw_bar=false;lab_ui_clear_focus(&a->ui);NEXT();t0=now;pause=0;break;}
    case 49:{bool bar=lab_readable_reviewing(a)||lab_node_rect_named(a->tree,"review-bar",0,&(LabRect){0});saw_bar|=bar;
        WAIT(has(a,"force 3 kN"),10,"the draft is applied by itself once the agent pauses");
        check(a,!saw_bar,"no Accept or Reject bar on the way");check(a,now-t0>=AUTO_SETTLE*.9,"applied once the session was quiet, not in the middle of its edits");
        char tip[200]="";check(a,marked_by(a,"force 3 kN","GPT",tip,sizeof tip)&&strstr(tip,"applied automatically")!=NULL,"its line glows with GPT, and the tooltip says it was applied automatically");
        check(a,r->recent_count&&!strcmp(r->recent[0].who,"GPT")&&r->recent[0].automatic,"it is in the recent changes, marked auto");
        check(a,strstr(r->said,"Applied automatically (GPT): force 2.5 kN → 3 kN")!=NULL,"the bottom of the scene says it in a sentence: Applied automatically (GPT): force 2.5 kN → 3 kN");
        LabAgentHost *h=lab_app_agent_host(a);check(a,h&&h->sessions[lab_agent_session_count(h)-1].state==AGENT_READY&&h->sessions[lab_agent_session_count(h)-1].draft,"the session goes on: still open, on the same draft (step 4e)");
        lab_acceptance_hold(a,"ui4e-n2-auto-applied");
        check(a,lab_undo(a->editor).code==LAB_OK&&lab_redo(a->editor).code==LAB_OK,"one undo step");NEXT();t0=now;pause=0;break;}
    case 50:{if(now-t0<5)return;   /* the agent pauses five seconds, then goes on in the same session */
        char args[200];snprintf(args,sizeof args,"{\"id\":\"%" PRIu64 "\",\"expression\":\"14 mm\"}",parameter_named(a,"thickness"));
        check(a,!strstr(agent_call(a,token,"parameter.set",args),"\"error\""),"after a pause of five seconds the agent goes on in the same session: no error, no new session");NEXT();t0=now;pause=0;break;}
    case 51:{WAIT(has(a,"thickness = 14 mm"),10,"its next change is applied by itself too");
        LabAgentHost *h=lab_app_agent_host(a);check(a,h&&h->sessions[lab_agent_session_count(h)-1].state==AGENT_READY,"the session is still open");
        check(a,!strstr(agent_call(a,token,"draft.commit","{}"),"\"error\"")&&h->sessions[lab_agent_session_count(h)-1].state==AGENT_APPLIED,"and the agent's own draft.commit closes it, as before");
        bool ok=agent_open(a,token,"Claude");char args[200];snprintf(args,sizeof args,"{\"id\":\"%" PRIu64 "\",\"expression\":\"16 mm\"}",parameter_named(a,"thickness"));ok=ok&&!strstr(agent_call(a,token,"parameter.set",args),"\"error\"");
        check(a,ok&&!lab_question_set_force(a,study_named(a,"Does it hold"),3200).code,"a second agent drafts a thickness while the live model moves on");NEXT();t0=now;pause=0;break;}
    case 52:{WAIT(lab_readable_reviewing(a)&&!r->review.current,10,"a draft made on an older model is never forced: once the agent pauses, the bar asks");
        LabAgentHost *h=lab_app_agent_host(a);check(a,h&&h->sessions[lab_agent_session_count(h)-1].state==AGENT_READY,"it is not thrown away by itself: the session stays open");
        check(a,kept_thickness(a),"the model keeps its thickness");check(a,strstr(r->review.why,"older model")!=NULL,"the bar says why");
        char args[200];snprintf(args,sizeof args,"{\"id\":\"%" PRIu64 "\",\"z\":-3300}",lab_structural_load_at(lab_project(a->editor),0)->id);
        check(a,!strstr(agent_call(a,token,"structural.load.set",args),"\"error\""),"the agent can go on meanwhile: no error");
        lab_acceptance_hold(a,"ui4e-n3-stale-waits");lab_acceptance_control(a,"Reject",0);NEXT();pause=2;break;}
    case 53:{WAIT(!lab_readable_reviewing(a),10,"the person rejects it");LabAgentHost *h=lab_app_agent_host(a);
        check(a,h&&h->sessions[lab_agent_session_count(h)-1].state==AGENT_REJECTED&&kept_thickness(a),"Reject is draft.discard: the session is REJECTED, the model unchanged");
        lab_acceptance_control(a,"More",0);NEXT();break;}
    case 54:check(a,lab_ui_find(&a->ui,"Ask before applying",0,&(LabRect){0})&&lab_ui_find(&a->ui,"Apply automatically",0,&(LabRect){0}),"⋯ → Settings has the same choice");
        lab_acceptance_hold(a,"ui4e-n4-settings");lab_acceptance_control(a,"Ask before applying",0);NEXT();break;
    case 55:{check(a,!r->auto_apply&&!lab_readable_auto_load(),"back to Ask before applying, kept");lab_ui_overlay_close(&a->ui,lab_id("hud-more"));(void)gx;(void)gy;NEXT();break;}
    case 56:if(!ui6_acceptance(a,now))return;NEXT();break;   /* ui6: the cube, the tooltip after a click, the Agent menu and its settings, the assistant tab */
    case 57:lab_acceptance_control(a,"More views",0);NEXT();break;
    case 58:check(a,lab_ui_overlay_is_open(&a->ui,lab_id("views"))&&lab_ui_find(&a->ui,"Right",0,&(LabRect){0}),"▾ under the cube lists the views");lab_acceptance_hold(a,"ui4e-n6-views");lab_acceptance_control(a,"Iso",0);NEXT();break;
    case 59:WAIT(!lab_readable_view_easing(a),3,"the turn to Iso ends");
        check(a,a->standard_view==6&&!lab_ui_overlay_is_open(&a->ui,lab_id("views")),"Iso turns it back");NEXT();break;
    case 60:lab_acceptance_control(a,"assistant",0);NEXT();break;
    case 61:check(a,lab_assistant_active(a)&&lab_readable_active(a),"the assistant tab hosts the Assistant, next to the scene");lab_acceptance_control(a,"notes",0);NEXT();break;
    case 62:check(a,lab_textpane_focused(lab_readable_pane(a,1),&a->ui),"the notes tab is a text of its own");type(a,"Ask the supplier about the 6061 sheet.");NEXT();break;
    case 63:check(a,!has(a,"6061 sheet"),"notes are not the model");lab_acceptance_control(a,"model",0);NEXT();break;
    case 64:lab_theme_set(LAB_THEME_DARK,true);key(a,LAB_KEY_ESCAPE,false,false);lab_ui_clear_focus(&a->ui);NEXT();pause=3;break;
    case 65:if(hold_alone(a,"ui4e-a8-dark"))break;lab_theme_set(LAB_THEME_LIGHT,false);a->selected=lab_entity_count(lab_project(a->editor))?lab_entity_at(lab_project(a->editor),0)->id:0;lab_acceptance_control(a,"More",0);NEXT();break;
    case 66:lab_acceptance_control(a,"All settings for the selection",0);NEXT();break;
    case 67:check(a,lab_model_active(a)&&lab_model_details_open(a)&&a->selected,"⋯ → All settings opens the full form of the selected part (the Model chapter with its Details)");
        lab_acceptance_control(a,"‹ Simple view",0);NEXT();break;
    case 68:check(a,lab_readable_active(a),"and one click brings the two panes back");lab_acceptance_control(a,"More",0);NEXT();break;
    case 69:lab_acceptance_control(a,"Result",0);NEXT();break;
    case 70:check(a,lab_result_active(a)&&!lab_readable_active(a),"⋯ → Result opens the former Result chapter");lab_acceptance_control(a,"‹ Simple view",0);NEXT();break;
    case 71:check(a,lab_readable_active(a),"the two panes again");free(kept);kept=NULL;
        lab_acceptance_control(a,"Project",0);NEXT();pause=2;break;
    case 72:check(a,lab_ui_overlay_is_open(&a->ui,lab_id("project"))&&lab_ui_find(&a->ui,"The selected part as STL",0,&(LabRect){0})&&!lab_ui_find(&a->ui,"Share",0,&(LabRect){0}),"SAVE ▾ is the one menu for saving and exporting; there is no Share (and no note of what comes later)");
        lab_acceptance_hold(a,"ui6-save-menu");lab_acceptance_control(a,"Save",0);NEXT();pause=3;break;
    case 73:{WAIT(!lab_app_unsaved(a),10,"the project is saved");lab_readable_notes_flush(a);
        char notes_file[128];snprintf(notes_file,sizeof notes_file,"%s/readable.notes",readable_path);FILE *f=fopen(notes_file,"r");char buffer[8192]="";size_t n=f?fread(buffer,1,sizeof buffer-1,f):0;buffer[n]=0;if(f)fclose(f);
        check(a,strstr(buffer,"6061 sheet")&&strstr(buffer,"# the part")&&strstr(buffer,"# what we want to know"),"the notes and the comments are in readable.notes, beside the manifest");
        lab_acceptance_control(a,"Reload",0);NEXT();pause=3;break;}
    case 74:{long c=line_with(a,"# the part"),pl=line_with(a,"part \"L bracket\""),cs=line_with(a,"# how it is held and loaded"),st=line_with(a,"static study \"Does it hold\"");
        check(a,c>=0&&pl==c+1&&cs>=0&&st==cs+1,"reopened: every comment is back above its record");
        check(a,strstr(lab_textdoc_text(lab_textpane_doc(lab_readable_pane(a,1))),"6061 sheet")!=NULL,"and the notes tab is back");
        lab_acceptance_control(a,"More",0);NEXT();break;}
    case 75:lab_acceptance_control(a,"Text: every field",0);NEXT();pause=3;break;
    case 76:{long cs=line_with(a,"# how it is held and loaded"),st=line_with(a,"static study \"Does it hold\""),cw=line_with(a,"# what we want to know"),ask=line_with(a,"ask \"how much");
        check(a,r->depth==LAB_DEPTH_ALL&&cs>=0&&st==cs+1&&cw>=0&&ask==cw+1,"a full re-render at every field keeps the comments above their records");
        lab_acceptance_control(a,"More",0);NEXT();break;}
    case 77:lab_acceptance_control(a,"Text: what differs only",0);NEXT();pause=2;break;
    case 78:{   /* a circuit in phrases: the controlled arm, built from its script */
        FILE *f=fopen("examples/controlled-arm.labscript","r");LabEditor *e=lab_editor_create();bool ok=f&&e;char text[2048],out[8192];
        while(ok&&fgets(text,sizeof text,f)){if(text[0]=='#'||text[0]=='\n')continue;if(!strncmp(text,"save",4))break;ok=!lab_console(e,text,out,sizeof out).code;}
        if(f)fclose(f);if(ok&&lab_in_transaction(e))ok=!lab_commit(e).code;
        ok=ok&&lab_acceptance_project(circuit_path,false,false)&&!lab_save(e,circuit_path).code;lab_editor_destroy(e);
        LabResult rr=ok?lab_app_open_project(a,circuit_path):(LabResult){.code=LAB_IO};check(a,ok&&!rr.code,"the controlled arm opens");NEXT();pause=20;break;}
    case 79:{check(a,has(a,"battery \"Battery12V\"")&&has(a,"motor \"Motor0\"")&&has(a,"between \"BatteryBus\" and \"ElectricalGround\"")&&has(a,"adc 0 reads \"Encoder0\"")&&has(a,"revolute joint \"Arm\" to \"Base\""),"its circuit, controller and joint are written as phrases");
        long l=line_with(a,"net \"ElectricalGround\"");size_t last=lab_textdoc_lines(doc(a))?lab_textdoc_lines(doc(a))-1:0;if(l>=0)lab_readable_reveal_line(a,(size_t)l+24<last?(size_t)l+24:last);lab_ui_clear_focus(&a->ui);NEXT();pause=2;break;}
    case 80:{long l=line_with(a,"# electrical");if(l>=0)lab_readable_reveal_line(a,(size_t)l);lab_ui_clear_focus(&a->ui);
        check(a,lab_textpane_changed_count(lab_readable_pane(a,0),now)==0&&lab_textpane_scroll(lab_readable_pane(a,0))>0,"a project opened has no marks of the one before; its circuit is in view");NEXT();pause=4;break;}
    case 81:lab_acceptance_hold(a,"ui4e-5-circuit");a->saved_serial=lab_editor_content_serial(a->editor);NEXT();break;
    case 82:if(!sketch_acceptance(a,now))return;lab_theme_set(LAB_THEME_SYSTEM,true);a->quit=true;NEXT();break;   /* step 4e: the sketch mode */
    default:break;
    }
#undef NEXT
#undef WAIT
}
