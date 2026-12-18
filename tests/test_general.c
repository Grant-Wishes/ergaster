#include "lab/general_solver.h"
#include "lab/linear.h"
#include <assert.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>
#include <stdio.h>
static void compare_dense(void){
 size_t row[]={0,2,5,7,9},col0[]={0,3,0,1,2,1,2,0,3};uint32_t col[9];for(unsigned i=0;i<9;i++)col[i]=(uint32_t)col0[i];double value[]={2,1,-1,3,1,-2,4,1,0};LabSparse a={.n=4,.nnz=9,.row=row,.col=col,.value=value};double dense[16]={0},exact[]={1,-2,3,4},rhs[4],x[4]={99,99,99,99},ref[4];lab_sparse_multiply(&a,exact,rhs,NULL);for(size_t i=0;i<4;i++)for(size_t k=row[i];k<row[i+1];k++)dense[4*i+col[k]]=value[k];LabLinearSolver *lu;assert(!lab_linear_create(4,&lu).code);assert(!lab_linear_solve(lu,dense,rhs,ref).code);LabGeneralDiagnostics d;LabResult r=lab_sparse_gmres(&a,rhs,x,1e-12,8,100,&d);if(r.code)fprintf(stderr,"%s\n",r.message);assert(!r.code&&d.ilu_used);for(unsigned i=0;i<4;i++)assert(fabs(x[i]-ref[i])<1e-10);printf("nonsymmetric indefinite MNA: GMRES %u iterations, true residual %.6g\n",d.iterations,d.residual);
 value[8]=NAN;x[0]=42;assert(lab_sparse_gmres(&a,rhs,x,1e-9,8,100,&d).code&&x[0]==42);value[8]=0;row[1]=100;assert(lab_sparse_gmres(&a,rhs,x,1e-9,8,100,&d).code);lab_linear_destroy(lu);
}
static void large(void){size_t n=4000;LabSparse a={.n=n,.nnz=3*n-2};a.row=calloc(n+1,sizeof(size_t));a.col=malloc(a.nnz*sizeof(uint32_t));a.value=malloc(a.nnz*sizeof(double));double *b=malloc(n*sizeof(double)),*x=calloc(n,sizeof(double));assert(a.row&&a.col&&a.value&&b&&x);size_t k=0;for(size_t i=0;i<n;i++){a.row[i]=k;if(i){a.col[k]=(uint32_t)i-1;a.value[k++]=-2;}a.col[k]=(uint32_t)i;a.value[k++]=4;if(i+1<n){a.col[k]=(uint32_t)i+1;a.value[k++]=-1;}b[i]=4-(i?2:0)-(i+1<n?1:0);}a.row[n]=k;LabGeneralDiagnostics d;assert(!lab_sparse_gmres(&a,b,x,1e-11,32,200,&d).code);double worst=0;for(size_t i=0;i<n;i++)worst=fmax(worst,fabs(x[i]-1));assert(worst<1e-10);printf("4000 unknown nonsymmetric sparse: %.6g s / %u iterations / %zu bytes / max error %.6g\n",d.seconds,d.iterations,d.bytes,worst);free(b);free(x);lab_sparse_free(&a);}
static void symmetric_indefinite(void){
 size_t rows[]={0,2,5,8,10};uint32_t columns[]={0,1,0,1,2,1,2,3,2,3};double entries[]={-2,1,1,3,.5,.5,-4,1,1,2},diagonal[]={-2,3,-4,2},exact[]={1,-2,3,-4},rhs[4],x[4]={0};
 LabSparse a={.n=4,.nnz=10,.row=rows,.col=columns,.value=entries,.diagonal=diagonal};lab_sparse_multiply(&a,exact,rhs,NULL);LabGeneralDiagnostics d;
 LabResult status=lab_sparse_minres(&a,rhs,x,1e-12,100,&d);if(status.code)fprintf(stderr,"%s\n",status.message);assert(!status.code);for(unsigned i=0;i<4;i++)assert(fabs(x[i]-exact[i])<1e-11);
 double saved[4];memcpy(saved,x,sizeof x);entries[2]=2;assert(lab_sparse_minres(&a,rhs,x,1e-12,100,&d).code==LAB_INVALID);assert(!memcmp(saved,x,sizeof x));entries[2]=1;
 printf("symmetric indefinite MINRES: %u iterations, residual %.9g\n",d.iterations,d.residual);
}
int main(void){symmetric_indefinite();compare_dense();large();puts("general sparse solver PASS");}
