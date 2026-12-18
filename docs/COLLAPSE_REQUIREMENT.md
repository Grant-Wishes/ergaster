# The collapse load factor as a requirement (Phase 25A)

*"The structure carries at least 3 times the reference load before it collapses."* This is a requirement the elastic buckling factor cannot express: a thin-walled member can yield before it buckles, buckle in the plastic range at a
load well below its linear buckling factor, or yield and still carry more load. The collapse requirement asks the shell that **can** yield (layered J2, [PLASTICITY_SHELL.md](PLASTICITY_SHELL.md)) followed with the arc-length driver
(large rotations, [PHASE23H_ARC_LENGTH_REPORT.md](PHASE23H_ARC_LENGTH_REPORT.md)) where the path ends, and judges the load factor of that end the way every other requirement is judged: from a mesh ladder, with a band, a verdict that can be
`UNDETERMINED`, a confidence, and the scope in words ([REQUIREMENTS.md](REQUIREMENTS.md)).

## What "collapse" means

`lab_collapse_summary` (`include/lab/collapse.h`) reads the recorded path of **one** solve (nothing here solves) and states what happened **first**:

| event | meaning | load factor reported |
|---|---|---|
| `LIMIT_POINT` | the fundamental path reaches a load maximum: the tangent loses its positive definiteness with a falling load (inertia 0 → 1, a negative load increment) | the stationary value of the located bracket |
| `DUCTILITY` | the largest equivalent plastic strain of the model reaches the declared allowable of the material (`plastic_limit`) before anything else | interpolated on the accepted points |
| `BIFURCATION` | the first inertia change that is not a limit point | the load of the located bracket; **not** a collapse (see below) |
| `UNCLASSIFIED` | an inertia change the driver could not classify | the stable end of its bracket (the conservative one) |
| `NO_EVENT` | the path ended by the requested criterion with none of the above | the largest load factor reached while STABLE: a **lower bound**, never an estimate |

Also reported for every path: the load factor of the **first yield** (interpolated between the accepted points that bracket it), the largest stable load, the energy balance `W_ext = U_e + W_p`, the largest plastic strain and total strain at
the event, the transverse-shear ratio at the event (how much the elastic shear assumption could matter), and whether the path stalled (a mechanism, a corner the continuation could not cross).

A **bifurcation of the perfect-geometry path is not collapse** (an imperfection-free elastoplastic column can be stable beyond the tangent-modulus load) **and not capacity**: the requirement treats it as `UNDETERMINED` and says
that imperfections are needed. **Ductility is a model limit, not a material failure**: it marks the load at which the calibrated plastic strain of the material is used up and the small-strain formulation stops being valid.

## The requirement

`quantity = collapse_factor` (`LAB_REQ_COLLAPSE_FACTOR = 6`), sense `at_least`, a stated limit in factor units. It needs

* a **nonlinear shell study with arc-length control** whose region has a **plastic material** (otherwise `NOT_EVALUATED`, `EVIDENCE_INCOMPATIBLE`, with the reason in words), and
* a **verification study of kind 0 (mesh ladder), metric 12**, of at least three levels: a collapse load factor from one solve is never a verdict (it is `UNDETERMINED`, `NO_EVIDENCE`, with the value displayed).

The ductility limit of the check is the `plastic_limit` of the plastic material (its source goes in the structural material `provenance`: a field of the material, not a new one).

## The verdict (`collapse_judge`, `src/numerics/requirement_verdict.c`)

A level says what ended its path and the load factor of it. The ladder is judged as follows, in this order:

1. **Fewer than three levels**, or a level that did not produce a usable path: `UNDETERMINED`.
2. **The levels must agree on what ends the path.** *Clean* = a confirmed limit point or the ductility at every level; *censored* = nothing, a bifurcation or an unclassified change at every level. A limit point at some levels and the
   ductility at others, or clean at some and censored at others, is `UNDETERMINED` with the disagreement in the reason.
3. **A level whose energy balance is above 1 % or whose stability before the event is unknown** does not count as evidence: `UNDETERMINED`, `STATUS_NOT_ACCEPTED`.
4. **Clean series.** The collapse loads are judged like any other quantity (the Celik-index band and the geometric tail, `lab_evidence_bound`): `MEETS` if the **conservative** end reaches the limit, `FAILS` if even the
   **optimistic** end does not, `UNDETERMINED` if the band crosses the limit. Confidence `CONVERGED`, `VERIFIED` when the evidence criteria and the checks pass.
