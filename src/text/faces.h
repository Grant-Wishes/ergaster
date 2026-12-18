#ifndef LAB_TEXT_FACES_H
#define LAB_TEXT_FACES_H
/* Phase UI-4, step 2 (docs/READABLE_MODEL.md, "Faces"): the faces of a Part that the readable model can name by their orientation.
   A support or a load references a surface semantically (generator feature, role start/end/side, sketch element and side; selection.h). The candidates of
   a Part are the selections of that form that pick one face: per generator its start cap and its end cap (element 0, side 0: every cap triangle of the
   generator, pattern copies included) and each of its sides (element, side). The element of a side is a sketch element of the generator's
   sketch, the fillet or chamfer constraint whose corner made it, or (a v0.1 Boolean keeps the generator of its base body A) an element of the
   sketch of the tool B; phrase.c names those `side 1 of fillet 2 of "A"` and `side N of "B" in "A"`. A candidate is oriented when every one of its triangles has the same
   axis-aligned outward normal in the world frame (+X right, +Y back, +Z up: the frame of the scene and of the plane selectors). An orientation names a
   face only when exactly one candidate of the Part has it. */
#include "lab/evaluate.h"
enum {LAB_FACE_RIGHT,LAB_FACE_LEFT,LAB_FACE_BACK,LAB_FACE_FRONT,LAB_FACE_TOP,LAB_FACE_BOTTOM,LAB_FACE_ORIENTATIONS};
/* "right" (+x), "left" (-x), "back" (+y), "front" (-y), "top" (+z), "bottom" (-z); NULL outside the range */
const char *lab_face_orientation_word(int orientation);
const char *lab_face_orientation_axis(int orientation);   /* "+x" ... "-z" */
/* the orientation a word names, -1 when none */
int lab_face_orientation_named(const char *word,size_t length);
typedef struct {LabId generator,element;unsigned role,side;int orientation;} LabNamedFace;   /* orientation -1: curved, slanted or mixed */
/* The candidates of Part `part`, in the order the tessellation meets them; `cache` must be updated with `project`. *faces is malloc'd (NULL when none).
   An error when the Part does not evaluate. */
LabResult lab_part_faces(LabCadCache *cache,const LabProject *project,LabId part,LabNamedFace **faces,size_t *count);
/* the candidate `orientation` names: its index; -1 when no candidate has it; -2 when several do */
int lab_face_by_orientation(const LabNamedFace *faces,size_t count,int orientation);
/* the candidate whose semantic reference is (generator, role, element, side), -1 when none */
int lab_face_find(const LabNamedFace *faces,size_t count,LabId generator,unsigned role,LabId element,unsigned side);
#endif
