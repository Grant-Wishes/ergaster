#if defined(__APPLE__)&&!defined(_DARWIN_C_SOURCE)
#define _DARWIN_C_SOURCE /* sysconf(_SC_NPROCESSORS_ONLN) */
#endif
#include "lab/cholesky.h"
#include "lab/stop.h"
#include "lab/platform.h"
#include "internal.h"
#include <math.h>
#include <pthread.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

/* Phase 25B sparse direct Cholesky, see lab/cholesky.h. Numbering: "free" = index among the free DOFs (original order),
   "position" = place in the elimination order. Supervariables (sv) are runs of consecutive free DOFs with the same pattern. */
#define PANEL 64      /* dense column block: fixes the summation order of every entry */
#define LEAF 32       /* nested dissection keeps subsets of at most this many supervariables in one piece */
#define CHUNK 32      /* columns per task of a parallel trailing update */
#define PARALLEL_WIDTH 256
#define PIVOT_FLOOR 1e-14
#define NONE UINT32_MAX
/* x86-64 (3 Dec 2026). The default x86-64 target is SSE2: two doubles per vector, while ARM's NEON baseline has the same width as the hardware. On
   gcc for x86-64 Linux the dense kernels below are also compiled for AVX2 and AVX-512 and the loader picks the widest the processor has (an ifunc).
   Bitwise the same result on every path: the kernels only vectorize independent rows of a tile, each entry keeps its own operations in its own
   order, and -ffp-contract=off keeps multiply and add apart (no fused multiply-add on any path). Elsewhere (clang, the Mac, aarch64) a no-op. */
#if defined(__x86_64__)&&defined(__linux__)&&defined(__GNUC__)&&!defined(__clang__)
#define LAB_VECTOR_CLONES __attribute__((target_clones("avx512f","avx2","default")))
#else
#define LAB_VECTOR_CLONES
#endif

typedef struct {size_t ncols,nrows,offset,rows,parent;} Super;   /* offset: into value (nrows x ncols, column-major); rows: into rowpool */
struct LabCholesky {
 size_t n,nf,count;
 uint32_t *position,*dof;   /* original DOF -> position (NONE when fixed); position -> original DOF */
 double *scale;             /* per position, 1/sqrt(a_ii) */
 Super *s;size_t *post;     /* supernodes and their postorder */
 uint32_t *rowpool;double *value,*work;
};

static LabResult fail(LabCode code,const char *message){return lab_result(code,0,message);}
unsigned lab_cholesky_default_threads(void){unsigned c=lab_available_cpus();return c>16?16:c;}   /* the affinity mask and the cgroup quota, not the host (lab_available_cpus) */

void lab_cholesky_destroy(LabCholesky *f){
 if(!f)return;
 free(f->position);free(f->dof);free(f->scale);free(f->s);free(f->post);free(f->rowpool);free(f->value);free(f->work);free(f);
}

/* ---- a small thread pool: run task(arg,i,worker) for i in [0,count), the caller being worker 0 ---- */
typedef void (*PoolTask)(void *arg,size_t index,unsigned worker);
typedef struct Pool Pool;
typedef struct {Pool *pool;unsigned worker;} Seat;
struct Pool {unsigned threads;pthread_t *thread;Seat *seat;pthread_mutex_t mutex;pthread_cond_t start,finish;unsigned long generation;unsigned busy;bool quit;PoolTask task;void *arg;size_t count;atomic_size_t next;};
static void pool_drain(Pool *p,unsigned worker){for(;;){size_t i=atomic_fetch_add(&p->next,1);if(i>=p->count)return;p->task(p->arg,i,worker);}}
static void *pool_main(void *user){
 Seat *seat=user;Pool *p=seat->pool;unsigned long seen=0;
 pthread_mutex_lock(&p->mutex);
 for(;;){
  while(!p->quit&&p->generation==seen)pthread_cond_wait(&p->start,&p->mutex);
  if(p->quit)break;
  seen=p->generation;pthread_mutex_unlock(&p->mutex);
  pool_drain(p,seat->worker);
  pthread_mutex_lock(&p->mutex);if(--p->busy==0)pthread_cond_signal(&p->finish);
 }
 pthread_mutex_unlock(&p->mutex);return NULL;
}
static void pool_run(Pool *p,PoolTask task,void *arg,size_t count){
 if(p->threads<=1||count<=1){for(size_t i=0;i<count;i++)task(arg,i,0);return;}
 pthread_mutex_lock(&p->mutex);p->task=task;p->arg=arg;p->count=count;atomic_store(&p->next,0);p->busy=p->threads-1;p->generation++;
 pthread_cond_broadcast(&p->start);pthread_mutex_unlock(&p->mutex);
 pool_drain(p,0);
 pthread_mutex_lock(&p->mutex);while(p->busy)pthread_cond_wait(&p->finish,&p->mutex);pthread_mutex_unlock(&p->mutex);
}
static void pool_open(Pool *p,unsigned threads){
 memset(p,0,sizeof *p);p->threads=1;atomic_init(&p->next,0);
 pthread_mutex_init(&p->mutex,NULL);pthread_cond_init(&p->start,NULL);pthread_cond_init(&p->finish,NULL);
 if(threads<=1)return;
 p->thread=calloc(threads,sizeof *p->thread);p->seat=calloc(threads,sizeof *p->seat);if(!p->thread||!p->seat)return;
 for(unsigned w=1;w<threads;w++){p->seat[w]=(Seat){p,w};if(pthread_create(p->thread+w,NULL,pool_main,p->seat+w))break;p->threads=w+1;}
}
static void pool_close(Pool *p){
 pthread_mutex_lock(&p->mutex);p->quit=true;pthread_cond_broadcast(&p->start);pthread_mutex_unlock(&p->mutex);
 for(unsigned w=1;w<p->threads;w++)pthread_join(p->thread[w],NULL);
 free(p->thread);free(p->seat);pthread_mutex_destroy(&p->mutex);pthread_cond_destroy(&p->start);pthread_cond_destroy(&p->finish);
}

