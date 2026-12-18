#ifndef LAB_UI_H
#define LAB_UI_H
#include "lab/render.h"
#include "lab/platform.h"
#include "lab/design.h"
#include "lab/icons.h"
typedef enum { LAB_EVENT_MOVE, LAB_EVENT_DOWN, LAB_EVENT_UP, LAB_EVENT_SCROLL, LAB_EVENT_KEY, LAB_EVENT_TEXT, LAB_EVENT_BLUR } LabEventKind;
enum { LAB_KEY_ENTER=256,LAB_KEY_ESCAPE,LAB_KEY_BACKSPACE,LAB_KEY_DELETE,LAB_KEY_TAB,LAB_KEY_LEFT,LAB_KEY_RIGHT,LAB_KEY_UP,LAB_KEY_DOWN,LAB_KEY_HOME,LAB_KEY_END,LAB_KEY_PAGE_UP,LAB_KEY_PAGE_DOWN };
/* ctrl is Command on the Mac; alt is Option (word moves in the text pane). */
typedef struct { LabEventKind kind; float x,y,dx,dy,scroll; int button,key; unsigned character; bool ctrl,shift,alt; LabAction action; } LabEvent;
/* Registry of the controls declared in the frame: acceptance finds them by label; `layer` and `visible` (the rectangle intersected with the clip is not empty) let it prefer a control a user could click. */
typedef struct {unsigned id;LabRect rect;char label[96];unsigned layer;bool visible;} LabUiControl;
/* Rectangles that take input away from every lower layer (popover, modal scrim, floating palette). Kept for one frame: a rectangle cannot be clicked before it has been drawn once, so the
   previous frame's blockers are exact for user input and are what old rect-literal widgets consult. `panel` is the part whose outside click dismisses `overlay` (0: not dismissable). */
typedef struct {LabRect rect,panel;unsigned layer,overlay;} LabUiBlocker;
typedef struct {unsigned id,layer;bool modal;unsigned opened;} LabUiOverlay;
typedef struct {unsigned id,used;float x,y;} LabUiScroll;
typedef struct {LabRect rect;unsigned layer;} LabUiRegion;
typedef struct {
    float mouse_x,mouse_y;
    /* where the last press happened: a click is tested against this point, never against the current mouse */
    float click_x,click_y;
    float wheel,wheel_x,wheel_y;bool wheel_pending;
    unsigned layer,frame;bool consumed,controls_overflow,focus_seen,down;
    LabUiBlocker blockers[8],next_blockers[8];unsigned blocker_count,next_blocker_count;
    LabUiOverlay overlays[4];unsigned overlay_count;
    LabUiScroll scrolls[32];LabUiRegion scroll_regions[16],next_scroll_regions[16];unsigned scroll_region_count,next_scroll_region_count;
    bool clicked,claimed,select_all,quantity_error;
    unsigned focus,commit,next_focus;
    unsigned fields[96]; size_t field_count;
    char edit[1024],submitted[1024];
    size_t cursor,anchor;
    LabRect text_rect;unsigned text_id;float text_scroll;
    size_t diag_at;char diag_text[128];   /* a diagnostic of the code editor: 1 + the byte it points at (0: none) and its words; set with lab_ui_text_diagnostic before the editor is drawn, every frame */
    char tooltip[160],hover_label[160];double hover_since;
    /* ui6: a tooltip hides on a press and when a menu opens, and stays hidden until the pointer leaves the control it belongs to (tip_hold_rect) and comes back.
       tooltip_rect: the control of this frame's tooltip; tip_rect: the one of the last frame; tooltip_shown: drawn in the last frame (tests). */
    LabRect tooltip_rect,tip_rect,tip_hold_rect;bool tip_hold,tooltip_shown;
    LabUiControl controls[1024];unsigned control_count;
    unsigned section_ids[64];bool section_closed[64];unsigned section_count;
} LabUi;
bool lab_contains(LabRect rect,float x,float y);
/* Layers: 0 base and old widgets, 1 floating HUD, 2 popover, 3 modal, 4 tooltip. Old widgets run at layer 0; the layout engine sets ui->layer while it draws an overlay. */
unsigned lab_ui_block_layer(const LabUi *ui,float x,float y);
bool lab_ui_hit(const LabUi *ui,const LabCanvas *canvas,LabRect rect);     /* hover at the mouse */
bool lab_ui_press(const LabUi *ui,const LabCanvas *canvas,LabRect rect);   /* a press that began in the rectangle */
void lab_ui_push_blocker(LabUi *ui,LabRect rect,LabRect panel,unsigned layer,unsigned overlay);
void lab_ui_push_scroll_region(LabUi *ui,LabRect rect,unsigned layer);
void lab_ui_overlay_open(LabUi *ui,unsigned id,unsigned layer,bool modal);
void lab_ui_overlay_close(LabUi *ui,unsigned id);
bool lab_ui_overlay_is_open(const LabUi *ui,unsigned id);
bool lab_ui_modal_open(const LabUi *ui);
LabUiScroll *lab_ui_scroll(LabUi *ui,unsigned id);
void lab_ui_event(LabUi *ui,const LabEvent *event);
void lab_ui_end(LabUi *ui);
void lab_ui_clear_focus(LabUi *ui);
void lab_ui_begin(LabUi *ui);
void lab_ui_finish(LabUi *ui,LabCanvas *canvas);
bool lab_ui_insert(LabUi *ui,const char *text);
void lab_ui_copy_selection(const LabUi *ui,char *out,size_t capacity);
void lab_ui_tooltip(LabUi *ui,LabRect rect,const char *text);
bool lab_ui_find(const LabUi *ui,const char *label,unsigned id,LabRect *rect);
void lab_ui_register(LabUi *ui,const LabCanvas *canvas,unsigned id,LabRect rect,const char *label);
bool lab_ui_field_display(LabUi *ui,LabCanvas *canvas,unsigned id,LabRect rect,const char *value,const char *display,LabFontFace face,char *output,size_t capacity);
bool lab_ui_icon_button(LabUi *ui,LabCanvas *canvas,LabRect rect,LabIcon icon,const char *label,const char *help,bool selected);
bool lab_ui_section(LabUi *ui,LabCanvas *canvas,unsigned id,LabRect rect,const char *label,LabIcon icon);
bool lab_ui_tree_row(LabUi *ui,LabCanvas *canvas,LabRect rect,LabIcon icon,const char *label,unsigned depth,bool selected,bool expanded,bool warning);
bool lab_ui_toggle(LabUi *ui,LabCanvas *canvas,LabRect rect,const char *label,bool *value);
bool lab_ui_button(LabUi *ui,LabCanvas *canvas,LabRect rect,const char *label,bool selected);
bool lab_ui_field(LabUi *ui,LabCanvas *canvas,unsigned id,LabRect rect,const char *value,char *output,size_t capacity);
/* byte < 0 clears it. */
void lab_ui_text_diagnostic(LabUi *ui,long byte,const char *text);
bool lab_ui_textarea(LabUi *ui,LabCanvas *canvas,unsigned id,LabRect rect,const char *value,char *output,size_t capacity);
bool lab_ui_enabled_button(LabUi *ui,LabCanvas *canvas,LabRect rect,const char *label,bool enabled);
bool lab_ui_quantity(LabUi *ui,LabCanvas *canvas,unsigned id,LabRect rect,double *value,const char *unit);
#endif