5. **Censored series.** Nothing is estimated, only proved: `MEETS` if every level stayed stable (and within the allowable strain) up to a load factor at least **5 % above the limit** (the path was followed beyond the
   requirement on every mesh); the verdict then carries the scope `COLLAPSE_LOWER_BOUND` and the check the field `lower_bound`. Otherwise `UNDETERMINED`. **A censored series never `FAILS`**: a bifurcation of the perfect
   geometry is not a proof of collapse and a path that stopped early is not a proof of anything.
6. **Localization.** A plastic strain that grows by more than 1.5 per refinement (twice in a row) and would reach the allowable at the next level blocks a `MEETS`: the plastic zone is concentrating on the mesh, not converging
   (typically a singular clamp or a point load).

## The scope (what a verdict does **not** cover)

The core adds five codes to the list of the scope (the enum is persisted as bit positions, appended only; `LAB_SCOPE_COUNT = 32`): `elastoplastic_j2` (J2 with isotropic hardening up to the declared strain limit, transverse shear and drilling
elastic), `large_rotations` (small strains), `collapse_lower_bound` (only for a censored series that met), `not_fracture` (no fracture, damage, kinematic hardening or cyclic plasticity), `not_local_instability` (nothing smaller than the
mesh resolution). Every collapse verdict also says `perfect_geometry` (verified) and `not_imperfections`, `not_fatigue` (not covered): **a collapse load of the perfect model is an upper estimate of the real structure's** (GMNIA with imperfections is the next step, [PHASE25A_HANDOFF.md](PHASE25A_HANDOFF.md)).

## Evidence and persistence

* Metric 12 in `verification_run.c`: each level of the ladder runs the nonlinear study on its mesh and stores in the level `collapse_event`, `collapse_flags` (`CONFIRMED`, `STABILITY_UNKNOWN`, ...), `collapse_kappa`, `collapse_limit`,
  `collapse_balance`, the first-yield load. Container `LABVER09`; the reader accepts exactly this version and refuses an older container with `RESULT_FORMAT_UNSUPPORTED`, so a result of an earlier build is listed as unreadable and recomputed, never reinterpreted ([COMPATIBILITY_POLICY.md](COMPATIBILITY_POLICY.md)).
* The result of a solve (`LABNL005`) holds the layer history, the plastic field and per increment the dissipation, the yield ratio, the largest total strain and the shear ratio; format **LAB 20** adds `shell_layers` to the nonlinear
  study. Everything is described in [PROJECT_FORMAT.md](PROJECT_FORMAT.md).
* The result store (24D) keeps the evidence with its dependency hash like any other verification result: editing the plastic record, the layers, the mesh settings of the ladder or the loads makes it stale; editing the limit does not.

## API

* `requirement.set {quantity: 6, sense: 1, limit, count, study:[id], evidence:[ladder id], target, name}`; `requirement.evaluate` returns the verdict with `lower_bound` and the scope codes.
* `verification.study.set {kind: 0, metric: 12, levels >= 3, initial, ratio, ...}`; `verification.study.run` returns per level the `collapse` object (event, load factor, strains, balance).
* `structural.nonlinear.set {shell_layers: 0 | 3..41, arc_max_critical: n, ...}`; `structural.plastic.set {material, yield, hardening, plastic_limit}`.
* `structural.result.nonlinear` → `plasticity` (layers, maximum equivalent plastic strain, maximum total strain, shear ratio, corner points, displacement planes, **`collapse`**: event, `collapse_load_factor`,
  `first_yield_load_factor`, `lower_bound`, strains and shear ratio at collapse, energy, `path_complete`, `stalled`); `structural.result.plastic {id, offset, limit}` pages the plastic field per element; `structural.result.probe`
  reports the layers of an element; `structural.curve` has `dissipation_J` and `yield_ratio` per increment.

## Using it on the Box (the demo)

The Box 139.104 g (1.4 mm walls) has a linear buckling factor of 2.94 in the lateral tip-load case: "buckling at least 3" **fails**. The wall that makes it pass (1.44 mm, the proposal of the demo task) has a **collapse** load factor
well below 3. See [PHASE25A_REPORT.md](PHASE25A_REPORT.md) for the numbers, where the plastic zone forms and the answer to "which requirement is the right one".
