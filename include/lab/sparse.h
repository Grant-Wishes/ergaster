#ifndef LAB_SPARSE_H
#define LAB_SPARSE_H
#include "lab/core.h"
/* Deterministically sorted CSR; caller assembles SPD coefficients/diagonal.
   Fixed rows/columns excluded from CG. NULL mask means all free. */
typedef struct {size_t n,nnz;size_t *row;uint32_t *col;double *value,*diagonal,*factor,*block_inverse;} LabSparse;
/* Optional IC(0), assembled once for a fixed SPD operator/mask. */
typedef struct {unsigned attempts;double shift,minimum_pivot,maximum_pivot;size_t breakdown_row;} LabIcEvidence;
LabResult lab_sparse_ic0_robust(LabSparse *a,const unsigned char *fixed,LabIcEvidence *evidence);
LabResult lab_sparse_ic0(LabSparse *a,const unsigned char *fixed);
/* Allocates n/3 row-major 3x3 inverses; caller owns *out. */
LabResult lab_sparse_block3(const LabSparse *a,const unsigned char *fixed,double **out);
void lab_sparse_free(LabSparse *a);
void lab_sparse_add(LabSparse *a,size_t row,size_t col,double value);
void lab_sparse_multiply(const LabSparse *a,const double *x,double *y,const unsigned char *fixed);
typedef enum { LAB_PCG_CONVERGED,LAB_PCG_STAGNATED,LAB_PCG_PRECONDITIONER_BREAKDOWN,
 LAB_PCG_DIVERGED,LAB_PCG_MAX_ITERATIONS,LAB_PCG_NUMERICAL_INVALID,LAB_PCG_CANCELLED } LabPcgOutcome;
typedef struct {
 unsigned iterations,true_residual_checks,residual_replacements;
 double residual,initial_residual,best_residual;LabPcgOutcome outcome;
} LabPcgEvidence;
typedef struct {
 double tolerance;unsigned max_iterations,check_interval,stagnation_window;
 bool (*cancel)(void *);void *cancel_user;
 void (*precondition)(void *,const double *,double *);void *precondition_user;
} LabPcgControl;
/* Compensated products and sums for a physical true-residual check. */
void lab_sparse_multiply_precise(const LabSparse *a,const double *x,double *y,const unsigned char *fixed);
LabResult lab_sparse_pcg(const LabSparse *a,const unsigned char *fixed,const double *rhs,double *x,const LabPcgControl *control,LabPcgEvidence *evidence);
LabResult lab_sparse_cg(const LabSparse *a,const unsigned char *fixed,const double *rhs,double *x,double tolerance,unsigned max_iterations,unsigned *iterations,double *residual);
#endif
