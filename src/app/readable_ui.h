#ifndef LAB_READABLE_UI_H
#define LAB_READABLE_UI_H
/* Phase UI-4: the internals of the two-pane screen, shared by readable_shell.c (the panes, live sync, the round buttons), readable_scene.c (the scene: what the
   text says drawn on the geometry, the selection between the two, the popover of an object, the result in place) and readable_library.c (the + library).
   Nothing here is an API: the agents keep the Engineering API, MCP and labscript. */
#include "assistant_ui.h"
#include "result_view.h"
#include "lab/readable.h"
#include "lab/textpane.h"
#include <time.h>

/* The two-pane screen: a charcoal top bar, a white text pane with flat tabs, a white scene without a floor grid, flat
   round buttons. The rest of the application keeps the design tokens; this screen paints its own surfaces with these colours, in both appearances. */
typedef struct {
    LabColor bar,bar_text,bar_name,bar_muted,bar_link,bar_button,bar_button_text,share,share_text;
    LabColor pane,tabs,rule,tab_text,tab_on_text,line_number,code,keyword,name,quantity,comment,ok,info,warn,error;
    LabColor scene,part,edge,load,support_fill,support_line,support_text,hint,hint_strong,stat,chip_border,chip_text,select;
    LabColor run,add,more,stop,on_round;
    LabColor card,card_border,card_shadow,pill_ok,pill_ok_text,pill_bad,pill_bad_text,pill_warn,pill_warn_text,muted,legend_text;
    LabColor menu,menu_category,menu_text,menu_muted,menu_hover,menu_rule;
} LabSimpleStyle;
const LabSimpleStyle *lab_simple_style(void);   /* by the appearance in force (lab_design()->dark) */
LabColor lab_simple_mix(LabColor a,LabColor b,float t);

/* The structure of the text (lab_readable_lines), kept per revision of the document and of the project. */
typedef struct { LabReadableLine *line;size_t count,capacity;uint64_t doc,project; } LabTextStructure;

/* UI-4 step 4b (readable_review.c): who changed the model, the latest changes made elsewhere, and an agent's isolated draft shown as a diff. */
#define LAB_ATTRIBUTIONS 32
#define LAB_RECENT 12
typedef struct { uint64_t revision;char who[40],tooltip[200];bool automatic; } LabAttribution;   /* the revision of the live model `who` made (an API session, the Assistant, a script, ...); automatic: applied without the person's Accept */
typedef struct { char who[40],tooltip[200],key[200],note[120];time_t when;size_t line,lines;bool automatic; } LabRecentChange;   /* key: the block of the first changed line (it is found again after edits); note: a draft that was NOT applied, and why (lines 0) */
typedef struct {
    bool on,hidden,current,valid;long session;unsigned changes,records;   /* on: a draft differs from the live model; current: made on the live revision; valid: Accept is allowed */
    char who[64],tooltip[200],why[200];uint64_t key[6];
    size_t first;                                                          /* the first changed line of the diff, scrolled to when it appears */
    uint64_t activity;double quiet_since;bool waiting,auto_failed;        /* "Apply automatically": the draft's last edit or call, and whether it is left to apply (or be rejected) by itself */
} LabReview;
/* The view cube at the top right of the scene: its six faces as drawn in the last frame (screen points), for the click that turns the scene to that side. ui6: a face is an affine image of
   the square [-1,1]² (o + su·u + sv·v on the screen; n, ax_u, ax_v its normal and axes in the model, -1/0/1 per component), so a point on it says a face, an edge or a corner. */
typedef struct { float x[4],y[4],facing;bool visible;unsigned view;float ox,oy,ux,uy,vx,vy;signed char n[3],ax_u[3],ax_v[3]; } LabCubeFace;
#define CUBE_DRAG 4.0f         /* a press on the cube that moves farther than this (points) orbits the camera; less is a click that snaps to a view */
#define CUBE_EDGE 0.6f         /* on a face, |su| or |sv| beyond this is the band of an edge (both: a corner) */
#define VIEW_EASE 0.35         /* seconds of the eased turn to a view */
#define CUBE_DOUBLE 0.4        /* a second click on the cube within this (seconds) goes home, to the iso view */

