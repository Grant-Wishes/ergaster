#ifndef LAB_NONLINEAR_CURVES_H
#define LAB_NONLINEAR_CURVES_H
#include "lab/nonlinear.h"
/* Equilibrium path of a nonlinear structural result (ANALYZE): load factor against a control quantity, one polyline per
   (branch, stability) stretch, a marker per critical point, the rejected attempts, and the way the path ended.

   This file is the DATA of the chart (no drawing, no LabApp): src/app/structural_editor.c draws it, tests/test_nonlinear_curves.c checks it.
   Everything is derived from the increments the solver published; nothing is interpolated except the position of a critical point inside its
   bracket (the bracket is part of the marker), and nothing is smoothed.

   Rules of 23E / 23H that the chart keeps:
   * a path that is not COMPLETE never looks complete: `end` is CRITICAL (load control stopped at an inertia change) or PARTIAL (an arc-length run
     that ended on ARC_STEP_TOO_SMALL / ARC_NO_CONVERGENCE / ARC_CAPACITY, or any result with complete = false) and says why;
   * an unstable stretch is never drawn as a stable one: the stability class of EVERY increment decides the style of the stretch it belongs to;
   * INDETERMINATE and a cluster are results, shown as such; nothing is forced into a limit point or a bifurcation. */
typedef enum { LAB_CURVE_X_MAX_DISPLACEMENT,LAB_CURVE_X_ARC_LENGTH,LAB_CURVE_X_CONTROL,LAB_CURVE_X_COUNT } LabCurveX;
typedef enum { LAB_CURVE_Y_LOAD,LAB_CURVE_Y_REACTION,LAB_CURVE_Y_COUNT } LabCurveY;
typedef enum { LAB_CURVE_END_COMPLETE,LAB_CURVE_END_CRITICAL,LAB_CURVE_END_PARTIAL } LabCurveEnd;
typedef struct { double x,y;size_t increment;unsigned branch,stability; } LabCurvePoint;
/* points[first .. first + count): one branch, one stability class. A stretch that follows another of the same branch repeats its last point so that the path has no gap. */
typedef struct { unsigned branch,stability;size_t first,count; } LabCurveRun;
/* kind is a LabCriticalKind, or LAB_CURVE_MARKER_INERTIA for the inertia change of a load-controlled path (its nature is not classified). */
#define LAB_CURVE_MARKER_INERTIA 100u
typedef struct {
    unsigned index,branch,kind,negative_lo,negative_hi;
    bool tests_agree,near_degenerate,degeneracy_unknown,tolerance_met,mode_stored,range_only;
    int flip;                                   /* sign of dlambda/ds changes across the bracket: 1 yes, 0 no, -1 undecided */
    double x,y,lambda,lambda_lo,lambda_hi,extremum,rho_lo,rho_hi,width,mu_lo,mu_hi,mu_second_lo,mu_second_hi,predicted_distance;
    size_t increment_lo,increment_hi;
} LabCurveMarker;
typedef struct { size_t increment;double x,y;unsigned branch,reason; } LabCurveRejected;
typedef struct {
    LabCurveX xaxis;LabCurveY yaxis;
    LabCurvePoint *points;size_t point_count;
    LabCurveRun *runs;size_t run_count;
    LabCurveMarker markers[LAB_CRITICAL_POINT_LIMIT+1];size_t marker_count;
    LabCurveRejected *rejected;size_t rejected_count;
    unsigned branch_mask;                       /* bit b: branch b has accepted points */
    size_t branch_points[LAB_ARC_BRANCH_LIMIT];
    unsigned branch_status[LAB_ARC_BRANCH_LIMIT]; /* LabNonlinearBranch.status (0 not requested, 1 OK, 2 SUSPECT, 3 FAILED) */
    bool arc_length,caution;                    /* caution: something the path does not guarantee (failed or suspect branch, unknown stability, unstable stretches) */
    double x_min,x_max,y_min,y_max;
    double end_x,end_y;                         /* last accepted point of the fundamental path... of the last branch followed */
    LabCurveEnd end;
    char headline[120],detail[320];
} LabCurveModel;
/* Axis that fits the study: the displacement the study prescribes when the path is displacement-controlled, the largest displacement otherwise. */
LabCurveX lab_curve_default_x(const LabNonlinearResult *result);
LabCurveY lab_curve_default_y(const LabNonlinearResult *result);
/* LAB_OK and a filled model, or an error (the model is empty). A result without increments is an empty, honest model (no points, END_PARTIAL). */
/* The model owns its arrays: lab_curve_free releases them and zeroes the struct. */
LabResult lab_curve_build(const LabNonlinearResult *result,LabCurveX x,LabCurveY y,LabCurveModel *model);
void lab_curve_free(LabCurveModel *model);
const char *lab_curve_x_name(LabCurveX axis);
const char *lab_curve_x_unit(LabCurveX axis);
const char *lab_curve_y_name(LabCurveY axis);
const char *lab_curve_y_unit(LabCurveY axis);
const char *lab_curve_branch_name(unsigned branch);
const char *lab_curve_end_name(LabCurveEnd end);
const char *lab_curve_marker_kind_name(unsigned kind);
/* Short text of a marker for the legend / selection: returns the number of lines written (at most `lines`), each at most `capacity` bytes. */
size_t lab_curve_marker_lines(const LabCurveModel *model,size_t marker,char (*text)[200],size_t lines);
/* One line per branch for the legend: "fundamental · 61 points · OK". */
void lab_curve_branch_line(const LabCurveModel *model,unsigned branch,char *text,size_t capacity);
#endif
