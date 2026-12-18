# The deterministic task engine

Phase 24C. How a task is solved without a language model: a search policy that chooses the points, an evaluator that turns a point into the verdicts of Phase 24B, a runner that drives them one step at a time,
and the journal that records what happened ([TASKS.md](TASKS.md) has the model, the state machine and the words; this page has the method and the reasons for it).

```
policy (task_search.c)     pure function: (grid, cost, declared safe direction, history of evaluated points) -> the next point, or the end
evaluator (task_engine.c)  point -> verdict of every requirement: one verification ladder per distinct study, as jobs (24B), judged by lab_requirement_evaluate
runner (task_engine.c)     steps the two on the authoritative thread, records attempts, ends the run (summary, proposal variant, state), cancels
context (task_context.c)   the frozen project, requirements and hashes; materializes points; builds attempts
```

## The policy

The policy is a **pure function of the history**: no state, no clock, no random number. `lab_search_step(spec, history)` answers *evaluate this point next* or *finished*; the runner evaluates the point, appends
the class of the result (`ADMISSIBLE`, `FAILS`, `UNDETERMINED`) and asks again. Consequences that are tested, not hoped for: the attempts of a run are a function of the verdicts alone (two runs give the same attempts, whatever the number
of workers or the timing of the solves); a run that is cancelled leaves exactly a prefix of the attempts of the run that is not; the policy can be tested alone, on analytic problems, against an exhaustive
scan of the same grid (`tests/test_task_search.c`, 10 000 one-variable problems, 1 200 two-variable ones), before any solver is involved.

**Cost and class.** The cost is what is minimized: the objective (the mass of the Parts that own the variables, or the value of a variable; negated to maximize), or for `REACH` the distance from the current design in
steps. The class of an evaluated point is `ADMISSIBLE` only when every requirement MEETS (the runner's decision, never the policy's), `FAILS` when a requirement failed, `UNDETERMINED` for everything else (insufficient
evidence, a band across the limit, a solve that failed). `UNDETERMINED` is never admissible and is never taken as evidence that a point fails.

**The assumption.** The requirements are monotone in every variable in the direction the person declared safer. The policy uses it to take the safe corner as the start and as the proof of "nothing is admissible",
to bracket and to walk, and to skip a candidate that is at least as unsafe in every variable as a point that **failed** (never as one that was undetermined). It never uses it to *accept*: a proposal is always a point that
was evaluated and judged admissible. If the history contradicts it (a point that failed is at least as safe as one that met) the skipping stops, the run says so, and no result is called optimal.

**One variable: bracketing and bisection.** Let P be the end of the range with the better objective and S the safe end. Evaluate P: if it is admissible it is the optimum of the grid and nothing was assumed (one
evaluation). Otherwise evaluate S: if it is not admissible there is no solution under the assumption (two evaluations); if P and S are the same end, P alone says so. Then bisect between the inadmissible and the admissible point on the
grid index until they are adjacent: at most 2 + ⌈log₂ N⌉ evaluations, no derivatives, no tuning, and the evaluated neighbour on the better side is the evidence that nothing better is in reach. An `UNDETERMINED` point
in the middle is treated as not admissible for the bracket (conservative) and said so; the proposal is the admissible end. The band of a mesh study makes a zone of undetermined points of about one or two steps around
the threshold at most (±1.5 % of the factor is ±0.5 % of a wall that scales as t³).

**`REACH`.** Evaluate the grid point nearest to the current design; if it is admissible, that is the least change. Otherwise the safe end, then the boundary between them by bisection. The current design itself is always the first
attempt of a run (the baseline), off the grid if it is off the grid; when it already meets everything the run ends there ("nothing to change").

