# Arc-length demo project

`examples/nonlinear-arc-length-demo.lab` is an Ergaster project (format `LAB 20`) that shows the nonlinear shell tools of Phase 23H in the interface.
It is a definition-only project: it opens, and every study solves, with `labctl` on the CPU. The script that builds it is
`examples/nonlinear-arc-length-demo.py` (about two minutes with `--solve`); nothing in it is a certification, and the materials are generic values.

```sh
# open and solve the whole project from the command line (ten solves)
python3 examples/nonlinear-arc-length-demo.py --out /tmp/demo.lab --solve
# or serve it and look at one result
build/release/labctl serve --load examples/nonlinear-arc-length-demo.lab --stdio
```

In the application (Mac cycle 23): open the project directory (copy it first: opening a project takes a writer lock beside it), choose SIMULATE → Structural, pick a study in the left list and press **Solve FEM**;
then ANALYZE. A nonlinear shell result opens on the **equilibrium-path chart**: load factor λ against a displacement (the largest displacement, the arc length or the prescribed displacement factor, chosen with the `x:`
button), one polyline per branch and per stability class (STABLE solid green, UNSTABLE dashed red, UNKNOWN dotted grey), a numbered marker per critical point (circle: limit point; diamond: simple bifurcation; square: multiple
bifurcation or cluster; ring with "?": indeterminate; vertical bar: the inertia change that stopped a load-controlled path), the branch chips (the others are dimmed), the rejected attempts as small crosses, and a banner that
says how the path ended: **COMPLETE** (a requested stop), **STOPPED AT A CRITICAL POINT** or **PARTIAL PATH** with its cause. Click a marker (or choose it in the list) for its type, load factor, bracket, the three tests
and the eigenvalues. "Other views" leads to the older plots of the result (reaction, plastic strain, iterations...); "Equilibrium path" comes back. The data and its rules are in `src/app/nonlinear_curves.c`, the drawing in
`src/app/nonlinear_curves_view.c`; `tests/test_nonlinear_curves.c` checks them on the studies below. The control displacement is the one the result records per increment: a node or a DOF of your choice is not available
because the result stores one displacement field (the final state of the last branch), not one per increment.

| # | Study | What to look at | Solve |
|---|---|---|---|
| 1 | Strip perfect, arc length, both secondary branches | one `SIMPLE_BIFURCATION` at the Euler load (reference load 6.5797 N, target 1.3), three branches: the fundamental path (unstable beyond the bifurcation), the `+mode` and the `-mode` post-buckling branches (stable, mirror images) | 0.15 s |
| 2 | Strip perfect, arc length, fundamental path only | the straight path goes on beyond the bifurcation with one negative eigenvalue: every increment after the bracket is `UNSTABLE` | 0.15 s |
| 3 | Strip imperfect (lateral tip force 0.1 %) | a smooth path through the knee: no critical point, every increment `STABLE` | 0.25 s |
| 4 | Box 139.104 g lateral tip load, arc length | no critical point up to 1.5 times the linear factor 2.936: the smallest eigenvalue of the tangent falls to 0.6 % of its initial value near the linear factor and stays positive (a smooth near-neutral plateau, not a bifurcation) | 9 s |
| 5 | Box 139.104 g vertical tip load, arc length | the same for the vertical load (linear factor 15.25) | 13 s |
| 6 | Box 139.104 g axial compression (control case), arc length | local buckling of the webs near the loaded end: two critical points 4 % apart, 29.77 and 30.97, both flagged `MULTIPLE_BIFURCATION` (cluster), so no branch is followed | 12 s |
| 7-9 | the three linear buckling studies | the factors the paths are compared with: 2.936, 15.254, 29.493 (5 mm shell mesh, the F3 level) | 10 s each |

