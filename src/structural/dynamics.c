#include "dynamics.h"
#include "internal.h"
#include "lab/platform.h"
#include "binary_stream.h"
#include "lab/parameters.h"
#include <fcntl.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

/* Phase 25B: Newmark average acceleration (gamma 1/2, beta 1/4: unconditionally stable, no numerical damping, second order) on the
   free DOFs of a linear structural model, with Rayleigh damping C = alpha M + beta K. K_eff = (1 + a1 beta) K + (a0 + a1 alpha) M is
   SPD for any dt > 0 and is factored once (AUTO: the direct Cholesky when it fits); every step is one solve with it. */
void lab_dynamic_result_destroy(LabDynamicResult *d){
 if(!d)return;
 free(d->time);free(d->load_factor);free(d->maximum_displacement);free(d->kinetic);free(d->strain);free(d->work);free(d->dissipated);free(d);
}
static double load_factor(const LabStructuralDynamic *d,double t){
 switch(d->function){
  case 0:return 1;
  case 1:return t>=d->duration?1:t/d->duration;
  case 2:return t<d->duration?sin(LAB_PI*t/d->duration):0;
  case 3:return t<d->duration?1:0;
  default:return sin(2*LAB_PI*t/d->period);
 }
}
static double dot(size_t n,const double *x,const double *y){double s=0;for(size_t i=0;i<n;i++)s+=x[i]*y[i];return s;}
/* y = M x on the free DOFs (fixed rows and columns excluded) */
static void mass_product(const LabSparse *mass,const double *lumped,const unsigned char *fixed,const double *x,double *y,size_t n){
 if(mass)lab_sparse_multiply(mass,x,y,fixed);else for(size_t i=0;i<n;i++)y[i]=fixed[i]?0:lumped[i]*x[i];
}
static bool copy_sparse(const LabSparse *a,LabSparse *b){
 memset(b,0,sizeof *b);b->n=a->n;b->nnz=a->nnz;b->row=malloc((a->n+1)*sizeof *b->row);b->col=malloc((a->nnz?a->nnz:1)*sizeof *b->col);b->value=malloc((a->nnz?a->nnz:1)*sizeof *b->value);b->diagonal=calloc(a->n?a->n:1,sizeof *b->diagonal);
 if(!b->row||!b->col||!b->value||!b->diagonal){lab_sparse_free(b);return false;}
 memcpy(b->row,a->row,(a->n+1)*sizeof *b->row);memcpy(b->col,a->col,a->nnz*sizeof *b->col);memcpy(b->value,a->value,a->nnz*sizeof *b->value);return true;
}
static size_t find(const LabSparse *a,size_t i,size_t j){
 size_t lo=a->row[i],hi=a->row[i+1];while(lo<hi){size_t mid=lo+(hi-lo)/2;if(a->col[mid]<j)lo=mid+1;else hi=mid;}
 return lo<a->row[i+1]&&a->col[lo]==j?lo:SIZE_MAX;
}
static void refresh_diagonal(LabSparse *a){for(size_t i=0;i<a->n;i++){size_t q=find(a,i,i);a->diagonal[i]=q==SIZE_MAX?0:a->value[q];}}
static LabResult prepare(LabSparseExecution *run,LabSparse *a,const unsigned char *fixed,const LabStructuralStudy *s){
 LabResult r=lab_sparse_execution_init(run,a,fixed,LAB_COMPUTE_CPU);if(r.code)return r;
 run->factor_limit=lab_structural_factor_limit(a->n,a->nnz);run->direct_bytes=lab_structural_solver_bytes(a->n,a->nnz);
 return lab_sparse_execution_strategy(run,s->preconditioner);
}
LabResult lab_dynamic_solve(LabStructuralResult *r,const LabSparse *k,const LabSparse *mass,const double *lumped,const unsigned char *fixed,const double *load,
                            const LabStructuralStudy *s,const LabStructuralDynamic *dyn,unsigned components,LabComputeCancel cancel,void *user){
 size_t n=k->n,steps=dyn->steps,nodes=components?n/components:0;
 if(!n||!components||(!mass&&!lumped))return lab_result(LAB_INVALID,s->id,"transient dynamics needs a stiffness and a mass");
 double start=lab_monotonic_seconds();
 const double gamma=.5,beta_n=.25,dt=dyn->dt,alpha=dyn->mass_damping,beta=dyn->stiffness_damping;
 const double a0=1/(beta_n*dt*dt),a1=gamma/(beta_n*dt),a2=1/(beta_n*dt),a3=1/(2*beta_n)-1,a4=gamma/beta_n-1,a5=dt/2*(gamma/beta_n-2),a6=dt*(1-gamma),a7=gamma*dt;
 LabResult status=lab_result(LAB_OOM,s->id,"transient dynamics workspace");
 LabSparse keff={0},mcopy={0};LabSparseExecution run={0},mrun={0};bool run_ready=false,mrun_ready=false;
 double *buffer=calloc(13*n,sizeof *buffer);LabDynamicResult *h=calloc(1,sizeof *h);
 if(!buffer||!h)goto done;
 double *u=buffer,*v=u+n,*acc=v+n,*un=acc+n,*vn=un+n,*an=vn+n,*f=an+n,*fn=f+n,*rhs=fn+n,*w1=rhs+n,*w2=w1+n,*t1=w2+n,*t2=t1+n;
 h->steps=steps+1;h->function=dyn->function;h->dt=dt;h->mass_damping=alpha;h->stiffness_damping=beta;
 h->time=calloc(h->steps,sizeof *h->time);h->load_factor=calloc(h->steps,sizeof(double));h->maximum_displacement=calloc(h->steps,sizeof(double));
 h->kinetic=calloc(h->steps,sizeof(double));h->strain=calloc(h->steps,sizeof(double));h->work=calloc(h->steps,sizeof(double));h->dissipated=calloc(h->steps,sizeof(double));
 if(!h->time||!h->load_factor||!h->maximum_displacement||!h->kinetic||!h->strain||!h->work||!h->dissipated)goto done;
 /* K_eff on the pattern of K: the mass must not reach outside it */
 if(!copy_sparse(k,&keff))goto done;
 for(size_t q=0;q<keff.nnz;q++)keff.value[q]*=1+a1*beta;
 double cm=a0+a1*alpha;
 if(mass){for(size_t i=0;i<n;i++)for(size_t q=mass->row[i];q<mass->row[i+1];q++){size_t at=find(&keff,i,mass->col[q]);if(at==SIZE_MAX){status=lab_result(LAB_INVARIANT,s->id,"mass entry outside the stiffness pattern");goto done;}keff.value[at]+=cm*mass->value[q];}}
 else for(size_t i=0;i<n;i++){size_t at=find(&keff,i,i);if(at==SIZE_MAX){status=lab_result(LAB_INVARIANT,s->id,"stiffness without diagonal");goto done;}keff.value[at]+=cm*lumped[i];}
 refresh_diagonal(&keff);
 status=prepare(&run,&keff,fixed,s);run_ready=true;if(status.code)goto done;
 h->factor_seconds=lab_monotonic_seconds()-start;
 /* initial state: at rest, M a(0) = f(0) F */
 double f0=load_factor(dyn,0);
 for(size_t i=0;i<n;i++)f[i]=fixed[i]?0:f0*load[i];
 if(f0!=0){
  if(mass){if(!copy_sparse(mass,&mcopy))goto done;refresh_diagonal(&mcopy);status=prepare(&mrun,&mcopy,fixed,s);mrun_ready=true;if(status.code)goto done;
   unsigned it;double res;status=lab_sparse_execution_solve(&mrun,f,acc,s->tolerance,s->iterations,&it,&res);if(status.code)goto done;h->solver_iterations+=it;}
  else for(size_t i=0;i<n;i++)acc[i]=fixed[i]||lumped[i]<=0?0:f[i]/lumped[i];
 }
 double peak=0,scale=0,residual=0;
 for(size_t step=0;step<=steps;step++){
  if(step){
   if(cancel&&cancel(user)){status=lab_result(LAB_CANCELLED,s->id,"transient dynamics cancelled");goto done;}
   double t=(double)step*dt,fl=load_factor(dyn,t);
   for(size_t i=0;i<n;i++){fn[i]=fixed[i]?0:fl*load[i];w1[i]=a0*u[i]+a2*v[i]+a3*acc[i];w2[i]=a1*u[i]+a4*v[i]+a5*acc[i];t1[i]=w1[i]+alpha*w2[i];}
   mass_product(mass,lumped,fixed,t1,t2,n);lab_sparse_multiply(k,w2,rhs,fixed);
   for(size_t i=0;i<n;i++){rhs[i]=fixed[i]?0:fn[i]+t2[i]+beta*rhs[i];un[i]=u[i];}
   unsigned it;double res;status=lab_sparse_execution_solve(&run,rhs,un,s->tolerance,s->iterations,&it,&res);if(status.code)goto done;
   h->solver_iterations+=it;if(res>r->diagnostics.residual)r->diagnostics.residual=res;
   for(size_t i=0;i<n;i++){if(fixed[i]){un[i]=vn[i]=an[i]=0;continue;}an[i]=a0*(un[i]-u[i])-a2*v[i]-a3*acc[i];vn[i]=v[i]+a6*acc[i]+a7*an[i];}
   /* midpoint energy accounting: work of the mean load, dissipation of the mean velocity */
   double work=0;for(size_t i=0;i<n;i++){work+=.5*(f[i]+fn[i])*(un[i]-u[i]);t1[i]=.5*(v[i]+vn[i]);}
   mass_product(mass,lumped,fixed,t1,t2,n);lab_sparse_multiply(k,t1,rhs,fixed);double diss=0;for(size_t i=0;i<n;i++)diss+=t1[i]*(alpha*t2[i]+beta*rhs[i]);
   h->work[step]=h->work[step-1]+work;h->dissipated[step]=h->dissipated[step-1]+dt*diss;
   memcpy(u,un,n*sizeof *u);memcpy(v,vn,n*sizeof *v);memcpy(acc,an,n*sizeof *acc);memcpy(f,fn,n*sizeof *f);
   h->time[step]=t;h->load_factor[step]=fl;
  }else h->load_factor[0]=f0;
  mass_product(mass,lumped,fixed,v,t2,n);lab_sparse_multiply(k,u,rhs,fixed);
  h->kinetic[step]=.5*dot(n,v,t2);h->strain[step]=.5*dot(n,u,rhs);
  double largest=0;for(size_t node=0;node<nodes;node++){double m2=0;for(unsigned c=0;c<3&&c<components;c++){double x=u[node*components+c];m2+=x*x;}if(m2>largest)largest=m2;}
  largest=sqrt(largest);h->maximum_displacement[step]=largest;
  if(largest>peak||step==0){peak=largest;h->peak_step=(unsigned)step;h->peak_time=h->time[step];memcpy(r->displacement,u,n*sizeof *u);}
  double total=h->kinetic[step]+h->strain[step];if(total>scale)scale=total;if(h->work[step]>scale)scale=h->work[step];
  double gap=fabs(h->work[step]-total-h->dissipated[step]);if(gap>residual)residual=gap;
 }
 h->peak_displacement=peak;h->energy_residual=scale>0?residual/scale:0;h->step_seconds=lab_monotonic_seconds()-start-h->factor_seconds;
 r->diagnostics.iterations=h->solver_iterations;
 /* the reported load is that of the peak step, so reactions and the equilibrium check refer to the same instant (inertia and damping
    forces are not loads: the equilibrium residual of a dynamic peak measures them) */
 for(size_t i=0;i<n;i++)r->force[i]*=h->load_factor[h->peak_step];
 r->dynamic=h;h=NULL;r->solver=run.evidence;status=lab_result(LAB_OK,s->id,"transient dynamics complete");
 done:
 if(run_ready)lab_sparse_execution_free(&run);
 if(mrun_ready)lab_sparse_execution_free(&mrun);
 lab_sparse_free(&keff);lab_sparse_free(&mcopy);free(buffer);lab_dynamic_result_destroy(h);
 return status;
}

