#include "lab/task_search.h"
#include <math.h>
#include <stdlib.h>
#include <string.h>

/* Phase 24C. The search policy of the deterministic task engine (task_search.h has the contract). Written as an ordinary sequential procedure that asks for the class of a point; when the
   history does not have it, the procedure records the point it needs and unwinds at once (every call is followed by `if(c->need)return;`). Asking again with the answer appended replays the
   same procedure up to the same place, so the whole search is a function of the history and needs no state of its own.
   One variable: bracketing and bisection on the grid index - the cheapest robust method for a requirement that is monotone in the variable (log2 N evaluations, no derivatives, no tuning).
   Several variables: pattern search with the FULL neighbourhood {-1,0,1}^n of the grid, not only the axes. With an oblique active constraint the axes alone stall at a staircase point that is not
   optimal (a descent direction that is feasible is a combination of axes, none of which is feasible on its own: derived in docs/TASK_ENGINE.md); the diagonal moves are what the extra
   evaluations buy. A local search still stops on a staircase when the active constraint is oblique and the objective is nearly flat along it (a descent that needs a move of several steps of one
   variable for one of the other), so two variables get a second phase that is exact: the frontier of the admissible set is walked column by column (LAB_SEARCH_FRONTIER). */
typedef struct {const LabSearchSpec *s;const LabSearchEntry *h;size_t count;LabSearchStep *out;bool need;} Ctx;

double lab_search_cost(const LabSearchSpec *s,const size_t k[LAB_SEARCH_VARIABLES]){
 if(s->reach){double d=0;for(unsigned i=0;i<s->n;i++)d+=fabs((double)k[i]-s->base[i]);return d;}
 return s->cost(s->user,k);
}
static bool same(const LabSearchSpec *s,const size_t *a,const size_t *b){for(unsigned i=0;i<s->n;i++)if(a[i]!=b[i])return false;return true;}
static bool before(const LabSearchSpec *s,const size_t *a,const size_t *b){for(unsigned i=0;i<s->n;i++){if(a[i]!=b[i])return a[i]<b[i];}return false;}
static LabSearchClass known(const Ctx *c,const size_t *k){for(size_t i=0;i<c->count;i++)if(same(c->s,c->h[i].k,k))return c->h[i].cls;return LAB_SEARCH_UNKNOWN;}
/* the class of a point; when it is not in the history the point becomes the answer and the caller must return */
static LabSearchClass need(Ctx *c,const size_t *k){
 LabSearchClass cls=known(c,k);
 if(cls!=LAB_SEARCH_UNKNOWN)return cls;
 c->need=true;c->out->status=LAB_SEARCH_NEXT;memset(c->out->next,0,sizeof c->out->next);memcpy(c->out->next,k,c->s->n*sizeof *k);return cls;
}
bool lab_search_best(const LabSearchSpec *s,const LabSearchEntry *h,size_t count,size_t best[LAB_SEARCH_VARIABLES]){
 bool found=false;double cost=0;
 for(size_t i=0;i<count;i++){
  if(h[i].cls!=LAB_SEARCH_ADMISSIBLE)continue;
  double v=lab_search_cost(s,h[i].k);
  if(!found||v<cost||(v==cost&&before(s,h[i].k,best))){found=true;cost=v;memset(best,0,LAB_SEARCH_VARIABLES*sizeof *best);memcpy(best,h[i].k,s->n*sizeof *best);}
 }
 return found;
}
/* p is at least as safe as q in every variable (the declared direction) */
static bool at_least_as_safe(const LabSearchSpec *s,const size_t *p,const size_t *q){
 for(unsigned i=0;i<s->n;i++){if(s->direction[i]>0?p[i]<q[i]:p[i]>q[i])return false;}
 return true;
}
/* the assumption is falsified by the history: a point that FAILED is at least as safe as a point that MET (distinct points) */
static bool violated(const LabSearchSpec *s,const LabSearchEntry *h,size_t count){
 for(size_t i=0;i<count;i++){
  if(h[i].cls!=LAB_SEARCH_FAILS)continue;
  for(size_t j=0;j<count;j++)if(h[j].cls==LAB_SEARCH_ADMISSIBLE&&!same(s,h[i].k,h[j].k)&&at_least_as_safe(s,h[i].k,h[j].k))return true;
 }
 return false;
}
static void finish(Ctx *c,LabSearchStatus status){
 if(status==LAB_SEARCH_NONE_ADMISSIBLE){
  for(size_t i=0;i<c->count;i++)if(c->h[i].cls==LAB_SEARCH_UNDETERMINED)status=LAB_SEARCH_NOT_DETERMINABLE;
 }
 c->out->status=status;c->out->found=lab_search_best(c->s,c->h,c->count,c->out->best);
}
static size_t nearest(double base,size_t points){
 if(!(base>0))return 0;
 double r=floor(base+0.5);return r>=(double)(points-1)?points-1:(size_t)r;
}
static size_t safe_end(const LabSearchSpec *s,unsigned i){return s->direction[i]>0?s->points[i]-1:0;}

