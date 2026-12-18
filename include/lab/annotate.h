#ifndef LAB_ANNOTATE_H
#define LAB_ANNOTATE_H
#include "lab/render.h"
/* Annotations anchored to the 3D viewport (UI-1 part B): dimensions, labels and callouts attached to world points. Anchors are projected through the camera every frame; labels are placed by a
   deterministic greedy pass so that two labels never overlap and none leaves the viewport or covers a reserved rectangle (a floating palette). Pure functions: placement and hit testing do not
   draw. A label that cannot be placed without covering a higher-priority one is hidden unless its priority is LAB_ANNOT_PINNED. */
#define LAB_ANNOT_MAX 32
#define LAB_ANNOT_RESERVED_MAX 8
#define LAB_ANNOT_PINNED 100
typedef enum { LAB_ANNOT_LABEL,LAB_ANNOT_DIMENSION,LAB_ANNOT_CALLOUT } LabAnnotKind;
typedef struct {
    unsigned id;              /* caller key returned by hit testing; 0 = not interactive */
    LabAnnotKind kind;
    LabVec3 a,b;              /* world anchors: DIMENSION measures a to b, LABEL and CALLOUT use a */
    char text[64];
    int priority;
    /* results of lab_annot_place */
    bool visible;
    LabRect rect;             /* placed label rectangle */
    float ax,ay,bx,by;        /* projected anchors */
    float lx0,ly0,lx1,ly1;    /* dimension line (offset from the anchors) or leader line (anchor to label) */
} LabAnnotation;
typedef struct {
    LabAnnotation items[LAB_ANNOT_MAX];unsigned count;
    LabRect viewport,reserved[LAB_ANNOT_RESERVED_MAX];unsigned reserved_count;
    float text_size;
} LabAnnotations;
void lab_annot_begin(LabAnnotations *set,LabRect viewport,float text_size);
/* Returns the index of the new annotation, or -1 when the set is full. */
int lab_annot_add(LabAnnotations *set,const LabAnnotation *annotation);
void lab_annot_avoid(LabAnnotations *set,LabRect rectangle);
void lab_annot_place(LabAnnotations *set,const LabCamera *camera);
/* The id of the interactive annotation under the point (label first, then its line), 0 when none. */
unsigned lab_annot_hit(const LabAnnotations *set,float x,float y);
void lab_annot_draw(const LabAnnotations *set,LabCanvas *canvas,unsigned hovered,unsigned selected);
#endif