/* UI-4 step 4e: the sketch mode of the scene (readable_sketch.c). The session is a list of finished actions replayed on a fork of the live model (the draft): an action is
   one step of the session's undo, the draft is rebuilt when the live model moves (an agent, the text), and Done publishes it as one undo step of the model. */
typedef enum { SKETCH_OFF,SKETCH_PLANE,SKETCH_DRAW,SKETCH_DONE } LabSketchStage;
typedef enum { TOOL_LINE,TOOL_RECT,TOOL_CIRCLE,TOOL_ARC,TOOL_FILLET,TOOL_CHAMFER,TOOL_DIMENSION,TOOL_COUNT } LabSketchTool;
typedef enum { ACT_POLYGON,ACT_LINES,ACT_RECT,ACT_CIRCLE,ACT_ARC,ACT_CORNER,ACT_DIMENSION } LabSketchActKind;
typedef struct { bool made;unsigned index;LabId id; } LabSketchRef;   /* an element the session made (its order among them), or one the sketch already had (its ID) */
typedef struct {
    LabSketchActKind kind;bool construction;unsigned count;LabVec2 p[LAB_POLYGON_POINTS+1];double r,start,sweep;   /* geometry in sketch coordinates (metres, radians) */
    LabSketchRef a,b;unsigned a_point,b_point,what;char expression[LAB_EXPR_CAP];   /* a corner (what 0 fillet, 1 chamfer) or a dimension (what 0 line, 1 width, 2 height, 3 radius, 4 edge) */
} LabSketchAct;
#define LAB_SKETCH_ACTS 192
#define LAB_SKETCH_MADE 288
typedef struct {
    LabSketchStage stage;
    LabId part,plane_feature,sketch,under;LabPlane plane;bool new_plane,editing;double outward;   /* the setup; under: the solid whose face was picked; outward: +1/-1, its face normal along the plane's */
    char part_name[96],plane_name[96],sketch_name[96],offset[LAB_EXPR_CAP];unsigned target;   /* target: the part a new sketch goes into (0 a new part, k the k-th part) */
    LabEditor *draft;uint64_t built_on;LabId d_part,d_sketch,made[LAB_SKETCH_MADE];unsigned made_count;
    LabSketchAct *act;unsigned acts,redo;
    LabSketchTool tool;bool construction;LabVec2 click[LAB_POLYGON_POINTS+2];unsigned clicks;
    char typed[2][64];unsigned field;bool typing;char typed_error[120];
    LabSketchAct pending;bool popping,pop_focus;char pop_error[200];   /* the corner or dimension the popover asks a size for */
    LabSolvedSketch solved;LabProfile profile;bool solved_ok,profile_ok;char note[200];bool note_bad;
    LabVec3 o,u,v,n;LabCamera before,from,to;double ease_at,escape_at;bool easing;
    unsigned done_kind;char done_value[LAB_EXPR_CAP],done_error[200];bool done_focus;
    LabVec2 face_anchor[96];unsigned face_anchors;   /* a sketch on a face: the face's outline (its profile's ends, middles and centres, its centre) to snap to */
    int hover_plane,hover_chip;   /* the plane stage: the base plane under the pointer in the scene, and the chip under it (-1 none) */
} LabSketchSession;

/* What the scene shows of a record: a support, a load, a region, a part. */
typedef enum { SEL_NONE,SEL_PART,SEL_REGION,SEL_SUPPORT,SEL_LOAD,SEL_STUDY,SEL_ASK } LabSceneKind;
typedef struct { LabSceneKind kind;long index;LabId id; } LabSceneObject;   /* index: in its table (structural.bc, structural.load, ...); id: the record's ID */
#define LAB_SCENE_GLYPHS 64
typedef struct { LabSceneObject object;LabRect box;float x0,y0,x1,y1;bool segment; } LabSceneGlyph;   /* the clickable place of a glyph in the window, this frame */