/* bisection between a point that is not admissible (`bad`) and one that is (`good`), on the only coordinate of a one-variable grid */
static void bisect(Ctx *c,size_t bad,size_t good){
 while((good>bad?good-bad:bad-good)>1){
  size_t mid=good>bad?bad+(good-bad)/2:bad-(bad-good)/2;
  LabSearchClass cls=need(c,&mid);if(c->need)return;
  if(cls==LAB_SEARCH_ADMISSIBLE)good=mid;else bad=mid;
 }
}
static void one_variable(Ctx *c){
 const LabSearchSpec *s=c->s;size_t n=s->points[0],safe=safe_end(s,0);
 if(!s->reach){
  /* P, the end with the better objective, first: when it is admissible it is the optimum of the grid and no assumption was used. Then the safe end S (by the declared direction), then bisection. */
  size_t ka[LAB_SEARCH_VARIABLES]={0},kb[LAB_SEARCH_VARIABLES]={n-1},p;
  double ca=lab_search_cost(s,ka),cb=lab_search_cost(s,kb);
  p=ca<cb?0:cb<ca?n-1:(safe==0?n-1:0);
  LabSearchClass cls=need(c,&p);if(c->need)return;
  if(cls==LAB_SEARCH_ADMISSIBLE){finish(c,LAB_SEARCH_OPTIMUM);return;}
  if(p==safe){finish(c,LAB_SEARCH_NONE_ADMISSIBLE);return;}            /* nothing is safer than the end that already fails */
  cls=need(c,&safe);if(c->need)return;
  if(cls!=LAB_SEARCH_ADMISSIBLE){finish(c,LAB_SEARCH_NONE_ADMISSIBLE);return;}
  bisect(c,p,safe);if(c->need)return;
  finish(c,LAB_SEARCH_BRACKETED);return;
 }
 /* REACH: the grid point nearest to the current design; then the safe end, then the boundary between them: the least change that meets the requirements */
 size_t at=nearest(s->base[0],n);
 LabSearchClass cls=need(c,&at);if(c->need)return;
 if(cls==LAB_SEARCH_ADMISSIBLE){finish(c,LAB_SEARCH_OPTIMUM);return;}
 if(at==safe){finish(c,LAB_SEARCH_NONE_ADMISSIBLE);return;}
 cls=need(c,&safe);if(c->need)return;
 if(cls!=LAB_SEARCH_ADMISSIBLE){finish(c,LAB_SEARCH_NONE_ADMISSIBLE);return;}
 bisect(c,at,safe);if(c->need)return;
 finish(c,LAB_SEARCH_BRACKETED);
}

