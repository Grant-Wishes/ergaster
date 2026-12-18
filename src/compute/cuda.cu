/* CUDA implementation boundary. All public operations retain FP64. */
#include "internal.h"
#include <cuda_runtime.h>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
struct Runtime {cudaStream_t stream;cudaEvent_t begin,end;double *partial;};
struct Matrix {size_t *row;uint32_t *col;double *value,*diagonal,*workspace,*block_inverse;unsigned char *fixed;};
static Runtime *runtime(LabCompute *c){return static_cast<Runtime*>(c->native);}
static LabComputeStatus error(cudaError_t e,const char *where){if(e==cudaSuccess)return lc_status(LAB_COMPUTE_OK,"OK");char message[192];std::snprintf(message,sizeof message,"%s: %s",where,cudaGetErrorString(e));return lc_status(e==cudaErrorMemoryAllocation?LAB_COMPUTE_ALLOCATION_FAILED:LAB_COMPUTE_KERNEL_FAILED,message);}
#define TRY(expr) do{LabComputeStatus status_=(expr);if(status_.code)return status_;}while(0)
#define CUDA(expr) TRY(error((expr),#expr))
static unsigned blocks(size_t n){return (unsigned)((n+255)/256>256?256:(n+255)/256);}
extern "C" LabComputeStatus lc_cuda_device(LabComputeDevice *d){std::memset(d,0,sizeof *d);int count=0;cudaError_t e=cudaGetDeviceCount(&count);if(e!=cudaSuccess||!count)return lc_status(LAB_COMPUTE_UNAVAILABLE,e==cudaSuccess?"no CUDA device":cudaGetErrorString(e));cudaDeviceProp p{};CUDA(cudaGetDeviceProperties(&p,0));CUDA(cudaSetDevice(0));size_t free_bytes,total;CUDA(cudaMemGetInfo(&free_bytes,&total));d->available=true;d->major=p.major;d->minor=p.minor;d->total_bytes=total;d->free_bytes=free_bytes;std::snprintf(d->name,sizeof d->name,"%.127s",p.name);CUDA(cudaDriverGetVersion(&d->driver_version));CUDA(cudaRuntimeGetVersion(&d->runtime_version));d->toolkit_version=CUDART_VERSION;int v=0;CUDA(cudaDeviceGetAttribute(&v,cudaDevAttrIntegrated,0));d->integrated=v;CUDA(cudaDeviceGetAttribute(&v,cudaDevAttrManagedMemory,0));d->managed=v;CUDA(cudaDeviceGetAttribute(&v,cudaDevAttrPageableMemoryAccess,0));d->pageable=v;CUDA(cudaDeviceGetAttribute(&d->fp32_fp64_ratio,cudaDevAttrSingleToDoublePrecisionPerfRatio,0));return lc_status(LAB_COMPUTE_OK,"CUDA available");}
extern "C" LabComputeStatus lc_cuda_create(LabCompute *c){TRY(lc_cuda_device(&c->stats.device));Runtime *r=static_cast<Runtime*>(std::calloc(1,sizeof(Runtime)));if(!r)return lc_status(LAB_COMPUTE_ALLOCATION_FAILED,"CUDA host context");c->native=r;cudaError_t e=cudaStreamCreateWithFlags(&r->stream,cudaStreamNonBlocking);if(e==cudaSuccess)e=cudaEventCreate(&r->begin);if(e==cudaSuccess)e=cudaEventCreate(&r->end);if(e==cudaSuccess)e=cudaMalloc(&r->partial,256*sizeof(double));if(e!=cudaSuccess){lc_cuda_destroy(c);return error(e,"CUDA context setup");}c->stats.allocated_bytes=c->stats.peak_bytes=256*sizeof(double);c->stats.allocations=1;return lc_status(LAB_COMPUTE_OK,"CUDA context ready");}
static void cleanup_error(LabCompute *c,cudaError_t e,const char *where){if(e!=cudaSuccess&&!c->failure.code)c->failure=error(e,where);}
extern "C" LabComputeStatus lc_cuda_destroy(LabCompute *c){Runtime *r=runtime(c);if(!r)return c->failure;if(r->stream)cleanup_error(c,cudaStreamSynchronize(r->stream),"destroy stream synchronization");if(r->partial)cleanup_error(c,cudaFree(r->partial),"free reduction scratch");if(r->begin)cleanup_error(c,cudaEventDestroy(r->begin),"destroy timing event");if(r->end)cleanup_error(c,cudaEventDestroy(r->end),"destroy timing event");if(r->stream)cleanup_error(c,cudaStreamDestroy(r->stream),"destroy stream");std::free(r);c->native=nullptr;return c->failure;}
extern "C" LabComputeStatus lc_cuda_sync(LabCompute *c){if(c->failure.code)return c->failure;CUDA(cudaStreamSynchronize(runtime(c)->stream));return lc_status(LAB_COMPUTE_OK,"CUDA synchronized");}
extern "C" LabComputeStatus lc_cuda_alloc(LabCompute *c,void **p,size_t bytes){*p=nullptr;size_t available,total;CUDA(cudaMemGetInfo(&available,&total));if(!bytes||bytes>available/2||bytes>c->memory_limit-c->stats.allocated_bytes)return lc_status(LAB_COMPUTE_ALLOCATION_FAILED,"allocation exceeds half currently available device memory");CUDA(cudaMalloc(p,bytes));c->stats.allocated_bytes+=bytes;c->stats.allocations++;if(c->stats.allocated_bytes>c->stats.peak_bytes)c->stats.peak_bytes=c->stats.allocated_bytes;return lc_status(LAB_COMPUTE_OK,"device allocation");}
extern "C" void lc_cuda_free(LabCompute *c,void *p,size_t bytes){if(p){cudaError_t e=cudaFree(p);if(e==cudaSuccess)c->stats.allocated_bytes-=bytes;else cleanup_error(c,e,"device free");}}
extern "C" LabComputeStatus lc_cuda_transfer(LabCompute *c,void *dst,const void *src,size_t bytes,unsigned direction){cudaMemcpyKind kind=direction==0?cudaMemcpyHostToDevice:direction==1?cudaMemcpyDeviceToHost:cudaMemcpyDeviceToDevice;CUDA(cudaMemcpyAsync(dst,src,bytes,kind,runtime(c)->stream));if(direction<2)CUDA(cudaStreamSynchronize(runtime(c)->stream));if(direction==0)c->stats.uploaded_bytes+=bytes;else if(direction==1)c->stats.downloaded_bytes+=bytes;return lc_status(LAB_COMPUTE_OK,"transfer complete");}
__global__ static void vector_kernel(unsigned op,size_t n,double s,const double *x,double *y){for(size_t i=blockIdx.x*blockDim.x+threadIdx.x;i<n;i+=gridDim.x*blockDim.x){if(op==0)y[i]=s;else if(op==1)y[i]*=s;else y[i]+=s*x[i];}}
__global__ static void dot_kernel(size_t n,const double *x,const double *y,double *partial){__shared__ double sum[256];double v=0;for(size_t i=blockIdx.x*blockDim.x+threadIdx.x;i<n;i+=gridDim.x*blockDim.x)v+=x[i]*y[i];sum[threadIdx.x]=v;__syncthreads();for(unsigned d=128;d;d>>=1){if(threadIdx.x<d)sum[threadIdx.x]+=sum[threadIdx.x+d];__syncthreads();}if(!threadIdx.x)partial[blockIdx.x]=sum[0];}
__global__ static void sum_kernel(unsigned n,double *partial){__shared__ double sum[256];sum[threadIdx.x]=threadIdx.x<n?partial[threadIdx.x]:0;__syncthreads();for(unsigned d=128;d;d>>=1){if(threadIdx.x<d)sum[threadIdx.x]+=sum[threadIdx.x+d];__syncthreads();}if(!threadIdx.x)partial[0]=sum[0];}
static LabComputeStatus dot(LabCompute *c,size_t n,const double *x,const double *y,double *value){Runtime *r=runtime(c);unsigned b=blocks(n);dot_kernel<<<b,256,0,r->stream>>>(n,x,y,r->partial);sum_kernel<<<1,256,0,r->stream>>>(b,r->partial);CUDA(cudaGetLastError());TRY(lc_cuda_transfer(c,value,r->partial,sizeof(double),1));return lc_status(LAB_COMPUTE_OK,"FP64 dot");}
extern "C" LabComputeStatus lc_cuda_vector(LabCompute *c,unsigned op,size_t n,double scalar,const double *x,double *y,double *result){if(op==3)return dot(c,n,x,y,result);vector_kernel<<<blocks(n),256,0,runtime(c)->stream>>>(op,n,scalar,x,y);CUDA(cudaGetLastError());return lc_status(LAB_COMPUTE_OK,"vector queued");}
extern "C" LabComputeStatus lc_cuda_sparse(LabComputeSparse *a){Matrix *m=static_cast<Matrix*>(std::calloc(1,sizeof(Matrix)));if(!m)return lc_status(LAB_COMPUTE_ALLOCATION_FAILED,"CUDA CSR handle");a->native=m;LabCompute *c=a->owner;
#define ALLOC_COPY(field,count) TRY(lc_cuda_alloc(c,(void**)&m->field,(count)*sizeof(*m->field)));TRY(lc_cuda_transfer(c,m->field,a->field,(count)*sizeof(*m->field),0))
 ALLOC_COPY(row,a->n+1);ALLOC_COPY(col,a->nnz);ALLOC_COPY(value,a->nnz);ALLOC_COPY(diagonal,a->n);ALLOC_COPY(fixed,a->n);
#undef ALLOC_COPY
 if(a->n>SIZE_MAX/(7*sizeof(double)))return lc_status(LAB_COMPUTE_INVALID,"PCG workspace overflow");TRY(lc_cuda_alloc(c,(void**)&m->workspace,a->n*7*sizeof(double)));return lc_status(LAB_COMPUTE_OK,"resident CSR and PCG workspace");}