/* ---- nested dissection of the supervariable graph (gptr/gadj), in place on seq ---- */
typedef struct {
 size_t N;const size_t *gptr;const uint32_t *gadj;
 uint32_t *seq,*tmp,*queue,*inset,*seen,*level;size_t *count;uint32_t set_stamp,seen_stamp;
} Dissect;
/* Breadth-first search inside the current subset; queue gets the visited vertices in order, level their depth. */
static size_t bfs(Dissect *d,uint32_t root,uint32_t *depth){
 uint32_t stamp=++d->seen_stamp;size_t head=0,tail=0;d->queue[tail++]=root;d->seen[root]=stamp;d->level[root]=0;uint32_t deepest=0;
 while(head<tail){
  uint32_t v=d->queue[head++];
  for(size_t q=d->gptr[v];q<d->gptr[v+1];q++){uint32_t u=d->gadj[q];if(d->inset[u]!=d->set_stamp||d->seen[u]==stamp)continue;d->seen[u]=stamp;d->level[u]=d->level[v]+1;if(d->level[u]>deepest)deepest=d->level[u];d->queue[tail++]=u;}
 }
 *depth=deepest;return tail;
}
static bool dissect(Dissect *d){
 size_t N=d->N,top=0;size_t (*todo)[2]=malloc((N+1)*sizeof *todo);if(!todo)return false;
 for(size_t i=0;i<N;i++)d->seq[i]=(uint32_t)i;
 if(N)todo[top][0]=0,todo[top][1]=N,top++;
 while(top){
  top--;size_t lo=todo[top][0],hi=todo[top][1],m=hi-lo;
  if(m<=LEAF)continue;
  d->set_stamp++;for(size_t t=lo;t<hi;t++)d->inset[d->seq[t]]=d->set_stamp;
  uint32_t depth;size_t reached=bfs(d,d->seq[lo],&depth);
  if(reached<m){ /* not connected: the component reached first, then the rest in its order */
   memcpy(d->tmp,d->queue,reached*sizeof *d->tmp);size_t at=reached;
   for(size_t t=lo;t<hi;t++)if(d->seen[d->seq[t]]!=d->seen_stamp)d->tmp[at++]=d->seq[t];
   memcpy(d->seq+lo,d->tmp,m*sizeof *d->tmp);
   todo[top][0]=lo;todo[top][1]=lo+reached;top++;todo[top][0]=lo+reached;todo[top][1]=hi;top++;continue;
  }
  /* pseudo-peripheral root: the lowest-degree vertex of the deepest level, while the depth grows */
  uint32_t root=d->seq[lo];
  for(int round=0;round<8;round++){
   uint32_t best=NONE;size_t degree=SIZE_MAX;
   for(size_t t=0;t<m;t++){uint32_t v=d->queue[t];if(d->level[v]==depth){size_t g=d->gptr[v+1]-d->gptr[v];if(g<degree){degree=g;best=v;}}}
   uint32_t deeper;bfs(d,best,&deeper);
   if(deeper>depth){root=best;depth=deeper;continue;}
   bfs(d,root,&depth);break;
  }
  size_t levels=(size_t)depth+1;
  if(levels<3)continue;  /* a dense cluster: no level separates it */
  memset(d->count,0,levels*sizeof *d->count);for(size_t t=0;t<m;t++)d->count[d->level[d->queue[t]]]++;
  /* the separator level: the smallest one that leaves 30-70 % on either side, else the median level */
  size_t cut=1,before=0,best=SIZE_MAX;
  for(size_t l=0;l<levels;l++){if(before+d->count[l]>m/2){cut=l;break;}before+=d->count[l];}
  before=0;
  for(size_t l=0;l<levels;l++){
   if(l>=1&&l+1<levels&&10*before>=3*m&&10*(before+d->count[l])<=7*m&&(best==SIZE_MAX||d->count[l]<d->count[best]))best=l;
   before+=d->count[l];
  }
  if(best!=SIZE_MAX)cut=best;
  if(cut<1)cut=1;
  if(cut>levels-2)cut=levels-2;
  /* a separator vertex with no neighbour beyond the cut does not separate anything: it joins the near side */
  size_t near=0,far=0,sep=0;
  for(size_t t=0;t<m;t++){
   uint32_t v=d->queue[t],l=d->level[v];
   if(l==cut){bool needed=false;for(size_t q=d->gptr[v];q<d->gptr[v+1]&&!needed;q++){uint32_t u=d->gadj[q];needed=d->inset[u]==d->set_stamp&&d->level[u]==cut+1;}if(!needed)l=cut-1;else{sep++;continue;}}
   if(l<cut)near++;else far++;
  }
  size_t a=0,b=near,c=near+far;
  for(size_t t=0;t<m;t++){
   uint32_t v=d->queue[t],l=d->level[v];
   if(l==cut){bool needed=false;for(size_t q=d->gptr[v];q<d->gptr[v+1]&&!needed;q++){uint32_t u=d->gadj[q];needed=d->inset[u]==d->set_stamp&&d->level[u]==cut+1;}if(needed){d->tmp[c++]=v;continue;}d->tmp[a++]=v;continue;}
   if(l<cut)d->tmp[a++]=v;else d->tmp[b++]=v;
  }
  memcpy(d->seq+lo,d->tmp,m*sizeof *d->tmp);(void)sep;
  todo[top][0]=lo;todo[top][1]=lo+near;top++;todo[top][0]=lo+near;todo[top][1]=lo+near+far;top++;
 }
 free(todo);return true;
}

/* ---- numeric ---- */
typedef struct {
 LabCholesky *f;const LabSparse *a;Pool *pool;
 double **update;size_t *child,*sibling;      /* update matrix of each supernode until its parent consumes it; children lists, ascending */
 uint32_t *map;                               /* threads x nf: position -> local row of the front being assembled */
 double *pivot_min,*pivot_max;                /* per worker */
 const size_t *subtree,*first,*place;size_t subtrees; /* subtree roots for the parallel phase; first/place: postorder range of each supernode */
 atomic_int failed;pthread_mutex_t error;size_t breakdown;
} Factor;
typedef struct {double *F;size_t m,b0,bw,c0;} Trailing;
/* Trailing update of columns [c_begin, c_end) by the panel columns [b0, b0+bw): F(i,c) -= sum_j F(i,j) F(c,j), i >= c.
   Register tiles of 8 rows x 4 columns accumulate the panel sum in j order, then subtract it once: every entry gets the same
   operations in the same order whatever the column chunk, the row block or the thread that computes it.
   Rows go in blocks of ROW_BLOCK (3 Dec 2026): the panel rows of a block (256 x 64 doubles, 128 KiB) stay in cache while every
   column tile of the chunk uses them. Before, each 4-column tile streamed the whole panel (m x 64) from memory, which held the
   factor at about 63 GFLOPS whatever the core count (8 x86 cores with AVX-512 and the 20 cores of the GB10 alike). The tiles
   only change which entries are computed together, never the operations of an entry, so the factor is bitwise unchanged. */