/* ---- several variables ---- */
typedef struct {double cost;size_t k[LAB_SEARCH_VARIABLES];} Candidate;
static int compare(const void *x,const void *y){
 const Candidate *a=x,*b=y;
 if(a->cost!=b->cost)return a->cost<b->cost?-1:1;
 for(unsigned i=0;i<LAB_SEARCH_VARIABLES;i++){if(a->k[i]!=b->k[i])return a->k[i]<b->k[i]?-1:1;}
 return 0;
}
/* at least as unsafe as a point that FAILED, in every variable: by the monotone assumption it fails as well and is not worth an evaluation. Off as soon as the history contradicts the assumption. */
static bool dominated(const Ctx *c,const size_t *k){
 for(size_t j=0;j<c->count;j++)if(c->h[j].cls==LAB_SEARCH_FAILS&&at_least_as_safe(c->s,c->h[j].k,k))return true;
 return false;
}

/* Two variables, the requirement monotone in both: in coordinates u that grow in the safe direction the admissible set is an upper set and its frontier f(u0) = the smallest admissible u1 of the
   column u0 does not increase with u0. Walk it from the safest column down: the first column by bisection, then from the previous f upward until a point is admissible (one evaluation per column
   when the frontier is flat, one more per step it rises): at most N0 + N1 + log N1 evaluations and every frontier point is visited, so the best admissible point of the history is the optimum
   of the grid for any cost that does not fall when a variable moves in the safe direction (a quantity of material, a mass). A point that is not admissible - failed or undetermined - moves the walk on. */
static void point(const LabSearchSpec *s,size_t u0,size_t u1,size_t *k){
 memset(k,0,LAB_SEARCH_VARIABLES*sizeof *k);
 k[0]=s->direction[0]>0?u0:s->points[0]-1-u0;k[1]=s->direction[1]>0?u1:s->points[1]-1-u1;
}
static void walk(Ctx *c){
 const LabSearchSpec *s=c->s;size_t n0=s->points[0],n1=s->points[1],k[LAB_SEARCH_VARIABLES],f=0;
 point(s,n0-1,0,k);
 LabSearchClass cls=need(c,k);if(c->need)return;
 if(cls!=LAB_SEARCH_ADMISSIBLE){
  size_t bad=0,good=n1-1;                                  /* (n0-1, n1-1) is the safe corner: admissible */
  while(good-bad>1){size_t mid=bad+(good-bad)/2;point(s,n0-1,mid,k);cls=need(c,k);if(c->need)return;if(cls==LAB_SEARCH_ADMISSIBLE)good=mid;else bad=mid;}
  f=good;
 }
 for(size_t u0=n0-1;u0-->0;){
  size_t y=f;
  for(;;){
   point(s,u0,y,k);cls=need(c,k);if(c->need)return;
   if(cls==LAB_SEARCH_ADMISSIBLE)break;
   if(++y>=n1){finish(c,LAB_SEARCH_FRONTIER);return;}      /* nothing is admissible in this column, nor in any column less safe than it */
  }
  f=y;
 }
 finish(c,LAB_SEARCH_FRONTIER);
}
static void corner(const LabSearchSpec *s,unsigned mask,size_t *k){memset(k,0,LAB_SEARCH_VARIABLES*sizeof *k);for(unsigned i=0;i<s->n;i++)k[i]=(mask>>i)&1u?s->points[i]-1:0;}
static void several(Ctx *c){
 const LabSearchSpec *s=c->s;unsigned n=s->n,corners=1u<<n;size_t start[LAB_SEARCH_VARIABLES]={0};
 for(unsigned i=0;i<n;i++)start[i]=safe_end(s,i);
 if(!s->reach){
  /* the corner with the best objective first: when it is admissible it is the optimum of the grid (for an objective that falls with every variable in the unsafe direction) and nothing was assumed */
  unsigned best=0;double best_cost=INFINITY;
  for(unsigned m=0;m<corners;m++){size_t k[LAB_SEARCH_VARIABLES];corner(s,m,k);double v=lab_search_cost(s,k);if(v<best_cost){best_cost=v;best=m;}}
  size_t p[LAB_SEARCH_VARIABLES];corner(s,best,p);
  LabSearchClass cls=need(c,p);if(c->need)return;
  if(cls==LAB_SEARCH_ADMISSIBLE){finish(c,LAB_SEARCH_OPTIMUM);return;}
 }else{
  size_t at[LAB_SEARCH_VARIABLES]={0};for(unsigned i=0;i<n;i++)at[i]=nearest(s->base[i],s->points[i]);
  LabSearchClass cls=need(c,at);if(c->need)return;
  if(cls==LAB_SEARCH_ADMISSIBLE){finish(c,LAB_SEARCH_OPTIMUM);return;}
 }
 {LabSearchClass cls=need(c,start);if(c->need)return;
  if(cls!=LAB_SEARCH_ADMISSIBLE){finish(c,LAB_SEARCH_NONE_ADMISSIBLE);return;}}
 /* pattern search from the safe corner (admissible): the step halves from about a quarter of the largest grid down to one */
 size_t widest=0;for(unsigned i=0;i<n;i++)if(s->points[i]>widest)widest=s->points[i];
 size_t h=1;while(h*2<=(widest-1)/4)h*=2;
 size_t current[LAB_SEARCH_VARIABLES];memcpy(current,start,sizeof current);
 for(;;){
  Candidate list[26];unsigned count=0;double here=lab_search_cost(s,current);
  unsigned moves=1;for(unsigned i=0;i<n;i++)moves*=3;
  for(unsigned m=0;m<moves;m++){
   long long e[LAB_SEARCH_VARIABLES]={0};unsigned r=m;bool zero=true,inside=true;
   for(unsigned i=0;i<n;i++){e[i]=(long long)(r%3)-1;r/=3;if(e[i])zero=false;}
   if(zero)continue;
   Candidate cand={0};
   for(unsigned i=0;i<n&&inside;i++){long long v=(long long)current[i]+e[i]*(long long)h;if(v<0||v>=(long long)s->points[i])inside=false;else cand.k[i]=(size_t)v;}
   if(!inside)continue;
   cand.cost=lab_search_cost(s,cand.k);if(!(cand.cost<here))continue;
   list[count++]=cand;
  }
  qsort(list,count,sizeof *list,compare);
  bool moved=false,trusted=!violated(s,c->h,c->count);
  for(unsigned m=0;m<count&&!moved;m++){
   LabSearchClass cls=known(c,list[m].k);
   if(cls==LAB_SEARCH_UNKNOWN){
    if(trusted&&dominated(c,list[m].k))continue;
    need(c,list[m].k);return;
   }
   if(cls==LAB_SEARCH_ADMISSIBLE){memcpy(current,list[m].k,sizeof current);moved=true;}
  }
  if(moved)continue;
  if(h>1){h/=2;continue;}
  if(n==2&&!s->reach){walk(c);return;}
  finish(c,LAB_SEARCH_LOCAL);return;
 }
}

