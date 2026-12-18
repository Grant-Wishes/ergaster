#include "lab/sparse.h"
#include "sparse_internal.h"
#include "internal.h"
#include "lab/platform.h"
#include <pthread.h>
#include <stdatomic.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
void lab_sparse_free(LabSparse *a){free(a->row);free(a->col);free(a->value);free(a->diagonal);free(a->factor);free(a->block_inverse);memset(a,0,sizeof *a);}
void lab_sparse_add(LabSparse *a,size_t row,size_t col,double value){size_t lo=a->row[row],hi=a->row[row+1];while(lo<hi){size_t mid=lo+(hi-lo)/2;if(a->col[mid]<col)lo=mid+1;else hi=mid;}if(lo<a->row[row+1]&&a->col[lo]==col)a->value[lo]+=value;}
typedef struct {LabSparseRowKernel kernel;const LabSparse *a;const double *x;double *y;const unsigned char *fixed;size_t begin,end;} RowJob;
static void *row_job(void *user){RowJob *j=user;j->kernel(j->a,j->x,j->y,j->fixed,j->begin,j->end);return NULL;}
static unsigned row_threads(void){   /* lab_available_cpus reads /proc and /sys: once per process */
 static _Atomic unsigned cached;unsigned t=atomic_load(&cached);
 if(!t){t=lab_available_cpus();if(t>8)t=8;if(t<1)t=1;atomic_store(&cached,t);}
 return t;
}
void lab_sparse_rows(LabSparseRowKernel kernel,const LabSparse *a,const double *x,double *y,const unsigned char *fixed,unsigned threads){
 if(!threads)threads=a->nnz>=LAB_SPARSE_PARALLEL_NNZ?row_threads():1;
 if(threads>8)threads=8;
 if(threads<=1||a->n<2*threads){kernel(a,x,y,fixed,0,a->n);return;}
 RowJob job[8];pthread_t thread[8];bool started[8]={false};size_t begin=0;
 for(unsigned w=0;w<threads;w++){   /* contiguous row ranges with about nnz/threads entries each */
  size_t end=a->n;
  if(w+1<threads){size_t target=(size_t)((double)a->nnz*(w+1)/threads),lo=begin,hi=a->n;while(lo<hi){size_t mid=lo+(hi-lo)/2;if(a->row[mid]<target)lo=mid+1;else hi=mid;}end=lo;}
  job[w]=(RowJob){kernel,a,x,y,fixed,begin,end};begin=end;
 }
 for(unsigned w=1;w<threads;w++)started[w]=!pthread_create(thread+w,NULL,row_job,job+w);
 row_job(job);
 for(unsigned w=1;w<threads;w++){if(started[w])pthread_join(thread[w],NULL);else row_job(job+w);}
}
void lab_sparse_multiply_rows(const LabSparse *a,const double *x,double *y,const unsigned char *fixed,size_t begin,size_t end){
 for(size_t i=begin;i<end;i++){double sum=0,correction=0;if(!fixed||!fixed[i])for(size_t k=a->row[i];k<a->row[i+1];k++)if(!fixed||!fixed[a->col[k]]){double value=a->value[k]*x[a->col[k]]-correction,next=sum+value;correction=(next-sum)-value;sum=next;}y[i]=sum;}
}
void lab_sparse_multiply(const LabSparse *a,const double *x,double *y,const unsigned char *fixed){lab_sparse_rows(lab_sparse_multiply_rows,a,x,y,fixed,0);}
static LabResult ic0_shift(LabSparse *a,const unsigned char *fixed,double shift,LabIcEvidence *e){
 double *factor=calloc(a->nnz,sizeof *factor);if(!factor)return lab_result(LAB_OOM,0,"IC(0) factors");
 for(size_t i=0;i<a->n;i++){
  double diagonal=(fixed&&fixed[i]?1:a->diagonal[i])*(1+shift);size_t diag=SIZE_MAX;
  for(size_t k=a->row[i];k<a->row[i+1];k++){
   size_t j=a->col[k];if(j==i){diag=k;break;}
   if(j>i)break;
   if(fixed&&(fixed[i]||fixed[j]))continue;
   double sum=a->value[k];size_t x=a->row[i],y=a->row[j],jd=SIZE_MAX;
   while(x<k&&y<a->row[j+1]&&a->col[y]<j){if(a->col[x]==a->col[y]){sum-=factor[x]*factor[y];x++;y++;}else if(a->col[x]<a->col[y])x++;else y++;}
   for(size_t z=a->row[j];z<a->row[j+1];z++)if(a->col[z]==j){jd=z;break;}
   if(jd==SIZE_MAX||factor[jd]<=0){free(factor);return lab_result(LAB_FEM_SINGULAR,0,"IC(0) missing/nonpositive diagonal");}
   factor[k]=sum/factor[jd];diagonal-=factor[k]*factor[k];
  }
  if(diag==SIZE_MAX||!isfinite(diagonal)||diagonal<=0){if(e)e->breakdown_row=i;free(factor);return lab_result(LAB_FEM_SINGULAR,0,"IC(0) nonpositive pivot");}factor[diag]=fixed&&fixed[i]?1:sqrt(diagonal);if(e){e->minimum_pivot=fmin(e->minimum_pivot,diagonal);e->maximum_pivot=fmax(e->maximum_pivot,diagonal);}
 }
 free(a->factor);a->factor=factor;return lab_result(LAB_OK,0,"IC(0) ready");
}
LabResult lab_sparse_ic0(LabSparse *a,const unsigned char *fixed){return ic0_shift(a,fixed,0,NULL);}
LabResult lab_sparse_ic0_robust(LabSparse *a,const unsigned char *fixed,LabIcEvidence *e){
 if(!a||!e)return lab_result(LAB_INVALID,0,"IC factor/evidence required");
 *e=(LabIcEvidence){.breakdown_row=SIZE_MAX};
 for(size_t i=0;i<a->n;i++)if((!fixed||!fixed[i])&&(!isfinite(a->diagonal[i])||a->diagonal[i]<=0))return lab_result(LAB_FEM_SINGULAR,0,"nonpositive diagonal; IC retry forbidden");
 const double shifts[]={0,1e-4,1e-3,1e-2,.1};LabResult r=lab_result(LAB_FEM_SINGULAR,0,"IC retries exhausted");
 for(unsigned i=0;i<sizeof shifts/sizeof *shifts;i++){e->attempts++;e->shift=shifts[i];e->minimum_pivot=INFINITY;e->maximum_pivot=0;r=ic0_shift(a,fixed,shifts[i],e);if(r.code!=LAB_FEM_SINGULAR)break;}
 return r;
}
void lab_sparse_precondition(const LabSparse *a,const unsigned char *fixed,const double *r,double *z){
 if(a->block_inverse&&!a->factor){for(size_t base=0;base<a->n;base+=3)for(unsigned i=0;i<3;i++){double sum=0;for(unsigned j=0;j<3;j++)sum+=a->block_inverse[base*3+i*3+j]*r[base+j];z[base+i]=sum;}return;}
 for(size_t i=0;i<a->n;i++){if(fixed&&fixed[i]){z[i]=0;continue;}if(!a->factor){z[i]=r[i]/(fabs(a->diagonal[i])>1e-30?fabs(a->diagonal[i]):1);continue;}double sum=r[i];for(size_t k=a->row[i];k<a->row[i+1];k++){size_t j=a->col[k];if(j<i)sum-=a->factor[k]*z[j];else if(j==i){z[i]=sum/a->factor[k];break;}}}
 if(a->factor)for(size_t i=a->n;i-->0;){if(fixed&&fixed[i])continue;size_t end=a->row[i];while(end<a->row[i+1]&&a->col[end]<i)end++;z[i]/=a->factor[end];for(size_t k=a->row[i];k<end;k++)z[a->col[k]]-=a->factor[k]*z[i];}
}
