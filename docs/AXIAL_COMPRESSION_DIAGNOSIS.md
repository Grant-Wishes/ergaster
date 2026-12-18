# Why the axial compression case of the demo Box is UNDETERMINED at every thickness (Phase 24D-F: a diagnosis, nothing was changed)

Phase 24C ended with a task that the engine could not complete: "the thinnest wall of the Box with a buckling factor of at least 3 **in every load case**" is `NO_SOLUTION` / `NOT_DETERMINABLE`, because the axial
compression requirement is `UNDETERMINED` at every thickness, whatever its factor (28 at 1.4 mm, 66 at 2.0 mm). This page says which rule produces that, whether the model of the load in the demo is physically reasonable, and how to
model it so that a verdict is possible. **The policy and the demo are unchanged**; the experiments below ran on copies, in discarded drafts (`tmp/phase24d/axial_diagnosis.py`).

## 1. The rule that produces UNDETERMINED

1. A linear buckling study of the Box is a refinement ladder whose quantity is the *tracked critical mode* (`verification.c`, `lab_mode_status`). For every level the core samples the mode and measures how much of
   it lives in the **load-introduction zone**: the last `max(W, H) / L` of the member (here 51.4 mm of 250 mm, 20.6 %), as a fraction of the modal field norm (weighted by the canonical surface measure; the field is
   still called `load_zone_energy` for compatibility, but it is *not* strain energy, [LOAD_BOUNDARY_SUBMODELING.md](LOAD_BOUNDARY_SUBMODELING.md)).
2. At **0.80 or more** the status of the series is `LOAD_ZONE_MODE` (`SUPPORT_ZONE_MODE` at a support). Its factors are retained, nothing is discarded; but the identity of the quantity is not established
   (`accepted = false` in `lab_evidence_gate`, requirement.h): the band can establish a *violation* (even the optimistic end is below the limit: FAILS) and can never establish a *pass*.
3. So the verdict of a requirement "factor at least 3" on that series is `UNDETERMINED` with the reason `STATUS_NOT_ACCEPTED` and the confidence `INDICATIVE`, at any thickness at which the factor is above the limit. A task
   that needs `MEETS` on every requirement therefore has no admissible point, and the engine says so instead of calling a point admissible on a verdict the core did not give.

## 2. What the demo measures (coarse ladders of three levels, the same physics as the real ladder of four)

| case | factors at 9 / 4.5 / 2.25 mm | status | share of the mode in the load zone | confidence |
|---|---|---|---|---|
| lateral tip load | 3.155 / 2.909 / 2.851 | `TRACKED` | 0.7 % / 0.6 % / 0.5 % | FAIR |
| vertical tip load | 17.95 / 14.91 / 14.21 | `TRACKED_CLUSTER` | 0 % | FAIR |
| **axial compression (the demo)** | 31.00 / 29.26 / 28.65 | **`LOAD_ZONE_MODE`** | **99.1 % / 99.1 % / 99.1 %** | POOR |
| axial compression, the end section held in y and z (§4) | 54.96 / 52.54 / 51.87 | `TRACKED` | 53.7 % / 56.1 % / 57.1 % | FAIR |

The real ladder of the demo (down to 1.25 mm) gives 29.5 for the axial case: the same mode. A tip load buckles the Box as a member (the flange in compression, 0.5 % in the last 51 mm); the axial case does not buckle the member at all:
**99 % of its critical mode is the last wall-width of the free end.** The mode is also mesh-sensitive in the way a free-edge wave is (31.0, 29.3, 28.6: still falling by 2 % at the finest level), which is the other thing the core does not
call converged.

## 3. Is the model of the axial load in the demo physically reasonable?

The load of the demo is a uniform resultant force of 1 kN (`type 6`, `selector 4`: the box covering the whole end section) spread over the **free end edges** of the four walls of the shell model; the only constraint is the clamp at the root.
As a *load* that is fine (the resultant is right; an end plate that shortens uniformly delivers an almost uniform edge load). As an *end condition* it is not what an axially loaded box tube has: nothing holds the shape of the loaded
section. The four thin walls (1.4 mm, 25 and 51.4 mm wide) are free to flare at the end, so the lowest mode is a wave that lives in the last wall-width, with the end edge free to move out of plane. Hand estimates for this member
(E = 69 GPa, ν = 0.33, A = 206 mm²) place the other mechanisms well above it:

| mechanism | critical load for 1 kN |
|---|---|
| web plate (51.4 mm wall, 48.6 mm clear, k = 4, simply supported on its long edges) | **43.6** |
| flange plate (25 mm wall) | 208.8 |
| Euler, cantilever, weak axis (I = 22 616 mm⁴, K = 2) | 61.6 |
| the demo (free loaded end, local wave) | 28.6 – 31.0 |

The demo's 28.6 is *below* the plate-buckling value of the same walls because the loaded edge is free, which is exactly what a real attachment prevents: a member in compression is loaded through a plate, a bulkhead or a bolted
fitting that keeps the section's shape at that end. The factor of the demo is therefore a **conservative artefact of the end condition, not the buckling factor of the member**, and the core is right not to give it a verdict:
a pass would mean "the member does not buckle below 3", which the free end says nothing about, and the number itself is 45 % below what the same member does with a held end (§4). The core's rule is doing its job;
the model of the demo gives it nothing to certify.

