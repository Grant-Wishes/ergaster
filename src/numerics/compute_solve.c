#include "../numerics/compute_solve.h"
#include "lab/sparse.h"
#include "sparse_internal.h"
#include "internal.h"
#include <string.h>
#include <stdlib.h>
#include <math.h>
/* Factor fill budget: 256 entries per DOF, at most 40 million (about 480 MB). Phase 19 measured the old 8 million
   cap as a performance cliff: a 125k-DOF shell needs 9.8 million entries and, capped, silently fell back to block
   Jacobi (static 17.5 s -> 5.7 s and buckling >600 s -> 146 s once the robust factor fits).
   Phase 25B: the same cliff at 40 million. The 330k-DOF Box F3 shell (AutoDesign case A) outgrew it, stagnated for 8192
   block-Jacobi iterations (about 25 min) and only then converged with the coarse retry factor. A structural caller now
   passes the entries its memory budget leaves (run->factor_limit); 40 million stays the floor, 256 per DOF the ceiling. */
static size_t lab_spd_fill_limit(const LabSparseExecution *run){size_t n=run->matrix->n,cap=run->factor_limit>40000000?run->factor_limit:40000000;return n>cap/256?cap:n*256;}
LabResult lab_compute_result(LabComputeStatus s){
 LabCode code=LAB_OK;switch(s.code){case LAB_COMPUTE_OK:break;case LAB_COMPUTE_UNAVAILABLE:code=LAB_COMPUTE_BACKEND_UNAVAILABLE;break;case LAB_COMPUTE_INVALID:code=LAB_INVALID;break;case LAB_COMPUTE_ALLOCATION_FAILED:code=LAB_GPU_ALLOCATION_FAILED;break;case LAB_COMPUTE_KERNEL_FAILED:code=LAB_GPU_KERNEL_FAILED;break;case LAB_COMPUTE_UNSUPPORTED:code=LAB_GPU_UNSUPPORTED_OPERATION;break;case LAB_COMPUTE_NONCONVERGENCE:code=LAB_FEM_NONCONVERGENCE;break;case LAB_COMPUTE_SINGULAR:code=LAB_FEM_SINGULAR;break;case LAB_COMPUTE_CANCELLED:code=LAB_CANCELLED;break;}
 return lab_result(code,0,s.message);
}
LabResult lab_sparse_execution_init(LabSparseExecution *run,LabSparse *a,const unsigned char *fixed,LabComputeBackend backend){
 memset(run,0,sizeof *run);run->matrix=a;run->fixed=fixed;run->stats=(LabComputeStats){.backend=LAB_COMPUTE_CPU,.version=LAB_COMPUTE_VERSION,.precision_bits=64};
 if((unsigned)backend>LAB_COMPUTE_AUTO)return lab_result(LAB_INVALID,0,"invalid backend");
 if(backend!=LAB_COMPUTE_CUDA)return lab_result(LAB_OK,0,"CPU reference execution");
 LabComputeStatus r=lab_compute_create(backend,&run->context);if(r.code)return lab_compute_result(r);
 r=lab_compute_sparse(run->context,a->n,a->nnz,a->row,a->col,a->value,fixed,&run->device_matrix);if(r.code){lab_sparse_execution_free(run);return lab_compute_result(r);}run->stats=*lab_compute_stats(run->context);return lab_result(LAB_OK,0,"CUDA FP64 Jacobi PCG; CPU model assembly");
}
static void ic_apply(void *user,const double *r,double *z){LabSparseExecution *run=user;lab_sparse_precondition(run->matrix,run->fixed,r,z);}
static void factor_apply(void *user,const double *r,double *z){lab_spd_factor_apply(user,r,z);}
/* Phase 25B. AUTO tries the direct Cholesky first when its caller allows it (direct_bytes) and its exact estimate fits
   those bytes and DIRECT_FLOP_LIMIT multiply-adds. A refusal, or a singular pivot, leaves the iterative strategies
   exactly as before; a cancellation is returned. The limit was 2e12 (about 35 s on the GB10) until 30 Nov 2026. The
   thin-walled T10 boxes of AutoDesign defeat incomplete-factor PCG: Box B at F3 (1.28 M DOFs) did not finish in 30 min
   on the CPU nor on the GPU, while its direct factor (2.4e13) took 389 s at 62 GFLOPS. 5e13 is about 14 minutes. */