**Not in the project:** the von Mises truss and the other closed-form snap-back systems of `tests/test_arc_toy.c` (the nonlinear tools handle shells only, and a shell panel with a limit point needs
a curved geometry that the section families cannot express yet, see [the validation status](NONLINEAR_STRUCTURAL.md)); the Box at the 1.25 mm level (142 308 DOF, about 1 GB and 25 s per step, see
[the Phase 23H-close report](PHASE23H_ARC_LENGTH_REPORT.md)). To run the Box on a finer mesh, change `size` of studies 4-6 to 0.0025 or 0.00125 and the load-factor targets; 0.0025 takes about three minutes per path.

The studies are parametric: the section parameters `b` and `t` of the strip and `W`, `H`, `tw`, `tf` of the box are linked to the part parameters, so editing a parameter re-meshes the model;
the load-factor targets are fixed numbers (1.3 times the Euler load, 1.5 / 1.6 / 1.5 times the linear factors of the original dimensions) and have to be changed together with the geometry.

## Requirements and a variant (Phase 24B)

So that the Result screens of UI-2 have real data, the project also carries, on the Box 139.104 g, what the person *wants* of it (none of this changes a study that exists: the nine solves above are untouched; `--solve` solves ten, the new static one included):

* a tenth study, **Box 139.104 g vertical tip load, linear static** (the study the stress requirement reads), and a strength-reference record (Al 6061-T6, yield 276 MPa, synthetic) that no study uses;
* four **verification studies**: a tracked buckling ladder for each of the three linear buckling studies (4 levels, 10 mm down to 1.25 mm) and a 3-level ladder for the nominal stress at the support;
* five **requirements**: buckling factor >= 3 for the lateral, the vertical and the axial case (one requirement per case, because a session admits eight experiments and a ladder takes four); nominal stress at the support
  <= yield / 1.5 (184 MPa); mass <= 150 g;
* the variant **Box 1.6 mm walls** (`tw = tf = 1.6 mm`).

What they show, measured on the DGX (`tools/requirement_examples.py`): the baseline **does not** meet the lateral buckling requirement (2.83 ± 1.5 %, even the optimistic end 2.88 is below 3); the variant does (4.18) and then
breaks the mass limit (139.1 g -> 158.1 g); the nominal stress (91.1 MPa ± 0.3 %) meets its allowable with `VERIFIED` confidence. Results and verdicts are not stored in the project: they are computed by a session
(`solve.start` for the ladders, `requirement.evaluate`, `variant.compare`). See [REQUIREMENTS.md](REQUIREMENTS.md), [VARIANTS.md](VARIANTS.md) and [PHASE24B_HANDOFF.md](PHASE24B_HANDOFF.md).

## Tasks and their runs (Phase 24C)

The project is saved in LAB 20 and carries two **tasks** on the Box with the **runs** of the deterministic engine, both "the thinnest wall of the Box with a buckling factor of at least 3" (tw and tf together,
1.00..2.00 mm in steps of 0.02 mm, objective the mass):

* **in every load case**: `NO_SOLUTION` with the reason `NOT_DETERMINABLE` after 3 attempts (the baseline at 1.4 mm, 1.0 mm and 2.0 mm): the axial compression requirement is `UNDETERMINED` at every thickness (the
  critical mode sits at the load introduction), and the core does not call a point admissible on a verdict it cannot give;
* **in the two tip-load cases**: `PROPOSAL_READY`, **1.44 mm** (from 1.40 mm; the mass grows 2.7 %), 9 attempts, 8 evaluations of 51 points, the proposal saved as the variant "Proposal: ..." and **not accepted**.
  The independent scan puts the threshold at 1.4275 mm (1.42 mm fails with 2.9545, 1.44 mm meets with 3.077).

`python3 examples/nonlinear-arc-length-demo.py` rebuilds the project and runs both tasks (about 3 hours of shell studies on the DGX; `--no-task` skips them, `--resume` runs the tasks an existing project lacks).
See [TASKS.md](TASKS.md), [TASK_ENGINE.md](TASK_ENGINE.md) and [PHASE24C_HANDOFF.md](PHASE24C_HANDOFF.md).

## The guided axial case and the collapse question (Phase 25A)

