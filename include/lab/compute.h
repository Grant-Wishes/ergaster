#ifndef LAB_COMPUTE_H
#define LAB_COMPUTE_H
/* Execution-only interface. No device pointers, physics models or CUDA types. */
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif
#define LAB_COMPUTE_VERSION 1
typedef enum { LAB_COMPUTE_CPU, LAB_COMPUTE_CUDA, LAB_COMPUTE_AUTO } LabComputeBackend;
typedef enum { LAB_COMPUTE_OK, LAB_COMPUTE_UNAVAILABLE, LAB_COMPUTE_INVALID,
 LAB_COMPUTE_ALLOCATION_FAILED, LAB_COMPUTE_KERNEL_FAILED, LAB_COMPUTE_UNSUPPORTED,
 LAB_COMPUTE_NONCONVERGENCE, LAB_COMPUTE_SINGULAR, LAB_COMPUTE_CANCELLED } LabComputeCode;
typedef struct { LabComputeCode code; char message[192]; } LabComputeStatus;
typedef struct {
 bool available,integrated,managed,pageable; unsigned major,minor;
 int driver_version,runtime_version,toolkit_version,fp32_fp64_ratio;
 uint64_t total_bytes,free_bytes; char name[128];
} LabComputeDevice;
typedef struct {
 LabComputeBackend backend; unsigned version,precision_bits;
 size_t allocated_bytes,peak_bytes,allocations;
 uint64_t uploaded_bytes,downloaded_bytes;
 double device_seconds; LabComputeDevice device;
} LabComputeStats;
typedef enum {LAB_COMPUTE_WORK_STRUCTURAL,LAB_COMPUTE_WORK_THERMAL,LAB_COMPUTE_WORK_CFD2,LAB_COMPUTE_WORK_CFD3,LAB_COMPUTE_WORK_RANS3} LabComputeWorkload;
LabComputeBackend lab_compute_select(LabComputeBackend requested,LabComputeWorkload workload,size_t size);
LabComputeBackend lab_compute_select_structural(LabComputeBackend requested,size_t dofs,size_t nnz,unsigned element_order,unsigned policy,bool repeated_inverse);
typedef struct LabCompute LabCompute;
typedef struct LabComputeBuffer LabComputeBuffer;
typedef struct LabComputeSparse LabComputeSparse;
typedef bool (*LabComputeCancel)(void *user);
typedef struct { unsigned iterations; double residual; bool converged; unsigned true_residual_checks,residual_replacements,outcome; } LabComputeSolve;
const char *lab_compute_code_name(LabComputeCode code);
const char *lab_compute_backend_name(LabComputeBackend backend);
LabComputeStatus lab_compute_device(LabComputeDevice *device);
LabComputeStatus lab_compute_create(LabComputeBackend backend,LabCompute **out);
LabComputeStatus lab_compute_destroy(LabCompute *compute);
const LabComputeStats *lab_compute_stats(const LabCompute *compute);
LabComputeStatus lab_compute_memory_limit(LabCompute *compute,size_t bytes);
LabComputeStatus lab_compute_sync(LabCompute *compute);
LabComputeStatus lab_compute_buffer(LabCompute *compute,size_t count,LabComputeBuffer **out);
LabComputeStatus lab_compute_buffer_destroy(LabComputeBuffer *buffer);
LabComputeStatus lab_compute_upload(LabComputeBuffer *buffer,const double *source,size_t count);
LabComputeStatus lab_compute_download(const LabComputeBuffer *buffer,double *destination,size_t count);
LabComputeStatus lab_compute_fill(LabComputeBuffer *buffer,double value);
LabComputeStatus lab_compute_copy(const LabComputeBuffer *source,LabComputeBuffer *destination);
LabComputeStatus lab_compute_scale(LabComputeBuffer *buffer,double scale);
LabComputeStatus lab_compute_axpy(double scale,const LabComputeBuffer *x,LabComputeBuffer *y);
LabComputeStatus lab_compute_dot(const LabComputeBuffer *x,const LabComputeBuffer *y,double *result);
/* CSR snapshot is immutable; recreate after any matrix/mask change. Jacobi PCG. */
LabComputeStatus lab_compute_sparse(LabCompute *compute,size_t n,size_t nnz,
 const size_t *row,const uint32_t *col,const double *value,const unsigned char *fixed,
 LabComputeSparse **out);
/* Optional SPD xyz block preconditioner; matrix/mask remain immutable. */
/* Optional host factor application for a measured hybrid solve. The callback
   and user are borrowed until matrix destruction; no device pointers escape. */
LabComputeStatus lab_compute_sparse_preconditioner(LabComputeSparse *matrix,
 void (*apply)(void *,const double *,double *),void *user);
LabComputeStatus lab_compute_sparse_block3(LabComputeSparse *matrix);
LabComputeStatus lab_compute_sparse_destroy(LabComputeSparse *matrix);
LabComputeStatus lab_compute_spmv(const LabComputeSparse *matrix,const LabComputeBuffer *x,LabComputeBuffer *y);
LabComputeStatus lab_compute_pcg(LabComputeSparse *matrix,const double *rhs,double *x,
 double tolerance,unsigned max_iterations,LabComputeCancel cancel,void *user,LabComputeSolve *result);
#ifdef __cplusplus
}
#endif
#endif