struct LabReadableUi {
    LabTextPane *model,*notes;unsigned tab;float split;bool dragging;
    const LabEditor *editor;uint64_t revision,own_revision,doc_seen,base_doc,tried_doc;double last_edit;bool apply_now,was_focused,failed;size_t problems;
    char *base,*agreed;LabReadableDepth depth;
    bool conflict;char conflict_what[160];uint64_t theirs_revision;char *theirs;
    bool ran,running,stopped;double run_started,run_seconds;unsigned run_count;uint64_t first_job,last_job;char run_message[200];
    uint64_t notes_key[6];char status[200];
    /* UI-4 step 4a */
    char said[200];double said_at;bool said_error,said_warn;      /* the last sentence for something the person did not see happen, said for a few seconds on the scene */
    LabTextStructure structure;
    LabSceneObject selected,hovered,popover;                      /* the object of the text block with the caret (or clicked), under the pointer, of the open popover */
    size_t caret_line_seen;uint64_t caret_doc_seen;bool select_from_scene;
    LabSceneGlyph glyph[LAB_SCENE_GLYPHS];unsigned glyph_count;   /* filled by the overlay draw, read by the next press */
    LabRect popover_anchor;bool popover_details;float card_bottom;
    bool picking;LabSceneObject pick;char pick_hint[120];          /* "click the face": the support or load whose face the next click on the part sets */
    LabId result_study;unsigned field;bool show_result;LabLegend legend;   /* the question whose field the scene shows; field 0 stress, 1 deformation */
    bool restore_result;   /* C2: a project was opened: its saved result of the model as it is is shown without ▶ */
    bool peak_valid;LabVec3 peak;double peak_value;char peak_where[96];
    char add_query[128];unsigned add_selected,add_expanded;size_t framed_parts;   /* add_expanded: the groups of the + library whose every record type is listed */
    LabCubeFace cube[6];
    /* ui6: the cube is dragged to orbit and clicked to snap (a face, an edge, a corner) with an eased turn; home is the iso view */
    bool cube_down,cube_dragged,view_easing;float cube_x,cube_y,cube_last_x,cube_last_y,cube_click_x,cube_click_y;double cube_click_at,view_ease_at;LabCamera view_from,view_to,view_last;
    bool down,dragged,press_ok,pending_click,was_running;float press_x,press_y;   /* a press on the scene: a drag orbits, a click selects (on release) */
    /* UI-4 step 4b */
    LabAttribution attribution[LAB_ATTRIBUTIONS];unsigned attribution_next;uint64_t away_revision;   /* away: the revision last seen while the chapters were on show */
    LabRecentChange recent[LAB_RECENT];size_t recent_count;
    LabTextPane *review_pane;LabReview review;int *review_owner;size_t review_owners;   /* the folding of the proposal: unchanged details under their unchanged line */
    LabReadableComment *comment;size_t comment_count;char notes_path[LAB_PATH_CAP];uint64_t comments_doc,notes_doc;bool notes_dirty,notes_loaded;double notes_changed;
    /* the owner's notes on 4b */
    bool auto_apply;                                              /* Agent changes: false "Ask before applying" (the bar, Accept, Reject), true "Apply automatically"; per user (agent_changes.txt) */
    /* step 4e */
    LabSketchSession sketch;LabReference card_face;               /* card_face: the face a click on a part opened its card from (its sketch: "Edit sketch") */
};
#define LAB_STRESS_CLIP 0.98   /* the stress colours of the scene end at this quantile of the element values (result_view.h, LabFieldView.clip) */
#define SAID_SECONDS 2.5         /* a sentence is on show this long, then fades in SAID_FADE */
#define SAID_ERROR_SECONDS 6.0   /* an error, or a draft that was not applied */
#define SAID_FADE 0.6
#define AUTO_SETTLE 1.5          /* "Apply automatically": an agent's draft is applied once the session has been quiet this long (its burst of edits is over) */
#define VIEW_CUBE 96.0f          /* the box of the view cube at the top right of the scene */
static inline struct LabReadableUi *lab_readable_ui(const LabApp *a){return a->readable;}

