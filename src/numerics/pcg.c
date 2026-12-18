#include "lab/sparse.h"
#include "sparse_internal.h"
#include "internal.h"
#include <math.h>
#include <stdlib.h>
#include <string.h>

void lab_sparse_precise_rows(const LabSparse *a,const double *x,double *y,const unsigned char *fixed,size_t begin,size_t end){
 for(size_t i=begin;i<end;i++){
  double sum=0,tail=0;
  if(!fixed||!fixed[i])for(size_t q=a->row[i];q<a->row[i+1];q++)if(!fixed||!fixed[a->col[q]]){
   double v=a->value[q]*x[a->col[q]],error=fma(a->value[q],x[a->col[q]],-v),next=sum+v;
   tail+=(fabs(sum)>=fabs(v)?(sum-next)+v:(v-next)+sum)+error;sum=next;
  }
  y[i]=sum+tail;
 }
}
void lab_sparse_multiply_precise(const LabSparse *a,const double *x,double *y,const unsigned char *fixed){lab_sparse_rows(lab_sparse_precise_rows,a,x,y,fixed,0);}
static double dot(size_t n,const double *x,const double *y){double sum=0,tail=0;for(size_t i=0;i<n;i++){double v=x[i]*y[i]-tail,next=sum+v;tail=(next-sum)-v;sum=next;}return sum;}
static bool precondition(const LabSparse *a,const unsigned char *fixed,const LabPcgControl *c,const double *r,double *z){
 if(c->precondition)c->precondition(c->precondition_user,r,z);else lab_sparse_precondition(a,fixed,r,z);
 for(size_t i=0;i<a->n;i++){if(fixed&&fixed[i])z[i]=0;if(!isfinite(z[i]))return false;}return true;
}
LabResult lab_sparse_pcg(const LabSparse *a,const unsigned char *fixed,const double *rhs,double *x,const LabPcgControl *c,LabPcgEvidence *e){
 if(!e)return lab_result(LAB_INVALID,0,"PCG evidence required");
 *e=(LabPcgEvidence){.residual=INFINITY,.best_residual=INFINITY,.outcome=LAB_PCG_NUMERICAL_INVALID};
 if(!a||!a->n||a->n>SIZE_MAX/(6*sizeof(double))||!c||!rhs||!x||!isfinite(c->tolerance)||c->tolerance<=0||c->tolerance>=1||!c->max_iterations)return lab_result(LAB_INVALID,0,"invalid PCG settings");
 size_t n=a->n;double *buffer=calloc(n*6,sizeof(double));if(!buffer)return lab_result(LAB_OOM,0,"PCG workspace");
 double *r=buffer,*z=r+n,*p=z+n,*ap=p+n,*candidate=ap+n,*truth=candidate+n;memcpy(candidate,x,n*sizeof(double));
 LabResult status=lab_result(LAB_FEM_NONCONVERGENCE,0,"NUMERICAL_INVALID: nonfinite PCG state");double norm=0,rz=0;unsigned progress=0;
 for(size_t i=0;i<n;i++){
  if(!isfinite(rhs[i])||!isfinite(x[i]))goto done;
  if(!fixed||!fixed[i]){if(!isfinite(a->diagonal[i])||a->diagonal[i]<=0){status=lab_result(LAB_FEM_SINGULAR,0,"nonpositive diagonal; invalid SPD system");goto done;}norm+=rhs[i]*rhs[i];}
 }
 norm=fmax(sqrt(norm),1e-20);if(!isfinite(norm))goto done;
 lab_sparse_multiply_precise(a,candidate,ap,fixed);
 for(size_t i=0;i<n;i++)r[i]=fixed&&fixed[i]?0:rhs[i]-ap[i];
 e->initial_residual=sqrt(dot(n,r,r))/norm;
 if(!precondition(a,fixed,c,r,z))goto breakdown;
 memcpy(p,z,n*sizeof(double));rz=dot(n,r,z);
 for(unsigned it=0;it<=c->max_iterations;it++){
  e->iterations=it;
  if(c->cancel&&c->cancel(c->cancel_user)){e->outcome=LAB_PCG_CANCELLED;status=lab_result(LAB_CANCELLED,0,"PCG cancelled between iterations");goto done;}
  double recursive=sqrt(dot(n,r,r))/norm;
  if(!isfinite(recursive))goto done;
  bool check=it==0||it==c->max_iterations||recursive<=c->tolerance||(c->check_interval&&it%c->check_interval==0);
  if(check){
   lab_sparse_multiply_precise(a,candidate,ap,fixed);e->true_residual_checks++;
   double difference=0;for(size_t i=0;i<n;i++){truth[i]=fixed&&fixed[i]?0:rhs[i]-ap[i];double d=truth[i]-r[i];difference+=d*d;}
   e->residual=sqrt(dot(n,truth,truth))/norm;if(!isfinite(e->residual))goto done;
   if(e->residual<e->best_residual*.95){e->best_residual=e->residual;progress=it;}
   if(e->residual<=c->tolerance){memcpy(x,candidate,n*sizeof(double));e->outcome=LAB_PCG_CONVERGED;status=lab_result(LAB_OK,0,"PCG physical true residual converged");goto done;}
   if(c->stagnation_window&&it-progress>=c->stagnation_window){e->outcome=LAB_PCG_STAGNATED;status=lab_result(LAB_FEM_NONCONVERGENCE,0,"STAGNATED: physical residual made no sustained progress");goto done;}
   if(e->residual>fmax(e->initial_residual,1)*1e12){e->outcome=LAB_PCG_DIVERGED;status=lab_result(LAB_FEM_NONCONVERGENCE,0,"DIVERGED: physical residual growth");goto done;}
   if(recursive<=c->tolerance||sqrt(difference)>.1*e->residual*norm){
    memcpy(r,truth,n*sizeof(double));if(!precondition(a,fixed,c,r,z))goto breakdown;
    memcpy(p,z,n*sizeof(double));rz=dot(n,r,z);e->residual_replacements++;
   }
  }
  if(it==c->max_iterations){e->outcome=LAB_PCG_MAX_ITERATIONS;status=lab_result(LAB_FEM_NONCONVERGENCE,0,"MAX_ITERATIONS: PCG physical residual above tolerance");goto done;}
  lab_sparse_multiply(a,p,ap,fixed);double pap=dot(n,p,ap);
  if(!isfinite(pap)||pap<=0){status=lab_result(LAB_FEM_SINGULAR,0,"nonpositive PCG curvature; operator is not SPD");goto done;}
  if(!isfinite(rz)||rz<=0)goto breakdown;
  double alpha=rz/pap;for(size_t i=0;i<n;i++){candidate[i]+=alpha*p[i];r[i]-=alpha*ap[i];}
  if(!precondition(a,fixed,c,r,z))goto breakdown;
  double next=dot(n,r,z);if(!isfinite(next)||next<0)goto breakdown;
  double beta=next/rz;for(size_t i=0;i<n;i++)p[i]=z[i]+beta*p[i];rz=next;
 }
 goto done;
 breakdown:e->outcome=LAB_PCG_PRECONDITIONER_BREAKDOWN;status=lab_result(LAB_FEM_NONCONVERGENCE,0,"PRECONDITIONER_BREAKDOWN: invalid preconditioned residual");
 done:free(buffer);return status;
}
LabResult lab_sparse_cg(const LabSparse *a,const unsigned char *fixed,const double *rhs,double *x,double tolerance,unsigned max_iterations,unsigned *iterations,double *residual){
 LabPcgControl c={.tolerance=tolerance,.max_iterations=max_iterations,.check_interval=2048,.stagnation_window=8192};LabPcgEvidence e;
 LabResult r=lab_sparse_pcg(a,fixed,rhs,x,&c,&e);*iterations=e.iterations;*residual=e.residual;return r;
}
