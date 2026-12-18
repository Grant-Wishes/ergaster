#ifndef LAB_CAD_TYPES_H
#define LAB_CAD_TYPES_H
#include "lab/parameters.h"
#define LAB_ELEMENT_VALUES 6
#define LAB_POLYGON_POINTS 32
#define LAB_GEOMETRY_VERSION 1
#define LAB_LINEAR_TOL 1e-9
#define LAB_ANGULAR_TOL 1e-9
#define LAB_RELATIVE_TOL 1e-10
#define LAB_MIN_GEOMETRY 1e-6
#define LAB_MAX_GEOMETRY 1e3
/* Semantic references are scoped to a Part; they are never transient face indices. */
typedef enum { LAB_XY,LAB_XZ,LAB_YZ } LabPlane;
typedef enum { LAB_AXIS_X,LAB_AXIS_Y,LAB_AXIS_Z } LabAxis;
/* v0.1 Booleans (docs/GEOMETRY.md, "Booleans"): UNION/CUT/INTERSECT take `input` = A (an Extrude, a Revolve or another Boolean) and
   `reference` = B (any solid feature), evaluated as a 2D Boolean of the profiles when the result is one sweep; every other case is refused. */
typedef enum { LAB_FEATURE_SKETCH,LAB_FEATURE_EXTRUDE,LAB_FEATURE_REVOLVE,
    LAB_FEATURE_LINEAR,LAB_FEATURE_RADIAL,LAB_FEATURE_MIRROR,LAB_FEATURE_PLANE,
    LAB_FEATURE_UNION,LAB_FEATURE_CUT,LAB_FEATURE_INTERSECT } LabFeatureType;
#define LAB_FEATURE_LAST LAB_FEATURE_INTERSECT
#define LAB_FEATURE_BOOLEAN(t) ((t)==LAB_FEATURE_UNION||(t)==LAB_FEATURE_CUT||(t)==LAB_FEATURE_INTERSECT)
typedef struct {
    LabId id,part,input,reference;
    LabFeatureType type;
    uint32_t version;
    LabPlane plane;
    LabAxis axis;
    bool symmetric;
    char name[LAB_NAME_CAP];
    /* Extrude distance; revolve angle; pattern count/spacing; construction offset. */
    char expression[4][LAB_EXPR_CAP];
} LabFeature;
typedef struct { LabId id,part; LabUnitKind kind; char name[64],expression[LAB_EXPR_CAP]; } LabParameter;
typedef enum { LAB_SKETCH_POINT,LAB_SKETCH_LINE,LAB_SKETCH_RECTANGLE,LAB_SKETCH_CIRCLE,
    LAB_SKETCH_ARC,LAB_SKETCH_POLYGON } LabElementType;
typedef struct {
    LabId id,sketch;
    LabElementType type;
    bool construction;
    unsigned fixed_mask; /* Explicit driving coordinates; all other coordinates are solver variables. */
    char expression[LAB_ELEMENT_VALUES][LAB_EXPR_CAP];
    unsigned point_count;
    LabId points[LAB_POLYGON_POINTS];
} LabSketchElement;
/* FILLET and CHAMFER are not equations: they round or cut one line-line corner of the profile after the sketch is solved (docs/GEOMETRY.md,
   "Corners"). The corner is point a_point of element a: a line end (b, when given, is the other line, b_point its end), a point (a polygon
   vertex), or a rectangle corner a_point 0..3; the expression is the radius or the setback distance. The solver skips them. */
typedef enum { LAB_COINCIDENT,LAB_HORIZONTAL,LAB_VERTICAL,LAB_DISTANCE,LAB_RADIUS,
    LAB_DIAMETER,LAB_ANGLE_CONSTRAINT,LAB_PARALLEL,LAB_PERPENDICULAR,LAB_EQUAL,LAB_CONCENTRIC,
    LAB_FILLET,LAB_CHAMFER } LabConstraintType;
#define LAB_CONSTRAINT_LAST LAB_CHAMFER
#define LAB_CONSTRAINT_CORNER(t) ((t)==LAB_FILLET||(t)==LAB_CHAMFER)
typedef struct {
    LabId id,sketch,a,b;
    LabConstraintType type;
    unsigned a_point,b_point; /* line endpoint 0/1; other elements use center/point 0 */
    char expression[LAB_EXPR_CAP];
} LabSketchConstraint;
#endif
