#ifndef LAB_SKETCH_H
#define LAB_SKETCH_H
#include "lab/cad.h"
typedef enum { LAB_SOLVE_FULL,LAB_SOLVE_UNDER,LAB_SOLVE_CONFLICT,LAB_SOLVE_FAILED } LabSolveState;
typedef struct { LabSolveState state; unsigned variables,rank,dof,iterations,redundant; double residual; } LabSolveDiagnostics;
typedef struct { LabSketchElement definition; double value[6]; } LabSolvedElement;
/* A fillet or chamfer constraint with its evaluated radius/distance (metres); applied by lab_profile_extract, never by the solver. */
typedef struct { LabSketchConstraint definition; double value; } LabSolvedCorner;
typedef struct { LabId feature; LabPlane plane; double offset; LabSolvedElement *elements;size_t count;LabSolveDiagnostics diagnostics; LabSolvedCorner *corners;size_t corner_count; } LabSolvedSketch;
/* Output must be empty; caller frees it even after errors (diagnostics may remain). */
LabResult lab_solve_sketch(const LabProject *project,LabId feature,LabSolvedSketch *out);
void lab_solved_sketch_free(LabSolvedSketch *sketch);
const LabSolvedElement *lab_solved_element(const LabSolvedSketch *sketch,LabId id);
typedef struct { double x,y; } LabVec2;
typedef struct { LabId element;unsigned side;bool arc;LabVec2 a,b,center;double radius,start,sweep; } LabCurve;
typedef struct { LabCurve *curves;size_t count;int parent,depth;double area,perimeter,mx,my,qxx,qxy; } LabLoop;
typedef struct { LabLoop *loops;size_t count;LabPlane plane;double offset,area,perimeter,mx,my,qxx,qxy;LabVec2 minimum,maximum; } LabProfile;
/* Output must be empty; owns loops/curves on success, cleared on failure. */
LabResult lab_profile_extract(const LabSolvedSketch *sketch,LabProfile *out);
void lab_profile_free(LabProfile *profile);
LabVec3 lab_plane_point(LabPlane plane,double offset,double x,double y,double normal);
bool lab_profile_contains(const LabProfile *profile,LabVec2 point);
LabVec2 lab_curve_point(const LabCurve *curve,double t);
/* v0.1 Booleans of two profiles on the same plane (src/cad/boolean.c). `b` is already in the frame of `a`. The result keeps the element/side of
   every curve it came from (a curve split in pieces keeps it on every piece), lies on the plane and offset of `a`, and is a valid profile (the
   checks of lab_profile_extract) or an error that says why. `feature` is the ID the result messages carry. */
typedef enum { LAB_BOOLEAN_UNION,LAB_BOOLEAN_DIFFERENCE,LAB_BOOLEAN_INTERSECTION } LabBooleanOp;
LabResult lab_profile_boolean(const LabProfile *a,const LabProfile *b,LabBooleanOp op,LabId feature,LabProfile *out);
/* A copy of `in` moved by the rigid in-plane map p -> (c*p.x - s*p.y*m + tx, s*p.x + c*p.y*m + ty) with m = -1 for a reflection (y mirrored
   first), +1 otherwise; loops keep interior-left orientation. */
LabResult lab_profile_transform(const LabProfile *in,double c,double s,bool reflect,double tx,double ty,LabProfile *out);
LabResult lab_profile_copy(const LabProfile *in,LabProfile *out);
#endif
