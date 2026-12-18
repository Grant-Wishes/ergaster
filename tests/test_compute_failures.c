#include "lab/compute.h"
#include "lab/compute_result.h"
#include <assert.h>
#include <float.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>
static long remaining=-1;
void *__real_malloc(size_t);void *__real_calloc(size_t,size_t);void *__real_realloc(void *,size_t);
static bool fail(void){if(remaining<0)return false;if(remaining--==0){remaining=-1;return true;}return false;}
void *__wrap_malloc(size_t n){return fail()?NULL:__real_malloc(n);}void *__wrap_calloc(size_t n,size_t z){return fail()?NULL:__real_calloc(n,z);}void *__wrap_realloc(void *p,size_t n){return fail()?NULL:__real_realloc(p,n);}
static void allocations(LabComputeBackend backend){unsigned failures=0;bool complete=false;for(long i=0;i<40&&!complete;i++){
 LabCompute *c=NULL;LabComputeBuffer *b=NULL;LabComputeSparse *a=NULL;double rhs[2]={1,1},x[2]={0,0};size_t row[3]={0,2,4};uint32_t col[4]={0,1,0,1};double value[4]={2,-1,-1,2};remaining=i;LabComputeStatus status=lab_compute_create(backend,&c);if(!status.code)status=lab_compute_buffer(c,2,&b);if(!status.code)status=lab_compute_sparse(c,2,4,row,col,value,NULL,&a);LabComputeSolve d;if(!status.code)status=lab_compute_pcg(a,rhs,x,1e-12,10,NULL,NULL,&d);remaining=-1;if(status.code){assert(status.code==LAB_COMPUTE_ALLOCATION_FAILED);assert(x[0]==0&&x[1]==0);failures++;}else{assert(d.converged&&x[0]==1&&x[1]==1);complete=true;}lab_compute_sparse_destroy(a);lab_compute_buffer_destroy(b);if(c)assert(lab_compute_stats(c)->allocated_bytes==(backend==LAB_COMPUTE_CPU?0:2048));lab_compute_destroy(c);
 }assert(complete&&failures>=(backend==LAB_COMPUTE_CPU?10u:7u));printf("PASS %s compute allocation rollback: %u failures\n",lab_compute_backend_name(backend),failures);}
static void identity(void *user,const double *r,double *z){(void)user;for(unsigned i=0;i<3;i++)z[i]=r[i];}
static void preconditioner_allocations(LabComputeBackend backend){
 bool complete=false;unsigned failures=0;for(long i=0;i<40&&!complete;i++){
  LabCompute *c=NULL;LabComputeSparse *a=NULL;assert(!lab_compute_create(backend,&c).code);size_t base=lab_compute_stats(c)->allocated_bytes;
  size_t row[]={0,2,5,7};uint32_t col[]={0,1,0,1,2,1,2};double val[]={2,-1,-1,2,-1,-1,2},rhs[]={1,0,1},x[]={0,0,0};
  assert(!lab_compute_sparse(c,3,7,row,col,val,NULL,&a).code);remaining=i;LabComputeStatus s=lab_compute_sparse_block3(a);
  if(!s.code)s=lab_compute_sparse_preconditioner(a,identity,NULL);
  LabComputeSolve d;if(!s.code)s=lab_compute_pcg(a,rhs,x,1e-12,20,NULL,NULL,&d);remaining=-1;
  if(s.code){assert(s.code==LAB_COMPUTE_ALLOCATION_FAILED);assert(x[0]==0&&x[1]==0&&x[2]==0);failures++;}
  else{assert(d.converged);for(unsigned j=0;j<3;j++)assert(fabs(x[j]-1)<1e-10);complete=true;}
  assert(!lab_compute_sparse_destroy(a).code&&lab_compute_stats(c)->allocated_bytes==base);assert(!lab_compute_destroy(c).code);
 }assert(complete&&failures>=2);printf("PASS %s block/hybrid allocation cleanup: %u failures\n",lab_compute_backend_name(backend),failures);
}
static void provenance(void){char dir[160],path[200];snprintf(dir,sizeof dir,"build/compute-provenance-%ld",(long)getpid());assert(!mkdir(dir,0700));snprintf(path,sizeof path,"%s/compute.bin",dir);LabComputeStats a={.backend=LAB_COMPUTE_CUDA,.version=1,.precision_bits=64,.peak_bytes=4096,.device={.available=true,.major=12,.minor=1,.runtime_version=13000,.name="Synthetic metadata test"}},b;assert(!lab_compute_store(dir,&a,42).code);assert(!lab_compute_load(dir,&b,42).code&&b.backend==LAB_COMPUTE_CUDA&&b.precision_bits==64);assert(lab_compute_load(dir,&b,43).code==LAB_MALFORMED);FILE *f=fopen(path,"rb");assert(f);unsigned char bytes[1024];size_t size=fread(bytes,1,sizeof bytes,f);fclose(f);assert(size>128&&size<sizeof bytes);for(size_t i=0;i<size;i++){bytes[i]^=1;f=fopen(path,"wb");assert(f&&fwrite(bytes,1,size,f)==size);fclose(f);assert(lab_compute_load(dir,&b,42).code==LAB_MALFORMED);bytes[i]^=1;}assert(!unlink(path));assert(lab_compute_load(dir,&b,42).code==LAB_RESULT_FORMAT_UNSUPPORTED);LabBackendEquivalence eq={.measured=true,.passed=true,.count=3,.maximum_absolute=1e-12,.relative_l2=1e-13,.absolute_tolerance=1e-9,.relative_tolerance=1e-7},loaded;assert(!lab_compute_equivalence_store(dir,&eq,42).code);assert(!lab_compute_equivalence_load(dir,&loaded,42).code&&loaded.measured&&loaded.passed&&loaded.maximum_absolute==eq.maximum_absolute);assert(lab_compute_equivalence_load(dir,&loaded,43).code==LAB_MALFORMED);snprintf(path,sizeof path,"%s/equivalence.bin",dir);f=fopen(path,"rb");assert(f);size_t eqsize=fread(bytes,1,sizeof bytes,f);fclose(f);assert(eqsize==80);for(size_t i=0;i<eqsize;i++){bytes[i]^=1;f=fopen(path,"wb");assert(f&&fwrite(bytes,1,eqsize,f)==eqsize);fclose(f);assert(lab_compute_equivalence_load(dir,&loaded,42).code==LAB_MALFORMED);bytes[i]^=1;}assert(!unlink(path));assert(!lab_compute_equivalence_load(dir,&loaded,42).code&&!loaded.measured);assert(!rmdir(dir));printf("PASS provenance corruption: %zu byte mutations; missing provenance rejected\n",size);}
int main(void){allocations(LAB_COMPUTE_CPU);preconditioner_allocations(LAB_COMPUTE_CPU);
#ifdef LAB_HAS_CUDA
 LabComputeDevice device;if(!lab_compute_device(&device).code){allocations(LAB_COMPUTE_CUDA);preconditioner_allocations(LAB_COMPUTE_CUDA);}
#endif
 double huge[2]={DBL_MAX,DBL_MAX};LabBackendEquivalence evidence;assert(lab_compute_equivalence(huge,huge,2,0,0,&evidence).code==LAB_INVALID&&!evidence.measured);provenance();return 0;}
