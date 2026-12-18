#include "lab/spd.h"
#include "lab/compute.h"
#include "../src/numerics/compute_solve.h"
#include "../src/numerics/sparse_internal.h"
#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
static void apply(void *f,const double *r,double *z){lab_spd_factor_apply(f,r,z);}
static bool cancel(void *p){return ++*(unsigned*)p>2;}
/* 3 Dec 2026: the row-parallel products are bitwise the serial ones, for every thread count, with and without fixed DOFs, and the
   default path (above LAB_SPARSE_PARALLEL_NNZ) takes the parallel driver. A banded matrix of 3 x 10^5 rows and about 2.7 M entries. */
static void row_parallel_products(void){
 size_t n=300000,band=4,nnz=0;size_t *row=malloc((n+1)*sizeof *row);assert(row);
 for(size_t i=0;i<n;i++){row[i]=nnz;nnz+=(i<band?i:band)+1+(n-1-i<band?n-1-i:band);}
 row[n]=nnz;uint32_t *col=malloc(nnz*sizeof *col);double *val=malloc(nnz*sizeof *val),*diag=malloc(n*sizeof *diag),*x=malloc(n*sizeof *x);assert(col&&val&&diag&&x);
 unsigned long long seed=12345;
 for(size_t i=0,q=0;i<n;i++)for(size_t j=i<band?0:i-band;j<=i+band&&j<n;j++,q++){seed=seed*6364136223846793005ULL+1442695040888963407ULL;col[q]=(uint32_t)j;val[q]=j==i?8.0:((double)(seed>>11)/9007199254740992.0-.5)*(1+1e-7*(double)i);if(j==i)diag[i]=val[q];}
 for(size_t i=0;i<n;i++){seed=seed*6364136223846793005ULL+1442695040888963407ULL;x[i]=(double)(seed>>11)/9007199254740992.0*1e3-500;}
 LabSparse a={.n=n,.nnz=nnz,.row=row,.col=col,.value=val,.diagonal=diag};assert(nnz>=LAB_SPARSE_PARALLEL_NNZ);
 unsigned char *fixed=calloc(n,1);assert(fixed);for(size_t i=0;i<n;i+=97)fixed[i]=1;
 double *serial=malloc(n*sizeof *serial),*other=malloc(n*sizeof *other);assert(serial&&other);
 LabSparseRowKernel kernels[]={lab_sparse_multiply_rows,lab_sparse_precise_rows};
 for(unsigned k=0;k<2;k++)for(unsigned f=0;f<2;f++){
  const unsigned char *mask=f?fixed:NULL;
  lab_sparse_rows(kernels[k],&a,x,serial,mask,1);
  for(unsigned t=2;t<=8;t+=3){memset(other,0xff,n*sizeof *other);lab_sparse_rows(kernels[k],&a,x,other,mask,t);assert(!memcmp(serial,other,n*sizeof *other));}
  memset(other,0xff,n*sizeof *other);if(k)lab_sparse_multiply_precise(&a,x,other,mask);else lab_sparse_multiply(&a,x,other,mask);assert(!memcmp(serial,other,n*sizeof *other));
 }
 free(row);free(col);free(val);free(diag);free(x);free(fixed);free(serial);free(other);
}
int main(void){
 row_parallel_products();
 size_t row[]={0,2,5,8,11,14,16};uint32_t col[]={0,1,0,1,2,1,2,3,2,3,4,3,4,5,4,5};double val[]={2,-1,-1,2,-1,-1,2,-1,-1,2,-1,-1,2,-1,-1,2},diag[]={2,2,2,2,2,2};
 LabSparse a={.n=6,.nnz=16,.row=row,.col=col,.value=val,.diagonal=diag};double rhs[6],exact[]={1,2,3,4,5,6},x[6]={0};lab_sparse_multiply(&a,exact,rhs,NULL);
 LabSpdFactor *f=NULL;LabSpdFactorEvidence d;assert(!lab_spd_factor_create(&a,NULL,1e-4,.001,100,&f,&d).code);assert(d.entries&&d.attempts==1&&d.scale_min>0);
 LabPcgControl c={.tolerance=1e-12,.max_iterations=100,.check_interval=2,.stagnation_window=50,.precondition=apply,.precondition_user=f};LabPcgEvidence e;
 assert(!lab_sparse_pcg(&a,NULL,rhs,x,&c,&e).code&&e.outcome==LAB_PCG_CONVERGED&&e.residual<=1e-12);
 for(unsigned i=0;i<6;i++)assert(fabs(x[i]-exact[i])<1e-10);
 /* Same immutable factor, a different RHS, and a nonzero initial guess. */
 for(unsigned i=0;i<6;i++)rhs[i]*=2;
 assert(!lab_sparse_pcg(&a,NULL,rhs,x,&c,&e).code);for(unsigned i=0;i<6;i++)assert(fabs(x[i]-2*exact[i])<1e-10);
 unsigned calls=0;c.cancel=cancel;c.cancel_user=&calls;memset(x,0,sizeof x);assert(lab_sparse_pcg(&a,NULL,rhs,x,&c,&e).code==LAB_CANCELLED);for(unsigned i=0;i<6;i++)assert(x[i]==0);LabComputeDevice device;if(!lab_compute_device(&device).code){LabCompute *compute=NULL;LabComputeSparse *matrix=NULL;assert(!lab_compute_create(LAB_COMPUTE_CUDA,&compute).code);size_t baseline=lab_compute_stats(compute)->allocated_bytes;
 assert(!lab_compute_sparse(compute,a.n,a.nnz,a.row,a.col,a.value,NULL,&matrix).code);assert(!lab_compute_sparse_preconditioner(matrix,apply,f).code);LabComputeSolve gpu;memset(x,0,sizeof x);assert(!lab_compute_pcg(matrix,rhs,x,1e-12,100,NULL,NULL,&gpu).code);for(unsigned i=0;i<6;i++)assert(fabs(x[i]-2*exact[i])<1e-10);
 memset(x,0,sizeof x);calls=0;assert(lab_compute_pcg(matrix,rhs,x,1e-12,100,cancel,&calls,&gpu).code==LAB_COMPUTE_CANCELLED);for(unsigned i=0;i<6;i++)assert(x[i]==0);assert(!lab_compute_pcg(matrix,rhs,x,1e-12,100,NULL,NULL,&gpu).code);assert(!lab_compute_sparse_destroy(matrix).code);assert(lab_compute_stats(compute)->allocated_bytes==baseline);assert(!lab_compute_destroy(compute).code);puts("CUDA hybrid factor repeated RHS/cancellation/recovery/cleanup PASS");}
 lab_spd_factor_destroy(f);f=NULL;
 assert(lab_spd_factor_create(&a,NULL,1e-4,.001,1,&f,&d).code==LAB_LIMIT&&!f);
 diag[2]=-1;assert(lab_spd_factor_create(&a,NULL,1e-4,.001,100,&f,&d).code==LAB_FEM_SINGULAR&&!f);diag[2]=2;
 unsigned char fixed[]={1,0,0,0,0,1};double *blocks=NULL;assert(!lab_sparse_block3(&a,fixed,&blocks).code);a.block_inverse=blocks;c=(LabPcgControl){.tolerance=1e-12,.max_iterations=100};memset(x,0,sizeof x);lab_sparse_multiply(&a,exact,rhs,fixed);assert(!lab_sparse_pcg(&a,fixed,rhs,x,&c,&e).code);assert(x[0]==0&&x[5]==0);for(unsigned i=1;i<5;i++)assert(fabs(x[i]-exact[i])<1e-10);free(blocks);a.block_inverse=NULL;
 LabIcEvidence ic;assert(!lab_sparse_ic0_robust(&a,fixed,&ic).code&&ic.attempts==1);free(a.factor);
 size_t pr[]={0,3,3,3};uint32_t pc[]={0,1,2};double pv[]={1e16,1,-1e16},ones[]={1,1,1},answer[3];LabSparse p={.n=3,.nnz=3,.row=pr,.col=pc,.value=pv};lab_sparse_multiply_precise(&p,ones,answer,NULL);assert(answer[0]==1);
 c=(LabPcgControl){.tolerance=1e-12,.max_iterations=100,.check_interval=1,.stagnation_window=1};for(unsigned i=0;i<6;i++){rhs[i]=1;x[i]=0;}a.factor=NULL;
 assert(lab_sparse_pcg(&a,NULL,rhs,x,&c,&e).code==LAB_FEM_NONCONVERGENCE&&e.outcome==LAB_PCG_STAGNATED&&e.iterations==1);for(unsigned i=0;i<6;i++)assert(x[i]==0);
 LabSpdEvidence bad={0};assert(lab_spd_evidence_valid(&bad));bad.factor.shift=NAN;assert(!lab_spd_evidence_valid(&bad));bad.factor.shift=0;bad.attempt_count=5;assert(!lab_spd_evidence_valid(&bad));
 /* SPD signed cycle has eigenvalues 1 +/- sqrt(.98), yet IC(0) breaks.
    Five bounded shifts fail; the structural strategy must recover with fill. */
 size_t cr[]={0,3,6,9,12};uint32_t cc[]={0,1,3,0,1,2,1,2,3,0,2,3};double cv[]={1,.7,-.7,.7,1,.7,.7,1,.7,-.7,.7,1},cd[]={1,1,1,1},cb[]={1,2,3,4},cx[4]={0};
 LabSparse cycle={.n=4,.nnz=12,.row=cr,.col=cc,.value=cv,.diagonal=cd};LabSparseExecution execution;
 assert(!lab_sparse_execution_init(&execution,&cycle,NULL,LAB_COMPUTE_CPU).code);
 assert(!lab_sparse_execution_strategy(&execution,LAB_SPD_IC0).code);
 assert(execution.evidence.ic_attempts==5&&execution.evidence.ic_shift==.1&&execution.evidence.fallbacks==1&&execution.evidence.selected==LAB_SPD_ROBUST_IC);
 unsigned iterations;double residual;assert(!lab_sparse_execution_solve(&execution,cb,cx,1e-10,100,&iterations,&residual).code&&residual<=1e-10);
 assert(lab_spd_evidence_valid(&execution.evidence));lab_sparse_execution_free(&execution);free(cycle.factor);
 puts("SPD: scaled bounded factor, repeated RHS, true residual, cancellation publication, block constraints, bounds, row-parallel products bitwise PASS");return 0;
}
