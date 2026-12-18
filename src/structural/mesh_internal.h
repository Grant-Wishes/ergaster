#ifndef LAB_FEM_MESH_INTERNAL_H
#define LAB_FEM_MESH_INTERNAL_H
#include "lab/structural.h"
typedef struct {uint32_t a,b;LabId element;unsigned side;} FemEdge;
typedef struct {uint32_t v[3];} FemTriangle;
typedef struct {LabVec2 *points;size_t count;FemTriangle *triangles;size_t triangle_count;FemEdge *edges;size_t edge_count;} FemProfile;
LabResult fem_profile(const LabProfile *p,double h,FemProfile *out);
/* 3 Dec 2026: the same base, refined by longest-edge bisection until every triangle's longest edge is at most min(h, size(centroid)). */
LabResult fem_profile_graded(const LabProfile *p,double h,double (*size)(void *user,LabVec2 point),void *user,FemProfile *out);
void fem_profile_free(FemProfile *p);
/* Phase 23F graded thin-wall sweep mesh (thin_wall.c). */
typedef struct {unsigned layers;double growth,min_factor,max_factor,flat_axial,flat_plane;} ThinControls;
typedef struct {bool compact;double wall_min,wall_max,delta_min,delta_max,max_growth;size_t cells,nodes,nx,ny;double thickness[4];unsigned thickness_count;double cell_uv[128][2];unsigned cell_uv_count;bool cell_uv_overflow;} ThinInfo;
/* x: position along the extrusion (same unit as the length); sleeve: +1 / -1 when the inside of a box support lies on the +x / -x side of the plane, 0 for a load or a plane. */
typedef struct {double x;int sleeve;} ThinSource;
ThinControls thin_controls(const LabStructuralStudy *study);
LabResult fem_profile_thin(const LabProfile *p,const ThinControls *controls,FemProfile *out,ThinInfo *info);
LabResult thin_stations(double length,const ThinSource *sources,size_t count,const ThinControls *controls,const ThinInfo *info,double station[4097],unsigned *steps,double *max_growth);
#endif