#define TILE_ROWS 8
#define TILE_COLS 4
#define ROW_BLOCK 256
LAB_VECTOR_CLONES static void trailing_columns(double *F,size_t m,size_t b0,size_t bw,size_t c_begin,size_t c_end){
 for(size_t r0=c_begin;r0<m;r0+=ROW_BLOCK){
  size_t r1=m-r0<ROW_BLOCK?m:r0+ROW_BLOCK;
  for(size_t c=c_begin;c<c_end&&c<r1;c+=TILE_COLS){
   size_t nc=c_end-c<TILE_COLS?c_end-c:TILE_COLS;
   for(size_t i0=c>r0?c:r0;i0<r1;i0+=TILE_ROWS){
    size_t nr=r1-i0<TILE_ROWS?r1-i0:TILE_ROWS;double acc[TILE_COLS][TILE_ROWS]={{0}};
    if(nr==TILE_ROWS&&nc==TILE_COLS){
     for(size_t j=b0;j<b0+bw;j++){
      const double *fj=F+j*m;double t0=fj[c],t1=fj[c+1],t2=fj[c+2],t3=fj[c+3];
      for(size_t r=0;r<TILE_ROWS;r++){double f=fj[i0+r];acc[0][r]+=f*t0;acc[1][r]+=f*t1;acc[2][r]+=f*t2;acc[3][r]+=f*t3;}
     }
    }else{
     for(size_t j=b0;j<b0+bw;j++){const double *fj=F+j*m;for(size_t q=0;q<nc;q++){double tq=fj[c+q];for(size_t r=0;r<nr;r++)acc[q][r]+=fj[i0+r]*tq;}}
    }
    for(size_t q=0;q<nc;q++){double *fc=F+(c+q)*m;for(size_t r=0;r<nr;r++)if(i0+r>=c+q)fc[i0+r]-=acc[q][r];}
   }
  }
 }
}
static void trailing_task(void *arg,size_t index,unsigned worker){
 (void)worker;Trailing *t=arg;size_t begin=t->c0+index*CHUNK,end=begin+CHUNK<t->m?begin+CHUNK:t->m;trailing_columns(t->F,t->m,t->b0,t->bw,begin,end);
}
/* The panel rows [r_begin, r_end) below the panel's diagonal block (3 Dec 2026). Their entries depend only on the finished diagonal block
   (the multipliers F(j,jj) and the pivots F(j,j)), so row chunks are independent: near the root they run on the pool. Every entry gets
   the operations of the column-by-column loop it replaces, in the same order (subtract jj = b0..j-1, skipping a zero multiplier, then
   divide by the pivot): the factor is bitwise unchanged. A chunk of 256 rows x 64 columns (128 KiB) also stays in cache. */
#define ROW_CHUNK 256
LAB_VECTOR_CLONES static void panel_rows(double *F,size_t m,size_t b0,size_t bw,size_t r_begin,size_t r_end){
 for(size_t j=b0;j<b0+bw;j++){
  double *fj=F+j*m;
  for(size_t jj=b0;jj<j;jj++){double t=F[jj*m+j];if(t==0)continue;const double *fk=F+jj*m;for(size_t i=r_begin;i<r_end;i++)fj[i]-=fk[i]*t;}
  double d=fj[j];for(size_t i=r_begin;i<r_end;i++)fj[i]/=d;
 }
}
typedef struct {double *F;size_t m,b0,bw,r0;} PanelRows;
static void panel_task(void *arg,size_t index,unsigned worker){
 (void)worker;PanelRows *t=arg;size_t begin=t->r0+index*ROW_CHUNK,end=begin+ROW_CHUNK<t->m?begin+ROW_CHUNK:t->m;panel_rows(t->F,t->m,t->b0,t->bw,begin,end);
}
/* Partial Cholesky of the m x m front: its first k columns become L, the trailing block the update matrix. */
static bool partial(Factor *x,double *F,size_t m,size_t k,unsigned worker,bool parallel,size_t *bad){
 for(size_t b0=0;b0<k;b0+=PANEL){
  size_t bw=k-b0<PANEL?k-b0:PANEL,e=b0+bw;
  for(size_t j=b0;j<e;j++){ /* the diagonal block: rows j..e-1 of the panel columns, the pivots */
   double *fj=F+j*m;
   for(size_t jj=b0;jj<j;jj++){double t=F[jj*m+j];if(t==0)continue;const double *fk=F+jj*m;for(size_t i=j;i<e;i++)fj[i]-=fk[i]*t;}
   double d=fj[j];if(!isfinite(d)||d<=PIVOT_FLOOR){*bad=j;return false;}
   if(d<x->pivot_min[worker])x->pivot_min[worker]=d;
   if(d>x->pivot_max[worker])x->pivot_max[worker]=d;
   d=sqrt(d);fj[j]=d;for(size_t i=j+1;i<e;i++)fj[i]/=d;
  }
  if(e<m){ /* the panel rows below it */
   if(parallel&&x->pool->threads>1&&m-e>=PARALLEL_WIDTH){PanelRows t={F,m,b0,bw,e};pool_run(x->pool,panel_task,&t,(m-e+ROW_CHUNK-1)/ROW_CHUNK);}
   else panel_rows(F,m,b0,bw,e,m);
  }
  size_t c0=e;if(c0>=m)continue;
  if(parallel&&x->pool->threads>1&&m-c0>=PARALLEL_WIDTH){Trailing t={F,m,b0,bw,c0};pool_run(x->pool,trailing_task,&t,(m-c0+CHUNK-1)/CHUNK);}
  else trailing_columns(F,m,b0,bw,c0,m);
 }
 return true;
}
static void set_failure(Factor *x,int code,size_t breakdown){
 pthread_mutex_lock(&x->error);int expected=0;if(atomic_compare_exchange_strong(&x->failed,&expected,code))x->breakdown=breakdown;pthread_mutex_unlock(&x->error);
}
/* Extend-add of one child's update matrix into the front (3 Dec 2026: near the root its columns go to the pool). Column jj of the child
   lands in its own column of the front, so columns are independent; the children stay in ascending order, so every entry receives
   its contributions in the same order as before and the front is bitwise unchanged. */
