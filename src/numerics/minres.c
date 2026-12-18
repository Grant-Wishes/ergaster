#include "lab/general_solver.h"
#include "lab/platform.h"
#include "sparse_internal.h"
#include "internal.h"
#include <math.h>
#include <stdlib.h>
#include <string.h>

static double dot(const double *a,const double *b,size_t n){double s=0,c=0;for(size_t i=0;i<n;i++){double term=a[i]*b[i]-c,next=s+term;c=(next-s)-term;s=next;}return s;}
static double norm(const double *a,size_t n){return sqrt(fmax(0,dot(a,a,n)));}
static double transpose(const LabSparse *a,size_t row,size_t col){size_t lo=a->row[row],hi=a->row[row+1];while(lo<hi){size_t mid=lo+(hi-lo)/2;if(a->col[mid]<col)lo=mid+1;else hi=mid;}return lo<a->row[row+1]&&a->col[lo]==col?a->value[lo]:NAN;}
LabResult lab_sparse_minres_controlled(const LabSparse *a,const double *rhs,double *solution,double tolerance,unsigned max_iterations,bool (*cancel)(void *),void *user,LabGeneralDiagnostics *diagnostics){
    if(!a||!rhs||!solution||!diagnostics||!a->row||!a->col||!a->value||!a->diagonal||!a->n||a->n>450000||a->nnz>24000000||!isfinite(tolerance)||tolerance<=0||tolerance>=1||!max_iterations||max_iterations>100000)return lab_result(LAB_INVALID,0,"invalid MINRES dimensions/settings");
    size_t n=a->n;if(a->row[0]||a->row[n]!=a->nnz)return lab_result(LAB_INVALID,0,"invalid MINRES CSR bounds");
    for(size_t i=0;i<n;i++){
        if(a->row[i]>a->row[i+1]||a->row[i+1]>a->nnz||!isfinite(rhs[i])||!isfinite(solution[i])||!isfinite(a->diagonal[i]))return lab_result(LAB_INVALID,0,"invalid MINRES row/input");
        for(size_t k=a->row[i];k<a->row[i+1];k++)if(a->col[k]>=n||!isfinite(a->value[k])||(k>a->row[i]&&a->col[k]<=a->col[k-1]))return lab_result(LAB_INVALID,0,"invalid MINRES sparse column/value");
    }
    double matrix_scale=0;for(size_t k=0;k<a->nnz;k++)matrix_scale=fmax(matrix_scale,fabs(a->value[k]));
    for(size_t i=0;i<n;i++)for(size_t k=a->row[i];k<a->row[i+1];k++){
        double other=transpose(a,a->col[k],i);if(!isfinite(other)||fabs(a->value[k]-other)>1e-12*fmax(1,matrix_scale))return lab_result(LAB_INVALID,0,"MINRES requires a symmetric tangent");
    }
    LabGeneralDiagnostics d={0};double started=lab_monotonic_seconds();double *memory=calloc(n*10,sizeof(double));if(!memory)return lab_result(LAB_OOM,0,"MINRES workspace");
    double *x=memory,*r1=x+n,*r2=r1+n,*y=r2+n,*v=y+n,*w=v+n,*w1=w+n,*w2=w1+n,*product=w2+n,*next=product+n;
    memcpy(x,solution,n*sizeof(double));lab_sparse_multiply_precise(a,x,product,NULL);for(size_t i=0;i<n;i++)r1[i]=r2[i]=rhs[i]-product[i];
    double scale=fmax(norm(rhs,n),1e-20),residual=norm(r1,n)/scale;
    lab_sparse_precondition(a,NULL,r1,y);double beta_squared=dot(r1,y,n),beta=sqrt(fmax(0,beta_squared));
    double old_beta=0,dbar=0,epsilon=0,phibar=beta,cosine=-1,sine=0;
    LabResult status=lab_result(LAB_FEM_NONCONVERGENCE,0,"MINRES failed true residual or reached iteration limit");
    if(!isfinite(beta_squared)||beta_squared<0){status=lab_result(LAB_EVALUATION,0,"MINRES preconditioner is not positive definite");goto done;}
    if(residual<=tolerance){status=lab_result(LAB_OK,0,"MINRES initial residual converged");goto done;}
    /* Preconditioned Lanczos and successive Givens rotations of its tridiagonal
       projection (Paige/Saunders). Only the actual unscaled residual may accept. */
    unsigned cycle=0;double cycle_beta=beta;
    for(unsigned it=0;it<max_iterations;it++){
        if(cancel&&cancel(user)){status=lab_result(LAB_CANCELLED,0,"MINRES cancelled; solution unchanged");break;}
        if(!isfinite(beta)||beta<=1e-300)break;
        for(size_t i=0;i<n;i++)v[i]=y[i]/beta;
        lab_sparse_multiply_precise(a,v,product,NULL);
        if(cycle)for(size_t i=0;i<n;i++)product[i]-=beta/old_beta*r1[i];
        double alpha=dot(v,product,n);
        for(size_t i=0;i<n;i++)next[i]=product[i]-alpha/beta*r2[i];
        memcpy(r1,r2,n*sizeof(double));memcpy(r2,next,n*sizeof(double));
        lab_sparse_precondition(a,NULL,r2,y);old_beta=beta;beta_squared=dot(r2,y,n);
        if(!isfinite(beta_squared)||beta_squared<0)break;
        beta=sqrt(beta_squared);double old_epsilon=epsilon,delta=cosine*dbar+sine*alpha,gbar=sine*dbar-cosine*alpha;
        epsilon=sine*beta;dbar=-cosine*beta;
        double gamma=hypot(gbar,beta);if(!isfinite(gamma)||gamma<1e-300)break;
        cosine=gbar/gamma;sine=beta/gamma;double phi=cosine*phibar;phibar*=sine;
        for(size_t i=0;i<n;i++){double previous=w2[i];w2[i]=w[i];w1[i]=previous;w[i]=(v[i]-old_epsilon*w1[i]-delta*w2[i])/gamma;x[i]+=phi*w[i];}
        d.iterations=it+1;
        if((it+1)%10==0||fabs(phibar)<tolerance*cycle_beta||beta<1e-300){
            lab_sparse_multiply_precise(a,x,product,NULL);for(size_t i=0;i<n;i++)next[i]=rhs[i]-product[i];residual=norm(next,n)/scale;
            if(isfinite(residual)&&residual<=tolerance){status=lab_result(LAB_OK,0,"MINRES true residual converged");break;}
            if(cycle>=500||fabs(phibar)<tolerance*cycle_beta){
                memcpy(r1,next,n*sizeof(double));memcpy(r2,next,n*sizeof(double));
                lab_sparse_precondition(a,NULL,r1,y);beta_squared=dot(r1,y,n);
                if(!isfinite(beta_squared)||beta_squared<=0)break;
                beta=sqrt(beta_squared);old_beta=dbar=epsilon=0;phibar=beta;cycle_beta=beta;cosine=-1;sine=0;
                memset(w,0,3*n*sizeof(double));cycle=0;d.restarts++;continue;
            }
        }
        cycle++;
    }
 done:
    lab_sparse_multiply_precise(a,x,product,NULL);for(size_t i=0;i<n;i++)next[i]=rhs[i]-product[i];d.residual=norm(next,n)/scale;
    if(!status.code&&(!isfinite(d.residual)||d.residual>tolerance))status=lab_result(LAB_FEM_NONCONVERGENCE,0,"MINRES true residual failed");
    if(!status.code)memcpy(solution,x,n*sizeof(double));
    d.seconds=lab_monotonic_seconds()-started;d.bytes=n*10*sizeof(double);*diagnostics=d;free(memory);return status;
}

LabResult lab_sparse_minres(const LabSparse *a,const double *rhs,double *solution,double tolerance,unsigned max_iterations,LabGeneralDiagnostics *diagnostics){return lab_sparse_minres_controlled(a,rhs,solution,tolerance,max_iterations,NULL,NULL,diagnostics);}