#define LAB_LIBRARY_FIELD 0x80000003u
/* readable_shell.c */
bool lab_readable_pop_begin(LabApp *app,const char *overlay,LabRect anchor,LabPlace place,float width);
void lab_readable_pop_end(LabApp *app);
void lab_readable_pop_title(LabApp *app,const char *text);
void lab_readable_menu_row(LabTree *tree,const char *id,unsigned idx,const char *label,const char *detail,LabIcon icon,bool enabled);
LabTextDoc *lab_readable_doc(const LabApp *app);
const LabTextStructure *lab_readable_structure(LabApp *app);
void lab_readable_say(LabApp *app,const char *message,bool error);
void lab_readable_warn(LabApp *app,const char *message);
void lab_readable_agent_words(const LabApp *app,char *out,size_t capacity);   /* the agent selector of the top bar: "Agent: None", "Agent: API", "Agent: API · auto" (ui6) */   /* said like an error (longer, orange): something that did not happen as asked */
/* The line (from 0) that writes record `index` of table `record` in the text, -1 when the text does not show it (not applied yet, or written elsewhere). */
long lab_readable_line_of(LabApp *app,const char *record,long index);
/* Put the caret at the start of a line, scroll it into view and flash it (a click in the scene). */
void lab_readable_reveal_line(LabApp *app,size_t line);

/* The merge of the live sync with `theirs` in place of the model's text: the person's document as it would read after that model (an agent's draft). malloc'd, NULL on failure. */
char *lab_readable_merge_preview(LabApp *app,const char *theirs);
/* The person's document (the model tab), the formatter's text at the last agreement. */
const char *lab_readable_base(const LabApp *app);
/* The key of the top-level block a line belongs to (the words of its first line up to ':'), and the line where a block with that key starts now (-1). */
void lab_readable_block_key(const char *text,size_t line,char *key,size_t capacity);
long lab_readable_block_line(const char *text,const char *key);
void lab_readable_focus_review(LabApp *app,bool on);

/* readable_review.c */
/* Who made the change from revision `from` (exclusive) to `to`: the attributions recorded in between, joined; "elsewhere" when none was recorded. `automatic`: every one of them
   was applied without the person's Accept (may be NULL). */
void lab_readable_who(LabApp *app,uint64_t from,uint64_t to,char *who,size_t who_capacity,char *tooltip,size_t tooltip_capacity,bool *automatic);
void lab_readable_remember_change(LabApp *app,const char *who,const char *tooltip,const char *key,size_t line,size_t lines,bool automatic,const char *note);
/* Agent changes, a per-user setting (the state directory, beside the appearance): ask before applying an agent's draft (the default), or apply it automatically. */
bool lab_readable_auto_apply(const LabApp *app);
bool lab_readable_auto_load(void);
LabResult lab_readable_set_auto_apply(LabApp *app,bool on,bool save);
void lab_readable_review_tick(LabApp *app);
void lab_readable_review_before_apply(LabApp *app);   /* Apply automatically: an agent's current changes go in before the person's typing is applied (step 4e) */
void lab_readable_review_owners(void *app,const char *text,size_t lines,int *owner);   /* the fold structure of the proposal (LabTextFoldFn) */
bool lab_readable_reviewing(const LabApp *app);          /* the model tab shows an agent's proposal as a diff */
void lab_readable_review_bar(LabApp *app);               /* the slim bar over the text: "GPT proposes 3 changes · Accept · Reject" */
void lab_readable_review_after_run(LabApp *app);
LabResult lab_readable_review_decide(LabApp *app,bool accept);   /* tests and acceptance: as a click on Accept or Reject */
void lab_readable_recent_popover(LabApp *app,LabRect anchor);
void lab_readable_recent_after(LabApp *app);

