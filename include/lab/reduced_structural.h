#ifndef LAB_REDUCED_STRUCTURAL_H
#define LAB_REDUCED_STRUCTURAL_H
#include "lab/structural.h"
/* Section coordinates: y across width, z across height. SI properties. */
typedef struct {
 double area,iy,iz,j,ay,az,cy,cz,ymin,ymax,zmin,zmax;
 unsigned torsion_approximation;
 /* Open-section warping (I and channel only; zero for solid and closed sections). Thin-wall closed forms on the wall midlines:
    shear centre offset from the centroid in section coordinates (sc_y, sc_z, m) and warping constant Cw (m^6). The beam element
    uses NEITHER: its axis is the centroid axis and its torsion is Saint-Venant only (see docs/OPEN_SECTION_FIDELITY.md). */
 double sc_y,sc_z,cw;
 unsigned warping_model; /* 0 none, 1 thin-wall closed form */
} LabSectionProperties;
/* Cantilever torsion with restrained root warping (Vlasov): warping length a = sqrt(E Cw / (G J)), tip twist per unit tip torque
   (clamped, free tip) and the first torsion frequencies of the uncoupled problem, with (warping) and without (Saint-Venant) warping.
   The coupled bending-torsion of a monosymmetric channel is NOT represented. */
typedef struct {
 double warping_length,length_over_warping,twist_per_torque,saint_venant_hz,warping_hz[4];unsigned warping_roots;
 /* Monosymmetric section (channel): torsion about the shear centre couples with bending perpendicular to the offset. The two coupled
    frequencies follow from (1 - d^2/r0^2) w^4 - (wb^2 + wt^2) w^2 + wb^2 wt^2 = 0 with the UNcoupled cantilever bending (Euler) and
    Vlasov torsion frequencies; an estimate (a few percent against the shell), used only to explain the first shell mode. 0 for doubly symmetric sections. */
 double coupled_hz[2],bending_hz;unsigned coupled; /* bending_hz: uncoupled Euler cantilever frequency of the coupled bending */
} LabOpenTorsion;
LabResult lab_open_section_torsion(const LabSectionProperties *section,double young,double poisson,double density,double length,LabOpenTorsion *out);
LabResult lab_section_properties(unsigned family,double width,double height,double web,double flange,LabSectionProperties *out);
LabResult lab_structural_section_evaluate(const LabProject *p,LabId section,LabSectionProperties *out,double dimensions[4]);
/* A dedicated line/surface analysis mesh: never a tetra/render/collision mesh. */
typedef struct {uint32_t node[4];unsigned count,wall;LabId region;double thickness;LabVec3 frame[3];double measure,quality;LabVec3 offset[4];/* physical midsurface point minus reference DOF point */} LabReducedElement;
typedef struct {LabVec3 *nodes;LabReducedElement *elements;size_t node_count,element_count;unsigned representation;uint64_t hash;double maximum_edge,minimum_quality;} LabReducedMesh;
LabVec3 lab_reduced_point(const LabReducedMesh *mesh,const LabReducedElement *element,unsigned node);
LabVec3 lab_reduced_translation(const LabReducedElement *element,unsigned node,const double value[6]);
typedef struct {
 double end_force[12]; /* beam local nodal actions: Fx,Fy,Fz,Mx,My,Mz at both ends */
 double membrane[3],bending[3],shear[2]; /* shell N N/m, M N, Q N/m */
 double top[3],mid[3],bottom[3],maximum_stress; /* shell xx yy xy Pa */
} LabReducedElementResult;
typedef struct LabReducedResult {
 LabReducedMesh mesh;LabReducedElementResult *elements;
 double *factors; /* dimensionless multiplier of the complete reference load */
 bool buckling;double reference_load,preload_residual,slenderness;
 unsigned warnings; /* idealization/local 3D, thin limit, approximate torsion */
} LabReducedResult;
uint64_t lab_structural_mesh_hash(const LabStructuralResult *r);
size_t lab_structural_node_count(const LabStructuralResult *r);
size_t lab_structural_element_count(const LabStructuralResult *r);
unsigned lab_structural_components(const LabStructuralResult *r);
const LabVec3 *lab_structural_nodes(const LabStructuralResult *r);
void lab_reduced_mesh_free(LabReducedMesh *mesh);
LabResult lab_reduced_mesh(const LabProject *p,LabCadCache *cad,LabId study,LabReducedMesh *out);
#endif