#define DIRECT_FLOP_LIMIT 5e13
static LabResult try_direct(LabSparseExecution *run){
 LabCholeskyEvidence ce;LabResult r=lab_cholesky_create(run->matrix,run->fixed,run->direct_bytes,DIRECT_FLOP_LIMIT,0,&run->direct,&ce);
 if(r.code)return r;
 LabSpdFactorEvidence *f=&run->evidence.factor;double dmin=f->diagonal_min,dmax=f->diagonal_max;
 *f=(LabSpdFactorEvidence){.attempts=1,.entries=ce.factor_entries,.breakdown_row=SIZE_MAX,.diagonal_min=dmin,.diagonal_max=dmax,
  .scale_min=dmax>0?1/sqrt(dmax):0,.scale_max=dmin>0?1/sqrt(dmin):0,.pivot_min=ce.pivot_min,.pivot_max=ce.pivot_max,
  .setup_seconds=ce.ordering_seconds+ce.symbolic_seconds+ce.factor_seconds};
 run->evidence.scaled=run->evidence.reordered=true;
 if(run->context){r=lab_compute_result(lab_compute_sparse_preconditioner(run->device_matrix,lab_cholesky_apply,run->direct));if(r.code){lab_cholesky_destroy(run->direct);run->direct=NULL;return r;}}
 return lab_result(LAB_OK,0,"direct Cholesky ready");
}
static void blocks_apply(void *user,const double *r,double *z){LabSparseExecution *run=user;for(size_t base=0;base<run->matrix->n;base+=3)for(unsigned i=0;i<3;i++){double v=0;for(unsigned j=0;j<3;j++)v+=run->blocks[base*3+i*3+j]*r[base+j];z[base+i]=v;}}
LabResult lab_sparse_execution_strategy(LabSparseExecution *run,unsigned policy){
 if(policy>LAB_SPD_AUTO||run->factor||run->blocks||run->direct)return lab_result(LAB_INVALID,0,"invalid/repeated SPD strategy setup");
 run->evidence.factor.diagonal_min=INFINITY;
 for(size_t i=0;i<run->matrix->n;i++)if(!run->fixed||!run->fixed[i]){double d=run->matrix->diagonal[i];if(!isfinite(d)||d<=0)return lab_result(LAB_FEM_SINGULAR,0,"nonpositive structural diagonal; numerical fallback forbidden");run->evidence.factor.diagonal_min=fmin(run->evidence.factor.diagonal_min,d);run->evidence.factor.diagonal_max=fmax(run->evidence.factor.diagonal_max,d);}
 if(!isfinite(run->evidence.factor.diagonal_min))run->evidence.factor.diagonal_min=0;
 run->evidence.requested=policy;unsigned selected=policy==LAB_SPD_AUTO?(run->matrix->n>=1000?LAB_SPD_ROBUST_IC:LAB_SPD_BLOCK_JACOBI):policy;
 /* An execution with a CUDA context was asked for the device: it keeps the device PCG and its incomplete factor. */
 if(policy==LAB_SPD_AUTO&&run->matrix->n>=1000&&run->direct_bytes>0&&!run->context){
  LabResult r=try_direct(run);
  if(!r.code){run->evidence.selected=LAB_SPD_DIRECT;return lab_result(LAB_OK,0,"SPD strategy ready (direct)");}
  if(r.code==LAB_CANCELLED)return r;
 }
 if(selected==LAB_SPD_IC0){
  LabIcEvidence ic={0};LabResult r=lab_sparse_ic0_robust(run->matrix,run->fixed,&ic);run->evidence.ic_attempts=ic.attempts;run->evidence.ic_shift=ic.shift;
  if(r.code){if(r.code!=LAB_FEM_SINGULAR)return r;selected=LAB_SPD_ROBUST_IC;run->evidence.fallbacks++;}
  else{run->evidence.factor.attempts=ic.attempts;run->evidence.factor.shift=ic.shift;run->evidence.factor.pivot_min=ic.minimum_pivot;run->evidence.factor.pivot_max=ic.maximum_pivot;run->evidence.factor.breakdown_row=ic.breakdown_row;
   if(run->context){r=lab_compute_result(lab_compute_sparse_preconditioner(run->device_matrix,ic_apply,run));if(r.code)return r;}}
 }
 if(selected==LAB_SPD_ROBUST_IC){
  size_t limit=lab_spd_fill_limit(run);
  LabResult r=lab_spd_factor_create(run->matrix,run->fixed,1e-4,.001,limit,&run->factor,&run->evidence.factor);
  /* Fix 1 (Phase 25B): a factor that outgrows its storage is first retried coarser, with the drop and shift of the
     nonconvergence retry below, instead of falling to block Jacobi: on Box F3 that detour cost 8192 stagnating
     iterations before the very same coarse factor converged. */
  if(r.code==LAB_LIMIT){run->evidence.fallbacks++;r=lab_spd_factor_create(run->matrix,run->fixed,1e-3,.01,limit,&run->factor,&run->evidence.factor);}
  if(r.code){if(r.code!=LAB_LIMIT&&r.code!=LAB_FEM_SINGULAR)return r;run->evidence.fallbacks++;selected=LAB_SPD_BLOCK_JACOBI;}
  else{run->evidence.scaled=true;run->evidence.reordered=true;if(run->context){r=lab_compute_result(lab_compute_sparse_preconditioner(run->device_matrix,factor_apply,run->factor));if(r.code)return r;}}
 }
 if(selected==LAB_SPD_BLOCK_JACOBI){
  LabResult r=run->context?lab_compute_result(lab_compute_sparse_block3(run->device_matrix)):lab_sparse_block3(run->matrix,run->fixed,&run->blocks);if(r.code)return r;
 }
 run->evidence.selected=selected;return lab_result(LAB_OK,0,"SPD strategy ready");
}
void lab_sparse_execution_free(LabSparseExecution *run){lab_cholesky_destroy(run->direct);run->direct=NULL;lab_compute_sparse_destroy(run->device_matrix);lab_compute_destroy(run->context);run->device_matrix=NULL;run->context=NULL;lab_spd_factor_destroy(run->factor);run->factor=NULL;free(run->blocks);run->blocks=NULL;}
/* The direct factor on the CPU: x += A^-1 (b - A x) with the physical true residual (compensated product) of PCG as the
   test, until it meets the tolerance or stops halving; at most 8 corrections. No step length is computed, so the solution
   is linear in b up to rounding (PCG with an exact preconditioner would scale it by a rounded alpha). A residual that
   still misses the tolerance is a NONCONVERGENCE, and the caller's retry replaces the direct factor by an incomplete one. */