/* readable_notes.c */
void lab_readable_notes_open(LabApp *app);               /* the sidecar of the project now open: the notes tab and the comments */
void lab_readable_notes_tick(LabApp *app,double now);    /* saves the sidecar after a pause */
void lab_readable_notes_flush(LabApp *app);              /* saves it now when something is unsaved */
void lab_readable_comments_capture(LabApp *app);         /* the comments of the person's document, when it changed since the last capture */
char *lab_readable_comments_restore(LabApp *app,const char *text);   /* `text` with every comment the sidecar knows put back above its record; NULL: nothing to add */
size_t lab_readable_comment_count(const LabApp *app);

/* readable_scene.c */
void lab_readable_scene_draw(LabApp *app,LabCanvas *canvas,LabRect view);   /* the 2D marks on top (labels, arrows, the peak) */
void lab_readable_scene_declare(LabApp *app,LabRect view);         /* HUD: the result card, the legend, the field line, the view chip */
void lab_readable_scene_overlays(LabApp *app);                     /* the popover of an object */
void lab_readable_scene_overlays_after(LabApp *app);
void lab_readable_scene_after_run(LabApp *app);
bool lab_readable_scene_event(LabApp *app,const LabEvent *event);
void lab_readable_scene_click(LabApp *app,float x,float y);                 /* tests and acceptance: a click released at a point of the scene */
bool lab_readable_glyph_point(LabApp *app,LabSceneKind kind,long index,float *x,float *y);   /* where the glyph of an object was drawn in the last frame */
bool lab_readable_part_point(LabApp *app,LabId part,float *x,float *y);   /* a point of the scene over a part and over no glyph */
void lab_readable_scene_start_pick(LabApp *app,LabSceneObject object,const char *hint);
void lab_readable_scene_open_card(LabApp *app,LabSceneObject object,float x,float y);   /* tests: the card of an object, as a click on it opens it */
void lab_readable_show_result(LabApp *app,LabId study,unsigned field);              /* tests: the field of a study on show (0 stress, 1 deformation) */
void lab_readable_scene_tick(LabApp *app);
/* A quantity as a label of the scene shows it: through the display formatter (lab/format.h), never the exact text ("6.58 N", not "6.579736267392906 N"). */
void lab_readable_display_quantity(double si,LabReadableUnit unit,char *out,size_t capacity);
LabSceneObject lab_readable_object_of_line(LabApp *app,size_t line);
bool lab_readable_result_shown(const LabApp *app);
void lab_readable_scene_status(LabApp *app,char *out,size_t capacity,bool *strong);   /* the HUD sentence after the round buttons, in result view */
void lab_readable_bottom_line(LabApp *app,char *out,size_t capacity,LabColor *color);   /* the sentence on show at the bottom of the scene, "" when none */
bool lab_readable_cube_point(LabApp *app,unsigned view,float *x,float *y);   /* the middle of the face of the view cube that turns the scene to a standard view, as drawn last (tests) */
/* ui6: a point on the cube where a click looks along `dir` (a face: one axis; an edge: two; a corner: three; components -1/0/1), as drawn last (tests); false when that part is hidden. */
bool lab_readable_cube_point_dir(LabApp *app,const int dir[3],float *x,float *y);
bool lab_readable_cube_target(LabApp *app,float x,float y,int dir[3]);   /* what a click at a point of the cube looks along (tests) */
void lab_readable_look_along(LabApp *app,const int dir[3],bool ease);     /* turn the scene to look along a direction of the cube, framed; eased or at once */
void lab_readable_view_home(LabApp *app);                                 /* the iso view, framed, eased */
bool lab_readable_view_easing(const LabApp *app);
bool lab_readable_cube_event(LabApp *app,const LabEvent *event);           /* the drag or the release of a press that began on the cube */

