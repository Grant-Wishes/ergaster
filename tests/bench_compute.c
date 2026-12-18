/* Optional backend microbenchmark. End-to-end values, never solver speedups. */
#include "lab/compute.h"
#include "lab/platform.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <math.h>
static void good(LabComputeStatus r){if(r.code){fprintf(stderr,"%s: %s\n",lab_compute_code_name(r.code),r.message);exit(1);}}
static void run(size_t n,LabComputeBackend backend,bool sparse){
 double *input=malloc(n*sizeof(double)),*output=malloc(n*sizeof(double));assert(input&&output);for(size_t i=0;i<n;i++)input[i]=1+(i%23)*.01;
 size_t *row=NULL;uint32_t *col=NULL;double *value=NULL;size_t nnz=3*n-2;
 if(sparse){row=malloc((n+1)*sizeof *row);col=malloc(nnz*sizeof *col);value=malloc(nnz*sizeof *value);assert(row&&col&&value);size_t at=0;for(size_t i=0;i<n;i++){row[i]=at;if(i){col[at]=(uint32_t)i-1;value[at++]=-1;}col[at]=(uint32_t)i;value[at++]=3;if(i+1<n){col[at]=(uint32_t)i+1;value[at++]=-1;}}row[n]=at;assert(at==nnz);}
 for(unsigned repeat=0;repeat<4;repeat++){double start=lab_monotonic_seconds();LabCompute *c=NULL;LabComputeBuffer *x=NULL,*y=NULL;LabComputeSparse *a=NULL;good(lab_compute_create(backend,&c));good(lab_compute_buffer(c,n,&x));good(lab_compute_buffer(c,n,&y));good(lab_compute_upload(x,input,n));good(lab_compute_fill(y,0));if(sparse)good(lab_compute_sparse(c,n,nnz,row,col,value,NULL,&a));double setup=lab_monotonic_seconds()-start,begin=lab_monotonic_seconds();for(unsigned k=0;k<100;k++){if(sparse)good(lab_compute_spmv(a,x,y));else good(lab_compute_axpy(.001,x,y));}good(lab_compute_sync(c));double execution=lab_monotonic_seconds()-begin,dot=0;good(lab_compute_dot(x,y,&dot));good(lab_compute_download(y,output,n));double total=lab_monotonic_seconds()-start,delta=0,expected_dot=0;for(size_t i=0;i<n;i++){double expected=sparse?3*input[i]-(i?input[i-1]:0)-(i+1<n?input[i+1]:0):.1*input[i];delta=fmax(delta,fabs(output[i]-expected));expected_dot+=input[i]*expected;}assert(delta<1e-12&&fabs(dot-expected_dot)<1e-8*fabs(expected_dot));printf("primitive %s %s n %zu repeat %u setup_s %.9g execute_100_s %.9g total_s %.9g delta %.9g peak %zu%s\n",sparse?"SpMV":"AXPY",lab_compute_backend_name(backend),n,repeat,setup,execution,total,delta,lab_compute_stats(c)->peak_bytes,repeat?"":" WARMUP");good(lab_compute_sparse_destroy(a));good(lab_compute_buffer_destroy(x));good(lab_compute_buffer_destroy(y));good(lab_compute_destroy(c));}
 free(input);free(output);free(row);free(col);free(value);
}
int main(void){for(unsigned backend=0;backend<2;backend++){run(1003,(LabComputeBackend)backend,false);run(65536,(LabComputeBackend)backend,false);run(1048576,(LabComputeBackend)backend,false);run(8388608,(LabComputeBackend)backend,false);run(1000,(LabComputeBackend)backend,true);run(10000,(LabComputeBackend)backend,true);run(100000,(LabComputeBackend)backend,true);}return 0;}
