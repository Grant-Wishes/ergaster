/* Phase 24C-B: the search policy of the deterministic task engine, alone, on analytic problems. The policy is a pure function of the history of evaluated points (include/lab/task_search.h), so
   every property below is checked on the function itself, against an exhaustive scan of the same grid:
     one variable    the answer is the exact boundary on every grid size and every position of the threshold, in at most 2 + ceil(log2 N) evaluations, for a cost that rises or falls with the index and a
                     declared safe direction that agrees or disagrees with it;
     REACH           the admissible point of least change, with the design on the grid, between two points and outside it;
     two variables   EXACT: equal to the exhaustive scan on 1200 random linear, curved and kinked problems with an active constraint, in a small fraction of the grid (a local search alone stalls
                     on the oblique case below: the second phase walks the frontier);
     three variables a LOCAL optimum: admissible, a few steps of the objective from the exhaustive one, far fewer evaluations than the grid;
     honesty         UNDETERMINED is never admissible and is never proof of absence (NOT_DETERMINABLE); a point that FAILED prunes only the points at least as unsafe, and a history that
                     contradicts the monotone assumption is reported; no point is evaluated twice;
     determinism     replaying any prefix of the history asks for the same next point; invalid specifications and inconsistent histories are refused. */
#include "lab/task_search.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#define CHECK(x) do{if(!(x)){fprintf(stderr,"FAIL task_search %s:%d %s\n",__FILE__,__LINE__,#x);exit(1);}}while(0)

typedef LabSearchClass (*Oracle)(void *user,const size_t k[3]);
typedef struct {LabSearchSpec spec;Oracle oracle;void *user;LabSearchEntry history[4096];size_t count;LabSearchStep last;unsigned evaluations;} Run;
static LabSearchClass lookup(const Run *r,const size_t *k){for(size_t i=0;i<r->count;i++){bool same=true;for(unsigned v=0;v<r->spec.n;v++)same&=r->history[i].k[v]==k[v];if(same)return r->history[i].cls;}return LAB_SEARCH_UNKNOWN;}
/* the engine loop: ask, evaluate with the oracle, append, ask again; `limit` evaluations at most (a budget) */
static void drive(Run *r,size_t limit){
 r->count=0;r->evaluations=0;
 for(;;){
  CHECK(lab_search_step(&r->spec,r->history,r->count,&r->last));
  if(r->last.status!=LAB_SEARCH_NEXT)return;
  CHECK(lookup(r,r->last.next)==LAB_SEARCH_UNKNOWN);                      /* a point is never asked twice */
  if(r->count>=limit)return;
  LabSearchEntry e={.cls=r->oracle(r->user,r->last.next)};memcpy(e.k,r->last.next,sizeof e.k);
  CHECK(e.cls!=LAB_SEARCH_UNKNOWN);r->history[r->count++]=e;r->evaluations++;
  CHECK(r->count<4096);
 }
}
/* exhaustive scan of the grid: the best admissible point by cost, ties to the lowest index vector */
static bool exhaustive(const Run *r,size_t best[3],double *cost){
 bool found=false;size_t k[3]={0,0,0};unsigned n=r->spec.n;
 for(;;){
  if(r->oracle(r->user,k)==LAB_SEARCH_ADMISSIBLE){
   double c=lab_search_cost(&r->spec,k);
   if(!found||c<*cost){found=true;*cost=c;memcpy(best,k,3*sizeof *k);}
  }
  unsigned v=0;while(v<n&&++k[v]==r->spec.points[v]){k[v]=0;v++;}
  if(v==n)break;
 }
 return found;
}
static unsigned ceil_log2(size_t n){unsigned b=0;while(((size_t)1<<b)<n)b++;return b;}

