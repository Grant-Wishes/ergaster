#ifndef LAB_STRUCTURAL_METRICS_H
#define LAB_STRUCTURAL_METRICS_H
#include "lab/reduced_structural.h"
/* Explicit, physically defined structural metrics evaluated from an immutable result.
   Stress here is RAW: element-centroid values exactly as the element law produced them.
   A region is an axis-aligned SI box tested against element centroids; nothing is excluded
   unless the caller states the box. The global raw peak is always reported separately. */
typedef struct {
 double value;                       /* requested statistic over the region, Pa */
 double maximum,mean,percentile95;   /* region maximum, measure-weighted mean and 95th percentile */
 double measure;uint64_t elements;LabVec3 peak;      /* region measure (area/volume/length), count, centroid of region maximum */
 double raw_peak;LabVec3 raw_peak_position;unsigned raw_peak_origin; /* global raw maximum, never excluded */
 double extrapolation_station,fit_residual;unsigned fit_slabs; /* statistic 3: support station, relative RMS misfit of the envelope fit, slab count */
} LabStressRegion;
/* component 0..2 normal stress n.S.n along that global axis (worst top/bottom fibre for shells),
   3 von Mises; statistic 0 maximum, 1 measure-weighted mean, 2 weighted percentile, 3 NOMINAL SUPPORT STRESS:
   the per-slab envelope of the stress along the component axis is fitted by a straight line over the region
   (at least four slabs; slab width half the mesh edge) and evaluated at the support station, the position
   along that axis of the nearest node carrying a reaction. This is the hot-spot-stress practice: extrapolate a
   converged reference region to a singular location instead of reading the singular value there. Components
   0..2 only. The fit is of RAW values; fit_residual reports its quality. */
LabResult lab_structural_stress_region(const LabStructuralResult *r,unsigned component,unsigned statistic,double percentile,const double lo[3],const double hi[3],LabStressRegion *out);
/* Mass-weighted mean displacement along a global axis of the nodes inside the box. */
LabResult lab_structural_region_displacement(const LabStructuralResult *r,unsigned axis,const double lo[3],const double hi[3],double *value,uint64_t *nodes);
/* Sum of nodal support reaction along a global axis (equilibrium evidence). */
LabResult lab_structural_reaction(const LabStructuralResult *r,unsigned axis,double *value);
/* Zienkiewicz-Zhu style indicator: RMS difference between raw element-centroid shell stress and
   its per-wall nodal-average recovery, relative to the recovered magnitude. Raw data are untouched. */
LabResult lab_shell_recovery_error(const LabStructuralResult *r,double *indicator);
/* Smoothed (RECOVERED) corner values in the element frame: xx,yy,xy for top, middle, bottom. */
typedef struct {double top[3],mid[3],bottom[3];} LabShellCornerStress;
LabResult lab_shell_recover_corners(const LabStructuralResult *r,LabShellCornerStress (*corners)[4]);
/* Mean wall thickness of a solid, 2 V / S (exact for a plate): the length against which element size is judged.
   Zero for beam/shell results, whose thickness is explicit. */
double lab_structural_mean_wall_thickness(const LabStructuralResult *r);
typedef struct {double membrane[6],bending[6],membrane_vm,linearized_vm,path_raw_peak,global_raw_peak;unsigned samples;} LabStressLinearization;
/* Tensor integration on an explicit straight material path, composite Simpson rule.
   bending is the signed linear outer-fibre contribution. Raw peaks are untouched. */
LabResult lab_structural_linearize(const LabStructuralResult *r,LabVec3 start,LabVec3 end,unsigned intervals,LabStressLinearization *out);
/* Stress classification line (SCL) through a wall thickness, from a solid (T4/T10) result.
   The line runs from `start` (s = 0) to `end` (s = 1), perpendicular to the wall mid-plane, length t. The wall frame is built from
   the GEOMETRY of the line: n along the thickness, t1 = `axial` projected normal to n (and pointing AWAY from the load/support
   discontinuity: it also decides to which element a shared face belongs), t2 = n x t1. Tensors are in that frame, ordered
   (t1t1, t2t2, nn, t1t2, t2n, nt1). membrane = mean of the six components; bending = linear part with the same moment, for the
   IN-PLANE components (t1t1, t2t2, t1t2) only (the others are membrane-only); sigma_lin(s) = membrane + bending (2 s - 1).
   Equivalent stresses are von Mises. Exact method (samples = 0): the integrals are evaluated exactly element by element (the stress
   is affine in a T10); samples > 0 (even): composite Simpson at that many intervals (convergence diagnostic). peak_difference =
   max(vm(total) - vm(linearized)) along the line and peak_tensor = max vm(total - linearized) are REPORTED ONLY. */
