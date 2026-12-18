#ifndef LAB_CAD_PROFILE_INTERNAL_H
#define LAB_CAD_PROFILE_INTERNAL_H
/* Shared by the profile extraction (profile.c) and the v0.1 Booleans (boolean.c). */
#include "lab/sketch.h"
void lab_loop_moments(LabLoop *loop);
/* the angle curve c subtends at p (not on c): the sum over a closed loop is 2 pi times its winding number about p, with no ray */
double lab_curve_winding(const LabCurve *c,LabVec2 p);
/* The checks and measures every profile passes: loop moments and nonzero areas, no crossing or touching curves, nesting and orientation
   (outer CCW, holes CW), totals and bounds. The loops and curves must be filled; the caller frees `profile` on error. */
LabResult lab_profile_finish(LabProfile *profile,LabId feature);
#endif