/* ---- one variable ---- */
typedef struct {size_t threshold;bool upward;} Threshold;           /* admissible when k >= threshold (upward) or k <= threshold */
static LabSearchClass threshold_oracle(void *user,const size_t k[3]){const Threshold *t=user;return (t->upward?k[0]>=t->threshold:k[0]<=t->threshold)?LAB_SEARCH_ADMISSIBLE:LAB_SEARCH_FAILS;}
static double rising(void *user,const size_t k[3]){(void)user;return (double)k[0];}
static double falling(void *user,const size_t k[3]){(void)user;return -(double)k[0];}
static void one_variable(void){
 unsigned checked=0;
 for(size_t n=2;n<=70;n++){
  /* four problems: safe direction up or down, and an objective that rises with the index (the objective and the safety disagree when the safe direction is up) or falls */
  for(int up=0;up<2;up++)for(int rises=0;rises<2;rises++){
   for(size_t t=0;t<=n;t++){
    Threshold th={t,up==1};
    Run r={.spec={.n=1,.points={n},.direction={up?1:-1},.cost=rises?rising:falling},.oracle=threshold_oracle,.user=&th};
    drive(&r,4096);
    size_t want[3];double cost;bool exists=exhaustive(&r,want,&cost);
    CHECK(exists==r.last.found);
    if(exists){
     CHECK(r.last.best[0]==want[0]);
     CHECK(r.evaluations<=2+ceil_log2(n));
     CHECK(r.last.status==LAB_SEARCH_OPTIMUM||r.last.status==LAB_SEARCH_BRACKETED);
     CHECK(r.last.monotone_violated==false);
     if(r.evaluations==1)CHECK(r.last.status==LAB_SEARCH_OPTIMUM);
    }else{CHECK(r.last.status==LAB_SEARCH_NONE_ADMISSIBLE);CHECK(r.evaluations<=2);}       /* the end with the best objective and the safe end: two evaluations say so */
    checked++;
   }
  }
 }
 CHECK(checked>10000);
 /* the objective and the safety agree: the best end is the safe end and is the only point that needs judging when it fails */
 {Threshold th={60,true};Run r={.spec={.n=1,.points={50},.direction={1},.cost=falling},.oracle=threshold_oracle,.user=&th};drive(&r,10);CHECK(r.last.status==LAB_SEARCH_NONE_ADMISSIBLE&&r.evaluations==1);}
}

/* ---- REACH: the least change ---- */
static void reach_one_variable(void){
 for(size_t n=2;n<=40;n++)for(int up=0;up<2;up++)for(size_t t=0;t<=n;t++)for(int half=0;half<5;half++){
  double base=half==0?-1.3:half==4?(double)n+0.6:(double)(n-1)*(half-1)/3.0+(half==2?0.4:0.0);   /* outside the grid on either side, on a point, between two points */
  Threshold th={t,up==1};
  Run r={.spec={.n=1,.points={n},.direction={up?1:-1},.reach=true,.base={base}},.oracle=threshold_oracle,.user=&th};
  drive(&r,4096);
  size_t want[3];double cost;bool exists=exhaustive(&r,want,&cost);
  CHECK(exists==r.last.found);
  if(exists){
   CHECK(lab_search_cost(&r.spec,r.last.best)<=cost+1e-12);                      /* the least change on the grid: the admissible region is on the safe side, so the nearest point is on it */
   CHECK(r.evaluations<=2+ceil_log2(n));
  }else CHECK(r.last.status==LAB_SEARCH_NONE_ADMISSIBLE);
 }
}

