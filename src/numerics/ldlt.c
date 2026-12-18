#include "lab/ldlt.h"
#include "lab/stop.h"
#include "lab/platform.h"
#include "internal.h"
#include "sparse_internal.h"
#include "compensated.h"
#include <math.h>
#include <stdlib.h>
#include <string.h>

struct LabLdltSymbolic {
 size_t n,free;
 uint32_t *order,*position; /* position -> original DOF; original DOF -> position (UINT32_MAX when fixed) */
 size_t *first,*offset;     /* envelope start column per row; start of the row's strictly-lower entries */
 LabLdltEstimate estimate;
};
struct LabLdlt {
 const LabLdltSymbolic *symbolic;
 double *lower,*diagonal,*work;
 bool valid;
};
void lab_ldlt_symbolic_destroy(LabLdltSymbolic *s){if(!s)return;free(s->order);free(s->position);free(s->first);free(s->offset);free(s);}
const LabLdltEstimate *lab_ldlt_estimate(const LabLdltSymbolic *s){return s?&s->estimate:NULL;}
LabResult lab_ldlt_symbolic(const LabSparse *a,const unsigned char *fixed,size_t limit,LabLdltSymbolic **out,LabLdltEstimate *estimate){
 if(!out)return lab_result(LAB_INVALID,0,"LDLT symbolic output required");
 *out=NULL;if(estimate)memset(estimate,0,sizeof *estimate);
 if(!a||!a->n||!a->row||!a->col||a->n>=UINT32_MAX)return lab_result(LAB_INVALID,0,"LDLT needs a nonempty CSR pattern below 2^32 DOFs");
 size_t n=a->n,nf=0;for(size_t i=0;i<n;i++)nf+=!(fixed&&fixed[i]);
 LabResult status=lab_result(LAB_OOM,0,"LDLT symbolic workspace");
 LabLdltSymbolic *s=calloc(1,sizeof *s);uint32_t *map=NULL,*p=NULL,*inverse=NULL;LabSparse g={0};
 if(!s)return status;
 s->n=n;s->free=nf;s->position=malloc(n*sizeof *s->position);s->order=malloc((nf?nf:1)*sizeof *s->order);s->first=malloc((nf?nf:1)*sizeof *s->first);s->offset=malloc((nf+1)*sizeof *s->offset);
 map=malloc((nf?nf:1)*sizeof *map);
 if(!s->position||!s->order||!s->first||!s->offset||!map)goto done;
 for(size_t i=0;i<n;i++)s->position[i]=UINT32_MAX;
 if(nf){
  /* Free-DOF graph, renumbered 0..nf-1, then the shared RCM. */
  uint32_t *reduced=malloc(n*sizeof *reduced);size_t entries=0,at=0;
  if(!reduced)goto done;
  for(size_t i=0,k=0;i<n;i++)if(!(fixed&&fixed[i])){reduced[i]=(uint32_t)k;map[k++]=(uint32_t)i;}
  for(size_t i=0;i<n;i++)if(!(fixed&&fixed[i]))for(size_t q=a->row[i];q<a->row[i+1];q++)entries+=!(fixed&&fixed[a->col[q]]);
  g.n=nf;g.nnz=entries;g.row=malloc((nf+1)*sizeof *g.row);g.col=malloc((entries?entries:1)*sizeof *g.col);p=malloc(nf*sizeof *p);inverse=malloc(nf*sizeof *inverse);
  if(!g.row||!g.col||!p||!inverse){free(reduced);goto done;}
  for(size_t i=0;i<n;i++)if(!(fixed&&fixed[i])){g.row[reduced[i]]=at;for(size_t q=a->row[i];q<a->row[i+1];q++)if(!(fixed&&fixed[a->col[q]]))g.col[at++]=reduced[a->col[q]];}
  g.row[nf]=at;free(reduced);
  if(!lab_sparse_reorder(&g,p,inverse))goto done;
  for(size_t pos=0;pos<nf;pos++){s->order[pos]=map[p[pos]];s->position[s->order[pos]]=(uint32_t)pos;}
 }
 /* Envelope: row p reaches back to the smallest position among its free neighbours. */
 for(size_t pos=0;pos<nf;pos++)s->first[pos]=pos;
 for(size_t pos=0;pos<nf;pos++){size_t i=s->order[pos];for(size_t q=a->row[i];q<a->row[i+1];q++){uint32_t other=s->position[a->col[q]];if(other!=UINT32_MAX&&other<pos&&other<s->first[pos])s->first[pos]=other;}}
 size_t profile=0,height=0;double work=0;
 for(size_t pos=0;pos<nf;pos++){
  size_t f=s->first[pos],h=pos-f;s->offset[pos]=profile;profile+=h;if(h>height)height=h;
  for(size_t j=f;j<pos;j++){size_t k0=f>s->first[j]?f:s->first[j];work+=(double)(j-k0)+1;}
  work+=(double)h;
 }
 s->offset[nf]=profile;
 LabLdltEstimate e={.free_dofs=nf,.fixed_dofs=n-nf,.profile_entries=profile,.maximum_height=height,.multiply_adds=work};
 e.bytes=(profile+nf+height+1)*sizeof(double);
 s->estimate=e;if(estimate)*estimate=e;
 if(limit&&(profile>(SIZE_MAX/sizeof(double))||e.bytes>limit)){
  char message[192];snprintf(message,sizeof message,"direct LDLT envelope needs %.4g MiB (%zu entries, height %zu), budget %.4g MiB",e.bytes/1048576.,profile,height,limit/1048576.);
  e.refused=true;if(estimate)*estimate=e;status=lab_result(LAB_OOM,0,message);goto done;
 }
 free(map);free(p);free(inverse);free(g.row);free(g.col);*out=s;return lab_result(LAB_OK,0,"LDLT symbolic phase");
 done:
 free(map);free(p);free(inverse);free(g.row);free(g.col);lab_ldlt_symbolic_destroy(s);return status;
}

