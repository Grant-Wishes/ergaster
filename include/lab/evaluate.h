#ifndef LAB_EVALUATE_H
#define LAB_EVALUATE_H
#include "lab/sketch.h"
typedef enum { LAB_SURFACE_START,LAB_SURFACE_END,LAB_SURFACE_SIDE } LabSurfaceRole;
/* Exact semantic copy path; changing an upstream count cannot renumber a reference. */
typedef struct {LabId feature[8];unsigned copy[8],depth;} LabInstancePath;
typedef struct {LabId part,feature,generator,element;unsigned side;LabSurfaceRole role;LabInstancePath path;} LabReference;
typedef struct {
    LabFeatureType type;LabId generator;const LabProfile *profile;
    double extent,start;LabMatrix placement;LabInstancePath path;
    double volume,area;LabVec3 centroid,minimum,maximum;
} LabBody;
typedef struct {LabVec3 a,b,c;LabReference reference;} LabTriangle;
typedef struct {LabTriangle *triangles;size_t count,capacity;} LabCadMesh;
typedef struct {
    LabId id,part;uint64_t fingerprint,generation;LabResult status;bool terminal;
    LabSolvedSketch sketch;LabProfile profile;LabBody *bodies;size_t body_count;
    LabCadMesh mesh;unsigned mesh_quality;uint64_t mesh_generation;
} LabEvaluatedFeature;
typedef struct LabCadCache LabCadCache;
typedef struct {double volume,area;LabVec3 centroid,minimum,maximum;size_t bodies;} LabMeasurements;
/* Cache owns all derived allocations; never stored in Project Definition/history. */
LabCadCache *lab_cad_cache_create(void);
void lab_cad_cache_destroy(LabCadCache *cache);
LabResult lab_cad_update(LabCadCache *cache,const LabProject *project);
/* Borrowed views; do not retain across update, mesh quality change, or destruction. */
const LabEvaluatedFeature *lab_cad_feature(const LabCadCache *cache,LabId id);
size_t lab_cad_cache_count(const LabCadCache *cache);
const LabEvaluatedFeature *lab_cad_cache_at(const LabCadCache *cache,size_t index);
size_t lab_cad_evaluation_count(const LabCadCache *cache);
LabResult lab_cad_measure(const LabCadCache *cache,LabId part,LabMeasurements *out);
LabResult lab_cad_mesh(LabCadCache *cache,LabId feature,unsigned quality,const LabCadMesh **out);
void lab_cad_mesh_free(LabCadMesh *mesh);
/* Independent owned output; caller frees using lab_cad_mesh_free. */
LabResult lab_tessellate(const LabEvaluatedFeature *feature,unsigned quality,LabCadMesh *out);
LabResult lab_reference_resolve(const LabCadCache *cache,LabReference reference,LabReference *out);
bool lab_cad_ray(const LabCadMesh *mesh,LabVec3 origin,LabVec3 direction,double *distance,LabReference *reference);
/* Desktop export creates a new file, retaining earlier exports. */
LabResult lab_stl_export_new(LabCadCache *cache,LabId part,unsigned quality,double scale,const char *stem,char *path,size_t cap);
LabResult lab_stl_export(LabCadCache *cache,LabId part,unsigned quality,double units_per_metre,const char *path);
/* Phase 24B-D2. Measuring on the evaluated geometry. A picked point is only as good as the pointer that picked it (the pixel of a click is a float, one pixel is ~0.4 mm of the model, and the point
   is a ray/surface intersection): it can read 19.999987 mm on a 20 mm edge. The kernel knows its own vertices in double precision, so a measurement snaps to them, rounds to the kernel tolerance
   (LAB_LINEAR_TOL) and, when the length is a value the DEFINITION states (a length parameter), returns that value. The interface and the Engineering API both call these functions. */
typedef enum {LAB_SNAP_NONE,LAB_SNAP_VERTEX,LAB_SNAP_CENTER} LabSnapKind;
typedef struct {LabSnapKind kind;LabVec3 point;LabId part,feature;double distance;} LabSnap;
LabVec3 lab_body_point(const LabBody *body,LabVec2 profile_point,double fraction);
/* Nearest vertex (profile corner at either end of a sweep) or arc centre of a visible Part within `radius` metres of a world point. Nothing within the radius is not an error: kind NONE, point = input. */
LabResult lab_cad_snap(const LabProject *project,const LabCadCache *cache,LabVec3 world,double radius,LabSnap *out);
typedef struct {
 double value;            /* metres: the authoritative value, or the snapped distance rounded to the kernel tolerance, or the raw distance when nothing snapped */
 double raw;              /* metres: the distance of the points as given */
 bool snapped[2];
 double uncertainty;     /* metres: 0 when both ends are kernel vertices (exact to LAB_LINEAR_TOL); otherwise the snap radius per picked end - what the pointer can not resolve; pass it as the band to lab_format_quantity */
 bool authoritative;      /* `value` is the stated value of a length parameter */
 LabId parameter;         /* that parameter, 0 otherwise */
 char source[192];        /* "parameter b (Part Strip)" or "kernel vertices" or "picked points" */
 LabSnap end[2];
} LabMeasuredDistance;
LabResult lab_cad_measure_distance(const LabProject *project,const LabCadCache *cache,LabVec3 a,LabVec3 b,double snap_radius,LabMeasuredDistance *out);
LabMatrix lab_identity(void);
LabMatrix lab_matrix_product(LabMatrix a,LabMatrix b);
LabMatrix lab_entity_matrix(const LabProject *project,LabId entity);
/* Phase 24D. The identity of the evaluated geometry of a Part (world transform, bodies, profiles, feature status); `cache` updated with `project`. The FEM mesh cache and result dependencies key on it. */
uint64_t lab_cad_part_signature(const LabProject *project,const LabCadCache *cache,LabId part);
#endif