/* ---- several variables ---- */
typedef struct {double w[3];double threshold;int kind;} Constraint;     /* kind 0: w.k >= T; 1: product of (k+1) powers; 2: the lowest of two bending planes of a section b x t */
static double value_of(const Constraint *c,const size_t k[3],unsigned n){
 if(c->kind==0){double s=0;for(unsigned i=0;i<n;i++)s+=c->w[i]*(double)k[i];return s;}
 if(c->kind==1){double s=1;for(unsigned i=0;i<n;i++)s*=pow((double)k[i]+1,c->w[i]);return s;}
 double a=c->w[0]*pow((double)k[0]+1,3)*((double)k[1]+1),b=c->w[1]*pow((double)k[1]+1,3)*((double)k[0]+1);return a<b?a:b;
}
typedef struct {Constraint c;unsigned n;double cost[3];} Problem;
static LabSearchClass problem_oracle(void *user,const size_t k[3]){const Problem *p=user;return value_of(&p->c,k,p->n)>=p->c.threshold?LAB_SEARCH_ADMISSIBLE:LAB_SEARCH_FAILS;}
static double problem_cost(void *user,const size_t k[3]){const Problem *p=user;double s=0;for(unsigned i=0;i<p->n;i++)s+=p->cost[i]*(double)(k[i]+(p->c.kind==2?1:0));if(p->c.kind==2)s=(double)(k[0]+1)*(double)(k[1]+1)*p->cost[0];return s;}
static unsigned long long state=88172645463325252ull;
static unsigned long long next_random(void){state^=state<<13;state^=state>>7;state^=state<<17;return state;}
static double uniform(double a,double b){return a+(b-a)*(double)(next_random()>>11)/9007199254740992.0;}
typedef struct {unsigned runs,exact;double worst_gap_steps;size_t max_evaluations,grid;} Stats;
static void several_variables(void){
 /* the oblique case first: min k0+k1 subject to 3 k0 + 5 k1 >= 53 on a 41 x 41 grid; the exhaustive optimum (cost 11) is on the boundary and a local search ends at cost 13 */
 {Problem p={.c={.w={3,5,0},.threshold=53,.kind=0},.n=2,.cost={1,1,0}};
  Run r={.spec={.n=2,.points={41,41},.direction={1,1},.cost=problem_cost,.user=&p},.oracle=problem_oracle,.user=&p};
  drive(&r,4096);size_t want[3];double cost;CHECK(exhaustive(&r,want,&cost));
  CHECK(cost==11);
  CHECK(r.last.found&&r.last.status==LAB_SEARCH_FRONTIER);
  CHECK(lab_search_cost(&r.spec,r.last.best)==cost);                           /* two variables: the exact optimum of the grid */
  CHECK(r.evaluations<=1+15+41+41+7);                                          /* the corners, the local phase, then at most N0 + N1 + log N1 points of the frontier */
  CHECK(r.evaluations<41*41/10);
  {Run local=r;drive(&local,15);CHECK(local.count==15);size_t best[3];CHECK(lab_search_best(&local.spec,local.history,local.count,best));CHECK(problem_oracle(&p,best)==LAB_SEARCH_ADMISSIBLE);}   /* a budget keeps what the local phase found */
  CHECK(!r.last.monotone_violated);}
 /* the counter-example of the review: min 3x + 5y subject to 3x + 5y >= 16, x, y in 0..12; the local optimum of the axes and diagonals is (6,0) at 18, the optimum (2,2) at 16 */
 {Problem p={.c={.w={3,5,0},.threshold=16,.kind=0},.n=2,.cost={3,5,0}};
  Run r={.spec={.n=2,.points={13,13},.direction={1,1},.cost=problem_cost,.user=&p},.oracle=problem_oracle,.user=&p};
  drive(&r,4096);size_t want[3];double cost;CHECK(exhaustive(&r,want,&cost));CHECK(cost==16);
  CHECK(lab_search_cost(&r.spec,r.last.best)==cost);}
 /* random problems of the three kinds, 2 and 3 variables; the gap to the exhaustive optimum is measured in steps of the objective (the dearest single step) */
 Stats stats[2]={{0}};
 for(unsigned n=2;n<=3;n++)for(int kind=0;kind<3;kind++){
  if(kind==2&&n==3)continue;
  for(int trial=0;trial<(n==2?400:60);trial++){
   Problem p={.n=n};p.c.kind=kind;
   size_t points[3]={(size_t)(8+next_random()%24),(size_t)(8+next_random()%24),(size_t)(6+next_random()%10)};
   if(kind==2){p.c.w[0]=uniform(0.5,2);p.c.w[1]=uniform(0.5,2);p.cost[0]=uniform(0.5,2);}
   for(unsigned i=0;i<n;i++){if(kind!=2){p.c.w[i]=kind==0?uniform(0.5,5):uniform(0.4,2.5);p.cost[i]=uniform(0.5,3);}}
   size_t top[3]={points[0]-1,points[1]-1,points[2]-1};double max_value=value_of(&p.c,top,n);
   p.c.threshold=max_value*uniform(0.05,0.9);
   Run r={.spec={.n=n,.points={points[0],points[1],points[2]},.direction={1,1,1},.cost=problem_cost,.user=&p},.oracle=problem_oracle,.user=&p};
   drive(&r,4096);size_t want[3];double cost=0;bool exists=exhaustive(&r,want,&cost);
   CHECK(exists==r.last.found);
   if(!exists)continue;
   CHECK(r.last.status==(n==2?LAB_SEARCH_FRONTIER:LAB_SEARCH_LOCAL)||r.last.status==LAB_SEARCH_OPTIMUM);
   CHECK(problem_oracle(&p,r.last.best)==LAB_SEARCH_ADMISSIBLE);               /* a proposal is always a point that was evaluated admissible */
   CHECK(!r.last.monotone_violated);
   double step=0;for(unsigned i=0;i<n;i++){size_t a[3]={want[0],want[1],want[2]},b[3]={want[0],want[1],want[2]};if(a[i]+1<points[i])a[i]++;if(b[i]>0)b[i]--;double d=fabs(lab_search_cost(&r.spec,a)-lab_search_cost(&r.spec,b))/2;if(d>step)step=d;}
   double gap=(lab_search_cost(&r.spec,r.last.best)-cost)/(step>0?step:1);
   Stats *s=stats+(n-2);s->runs++;s->exact+=gap<=1e-9;if(gap>s->worst_gap_steps)s->worst_gap_steps=gap;
   size_t grid=points[0]*points[1]*(n==3?points[2]:1);if(r.evaluations>s->max_evaluations){s->max_evaluations=r.evaluations;s->grid=grid;}
   if(n==2)CHECK(gap<=1e-9);                                                     /* two variables: exact */
   else CHECK(gap<=6.0);                                                        /* three variables: a LOCAL optimum, a few steps of the objective from the exhaustive one (measured: about 60 % exact, worst about 5) */
   CHECK(r.evaluations*2<=grid||grid<120);                                      /* far fewer evaluations than the grid */
  }
 }
 printf("several variables: 2 variables %u runs, %u exact, worst gap %.3f steps, at most %zu evaluations (grid %zu); 3 variables %u runs, %u exact, worst gap %.3f steps, at most %zu evaluations (grid %zu)\n",
        stats[0].runs,stats[0].exact,stats[0].worst_gap_steps,stats[0].max_evaluations,stats[0].grid,stats[1].runs,stats[1].exact,stats[1].worst_gap_steps,stats[1].max_evaluations,stats[1].grid);
 CHECK(stats[0].runs>=800&&stats[0].exact==stats[0].runs);
}

