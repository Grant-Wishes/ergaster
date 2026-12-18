#ifndef LAB_RESULT_VIEW_H
#define LAB_RESULT_VIEW_H
/* UI-2. The model drawn with the field or the mode a result is about (B2 of the brief): a shape (displacement, or the mode shape of a vibration or a buckling), or the stress. One entry point for every
   kind of structural result (solid tetrahedra, beam, shell), drawn with the camera and the canvas of the application, under the layout tree like the 3D scene of the Model chapter. The legend is handed
   back as data (range, quantity, kind): the chapter lays it out with the engine, so it follows the text size and the theme like everything else, and every number on it goes through the core library. */
#include "app.h"
#include "results.h"
#include "lab/format.h"
/* clip (UI-4 step 4b): 0 colours the whole range; p in (0, 1) ends the colour scale of a solid's stress at the p-quantile of its element values (each element counts once),
   so that one singular peak does not turn the rest of the part into one colour. Values above it are drawn in the top colour; the data are never altered. */
typedef struct { unsigned field,mode;bool deformed,edges,overlay,animate;double clip; } LabFieldView;
typedef struct {
    bool valid,arbitrary;          /* arbitrary: a mode shape, whose amplitude means nothing: no scale is printed */
    double lo,hi,exaggeration;     /* the colour range in SI of `kind`; how many times the displacement is magnified */
    bool clipped;double peak,clip; /* the scale ends below the peak of the field: hi is its clip quantile, peak the true largest value */
    char quantity[64];LabFormatKind kind;
} LabLegend;
/* The fields a result offers, by name ("Shape", "Stress"): a mode shape of a vibration or a buckling offers only the shape. */
unsigned lab_result_view_fields(const LabStructuralResult *result,const char *names[2]);
/* Bounding box of the nodes of a result (its own frame), for framing the camera. false when it has none. */
bool lab_result_view_bounds(const LabStructuralResult *result,LabVec3 *low,LabVec3 *high);
void lab_result_view_draw(LabApp *app,const LabStructuralResult *result,LabRect view,const LabFieldView *field,LabLegend *legend);
/* The colour of a normalised value in the field scale (legend and model use the same one). */
LabColor lab_result_view_color(double fraction);
void lab_result_view_set_ramp(unsigned which);   /* 0 the chapters' ramp (default), 1 the two-pane screen's */
#endif
