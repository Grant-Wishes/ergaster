#include "internal.h"
#include "lab/sparse.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
LabComputeStatus lc_status(LabComputeCode code,const char *message){LabComputeStatus r={.code=code};snprintf(r.message,sizeof r.message,"%s",message);return r;}
#define OK() lc_status(LAB_COMPUTE_OK,"OK")
#define INVALID() lc_status(LAB_COMPUTE_INVALID,"invalid compute argument or ownership")
const char *lab_compute_code_name(LabComputeCode code){static const char *names[]={"OK","COMPUTE_BACKEND_UNAVAILABLE","INVALID_ARGUMENT","GPU_ALLOCATION_FAILED","GPU_KERNEL_FAILED","GPU_UNSUPPORTED_OPERATION","SOLVER_NONCONVERGENCE","SINGULAR_SYSTEM","CANCELLED"};return (unsigned)code<sizeof names/sizeof *names?names[code]:"UNKNOWN";}
const char *lab_compute_backend_name(LabComputeBackend backend){return backend==LAB_COMPUTE_CPU?"CPU":backend==LAB_COMPUTE_CUDA?"CUDA":backend==LAB_COMPUTE_AUTO?"AUTO":"UNKNOWN";}
LabComputeStatus lab_compute_device(LabComputeDevice *d){if(!d)return INVALID();memset(d,0,sizeof *d);
#ifdef LAB_HAS_CUDA
 return lc_cuda_device(d);
#else
 return lc_status(LAB_COMPUTE_UNAVAILABLE,"CUDA backend not compiled");
#endif
}
LabComputeStatus lab_compute_create(LabComputeBackend backend,LabCompute **out){if(!out||(unsigned)backend>LAB_COMPUTE_AUTO)return INVALID();*out=NULL;
#ifndef LAB_HAS_CUDA
 if(backend==LAB_COMPUTE_CUDA)return lc_status(LAB_COMPUTE_UNAVAILABLE,"CUDA backend not compiled");
#endif
 LabCompute *c=calloc(1,sizeof *c);if(!c)return lc_status(LAB_COMPUTE_ALLOCATION_FAILED,"compute context allocation");c->memory_limit=SIZE_MAX;c->stats.backend=backend==LAB_COMPUTE_AUTO?LAB_COMPUTE_CPU:backend;c->stats.precision_bits=64;c->stats.version=LAB_COMPUTE_VERSION;
#ifdef LAB_HAS_CUDA
 if(c->stats.backend==LAB_COMPUTE_CUDA){LabComputeStatus r=lc_cuda_create(c);if(r.code){free(c);return r;}}
#endif
 *out=c;return OK();}
LabComputeStatus lab_compute_destroy(LabCompute *c){if(!c)return OK();c->released=true;if(c->children)return OK();LabComputeStatus status=c->failure;
#ifdef LAB_HAS_CUDA
 if(c->stats.backend==LAB_COMPUTE_CUDA)status=lc_cuda_destroy(c);
#endif
 free(c);return status;}
static LabComputeStatus release_child(LabCompute *c){c->children--;if(c->released&&!c->children)return lab_compute_destroy(c);return c->failure;}
const LabComputeStats *lab_compute_stats(const LabCompute *c){return c?&c->stats:NULL;}
LabComputeStatus lab_compute_memory_limit(LabCompute *c,size_t bytes){if(!c||bytes<c->stats.allocated_bytes)return INVALID();c->memory_limit=bytes;return OK();}
LabComputeStatus lab_compute_sync(LabCompute *c){if(!c)return INVALID();
#ifdef LAB_HAS_CUDA
 if(c->stats.backend==LAB_COMPUTE_CUDA)return lc_cuda_sync(c);
#endif
 return OK();}
LabComputeStatus lab_compute_buffer(LabCompute *c,size_t n,LabComputeBuffer **out){if(!out)return INVALID();
 *out=NULL;if(!c||c->released||!n||n>SIZE_MAX/sizeof(double))return INVALID();if(n*sizeof(double)>c->memory_limit-c->stats.allocated_bytes)return lc_status(LAB_COMPUTE_ALLOCATION_FAILED,"configured compute memory limit");LabComputeBuffer *b=calloc(1,sizeof *b);if(!b)return lc_status(LAB_COMPUTE_ALLOCATION_FAILED,"buffer handle");b->owner=c;b->n=n;
#ifdef LAB_HAS_CUDA
 if(c->stats.backend==LAB_COMPUTE_CUDA){LabComputeStatus r=lc_cuda_alloc(c,(void**)&b->data,n*sizeof(double));if(r.code){free(b);return r;}}else
#endif
 {b->data=malloc(n*sizeof(double));if(!b->data){free(b);return lc_status(LAB_COMPUTE_ALLOCATION_FAILED,"CPU buffer");}c->stats.allocated_bytes+=n*sizeof(double);c->stats.allocations++;if(c->stats.allocated_bytes>c->stats.peak_bytes)c->stats.peak_bytes=c->stats.allocated_bytes;}
 c->children++;*out=b;return OK();}