LabResult lab_ldlt_create(const LabLdltSymbolic *s,LabLdlt **out){
 if(!s||!out)return lab_result(LAB_INVALID,0,"LDLT symbolic phase and output required");
 *out=NULL;LabLdlt *f=calloc(1,sizeof *f);if(!f)return lab_result(LAB_OOM,0,"LDLT factor");
 f->symbolic=s;size_t nf=s->free;
 f->lower=malloc((s->estimate.profile_entries?s->estimate.profile_entries:1)*sizeof(double));f->diagonal=malloc((nf?nf:1)*sizeof(double));f->work=malloc((s->estimate.maximum_height+1)*sizeof(double));
 if(!f->lower||!f->diagonal||!f->work){lab_ldlt_destroy(f);return lab_result(LAB_OOM,0,"LDLT factor storage");}
 *out=f;return lab_result(LAB_OK,0,"LDLT factor storage");
}
void lab_ldlt_destroy(LabLdlt *f){if(!f)return;free(f->lower);free(f->diagonal);free(f->work);free(f);}

/* Fixed association order (four partial sums, then pairwise) keeps results deterministic
   while exposing instruction-level parallelism to the compiler. */
static inline double dot(const double *a,const double *b,size_t n){
 double s0=0,s1=0,s2=0,s3=0;size_t i=0;
 for(;i+4<=n;i+=4){s0+=a[i]*b[i];s1+=a[i+1]*b[i+1];s2+=a[i+2]*b[i+2];s3+=a[i+3]*b[i+3];}
 for(;i<n;i++)s0+=a[i]*b[i];
 return (s0+s1)+(s2+s3);
}
LabResult lab_ldlt_factor(LabLdlt *f,const LabSparse *a,double tolerance,LabLdltInertia *inertia){
 if(!f||!a||!inertia||!a->value||a->n!=f->symbolic->n||!(tolerance>=0)||!isfinite(tolerance))return lab_result(LAB_INVALID,0,"LDLT factor, matrix of the symbolic dimension and evidence required");
 const LabLdltSymbolic *s=f->symbolic;size_t nf=s->free;double started=lab_monotonic_seconds();
 if(tolerance==0)tolerance=LAB_LDLT_DEFAULT_TOLERANCE;
 *inertia=(LabLdltInertia){.state=LAB_LDLT_OK,.index=SIZE_MAX,.determinant_sign=1,.minimum_abs_pivot=INFINITY,.minimum_scaled_pivot=INFINITY,.tolerance=tolerance};
 f->valid=false;
 for(size_t p=0;p<nf;p++){
  if((p&63)==0&&lab_stop_requested())return lab_result(LAB_CANCELLED,0,"LDLT factorization cancelled");   /* f->valid is already false: nothing half-factored is ever used */
  size_t fp=s->first[p],orig=s->order[p];double *row=f->lower+s->offset[p],*t=f->work,diagonal=0,scale=0;
  memset(row,0,(p-fp)*sizeof(double));
  for(size_t q=a->row[orig];q<a->row[orig+1];q++){
   uint32_t other=s->position[a->col[q]];double v=a->value[q];if(other==UINT32_MAX)continue;
   if(fabs(v)>scale)scale=fabs(v);
   if(other<p)row[other-fp]=v;else if(other==p)diagonal+=v;
  }
  double largest=0;
  for(size_t j=fp;j<p;j++){
   size_t fj=s->first[j],k0=fp>fj?fp:fj;const double *lj=f->lower+s->offset[j]-fj;
   double value=row[j-fp]-dot(t+(k0-fp),lj+k0,j-k0);
   t[j-fp]=value;row[j-fp]=value/f->diagonal[j];if(fabs(value)>largest)largest=fabs(value);
  }
  if(scale>0&&largest/scale>inertia->growth)inertia->growth=largest/scale;
  double d=diagonal-dot(t,row,p-fp),threshold=tolerance*scale;
  f->diagonal[p]=d;
  if(!isfinite(d)||!isfinite(scale)){inertia->state=LAB_LDLT_NONFINITE;inertia->index=orig;inertia->value=d;inertia->scale=scale;break;}
  double magnitude=fabs(d);
  if(scale>0&&magnitude/scale>inertia->growth)inertia->growth=magnitude/scale;
  if(magnitude<inertia->minimum_abs_pivot)inertia->minimum_abs_pivot=magnitude;
  if(magnitude>inertia->maximum_abs_pivot)inertia->maximum_abs_pivot=magnitude;
  if(scale>0&&magnitude/scale<inertia->minimum_scaled_pivot)inertia->minimum_scaled_pivot=magnitude/scale;
  if(!(magnitude>threshold)){inertia->quasi_null++;inertia->state=LAB_LDLT_QUASI_NULL_PIVOT;inertia->index=orig;inertia->value=d;inertia->scale=scale;inertia->determinant_sign=0;break;}
  if(d<0){inertia->negative++;inertia->determinant_sign=-inertia->determinant_sign;}else inertia->positive++;
  inertia->log_abs_determinant+=log(magnitude);
 }
 if(inertia->state==LAB_LDLT_OK&&inertia->growth>LAB_LDLT_GROWTH_LIMIT)inertia->state=LAB_LDLT_GROWTH;
 f->valid=inertia->state==LAB_LDLT_OK||inertia->state==LAB_LDLT_GROWTH;inertia->seconds=lab_monotonic_seconds()-started;
 return lab_result(LAB_OK,0,inertia->state==LAB_LDLT_OK?"LDLT factorization with complete inertia":inertia->state==LAB_LDLT_GROWTH?"LDLT factorization with unreliable inertia (element growth)":"LDLT factorization stopped at an unusable pivot");
}

