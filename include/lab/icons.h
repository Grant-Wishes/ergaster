#ifndef LAB_ICONS_H
#define LAB_ICONS_H
#include "lab/render.h"
/* The icons of the interface: the filled rounded set chosen by the owner ("B, pieno arrotondato", assets/icons, 24-unit grid), drawn from a table of paths generated at build time
   (tools/generate_icons.py) and rasterised at the exact device size into the glyph atlas, so an icon is as crisp as the text beside it and takes the colour it is given. The first
   37 names are the ones of the earlier stroke set, kept so that every caller draws the new glyph of the same meaning. */
typedef enum { LAB_ICON_NONE,LAB_ICON_PART,LAB_ICON_SKETCH,LAB_ICON_WIRE,LAB_ICON_CODE,
    LAB_ICON_PLAY,LAB_ICON_CHART,LAB_ICON_AGENT,LAB_ICON_SAVE,LAB_ICON_OPEN,LAB_ICON_UNDO,
    LAB_ICON_REDO,LAB_ICON_ADD,LAB_ICON_DELETE,LAB_ICON_SEARCH,LAB_ICON_EYE,LAB_ICON_PAUSE,
    LAB_ICON_RESET,LAB_ICON_STEP,LAB_ICON_SETTINGS,LAB_ICON_WARNING,LAB_ICON_INFO,LAB_ICON_CHECK,
    LAB_ICON_CLOSE,LAB_ICON_CHEVRON,LAB_ICON_DOWN,LAB_ICON_EXTRUDE,LAB_ICON_REVOLVE,
    LAB_ICON_PATTERN,LAB_ICON_MEASURE,LAB_ICON_FRAME,LAB_ICON_SUN,LAB_ICON_MOON,
    LAB_ICON_MONITOR,LAB_ICON_ASSEMBLY,LAB_ICON_MATERIAL,LAB_ICON_JOINT,
    /* bar, menus and commands */
    LAB_ICON_STOP,LAB_ICON_MORE,LAB_ICON_EXPORT,LAB_ICON_EDIT,LAB_ICON_HOME,LAB_ICON_ASSISTANT,LAB_ICON_DOCS,LAB_ICON_HISTORY,LAB_ICON_NOTES,LAB_ICON_CONSOLE,LAB_ICON_UNFOLD,LAB_ICON_FOLD,
    /* states and verdicts */
    LAB_ICON_MEETS,LAB_ICON_FAILS,LAB_ICON_UNDETERMINED,LAB_ICON_NOT_EVALUATED,LAB_ICON_STALE,LAB_ICON_SOLVING,LAB_ICON_READY,
    /* shapes and CAD operations */
    LAB_ICON_CYLINDER,LAB_ICON_PROFILE,LAB_ICON_PLANE,LAB_ICON_CUT,LAB_ICON_UNION,LAB_ICON_SUBTRACT,LAB_ICON_INTERSECT,
    /* sketch */
    LAB_ICON_LINE,LAB_ICON_POLYLINE,LAB_ICON_RECTANGLE,LAB_ICON_CIRCLE,LAB_ICON_ARC,LAB_ICON_FILLET,LAB_ICON_CHAMFER,LAB_ICON_DIMENSION,LAB_ICON_CONSTRUCTION,
    /* supports and loads */
    LAB_ICON_FIXED,LAB_ICON_CLAMPED,LAB_ICON_ROLLER,LAB_ICON_FORCE,LAB_ICON_PRESSURE,LAB_ICON_MOMENT,LAB_ICON_GRAVITY,LAB_ICON_TEMPERATURE,
    /* studies and questions */
    LAB_ICON_STATIC,LAB_ICON_MODAL,LAB_ICON_BUCKLING,LAB_ICON_CONVERGENCE,LAB_ICON_MESH,LAB_ICON_SAFETY,LAB_ICON_DEFLECTION,LAB_ICON_MASS,LAB_ICON_ASK,
    /* circuits, fluids, mechanics, heat */
    LAB_ICON_BATTERY,LAB_ICON_MOTOR,LAB_ICON_PUMP,LAB_ICON_PIPE,LAB_ICON_FLUID,LAB_ICON_SPRING,LAB_ICON_FLAME,
    LAB_ICON_COUNT } LabIcon;
/* Draws the icon centred in `rect` (its side is the smaller of width and height), on the device pixel grid, in `color` (alpha included). */
void lab_icon(LabCanvas *canvas,LabIcon icon,LabRect rect,LabColor color);
const char *lab_icon_name(LabIcon icon);
LabIcon lab_icon_lookup(const char *name);

/* The table (src/ui/icons.generated.h). A layer is a path on the 24-unit grid: verbs M, L, C (three points), Z, absolute coordinates; it is filled (non-zero, or even-odd) and/or
   stroked with round caps and joins, at an opacity; a KNOCK layer takes its coverage away from what the layers before it drew (a hole: transparent on any background). */
typedef enum { LAB_ICON_LAYER_FILL=1,LAB_ICON_LAYER_STROKE=2,LAB_ICON_LAYER_EVENODD=4,LAB_ICON_LAYER_KNOCK=8 } LabIconLayerFlags;
typedef struct { const char *verbs;const float *points;float stroke_width,opacity;unsigned flags; } LabIconLayer;
typedef struct { const char *name;const LabIconLayer *layers;unsigned count; } LabIconShape;
/* The shape an icon draws (NULL for NONE), or the one of a file of assets/icons by its name ("chevron-down"). */
const LabIconShape *lab_icon_shape(LabIcon icon);
const LabIconShape *lab_icon_shape_named(const char *name);
unsigned lab_icon_shape_count(void);
const LabIconShape *lab_icon_shape_at(unsigned index);
/* The coverage (0..255, px*px bytes, rows from the top) of `layers` drawn at px device pixels for the 24 units. Each pixel is the coverage of a one-pixel box estimated from the signed
   distance from its centre to the outline (exact for an edge that lies on the pixel grid), curves flattened to a twentieth of a pixel. False for px outside 1..256 or a malformed path. */
bool lab_icon_raster(const LabIconLayer *layers,unsigned count,int px,unsigned char *coverage);
#endif
