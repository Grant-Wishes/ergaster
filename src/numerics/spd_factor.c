#include "lab/spd.h"
#include "lab/stop.h"
#include "lab/platform.h"
#include "sparse_internal.h"
#include "internal.h"
#include <math.h>
#include <stdlib.h>
#include <string.h>

struct LabSpdFactor {
 size_t n,entries,capacity,*row;
 uint32_t *column,*permutation;
 double *value,*diagonal,*scale,*work;
};
void lab_spd_factor_destroy(LabSpdFactor *f){
 if(!f)return;
 free(f->row);free(f->column);free(f->permutation);free(f->value);
 free(f->diagonal);free(f->scale);free(f->work);free(f);
}
/* Stable degree-ordered BFS followed by reversal. Original indices break ties. */
bool lab_sparse_reorder(const LabSparse *a,uint32_t *p,uint32_t *inverse){
 size_t n=a->n,head=0,end=0;unsigned char *seen=calloc(n,1);uint32_t *neighbors=malloc(n*sizeof *neighbors);
 if(!seen||!neighbors){free(seen);free(neighbors);return false;}
 while(end<n){
  size_t root=0,degree=SIZE_MAX;
  for(size_t i=0;i<n;i++)if(!seen[i]&&a->row[i+1]-a->row[i]<degree){root=i;degree=a->row[i+1]-a->row[i];}
  p[end++]=(uint32_t)root;seen[root]=1;
  while(head<end){
   size_t i=p[head++],count=0;
   for(size_t q=a->row[i];q<a->row[i+1];q++){uint32_t j=a->col[q];if(!seen[j]){seen[j]=1;neighbors[count++]=j;}}
   for(size_t q=1;q<count;q++){uint32_t j=neighbors[q];size_t z=q;
    while(z&&a->row[neighbors[z-1]+1]-a->row[neighbors[z-1]]>a->row[j+1]-a->row[j]){neighbors[z]=neighbors[z-1];z--;}neighbors[z]=j;
   }
   for(size_t q=0;q<count;q++)p[end++]=neighbors[q];
  }
 }
 for(size_t i=0;i<n/2;i++){uint32_t q=p[i];p[i]=p[n-1-i];p[n-1-i]=q;}
 for(size_t i=0;i<n;i++)inverse[p[i]]=(uint32_t)i;
 free(seen);free(neighbors);return true;
}
static bool reserve(LabSpdFactor *f,size_t limit,size_t **next,uint32_t **rows){
 if(f->entries<f->capacity)return true;
 size_t capacity=f->capacity?f->capacity*2:4096;if(capacity>limit)capacity=limit;
 if(capacity<=f->capacity)return false;
 uint32_t *column=realloc(f->column,capacity*sizeof *column);if(!column)return false;f->column=column;
 double *value=realloc(f->value,capacity*sizeof *value);if(!value)return false;f->value=value;
 size_t *links=realloc(*next,capacity*sizeof *links);if(!links)return false;*next=links;
 uint32_t *indices=realloc(*rows,capacity*sizeof *indices);if(!indices)return false;*rows=indices;
 f->capacity=capacity;return true;
}
LabResult lab_spd_factor_create(const LabSparse *a,const unsigned char *fixed,double drop,double shift,size_t limit,LabSpdFactor **out,LabSpdFactorEvidence *e){
 if(!out||!e)return lab_result(LAB_INVALID,0,"factor output/evidence required");
 *out=NULL;memset(e,0,sizeof *e);e->breakdown_row=SIZE_MAX;
 if(!a||!a->n||a->n>UINT32_MAX||a->n>SIZE_MAX/sizeof(double)||!a->diagonal||!isfinite(drop)||drop<0||drop>=1||!isfinite(shift)||shift<0||shift>.1||!limit||limit>SIZE_MAX/sizeof(size_t))return lab_result(LAB_INVALID,0,"invalid bounded incomplete factor settings");
 double start=lab_monotonic_seconds();LabResult status=lab_result(LAB_OOM,0,"incomplete factor workspace");
 LabSpdFactor *f=calloc(1,sizeof *f);uint32_t *inverse=NULL,*rows=NULL;size_t *head=NULL,*next=NULL;double *w=NULL;
 if(!f)goto done;
 f->n=a->n;size_t n=a->n;f->row=calloc(n+1,sizeof *f->row);f->permutation=malloc(n*sizeof *f->permutation);f->diagonal=malloc(n*sizeof(double));f->scale=malloc(n*sizeof(double));f->work=malloc(n*sizeof(double));inverse=malloc(n*sizeof *inverse);head=malloc(n*sizeof *head);w=calloc(n,sizeof(double));
 if(!f->row||!f->permutation||!f->diagonal||!f->scale||!f->work||!inverse||!head||!w)goto done;
 e->diagonal_min=e->scale_min=INFINITY;
 for(size_t i=0;i<n;i++){
  double d=fixed&&fixed[i]?1:a->diagonal[i];if(!isfinite(d)||d<=0){status=lab_result(LAB_FEM_SINGULAR,0,"nonpositive structural diagonal; factor retry forbidden");goto done;}
  f->scale[i]=1/sqrt(d);
  if(!fixed||!fixed[i]){e->diagonal_min=fmin(e->diagonal_min,d);e->diagonal_max=fmax(e->diagonal_max,d);e->scale_min=fmin(e->scale_min,f->scale[i]);e->scale_max=fmax(e->scale_max,f->scale[i]);}
 }
 if(!lab_sparse_reorder(a,f->permutation,inverse))goto done;
 for(size_t i=0;i<n;i++)for(size_t q=a->row[i];q<a->row[i+1];q++){
  size_t j=a->col[q],before=i>j?i-j:j-i,after=inverse[i]>inverse[j]?inverse[i]-inverse[j]:inverse[j]-inverse[i];
  if(before>e->bandwidth_before)e->bandwidth_before=before;
  if(after>e->bandwidth_after)e->bandwidth_after=after;
 }
 /* Shifts affect only the preconditioner. K and the physical stopping residual
    are never changed. A failed attempt does not publish a partial factor. */
 for(unsigned attempt=0;attempt<4;attempt++){
  e->attempts++;e->shift=shift;e->drop_tolerance=drop;e->pivot_min=INFINITY;e->pivot_max=0;f->entries=0;memset(w,0,n*sizeof(double));
  for(size_t i=0;i<n;i++)head[i]=SIZE_MAX;
  bool breakdown=false;
  for(size_t i=0;i<n;i++){
   if((i&127)==0&&lab_stop_requested()){status=lab_result(LAB_CANCELLED,0,"incomplete factorization cancelled");goto done;}   /* a job's cancel or deadline; false on any other thread */
   size_t old=f->permutation[i];f->row[i]=f->entries;
   if(fixed&&fixed[old]){f->diagonal[i]=1;continue;}
   double diagonal=1+shift;size_t first=i;
   for(size_t q=a->row[old];q<a->row[old+1];q++){size_t j=a->col[q];if(inverse[j]<i&&(!fixed||!fixed[j])){w[inverse[j]]=a->value[q]*f->scale[old]*f->scale[j];if(inverse[j]<first)first=inverse[j];}}
   /* Left-looking LDL^T with absolute dropping in the unit-diagonal system.
      Column links visit prior rows only; index-based links survive realloc. */
   for(size_t j=first;j<i;j++){
    double v=w[j];w[j]=0;if(fabs(v)<drop||v==0)continue;
    double l=v/f->diagonal[j];
    for(size_t q=head[j];q!=SIZE_MAX;q=next[q])w[rows[q]]-=l*f->value[q]*f->diagonal[j];
    diagonal-=l*v;
    if(!reserve(f,limit,&next,&rows)){status=lab_result(f->entries==limit?LAB_LIMIT:LAB_OOM,0,"bounded incomplete factor storage exhausted");goto done;}
    size_t q=f->entries++;f->column[q]=(uint32_t)j;f->value[q]=l;rows[q]=(uint32_t)i;next[q]=head[j];head[j]=q;
   }
   if(!isfinite(diagonal)||diagonal<=1e-14){e->breakdown_row=old;breakdown=true;break;}
   f->diagonal[i]=diagonal;e->pivot_min=fmin(e->pivot_min,diagonal);e->pivot_max=fmax(e->pivot_max,diagonal);
  }
  if(!breakdown){if(!isfinite(e->diagonal_min))e->diagonal_min=e->scale_min=0;if(!isfinite(e->pivot_min))e->pivot_min=0;f->row[n]=f->entries;e->entries=f->entries;*out=f;f=NULL;status=lab_result(LAB_OK,0,"scaled RCM threshold incomplete LDLT ready");goto done;}
  shift=shift==0?1e-4:shift*10;if(shift>.1)break;
 }
 status=lab_result(LAB_FEM_SINGULAR,0,"bounded incomplete factor pivot retries exhausted");
 done:
 if(!isfinite(e->diagonal_min))e->diagonal_min=0;
 if(!isfinite(e->scale_min))e->scale_min=0;
 if(!isfinite(e->pivot_min))e->pivot_min=0;
 e->setup_seconds=lab_monotonic_seconds()-start;lab_spd_factor_destroy(f);free(inverse);free(rows);free(head);free(next);free(w);return status;
}
void lab_spd_factor_apply(LabSpdFactor *f,const double *rhs,double *out){
 double *z=f->work;
 for(size_t i=0;i<f->n;i++){size_t old=f->permutation[i];double v=rhs[old]*f->scale[old];for(size_t q=f->row[i];q<f->row[i+1];q++)v-=f->value[q]*z[f->column[q]];z[i]=v;}
 for(size_t i=0;i<f->n;i++)z[i]/=f->diagonal[i];
 for(size_t i=f->n;i-->0;)for(size_t q=f->row[i];q<f->row[i+1];q++)z[f->column[q]]-=f->value[q]*z[i];
 for(size_t i=0;i<f->n;i++){size_t old=f->permutation[i];out[old]=z[i]*f->scale[old];}
}