/* ---- honesty ---- */
typedef struct {size_t threshold,undetermined_from,undetermined_to;} Noisy;
static LabSearchClass noisy_oracle(void *user,const size_t k[3]){const Noisy *t=user;if(k[0]>=t->undetermined_from&&k[0]<=t->undetermined_to)return LAB_SEARCH_UNDETERMINED;return k[0]>=t->threshold?LAB_SEARCH_ADMISSIBLE:LAB_SEARCH_FAILS;}
static LabSearchClass never_judged(void *user,const size_t k[3]){(void)user;(void)k;return LAB_SEARCH_UNDETERMINED;}
static LabSearchClass never_met(void *user,const size_t k[3]){(void)user;(void)k;return LAB_SEARCH_FAILS;}
static void honesty(void){
 /* the safe end cannot be judged: not "no solution" but "cannot say" */
 {Run r={.spec={.n=1,.points={20},.direction={1},.cost=rising},.oracle=never_judged};drive(&r,100);CHECK(r.last.status==LAB_SEARCH_NOT_DETERMINABLE&&!r.last.found&&r.evaluations==2);}
 {Run r={.spec={.n=1,.points={20},.direction={1},.cost=rising},.oracle=never_met};drive(&r,100);CHECK(r.last.status==LAB_SEARCH_NONE_ADMISSIBLE&&!r.last.found&&r.evaluations==2);}
 {Problem p={.c={.kind=0},.n=2};Run r={.spec={.n=2,.points={9,9},.direction={1,1},.cost=problem_cost,.user=&p},.oracle=never_judged};drive(&r,100);CHECK(r.last.status==LAB_SEARCH_NOT_DETERMINABLE&&!r.last.found);r.oracle=never_met;drive(&r,100);CHECK(r.last.status==LAB_SEARCH_NONE_ADMISSIBLE);}
 /* a band of undetermined points around the threshold (the evidence band straddles the limit): the answer is the first point above it that WAS judged admissible, never an undetermined one */
 for(size_t from=2;from<=12;from++)for(size_t width=0;width<=4;width++){
  Noisy t={.threshold=from+width/2,.undetermined_from=from,.undetermined_to=from+width};
  Run r={.spec={.n=1,.points={30},.direction={1},.cost=rising},.oracle=noisy_oracle,.user=&t};drive(&r,100);
  CHECK(r.last.found&&noisy_oracle(&t,r.last.best)==LAB_SEARCH_ADMISSIBLE);
  CHECK(r.last.best[0]==from+width+1||width==0);                               /* above the whole undetermined band */
  CHECK(r.last.best[0]<=from+width+1);
 }
 /* pruning: a failing point stops the points that are at least as unsafe; an undetermined one does not, so the same problem costs more evaluations and gives the same best cost */
 {Problem p={.c={.w={1,1,0},.threshold=14,.kind=0},.n=2,.cost={1,1,0}};
  Run fails={.spec={.n=2,.points={12,12},.direction={1,1},.cost=problem_cost,.user=&p},.oracle=problem_oracle,.user=&p};drive(&fails,1000);CHECK(fails.last.found);
  LabSearchEntry history[1024];size_t count=0;LabSearchStep step;
  for(;;){CHECK(lab_search_step(&fails.spec,history,count,&step));if(step.status!=LAB_SEARCH_NEXT)break;LabSearchEntry e={.cls=problem_oracle(&p,step.next)==LAB_SEARCH_ADMISSIBLE?LAB_SEARCH_ADMISSIBLE:LAB_SEARCH_UNDETERMINED};memcpy(e.k,step.next,sizeof e.k);history[count++]=e;}
  CHECK(step.found&&count>=fails.evaluations);
  CHECK(lab_search_cost(&fails.spec,step.best)==lab_search_cost(&fails.spec,fails.last.best));}
 /* the assumption can be contradicted by the evidence: a point that FAILED is safer than a point that MET */
 {Run r={.spec={.n=1,.points={20},.direction={1},.cost=rising}};LabSearchStep step;
  LabSearchEntry fine[2]={{.k={3},.cls=LAB_SEARCH_ADMISSIBLE},{.k={8},.cls=LAB_SEARCH_FAILS}};
  CHECK(lab_search_step(&r.spec,fine,2,&step)&&step.monotone_violated);
  LabSearchEntry ok[2]={{.k={3},.cls=LAB_SEARCH_FAILS},{.k={8},.cls=LAB_SEARCH_ADMISSIBLE}};
  CHECK(lab_search_step(&r.spec,ok,2,&step)&&!step.monotone_violated);
  LabSearchEntry undetermined[2]={{.k={3},.cls=LAB_SEARCH_ADMISSIBLE},{.k={8},.cls=LAB_SEARCH_UNDETERMINED}};
  CHECK(lab_search_step(&r.spec,undetermined,2,&step)&&!step.monotone_violated);          /* a point that could not be judged contradicts nothing */
  r.spec.direction[0]=-1;CHECK(lab_search_step(&r.spec,fine,2,&step)&&!step.monotone_violated);   /* with the other safe direction the same history is consistent */
  /* two variables: with the contradiction in the history the pruning is off */
  Problem p={.c={.w={1,1,0},.threshold=14,.kind=0},.n=2,.cost={1,1,0}};
  LabSearchSpec spec={.n=2,.points={12,12},.direction={1,1},.cost=problem_cost,.user=&p};
  LabSearchEntry two[3]={{.k={11,11},.cls=LAB_SEARCH_ADMISSIBLE},{.k={5,5},.cls=LAB_SEARCH_FAILS},{.k={1,1},.cls=LAB_SEARCH_ADMISSIBLE}};
  CHECK(lab_search_step(&spec,two,3,&step)&&step.monotone_violated);}
}

