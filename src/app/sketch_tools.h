#ifndef LAB_SKETCH_TOOLS_H
#define LAB_SKETCH_TOOLS_H
/* UI-4 step 4e: the geometry of the sketch mode of the scene (readable_sketch.c), with no window and no editor, so that it is tested on its own (tests/test_ui_layout.c,
   "sketch tools"): where a point snaps, what a polyline becomes, the arc through three points, a grid step that reads well. All coordinates are sketch coordinates in metres. */
#include "lab/sketch.h"

/* What a point snaps to, by priority: an existing point of the sketch (a point, a line end, a corner of a rectangle, an arc end), a centre (circle, arc), a midpoint of a
   line or a side, then an alignment with such a point (the guides: same x and/or same y), then the grid. */
typedef enum { LAB_SK_FREE,LAB_SK_GRID,LAB_SK_ALIGN,LAB_SK_MID,LAB_SK_CENTER,LAB_SK_END } LabSketchSnapKind;
typedef struct { LabVec2 p;LabSketchSnapKind kind; } LabSketchAnchor;
typedef struct {
    LabVec2 point;LabSketchSnapKind kind;
    bool vertical,horizontal;LabVec2 from_x,from_y;   /* an alignment guide: the point snapped to the x of from_x (a vertical guide) and/or the y of from_y */
} LabSketchSnap;
/* The anchors of the solved elements (construction ones included): points, line ends and middles, rectangle corners and the middles of its sides, circle centres, arc ends and
   centres. A polygon's vertices are its point elements. Returns how many (at most `capacity`). */
size_t lab_sketch_anchors(const LabSolvedSketch *sketch,LabSketchAnchor *out,size_t capacity);
/* A grid step that reads well (1, 2 or 5 times a power of ten), as mantissa and exponent of millimetres, for a view `span` metres wide: about `cells` cells. */
typedef struct { int mantissa,exponent; } LabSketchGrid;
LabSketchGrid lab_sketch_grid(double span,double cells);
double lab_sketch_grid_step(LabSketchGrid grid);   /* metres */
/* The value of the grid line nearest to v (metres), exactly the double the CAD expression "<k·step> mm" evaluates to (strtod of the decimal times 0.001), so that it is
   written back as that short decimal. */
double lab_sketch_grid_round(double v,LabSketchGrid grid);
/* v (metres) moved by at most 0.1 pm to the nearest value a short decimal of millimetres evaluates to ("29.999999999999996 mm" back to "30 mm"); else v. */
double lab_sketch_tidy(double v);
/* `radius` metres: how near the pointer must be. The extra anchors (the points already clicked of the element being drawn) count as ends. */
LabSketchSnap lab_sketch_snap(LabVec2 p,const LabSketchAnchor *anchors,size_t count,double radius,LabSketchGrid grid,bool grid_on);

/* The clicks of the polyline tool. Closed (the last click on the first point, within `tolerance`, after at least three points): a polygon of the points before it. Otherwise
   lines between consecutive points (an open chain). Repeated points are dropped. `out` holds at most LAB_POLYGON_POINTS + 1 points; *count says how many it got. */
typedef enum { LAB_POLY_NOTHING,LAB_POLY_LINES,LAB_POLY_POLYGON,LAB_POLY_TOO_MANY } LabPolylineKind;
LabPolylineKind lab_sketch_polyline(const LabVec2 *clicks,size_t count,double tolerance,LabVec2 *out,size_t *out_count);
/* The arc from a through c to b: centre, radius, start angle (at a) and signed sweep (radians, |sweep| < 2π). False when the three points are (nearly) on a line. */
bool lab_sketch_arc3(LabVec2 a,LabVec2 b,LabVec2 c,LabVec2 *center,double *radius,double *start,double *sweep);
/* The distance from p to the segment ab (metres). */
double lab_sketch_segment_distance(LabVec2 p,LabVec2 a,LabVec2 b);
#endif