**Two variables: pattern search, then the frontier.** From the safe corner, the pattern search polls the full neighbourhood {−1, 0, 1}² of the grid (not only the axes), strictly better neighbours first, the first admissible one
wins, the step halves from about a quarter of the grid to one. Axes alone stall: for the objective f = w·x and the constraint c·x ≥ b, a point on the boundary has no axis move that is feasible and improving (an axis move
away from the boundary side lowers c·x), while the improving feasible directions are combinations of axes; the diagonals supply some of them, not all. On the grid even the full neighbourhood can stop on a staircase of the
oblique boundary (min x + y subject to 3x + 5y ≥ 53 on 41 × 41 points: the local search ends at cost 13, the optimum is 11, five steps away along the boundary). So the policy continues with an **exact second phase**. In the
coordinates u that grow in the safe direction the admissible set is an upper set and its frontier f(u₀), the smallest admissible u₁ in each column, does not increase with u₀. The policy walks it from the safest
column down: the first column by bisection, then from the previous frontier point upward until a point is admissible (one evaluation per column where the frontier is flat). That is at most N₀ + N₁ + log₂ N₁ evaluations, every
point of the frontier is visited, and the best admissible point of the history is the optimum of the grid for any objective that does not fall when a variable moves in the safe direction (a mass). On 1 200
random linear, product-law and kinked problems the result equals the exhaustive scan every time, with at most 70 evaluations on a 961-point grid.

**Three variables, and `REACH` with several variables: a local optimum.** The pattern search alone, honestly reported as `LOCAL`: no strictly better neighbour at the finest step is admissible. On 120 random three-variable problems 62 % are
exactly optimal, the worst is 4.9 steps of the objective away, in at most 44 evaluations on an 8 640-point grid. A second phase for three variables (a frontier walk per slice) would cost N₀(N₁ + N₂) evaluations; the budget
of a task (at most 256) would end it long before it finished on a real model, so the summary says "local optimum" instead.

**Budget and time.** The run ends when the evaluations of the task are used (a proposal if an admissible point exists, "best found, not proven optimal"; otherwise no solution, "this does not mean none exists") or when the time
is up (the evaluation in progress is dropped).

## The evaluator

A point is materialized from the **frozen** project (`lab_project_with_overrides`, the expressions of `lab_task_expression`: one function, so every comparison is a comparison of identical strings). One job per distinct
verification study of the requirements (three load cases are three jobs, run side by side with `parallel > 1`) is started on a snapshot of the point. Each result carries the model hash of its snapshot; the lookup that feeds
`lab_requirement_evaluate` accepts **only** a result whose hash is that of the point. The verdicts are those of Phase 24B, by the same function, with the same confidence and scope. A mass is judged from the definition
without a solve. Results are freed as soon as the point is judged; the attempt keeps the verdicts.

A job that fails is an attempt that was **not judged** ("the solve did not complete: ..."), a definition that does not evaluate at a point likewise: never admissible, the run goes on. A job that exceeds the time budget ends the
run and its evaluation is dropped. A cancelled evaluation is dropped, not recorded: that is what makes the recorded attempts of a cancelled run a prefix of the full sequence.

The evaluator is an interface (begin / poll / cancel / end). The tests substitute an analytic one (the buckling factor of the strip is exactly b·t³ / (20 mm · (2 mm)³)) to run hundreds of runs, cancel at every step and fail
evaluations on purpose, while the policy and the runner cannot tell the difference.

## The hard gate (B3), measured