/* ---- determinism, budgets, invalid input ---- */
static void determinism(void){
 Problem p={.c={.w={2,3,1.5},.threshold=60,.kind=0},.n=3,.cost={1,2,1}};
 Run r={.spec={.n=3,.points={14,14,14},.direction={1,1,1},.cost=problem_cost,.user=&p},.oracle=problem_oracle,.user=&p};drive(&r,4096);
 CHECK(r.last.found);
 /* replaying every prefix of the history asks for the same next point as the run did at that moment; a run cut by a budget is a prefix */
 for(size_t cut=0;cut<=r.count;cut++){
  LabSearchStep step;CHECK(lab_search_step(&r.spec,r.history,cut,&step));
  if(cut<r.count){CHECK(step.status==LAB_SEARCH_NEXT);CHECK(!memcmp(step.next,r.history[cut].k,sizeof step.next));}
  else CHECK(step.status!=LAB_SEARCH_NEXT);
 }
 Run again=r;drive(&again,4096);CHECK(again.count==r.count&&!memcmp(again.history,r.history,r.count*sizeof *r.history));
 for(size_t budget=1;budget<r.count;budget+=5){Run cut=r;drive(&cut,budget);CHECK(cut.count==budget&&!memcmp(cut.history,r.history,budget*sizeof *r.history));
  size_t best[3];bool any=lab_search_best(&cut.spec,cut.history,cut.count,best);if(any)CHECK(problem_oracle(&p,best)==LAB_SEARCH_ADMISSIBLE);}
 /* invalid specifications and inconsistent histories */
 LabSearchStep step;LabSearchSpec bad=r.spec;
 bad.n=0;CHECK(!lab_search_step(&bad,NULL,0,&step));bad=r.spec;bad.n=4;CHECK(!lab_search_step(&bad,NULL,0,&step));bad=r.spec;bad.points[1]=1;CHECK(!lab_search_step(&bad,NULL,0,&step));
 bad=r.spec;bad.points[2]=LAB_SEARCH_POINTS+1;CHECK(!lab_search_step(&bad,NULL,0,&step));bad=r.spec;bad.cost=NULL;CHECK(!lab_search_step(&bad,NULL,0,&step));
 bad=r.spec;bad.reach=true;bad.base[0]=NAN;CHECK(!lab_search_step(&bad,NULL,0,&step));
 bad=r.spec;bad.direction[1]=0;CHECK(!lab_search_step(&bad,NULL,0,&step));bad=r.spec;bad.direction[2]=2;CHECK(!lab_search_step(&bad,NULL,0,&step));   /* the safe direction is required */
 LabSearchEntry two[2]={{.k={1,1,1},.cls=LAB_SEARCH_ADMISSIBLE},{.k={1,1,1},.cls=LAB_SEARCH_FAILS}};CHECK(!lab_search_step(&r.spec,two,2,&step));
 two[1].cls=LAB_SEARCH_ADMISSIBLE;CHECK(lab_search_step(&r.spec,two,2,&step));
 two[1].k[0]=99;CHECK(!lab_search_step(&r.spec,two,2,&step));two[1].k[0]=0;two[1].cls=LAB_SEARCH_UNKNOWN;CHECK(!lab_search_step(&r.spec,two,2,&step));
 CHECK(!lab_search_step(NULL,NULL,0,&step)&&!lab_search_step(&r.spec,NULL,0,NULL)&&!lab_search_step(&r.spec,NULL,3,&step));
}

