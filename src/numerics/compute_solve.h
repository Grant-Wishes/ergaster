#ifndef LAB_COMPUTE_SOLVE_INTERNAL_H
#define LAB_COMPUTE_SOLVE_INTERNAL_H
#include "lab/spd.h"
#include "lab/compute.h"
#include "lab/cholesky.h"
/* Per-solve runtime, never part of authoritative project state. */
typedef struct {LabSparse *matrix;const unsigned char *fixed;LabCompute *context;LabComputeSparse *device_matrix;LabComputeStats stats;LabComputeCancel cancel;void *cancel_user;LabSpdFactor *factor;double *blocks;LabSpdEvidence evidence;
 size_t factor_limit; /* entries the preconditioner factor may use, from the caller's memory budget; 0 (or less than 40 million): 40 million */
 double direct_bytes; /* bytes the direct Cholesky may use (AUTO, at least 1000 DOFs); 0: never direct */
 bool accept_floor;   /* the modal driver: a direct solve that stops improving below 1e-6 is accepted (floor_solves counts it) */
 unsigned floor_solves;
 LabCholesky *direct;
} LabSparseExecution;
LabResult lab_compute_result(LabComputeStatus status);
LabResult lab_sparse_execution_init(LabSparseExecution *run,LabSparse *matrix,const unsigned char *fixed,LabComputeBackend backend);
LabResult lab_sparse_execution_strategy(LabSparseExecution *run,unsigned policy);
void lab_sparse_execution_free(LabSparseExecution *run);
LabResult lab_sparse_execution_solve(LabSparseExecution *run,const double *rhs,double *x,double tolerance,unsigned max_iterations,unsigned *iterations,double *residual);
#endif