LabComputeStatus lab_compute_buffer_destroy(LabComputeBuffer *b){if(!b)return OK();LabCompute *c=b->owner;
#ifdef LAB_HAS_CUDA
 if(c->stats.backend==LAB_COMPUTE_CUDA)lc_cuda_free(c,b->data,b->n*sizeof(double));else
#endif
 {free(b->data);c->stats.allocated_bytes-=b->n*sizeof(double);}free(b);return release_child(c);}
LabComputeStatus lab_compute_upload(LabComputeBuffer *b,const double *src,size_t n){if(!b||!src||n>b->n)return INVALID();
#ifdef LAB_HAS_CUDA
 if(b->owner->stats.backend==LAB_COMPUTE_CUDA)return lc_cuda_transfer(b->owner,b->data,src,n*sizeof(double),0);
#endif
 memcpy(b->data,src,n*sizeof(double));return OK();}
LabComputeStatus lab_compute_download(const LabComputeBuffer *b,double *dst,size_t n){if(!b||!dst||n>b->n)return INVALID();
#ifdef LAB_HAS_CUDA
 if(b->owner->stats.backend==LAB_COMPUTE_CUDA)return lc_cuda_transfer(b->owner,dst,b->data,n*sizeof(double),1);
#endif
 memcpy(dst,b->data,n*sizeof(double));return OK();}
static bool compatible(const LabComputeBuffer *a,const LabComputeBuffer *b){return a&&b&&a->owner==b->owner&&a->n==b->n;}
LabComputeStatus lab_compute_copy(const LabComputeBuffer *a,LabComputeBuffer *b){if(!compatible(a,b))return INVALID();if(a==b)return OK();
#ifdef LAB_HAS_CUDA
 if(b->owner->stats.backend==LAB_COMPUTE_CUDA)return lc_cuda_transfer(b->owner,b->data,a->data,b->n*sizeof(double),2);
#endif
 memcpy(b->data,a->data,b->n*sizeof(double));return OK();}
static LabComputeStatus vector(unsigned op,double scale,const LabComputeBuffer *x,LabComputeBuffer *y,double *result){if(!y||!isfinite(scale)||(op>=2&&!compatible(x,y))||(op==3&&!result))return INVALID();
#ifdef LAB_HAS_CUDA
 if(y->owner->stats.backend==LAB_COMPUTE_CUDA)return lc_cuda_vector(y->owner,op,y->n,scale,x?x->data:NULL,y->data,result);
#endif
 double sum=0,correction=0;for(size_t i=0;i<y->n;i++){if(op==0)y->data[i]=scale;else if(op==1)y->data[i]*=scale;else if(op==2)y->data[i]+=scale*x->data[i];else {double value=x->data[i]*y->data[i]-correction,next=sum+value;correction=(next-sum)-value;sum=next;}}if(result)*result=sum;return OK();}