/* readable_scene.c, for the sketch mode */
bool lab_readable_pick_face(LabApp *app,float x,float y,LabReference *out);   /* the face of a part under a point of the scene */
void lab_readable_highlight_face(LabApp *app,const LabReference *face,LabColor color);   /* drawn over the part in the 3D pass */
void lab_readable_scene_parts(LabApp *app,bool dimmed);                       /* the parts as the scene draws them; dimmed: the sketch mode */

/* readable_sketch.c (step 4e): the sketch mode of the scene */
bool lab_readable_sketching(const LabApp *app);
void lab_readable_sketch_destroy(LabApp *app);              /* the window closes: the draft of a session that was not finished */
void lab_readable_sketch_begin(LabApp *app,LabId sketch);    /* 0: a new sketch, the plane first (+ → Profile); else "Edit sketch" of that sketch */
void lab_readable_sketch_tick(LabApp *app);
void lab_readable_sketch_render(LabApp *app);                /* the 3D pass: the face the plane would be taken from */
void lab_readable_sketch_draw(LabApp *app,LabCanvas *canvas,LabRect view);   /* the 2D pass: grid, sketch, preview, snap marker and guides, typed values */
void lab_readable_sketch_hud(LabApp *app,LabRect view);      /* in place of the round buttons: the plane bar, the tool bar, the prompt after Done */
void lab_readable_sketch_overlays(LabApp *app);              /* the popover of a fillet, a chamfer or a dimension */
void lab_readable_sketch_after_run(LabApp *app);
void lab_readable_sketch_overlays_after(LabApp *app);
bool lab_readable_sketch_event(LabApp *app,const LabEvent *event);
void lab_readable_sketch_click(LabApp *app,float x,float y);
bool lab_readable_sketch_note(LabApp *app,char *out,size_t capacity,bool *bad);   /* the validity of the profile, said on the bottom line of the scene */
LabId lab_readable_sketch_of_line(LabApp *app,size_t line);  /* the sketch a line of the text writes (its own line, or one of its elements), 0 none */
LabId lab_readable_sketch_of_face(LabApp *app,const LabReference *face);   /* the sketch whose profile made a face */
/* Tests and acceptance: as the person would do it. */
LabResult lab_readable_sketch_plane(LabApp *app,LabPlane plane);              /* a base plane chip */
LabResult lab_readable_sketch_on_face(LabApp *app,float x,float y);           /* a click on a face in the plane stage */
void lab_readable_sketch_set_tool(LabApp *app,LabSketchTool tool);
bool lab_readable_sketch_screen(LabApp *app,LabVec2 point,float *x,float *y); /* where a point of the sketch is on the screen */
void lab_readable_sketch_open_popover(LabApp *app,float x,float y);           /* a click with the fillet, chamfer or dimension tool */
LabResult lab_readable_sketch_apply_popover(LabApp *app,const char *value);  /* the value typed in it, then Enter */
void lab_readable_sketch_type(LabApp *app,const char *text);                 /* typed while drawing (then Enter: lab_readable_sketch_key) */
void lab_readable_sketch_key(LabApp *app,int key);
LabResult lab_readable_sketch_done(LabApp *app);
LabResult lab_readable_sketch_make(LabApp *app,unsigned kind,const char *value);   /* the prompt after Done: 0 extrude, 1 revolve, 2 cut through */

/* readable_library.c */
void lab_readable_library(LabApp *app,LabRect anchor);
void lab_readable_library_after(LabApp *app);
bool lab_readable_library_key(LabApp *app,const LabEvent *event);
size_t lab_readable_library_count(void);   /* every item the + library offers (tests) */
bool lab_readable_library_pick(LabApp *app,const char *title);   /* tests and acceptance: as a click on the item */
#endif