bool lab_search_step(const LabSearchSpec *s,const LabSearchEntry *history,size_t count,LabSearchStep *out){
 if(!s||!out||s->n<1||s->n>LAB_SEARCH_VARIABLES||(count&&!history))return false;
 for(unsigned i=0;i<s->n;i++)if(s->points[i]<2||s->points[i]>LAB_SEARCH_POINTS||(s->direction[i]!=1&&s->direction[i]!=-1))return false;
 if(s->reach){for(unsigned i=0;i<s->n;i++)if(!isfinite(s->base[i]))return false;}else if(!s->cost)return false;
 for(size_t i=0;i<count;i++){
  if(history[i].cls==LAB_SEARCH_UNKNOWN||(unsigned)history[i].cls>LAB_SEARCH_UNDETERMINED)return false;
  for(unsigned v=0;v<s->n;v++)if(history[i].k[v]>=s->points[v])return false;
  for(size_t j=0;j<i;j++)if(same(s,history[i].k,history[j].k)&&history[i].cls!=history[j].cls)return false;
 }
  memset(out,0,sizeof *out);out->monotone_violated=violated(s,history,count);
 Ctx c={.s=s,.h=history,.count=count,.out=out};
 if(s->n==1)one_variable(&c);else several(&c);
 return true;
}
