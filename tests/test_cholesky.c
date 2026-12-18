/* Phase 25B: sparse direct Cholesky (src/numerics/cholesky.c). Spring networks with 3 DOFs per node on 3D grids and 6 DOFs per
   node on 2D grids (the shapes of solid and shell stiffness matrices), irregular random SPD matrices, checked against the
   residual and against the skyline LDLT; bitwise determinism over thread counts; fixed DOFs; refusal by memory and by
   multiply-adds; singular, nonpositive and disconnected systems; the degenerate sizes; the cooperative stop. */
#include "lab/cholesky.h"
#include "lab/ldlt.h"
#include "lab/sparse.h"
#include "lab/stop.h"
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#define CHECK(x) do{if(!(x)){fprintf(stderr,"cholesky:%d %s\n",__LINE__,#x);exit(1);}}while(0)
static uint64_t rng=0x2545f4914f6cdd1dull;
static double uniform(void){rng^=rng<<13;rng^=rng>>7;rng^=rng<<17;return (double)(rng>>11)/9007199254740992.0;}

/* Assembly of a node graph with c DOFs per node: every edge adds a random SPD c x c block as a spring (K_aa += B, K_bb += B,
   K_ab = K_ba -= B); shift adds shift * I to every node so the system can be SPD without supports. */
