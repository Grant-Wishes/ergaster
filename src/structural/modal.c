#include "modal.h"
#include "lab/reduced_structural.h"
#include "internal.h"
#include <math.h>
#include <stdlib.h>
#include <string.h>
#define MODAL_SPACE 15
static double dot(size_t n,const double *x,const double *y){double s=0,c=0;for(size_t i=0;i<n;i++){double v=x[i]*y[i]-c,t=s+v;c=(t-s)-v;s=t;}return s;}
static void mass_product(const LabStructuralResult *r,const LabSparse *m,const unsigned char *fixed,const double *x,double *y){if(m)lab_sparse_multiply(m,x,y,fixed);else for(size_t i=0;i<lab_structural_node_count(r)*lab_structural_components(r);i++)y[i]=fixed[i]?0:r->mass[i]*x[i];}
static bool orthogonalize(size_t n,unsigned *count,double *q,double *mq,bool deflate){
 unsigned kept=0;double largest=0;if(deflate)for(unsigned j=0;j<*count;j++)largest=fmax(largest,fabs(dot(n,q+n*j,mq+n*j)));
 for(unsigned j=0;j<*count;j++){
  for(unsigned pass=0;pass<2;pass++)for(unsigned k=0;k<kept;k++){double d=dot(n,q+n*k,mq+n*j);for(size_t i=0;i<n;i++){q[n*j+i]-=d*q[n*k+i];mq[n*j+i]-=d*mq[n*k+i];}}
  double norm=dot(n,q+n*j,mq+n*j);
  if(!isfinite(norm))return false;
  if(norm<fmax(1e-100,deflate?largest*1e-24:0)){if(deflate)continue;return false;}
  norm=sqrt(norm);for(size_t i=0;i<n;i++){q[n*kept+i]=q[n*j+i]/norm;mq[n*kept+i]=mq[n*j+i]/norm;}kept++;
 }
 *count=kept;return kept!=0;
}
/* Dense symmetric Rayleigh-Ritz problem, at most 15 vectors. No external
   eigensolver; the large K/M operators remain sparse and unchanged. */
