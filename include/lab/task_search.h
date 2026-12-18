#ifndef LAB_TASK_SEARCH_H
#define LAB_TASK_SEARCH_H
#include <stdbool.h>
#include <stddef.h>
/* Phase 24C. The search policy of the deterministic task engine: a PURE function of what has been evaluated so far. It holds no state, calls nothing that solves, reads no clock and no random
   number: `lab_search_step` takes the specification and the history of evaluated grid points and answers either "evaluate this point next" or "finished, and this is how". The engine
   (task_engine.c) evaluates the point, appends it to the history and asks again, so that
     * the sequence of points is a function of the verdicts alone (two runs with the same verdicts give the same attempts, whatever the number of worker threads);
     * a run that is cancelled leaves exactly a PREFIX of the sequence of a run that is not;
     * the policy is tested alone on analytic problems, against an exhaustive scan of the same grid (tests/test_task_search.c), before any solver is involved.
   docs/TASK_ENGINE.md has the reasoning behind each rule.

   THE GRID. Variable i takes the values lo_i + k_i * step_i, k_i = 0 .. points[i]-1; a point is the vector k. Every candidate is on the grid: "respect the minimal significant step" is structural.
   DIRECTION: the person states, per variable, in which direction the requirements are easier to meet (+1: a larger index is safer, -1: a smaller one). It is never inferred from the objective: a
   shorter cantilever is lighter AND safer.
   COST, lower is better: for MINIMIZE / MAXIMIZE a function of the point supplied by the caller (the objective, negated for MAXIMIZE); for REACH the L1 distance, in steps, from `base` (the
   current design as grid coordinates, real valued): the least change that satisfies the requirements.
   CLASS of an evaluated point: ADMISSIBLE only when every requirement was MEETS (the caller's decision, never the search's); FAILS when a requirement failed; UNDETERMINED for everything else
   (evidence insufficient, band across the limit, a solve that failed, not evaluated). UNDETERMINED is never admissible.
   ASSUMPTION, stated and reported: the requirements are monotone in every variable (a step in the safer direction never makes them harder to meet). The search relies on it to (a) take the safe
   corner as the point where the search starts and as the proof of "nothing is admissible", (b) bracket and walk the frontier, and (c) skip a candidate that is at least as unsafe in every variable as
   a point that FAILED. It never relies on it to ACCEPT: the proposal is always a point that was evaluated admissible. Whenever the history contradicts the assumption (a point that FAILED is at
   least as safe as one that MET) `monotone_violated` is set, the skipping stops, and no result may be called optimal. */
#define LAB_SEARCH_VARIABLES 3
#define LAB_SEARCH_POINTS 4096         /* grid points per variable */
typedef enum {LAB_SEARCH_UNKNOWN,LAB_SEARCH_ADMISSIBLE,LAB_SEARCH_FAILS,LAB_SEARCH_UNDETERMINED} LabSearchClass;
typedef struct {
 unsigned n;                           /* variables, 1..3 */
 size_t points[LAB_SEARCH_VARIABLES];  /* grid size per variable, 2..LAB_SEARCH_POINTS */
 signed char direction[LAB_SEARCH_VARIABLES];   /* +1 or -1 per variable: the safer direction (required) */
 bool reach;                           /* cost = L1 distance from `base`; otherwise `cost` */
 double base[LAB_SEARCH_VARIABLES];    /* REACH: the current design in grid coordinates (may lie between two grid points, or outside the grid) */
 double (*cost)(void *user,const size_t k[LAB_SEARCH_VARIABLES]);void *user;   /* not REACH: pure, cheap, deterministic (the caller memoizes what costs a CAD rebuild) */
} LabSearchSpec;
typedef struct {size_t k[LAB_SEARCH_VARIABLES];LabSearchClass cls;} LabSearchEntry;
typedef enum {
 LAB_SEARCH_NEXT,          /* evaluate `next` */
 LAB_SEARCH_OPTIMUM,       /* the best point of the range is admissible: nothing better exists on the grid (a bound of the range) */
 LAB_SEARCH_BRACKETED,     /* one variable: the neighbour of the answer on the better side was evaluated and is not admissible; with a monotone requirement nothing better exists */
 LAB_SEARCH_FRONTIER,      /* two variables: the whole frontier of the admissible set was walked: the optimum of the grid for requirements monotone in both variables and a cost that does not fall in the safe direction */
 LAB_SEARCH_LOCAL,         /* several variables: no strictly better neighbour at the finest step is admissible: a local optimum of the grid (REACH, three variables) */
 LAB_SEARCH_NONE_ADMISSIBLE, /* every point that was needed was judged and none is admissible */
 LAB_SEARCH_NOT_DETERMINABLE /* none is admissible and at least one could not be judged (evidence insufficient, solve failed): the engine cannot say there is none */
} LabSearchStatus;
typedef struct {
 LabSearchStatus status;
 size_t next[LAB_SEARCH_VARIABLES];    /* LAB_SEARCH_NEXT */
 bool found;size_t best[LAB_SEARCH_VARIABLES];   /* the admissible entry of the history with the lowest cost (ties: the lowest index vector), when the search has finished */
 bool monotone_violated;               /* the history contradicts the assumption of monotone requirements */
} LabSearchStep;
/* LAB_SEARCH_NEXT never repeats a point of `history`. Returns false for an invalid specification (n, sizes, REACH without base, a missing cost) or a history that is inconsistent
   (a point outside the grid, the same point twice with different classes). */
bool lab_search_step(const LabSearchSpec *spec,const LabSearchEntry *history,size_t count,LabSearchStep *out);
/* The best admissible entry of a history under the cost of the specification, also when the search has not finished (a budget that ends the run keeps it). false when there is none. */
bool lab_search_best(const LabSearchSpec *spec,const LabSearchEntry *history,size_t count,size_t best[LAB_SEARCH_VARIABLES]);
double lab_search_cost(const LabSearchSpec *spec,const size_t k[LAB_SEARCH_VARIABLES]);
#endif