typedef struct {
 double thickness,normal[3],axial[3],tangent[3];
 double membrane[6],bending[6],bending_all6[6];
 double membrane_vm,surface_vm[2],membrane_bending_vm,membrane_bending_all6_vm;       /* surface_vm: vm(m - b) at s = 0 and vm(m + b) at s = 1 */
 double total_vm_maximum,linearized_vm_maximum,peak_difference,peak_tensor;
 unsigned pieces,elements_crossed,cut_pieces,method;double coverage;                 /* pieces integrated, elements owning them, pieces owned by a cut-boundary tetrahedron, 0 exact / Simpson intervals */
 /* Phase 23F: the LOCAL element size. local_size = the longest corner edge among the tetrahedra the line crosses and those with a corner node within one wall
    thickness of it; local_elements = their number. This, not a model-wide maximum, is the resolution the convergence classification compares to the wall. */
 double local_size;unsigned local_elements;
} LabSclResult;
LabResult lab_structural_scl(const LabStructuralResult *r,const double start[3],const double end[3],const double axial[3],unsigned samples,LabSclResult *out);
/* Phase 23F-A5: resultant of the stress over a complete cross-section of a solid (T4/T10) result, the plane x_axis = position: the traction t = sigma e_axis
   integrated exactly (the stress is affine in an element, the intersection with a tetrahedron is a triangle or a quadrilateral, three edge midpoints per
   triangle are exact for the quadratic integrand). force = integral of t dA and moment = integral of (x - origin) x t dA; by equilibrium they equal the external
   force and the moment about `origin` of the loads on the part of the body with x_axis > position. A plane that coincides with element faces belongs to the
   elements on its + side. area is the area of the cut (a diagnostic of the coverage). This is evidence of the adequacy of the mesh, not a gate. */
typedef struct {double force[3],moment[3],area;unsigned elements;} LabSectionResultant;
LabResult lab_structural_section_resultant(const LabStructuralResult *r,unsigned axis,double position,const double origin[3],LabSectionResultant *out);

/* Phase 23G-B: the traction components of a stress classification line that lies on a CONFORMING mesh plane (a plane x . t1 = c of the mesh that no element straddles) from the
   NODAL FORCES of the elements on the + side (the side t1 points to: away from the discontinuity). The strip is a tent of half-width `half_width` along the wall (t2); (m, b) of
   sigma t1 = m + b (2 xi / t) solve the exact 2 x 2 weak-form system of the virtual fields psi_h and (psi xi)_h (see plane.c). membrane / bending are the SCL tensors (t1t1, t2t2,
   nn, t1t2, t2n, nt1) with the traction components t1t1, t1t2, nt1 replaced by the nodal ones (the through-thickness shear nt1 is membrane-only) and the others kept from the
   stress integration; the equivalent stresses are von Mises as in LabSclResult. conforming = false: the line is not on a mesh plane (or a plane is straddled, or the strip does not
   span the thickness) and nothing else is meaningful. */
typedef struct {
 bool conforming;double plane,plane_offset,half_width,thickness;size_t straddling;unsigned strip_nodes;double gram[4];
 double traction_m[3],traction_b[3],membrane[6],bending[6],membrane_vm,surface_vm[2],membrane_bending_vm;
 double integration_membrane[6],integration_membrane_vm,integration_membrane_bending_vm;
} LabSclNodal;
LabResult lab_structural_scl_nodal(const LabStructuralResult *r,const double start[3],const double end[3],const double axial[3],double half_width,LabSclNodal *out);
/* Phase 23G-B: the resultant of the traction on the whole plane axis = position (a mesh plane) from the nodal forces of the elements on its + side, against the same quantity from the
   other side: sum over the nodes beyond the plane of (reaction + force) = the part of K u there. Both are equal to round-off (identity_*, relative) whatever the tolerance of the solver
   (the elements of the + side are self-equilibrated); applied_beyond and reaction_beyond split the second into the loads and the reactions (the cut reactions and the solver residual).
   The force is the traction integral of sigma e_axis, the moment is about `origin`; the same meaning as LabSectionResultant, which is obtained by integrating the stress. */
typedef struct {
 bool conforming;double plane;size_t plus_elements,straddling;size_t plane_nodes,beyond_nodes;
 double traction_force[3],traction_moment[3],beyond_force[3],beyond_moment[3],applied_beyond[3],reaction_beyond[3],identity_force,identity_moment;
} LabPlaneResultant;
LabResult lab_structural_plane_resultant(const LabStructuralResult *r,unsigned axis,double position,const double origin[3],LabPlaneResultant *out);
/* Phase 23G-C: scaled Jacobian (smallest of the four corners, |det| / product of the three edge lengths) of every tetrahedron of a mesh against the stress classification lines (six
   numbers each: start, end): `near` = the tetrahedron comes within `radius` of a segment (exact distance). below_near = near tetrahedra under near_threshold, below_far = tetrahedra
   anywhere under far_threshold; minimum overall and among the near ones. */
typedef struct {size_t elements,near_elements,below_near,below_far,worst_element,worst_near_element;double minimum,minimum_near;} LabQualityNear;
LabResult lab_structural_quality_near(const LabFemMesh *m,const double *lines,size_t line_count,double radius,double near_threshold,double far_threshold,LabQualityNear *out);
#endif