## 4. The experiment: hold the loaded section

On a copy of the demo, in a draft, one more support was added to the axial study: the plane `x = L`, translations `y` and `z` held, `x` free for the load (`mask 6`), the ladder run again (`tmp/phase24d/axial_diagnosis.py`):

| | demo | end section held in y and z |
|---|---|---|
| factors (9 / 4.5 / 2.25 mm) | 31.00 / 29.26 / 28.65 | 54.96 / 52.54 / 51.87 |
| status | `LOAD_ZONE_MODE` | **`TRACKED`** |
| share of the mode in the load zone | 99 % | 54 – 57 % (below the 80 % threshold) |
| confidence of the coarse ladder | POOR | FAIR |

The mode moves from the free end to the walls (a plate mode a little above the hand estimate of 43.6, raised by the clamped root and the held end), the identity of the quantity is established, and the series is a series the
core can judge. This is not yet the right model (§5): holding `y` and `z` also guides the end against *global* lateral motion, which the real member does not have. It shows that the verdict is blocked by the end condition and not by the
physics, and that the member's factor is not 28 but near 52.

If the axial case were modelled this way, the task "in every load case" would be driven by the lateral case alone (its answer, 1.44 mm, the vertical case is at 14 and the axial at 52 and rising with the wall, so both are far from 3 there):
the task would complete with the same proposal. That is an inference from the coarse ladders, not a run of the engine; it was not run, and the demo was not changed.

## 5. How to model it properly (not done here)

In order of preference:

1. **A rigid end plate as a kinematic constraint** (the standard answer: a rigid-body coupling of the nodes of the loaded section to one reference point whose six degrees of freedom are free, the force applied at the reference point).
   It keeps the shape of the section and leaves the global motion free. The core does not have it: `LabStructuralBoundary` kind 1 (remote force) *distributes* the force without adding stiffness, kind 6 (prescribed rigid reference
   motion) *prescribes* the reference's motion, and general multi-point constraints are listed as not available (LOAD_BOUNDARY_SUBMODELING.md). It is the feature to add if axial members are to be certified.
2. **Hold what the plate would hold, with the tools that exist**: restrain the out-of-plane translations of the end-section edges (`mask` on the plane `x = L`), as in §4, and state it in the assumptions of the study ("loaded end held against
   lateral translation: a guided end"). Valid for a compression member whose end is guided; for a free (cantilever) end the global mode is then too stiff, which does not govern here (the local plate mode is far below it).
3. **A pad or end plate as geometry** (a thicker end region of the member): a prismatic extrusion cannot vary its thickness along its length, and Parts are not tied to each other (no implicit contact), so this needs both a feature
   and a tie.
4. **A distributed traction on a stiff pad** (`kind 2`, uniform bearing traction on a plane) works for solids, not for the shell model of the Box.

What not to do: lower the threshold of 0.80, exempt the zone mode, or take "the next eigenvalue". The core already refuses them in writing (LOAD_BOUNDARY_SUBMODELING.md: "Moving to a later structural eigenvalue requires independent
proof that the earlier mode represents fixture idealization"), and in this case the proof is the experiment of §4, which belongs in a model, not in the verdict.

## 6. What this does for the interface

The verdict the window shows for the axial case is already honest: *undetermined*, with the reason in words ("the critical mode is not identified (LOAD_ZONE_MODE)"). What the idealization work of this phase adds is the sentence next to it
(the scope names the shell idealization and its range, [IDEALIZATION.md](IDEALIZATION.md)). The remedy is in the model (§5), not in the interface.

## 7. Phase 25A: the guided end in the demo (the inference of §4 as a run of the engine)

The experiment of §4 was made on a copy, in a discarded draft, and the closing paragraph said that the task "in every load case" would complete with the same proposal: "an inference from the coarse ladders, not a run of the engine". Phase 25A (part 0.3) put the experiment in
the Phase 25A demo project (`examples/nonlinear-arc-length-demo-25a.lab`, a copy of the demo) and ran the engine:

* the study "Box 139.104 g axial compression (loaded end guided), linear buckling" (the plane `x = L` with `y` and `z` held, `mask 6`), its four-level mesh study and the requirement "Buckling factor at least 3, axial compression (loaded end guided)" were **added** to the project; the free-end study,
  its requirement and the first task are unchanged and still end `NO_SOLUTION` (the model of the demo is not silently replaced);
* the baseline: factor 52 (conservative end 50.94), `MEETS`, `CONVERGED`: the verdict that was impossible with the free end;
* the task "Thinnest wall of the Box with a buckling factor of at least 3 in every load case, guided end": **`PROPOSAL_READY`, 1.44 mm** (from 1.40 mm; mass +2.7 %), 9 attempts, 8 evaluations of 51 points, 2 h 00 min; at the proposal the lateral case is 3.1, the vertical 15 and the axial 56. The prediction of §4
  was right: the wall is the one of the two-tip-load task, and the axial case, far from 3 (52 at 1.40 mm, rising with the wall), never binds.

What this does **not** change: the guided end remains an assumption (§3 and §5: it also guides the member against global lateral motion, which the real member does not have; a rigid end plate is the proper model and is not available), so the factor 52 is the factor *of the guided member*, not of the free-ended one.
The statement "the axial case does not govern" holds for both end conditions because the free-end factor (28) is a conservative artefact of the end, and even it is nearly ten times the limit.
