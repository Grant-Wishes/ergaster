#ifndef LAB_MODE_TRACKING_H
#define LAB_MODE_TRACKING_H
#include "lab/reduced_structural.h"
/* Physical-mode correlation across mesh refinement for beam/shell modal and buckling results.
   Eigenvalue index is NOT identity: a mode can change order between meshes. Every computed
   mode is sampled on one canonical physical grid of the explicit idealization (span station x
   wall arclength, midpoint rule, surface-measure weights, bilinear interpolation of the
   translational displacement; beams add section-radius-scaled rotations). The grid depends only on the design, never on the mesh, so
   results from different meshes are compared at the same material points. */
typedef struct {
 unsigned modes,components;size_t samples;
 double *vectors;   /* modes x components*samples (arbitrary amplitude and sign): shell 3 translations;
                       beam 3 translations + 3 rotations scaled by the section radius, so torsion is visible */
 double *weights;   /* samples surface measure (m^2; beam m) */
 double *span;      /* samples span coordinate as a fraction of the member length, 0..1 */
 double *values;    /* buckling factor or frequency Hz per mode, sorted ascending */
 double *residuals; /* physical eigen residual per mode */
 bool buckling;
 bool explicit_regions;double load_fraction[12],support_fraction[12],distortion_fraction[12];
 double zone_start; /* span fraction where the load-introduction zone starts (1 - D/L), 0 when unknown */
} LabModeSet;
void lab_mode_set_free(LabModeSet *set);
LabResult lab_mode_sample(const LabStructuralResult *result,LabModeSet *out);
/* The same canonical wall grid for a BEAM result (rigid-section kinematics u(P) = u_axis + theta x r, three components), so that the
   modes of a beam and of a shell of the same design can be correlated with the MAC. For shell results it equals lab_mode_sample. */
LabResult lab_mode_sample_walls(const LabStructuralResult *result,LabModeSet *out);
/* Amplitude-weighted centroid of |u|^2 along the member (0 = support, 1 = free end): a critical mode whose
   centroid lies in the load-introduction zone is an artifact of how the load is applied. */
double lab_mode_span_centroid(const LabModeSet *set,unsigned mode);
/* Fraction of the mode's |u|^2 energy inside the load-introduction zone x in [L - D, L]. A critical mode that lives
   there describes how the load is applied, not the member: the zone is declared not certified. 0 when the zone is unknown. */
double lab_mode_zone_energy(const LabModeSet *set,unsigned mode);
/* Modal Assurance Criterion (sign invariant, weighted): (a.W.b)^2/((a.W.a)(b.W.b)) in [0,1]. */
double lab_mode_mac(const LabModeSet *a,unsigned i,const LabModeSet *b,unsigned j);
/* Identity of a physical mode across refinement (Phase 19 one-to-one MAC, Phase 20 clusters).
   Single mode: MAC >= 0.90 with the finer tracked mode and no unexplained competitor. A competitor is another coarse
   mode that correlates above max(0.70, best - 0.2) with the finer mode AND whose own best partner among the finer modes
   is that same mode: the high MAC of a near-parallel neighbour that is explained by a finer neighbour is not ambiguity.
   Cluster: the coarse modes whose factors lie within the window of the best match (at most LAB_CLUSTER_MAX_SPAN) span
   the finer tracked mode; the capture ||P_S phi||^2 in the mass-free canonical metric W (Gram matrix, Jacobi eigen
   decomposition, directions below 1e-2 of a unit vector dropped) is the subspace correlation. Buckling modes are
   K/Kg-orthogonal, not W-orthogonal, so the Gram matrix is never assumed to be the identity. A cluster link follows
   the cluster MINIMUM factor (never an average). capture >= 0.90 correlated, 0.80..0.90 uncertain, below that the mode is lost.
   Window w = clamp(max(1 %, 2 |last relative change of the lowest factor|, geometric tail), 25 %): it is tied to the
   discretization uncertainty of the lowest factor, so a larger uncertainty can never make the identity test easier
   without also widening the set of modes that must be computed (completeness at the finest level). The identity span uses this window only,
   never the (larger) error of a coarse level; a runner-up counts as explained only when a finer neighbour correlates DECISIVELY better (> 0.05);
   the best match must be reciprocal; a coarse set whose cluster reaches its last computed mode cannot exclude competitors (ambiguous). */
#define LAB_MODE_TRACK_LEVELS 16
#define LAB_CLUSTER_MAX 8       /* modes ever requested at the finest level (block subspace limit) */
#define LAB_CLUSTER_MAX_SPAN 4  /* identity span: coarse modes used to explain one finer mode */
typedef struct {
 size_t levels,first;  /* levels [first, levels) are correlated; coarser levels lost the mode */
 unsigned rank[LAB_MODE_TRACK_LEVELS],vrank[LAB_MODE_TRACK_LEVELS],flags[LAB_MODE_TRACK_LEVELS]; /* rank: best-matching mode; vrank: the mode whose factor is value */
 unsigned span[LAB_MODE_TRACK_LEVELS];    /* identity span size used for the link to the next finer level (1 = single mode) */
 unsigned cluster[LAB_MODE_TRACK_LEVELS]; /* modes of the level inside the window of its tracked mode */
 double value[LAB_MODE_TRACK_LEVELS],lowest[LAB_MODE_TRACK_LEVELS];
 double mac_previous[LAB_MODE_TRACK_LEVELS],mac_second[LAB_MODE_TRACK_LEVELS],mac_finest[LAB_MODE_TRACK_LEVELS];
 /* Principal angles between the cluster of a level and the cluster of the next finer level: smallest and mean squared
    cosine of min(rank_a, rank_b) angles (diagnostic of the whole cluster; the gate is the capture of the tracked mode). */
 double subspace_min[LAB_MODE_TRACK_LEVELS],subspace_mean[LAB_MODE_TRACK_LEVELS];
 double window;           /* relative cluster window used on every level */
 unsigned finest_cluster; /* modes of the finest level inside the window of its lowest factor */
 bool complete;           /* the first computed mode outside the window exists: no cluster member can be missing */
 unsigned splits,merges;  /* cluster size decreased / increased from one level to the next finer one */
} LabModeTrack;
/* Sets run coarse to fine. The tracked mode is the lowest mode of the finest level, followed
   backwards, so the series is the factor of the physical mode that governs the finest answer. */
LabResult lab_mode_track(const LabModeSet *sets,size_t levels,LabModeTrack *out);
/* Subspace correlation primitives (tiny dense linear algebra, project-owned). capture: fraction of the energy of
   fine mode t that lies in the span of the listed modes of `coarse`. subspace: principal angles between two spans;
   ranks are the numerical dimensions after dropping dependent directions. */
double lab_mode_capture(const LabModeSet *coarse,const unsigned *index,unsigned count,const LabModeSet *fine,unsigned t);
LabResult lab_mode_subspace(const LabModeSet *a,const unsigned *ia,unsigned na,const LabModeSet *b,const unsigned *ib,unsigned nb,double *minimum,double *mean,unsigned *rank_a,unsigned *rank_b);
#endif