typedef struct {double *F;size_t m,nb;const uint32_t *map,*below;const double *U;} ExtendAdd;
static void extend_columns(const ExtendAdd *e,size_t begin,size_t end){
 for(size_t jj=begin;jj<end;jj++){double *fc=e->F+(size_t)e->map[e->below[jj]]*e->m;const double *uc=e->U+jj*e->nb;for(size_t ii=jj;ii<e->nb;ii++)fc[e->map[e->below[ii]]]+=uc[ii];}
}
static void extend_task(void *arg,size_t index,unsigned worker){
 (void)worker;const ExtendAdd *e=arg;size_t begin=index*CHUNK,end=begin+CHUNK<e->nb?begin+CHUNK:e->nb;extend_columns(e,begin,end);
}
static void factor_supernode(Factor *x,size_t s,unsigned worker,bool parallel){
 LabCholesky *f=x->f;const LabSparse *a=x->a;const Super *S=f->s+s;size_t m=S->nrows,k=S->ncols;const uint32_t *rows=f->rowpool+S->rows;uint32_t *map=x->map+(size_t)worker*f->nf;
 double *F=calloc(m*m,sizeof *F);if(!F){set_failure(x,LAB_OOM,SIZE_MAX);return;}
 for(size_t i=0;i<m;i++)map[rows[i]]=(uint32_t)i;
 for(size_t c=0;c<k;c++){ /* the scaled entries of A on and below the diagonal of these columns */
  uint32_t p=rows[c];size_t o=f->dof[p];double sp=f->scale[p];
  for(size_t q=a->row[o];q<a->row[o+1];q++){uint32_t pq=f->position[a->col[q]];if(pq==NONE||pq<p)continue;F[c*m+map[pq]]+=a->value[q]*sp*f->scale[pq];}
 }
 for(size_t c=x->child[s];c!=SIZE_MAX;c=x->sibling[c]){ /* extend-add of the children's update matrices, ascending */
  const Super *C=f->s+c;size_t nb=C->nrows-C->ncols;const uint32_t *below=f->rowpool+C->rows+C->ncols;double *U=x->update[c];
  ExtendAdd e={F,m,nb,map,below,U};
  if(parallel&&x->pool->threads>1&&nb>=PARALLEL_WIDTH)pool_run(x->pool,extend_task,&e,(nb+CHUNK-1)/CHUNK);else extend_columns(&e,0,nb);
  free(U);x->update[c]=NULL;
 }
 size_t bad=0;
 if(!partial(x,F,m,k,worker,parallel,&bad)){free(F);set_failure(x,LAB_FEM_SINGULAR,f->dof[rows[bad]]);return;}
 memcpy(f->value+S->offset,F,m*k*sizeof *F);
 size_t nb=m-k;
 if(nb){
  double *U=malloc(nb*nb*sizeof *U);if(!U){free(F);set_failure(x,LAB_OOM,SIZE_MAX);return;}
  for(size_t jj=0;jj<nb;jj++)memcpy(U+jj*nb+jj,F+(k+jj)*m+k+jj,(nb-jj)*sizeof *U);
  x->update[s]=U;
 }
 free(F);
}
static void subtree_task(void *arg,size_t index,unsigned worker){
 Factor *x=arg;size_t r=x->subtree[index];
 for(size_t t=x->first[r];t<=x->place[r];t++){
  if(atomic_load(&x->failed))return;
  if(worker==0&&lab_stop_requested()){set_failure(x,LAB_CANCELLED,SIZE_MAX);return;}
  factor_supernode(x,x->f->post[t],worker,false);
 }
}

/* ---- create: free system, supervariables, order, symbolic, estimate, numeric ---- */
static int cmp_u32(const void *a,const void *b){uint32_t x=*(const uint32_t *)a,y=*(const uint32_t *)b;return x<y?-1:x>y;}
typedef struct {uint32_t *data;size_t used,capacity;double limit;bool refused;} Pool32;
static bool push32(Pool32 *p,uint32_t v){
 if(p->used==p->capacity){
  size_t grown=p->capacity?p->capacity*2:4096;
  if(p->limit>0&&(double)grown*sizeof *p->data>p->limit){p->refused=true;return false;}
  uint32_t *data=realloc(p->data,grown*sizeof *data);if(!data)return false;p->data=data;p->capacity=grown;
 }
 p->data[p->used++]=v;return true;
}
#define ALLOC(ptr,count) ((ptr)=malloc(((count)?(count):1)*sizeof *(ptr)))
/* Doubles of a dense m x m front (calloc) or update matrix (malloc) that occupy memory. Both are written on and below the
   diagonal only. A block above glibc's largest mmap threshold (32 MiB) is mapped on demand, so its untouched upper part
   costs nothing: the lower triangle plus one page per column. A smaller one may come from heap memory that is already
   resident (and calloc clears all of it): the full square. */