static LabResult direct_solve(LabSparseExecution *run,const double *rhs,double *x,double tolerance,unsigned max_iterations,LabPcgEvidence *e){
 size_t n=run->matrix->n;const unsigned char *fixed=run->fixed;*e=(LabPcgEvidence){.residual=INFINITY,.best_residual=INFINITY,.outcome=LAB_PCG_NUMERICAL_INVALID};
 double norm=0;for(size_t i=0;i<n;i++){if(!isfinite(rhs[i])||!isfinite(x[i]))return lab_result(LAB_FEM_NONCONVERGENCE,0,"NUMERICAL_INVALID: nonfinite direct solve input");if(!fixed||!fixed[i])norm+=rhs[i]*rhs[i];}
 norm=fmax(sqrt(norm),1e-20);
 double *buffer=malloc(3*n*sizeof *buffer);if(!buffer)return lab_result(LAB_OOM,0,"direct solve workspace");double *ax=buffer,*r=ax+n,*z=r+n;
 unsigned limit=max_iterations<8?max_iterations:8;LabResult status=lab_result(LAB_FEM_NONCONVERGENCE,0,"MAX_ITERATIONS: direct solve residual above tolerance");e->outcome=LAB_PCG_MAX_ITERATIONS;
 for(unsigned it=0;;it++){
  if(run->cancel&&run->cancel(run->cancel_user)){e->outcome=LAB_PCG_CANCELLED;status=lab_result(LAB_CANCELLED,0,"direct solve cancelled");break;}
  lab_sparse_multiply_precise(run->matrix,x,ax,fixed);e->true_residual_checks++;
  double sum=0;for(size_t i=0;i<n;i++){r[i]=fixed&&fixed[i]?0:rhs[i]-ax[i];sum+=r[i]*r[i];}
  double res=sqrt(sum)/norm;if(!isfinite(res)){e->outcome=LAB_PCG_NUMERICAL_INVALID;status=lab_result(LAB_FEM_NONCONVERGENCE,0,"NUMERICAL_INVALID: nonfinite direct solve residual");break;}
  if(it==0)e->initial_residual=res;
  bool improving=res<.5*e->best_residual;e->residual=res;if(res<e->best_residual)e->best_residual=res;e->iterations=it;
  if(it>0&&res<=tolerance){e->outcome=LAB_PCG_CONVERGED;status=lab_result(LAB_OK,0,"direct solve: physical true residual converged");break;}
  if(it>=limit||(it>1&&!improving)){
   if(it>1&&!improving){
    e->outcome=LAB_PCG_STAGNATED;
    /* Phase 25B: the inner solves of the subspace iteration may stop at the attainable double-precision residual
       (eps times the conditioning) above their tolerance; the eigenpairs are then judged by their own physical
       residual and orthogonality. Only for the modal driver, and only below 1e-6. */
    if(run->accept_floor&&e->best_residual<=1e-6){run->floor_solves++;status=lab_result(LAB_OK,0,"direct solve: stopped at the attainable residual (modal inner solve)");}
   }
   break;
  }
  lab_cholesky_apply(run->direct,r,z);for(size_t i=0;i<n;i++)if(!fixed||!fixed[i])x[i]+=z[i];
 }
 free(buffer);return status;
}
static LabResult solve_once(LabSparseExecution *run,const double *rhs,double *x,double tolerance,unsigned max_iterations,unsigned *iterations,double *residual){
 *iterations=0;*residual=INFINITY;
 if(run->cancel&&run->cancel(run->cancel_user)){run->evidence.pcg=(LabPcgEvidence){.outcome=LAB_PCG_CANCELLED};return lab_result(LAB_CANCELLED,0,"solve cancelled");}
 run->evidence.reused=run->evidence.solves++>0;run->evidence.warm_start=false;for(size_t i=0;i<run->matrix->n;i++)if((!run->fixed||!run->fixed[i])&&x[i]!=0){run->evidence.warm_start=true;break;}
 if(!run->context&&run->direct){LabResult r=direct_solve(run,rhs,x,tolerance,max_iterations,&run->evidence.pcg);*iterations=run->evidence.pcg.iterations;*residual=run->evidence.pcg.residual;return r;}
 if(!run->context){LabPcgControl control={.tolerance=tolerance,.max_iterations=max_iterations,.check_interval=2048,.stagnation_window=8192,.cancel=run->cancel,.cancel_user=run->cancel_user,.precondition=run->direct?lab_cholesky_apply:run->factor?factor_apply:run->blocks?blocks_apply:NULL,.precondition_user=run->direct?(void*)run->direct:run->factor?(void*)run->factor:(void*)run};LabResult r=lab_sparse_pcg(run->matrix,run->fixed,rhs,x,&control,&run->evidence.pcg);*iterations=run->evidence.pcg.iterations;*residual=run->evidence.pcg.residual;return r;}
 LabComputeSolve d;LabComputeStatus r=lab_compute_pcg(run->device_matrix,rhs,x,tolerance,max_iterations,run->cancel,run->cancel_user,&d);*iterations=d.iterations;*residual=d.residual;run->stats=*lab_compute_stats(run->context);run->evidence.pcg=(LabPcgEvidence){.iterations=d.iterations,.residual=d.residual,.true_residual_checks=d.true_residual_checks,.residual_replacements=d.residual_replacements,.outcome=(LabPcgOutcome)d.outcome};return lab_compute_result(r);
}