LabComputeStatus lab_compute_fill(LabComputeBuffer *b,double v){return vector(0,v,NULL,b,NULL);}
LabComputeStatus lab_compute_scale(LabComputeBuffer *b,double v){return vector(1,v,NULL,b,NULL);}
LabComputeStatus lab_compute_axpy(double v,const LabComputeBuffer *x,LabComputeBuffer *y){return vector(2,v,x,y,NULL);}
LabComputeStatus lab_compute_dot(const LabComputeBuffer *x,const LabComputeBuffer *y,double *result){return vector(3,0,x,(LabComputeBuffer*)y,result);}
LabComputeStatus lab_compute_sparse(LabCompute *c,size_t n,size_t nnz,const size_t *row,const uint32_t *col,const double *value,const unsigned char *fixed,LabComputeSparse **out){
 if(!out)return INVALID();
 *out=NULL;
 if(!c||c->released||!n||n>UINT32_MAX||!nnz||nnz>SIZE_MAX/sizeof(double)||!row||!col||!value||row[0]||row[n]!=nnz)return INVALID();
 for(size_t i=0;i<n;i++){if(row[i]>row[i+1]||row[i+1]>nnz)return INVALID();bool diagonal=false;for(size_t j=row[i];j<row[i+1];j++){if(col[j]>=n||!isfinite(value[j])||(j>row[i]&&col[j]<=col[j-1]))return INVALID();if(col[j]==i){diagonal=true;if((!fixed||!fixed[i])&&value[j]<=0)return lc_status(LAB_COMPUTE_SINGULAR,"nonpositive diagonal");}}if(!diagonal)return lc_status(LAB_COMPUTE_SINGULAR,"missing diagonal");}
 LabComputeSparse *a=calloc(1,sizeof *a);if(!a)return lc_status(LAB_COMPUTE_ALLOCATION_FAILED,"sparse handle");a->owner=c;a->n=n;a->nnz=nnz;c->children++;
 a->row=malloc((n+1)*sizeof *row);a->col=malloc(nnz*sizeof *col);a->value=malloc(nnz*sizeof *value);a->diagonal=calloc(n,sizeof(double));a->fixed=calloc(n,1);
 if(!a->row||!a->col||!a->value||!a->diagonal||!a->fixed){lab_compute_sparse_destroy(a);return lc_status(LAB_COMPUTE_ALLOCATION_FAILED,"sparse snapshot");}
 memcpy(a->row,row,(n+1)*sizeof *row);memcpy(a->col,col,nnz*sizeof *col);memcpy(a->value,value,nnz*sizeof *value);if(fixed)memcpy(a->fixed,fixed,n);for(size_t i=0;i<n;i++)for(size_t j=row[i];j<row[i+1];j++)if(col[j]==i)a->diagonal[i]=value[j];
#ifdef LAB_HAS_CUDA
 if(c->stats.backend==LAB_COMPUTE_CUDA){LabComputeStatus r=lc_cuda_sparse(a);if(r.code){lab_compute_sparse_destroy(a);return r;}}
#endif
 *out=a;return OK();}
LabComputeStatus lab_compute_sparse_preconditioner(LabComputeSparse *a,void (*apply)(void *,const double *,double *),void *user){
 if(!a||!apply||a->n>SIZE_MAX/(2*sizeof(double)))return INVALID();
 if(!a->host_work){a->host_work=malloc(a->n*2*sizeof(double));if(!a->host_work)return lc_status(LAB_COMPUTE_ALLOCATION_FAILED,"hybrid preconditioner staging");}
 a->precondition=apply;a->precondition_user=user;return OK();
}
LabComputeStatus lab_compute_sparse_block3(LabComputeSparse *a){
 if(!a)return INVALID();
 if(a->block_inverse)return OK();
 LabSparse matrix={.n=a->n,.nnz=a->nnz,.row=a->row,.col=a->col,.value=a->value,.diagonal=a->diagonal};
 LabResult r=lab_sparse_block3(&matrix,a->fixed,&a->block_inverse);
 if(r.code)return lc_status(r.code==LAB_OOM?LAB_COMPUTE_ALLOCATION_FAILED:LAB_COMPUTE_SINGULAR,r.message);
#ifdef LAB_HAS_CUDA
 if(a->owner->stats.backend==LAB_COMPUTE_CUDA){LabComputeStatus s=lc_cuda_sparse_block3(a);if(s.code){free(a->block_inverse);a->block_inverse=NULL;}return s;}
#endif
 return OK();
}
LabComputeStatus lab_compute_sparse_destroy(LabComputeSparse *a){if(!a)return OK();LabCompute *c=a->owner;
#ifdef LAB_HAS_CUDA
 if(c->stats.backend==LAB_COMPUTE_CUDA)lc_cuda_sparse_destroy(a);
#endif
 free(a->row);free(a->col);free(a->value);free(a->diagonal);free(a->block_inverse);free(a->host_work);free(a->fixed);free(a);return release_child(c);}
LabComputeStatus lab_compute_spmv(const LabComputeSparse *a,const LabComputeBuffer *x,LabComputeBuffer *y){if(!a||!compatible(x,y)||a->owner!=x->owner||a->n!=x->n||x==y)return INVALID();
#ifdef LAB_HAS_CUDA
 if(a->owner->stats.backend==LAB_COMPUTE_CUDA)return lc_cuda_spmv(a,x->data,y->data);
#endif
 LabSparse matrix={.n=a->n,.nnz=a->nnz,.row=a->row,.col=a->col,.value=a->value};lab_sparse_multiply(&matrix,x->data,y->data,a->fixed);return OK();}