static void ritz(unsigned n,double a[MODAL_SPACE][MODAL_SPACE],double v[MODAL_SPACE][MODAL_SPACE],bool descending){
 memset(v,0,MODAL_SPACE*MODAL_SPACE*sizeof(double));for(unsigned i=0;i<n;i++)v[i][i]=1;
 for(unsigned sweep=0;sweep<100;sweep++){
  double off=0,scale=0;for(unsigned i=0;i<n;i++){scale=fmax(scale,fabs(a[i][i]));for(unsigned j=i+1;j<n;j++)off=fmax(off,fabs(a[i][j]));}if(off<=1e-14*fmax(scale,1e-100))break;
  for(unsigned p=0;p<n;p++)for(unsigned q=p+1;q<n;q++){
   if(fabs(a[p][q])<=1e-16*fmax(scale,1e-100))continue;
   double angle=.5*atan2(2*a[p][q],a[q][q]-a[p][p]),c=cos(angle),s=sin(angle),pp=a[p][p],qq=a[q][q],pq=a[p][q];
   a[p][p]=c*c*pp-2*c*s*pq+s*s*qq;a[q][q]=s*s*pp+2*c*s*pq+c*c*qq;a[p][q]=a[q][p]=0;
   for(unsigned i=0;i<n;i++){if(i!=p&&i!=q){double x=a[i][p],y=a[i][q];a[i][p]=a[p][i]=c*x-s*y;a[i][q]=a[q][i]=s*x+c*y;}double x=v[i][p],y=v[i][q];v[i][p]=c*x-s*y;v[i][q]=s*x+c*y;}
  }
 }
 for(unsigned i=0;i<n;i++)for(unsigned j=i+1;j<n;j++)if(descending?a[j][j]>a[i][i]:a[j][j]<a[i][i]){double t=a[i][i];a[i][i]=a[j][j];a[j][j]=t;for(unsigned k=0;k<n;k++){t=v[k][i];v[k][i]=v[k][j];v[k][j]=t;}}
}
LabResult lab_modal_solve(LabStructuralResult *r,const LabSparse *k,const LabSparse *mass,const unsigned char *fixed,const LabStructuralStudy *s,LabSparseExecution *execution){
 bool buckling=s->type==3;
 const LabSparse *norm=buckling?k:mass,*projected_operator=buckling?mass:k;
 size_t n=k->n,free_dofs=0;for(size_t i=0;i<n;i++)free_dofs+=!fixed[i];
 unsigned count=s->modes,space=buckling?MODAL_SPACE:count+3;if(space>MODAL_SPACE)space=MODAL_SPACE;if(space>free_dofs)space=(unsigned)free_dofs;
 if(count>space)return lab_result(LAB_INVALID,s->id,"requested modes exceed free DOFs");
 if(n>SIZE_MAX/((4*space+1)*sizeof(double)))return lab_result(LAB_LIMIT,s->id,"modal workspace overflow");
 r->modes=calloc(n*count,sizeof(double));double *values=calloc(count,sizeof(double));if(buckling)r->reduced->factors=values;else r->frequencies=values;double *buffer=calloc(n*(4*space+1),sizeof(double));
 if(!r->modes||!values||!buffer){free(buffer);return lab_result(LAB_OOM,s->id,"block modal workspace");}
 double *q=buffer,*mq=q+n*space,*rotated=mq+n*space,*mrotated=rotated+n*space,*kx=mrotated+n*space;
 LabResult status=lab_result(LAB_FEM_NONCONVERGENCE,s->id,"modal subspace iteration limit");
 for(unsigned j=0;j<space;j++){for(size_t i=0;i<n;i++)q[n*j+i]=fixed[i]?0:sin((i+1)*(j+1)*1.61803398875);mass_product(r,norm,fixed,q+n*j,mq+n*j);}
 double operator_shift=0;execution->accept_floor=true;execution->floor_solves=0;
 for(unsigned outer=0;outer<160;outer++){
  if(!orthogonalize(n,&space,q,mq,buckling)||space<count){status=lab_result(LAB_FEM_NONCONVERGENCE,s->id,"rank-deficient modal subspace");break;}
  double projected[MODAL_SPACE][MODAL_SPACE]={{0}},vectors[MODAL_SPACE][MODAL_SPACE],residual[MODAL_SPACE];
  for(unsigned j=0;j<space;j++){lab_sparse_multiply_precise(projected_operator,q+n*j,kx,fixed);for(unsigned i=0;i<=j;i++)projected[i][j]=projected[j][i]=dot(n,q+n*i,kx);}
  ritz(space,projected,vectors,buckling);
  if(buckling)operator_shift=fmax(operator_shift,-1.05*projected[space-1][space-1]);
  memset(rotated,0,n*space*sizeof(double));memset(mrotated,0,n*space*sizeof(double));
  for(unsigned j=0;j<space;j++)for(unsigned p=0;p<space;p++)for(size_t i=0;i<n;i++){rotated[n*j+i]+=q[n*p+i]*vectors[p][j];mrotated[n*j+i]+=mq[n*p+i]*vectors[p][j];}
  memcpy(q,rotated,n*space*sizeof(double));memcpy(mq,mrotated,n*space*sizeof(double));
  bool complete=outer>0;
  for(unsigned j=0;j<space;j++){
   double lambda=projected[j][j];if(!isfinite(lambda)||(!buckling&&lambda<=0)){status=lab_result(LAB_FEM_NONCONVERGENCE,s->id,"nonpositive modal Ritz value");goto done;}
   lab_sparse_multiply_precise(projected_operator,q+n*j,kx,fixed);double denom=dot(n,kx,kx);
   for(size_t i=0;i<n;i++)kx[i]-=lambda*mq[n*j+i];
   residual[j]=sqrt(dot(n,kx,kx)/fmax(denom,1e-100));
   if(j<count){r->mode_residuals[j]=residual[j];r->mode_iterations[j]=outer;values[j]=buckling?(lambda>0?1/lambda:0):sqrt(lambda)/(2*LAB_PI);if(lambda<=0||!isfinite(residual[j])||residual[j]>=1e-6)complete=false;}
  }
  /* Iteration budget spent on the last pass: a buckling study keeps the leading modes that DID reach the physical residual
     (the critical factor and its neighbours), instead of discarding them because a trailing mode of a dense cluster did not.
     The result says so (mode_count below the request and warning bit 8192); no unconverged mode is ever returned. */
  if(!complete&&buckling&&outer==159){
   unsigned lead=0;while(lead<count&&projected[lead][lead]>0&&isfinite(residual[lead])&&residual[lead]<1e-6)lead++;
   if(lead>=1){
    r->mode_orthogonality=0;r->diagnostics.residual=0;
    for(unsigned j=0;j<lead;j++){r->diagnostics.residual=fmax(r->diagnostics.residual,residual[j]);for(unsigned i=0;i<lead;i++)r->mode_orthogonality=fmax(r->mode_orthogonality,fabs(dot(n,q+n*i,mq+n*j)-(i==j?1:0)));}
    if(r->mode_orthogonality>1e-8){status=lab_result(LAB_FEM_NONCONVERGENCE,s->id,"eigenproblem norm-orthogonality failed");break;}
    memcpy(r->modes,q,n*lead*sizeof(double));r->mode_count=lead;r->diagnostics.warnings|=8192;
    status=lab_result(LAB_OK,s->id,"block inverse subspace: leading eigenpairs converged, trailing modes did not within the iteration budget");break;
   }
  }
  if(complete){
   r->mode_orthogonality=0;r->diagnostics.residual=0;
   for(unsigned j=0;j<count;j++){r->diagnostics.residual=fmax(r->diagnostics.residual,residual[j]);for(unsigned i=0;i<count;i++)r->mode_orthogonality=fmax(r->mode_orthogonality,fabs(dot(n,q+n*i,mq+n*j)-(i==j?1:0)));}
   if(r->mode_orthogonality>1e-8){status=lab_result(LAB_FEM_NONCONVERGENCE,s->id,"eigenproblem norm-orthogonality failed");break;}
   memcpy(r->modes,q,n*count*sizeof(double));r->mode_count=count;status=lab_result(LAB_OK,s->id,"block inverse subspace eigenpairs converged");break;
  }
  for(unsigned j=0;j<space;j++){
   for(size_t i=0;i<n;i++)rotated[n*j+i]=buckling?q[n*j+i]*projected[j][j]:q[n*j+i]/projected[j][j];
   /* Loose early inverses avoid oversolving. Tighten with each Ritz residual;
      eigenpair acceptance always uses the unchanged physical 1e-6 criterion. */
   double tolerance=fmax(s->tolerance,fmin(1e-3,residual[j]*.05));unsigned iterations;double error;
   if(buckling)lab_sparse_multiply_precise(mass,q+n*j,kx,fixed);
   status=lab_sparse_execution_solve(execution,buckling?kx:mq+n*j,rotated+n*j,tolerance,s->iterations,&iterations,&error);r->diagnostics.iterations+=iterations;if(status.code)goto done;
   if(j<count)r->mode_inner_iterations[j]+=iterations;
   /* Shift the iteration operator, never physical K/KG or reported factors.
      This prevents dominant negative-load modes from excluding positive modes. */
   if(buckling)for(size_t i=0;i<n;i++)rotated[n*j+i]+=operator_shift*q[n*j+i];
  }
  memcpy(q,rotated,n*space*sizeof(double));for(unsigned j=0;j<space;j++)mass_product(r,norm,fixed,q+n*j,mq+n*j);
  status=lab_result(LAB_FEM_NONCONVERGENCE,s->id,"modal subspace iteration limit");
 }
 done:
 if(execution->floor_solves)r->diagnostics.warnings|=16384;
 execution->accept_floor=false;free(buffer);return status;
}