extern "C" LabComputeStatus lc_cuda_sparse_block3(LabComputeSparse *a){
 Matrix *m=static_cast<Matrix*>(a->native);size_t bytes=a->n*3*sizeof(double);
 TRY(lc_cuda_alloc(a->owner,(void**)&m->block_inverse,bytes));
 LabComputeStatus s=lc_cuda_transfer(a->owner,m->block_inverse,a->block_inverse,bytes,0);
 if(s.code){lc_cuda_free(a->owner,m->block_inverse,bytes);m->block_inverse=nullptr;}return s;
}
extern "C" void lc_cuda_sparse_destroy(LabComputeSparse *a){Matrix *m=static_cast<Matrix*>(a->native);if(!m)return;LabCompute *c=a->owner;lc_cuda_free(c,m->row,(a->n+1)*sizeof(size_t));lc_cuda_free(c,m->col,a->nnz*sizeof(uint32_t));lc_cuda_free(c,m->value,a->nnz*sizeof(double));lc_cuda_free(c,m->diagonal,a->n*sizeof(double));lc_cuda_free(c,m->fixed,a->n);lc_cuda_free(c,m->block_inverse,a->n*3*sizeof(double));lc_cuda_free(c,m->workspace,a->n*7*sizeof(double));std::free(m);a->native=nullptr;}
__global__ static void spmv_kernel(size_t n,const size_t *row,const uint32_t *col,const double *value,const unsigned char *fixed,const double *x,double *y){for(size_t i=blockIdx.x*blockDim.x+threadIdx.x;i<n;i+=gridDim.x*blockDim.x){double sum=0,correction=0;if(!fixed[i])for(size_t j=row[i];j<row[i+1];j++)if(!fixed[col[j]]){double v=value[j]*x[col[j]]-correction,next=sum+v;correction=(next-sum)-v;sum=next;}y[i]=sum;}}
extern "C" LabComputeStatus lc_cuda_spmv(const LabComputeSparse *a,const double *x,double *y){Matrix *m=static_cast<Matrix*>(a->native);spmv_kernel<<<blocks(a->n),256,0,runtime(a->owner)->stream>>>(a->n,m->row,m->col,m->value,m->fixed,x,y);CUDA(cudaGetLastError());return lc_status(LAB_COMPUTE_OK,"SpMV queued");}
__global__ static void residual_kernel(size_t n,const unsigned char *fixed,const double *b,const double *ap,const double *diag,const double *inverse,double *r,double *z,double *p){
 unsigned width=inverse?3:1;
 for(size_t base=(blockIdx.x*blockDim.x+threadIdx.x)*width;base<n;base+=gridDim.x*blockDim.x*width){
  double v[3]={0};for(unsigned j=0;j<width;j++){size_t i=base+j;v[j]=fixed[i]?0:b[i]-ap[i];r[i]=v[j];}
  for(unsigned j=0;j<width;j++){double w=0;if(inverse){for(unsigned k=0;k<3;k++)w+=inverse[base*3+j*3+k]*v[k];}else w=fixed[base]?0:v[0]/diag[base];z[base+j]=p[base+j]=w;}
 }
}
__global__ static void mask_kernel(size_t n,const unsigned char *fixed,double *b){for(size_t i=blockIdx.x*blockDim.x+threadIdx.x;i<n;i+=gridDim.x*blockDim.x)if(fixed[i])b[i]=0;}
__global__ static void update_kernel(size_t n,const unsigned char *fixed,double alpha,const double *p,const double *ap,const double *diag,const double *inverse,double *x,double *r,double *z){
 unsigned width=inverse?3:1;
 for(size_t base=(blockIdx.x*blockDim.x+threadIdx.x)*width;base<n;base+=gridDim.x*blockDim.x*width){
  double v[3]={0};for(unsigned j=0;j<width;j++){size_t i=base+j;if(!fixed[i]){x[i]+=alpha*p[i];r[i]-=alpha*ap[i];v[j]=r[i];}}
  for(unsigned j=0;j<width;j++){double w=0;if(inverse){for(unsigned k=0;k<3;k++)w+=inverse[base*3+j*3+k]*v[k];}else w=fixed[base]?0:v[0]/diag[base];z[base+j]=w;}
 }
}
__global__ static void direction_kernel(size_t n,double beta,const double *z,double *p){for(size_t i=blockIdx.x*blockDim.x+threadIdx.x;i<n;i+=gridDim.x*blockDim.x)p[i]=z[i]+beta*p[i];}
__global__ static void precise_spmv_kernel(size_t n,const size_t *row,const uint32_t *col,const double *value,const unsigned char *fixed,const double *x,double *y){
 for(size_t i=blockIdx.x*blockDim.x+threadIdx.x;i<n;i+=gridDim.x*blockDim.x){double sum=0,tail=0;
  if(!fixed[i])for(size_t q=row[i];q<row[i+1];q++)if(!fixed[col[q]]){double v=value[q]*x[col[q]],error=fma(value[q],x[col[q]],-v),next=sum+v;tail+=(fabs(sum)>=fabs(v)?(sum-next)+v:(v-next)+sum)+error;sum=next;}y[i]=sum+tail;
 }
}
static LabComputeStatus host_precondition(LabComputeSparse *a,const double *r,double *z,double *p){
 if(!a->precondition)return lc_status(LAB_COMPUTE_OK,"device preconditioner");
 size_t bytes=a->n*sizeof(double);TRY(lc_cuda_transfer(a->owner,a->host_work,r,bytes,1));
 a->precondition(a->precondition_user,a->host_work,a->host_work+a->n);
 for(size_t i=0;i<a->n;i++){if(a->fixed[i])a->host_work[a->n+i]=0;if(!std::isfinite(a->host_work[a->n+i]))return lc_status(LAB_COMPUTE_NONCONVERGENCE,"PRECONDITIONER_BREAKDOWN: nonfinite hybrid factor result");}
 TRY(lc_cuda_transfer(a->owner,z,a->host_work+a->n,bytes,0));if(p)TRY(lc_cuda_transfer(a->owner,p,z,bytes,2));return lc_status(LAB_COMPUTE_OK,"host factor applied");
}
__global__ static void true_residual_kernel(size_t n,const unsigned char *fixed,const double *b,const double *ap,const double *r,double *truth,double *difference){for(size_t i=blockIdx.x*blockDim.x+threadIdx.x;i<n;i+=gridDim.x*blockDim.x){truth[i]=fixed[i]?0:b[i]-ap[i];difference[i]=truth[i]-r[i];}}
static LabComputeStatus pcg_impl(LabComputeSparse *a,const double *rhs,double *output,double tol,unsigned maxit,LabComputeCancel cancel,void *user,LabComputeSolve *result,bool resident){
 LabCompute *c=a->owner;Runtime *rt=runtime(c);Matrix *m=static_cast<Matrix*>(a->native);size_t n=a->n;double *b=m->workspace,*x=b+n,*r=x+n,*z=r+n,*p=z+n,*ap=p+n,*truth=ap+n;
 CUDA(cudaEventRecord(rt->begin,rt->stream));TRY(lc_cuda_transfer(c,b,rhs,n*sizeof(double),resident?2:0));TRY(lc_cuda_transfer(c,x,output,n*sizeof(double),resident?2:0));mask_kernel<<<blocks(n),256,0,rt->stream>>>(n,m->fixed,b);CUDA(cudaGetLastError());TRY(lc_cuda_spmv(a,x,ap));residual_kernel<<<blocks(n),256,0,rt->stream>>>(n,m->fixed,b,ap,m->diagonal,m->block_inverse,r,z,p);CUDA(cudaGetLastError());TRY(host_precondition(a,r,z,p));double norm,rz;TRY(dot(c,n,b,b,&norm));norm=fmax(sqrt(norm),1e-20);TRY(dot(c,n,r,z,&rz));LabComputeStatus status=lc_status(LAB_COMPUTE_NONCONVERGENCE,"MAX_ITERATIONS: PCG iteration cap");double best=INFINITY,initial=0;unsigned progress=0;result->outcome=4;
 for(unsigned it=0;it<=maxit;it++){
  result->iterations=it;if(cancel&&cancel(user)){result->outcome=6;status=lc_status(LAB_COMPUTE_CANCELLED,"PCG cancelled between iterations");break;}
  double rr;TRY(dot(c,n,r,r,&rr));result->residual=sqrt(rr)/norm;if(!std::isfinite(rr)){result->outcome=5;status=lc_status(LAB_COMPUTE_SINGULAR,"nonfinite residual");break;}
  if(!it)initial=result->residual;
  if(result->residual<=tol||it==maxit||it%2048==0){
   double recursive=result->residual;precise_spmv_kernel<<<blocks(n),256,0,rt->stream>>>(n,m->row,m->col,m->value,m->fixed,x,ap);
   true_residual_kernel<<<blocks(n),256,0,rt->stream>>>(n,m->fixed,b,ap,r,truth,z);CUDA(cudaGetLastError());result->true_residual_checks++;
   double difference;TRY(dot(c,n,truth,truth,&rr));TRY(dot(c,n,z,z,&difference));result->residual=sqrt(rr)/norm;
   if(!std::isfinite(result->residual)){result->outcome=5;status=lc_status(LAB_COMPUTE_NONCONVERGENCE,"NUMERICAL_INVALID: true residual");break;}
   if(result->residual<best*.95){best=result->residual;progress=it;}
   if(result->residual<=tol){result->converged=true;result->outcome=0;status=lc_status(LAB_COMPUTE_OK,"FP64 PCG compensated physical residual converged");break;}
   if(it-progress>=8192){result->outcome=1;status=lc_status(LAB_COMPUTE_NONCONVERGENCE,"STAGNATED: physical residual made no sustained progress");break;}
   if(result->residual>fmax(initial,1.)*1e12){result->outcome=3;status=lc_status(LAB_COMPUTE_NONCONVERGENCE,"DIVERGED: physical residual growth");break;}
   if(recursive<=tol||sqrt(difference)>.1*sqrt(rr)){
    residual_kernel<<<blocks(n),256,0,rt->stream>>>(n,m->fixed,b,ap,m->diagonal,m->block_inverse,r,z,p);CUDA(cudaGetLastError());
    TRY(host_precondition(a,r,z,p));result->residual_replacements++;TRY(dot(c,n,r,z,&rz));
   }
  }
  if(it==maxit)break;
  TRY(lc_cuda_spmv(a,p,ap));double pap;TRY(dot(c,n,p,ap,&pap));if(!std::isfinite(pap)||pap<=0||!std::isfinite(rz)||rz<=0){result->outcome=(!std::isfinite(pap)||!std::isfinite(rz))?5:2;status=lc_status(LAB_COMPUTE_SINGULAR,"nonpositive PCG curvature");break;}
  update_kernel<<<blocks(n),256,0,rt->stream>>>(n,m->fixed,rz/pap,p,ap,m->diagonal,m->block_inverse,x,r,z);CUDA(cudaGetLastError());TRY(host_precondition(a,r,z,nullptr));double next;TRY(dot(c,n,r,z,&next));direction_kernel<<<blocks(n),256,0,rt->stream>>>(n,next/rz,z,p);CUDA(cudaGetLastError());rz=next;
 }
 CUDA(cudaEventRecord(rt->end,rt->stream));CUDA(cudaEventSynchronize(rt->end));float ms=0;CUDA(cudaEventElapsedTime(&ms,rt->begin,rt->end));c->stats.device_seconds+=ms*.001;
 /* Never publish a failed/cancelled iterate into the caller's result. */
 if(!status.code)TRY(lc_cuda_transfer(c,output,x,n*sizeof(double),resident?2:1));return status;
}

extern "C" LabComputeStatus lc_cuda_pcg(LabComputeSparse *a,const double *rhs,double *output,double tol,unsigned maxit,LabComputeCancel cancel,void *user,LabComputeSolve *result){return pcg_impl(a,rhs,output,tol,maxit,cancel,user,result,false);}
#include "cartesian.cuh"