LabResult lab_ldlt_solve(const LabLdlt *f,size_t nrhs,const double *rhs,double *x){
 if(!f||!f->valid||!rhs||!x)return lab_result(LAB_INVALID,0,"valid LDLT factor and vectors required");
 const LabLdltSymbolic *s=f->symbolic;size_t n=s->n,nf=s->free;
 double *y=malloc((nf?nf:1)*sizeof(double));if(!y)return lab_result(LAB_OOM,0,"LDLT solve workspace");
 for(size_t r=0;r<nrhs;r++){
  const double *b=rhs+r*n;double *out=x+r*n;
  for(size_t p=0;p<nf;p++){
   size_t fp=s->first[p];const double *row=f->lower+s->offset[p];
   y[p]=b[s->order[p]]-dot(row,y+fp,p-fp);
  }
  for(size_t p=0;p<nf;p++)y[p]/=f->diagonal[p];
  for(size_t p=nf;p-->0;){
   size_t fp=s->first[p];const double *row=f->lower+s->offset[p];double v=y[p];
   for(size_t k=fp;k<p;k++)y[k]-=row[k-fp]*v;
  }
  for(size_t i=0;i<n;i++)out[i]=0;
  for(size_t p=0;p<nf;p++)out[s->order[p]]=y[p];
 }
 free(y);return lab_result(LAB_OK,0,"LDLT solve");
}

