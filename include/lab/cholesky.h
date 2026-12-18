#ifndef LAB_CHOLESKY_H
#define LAB_CHOLESKY_H
#include "lab/sparse.h"
/* Phase 25B. Sparse direct Cholesky of the free block of a symmetric positive definite CSR matrix (full pattern of both
   triangles; fixed DOFs are excluded, never replaced by identity rows).
   - Order: nested dissection of the DOF graph compressed to its supervariables (consecutive DOFs with the same pattern,
     the 3 or 6 DOFs of a node), separators from breadth-first level structures of a pseudo-peripheral vertex.
   - Symbolic: elimination tree, column structures and fundamental supernodes, then an exact count of the factor entries
     and the multiply-adds, and the peak memory of the numeric phase, BEFORE any numeric storage exists. The peak counts
     what occupies memory: the factor columns stored so far (the factor fills as it is written) plus the live fronts and
     update matrices, of which only the lower triangle is touched once a block is larger than 32 MiB (evidence.bytes).
   - Numeric: multifrontal factorization of the symmetrically scaled matrix (unit diagonal) in dense 64-column panels.
     Independent subtrees run on several threads, the large fronts near the root split their trailing update by columns.
     Every entry is computed in an order fixed by the elimination order and the panel width, never by the threads, so the
     factor and every solve are bitwise the same for any thread count. */
typedef struct LabCholesky LabCholesky;
typedef struct {
 size_t free_dofs,supervariables,supernodes,factor_entries,largest_front,breakdown_dof; /* breakdown_dof: ORIGINAL index, SIZE_MAX if none */
 double bytes,flops,ordering_seconds,symbolic_seconds,factor_seconds,pivot_min,pivot_max; /* pivots of the scaled matrix */
 unsigned threads;
 bool refused; /* the estimate exceeded memory_limit or flop_limit: nothing numeric was allocated */
} LabCholeskyEvidence;
/* memory_limit (bytes) and flop_limit (multiply-adds): 0 = unlimited. Returns LAB_OOM with evidence->refused when the
   estimate does not fit (LAB_LIMIT when only the flop limit is exceeded), LAB_FEM_SINGULAR on a nonpositive diagonal or
   pivot (breakdown_dof names it), LAB_CANCELLED when lab_stop_requested() of the calling thread fires. threads 0: default. */
LabResult lab_cholesky_create(const LabSparse *matrix,const unsigned char *fixed,double memory_limit,double flop_limit,unsigned threads,LabCholesky **out,LabCholeskyEvidence *evidence);
/* solution = A^-1 rhs on the free DOFs, 0 on the fixed ones (original numbering). The callback form of a preconditioner:
   one internal workspace, so not reentrant. */
void lab_cholesky_apply(void *factor,const double *rhs,double *solution);
void lab_cholesky_destroy(LabCholesky *factor);
unsigned lab_cholesky_default_threads(void);
#endif