/* ---- storage: dynamic.bin next to the result, a checksummed binary payload ---- */
static void payload(LabBinaryStream *s,LabDynamicResult *d){
 uint64_t steps=d->steps;lab_binary_word(s,&steps);if(s->read){if(steps<1||steps>100001){s->ok=false;return;}d->steps=(size_t)steps;}
 uint64_t words[3]={d->function,d->peak_step,d->solver_iterations};for(int i=0;i<3;i++)lab_binary_word(s,words+i);
 if(s->read){if(words[0]>4||words[1]>=steps||words[2]>UINT32_MAX){s->ok=false;return;}d->function=(unsigned)words[0];d->peak_step=(unsigned)words[1];d->solver_iterations=(unsigned)words[2];}
 double *scalars[]={&d->dt,&d->mass_damping,&d->stiffness_damping,&d->peak_time,&d->peak_displacement,&d->energy_residual,&d->factor_seconds,&d->step_seconds};
 for(size_t i=0;i<sizeof scalars/sizeof *scalars;i++)lab_binary_real(s,scalars[i]);
 double **series[]={&d->time,&d->load_factor,&d->maximum_displacement,&d->kinetic,&d->strain,&d->work,&d->dissipated};
 for(size_t k=0;k<sizeof series/sizeof *series;k++){
  if(s->read){*series[k]=calloc(d->steps,sizeof(double));if(!*series[k]){s->ok=false;return;}}
  for(size_t i=0;i<d->steps&&s->ok;i++)lab_binary_real(s,*series[k]+i);
 }
}
LabResult lab_dynamic_store(const LabStructuralResult *r,const char *directory){
 if(!r->dynamic)return lab_result(LAB_OK,r->study,"no transient history");
 char path[LAB_PATH_CAP];if(!lab_path_join(path,sizeof path,directory,"dynamic.bin"))return lab_result(LAB_INVALID,r->study,"dynamic result path too long");
 int fd=open(path,O_WRONLY|O_CREAT|O_EXCL|O_NOFOLLOW,0600);if(fd<0)return lab_result(LAB_IO,r->study,"dynamic payload creation failed");
 FILE *file=fdopen(fd,"wb");if(!file){close(fd);return lab_result(LAB_IO,r->study,"dynamic payload stream failed");}
 LabBinaryStream s={file,false,true,UINT64_C(14695981039346656037),false};if(fwrite("LABDY001",1,8,file)!=8)s.ok=false;
 LabDynamicResult copy=*r->dynamic;payload(&s,&copy);uint64_t checksum=s.hash;lab_binary_word(&s,&checksum);
 if(fflush(file)||lab_sync_file(fd))s.ok=false;
 if(fclose(file))s.ok=false;
 return lab_result(s.ok?LAB_OK:LAB_IO,r->study,s.ok?"dynamic payload stored":"dynamic payload write failed");
}
LabResult lab_dynamic_load(LabStructuralResult *r,const char *directory){
 const LabStructuralStudy *study=lab_structural_study(lab_project(r->definition),r->study);
 if(!study||study->type!=4)return lab_result(LAB_OK,r->study,"not a transient result");
 char path[LAB_PATH_CAP];if(!lab_path_join(path,sizeof path,directory,"dynamic.bin"))return lab_result(LAB_INVALID,r->study,"dynamic result path too long");
 FILE *file=fopen(path,"rb");if(!file)return lab_result(LAB_IO,r->study,"missing transient history payload");
 char magic[8];bool ok=fread(magic,1,8,file)==8&&!memcmp(magic,"LABDY001",8);
 if(!ok){fclose(file);return lab_result(LAB_RESULT_FORMAT_UNSUPPORTED,r->study,"supported dynamic payload: LABDY001");}
 LabDynamicResult *d=calloc(1,sizeof *d);if(!d){fclose(file);return lab_result(LAB_OOM,r->study,"dynamic history");}
 LabBinaryStream s={file,true,true,UINT64_C(14695981039346656037),false};payload(&s,d);uint64_t expected=s.hash,checksum=0;
 if(s.ok){lab_binary_word(&s,&checksum);if(checksum!=expected)s.ok=false;}
 if(fgetc(file)!=EOF||ferror(file))s.ok=false;
 fclose(file);
 if(!s.ok){lab_dynamic_result_destroy(d);return lab_result(LAB_MALFORMED,r->study,"dynamic payload corrupt");}
 r->dynamic=d;return lab_result(LAB_OK,r->study,"dynamic history loaded");
}