LabResult lab_sparse_execution_solve(LabSparseExecution *run,const double *rhs,double *x,double tolerance,unsigned max_iterations,unsigned *iterations,double *residual){
 run->evidence.attempt_count=0;unsigned total=0;
 for(unsigned attempt=0;attempt<2;attempt++){
  LabResult status=solve_once(run,rhs,x,tolerance,max_iterations,iterations,residual);total+=*iterations;
  run->evidence.attempts[run->evidence.attempt_count++]=(LabSpdAttempt){run->evidence.selected,run->evidence.pcg.outcome,*iterations,run->evidence.factor.shift,isfinite(*residual)?*residual:0};
  *iterations=total;
  if(!status.code||status.code!=LAB_FEM_NONCONVERGENCE||attempt||run->evidence.requested<LAB_SPD_ROBUST_IC)return status;
  LabSpdFactor *factor=NULL;LabSpdFactorEvidence evidence;size_t limit=lab_spd_fill_limit(run);
  double drop=run->factor?1e-5:1e-3,shift=run->factor?1e-4:.01;
  LabResult setup=lab_spd_factor_create(run->matrix,run->fixed,drop,shift,limit,&factor,&evidence);
  if(setup.code)return setup.code==LAB_OOM?setup:status;
  if(run->context){setup=lab_compute_result(lab_compute_sparse_preconditioner(run->device_matrix,factor_apply,factor));if(setup.code){lab_spd_factor_destroy(factor);return setup;}}
  lab_cholesky_destroy(run->direct);run->direct=NULL;lab_spd_factor_destroy(run->factor);run->factor=factor;run->evidence.factor=evidence;run->evidence.selected=LAB_SPD_ROBUST_IC;run->evidence.scaled=run->evidence.reordered=true;run->evidence.fallbacks++;
 }
 return lab_result(LAB_FEM_NONCONVERGENCE,0,"bounded SPD retries exhausted");
}