LabComputeStatus lab_compute_pcg(LabComputeSparse *a,const double *rhs,double *x,double tol,unsigned maxit,LabComputeCancel cancel,void *user,LabComputeSolve *result){
 if(!result)return INVALID();
 *result=(LabComputeSolve){.residual=INFINITY,.outcome=LAB_PCG_NUMERICAL_INVALID};if(!a||!rhs||!x||!isfinite(tol)||tol<=0||tol>=1||!maxit)return INVALID();
 for(size_t i=0;i<a->n;i++)if(!isfinite(rhs[i])||!isfinite(x[i]))return INVALID();
 if(cancel&&cancel(user)){result->outcome=LAB_PCG_CANCELLED;return lc_status(LAB_COMPUTE_CANCELLED,"cancelled before solve");}
#ifdef LAB_HAS_CUDA
 if(a->owner->stats.backend==LAB_COMPUTE_CUDA)return lc_cuda_pcg(a,rhs,x,tol,maxit,cancel,user,result);
#endif
 LabSparse matrix={.n=a->n,.nnz=a->nnz,.row=a->row,.col=a->col,.value=a->value,.diagonal=a->diagonal,.block_inverse=a->block_inverse};
 double *candidate=malloc(a->n*sizeof(double));if(!candidate)return lc_status(LAB_COMPUTE_ALLOCATION_FAILED,"CPU PCG candidate");memcpy(candidate,x,a->n*sizeof(double));LabPcgControl control={.tolerance=tol,.max_iterations=maxit,.check_interval=2048,.stagnation_window=8192,.cancel=cancel,.cancel_user=user,.precondition=a->precondition,.precondition_user=a->precondition_user};LabPcgEvidence evidence;LabResult r=lab_sparse_pcg(&matrix,a->fixed,rhs,candidate,&control,&evidence);result->iterations=evidence.iterations;result->residual=evidence.residual;result->true_residual_checks=evidence.true_residual_checks;result->residual_replacements=evidence.residual_replacements;result->outcome=evidence.outcome;result->converged=r.code==LAB_OK;if(result->converged)memcpy(x,candidate,a->n*sizeof(double));free(candidate);
 return lc_status(r.code==LAB_OK?LAB_COMPUTE_OK:r.code==LAB_OOM?LAB_COMPUTE_ALLOCATION_FAILED:r.code==LAB_FEM_SINGULAR?LAB_COMPUTE_SINGULAR:r.code==LAB_CANCELLED?LAB_COMPUTE_CANCELLED:LAB_COMPUTE_NONCONVERGENCE,r.message);
}

LabComputeBackend lab_compute_select(LabComputeBackend requested,LabComputeWorkload workload,size_t size){
 if(requested!=LAB_COMPUTE_AUTO)return requested;
 /* Conservative measured DGX thresholds; unknown devices retain CPU. */
 size_t threshold=workload==LAB_COMPUTE_WORK_STRUCTURAL?50000:workload==LAB_COMPUTE_WORK_CFD3?32768:workload==LAB_COMPUTE_WORK_RANS3?262144:SIZE_MAX;
 if(threshold==SIZE_MAX||size<threshold)return LAB_COMPUTE_CPU;
 LabComputeDevice device;LabComputeStatus r=lab_compute_device(&device);
 return !r.code&&device.major==12&&device.minor==1&&strstr(device.name,"GB10")?LAB_COMPUTE_CUDA:LAB_COMPUTE_CPU;
}

LabComputeBackend lab_compute_select_structural(LabComputeBackend requested,size_t dofs,size_t nnz,unsigned order,unsigned policy,bool repeated_inverse){
 if(requested!=LAB_COMPUTE_AUTO)return requested;
 /* Measured FP64 T10 crossover includes factor application, CSR density and
    transfer cost. Repeated modal inverses amortize setup at smaller sizes.
    A-like static systems now favor CPU after factor hardening. No geometry IDs. */
 if(order==2&&policy>=3&&dofs>=(repeated_inverse?3000u:10000u)&&nnz/dofs>=60)return lab_compute_select(LAB_COMPUTE_AUTO,LAB_COMPUTE_WORK_STRUCTURAL,50000);
 return lab_compute_select(requested,LAB_COMPUTE_WORK_STRUCTURAL,dofs);
}