/* ---- REACH with several variables: the nearest admissible point to the design ---- */
static void reach_several(void){
 Problem p={.c={.w={3,5,0},.threshold=53,.kind=0},.n=2,.cost={1,1,0}};
 /* the design (10, 3) is in the infeasible half; the least change is on the boundary 3 k0 + 5 k1 = 53 (a local search: a few steps of the distance from the exhaustive one) */
 Run r={.spec={.n=2,.points={21,21},.direction={1,1},.reach=true,.base={10,3}},.oracle=problem_oracle,.user=&p};drive(&r,4096);
 size_t want[3];double cost;CHECK(exhaustive(&r,want,&cost));
 CHECK(r.last.found&&problem_oracle(&p,r.last.best)==LAB_SEARCH_ADMISSIBLE);
 CHECK(lab_search_cost(&r.spec,r.last.best)<=cost+6.0&&r.last.status==LAB_SEARCH_LOCAL);
 /* a design that is already admissible: one evaluation */
 Run ok={.spec={.n=2,.points={21,21},.direction={1,1},.reach=true,.base={15,12}},.oracle=problem_oracle,.user=&p};drive(&ok,4096);
 CHECK(ok.last.status==LAB_SEARCH_OPTIMUM&&ok.evaluations==1&&ok.last.best[0]==15&&ok.last.best[1]==12);
 /* nothing is admissible: the design and the safe corner say so */
 Problem none={.c={.w={1,1,0},.threshold=1000,.kind=0},.n=2,.cost={1,1,0}};
 Run no={.spec={.n=2,.points={21,21},.direction={1,1},.reach=true,.base={10,3}},.oracle=problem_oracle,.user=&none};drive(&no,4096);
 CHECK(no.last.status==LAB_SEARCH_NONE_ADMISSIBLE&&!no.last.found&&no.evaluations==2);
}
int main(void){
 one_variable();reach_one_variable();several_variables();honesty();determinism();reach_several();
 printf("task_search: all checks passed\n");
 return 0;
}
