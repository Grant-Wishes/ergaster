#include "lab/linear.h"
#include "internal.h"
#include <stdlib.h>
#include <math.h>
#include <string.h>
#include <time.h>
#include "lab/platform.h"
struct LabLinearSolver { size_t n;double *lu,*b,*scale;LabLinearDiagnostics diagnostics; };
LabResult lab_linear_create(size_t n,LabLinearSolver **out){
    if(!out||!n||n>2048)return lab_result(LAB_INVALID,0,"dense LU dimension must be 1..2048");
    *out=NULL;LabLinearSolver *s=calloc(1,sizeof *s);if(!s)return lab_result(LAB_OOM,0,"linear solver allocation failed");
    s->n=n;s->lu=calloc(n*n,sizeof(double));s->b=calloc(n,sizeof(double));s->scale=calloc(n,sizeof(double));
    if(!s->lu||!s->b||!s->scale){lab_linear_destroy(s);return lab_result(LAB_OOM,0,"dense LU workspace allocation failed");}
    *out=s;return lab_result(LAB_OK,0,"dense LU ready");
}
void lab_linear_destroy(LabLinearSolver *s){if(s){free(s->lu);free(s->b);free(s->scale);free(s);}}
LabResult lab_linear_solve(LabLinearSolver *s,const double *a,const double *rhs,double *x){
    if(!s||!a||!rhs||!x)return lab_result(LAB_INVALID,0,"invalid linear solve arguments");
    double start=lab_monotonic_seconds();
    size_t n=s->n;double *m=s->lu,*b=s->b;memcpy(m,a,n*n*sizeof *m);memcpy(b,rhs,n*sizeof *b);
    s->diagnostics=(LabLinearDiagnostics){.dimension=n,.minimum_pivot=INFINITY};
    for(size_t i=0;i<n;i++){
        s->scale[i]=0;if(!isfinite(b[i]))return lab_result(LAB_EVALUATION,0,"nonfinite linear RHS");
        for(size_t j=0;j<n;j++){if(!isfinite(m[i*n+j]))return lab_result(LAB_EVALUATION,0,"nonfinite matrix entry");s->scale[i]=fmax(s->scale[i],fabs(m[i*n+j]));}
        if(s->scale[i]==0)return lab_result(LAB_EVALUATION,(LabId)i,"singular matrix: unconstrained row / floating circuit");
    }
    for(size_t k=0;k<n;k++){
        size_t p=k;double best=0;
        for(size_t i=k;i<n;i++){double q=fabs(m[i*n+k])/s->scale[i];if(q>best){best=q;p=i;}}
        if(best<1e-14)return lab_result(LAB_EVALUATION,(LabId)k,"singular or ill-conditioned MNA matrix (floating net/source loop)");
        if(p!=k){for(size_t j=k;j<n;j++){double v=m[k*n+j];m[k*n+j]=m[p*n+j];m[p*n+j]=v;}double v=b[k];b[k]=b[p];b[p]=v;v=s->scale[k];s->scale[k]=s->scale[p];s->scale[p]=v;}
        double pivot=m[k*n+k];s->diagnostics.minimum_pivot=fmin(s->diagnostics.minimum_pivot,fabs(pivot));s->diagnostics.rank=k+1;
        for(size_t i=k+1;i<n;i++){
            double factor=m[i*n+k]/pivot;m[i*n+k]=0;
            if(factor==0)continue;
            for(size_t j=k+1;j<n;j++)m[i*n+j]-=factor*m[k*n+j];
            b[i]-=factor*b[k];
        }
    }
    /* Back substitution into private memory: caller output unchanged on failure. */
    for(size_t i=n;i-->0;){double v=b[i];for(size_t j=i+1;j<n;j++)v-=m[i*n+j]*b[j];b[i]=v/m[i*n+i];if(!isfinite(b[i]))return lab_result(LAB_EVALUATION,(LabId)i,"nonfinite LU solution");}
    memcpy(x,b,n*sizeof *x);double end=lab_monotonic_seconds();s->diagnostics.seconds=end-start;
    return lab_result(LAB_OK,0,"dense pivoted LU converged");
}
const LabLinearDiagnostics *lab_linear_diagnostics(const LabLinearSolver *s){return s?&s->diagnostics:NULL;}
size_t lab_linear_bytes(const LabLinearSolver *s){return s?sizeof *s+(s->n*s->n+2*s->n)*sizeof(double):0;}
