#ifndef LAB_NONLINEAR_CURVES_VIEW_H
#define LAB_NONLINEAR_CURVES_VIEW_H
#include "app.h"
#include "nonlinear_curves.h"
/* The equilibrium-path chart of ANALYZE (Mac cycle 23, part C): draws the LabCurveModel of one nonlinear result with the project's own canvas, design tokens
   (Inter / JetBrains Mono, Dark and Light themes) and widgets. The state belongs to the structural UI; the data and its rules are in nonlinear_curves.h.

   What the picture says, and how it says it without colour alone:
   * stability: STABLE solid green, UNSTABLE dashed red, UNKNOWN dotted grey (the style survives a colour-blind reader and a grey print);
   * critical points: a marker per kind (circle: limit point, diamond: simple bifurcation, square: multiple bifurcation / cluster, ring with "?": indeterminate, vertical bar:
     inertia change of a load-controlled path), numbered; click or choose one in the list to read its type, load factor, bracket, the three tests and the eigenvalues;
   * branches: fundamental and secondary, chosen with the chips above the plot (the others are dimmed, never hidden), each labelled at its end;
   * the end of the path: a banner above the plot says COMPLETE (requested stop), STOPPED AT A CRITICAL POINT or PARTIAL PATH with its cause, and the last point is
     marked accordingly. A path that is not complete never carries the green banner. */
#define LAB_CURVE_BRANCH_ALL 3u
typedef struct {
    LabCurveX x;LabCurveY y;unsigned branch;size_t marker;bool rejected,leave;   /* leave: "Other views" was pressed, the caller moves on to the next view of the nonlinear plot */
    const LabNonlinearResult *source;size_t source_increments;LabCurveX built_x;LabCurveY built_y;bool built;LabCurveModel model;
    LabPlotTransform transform;     /* the plot of the last frame: data to pixels (picking, acceptance checks) */
} LabCurveView;
void lab_curve_view_destroy(LabCurveView *view);
/* Draws the chart in `area`; rebuilds the model when the result or an axis changes. */
void lab_curve_view_draw(LabApp *app,LabCurveView *view,const LabNonlinearResult *result,LabRect area);
/* The pixel position of a critical point of the last frame, for picking in tests. */
bool lab_curve_view_marker_position(const LabCurveView *view,size_t marker,float *x,float *y);
/* The chart state of the structural UI (acceptance checks), NULL before the first structural result. */
const LabCurveView *lab_result_curves(const LabApp *app);
#endif