double lab_ldlt_asymmetry(const LabSparse *a,const unsigned char *fixed){
 if(!a||!a->value)return INFINITY;
 double difference=0,total=0;
 for(size_t i=0;i<a->n;i++){
  if(fixed&&fixed[i])continue;
  for(size_t q=a->row[i];q<a->row[i+1];q++){
   size_t j=a->col[q];if(fixed&&fixed[j])continue;
   size_t lo=a->row[j],hi=a->row[j+1];while(lo<hi){size_t mid=lo+(hi-lo)/2;if(a->col[mid]<i)lo=mid+1;else hi=mid;}
   double other=lo<a->row[j+1]&&a->col[lo]==i?a->value[lo]:0,d=a->value[q]-other;difference+=d*d;total+=a->value[q]*a->value[q];
  }
 }
 return total>0?sqrt(difference/total):0;
}

LabResult lab_ldlt_solve_refined(const LabLdlt *f,const LabSparse *a,size_t nrhs,const double *rhs,double *x,unsigned steps,double *relative_residual){
 if(!f||!f->valid||!a||!a->value||a->n!=f->symbolic->n||!rhs||!x)return lab_result(LAB_INVALID,0,"valid LDLT factor, matrix and vectors required");
 const LabLdltSymbolic *s=f->symbolic;size_t n=s->n;double worst=0;
 double *r=malloc(2*n*sizeof(double));if(!r)return lab_result(LAB_OOM,0,"LDLT refinement workspace");double *d=r+n;
 LabResult status=lab_ldlt_solve(f,nrhs,rhs,x);if(status.code){free(r);return status;}
 for(size_t k=0;k<nrhs;k++){
  const double *b=rhs+k*n;double *xk=x+k*n,previous=INFINITY,norm=0;
  for(size_t i=0;i<n;i++)if(s->position[i]!=UINT32_MAX)norm+=b[i]*b[i];
  norm=sqrt(norm);double residual=0;
  for(unsigned step=0;;step++){
   double sum=0;
   for(size_t i=0;i<n;i++){
    if(s->position[i]==UINT32_MAX){r[i]=0;continue;}
    LabSum acc={0,0};lab_sum_add(&acc,b[i]);
    for(size_t q=a->row[i];q<a->row[i+1];q++)if(s->position[a->col[q]]!=UINT32_MAX)lab_sum_add_product(&acc,-a->value[q],xk[a->col[q]]);
    r[i]=lab_sum_value(&acc);sum+=r[i]*r[i];
   }
   residual=norm>0?sqrt(sum)/norm:0;
   if(step==steps||residual<=1e-15||residual>=previous)break;
   previous=residual;status=lab_ldlt_solve(f,1,r,d);if(status.code){free(r);return status;}
   for(size_t i=0;i<n;i++)xk[i]+=d[i];
  }
  if(residual>worst)worst=residual;
 }
 free(r);if(relative_residual)*relative_residual=worst;return lab_result(LAB_OK,0,"LDLT solve with iterative refinement");
}
