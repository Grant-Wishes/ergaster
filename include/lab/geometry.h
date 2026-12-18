#ifndef LAB_GEOMETRY_H
#define LAB_GEOMETRY_H
#include "lab/core.h"
typedef struct { double x,y,z; } LabVec3;
typedef struct { double v[16]; } LabMatrix;
typedef struct {
    LabId source;
    LabBox definition;
    LabMatrix world;
    LabVec3 corner[8], minimum, maximum;
} LabEvaluatedBox;
typedef struct { LabVec3 position[36]; } LabBoxMesh;
/* One definition, inline for hot geometry/mechanics paths; geometry.c also emits
   external symbols for C callers. No fast-math or sanitizer exclusions. */
#ifdef LAB_GEOMETRY_IMPLEMENTATION
#define LAB_VEC_API
#else
#define LAB_VEC_API static inline
#endif
LAB_VEC_API LabVec3 lab_vec(double x,double y,double z) { return (LabVec3){x,y,z}; }
LAB_VEC_API LabVec3 lab_add(LabVec3 a,LabVec3 b) { return lab_vec(a.x+b.x,a.y+b.y,a.z+b.z); }
LAB_VEC_API LabVec3 lab_sub(LabVec3 a,LabVec3 b) { return lab_vec(a.x-b.x,a.y-b.y,a.z-b.z); }
LAB_VEC_API LabVec3 lab_mul(LabVec3 a,double scale) { return lab_vec(a.x*scale,a.y*scale,a.z*scale); }
LAB_VEC_API double lab_dot(LabVec3 a,LabVec3 b) { return a.x*b.x+a.y*b.y+a.z*b.z; }
LAB_VEC_API LabVec3 lab_cross(LabVec3 a,LabVec3 b) { return lab_vec(a.y*b.z-a.z*b.y,a.z*b.x-a.x*b.z,a.x*b.y-a.y*b.x); }
#undef LAB_VEC_API
LabVec3 lab_normalize(LabVec3 v);
bool lab_matrix_inverse(LabMatrix m,LabMatrix *out);
LabVec3 lab_matrix_point(LabMatrix m,LabVec3 v);
LabResult lab_evaluate_box(const LabProject *project,LabId entity,LabEvaluatedBox *out);
void lab_box_mesh(const LabEvaluatedBox *box,LabBoxMesh *out);
bool lab_box_hit(const LabEvaluatedBox *box,LabVec3 origin,LabVec3 direction,double *distance);
LabId lab_pick(const LabProject *project,LabVec3 origin,LabVec3 direction);
#endif