typedef struct {size_t nodes,c;size_t *deg;size_t **adj;double **block;} Graph;
static void graph_init(Graph *g,size_t nodes,size_t c){g->nodes=nodes;g->c=c;g->deg=calloc(nodes,sizeof *g->deg);g->adj=calloc(nodes,sizeof *g->adj);g->block=calloc(nodes,sizeof *g->block);CHECK(g->deg&&g->adj&&g->block);}
static void graph_edge(Graph *g,size_t a,size_t b){
 size_t c=g->c;double r[36],k[36];for(size_t i=0;i<c*c;i++)r[i]=uniform()-.5;
 for(size_t i=0;i<c;i++)for(size_t j=0;j<c;j++){double s=0;for(size_t t=0;t<c;t++)s+=r[i*c+t]*r[j*c+t];k[i*c+j]=s+(i==j?.5:0);}
 size_t ends[2]={a,b};
 for(int e=0;e<2;e++){size_t u=ends[e],v=ends[1-e];
  bool merged=false;for(size_t q=0;q<g->deg[u]&&!merged;q++)if(g->adj[u][q]==v){for(size_t i=0;i<c*c;i++)g->block[u][q*c*c+i]+=k[i];merged=true;}  /* a repeated edge: one stiffer spring */
  if(merged)continue;
  g->adj[u]=realloc(g->adj[u],(g->deg[u]+1)*sizeof **g->adj);g->block[u]=realloc(g->block[u],(g->deg[u]+1)*c*c*sizeof **g->block);CHECK(g->adj[u]&&g->block[u]);
  g->adj[u][g->deg[u]]=v;memcpy(g->block[u]+g->deg[u]*c*c,k,c*c*sizeof *k);g->deg[u]++;}
}
static LabSparse graph_matrix(const Graph *g,double shift){
 size_t c=g->c,n=g->nodes*c,nnz=0;
 for(size_t v=0;v<g->nodes;v++)nnz+=(g->deg[v]+1)*c*c;
 LabSparse a={.n=n,.nnz=nnz};a.row=calloc(n+1,sizeof *a.row);a.col=malloc(nnz*sizeof *a.col);a.value=malloc(nnz*sizeof *a.value);a.diagonal=calloc(n,sizeof *a.diagonal);CHECK(a.row&&a.col&&a.value&&a.diagonal);
 size_t at=0;
 for(size_t v=0;v<g->nodes;v++){
  /* neighbours in ascending order (with the node itself), each a c x c block */
  size_t m=g->deg[v]+1,*order=malloc(m*sizeof *order);CHECK(order);for(size_t i=0;i<g->deg[v];i++)order[i]=i;order[m-1]=SIZE_MAX;
  for(size_t i=1;i<m;i++){size_t x=order[i],k=i;size_t xv=x==SIZE_MAX?v:g->adj[v][x];while(k){size_t y=order[k-1];size_t yv=y==SIZE_MAX?v:g->adj[v][y];if(yv<=xv)break;order[k]=y;k--;}order[k]=x;}
  for(size_t i=0;i<c;i++){
   a.row[v*c+i]=at;
   for(size_t t=0;t<m;t++){
    size_t e=order[t],u=e==SIZE_MAX?v:g->adj[v][e];
    for(size_t j=0;j<c;j++){
     double value=0;
     if(e==SIZE_MAX){for(size_t q=0;q<g->deg[v];q++)value+=g->block[v][q*c*c+i*c+j];if(i==j)value+=shift;}
     else value=-g->block[v][e*c*c+i*c+j];
     a.col[at]=(uint32_t)(u*c+j);a.value[at]=value;if(u==v&&i==j)a.diagonal[v*c+i]=value;at++;
    }
   }
  }
  free(order);
 }
 a.row[n]=at;CHECK(at==nnz);return a;
}
static void graph_free(Graph *g){for(size_t v=0;v<g->nodes;v++){free(g->adj[v]);free(g->block[v]);}free(g->deg);free(g->adj);free(g->block);}
static LabSparse grid(size_t nx,size_t ny,size_t nz,size_t c,double shift){
 Graph g;graph_init(&g,nx*ny*nz,c);
 for(size_t z=0;z<nz;z++)for(size_t y=0;y<ny;y++)for(size_t x=0;x<nx;x++){
  size_t v=(z*ny+y)*nx+x;
  if(x+1<nx)graph_edge(&g,v,v+1);
  if(y+1<ny)graph_edge(&g,v,v+nx);
  if(z+1<nz)graph_edge(&g,v,v+nx*ny);
  if(x+1<nx&&y+1<ny)graph_edge(&g,v,v+nx+1);  /* a diagonal per face, as a triangulated surface */
 }
 LabSparse a=graph_matrix(&g,shift);graph_free(&g);return a;
}
static LabSparse random_graph(size_t nodes,size_t c,size_t extra,double shift){
 Graph g;graph_init(&g,nodes,c);
 for(size_t v=1;v<nodes;v++)graph_edge(&g,v,(size_t)(uniform()*(double)v));  /* a random spanning tree */
 for(size_t e=0;e<extra;e++){size_t u=(size_t)(uniform()*(double)nodes),v=(size_t)(uniform()*(double)nodes);if(u!=v)graph_edge(&g,u,v);}
 LabSparse a=graph_matrix(&g,shift);graph_free(&g);return a;
}
/* a cooperative stop that fires on its n-th poll of the calling thread (the poll of a job deadline) */
static unsigned polls,stop_at;
static bool stop_poll(void *user){(void)user;return ++polls>=stop_at;}
static double residual(const LabSparse *a,const unsigned char *fixed,const double *b,const double *x){
 double *ax=malloc(a->n*sizeof *ax);CHECK(ax);lab_sparse_multiply_precise(a,x,ax,fixed);double r=0,s=0;
 for(size_t i=0;i<a->n;i++){if(fixed&&fixed[i])continue;r+=(b[i]-ax[i])*(b[i]-ax[i]);s+=b[i]*b[i];}
 free(ax);return sqrt(r/(s>0?s:1));
}
/* Factor, solve, check the residual, the fixed entries and the agreement with the skyline LDLT; returns the solution. */
static double *solve_checked(const LabSparse *a,const unsigned char *fixed,unsigned threads,double tolerance,LabCholeskyEvidence *ev,bool compare_ldlt){
 LabCholesky *f=NULL;LabResult r=lab_cholesky_create(a,fixed,0,0,threads,&f,ev);
 if(r.code)fprintf(stderr,"cholesky: %s\n",r.message);
 CHECK(r.code==LAB_OK&&f&&!ev->refused);
 double *b=malloc(a->n*sizeof *b),*x=malloc(a->n*sizeof *x),*again=malloc(a->n*sizeof *again);CHECK(b&&x&&again);
 for(size_t i=0;i<a->n;i++)b[i]=fixed&&fixed[i]?0:uniform()-.5;
 lab_cholesky_apply(f,b,x);lab_cholesky_apply(f,b,again);CHECK(!memcmp(x,again,a->n*sizeof *x));   /* the workspace leaves no trace */
 double rel=residual(a,fixed,b,x);
 if(!(rel<tolerance))fprintf(stderr,"cholesky: residual %.3g (tolerance %.1g)\n",rel,tolerance);
 CHECK(rel<tolerance);
 for(size_t i=0;i<a->n;i++)if(fixed&&fixed[i])CHECK(x[i]==0);
 if(compare_ldlt){
  LabLdltSymbolic *sym=NULL;LabLdlt *ldlt=NULL;LabLdltEstimate est;LabLdltInertia in;
  CHECK(!lab_ldlt_symbolic(a,fixed,0,&sym,&est).code&&!lab_ldlt_create(sym,&ldlt).code&&!lab_ldlt_factor(ldlt,a,0,&in).code&&in.state==LAB_LDLT_OK);
  double *y=malloc(a->n*sizeof *y);CHECK(y&&!lab_ldlt_solve_refined(ldlt,a,1,b,y,2,NULL).code);
  double diff=0,size=0;for(size_t i=0;i<a->n;i++){diff=fmax(diff,fabs(x[i]-y[i]));size=fmax(size,fabs(y[i]));}
  if(!(diff<=1e-9*size))fprintf(stderr,"cholesky: differs from LDLT by %.3g (scale %.3g)\n",diff,size);
  CHECK(diff<=1e-9*size);free(y);lab_ldlt_destroy(ldlt);lab_ldlt_symbolic_destroy(sym);
 }
 free(b);free(again);lab_cholesky_destroy(f);return x;
}
static void determinism(const LabSparse *a,const unsigned char *fixed,const char *name){
 const unsigned counts[]={1,2,3,5,8};double *reference=NULL;LabCholeskyEvidence ev;
 for(size_t i=0;i<sizeof counts/sizeof *counts;i++){
  rng=0x9e3779b97f4a7c15ull;double *x=solve_checked(a,fixed,counts[i],1e-10,&ev,false);
  if(!reference)reference=x;else{CHECK(!memcmp(reference,x,a->n*sizeof *x));free(x);}
 }
 printf("%s: n %zu, %zu supervariables, %zu supernodes, %zu factor entries, largest front %zu, %.3g multiply-adds, %.3g MiB; bitwise equal for 1,2,3,5,8 threads\n",
        name,a->n,ev.supervariables,ev.supernodes,ev.factor_entries,ev.largest_front,ev.flops,ev.bytes/1048576.0);
 free(reference);
}
int main(void){
 LabCholeskyEvidence ev;
 /* 1. a 3D solid-like grid, clamped on one face; residual, LDLT agreement, supervariables = free nodes */
 {LabSparse a=grid(9,8,7,3,0);unsigned char *fixed=calloc(a.n,1);CHECK(fixed);for(size_t v=0;v<9*8;v++)for(int i=0;i<3;i++)fixed[v*3+i]=1;
  double *x=solve_checked(&a,fixed,4,1e-11,&ev,true);CHECK(ev.supervariables==9*8*7-9*8&&ev.free_dofs==(9*8*7-9*8)*3&&ev.supernodes<=ev.supervariables&&ev.factor_entries>0);
  free(x);determinism(&a,fixed,"grid 9x8x7 x3");free(fixed);lab_sparse_free(&a);}
 /* 2. a shell-like 2D grid with 6 DOFs per node and a small shift, large enough for parallel trailing updates */
 {LabSparse a=grid(60,40,1,6,1e-3);double *x=solve_checked(&a,NULL,6,1e-10,&ev,true);free(x);CHECK(ev.largest_front>=256);determinism(&a,NULL,"grid 60x40 x6");lab_sparse_free(&a);}
 /* 3. a 3D grid with separators wider than 256 DOFs */
 {LabSparse a=grid(14,14,14,3,1e-2);determinism(&a,NULL,"grid 14x14x14 x3");lab_sparse_free(&a);}
 /* 4. irregular random graphs, with partly fixed nodes (whole nodes and single DOFs) */
 {LabSparse a=random_graph(1500,3,2500,1e-2);unsigned char *fixed=calloc(a.n,1);CHECK(fixed);for(size_t i=0;i<a.n;i+=97)fixed[i]=1;for(size_t v=0;v<1500;v+=211)for(int i=0;i<3;i++)fixed[v*3+i]=1;
  double *x=solve_checked(&a,fixed,3,1e-10,&ev,true);free(x);determinism(&a,fixed,"random 1500 x3");free(fixed);lab_sparse_free(&a);}
 {LabSparse a=random_graph(400,1,3000,1e-1);double *x=solve_checked(&a,NULL,2,1e-10,&ev,true);free(x);lab_sparse_free(&a);}
 /* 5. two disconnected pieces in one matrix */
 {Graph g;graph_init(&g,200,3);for(size_t v=0;v+1<100;v++)graph_edge(&g,v,v+1);for(size_t v=100;v+1<200;v++)graph_edge(&g,v,v+1);for(size_t v=0;v+10<100;v+=7)graph_edge(&g,v,v+10);
  LabSparse a=graph_matrix(&g,1e-2);graph_free(&g);double *x=solve_checked(&a,NULL,4,1e-10,&ev,true);free(x);lab_sparse_free(&a);}
 /* 6. refusal before any numeric storage: by memory and by multiply-adds */
 {LabSparse a=grid(10,10,10,3,1e-2);LabCholesky *f=NULL;
  LabResult r=lab_cholesky_create(&a,NULL,1024,0,2,&f,&ev);CHECK(r.code==LAB_OOM&&ev.refused&&!f);   /* already the symbolic structure */
  r=lab_cholesky_create(&a,NULL,0,10,2,&f,&ev);CHECK(r.code==LAB_LIMIT&&ev.refused&&!f&&ev.flops>10);
  double need=ev.bytes;CHECK(need>1048576);
  r=lab_cholesky_create(&a,NULL,need*.9,0,2,&f,&ev);CHECK(r.code==LAB_OOM&&ev.refused&&!f&&ev.bytes>need*.9);   /* the full estimate */
  r=lab_cholesky_create(&a,NULL,ev.bytes*1.01,ev.flops*1.01,2,&f,&ev);CHECK(r.code==LAB_OK&&f&&!ev.refused);lab_cholesky_destroy(f);lab_sparse_free(&a);}
 /* 7. singular: a free-floating spring network has rigid translations; a nonpositive diagonal is named */
 {LabSparse a=grid(6,6,6,3,0);LabCholesky *f=NULL;LabResult r=lab_cholesky_create(&a,NULL,0,0,3,&f,&ev);CHECK(r.code==LAB_FEM_SINGULAR&&!f&&ev.breakdown_dof<a.n);
  a.diagonal[40]=-1;r=lab_cholesky_create(&a,NULL,0,0,3,&f,&ev);CHECK(r.code==LAB_FEM_SINGULAR&&!f&&ev.breakdown_dof==40);lab_sparse_free(&a);}
 /* 8. degenerate sizes: one DOF, everything fixed, a dense block */
 {LabSparse a={.n=1,.nnz=1};a.row=calloc(2,sizeof *a.row);a.col=calloc(1,sizeof *a.col);a.value=malloc(sizeof *a.value);a.diagonal=malloc(sizeof *a.diagonal);CHECK(a.row&&a.col&&a.value&&a.diagonal);
  a.row[1]=1;a.value[0]=a.diagonal[0]=4;LabCholesky *f=NULL;CHECK(!lab_cholesky_create(&a,NULL,0,0,1,&f,&ev).code&&f);double b=2,x=0;lab_cholesky_apply(f,&b,&x);CHECK(fabs(x-.5)<1e-15);lab_cholesky_destroy(f);
  unsigned char all=1;CHECK(!lab_cholesky_create(&a,&all,0,0,1,&f,&ev).code&&f&&ev.free_dofs==0);b=3;x=7;lab_cholesky_apply(f,&b,&x);CHECK(x==0);lab_cholesky_destroy(f);lab_sparse_free(&a);}
 {Graph g;graph_init(&g,40,2);for(size_t u=0;u<40;u++)for(size_t v=u+1;v<40;v++)graph_edge(&g,u,v);LabSparse a=graph_matrix(&g,1);graph_free(&g);double *x=solve_checked(&a,NULL,4,1e-11,&ev,true);free(x);lab_sparse_free(&a);}
 /* 9. cooperative stop: a deadline that passes during the numeric phase returns LAB_CANCELLED and no factor, on one thread and
       with the subtrees on the pool (the caller is worker 0 and polls); with the poll removed the same matrix factors. A per-call
       deadline cannot be tested by the clock alone any more: the API test that used one (test_fidelity_agent.py) found its
       125k-DOF shell finished by the direct factor inside the second. */
 {LabSparse a=grid(14,14,14,3,1e-2);LabCholesky *f=NULL;
  for(unsigned threads=1;threads<=4;threads+=3){polls=0;stop_at=3;lab_stop_install(stop_poll,NULL);LabResult r=lab_cholesky_create(&a,NULL,0,0,threads,&f,&ev);lab_stop_install(NULL,NULL);
   CHECK(r.code==LAB_CANCELLED&&!f&&polls>=3);}
  CHECK(!lab_cholesky_create(&a,NULL,0,0,4,&f,&ev).code&&f);lab_cholesky_destroy(f);lab_sparse_free(&a);}
 puts("direct Cholesky: order, supernodes, estimate, refusal, singular and nonpositive systems, fixed DOFs, LDLT agreement, thread determinism, cooperative stop: PASS");
 return 0;
}