static double resident(double m,double page){
 double square=m*m;if(8*square<=33554432.0)return square;
 double held=m*(m+1)/2+page*m;return held<square?held:square;
}
LabResult lab_cholesky_create(const LabSparse *a,const unsigned char *fixed,double memory_limit,double flop_limit,unsigned threads,LabCholesky **out,LabCholeskyEvidence *e){
 if(!out||!e)return fail(LAB_INVALID,"Cholesky output and evidence required");
 *out=NULL;memset(e,0,sizeof *e);e->breakdown_dof=SIZE_MAX;
 if(!a||!a->row||(a->n&&(!a->col||!a->value||!a->diagonal))||a->n>=UINT32_MAX||!(memory_limit>=0)||!(flop_limit>=0))return fail(LAB_INVALID,"Cholesky needs a CSR matrix below 2^32 rows and nonnegative limits");
 if(!threads)threads=lab_cholesky_default_threads();
 double t0=lab_monotonic_seconds(),t1=t0;
 LabResult status=fail(LAB_OOM,"Cholesky workspace");
 size_t n=a->n,nf=0,N=0,count=0,subtrees=0;double entries=0,rowtotal=0,flops=0,held=0;
 long page_bytes=sysconf(_SC_PAGESIZE);double page=page_bytes>0?(double)page_bytes/8:2048;
 uint32_t *free_of=NULL,*fdof=NULL,*sv_of=NULL,*svfirst=NULL,*gadj=NULL,*pos=NULL,*parent=NULL,*anc=NULL,*mark=NULL,*svpos=NULL,*sn_of=NULL;
 size_t *gptr=NULL,*sptr=NULL,*head=NULL,*next=NULL,*first=NULL,*place=NULL,*child=NULL,*sibling=NULL,*subtree=NULL,*stack=NULL;
 double *peak=NULL,*work=NULL,*filled=NULL,**update=NULL,*pmin=NULL,*pmax=NULL;unsigned char *top_node=NULL;
 Pool32 spool={.limit=memory_limit};Dissect d={0};Factor x={0};Pool pool;bool pool_opened=false;
 LabCholesky *f=calloc(1,sizeof *f);if(!f)goto done;
 f->n=n;ALLOC(f->position,n);free_of=f->position;if(!free_of)goto done;
 /* free DOFs; free_of holds the free index until the positions replace it */
 for(size_t i=0;i<n;i++){
  if(fixed&&fixed[i]){free_of[i]=NONE;continue;}
  if(!isfinite(a->diagonal[i])||a->diagonal[i]<=0){e->breakdown_dof=i;status=fail(LAB_FEM_SINGULAR,"nonpositive diagonal: the free block is not SPD");goto done;}
  free_of[i]=(uint32_t)nf++;
 }
 f->nf=nf;e->free_dofs=nf;
 ALLOC(fdof,nf);ALLOC(sv_of,nf);ALLOC(svfirst,nf+1);if(!fdof||!sv_of||!svfirst)goto done;
 for(size_t i=0,k=0;i<n;i++)if(free_of[i]!=NONE)fdof[k++]=(uint32_t)i;
 /* supervariables: consecutive free DOFs whose free patterns are the same column sequence */
 for(size_t k=0;k<nf;k++){
  bool same=false;
  if(k){
   size_t p=fdof[k-1],q=fdof[k],u=a->row[p],v=a->row[q];
   for(;;){
    while(u<a->row[p+1]&&free_of[a->col[u]]==NONE)u++;
    while(v<a->row[q+1]&&free_of[a->col[v]]==NONE)v++;
    bool eu=u==a->row[p+1],ev=v==a->row[q+1];
    if(eu||ev){same=eu&&ev;break;}
    if(a->col[u]!=a->col[v])break;
    u++;v++;
   }
  }
  if(same)sv_of[k]=(uint32_t)(N-1);else{svfirst[N]=(uint32_t)k;sv_of[k]=(uint32_t)N++;}
 }
 svfirst[N]=(uint32_t)nf;e->supervariables=N;
 /* compressed graph without self loops; the map is monotonic, so duplicates are consecutive */
 gptr=calloc(N+1,sizeof *gptr);if(!gptr)goto done;
 for(int pass=0;pass<2;pass++){
  size_t at=0;
  for(size_t v=0;v<N;v++){
   size_t r=fdof[svfirst[v]];uint32_t last=NONE;
   if(pass)gptr[v]=at;
   for(size_t q=a->row[r];q<a->row[r+1];q++){uint32_t fc=free_of[a->col[q]];if(fc==NONE)continue;uint32_t u=sv_of[fc];if(u==v||u==last)continue;last=u;if(pass)gadj[at]=u;at++;}
  }
  if(pass)gptr[N]=at;else if(!ALLOC(gadj,at))goto done;
 }
 /* order */
 d.N=N;d.gptr=gptr;d.gadj=gadj;
 ALLOC(d.seq,N);ALLOC(d.tmp,N);ALLOC(d.queue,N);d.inset=calloc(N?N:1,sizeof *d.inset);d.seen=calloc(N?N:1,sizeof *d.seen);ALLOC(d.level,N);ALLOC(d.count,N+1);
 if(!d.seq||!d.tmp||!d.queue||!d.inset||!d.seen||!d.level||!d.count||!dissect(&d))goto done;
 ALLOC(pos,N);if(!pos)goto done;
 for(size_t j=0;j<N;j++)pos[d.seq[j]]=(uint32_t)j;
 t1=lab_monotonic_seconds();e->ordering_seconds=t1-t0;
 /* elimination tree of the supervariables in elimination order (Liu, path compression) */
 ALLOC(parent,N);ALLOC(anc,N);if(!parent||!anc)goto done;
 for(size_t j=0;j<N;j++){
  parent[j]=anc[j]=NONE;uint32_t v=d.seq[j];
  for(size_t q=gptr[v];q<gptr[v+1];q++){
   uint32_t r=pos[gadj[q]];if(r>=j)continue;
   while(anc[r]!=NONE&&anc[r]!=j){uint32_t up=anc[r];anc[r]=(uint32_t)j;r=up;}
   if(anc[r]==NONE){anc[r]=(uint32_t)j;parent[r]=(uint32_t)j;}
  }
 }
 ALLOC(head,N);ALLOC(next,N);if(!head||!next)goto done;
 for(size_t j=0;j<N;j++)head[j]=SIZE_MAX;
 for(size_t j=N;j-->0;)if(parent[j]!=NONE){next[j]=head[parent[j]];head[parent[j]]=j;}
 /* column structures (supervariables strictly below the diagonal): own pattern plus the children's, sorted */
 ALLOC(sptr,N+1);ALLOC(mark,N);if(!sptr||!mark)goto done;
 for(size_t j=0;j<N;j++)mark[j]=NONE;
 for(size_t j=0;j<N;j++){
  sptr[j]=spool.used;uint32_t v=d.seq[j];
  for(size_t q=gptr[v];q<gptr[v+1];q++){uint32_t i=pos[gadj[q]];if(i<=j||mark[i]==j)continue;mark[i]=(uint32_t)j;if(!push32(&spool,i))goto symbolic_failed;}
  for(size_t c=head[j];c!=SIZE_MAX;c=next[c])for(size_t t=sptr[c];t<sptr[c+1];t++){uint32_t i=spool.data[t];if(i<=j||mark[i]==j)continue;mark[i]=(uint32_t)j;if(!push32(&spool,i))goto symbolic_failed;}
  if(spool.used-sptr[j]>1)qsort(spool.data+sptr[j],spool.used-sptr[j],sizeof *spool.data,cmp_u32);   /* never NULL + 0 while the pool is empty */
 }
 sptr[N]=spool.used;
 /* fundamental supernodes: j joins j-1 when j-1's only parent is j, j has no other child and the structures nest */
 ALLOC(sn_of,N);ALLOC(svpos,N+1);if(!sn_of||!svpos)goto done;
 for(size_t j=0;j<N;j++){
  size_t kids=0;for(size_t c=head[j];c!=SIZE_MAX&&kids<2;c=next[c])kids++;
  bool join=j&&parent[j-1]==j&&kids==1&&sptr[j]-sptr[j-1]==sptr[j+1]-sptr[j]+1;
  if(!join)count++;
  sn_of[j]=(uint32_t)(count-1);
 }
 /* relaxed amalgamation (the CHOLMOD rule): a supernode merges into its parent when the parent follows it directly and the
    merged block stays small or gains few explicit zeros; fewer, wider fronts for the dense kernels */
 {double *zeros=calloc(count?count:1,sizeof *zeros);size_t *cols=calloc(count?count:1,sizeof *cols),*below=calloc(count?count:1,sizeof *below),*par=malloc((count?count:1)*sizeof *par),*final=malloc((count?count:1)*sizeof *final);
  unsigned char *alive=malloc(count?count:1);
  if(!zeros||!cols||!below||!par||!final||!alive){free(zeros);free(cols);free(below);free(par);free(final);free(alive);goto done;}
  for(size_t j=0;j<N;j++){size_t s=sn_of[j];cols[s]+=svfirst[d.seq[j]+1]-svfirst[d.seq[j]];
   if(j+1==N||sn_of[j+1]!=s){for(size_t t=sptr[j];t<sptr[j+1];t++){uint32_t i=spool.data[t];below[s]+=svfirst[d.seq[i]+1]-svfirst[d.seq[i]];}par[s]=sptr[j+1]>sptr[j]?sn_of[spool.data[sptr[j]]]:SIZE_MAX;}}
  for(size_t s=0;s<count;s++)alive[s]=1;
  for(size_t s=0;s+1<count;s++){
   size_t q=s+1;if(par[s]!=q)continue;
   double k=(double)(cols[s]+cols[q]),m=k+(double)below[q],merged=k*m-k*(k-1)/2;
   double own_s=(double)cols[s]*(double)(cols[s]+below[s])-(double)cols[s]*((double)cols[s]-1)/2-zeros[s];
   double own_q=(double)cols[q]*(double)(cols[q]+below[q])-(double)cols[q]*((double)cols[q]-1)/2-zeros[q];
   double z=merged-own_s-own_q,fraction=z/merged;
   if(k<=4||(k<=16&&fraction<.8)||(k<=48&&fraction<.1)||fraction<.05){cols[q]=(size_t)k;zeros[q]=z;alive[s]=0;}
  }
  size_t kept=0;for(size_t s=count;s-->0;)final[s]=alive[s]?s:final[s+1];
  size_t *renumber=par;for(size_t s=0;s<count;s++)if(alive[s])renumber[s]=kept++;
  for(size_t j=0;j<N;j++)sn_of[j]=(uint32_t)renumber[final[sn_of[j]]];
  count=kept;free(zeros);free(cols);free(below);free(par);free(final);free(alive);}
 f->count=count;e->supernodes=count;
 /* DOF positions: the supervariables in elimination order, their DOFs consecutive */
 ALLOC(f->dof,nf);ALLOC(f->scale,nf);f->s=calloc(count?count:1,sizeof *f->s);if(!f->dof||!f->scale||!f->s)goto done;
 {size_t p=0;for(size_t j=0;j<N;j++){uint32_t v=d.seq[j];svpos[j]=(uint32_t)p;for(size_t k=svfirst[v];k<svfirst[v+1];k++){uint32_t o=fdof[k];free_of[o]=(uint32_t)p;f->dof[p]=o;f->scale[p]=1/sqrt(a->diagonal[o]);p++;}}svpos[N]=(uint32_t)p;}
 /* supernode shapes: the columns, then the DOFs of the last column's structure */
 for(size_t s=0,j=0;s<count;s++){
  size_t js=j;while(j+1<N&&sn_of[j+1]==s)j++;size_t je=j++;
  Super *S=f->s+s;S->ncols=svpos[je+1]-svpos[js];size_t below=0;
  for(size_t t=sptr[je];t<sptr[je+1];t++){uint32_t i=spool.data[t];below+=svpos[i+1]-svpos[i];}
  S->nrows=S->ncols+below;S->parent=below?sn_of[spool.data[sptr[je]]]:SIZE_MAX;
  S->offset=(size_t)entries;S->rows=(size_t)rowtotal;entries+=(double)S->nrows*(double)S->ncols;rowtotal+=(double)S->nrows;
  if(S->nrows>e->largest_front)e->largest_front=S->nrows;
 }
 e->factor_entries=(size_t)entries;
 /* supernodal tree: children ascending, postorder (iterative), postorder range of every subtree */
 ALLOC(child,count);ALLOC(sibling,count);ALLOC(f->post,count);ALLOC(first,count);ALLOC(place,count);ALLOC(peak,count);ALLOC(work,count);ALLOC(stack,count);ALLOC(filled,count);
 if(!child||!sibling||!f->post||!first||!place||!peak||!work||!stack||!filled)goto done;
 for(size_t s=0;s<count;s++)child[s]=SIZE_MAX;
 for(size_t s=count;s-->0;)if(f->s[s].parent!=SIZE_MAX){sibling[s]=child[f->s[s].parent];child[f->s[s].parent]=s;}
 {size_t at=0;
  for(size_t r=0;r<count;r++){
   if(f->s[r].parent!=SIZE_MAX)continue;
   size_t top=0;stack[top++]=r;next[r]=child[r];
   while(top){size_t s=stack[top-1],c=next[s];if(c!=SIZE_MAX){next[s]=sibling[c];next[c]=child[c];stack[top++]=c;}else{top--;place[s]=at;f->post[at++]=s;}}
  }
  if(at!=count){status=fail(LAB_INVARIANT,"Cholesky supernodal tree is not a forest");goto done;}
 }
 /* bottom-up: multiply-adds of every subtree, its factor entries (filled) and the peak (doubles) of what it holds while it
    runs in postorder: the factor columns written so far (the factor is allocated whole but its pages fill as the columns
    are stored) plus the live fronts and update matrices */
 for(size_t t=0;t<count;t++){
  size_t s=f->post[t];const Super *S=f->s+s;double m=(double)S->nrows,k=(double)S->ncols,front=resident(m,page),update_s=resident(m-k,page),own=0,live=0,stored=0,best=0;
  first[s]=child[s]==SIZE_MAX?t:first[child[s]];
  for(size_t c=0;c<S->ncols;c++){double r=m-(double)c;own+=r*(r+1)/2;}
  flops+=own;work[s]=own;
  for(size_t c=child[s];c!=SIZE_MAX;c=sibling[c]){
   work[s]+=work[c];if(stored+live+peak[c]>best)best=stored+live+peak[c];
   stored+=filled[c];live+=resident((double)(f->s[c].nrows-f->s[c].ncols),page);
  }
  if(stored+live+front>best)best=stored+live+front;                  /* the front, before the children's updates are added */
  if(stored+m*k+front+update_s>best)best=stored+m*k+front+update_s;  /* own columns stored, the update copied out */
  filled[s]=stored+m*k;peak[s]=best;
 }
 e->flops=flops;
 /* subtrees for the threads: split the heaviest until there are enough or they are light; the split nodes are the top part */
 top_node=calloc(count?count:1,1);ALLOC(subtree,count);if(!top_node||!subtree)goto done;
 if(threads>1){
  double total=0;for(size_t r=0;r<count;r++)if(f->s[r].parent==SIZE_MAX){subtree[subtrees++]=r;total+=work[r];}
  while(subtrees<4*(size_t)threads){
   size_t heavy=SIZE_MAX;for(size_t i=0;i<subtrees;i++)if(child[subtree[i]]!=SIZE_MAX&&(heavy==SIZE_MAX||work[subtree[i]]>work[subtree[heavy]]))heavy=i;
   if(heavy==SIZE_MAX||work[subtree[heavy]]<total/(8.0*threads))break;
   size_t s=subtree[heavy];top_node[s]=1;subtree[heavy]=subtree[--subtrees];
   for(size_t c=child[s];c!=SIZE_MAX;c=sibling[c])subtree[subtrees++]=c;
  }
  for(size_t i=1;i<subtrees;i++){size_t v=subtree[i],k=i;while(k&&work[subtree[k-1]]<work[v]){subtree[k]=subtree[k-1];k--;}subtree[k]=v;}
 }
 /* peak of the numeric phase (doubles): factor columns stored so far plus live fronts and updates. Sequential: the roots
    one after the other. Parallel, an upper bound: every subtree as if finished (its columns and its root's update), plus
    what the heaviest subtrees hold beyond that while they run, as many at once as threads; then the top part in
    postorder over those updates. */
 if(!subtrees){
  double before=0;
  for(size_t t=0;t<count;t++){size_t r=f->post[t];if(f->s[r].parent!=SIZE_MAX)continue;if(before+peak[r]>held)held=before+peak[r];before+=filled[r];}
 }else{
  double phase1=0,finished=0,stored=0,live=0,phase2=0;
  for(size_t i=0;i<subtrees;i++){const Super *R=f->s+subtree[i];double u=resident((double)(R->nrows-R->ncols),page);live+=u;stored+=filled[subtree[i]];}
  finished=stored+live;
  {double *peaks;ALLOC(peaks,subtrees);if(!peaks)goto done;
   for(size_t i=0;i<subtrees;i++){const Super *R=f->s+subtree[i];peaks[i]=peak[subtree[i]]-filled[subtree[i]]-resident((double)(R->nrows-R->ncols),page);}
   for(size_t i=1;i<subtrees;i++){double v=peaks[i];size_t k=i;while(k&&peaks[k-1]<v){peaks[k]=peaks[k-1];k--;}peaks[k]=v;}
   for(size_t i=0;i<subtrees&&i<threads;i++)phase1+=peaks[i];
   free(peaks);}
  phase1+=finished;
  for(size_t t=0;t<count;t++){
   size_t s=f->post[t];if(!top_node[s])continue;
   const Super *S=f->s+s;double m=(double)S->nrows,k=(double)S->ncols,front=resident(m,page),update_s=resident(m-k,page),kids=0;
   for(size_t c=child[s];c!=SIZE_MAX;c=sibling[c])kids+=resident((double)(f->s[c].nrows-f->s[c].ncols),page);
   if(stored+live+front>phase2)phase2=stored+live+front;
   live-=kids;stored+=m*k;if(stored+live+front+update_s>phase2)phase2=stored+live+front+update_s;live+=update_s;
  }
  held=phase1>phase2?phase1:phase2;
 }
 e->threads=threads;
 e->bytes=8*held+4*rowtotal+4.0*threads*(double)nf+4.0*(double)n+40.0*(double)nf+96.0*(double)count;
 e->symbolic_seconds=lab_monotonic_seconds()-t1;
 if((memory_limit>0&&e->bytes>memory_limit)||(flop_limit>0&&flops>flop_limit)){
  e->refused=true;bool memory=memory_limit>0&&e->bytes>memory_limit;
  char message[192];snprintf(message,sizeof message,"direct Cholesky refused: %.2f GiB and %.3g multiply-adds estimated (limits %.2f GiB, %.3g)",e->bytes/1073741824.0,flops,memory_limit/1073741824.0,flop_limit);
  status=fail(memory?LAB_OOM:LAB_LIMIT,message);goto done;
 }
 /* row lists, then the symbolic pools are no longer needed */
 ALLOC(f->rowpool,(size_t)rowtotal);ALLOC(f->value,(size_t)entries);ALLOC(f->work,nf);if(!f->rowpool||!f->value||!f->work)goto done;
 for(size_t s=0,j=0;s<count;s++){
  size_t js=j;while(j+1<N&&sn_of[j+1]==s)j++;size_t je=j++;
  uint32_t *rows=f->rowpool+f->s[s].rows;size_t at=0;
  for(size_t p=svpos[js];p<svpos[je+1];p++)rows[at++]=(uint32_t)p;
  for(size_t t=sptr[je];t<sptr[je+1];t++){uint32_t i=spool.data[t];for(size_t p=svpos[i];p<svpos[i+1];p++)rows[at++]=(uint32_t)p;}
 }
 free(spool.data);spool.data=NULL;free(sptr);sptr=NULL;free(gadj);gadj=NULL;
 /* numeric: the subtrees on the pool, then the top part in postorder with parallel trailing updates */
 update=calloc(count?count:1,sizeof *update);ALLOC(pmin,threads);ALLOC(pmax,threads);x.map=malloc((size_t)threads*(nf?nf:1)*sizeof *x.map);
 if(!update||!pmin||!pmax||!x.map)goto done;
 for(unsigned w=0;w<threads;w++){pmin[w]=INFINITY;pmax[w]=0;}
 x.f=f;x.a=a;x.update=update;x.child=child;x.sibling=sibling;x.pivot_min=pmin;x.pivot_max=pmax;x.subtree=subtree;x.first=first;x.place=place;x.subtrees=subtrees;x.breakdown=SIZE_MAX;
 atomic_init(&x.failed,0);pthread_mutex_init(&x.error,NULL);
 pool_open(&pool,threads);pool_opened=true;x.pool=&pool;e->threads=pool.threads;
 if(subtrees)pool_run(&pool,subtree_task,&x,subtrees);
 for(size_t t=0;t<count&&!atomic_load(&x.failed);t++){
  size_t s=f->post[t];if(subtrees&&!top_node[s])continue;
  if(lab_stop_requested()){set_failure(&x,LAB_CANCELLED,SIZE_MAX);break;}
  factor_supernode(&x,s,0,true);
 }
 e->pivot_min=INFINITY;for(unsigned w=0;w<threads;w++){if(pmin[w]<e->pivot_min)e->pivot_min=pmin[w];if(pmax[w]>e->pivot_max)e->pivot_max=pmax[w];}
 {int failed=atomic_load(&x.failed);
  if(failed){
   e->breakdown_dof=x.breakdown;
   status=failed==LAB_FEM_SINGULAR?fail(LAB_FEM_SINGULAR,"direct Cholesky: nonpositive pivot, the free block is singular or indefinite"):failed==LAB_CANCELLED?fail(LAB_CANCELLED,"direct Cholesky cancelled"):fail(LAB_OOM,"direct Cholesky front allocation");
   goto done;
  }}
 e->factor_seconds=lab_monotonic_seconds()-t0-e->ordering_seconds-e->symbolic_seconds;
 *out=f;f=NULL;status=lab_result(LAB_OK,0,"direct Cholesky ready");
 goto done;
 symbolic_failed:
 if(spool.refused){e->refused=true;status=fail(LAB_OOM,"direct Cholesky refused: the symbolic structure alone exceeds the memory budget");}
 done:
 if(pool_opened){pool_close(&pool);pthread_mutex_destroy(&x.error);}
 if(update){for(size_t s=0;s<count;s++)free(update[s]);free(update);}
 if(!isfinite(e->pivot_min))e->pivot_min=0;
 lab_cholesky_destroy(f);
 free(fdof);free(sv_of);free(svfirst);free(gptr);free(gadj);free(pos);free(parent);free(anc);free(mark);free(spool.data);free(svpos);free(sn_of);free(sptr);free(head);free(next);
 free(first);free(place);free(child);free(sibling);free(subtree);free(stack);free(peak);free(work);free(filled);free(pmin);free(pmax);free(x.map);free(top_node);
 free(d.seq);free(d.tmp);free(d.queue);free(d.inset);free(d.seen);free(d.level);free(d.count);
 return status;
}

