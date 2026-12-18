#ifndef LAB_LDLT_H
#define LAB_LDLT_H
#include "lab/sparse.h"
/* Symmetric indefinite skyline (envelope) LDL^T without pivoting.
   The reduced system consists of the free DOFs only (fixed/prescribed DOFs are
   excluded, never replaced by identity rows). Phase 23D-B.
   Symbolic: reverse Cuthill-McKee order of the free graph + envelope profile and
   an exact memory/flop estimate BEFORE any numeric storage exists; reusable while
   the pattern and the fixed mask do not change. Numeric: row-wise LDL^T inside the
   envelope. Sequential and deterministic (fixed summation order). */
typedef struct LabLdltSymbolic LabLdltSymbolic;
typedef struct LabLdlt LabLdlt;
typedef struct {
 size_t free_dofs,fixed_dofs,profile_entries,maximum_height,bytes;
 double multiply_adds; /* factor work, one multiply-add per envelope inner-product term */
 bool refused;         /* the numeric factor would exceed the memory budget (not an allocation failure) */
} LabLdltEstimate;
/* memory_limit: refuse (LAB_OOM, no numeric storage ever allocated) when the numeric factor
   would need more bytes (estimate->refused is then true; any other failure is a real allocation error); 0 = unlimited. `estimate` (optional) is filled whenever the ordering and
   the profile could be computed, also on refusal, so the caller can report what was needed. */
LabResult lab_ldlt_symbolic(const LabSparse *pattern,const unsigned char *fixed,size_t memory_limit,LabLdltSymbolic **out,LabLdltEstimate *estimate);
const LabLdltEstimate *lab_ldlt_estimate(const LabLdltSymbolic *symbolic);
void lab_ldlt_symbolic_destroy(LabLdltSymbolic *symbolic);
/* Pivot rule. A pivot d_i is classified against t_i = tolerance * s_i with s_i the largest
   absolute entry of the permuted row i of A: negative if d_i <= -t_i, positive if d_i >= t_i,
   quasi-null otherwise. tolerance 0 selects the default LAB_LDLT_DEFAULT_TOLERANCE. */
#define LAB_LDLT_DEFAULT_TOLERANCE 1e-12
/* Element growth. For an SPD matrix every |g_ij| = |l_ij d_j| <= sqrt(a_ii a_jj), so the growth
   rho = max(|g_ij|, |d_i|) / (row scale) is O(1). An indefinite elimination without row exchanges can lose
   that bound; the computed factors are then exact for A+E with ||E|| ~ n eps rho ||A||. Beyond
   LAB_LDLT_GROWTH_LIMIT the pivot signs are not trusted: state GROWTH, inertia counts complete but
   NOT reliable (the factor still solves, with the usual loss of accuracy). */
#define LAB_LDLT_GROWTH_LIMIT 1e3
typedef enum { LAB_LDLT_OK,LAB_LDLT_QUASI_NULL_PIVOT,LAB_LDLT_NONFINITE,LAB_LDLT_GROWTH } LabLdltState;
typedef struct {
 LabLdltState state;
 size_t negative,positive,quasi_null; /* counts over the pivots processed (all of them when state is OK) */
 size_t index;         /* first quasi-null / nonfinite pivot: ORIGINAL DOF index; SIZE_MAX if none */
 double value,scale;   /* its pivot value and row scale */
 double log_abs_determinant;int determinant_sign; /* over the nonzero pivots; sign 0 if a pivot is quasi-null */
 double minimum_abs_pivot,maximum_abs_pivot,minimum_scaled_pivot,growth,tolerance,seconds; /* scaled pivot: |d_i| / row scale */
} LabLdltInertia;
/* Largest relative asymmetry ||A-A^T||_F / ||A||_F of the free block (the factorization reads the
   lower triangle only). */
double lab_ldlt_asymmetry(const LabSparse *matrix,const unsigned char *fixed);
LabResult lab_ldlt_create(const LabLdltSymbolic *symbolic,LabLdlt **out);
void lab_ldlt_destroy(LabLdlt *factor);
/* Numeric factorization of the values of `matrix` (same pattern as the symbolic phase). Rows are processed
   in the permuted order; the first quasi-null or nonfinite pivot stops the factorization and is reported in
   `inertia` (state, ORIGINAL DOF index, value, row scale) with the counts of the pivots processed so far:
   the inertia is complete and reliable only when state is OK (GROWTH: complete but unreliable), and
   after QUASI_NULL_PIVOT/NONFINITE the factor is NOT valid for lab_ldlt_solve.
   Returns LAB_OK whenever the factorization ran, whatever the inertia; LAB_INVALID on misuse. */
LabResult lab_ldlt_factor(LabLdlt *factor,const LabSparse *matrix,double tolerance,LabLdltInertia *inertia);
/* Solve for nrhs right-hand sides stored contiguously (n values each, original DOF numbering). Fixed
   DOFs of the solution are zero. Requires a valid factor (state OK). */
LabResult lab_ldlt_solve(const LabLdlt *factor,size_t nrhs,const double *rhs,double *solution);
/* Solve with up to `steps` rounds of iterative refinement against the true matrix (free block, residuals
   accumulated in double-double). Stops when the relative residual of every right-hand side is below
   1e-15 or stops decreasing. relative_residual (optional) receives the largest final one.
   Without pivoting the plain solve of an indefinite matrix can lose digits to element growth; one or two
   refinement steps restore the residual at the cost of a sparse product and a triangular solve. */
LabResult lab_ldlt_solve_refined(const LabLdlt *factor,const LabSparse *matrix,size_t nrhs,const double *rhs,double *solution,unsigned steps,double *relative_residual);
#endif
