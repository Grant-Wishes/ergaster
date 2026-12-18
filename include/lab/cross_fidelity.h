#ifndef LAB_CROSS_FIDELITY_H
#define LAB_CROSS_FIDELITY_H
#include "lab/reduced_structural.h"
/* Formal Beam / Shell / T10 comparison on ONE design revision. Never a single percentage: each
   physical quantity is compared pairwise with declared allowances and classified, so that a
   difference is attributed to the right cause. Equivalence preconditions (mass, section,
   resultant load, support reaction) are classified first; response differences are then judged
   against the discretization and model allowances actually declared in the output. */
typedef enum {
 LAB_DIFF_AGREEMENT,            /* within 0.5 %: indistinguishable at engineering accuracy */
 LAB_DIFF_DISCRETIZATION,       /* within the combined mesh uncertainty of the two models */
 LAB_DIFF_EXPECTED_MODEL,       /* within a documented idealization allowance (shear model, junction overlap, thin-wall corner) */
 LAB_DIFF_IDEALIZATION_MISMATCH,/* a stated equivalence precondition is violated (mass, section, load, reaction) */
 LAB_DIFF_UNEXPLAINED,          /* larger than every declared allowance with preconditions satisfied */
 LAB_DIFF_NOT_APPLICABLE,       /* quantity is not meaningful for this pair (e.g. buckling of a transverse-loaded beam) */
 LAB_DIFF_EXPECTED_OPEN_SECTION /* the Beam omits warping torsion / shear-centre coupling of an I or channel section and the difference is explained by it: not a candidate failure */
} LabFidelityClass;
enum {LAB_FID_BEAM,LAB_FID_SHELL,LAB_FID_SOLID};
enum {LAB_PAIR_SHELL_BEAM,LAB_PAIR_SOLID_SHELL,LAB_PAIR_SOLID_BEAM};
typedef struct {
 const LabStructuralResult *result[3];     /* beam, shell, solid; NULL when absent (at least two) */
 const LabStructuralResult *modal[2];      /* optional beam and shell MODAL results of the same revision: modes are paired by shape, not by index */
 unsigned axis;                            /* load/displacement axis 0..2 */
 double section_lo[3],section_hi[3];       /* explicit end-section region for the section displacement */
 double stress_lo[3],stress_hi[3];         /* explicit free-field region for the axial stress */
 unsigned stress_axis;                     /* normal stress axis, normally the member axis */
} LabFidelityRequest;
#define LAB_FIDELITY_ROWS 18
#define LAB_FIDELITY_PAIRS 4
/* Beam mode paired with the shell mode of the same shape (MAC of the beam field expanded on the shell wall grid >= 0.80). */
typedef struct {unsigned beam,shell;bool paired;double mac,beam_hz,shell_hz,torsion_fraction,vlasov_hz;LabFidelityClass classification;} LabModePair;
typedef struct {
 char name[40],unit[16],note[240];
 bool available[3];double value[3];                /* indexed by LAB_FID_* */
 double difference[3];LabFidelityClass classification[3]; /* indexed by LAB_PAIR_*; relative to the reference model */
 double allowance_discretization[3],allowance_model[3];
} LabFidelityRow;
typedef struct {
 size_t rows;LabFidelityRow row[LAB_FIDELITY_ROWS];
 bool preconditions_satisfied;             /* mass, section, load and reaction equivalence */
 /* Open sections (I, channel): analytic Vlasov reference used only to EXPLAIN a Beam-versus-Shell difference, never to correct it. */
 bool open_section;                        /* the section has warping data and the beam omits it */
 double shear_centre_offset,warping_length,length_over_warping,torque_shell,twist_rad,twist_displacement,twist_explained_ratio;
 unsigned pair_count;LabModePair pair[LAB_FIDELITY_PAIRS];
 unsigned mismatches,unexplained;          /* counts over all available pair classifications */
 char scope[200];
} LabCrossFidelity;
LabResult lab_cross_fidelity(const LabFidelityRequest *request,LabCrossFidelity *out);
const char *lab_fidelity_class_name(LabFidelityClass value);
#endif
