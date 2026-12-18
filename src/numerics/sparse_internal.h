#ifndef LAB_SPARSE_INTERNAL_H
#define LAB_SPARSE_INTERNAL_H
#include "lab/sparse.h"
/* Positive IC(0), or positive diagonal scaling. Shared by symmetric solvers. */
void lab_sparse_precondition(const LabSparse *matrix,const unsigned char *fixed,const double *residual,double *out);
/* Reverse Cuthill-McKee order of the pattern graph (stable, degree-ordered BFS, original indices break ties).
   permutation: position -> index, inverse: index -> position; false on allocation failure. Shared by the incomplete
   and the direct (skyline LDLT) factorizations. */
bool lab_sparse_reorder(const LabSparse *matrix,uint32_t *permutation,uint32_t *inverse);
/* Row-parallel driver of a CSR row kernel (3 Dec 2026): kernel(a,x,y,fixed,begin,end) computes rows [begin,end). Above
   LAB_SPARSE_PARALLEL_NNZ nonzeros the rows are split into contiguous ranges of equal nonzeros, one per available CPU
   (lab_available_cpus, at most 8: the product is memory bound). Every row is computed by the same code in the same
   order, so the product is bitwise the same for any thread count. */
#define LAB_SPARSE_PARALLEL_NNZ ((size_t)1<<21)
typedef void (*LabSparseRowKernel)(const LabSparse *a,const double *x,double *y,const unsigned char *fixed,size_t begin,size_t end);
void lab_sparse_rows(LabSparseRowKernel kernel,const LabSparse *a,const double *x,double *y,const unsigned char *fixed,unsigned threads);   /* threads 0: by size */
/* The two row kernels: compensated (lab_sparse_multiply) and error-free products with compensated sums (lab_sparse_multiply_precise). */
void lab_sparse_multiply_rows(const LabSparse *a,const double *x,double *y,const unsigned char *fixed,size_t begin,size_t end);
void lab_sparse_precise_rows(const LabSparse *a,const double *x,double *y,const unsigned char *fixed,size_t begin,size_t end);
#endif
