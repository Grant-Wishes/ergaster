#ifndef LAB_REDUCED_INTERNAL_H
#define LAB_REDUCED_INTERNAL_H
#include "lab/reduced_structural.h"
#include "lab/sparse.h"
#include "lab/nonlinear.h"
/* One straight section wall in section coordinates (y across width, z across height), metres. */
typedef struct {double ay,az,by,bz,t;unsigned wall;} LabReducedWall;
unsigned lab_reduced_walls(unsigned family,const double dimensions[4],LabReducedWall walls[5]);
/* The physical clear web of an I section (14cad5a). lab_reduced_walls draws every wall between the flange MIDLINES, so the web (family 2, wall 1) is H-tf long and overlaps each flange by tw*tf; the
   physical web is H-2tf long. The mesh and the declared idealization of the cross-fidelity comparison both ask here, so that they cannot disagree about where the web ends. */
bool lab_reduced_clear_web(unsigned family,unsigned wall);
double lab_reduced_clear_web_z(const double dimensions[4],double z);
LabResult lab_element_frame(LabVec3 axis,LabVec3 orientation,LabVec3 frame[3]);
void lab_element_transform(unsigned nodes,const LabVec3 frame[3],const double *local,double *global);
void lab_element_local_vector(unsigned nodes,const LabVec3 frame[3],const double *global,double *local);
LabResult lab_beam_element(double length,const LabSectionProperties *section,double young,double poisson,double density,double *stiffness,double *mass);
void lab_beam_geometric(double length,double axial_force,double *kg);
LabVec3 lab_reduced_point(const LabReducedMesh *mesh,const LabReducedElement *element,unsigned node);
void lab_shell_offset_vector(const LabReducedElement *element,const double *reference,double *physical);
void lab_shell_offset_matrix(const LabReducedElement *element,double *matrix);
LabResult lab_reduced_shell_element(const LabReducedMesh *mesh,const LabReducedElement *element,double young,double poisson,double density,double *stiffness,double *mass);
LabResult lab_shell_element(const LabVec3 nodes[4],double thickness,double young,double poisson,double density,double *stiffness,double *mass,LabVec3 frame[3]);
/* Rectangular-planar-quad validity and reference frame (the geometry rules of lab_shell_element, without K/M). */
LabResult lab_shell_geometry(const LabVec3 nodes[4],LabVec3 frame[3],double *a,double *b);
LabResult lab_shell_recover(const LabVec3 nodes[4],double thickness,double young,double poisson,const double *displacement,LabReducedElementResult *out,double *kg);
LabResult lab_reduced_solve(LabStructuralWorkspace *workspace,const LabProject *p,LabCadCache *cad,LabId study,LabComputeBackend backend,LabComputeCancel cancel,void *user,LabNonlinearProgress progress,void *progress_user,LabStructuralResult **out);
const LabStructuralIdealization *lab_region_idealization(const LabProject *p,LabId region);
LabResult lab_idealization_length(const LabProject *p,const LabStructuralIdealization *d,double *length);
#endif