void lab_cholesky_apply(void *user,const double *rhs,double *out){
 LabCholesky *f=user;double *w=f->work;
 for(size_t p=0;p<f->nf;p++)w[p]=rhs[f->dof[p]]*f->scale[p];
 for(size_t t=0;t<f->count;t++){ /* L y = w */
  const Super *S=f->s+f->post[t];size_t m=S->nrows,k=S->ncols;const uint32_t *rows=f->rowpool+S->rows;const double *L=f->value+S->offset;
  for(size_t j=0;j<k;j++){const double *lj=L+j*m;double y=w[rows[j]]/lj[j];w[rows[j]]=y;if(y!=0)for(size_t i=j+1;i<m;i++)w[rows[i]]-=lj[i]*y;}
 }
 for(size_t t=f->count;t-->0;){ /* L^T x = y */
  const Super *S=f->s+f->post[t];size_t m=S->nrows,k=S->ncols;const uint32_t *rows=f->rowpool+S->rows;const double *L=f->value+S->offset;
  for(size_t j=k;j-->0;){const double *lj=L+j*m;double v=w[rows[j]];for(size_t i=j+1;i<m;i++)v-=lj[i]*w[rows[i]];w[rows[j]]=v/lj[j];}
 }
 for(size_t i=0;i<f->n;i++)out[i]=0;
 for(size_t p=0;p<f->nf;p++)out[f->dof[p]]=w[p]*f->scale[p];
}