Phase 25A leaves the project above exactly as it was (the Assistant test of the window asserts that it has two runs, and the window is not part of that phase). Its additions live in a **copy**, `examples/nonlinear-arc-length-demo-25a.lab` (LAB 20): everything above, unchanged (no study,
requirement, task or run changed its definition), and what the Phase 25A work needs. Built by `python3 examples/nonlinear-arc-length-demo.py --phase25a`, then `--resume --only collapse-lateral,axial-guided` for the two tasks and `--keep-proposal` for the results on the proposal of Phase 24C
(hours on the DGX; the order and the re-stamp of the hashes of runs 97 and 98 are in the header of the script). When the window's tests accept more than two runs, the two projects can be one. `tests/test_demo_25a.py` and `test_demo_hashes` check it.

* **0.3, the axial compression case with the loaded section held** ([AXIAL_COMPRESSION_DIAGNOSIS.md](AXIAL_COMPRESSION_DIAGNOSIS.md) section 4): a linear buckling study "axial compression (loaded end guided)" (the plane `x = L` held in `y` and `z`, `x` free for the load), its four-level mesh study and the requirement
  "Buckling factor at least 3, axial compression (loaded end guided)". On the baseline the factors are 52 (conservative end 50.94, `MEETS`, `CONVERGED`): the critical mode sits in the walls, the identity of the quantity is `TRACKED`, and the core can give a verdict.
  The free-end requirement and the first task are untouched (they still end `NO_SOLUTION`): the model of the load stays as it was and the guided one sits beside it. The task "...in every load case, guided end" is `PROPOSAL_READY`, **1.44 mm** (mass +2.7 %), 9 attempts in two hours: the same wall as the two-tip-load task, now with all three cases (lateral 2.8 -> 3.1, vertical 14 -> 15, axial 52 -> 56).
* **The collapse question** ([COLLAPSE_REQUIREMENT.md](COLLAPSE_REQUIREMENT.md), [PHASE25A_REPORT.md](PHASE25A_REPORT.md) section D): a plastic record on a second structural material of the same aluminium (yield 276 MPa, bilinear hardening 0.72 GPa, plastic strain limit 5 %; the source is in the `provenance`),
  two **elastoplastic arc-length studies** (lateral and vertical tip load, 11 layers, 10 mm shell mesh, stopping after the first critical point), their three-level mesh studies on the collapse load factor (10, 5 and 2.5 mm, metric 12) and the requirements
  "Collapse load factor at least 3, lateral tip load" and "... vertical tip load".
* **A third task**: "the thinnest wall of the Box with a collapse load factor of at least 3 in the lateral tip-load case": `PROPOSAL_READY`, **1.94 mm** (from 1.40 mm; mass +36.5 %), 9 attempts in 45 minutes. The ladder judges 1.86 mm `UNDETERMINED` (the band [2.993, 3.101]
  crosses 3) and 1.92 mm `UNDETERMINED` (the levels disagree on what ends the path: a limit point at some, the plastic strain limit at others), 1.94 mm `MEETS` (the conservative end 3.126). The point estimate crosses 3 at about 1.83 mm.
  Compare with 1.44 mm, the wall that meets "buckling at least 3".
* **Results in the project**: the mesh studies of the buckling and collapse requirements are run on the baseline and **kept** (the requirements are judged from the store), the lateral ones also on the proposal of Phase 24C (1.44 mm), on the 1.6 mm variant and, by the engine, on the
  proposal of the third task (see [RESULT_STORE.md](RESULT_STORE.md)). So `requirement.evaluate` answers for the baseline and for these variants without a solve: the baseline FAILS the collapse requirement (2.2, optimistic end 2.26), the 1.44 mm proposal
  FAILS it (2.3, optimistic end 2.34) while meeting the buckling requirement (3.1), the 1.6 mm walls FAIL it (2.6, optimistic end 2.648) and the 1.94 mm walls MEET it (3.2).
* The vertical collapse requirement is `UNDETERMINED` on the baseline: the three levels disagree on what ends the path (the plastic strain limit at 10 and 2.5 mm, a limit point at 5 mm, loads 4.386 / 4.200 / 4.125).