The beam strip of `tests/fixtures/task`: a fixed-free column, a four-level refinement study of the buckling factor (0.15 s), so the real engine, jobs and ladders run and an **independent scan** (the parameter set by
hand in an editor, the study solved synchronously, the requirement evaluated on exactly that result: none of the engine's code) is affordable. `tests/test_task_gate.c`:

| gate | result |
|---|---|
| **B3a**, thinnest strip with a buckling factor ≥ 2 (grid 1.5..4 mm, step 0.05 mm) | λ(2 mm) = 0.999997; t* = t₀ (X / λ₀)^(1/3) = **2.51984 mm**; the fine scan of all 51 points crosses 2 at 2.51961 mm (the t³ law holds on the whole range to 7.7·10⁻⁶); the engine finds **2.55 mm**, the first grid point that meets, |t − t*| = 0.030 mm < the step 0.05 mm, in **8 evaluations** of 51 points (1.2 s; the scan: 7.0 s) |
| **B3b**, two variables b and t (9 × 9 grid of 0.5 mm), mass objective, the weaker bending plane min(b t³, t b³) / 160 ≥ 2: an **active** constraint with a kink at b = t | the exhaustive scan: 20 of 81 points meet, the optimum **b = t = 4.5 mm, 158.96 g**; the engine: the same point and mass, **19 evaluations** of 81 (2.1 s; the scan: 8.9 s), ended `FRONTIER` |
| **B3c**, a requirement nothing in the range reaches (≥ 100) | `NO_SOLUTION`, 2 evaluations, "a deduction from the assumption, not an evaluation of every point" |
| **B3d**, cancelled at random instants of real runs (12 runs) | each project consistent, validated, saved and loaded; the attempts a prefix of the 9 of the full run; no variant |
| **B3e**, determinism (one worker and two) | identical attempts to the last bit: 4 603 bytes of attempt and result lines |
| **B2**, a requirement whose limit equals the factor at 2.5 mm to the last digit | that point is `UNDETERMINED` (the band straddles the limit), not admissible; the engine proposes 2.55 mm, judged MEETS |

The Box of the demo project (lateral buckling, tw = tf, an independent scan of eight thicknesses, 490–525 s per four-level study of 1.25 mm shells): λ = 2.835 FAILS at 1.40 mm, 2.9545 FAILS at 1.42, 3.077 MEETS at
1.44, 3.203 at 1.46, 3.332 at 1.48, 3.465 at 1.50, 3.810 at 1.55, 4.177 at 1.60; the t³ estimate from 1.40 mm gives t* = 1.4263 mm, the interpolation of the scan 1.4275 mm, so on the grid of 0.02 mm the answer is **1.44 mm**.

**The engine on the Box** (`examples/nonlinear-arc-length-demo.py`, task "Thinnest wall of the Box with a buckling factor of at least 3 in the two tip-load cases", tw and tf together, 1.00..2.00 mm step 0.02 mm, 51 points,
`safer: up`, two workers (one per load case); 114 minutes on the DGX, run twice with identical attempts): the baseline at 1.40 mm (lateral 2.8 FAILS), then 1.00 mm (the lightest end: FAILS), 2.00 mm (the safe end: MEETS 7.9 and 39), and the
bisection 1.50 → 1.24 → 1.36 → 1.42 (3.0, FAILS, "even the optimistic end 3 violates the limit 3") → 1.46 (MEETS 3.2) → **1.44 mm** (MEETS 3.1 and 15, CONVERGED): **8 evaluations of 51 grid points**, the end `BRACKETED`
(the neighbour below, 1.42 mm, was evaluated and fails). The engine's 1.44 mm is the answer of the independent scan: |1.44 − t*| = 0.0125 mm, less than a step, and the point below fails in both.
The same task over **all three** load cases, as it was first asked, ends `NO_SOLUTION` / `NOT_DETERMINABLE` after 2 evaluations: the axial compression requirement is `UNDETERMINED` (the critical mode sits at the load introduction
and is not identified) at 1.4 mm and at 2.0 mm, so no point is admissible, and the summary says "this is NOT evidence that no solution exists". The responses are in [PHASE24C_HANDOFF.md](PHASE24C_HANDOFF.md).

## What it is not

No gradients, no surrogate model, no learning, no randomness; no multi-objective search; no continuous variables beyond the grid (the step *is* the precision the person asked for); no proof for a requirement that
is not monotone in the declared direction (the engine detects a contradiction between points it evaluated, not between points it did not). Three variables are a local optimum.
