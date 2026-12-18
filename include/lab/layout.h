#ifndef LAB_LAYOUT_H
#define LAB_LAYOUT_H
/* UI-1 layout engine. A frame declares a tree of boxes (row / column / stack), the engine measures and arranges it (flex-lite: fixed, content-sized and growing children, min/max, padding, gap,
   alignment, text with ellipsis or wrapping, scroll containers), resolves input against explicit layers and draws it, all inside lab_tree_run, so results are available in the same frame.
   Everything is in logical points; all edges are snapped to the device pixel grid (scale 1 or 2), so Retina is correct by construction. Nothing is positioned by literal coordinates. */
#include "lab/ui.h"
#define LAB_NODE_MAX 4096
#define LAB_TEXT_ARENA 65536
#define LAB_LAYER_MAX 8
typedef enum { LAB_LAY_ROW,LAB_LAY_COLUMN,LAB_LAY_STACK } LabLayAxis;
typedef enum { LAB_SZ_FIT,LAB_SZ_FIXED,LAB_SZ_GROW } LabSizeKind;
/* Main axis: START CENTER END BETWEEN (only without growing children). Cross axis: STRETCH (default) START CENTER END. */
typedef enum { LAB_MAIN_START,LAB_MAIN_CENTER,LAB_MAIN_END,LAB_MAIN_BETWEEN } LabMain;
typedef enum { LAB_CROSS_STRETCH,LAB_CROSS_START,LAB_CROSS_CENTER,LAB_CROSS_END } LabCross;
typedef struct { LabSizeKind kind;float value,min,max; } LabSize;
#define LAB_FIT ((LabSize){LAB_SZ_FIT,0,0,0})
#define LAB_PX(v) ((LabSize){LAB_SZ_FIXED,(v),0,0})
#define LAB_GROW(weight) ((LabSize){LAB_SZ_GROW,(weight),0,0})
#define LAB_FILL LAB_GROW(1)
#define LAB_FIT_MAX(m) ((LabSize){LAB_SZ_FIT,0,0,(m)})
#define LAB_GROW_MIN(weight,m) ((LabSize){LAB_SZ_GROW,(weight),(m),0})
typedef enum { LAB_ROLE_TEXT,LAB_ROLE_MUTED,LAB_ROLE_ACCENT,LAB_ROLE_DISABLED,LAB_ROLE_ON_PRIMARY,LAB_ROLE_SUCCESS,LAB_ROLE_WARNING,LAB_ROLE_ERROR,LAB_ROLE_INFO } LabRole;
typedef enum { LAB_TEXT_ELLIPSIS,LAB_TEXT_WRAP } LabOverflow;
typedef enum { LAB_TEXT_LEFT,LAB_TEXT_CENTERED,LAB_TEXT_RIGHT } LabTextAlign;
typedef struct {
    float size;LabFontFace face;bool bold;LabWeight weight;LabRole role;LabTextAlign align;LabOverflow overflow;
    unsigned max_lines;   /* WRAP: 0 = unlimited */
    unsigned min_chars;   /* ELLIPSIS: the smallest readable length; the node never shrinks below it (0: 3) */
    LabColor color;       /* UI-4: an explicit colour instead of the role's (used when its alpha is above 0), for a surface that paints its own look */
} LabTextStyle;
/* Painted look of a node: the kit maps a paint to token colours; interactive paints also react to hover, press, selection and disabled. */
typedef enum {
    LAB_PAINT_NONE,LAB_PAINT_SURFACE,LAB_PAINT_RAISED,LAB_PAINT_SECONDARY,LAB_PAINT_CARD,LAB_PAINT_POPOVER,LAB_PAINT_SCRIM,LAB_PAINT_HUD,
    LAB_PAINT_BUTTON_PRIMARY,LAB_PAINT_BUTTON_SECONDARY,LAB_PAINT_BUTTON_TERTIARY,LAB_PAINT_BUTTON_DANGER,LAB_PAINT_SEGMENT,LAB_PAINT_SEGMENT_TRACK,LAB_PAINT_CHIP,LAB_PAINT_ROW,LAB_PAINT_FIELD,
    LAB_PAINT_BANNER_INFO,LAB_PAINT_BANNER_SUCCESS,LAB_PAINT_BANNER_WARNING,LAB_PAINT_BANNER_ERROR,LAB_PAINT_PILL_NEUTRAL,LAB_PAINT_PILL_SUCCESS,LAB_PAINT_PILL_WARNING,LAB_PAINT_PILL_ERROR,LAB_PAINT_PILL_INFO,
    LAB_PAINT_HAIRLINE
} LabPaint;
enum { LAB_NODE_SCROLL_Y=1,LAB_NODE_SCROLL_X=2,LAB_NODE_INTERACTIVE=4,LAB_NODE_BLOCK=8,LAB_NODE_OVERLAP_OK=16,LAB_NODE_DISABLED=32,LAB_NODE_SELECTED=64,LAB_NODE_DECORATION=128,LAB_NODE_DASHED=256,LAB_NODE_CODE=512 };
/* LAB_NODE_CODE on a FIELD leaf: the multi-line code editor (line numbers, monospaced, caret and selection), with the diagnostic set by lab_ui_text_diagnostic. */
typedef enum { LAB_LEAF_NONE,LAB_LEAF_TEXT,LAB_LEAF_ICON,LAB_LEAF_FIELD,LAB_LEAF_VIEWPORT,LAB_LEAF_CUSTOM } LabLeafKind;
typedef enum { LAB_LAYER_BASE,LAB_LAYER_HUD,LAB_LAYER_POPOVER,LAB_LAYER_MODAL,LAB_LAYER_TOOLTIP } LabLayerKind;
typedef enum { LAB_PLACE_WINDOW,LAB_PLACE_BELOW,LAB_PLACE_ABOVE,LAB_PLACE_RIGHT,LAB_PLACE_LEFT,LAB_PLACE_INSIDE_BOTTOM,LAB_PLACE_INSIDE_TOP,LAB_PLACE_INSIDE_TOP_RIGHT,LAB_PLACE_CENTER } LabPlace;
typedef struct LabTree LabTree;
typedef struct LabLayNode LabLayNode;
typedef void (*LabDrawFn)(LabTree *tree,const LabLayNode *node,LabCanvas *canvas,void *user);
typedef struct {
    const char *id;unsigned idx;          /* string key hashed with the parent id; idx distinguishes list rows */
    LabLayAxis axis;LabSize w,h;float pad,padx,pady,pad_l,pad_t,pad_r,pad_b,gap;
    LabMain main;LabCross cross;
    const char *text;LabTextStyle ts;LabPaint paint;unsigned flags;
    const char *tooltip;                  /* shown after the hover delay; a truncated text node gets its full text automatically */
    const char *label;                    /* registry label for acceptance (defaults to the text) */
    LabLeafKind leaf;                     /* 0: inferred (draw -> custom, icon -> icon, text -> text); FIELD and VIEWPORT must be explicit */
    LabIcon icon;float icon_size;
    LabDrawFn draw;void *user;            /* LEAF_CUSTOM */
    unsigned field_id;double *quantity;const char *unit; /* LEAF_FIELD */
    float radius;                         /* 0: token for the paint */
    LabColor fill,fill_hover,stroke;      /* UI-4: an explicit fill (rounded by `radius`), its colour under the pointer and a 1-point outline; used when their alpha is above 0 */
} LabNodeSpec;
typedef struct { LabLayerKind layer;LabPlace place;LabRect anchor;float offset_x,offset_y,margin;LabSize w,h;bool block;unsigned overlay;const char *id; } LabLayerSpec;
LabTree *lab_tree_create(void);
void lab_tree_destroy(LabTree *tree);
/* Starts a frame. `window` is the whole drawable area, `reserved` a rectangle nothing in the BASE layer may touch (status bar / console), `scale` the device pixels per point. */
void lab_tree_begin(LabTree *tree,LabRect window,LabRect reserved,float scale);
/* A layer root; the nodes opened afterwards are its content until lab_layer_end. BASE: the root is the window. */
void lab_layer_begin(LabTree *tree,LabLayerSpec spec);
void lab_layer_end(LabTree *tree);
/* Opens a container: the nodes created until the matching lab_close are its children. */
LabLayNode *lab_open(LabTree *tree,LabNodeSpec spec);
void lab_close(LabTree *tree);
LabLayNode *lab_leaf(LabTree *tree,LabNodeSpec spec);
/* The id a node declared with this string and index will get under the currently open node. */
unsigned lab_tree_next_id(const LabTree *tree,const char *id,unsigned idx);
/* Lays out every layer, resolves input, draws and registers the controls. May be called once per tree per frame. */
void lab_tree_run(LabTree *tree,LabUi *ui,LabCanvas *canvas);
/* Layout only (tests, annotations that need rects before drawing). */
void lab_tree_layout(LabTree *tree);
unsigned lab_id(const char *name);
unsigned lab_id_child(unsigned parent,const char *name,unsigned idx);
/* True when the node declared with this string (any index) took the click this frame; lab_clicked_idx also gives the index. */
bool lab_clicked(const LabTree *tree,const char *id);
bool lab_clicked_idx(const LabTree *tree,const char *id,unsigned *idx);
unsigned lab_node_id(const LabLayNode *node);
/* The final rectangle of a node, for custom drawing. */
LabRect lab_node_box(const LabLayNode *node);
bool lab_clicked_id(const LabTree *tree,unsigned id);
bool lab_hot(const LabTree *tree,unsigned id);
bool lab_node_rect(const LabTree *tree,unsigned id,LabRect *rect);
/* By the string a node was declared with (first match; idx must match too), for anchors and scroll targets of the frame that was just built. */
bool lab_node_rect_named(const LabTree *tree,const char *name,unsigned idx,LabRect *rect);
unsigned lab_node_id_named(const LabTree *tree,const char *name,unsigned idx);
bool lab_field_result(const LabTree *tree,unsigned field_id,char *out,size_t capacity);
/* A quantity field edits a value that lives for the frame (declaration and drawing are separate steps); read the committed number after lab_tree_run. */
double *lab_tree_alloc_double(LabTree *tree,double value);
bool lab_quantity_result(const LabTree *tree,unsigned field_id,double *value);
bool lab_tree_overflowed(const LabTree *tree);
unsigned lab_tree_node_count(const LabTree *tree);
LabRect lab_tree_root_rect(const LabTree *tree,unsigned layer_index);
/* Invariants (A3). */
typedef enum { LAB_AUDIT_OVERLAP,LAB_AUDIT_CHILD_ESCAPES,LAB_AUDIT_OUTSIDE_WINDOW,LAB_AUDIT_UNDER_RESERVED,LAB_AUDIT_TEXT_CUT,LAB_AUDIT_MIN_VIOLATION,LAB_AUDIT_OFF_GRID,LAB_AUDIT_OVERFLOW,LAB_AUDIT_PRIMARY,LAB_AUDIT_KINDS } LabAuditKind;
typedef struct { LabAuditKind kind;unsigned a,b;LabRect ra,rb;char text[48]; } LabViolation;
typedef struct { unsigned counts[LAB_AUDIT_KINDS],total,nodes,texts;LabViolation first[16];unsigned first_count; } LabAudit;
void lab_tree_audit(const LabTree *tree,LabAudit *out);
const char *lab_audit_name(LabAuditKind kind);
#endif
