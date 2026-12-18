#ifndef LAB_COMPUTE_INTERNAL_H
#define LAB_COMPUTE_INTERNAL_H
#include "lab/compute.h"
struct LabCompute { LabComputeStats stats; LabComputeStatus failure; void *native; size_t children,memory_limit; bool released; };
struct LabComputeBuffer { LabCompute *owner; size_t n; double *data; };
struct LabComputeSparse {
 LabCompute *owner;size_t n,nnz;size_t *row;uint32_t *col;
 void (*precondition)(void *,const double *,double *);void *precondition_user;double *host_work;
 double *value,*diagonal,*block_inverse;unsigned char *fixed;void *native;
};
#ifdef __cplusplus
extern "C" {
#endif
LabComputeStatus lc_status(LabComputeCode code,const char *message);
#ifdef LAB_HAS_CUDA
LabComputeStatus lc_cuda_device(LabComputeDevice *device);
LabComputeStatus lc_cuda_create(LabCompute *c);
LabComputeStatus lc_cuda_destroy(LabCompute *c);
LabComputeStatus lc_cuda_sync(LabCompute *c);
LabComputeStatus lc_cuda_alloc(LabCompute *c,void **p,size_t bytes);
void lc_cuda_free(LabCompute *c,void *p,size_t bytes);
LabComputeStatus lc_cuda_transfer(LabCompute *c,void *dst,const void *src,size_t bytes,unsigned direction);
LabComputeStatus lc_cuda_vector(LabCompute *c,unsigned op,size_t n,double scalar,const double *x,double *y,double *result);
LabComputeStatus lc_cuda_sparse(LabComputeSparse *a);
LabComputeStatus lc_cuda_sparse_block3(LabComputeSparse *a);
void lc_cuda_sparse_destroy(LabComputeSparse *a);
LabComputeStatus lc_cuda_spmv(const LabComputeSparse *a,const double *x,double *y);
LabComputeStatus lc_cuda_pcg(LabComputeSparse *a,const double *rhs,double *x,double tol,unsigned maxit,LabComputeCancel cancel,void *user,LabComputeSolve *result);
#endif
#ifdef __cplusplus
}
#endif
#endif
