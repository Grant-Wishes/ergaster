#ifndef LAB_SPD_H
#define LAB_SPD_H
#include "lab/sparse.h"
/* Runtime-only factor, owned by its creator. Apply uses private scratch and is
   sequential; share an operator across RHS, not concurrently across threads. */
/* LAB_SPD_DIRECT (Phase 25B) is selected by AUTO only: the sparse direct Cholesky of lab/cholesky.h as an exact
   preconditioner, so PCG converges in one or two iterations and its physical true residual stays the acceptance test. */
typedef enum { LAB_SPD_JACOBI,LAB_SPD_IC0,LAB_SPD_BLOCK_JACOBI,LAB_SPD_ROBUST_IC,LAB_SPD_AUTO,LAB_SPD_DIRECT } LabSpdPolicy;
typedef struct LabSpdFactor LabSpdFactor;
typedef struct {
 unsigned attempts; size_t entries,breakdown_row,bandwidth_before,bandwidth_after;
 double shift,drop_tolerance,diagonal_min,diagonal_max,scale_min,scale_max,pivot_min,pivot_max,setup_seconds;
} LabSpdFactorEvidence;
typedef struct {unsigned policy,outcome,iterations;double shift,residual;} LabSpdAttempt;
typedef struct {
 unsigned attempt_count;LabSpdAttempt attempts[4];
 unsigned requested,selected,fallbacks,solves,ic_attempts;double ic_shift;bool scaled,reordered,reused,warm_start,assembly_reused;
 LabSpdFactorEvidence factor;LabPcgEvidence pcg;
} LabSpdEvidence;
bool lab_spd_evidence_valid(const LabSpdEvidence *evidence);
LabResult lab_spd_factor_create(const LabSparse *a,const unsigned char *fixed,
 double drop_tolerance,double initial_shift,size_t maximum_entries,
 LabSpdFactor **out,LabSpdFactorEvidence *evidence);
void lab_spd_factor_destroy(LabSpdFactor *factor);
void lab_spd_factor_apply(LabSpdFactor *factor,const double *rhs,double *out);
#endif