bool lab_spd_evidence_valid(const LabSpdEvidence *e){
 if(!e||e->attempt_count>4||e->ic_attempts>5||!isfinite(e->ic_shift)||e->ic_shift<0||e->ic_shift>.1||e->requested>4||e->selected>5||e->fallbacks>32||e->solves>100000||e->factor.attempts>5||(unsigned)e->pcg.outcome>6)return false;
 const LabSpdFactorEvidence *f=&e->factor;const LabPcgEvidence *p=&e->pcg;
 const double values[]={f->shift,f->drop_tolerance,f->diagonal_min,f->diagonal_max,f->scale_min,f->scale_max,f->pivot_min,f->pivot_max,f->setup_seconds,p->residual,p->initial_residual,p->best_residual};
 for(size_t i=0;i<sizeof values/sizeof *values;i++)if(!isfinite(values[i])||values[i]<0)return false;
 if(f->shift>.1||f->drop_tolerance>=1||f->diagonal_min>f->diagonal_max||f->scale_min>f->scale_max||f->pivot_min>f->pivot_max)return false;
 for(unsigned i=0;i<e->attempt_count;i++){const LabSpdAttempt *a=e->attempts+i;if(a->policy>5||a->outcome>6||!isfinite(a->shift)||a->shift<0||a->shift>.1||!isfinite(a->residual)||a->residual<0)return false;}
 return true;
}
