#include "lab/general_solver.h"
#include "lab/platform.h"
#include "internal.h"
#include <math.h>
#include <stdlib.h>
#include <string.h>
#include <float.h>
static size_t entry(const LabSparse *a,size_t i,size_t j){size_t lo=a->row[i],hi=a->row[i+1];while(lo<hi){size_t k=lo+(hi-lo)/2;if(a->col[k]<j)lo=k+1;else hi=k;}return lo<a->row[i+1]&&a->col[lo]==j?lo:SIZE_MAX;}
/* Iterative augmenting paths avoid call-stack growth for large MNA graphs. */
static bool match(const LabSparse *a,size_t first,size_t *matched,unsigned char *seen,size_t *work){
 size_t *queue=work,*parent=work+a->n,*edge=work+2*a->n,begin=0,end=1;queue[0]=first;
 while(begin<end){size_t row=queue[begin++],diag=entry(a,row,row);for(size_t step=0;step<=a->row[row+1]-a->row[row];step++){size_t k=step?a->row[row]+step-1:diag;if(k==SIZE_MAX||a->value[k]==0)continue;size_t col=a->col[k];if(seen[col])continue;seen[col]=1;if(matched[col]==SIZE_MAX){while(true){matched[col]=row;if(row==first)return true;col=edge[row];row=parent[row];}}size_t next=matched[col];parent[next]=row;edge[next]=col;if(end>=a->n)return false;queue[end++]=next;}}
 return false;
}
static double norm(const double *v,size_t n){double value=0;for(size_t i=0;i<n;i++)value=hypot(value,v[i]);return value;}
static double dot(const double *a,const double *b,size_t n){double sum=0,c=0;for(size_t i=0;i<n;i++){double term=a[i]*b[i]-c,next=sum+term;c=(next-sum)-term;sum=next;}return sum;}
static bool ilu(LabSparse *a){
 memcpy(a->factor,a->value,a->nnz*sizeof(double));
 for(size_t i=0;i<a->n;i++){for(size_t k=a->row[i];k<a->row[i+1]&&a->col[k]<i;k++){size_t j=a->col[k],diag=entry(a,j,j);if(diag==SIZE_MAX||fabs(a->factor[diag])<1e-30)return false;a->factor[k]/=a->factor[diag];for(size_t q=diag+1;q<a->row[j+1];q++){size_t target=entry(a,i,a->col[q]);if(target!=SIZE_MAX)a->factor[target]-=a->factor[k]*a->factor[q];}}
  size_t diag=entry(a,i,i);if(diag==SIZE_MAX||!isfinite(a->factor[diag])||fabs(a->factor[diag])<1e-30)return false;
 }return true;
}
static void apply_ilu(const LabSparse *a,const double *r,double *x){
 for(size_t i=0;i<a->n;i++){double value=r[i];for(size_t k=a->row[i];k<a->row[i+1]&&a->col[k]<i;k++)value-=a->factor[k]*x[a->col[k]];x[i]=value;}
 for(size_t i=a->n;i-->0;){size_t diagonal=entry(a,i,i);double value=x[i];for(size_t k=diagonal+1;k<a->row[i+1];k++)value-=a->factor[k]*x[a->col[k]];x[i]=value/a->factor[diagonal];}
}
LabResult lab_sparse_gmres(const LabSparse *source,const double *rhs,double *solution,double tol,unsigned restart,unsigned maxit,LabGeneralDiagnostics *out){
 if(!source||!rhs||!solution||!out||!source->row||!source->col||!source->value||!source->n||source->n>450000||source->nnz>24000000||!isfinite(tol)||tol<=0||tol>=1||restart<2||restart>128||maxit<1||maxit>100000)return lab_result(LAB_INVALID,0,"invalid general CSR solve settings");
 size_t n=source->n;if(source->row[0]!=0||source->row[n]!=source->nnz)return lab_result(LAB_INVALID,0,"invalid CSR row bounds");
 for(size_t i=0;i<n;i++){if(source->row[i]>source->row[i+1]||source->row[i+1]>source->nnz||!isfinite(rhs[i]))return lab_result(LAB_INVALID,0,"invalid CSR row/RHS");for(size_t k=source->row[i];k<source->row[i+1];k++)if(source->col[k]>=n||!isfinite(source->value[k])||(k>source->row[i]&&source->col[k]<=source->col[k-1]))return lab_result(LAB_INVALID,0,"nonfinite or unsorted CSR");}
 double start=lab_monotonic_seconds();LabGeneralDiagnostics d={.residual=INFINITY};LabResult result=lab_result(LAB_EVALUATION,0,"GMRES iteration limit; no solution published");LabSparse a={.n=n,.nnz=source->nnz};
 size_t *matched=malloc(4*n*sizeof *matched);unsigned char *seen=calloc(n,1);double *scales=calloc(n*3,sizeof(double)),*work=calloc(n*(2*restart+5)+(restart+1)*restart+5*(restart+1),sizeof(double));
 a.row=calloc(n+1,sizeof *a.row);a.col=malloc(a.nnz*sizeof *a.col);a.value=malloc(a.nnz*sizeof *a.value);a.factor=malloc(a.nnz*sizeof *a.factor);
 if(!matched||!seen||!scales||!work||!a.row||!a.col||!a.value||!a.factor){result=lab_result(LAB_OOM,0,"GMRES/ILU workspace");goto done;}
 double *row_scale=scales,*col_scale=scales+n,*b=scales+2*n;for(size_t i=0;i<n;i++)matched[i]=SIZE_MAX;
 bool diagonal_matching=true;for(size_t i=0;i<n;i++){size_t k=entry(source,i,i);if(k==SIZE_MAX||source->value[k]==0){diagonal_matching=false;break;}}
 if(diagonal_matching)for(size_t i=0;i<n;i++)matched[i]=i;
 else for(size_t i=0;i<n;i++){memset(seen,0,n);if(!match(source,i,matched,seen,matched+n)){result=lab_result(LAB_EVALUATION,i,"structurally singular general matrix");goto done;}}
 size_t cursor=0;for(size_t i=0;i<n;i++){size_t row=matched[i];a.row[i]=cursor;for(size_t k=source->row[row];k<source->row[row+1];k++)row_scale[i]=fmax(row_scale[i],fabs(source->value[k]));if(row_scale[i]==0)goto done;for(size_t k=source->row[row];k<source->row[row+1];k++){a.col[cursor]=source->col[k];a.value[cursor]=source->value[k]/row_scale[i];col_scale[a.col[cursor]]=fmax(col_scale[a.col[cursor]],fabs(a.value[cursor]));cursor++;}b[i]=rhs[row]/row_scale[i];}a.row[n]=cursor;
 for(size_t k=0;k<a.nnz;k++){if(col_scale[a.col[k]]==0)goto done;a.value[k]/=col_scale[a.col[k]];}
 if(!ilu(&a)){result=lab_result(LAB_EVALUATION,0,"ILU(0) numerical pivot breakdown; select dense LU or another ordering");goto done;}d.ilu_used=true;
 double *v=work,*z=v+n*(restart+1),*x=z+n*restart,*r=x+n,*ax=r+n,*h=ax+n,*cs=h+(restart+1)*restart,*sn=cs+restart,*g=sn+restart,*y=g+restart+1;
 double bn=norm(b,n);if(!isfinite(bn)){result=lab_result(LAB_EVALUATION,0,"nonfinite scaled RHS");goto done;}double target=tol*fmax(bn,DBL_MIN);
 while(d.iterations<maxit){lab_sparse_multiply(&a,x,ax,NULL);for(size_t i=0;i<n;i++)r[i]=b[i]-ax[i];double beta=norm(r,n);d.residual=beta/fmax(bn,DBL_MIN);if(beta<=target){result=lab_result(LAB_OK,0,"scaled true-residual GMRES converged");break;}if(!isfinite(beta))break;
  for(size_t i=0;i<n;i++)v[i]=r[i]/beta;
  memset(h,0,(restart+1)*restart*sizeof(double));memset(g,0,(restart+1)*sizeof(double));g[0]=beta;unsigned used=0;
  for(unsigned j=0;j<restart&&d.iterations<maxit;j++){apply_ilu(&a,v+n*j,z+n*j);lab_sparse_multiply(&a,z+n*j,r,NULL);
   for(unsigned pass=0;pass<2;pass++)for(unsigned i=0;i<=j;i++){double value=dot(v+n*i,r,n);h[j*(restart+1)+i]+=value;for(size_t k=0;k<n;k++)r[k]-=value*v[n*i+k];}
   double next=norm(r,n);h[j*(restart+1)+j+1]=next;if(next>DBL_MIN)for(size_t k=0;k<n;k++)v[n*(j+1)+k]=r[k]/next;
   for(unsigned i=0;i<j;i++){double first=h[j*(restart+1)+i],second=h[j*(restart+1)+i+1];h[j*(restart+1)+i]=cs[i]*first+sn[i]*second;h[j*(restart+1)+i+1]=-sn[i]*first+cs[i]*second;}
   double diagonal=h[j*(restart+1)+j],length=hypot(diagonal,h[j*(restart+1)+j+1]);if(!isfinite(length)||length<DBL_MIN)goto done;cs[j]=diagonal/length;sn[j]=h[j*(restart+1)+j+1]/length;h[j*(restart+1)+j]=length;h[j*(restart+1)+j+1]=0;g[j+1]=-sn[j]*g[j];g[j]*=cs[j];used=j+1;d.iterations++;if(fabs(g[j+1])<=target||next<=DBL_MIN)break;
  }
  for(unsigned i=used;i-->0;){double value=g[i];for(unsigned j=i+1;j<used;j++)value-=h[j*(restart+1)+i]*y[j];y[i]=value/h[i*(restart+1)+i];}
  for(unsigned j=0;j<used;j++)for(size_t i=0;i<n;i++)x[i]+=z[j*n+i]*y[j];
  d.restarts++;
 }
 lab_sparse_multiply(&a,x,ax,NULL);for(size_t i=0;i<n;i++)r[i]=b[i]-ax[i];d.residual=norm(r,n)/fmax(bn,DBL_MIN);
 if(isfinite(d.residual)&&d.residual<=tol){for(size_t i=0;i<n;i++)if(!isfinite(x[i]/col_scale[i]))goto done;for(size_t i=0;i<n;i++)solution[i]=x[i]/col_scale[i];result=lab_result(LAB_OK,0,"row/column scaled GMRES + ILU(0) converged");}
 done:d.seconds=lab_monotonic_seconds()-start;d.bytes=sizeof a+(n+1)*sizeof(size_t)+a.nnz*(sizeof(uint32_t)+2*sizeof(double))+n*(4*sizeof(size_t)+1)+sizeof(double)*(n*(2*restart+8)+(restart+1)*restart+5*(restart+1));*out=d;free(matched);free(seen);free(scales);free(work);lab_sparse_free(&a);return result;
}
