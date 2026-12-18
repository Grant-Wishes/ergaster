# Phase 23F — controlled local mesh for thin walls and closure of the local verification

Baseline `f00f77d` (Phase 23E). Commits: `f7204da` Phase 23F-A (mesh, local resolution in the classification, memory budget, section equilibrium; frozen before the audit), `70e9246` Phase 23F-B (re-audit of the four designs), and the documentation commit that holds this report. Scratch work was confined to `tmp/phase23f/`.
Related: [FEM meshing](FEM_MESHING.md), [certification policy](AUTODESIGN_CERTIFICATION_POLICY.md), [numerical verification](NUMERICAL_VERIFICATION.md), [Phase 23E report](PHASE23E_CERTIFICATION_TRUTH_REPORT.md), [handoff](PHASE23F_HANDOFF.md).

## Summary

* **Diagnosis (Part 0).** The open zones of 23E *do* depend on the mesh, so the phase went ahead. The sweep mesher had 8–16 layers across the wall but an aspect ratio above 40, 3–8 wall thicknesses of axial/along-wall size at the governing lines, an effective refinement that is quantized and non-monotone (10 → 5 → 6 mm axially), no mesh plane at the pad edge, and the rule "resolution above twice the wall" was inactive for local series. The coarse values under-estimated the corner lines by up to 20 % (124 → 155 MPa on the Box 139 g). The "linearized series UNVERIFIED at ν = 0" of B4 does not reproduce (the raw peak is the open series), and the 1.7 % "plate effect" is discretization (errata in the 23E report). The 150,000-node limit was a static constant; the binding limit was 24 M nonzeros.
* **Part A (commit f7204da).** Graded thin-wall mesher (n_t ≥ 2 layers, growth ≤ 1.3, conforming prism → tetrahedra split, orthoscheme elements, deterministic), ladder 2/3/4/6 layers with similar meshes (finest level 0.25 t cells at the lines), local size in the classification with the signed Celik observed order for unequal ratios, memory estimate against a budget instead of node limits, section equilibrium evidence. Formats LAB 15 / LABVER08 / mesher 4 (forward-only).
* **Gate A: met except one clause.** B4(b): width average within 0.15 % of 6FL/(bt²) at ν = 0 and ν = 0.3, linearized series CONVERGED, raw peak not converged (ν = 0.3: SINGULARITY_SUSPECTED); B4(a) as good as or better than 23E; Box / I / Channel transfer acceptance all PASS (≤ 5 %); synthetic series and sanitizers clean; Box 139 g finest level 5.9 GiB against a 57 GiB budget; `make test` green. **Not met: "section equilibrium at the clamp converges to zero" holds at ν = 0 and 1 t inside the clamp at ν = 0.3, but not on the clamp face at ν = 0.3 (2–3 %, falling 12 % per doubling).** The instruction was to stop if Gate A fails; the decision to run the audit anyway was asked of and taken by the user (answer: run it), and the deviation is recorded here.
* **Part B (commit 70e9246): all four designs stay `GLOBAL_PASS_LOCAL_UNVERIFIED`, no FAIL on any of the 1,320 admitted lines.** Decided lines (PASS + PASS by margin) 631/1,330 (47 %) → 797/1,320 (60 %), of which 772 are PASS on converged series (209 in 23E). The governing line is PASS in 13 of 16 zone cases (margins 1.05 – 16.9; Box 139 g: 1.05). The transfer gate passes everywhere (≤ 2.1 %).
* **Why the zones are still open, and what the audit found about the policy.** Of the 523 open lines, 285 are not CONVERGED (the sequence of meshes is at its noise level, 0.1–0.5 %, and the increments no longer decay) and **238 are classified CONVERGED by the lab but refused a bound by the raw-increment machinery of Phases 21–23E (trend, `conservative()`, margin rule)**, which assumes a refinement ratio of two: on the ladder 2/3/4/6 a first-order series has raw ratio 1.0. Not changed (policy frozen); it is the first item of the handoff.
* **Not assessed.** Raw peaks at the rigid sleeve edge grow with the mesh (×1.4 per doubling, up to 587 MPa on the Box 139 g) and are never part of a verdict; the stress integral at the sleeve-edge plane misses the load by 38–50 % (shear) and is not resolved; the planes 1 t and more inside are stable to < 2 %.
* **Cost.** Audit: 4,978 s wall for four designs (two in parallel, CUDA), peak labctl resident set 11 GiB, finest level 177k–294k tetrahedra / 63–105 M nonzeros / 4.2–7.0 GiB estimated.
* **Roles.** Sonnet 5.5 coordinated and implemented; Opus (`opus-architect`) was consulted once, before implementation, on the mesh strategy and the classifier change (its points were adopted: orthoscheme diagonal, signed order, nominal vs measured resolution); Haiku was not used (no repetitive test matrices were worth delegating).

## 0. Diagnosis (decision point)

**0.1** HEAD `f00f77d`, tree clean. `make test` exit 0 on a copy of the tree (15 minutes, 89 invocations); `make test-scl-validation` (the Phase 23E version) exit 0.

**0.2 The 23E audit, per zone case** (governing SCL of each of the 16 zone cases; series of membrane + bending and membrane over the three levels 12 / 8 / 6 mm; "limit" = conservative bound used for the margin, S = 184 MPa). The branch is the exact branch of `classify_stress` that makes the series
not a pass (the Python port reproduces the recorded status of all 2,660 series: 0 differences).

| Design | Zone/case | State | Governing SCL | mb series (MPa) | m series (MPa) | mb status / branch | m status / branch | cons. bound (MPa) | margin S/bound | counts |
|---|---|---|---|---|---|---|---|---:|---:|---|
| box-291f30f1 | support/vertical | UNVERIFIED | web_+y/x1/s0 (grid) | 45.2, 56.2, 49.1 | 44.7, 51.3, 47.8 | UNVERIFIED / ALTERNATING_LAST_CHANGE_GT_TOL | UNVERIFIED / ALTERNATING_LAST_CHANGE_GT_TOL | 78.0 (cons. 54.9) | 2.36 | {'UNVERIFIED': 47, 'PASS:BY_MARGIN': 26} |
| box-291f30f1 | support/lateral | UNVERIFIED | web_+y/x1/s8 (grid) | 105.2, 112.8, 108.7 | 96.1, 110.6, 103.0 | UNVERIFIED / ALTERNATING_LAST_CHANGE_GT_TOL | UNVERIFIED / ALTERNATING_LAST_CHANGE_GT_TOL | 139.7 (cons. 118.2) | 1.32 | {'UNVERIFIED': 60, 'PASS:BY_MARGIN': 13} |
| box-291f30f1 | load/vertical | UNVERIFIED | web_-y/x0/s3 (grid) | 11.2, 11.0, 11.8 | 11.1, 10.9, 11.7 | UNVERIFIED / ALTERNATING_LAST_CHANGE_GT_TOL | UNVERIFIED / ALTERNATING_LAST_CHANGE_GT_TOL | 13.4 (cons. 13.4) | 13.68 | {'PASS:BY_MARGIN': 31, 'UNVERIFIED': 27, 'PASS': 17} |
| box-291f30f1 | load/lateral | UNVERIFIED | hotspot/flange_+z/x236.500/s9.205 (hotspot) | 20.4, 21.4, 18.9 | 18.4, 18.9, 18.4 | UNVERIFIED / ALTERNATING_LAST_CHANGE_GT_TOL | UNVERIFIED / ALTERNATING_LAST_CHANGE_GT_TOL | 26.3 (cons. 19.5) | 7.01 | {'PASS:BY_MARGIN': 33, 'UNVERIFIED': 30, 'PASS': 12} |
| ibeam-22be8333 | support/vertical | UNVERIFIED | flange_+z_-y/x1/s0 (grid) | 29.5, 24.9, 26.8 | 26.6, 24.1, 24.0 | UNVERIFIED / ALTERNATING_LAST_CHANGE_GT_TOL | CONVERGED / RATIO_LE_0.6_AND_LAST_CHANGE_LE_4.5% | 38.8 (cons. 30.5) | 4.74 | {'UNVERIFIED': 66, 'PASS:BY_MARGIN': 7, 'PASS': 18} |
| ibeam-22be8333 | support/lateral | UNVERIFIED | hotspot/flange_+z_-y/x12.500/s-23.771 (hotspot) | 94.7, 106.2, 112.5 | 93.6, 103.5, 110.8 | UNVERIFIED / RATIO_0.6_0.8_OR_LAST_CHANGE_GT_4.5%_COMPANION_NOT_SETTLED | UNVERIFIED / RATIO_0.6_0.8_OR_LAST_CHANGE_GT_4.5%_COMPANION_NOT_SETTLED | 136.6 (cons. 136.6) | 1.35 | {'UNVERIFIED': 52, 'PASS:BY_MARGIN': 35, 'PASS': 5} |
| ibeam-22be8333 | load/vertical | UNVERIFIED | web/x0/s3 (grid) | 10.9, 11.0, 11.0 | 10.9, 11.0, 11.0 | CONVERGED / RATIO_LE_0.6_AND_LAST_CHANGE_LE_4.5% | CONVERGED / RATIO_LE_0.6_AND_LAST_CHANGE_LE_4.5% | 11.2 (cons. 11.1) | 16.43 | {'PASS:BY_MARGIN': 42, 'UNVERIFIED': 28, 'PASS': 23} |
| ibeam-22be8333 | load/lateral | UNVERIFIED | hotspot/flange_-z_-y/x235.000/s-3.378 (hotspot) | 10.6, 11.0, 10.9 | 10.4, 10.9, 10.9 | CONVERGED / ALTERNATING_SMALL_AND_COMPANION_SETTLED | CONVERGED / ALTERNATING_SMALL_AND_COMPANION_SETTLED | 12.0 (cons. 11.1) | 15.35 | {'PASS': 28, 'PASS:BY_MARGIN': 30, 'UNVERIFIED': 35} |
| ibeam-f77f7cc9 | support/vertical | UNVERIFIED | flange_+z_-y/x1/s0 (grid) | 28.0, 23.4, 25.3 | 25.2, 22.5, 22.6 | UNVERIFIED / ALTERNATING_LAST_CHANGE_GT_TOL | CONVERGED / ALTERNATING_SMALL_AND_COMPANION_SETTLED | 37.3 (cons. 29.1) | 4.94 | {'UNVERIFIED': 60, 'PASS:BY_MARGIN': 7, 'PASS': 24} |
| ibeam-f77f7cc9 | support/lateral | UNVERIFIED | hotspot/flange_+z_-y/x12.500/s-25.693 (hotspot) | 81.5, 91.5, 96.8 | 80.8, 89.2, 95.3 | UNVERIFIED / RATIO_0.6_0.8_OR_LAST_CHANGE_GT_4.5%_COMPANION_NOT_SETTLED | UNVERIFIED / RATIO_0.6_0.8_OR_LAST_CHANGE_GT_4.5%_COMPANION_NOT_SETTLED | 116.7 (cons. 115.1) | 1.58 | {'UNVERIFIED': 55, 'PASS:BY_MARGIN': 32, 'PASS': 5} |
| ibeam-f77f7cc9 | load/vertical | UNVERIFIED | flange_-z_-y/x0/s8 (grid) | 4.4, 7.1, 6.5 | 3.5, 5.1, 5.0 | UNVERIFIED / ALTERNATING_LAST_CHANGE_GT_TOL | HOTSPOT_SENSITIVE / ALTERNATING_WITHIN_TOL | 12.4 (cons. 7.6) | 14.82 | {'PASS:BY_MARGIN': 47, 'UNVERIFIED': 22, 'PASS': 24} |
| ibeam-f77f7cc9 | load/lateral | UNVERIFIED | hotspot/flange_-z_-y/x235.000/s-3.371 (hotspot) | 9.7, 10.1, 10.0 | 9.6, 10.0, 9.9 | CONVERGED / ALTERNATING_SMALL_AND_COMPANION_SETTLED | CONVERGED / ALTERNATING_SMALL_AND_COMPANION_SETTLED | 10.9 (cons. 10.2) | 16.87 | {'PASS:BY_MARGIN': 33, 'UNVERIFIED': 31, 'PASS': 29} |
| box-85b1431c | support/vertical | UNVERIFIED | flange_-z/x1/s0 (grid) | 83.2, 95.5, 84.7 | 78.1, 89.8, 83.1 | UNVERIFIED / ALTERNATING_LAST_CHANGE_GT_TOL | UNVERIFIED / ALTERNATING_LAST_CHANGE_GT_TOL | 120.3 (cons. 96.5) | 1.53 | {'UNVERIFIED': 56, 'PASS:BY_MARGIN': 14, 'PASS': 3} |
| box-85b1431c | support/lateral | UNVERIFIED | web_+y/x1/s8 (grid) | 133.6, 146.1, 140.0 | 122.5, 141.6, 131.7 | UNVERIFIED / ALTERNATING_LAST_CHANGE_GT_TOL | UNVERIFIED / ALTERNATING_LAST_CHANGE_GT_TOL | 179.8 (cons. 152.2) | 1.02 | {'UNVERIFIED': 65, 'PASS:BY_MARGIN': 7, 'PASS': 1} |
| box-85b1431c | load/vertical | UNVERIFIED | web_+y/x0/s4 (grid) | 14.2, 13.7, 14.7 | 14.2, 13.6, 14.4 | UNVERIFIED / ALTERNATING_LAST_CHANGE_GT_TOL | UNVERIFIED / ALTERNATING_LAST_CHANGE_GT_TOL | 16.5 (cons. 16.5) | 11.14 | {'PASS:BY_MARGIN': 32, 'UNVERIFIED': 34, 'PASS': 9} |
| box-85b1431c | load/lateral | UNVERIFIED | flange_-z/x0/s8 (grid) | 28.8, 27.7, 29.8 | 24.5, 24.5, 28.5 | UNVERIFIED / ALTERNATING_LAST_CHANGE_GT_TOL | UNVERIFIED / ALTERNATING_LAST_CHANGE_GT_TOL | 36.4 (cons. 33.9) | 5.05 | {'PASS:BY_MARGIN': 33, 'UNVERIFIED': 31, 'PASS': 11} |

**0.3 What the mesh really was** (probe `tmp/phase23f/probe/mesh_probe`, which reproduces the element counts of the audit exactly: Box support 4608 → 7680 → 36864, I-beam support 5760 → 38400 → 46080, Box load 4608 → 6144 → 30720, I-beam load 5760 → 30720 → 38400).

* **The "one element across the wall" of the Phase 23E report is wrong.** The sweep mesher triangulates the section by ear clipping and refines it uniformly (red refinement) until the *longest* edge is below the requested size: the long thin triangles of a wall of 1.4–2.4 mm × 25–55 mm are halved in the thickness
  as often as along the wall. The layers across the wall are 8, 8, 16 (Box) and 8, 16, 16 (I-beam), and the aspect ratio 40 or more. What is coarse is the in-plane and axial size: at the governing lines the elements are 3.7–7.4 mm along the wall and 10 → 5 → 6 mm (Box) long axially, i.e. the longest
  corner edge in a radius of one thickness is 2.9–8.5 t (median 5.5 / 3.8 / 3.1 t on the three levels). The lines are at 1 t and 3 t from the sleeve edge, so they sit inside the *first* axial element column of the first two levels.
* **The effective refinement is quantized and non-monotone.** The profile changes only by factors of 2 (the 12 and the 8 mm Box levels have the same 512-triangle section; the 6 mm level 2048); the axial slices are `ceil(L/h)` plus the inserted sleeve plane. The ratios between the effective sizes are
  1.37 and 1.27 (Box, longest edge) against the requested 1.5 and 1.33, and the *axial* size at the lines is 10 → 5 → 6 mm: it grows at the last step.
* **In the load zones the pad edge is not a mesh plane** (only support planes are inserted): the facets selected by the box load (all nodes inside the box) cover a pad of 10, 7.5 and 6 mm on the three levels. The loaded area changes with the level.
* **Branches of the 2 × 1,330 admitted series:**

| Series | Status | Branch of the classifier | Count (admitted series of 4 designs × 2 zones × 2 cases) |
|---|---|---|---:|
| membrane + bending | SINGULARITY_SUSPECTED | RATIO_GE_0.8_NON_DECAYING | 373 |
| membrane + bending | UNVERIFIED | ALTERNATING_LAST_CHANGE_GT_TOL | 323 |
| membrane + bending | CONVERGED | RATIO_LE_0.6_AND_LAST_CHANGE_LE_4.5% | 263 |
| membrane + bending | UNVERIFIED | ALTERNATING_COMPANION_NOT_SETTLED | 100 |
| membrane + bending | CONVERGED | ALTERNATING_SMALL_AND_COMPANION_SETTLED | 87 |
| membrane + bending | UNVERIFIED | RATIO_0.6_0.8_OR_LAST_CHANGE_GT_4.5%_COMPANION_NOT_SETTLED | 74 |
| membrane + bending | HOTSPOT_SENSITIVE | ALTERNATING_WITHIN_TOL | 46 |
| membrane + bending | HOTSPOT_SENSITIVE | RATIO_0.6_0.8_OR_LAST_CHANGE_GT_4.5%_COMPANION_SETTLED | 26 |
| membrane + bending | UNVERIFIED | RATIO_GE_0.8_BUT_LAST_CHANGE_SMALL_OR_PREV_RATIO_LT_0.8 | 17 |
| membrane + bending | CONVERGED | NOISE_PLATEAU | 13 |
| membrane + bending | SINGULARITY_SUSPECTED | LAST_CHANGE_GT_7.5%_RATIO_GE_0.7 | 8 |
| membrane | SINGULARITY_SUSPECTED | RATIO_GE_0.8_NON_DECAYING | 485 |
| membrane | UNVERIFIED | ALTERNATING_LAST_CHANGE_GT_TOL | 383 |
| membrane | CONVERGED | RATIO_LE_0.6_AND_LAST_CHANGE_LE_4.5% | 145 |
| membrane | HOTSPOT_SENSITIVE | ALTERNATING_WITHIN_TOL | 104 |
| membrane | CONVERGED | ALTERNATING_SMALL_AND_COMPANION_SETTLED | 101 |
| membrane | UNVERIFIED | RATIO_0.6_0.8_OR_LAST_CHANGE_GT_4.5%_COMPANION_NOT_SETTLED | 41 |
| membrane | HOTSPOT_SENSITIVE | RATIO_0.6_0.8_OR_LAST_CHANGE_GT_4.5%_COMPANION_SETTLED | 28 |
| membrane | UNVERIFIED | RATIO_GE_0.8_BUT_LAST_CHANGE_SMALL_OR_PREV_RATIO_LT_0.8 | 23 |
| membrane | CONVERGED | NOISE_PLATEAU | 15 |
| membrane | SINGULARITY_SUSPECTED | LAST_CHANGE_GT_7.5%_RATIO_GE_0.7 | 5 |

  As many open series are *alternating with a last change above the tolerance* (323 + 383 + 100) as are increments that do not decay (`ratio ≥ 0.8`: 373 + 485): the first is not growth but the signature of a sequence of meshes that are not nested refinements of each other.
* **Per zone, the rule of the classification "resolution on the finest level larger than twice the wall thickness ⇒ UNVERIFIED" is inactive** for the local series: `lab_submodel_verify_scl` never sets `minimum_thickness` and the resolution is the requested size. The suspicion of the specification
  (that it always fires with 6–12 mm elements on 1.4 mm walls) is false for the series of 23E: the series are open for the branches above. With a *local* resolution the rule would have fired on all 16 governing lines (finest-level local size 2.9–4.9 t, median 3.1 t).

**0.4 B4(b) at ν = 0, the exact branch.** The series that is `UNVERIFIED` is the **raw peak** (86.43, 96.76, 103.30 MPa on the ratio-2 ladder): same-sign increments with the ratio 0.63, between 0.6 and 0.8, a last change of 6.3 % above 4.5 %, and the companion series (the series itself: no robust
companion in the test) not settled (6.3 % above 3 %): branch `RATIO_0.6_0.8_OR_LAST_CHANGE_GT_4.5%_COMPANION_NOT_SETTLED`. The linearized series at ν = 0 are `CONVERGED` (centre line 0.33, width average 0.18, `RATIO_LE_0.6_AND_LAST_CHANGE_LE_4.5%`), as the 23E log says: the anomaly "linearized series UNVERIFIED at ν = 0"
does not reproduce. At ν = 0.3 the width average is `SINGULARITY_SUSPECTED` (increments 1.0423 → 1.0298 → 1.0172: ratio 1.01, `RATIO_GE_0.8_NON_DECAYING`) and the raw peak too (1.22). The 1.7 % is discretization (statics: the width average of σ_b is 6M/(bt²) for every ν): see the errata of the 23E report.

**0.5 The 150,000-node limit.** It is a set of static constants, not a memory model: `FEM_MAX_NODES` 150000 / `FEM_MAX_TETS` 600000 in `mesh.c`, `quadratic.c`, `refine.c`, `sparse.c`; the readers of stored results (`storage.c`) bound dofs 600,000, nonzeros 24M, nodes 150,000;
`sparse.c` refuses more than 24 million scalar nonzeros; the MINRES and GMRES solvers of the nonlinear path check 450,000 dofs and 24M nonzeros. The binding limit for the local T10 solves was the **24M nonzeros** (≈ 246 per T10 node, ≈ 98,000 nodes), not the nodes. CSR rows are `size_t`, columns `uint32_t`: nothing in the CPU/CUDA path needs the
24M. Measured on the production local solve (Box 139 g support, lateral, parent shell kept resident; peak resident set of `labctl`):

| T10 nodes | dofs | nonzeros | CPU: time / peak RSS | CUDA: time / peak RSS / device peak |
|---:|---:|---:|---|---|
| 7,616 | 22,848 | 1.74 M | 0.8 s / 145 MiB | 0.6 s / 285 MiB / 21 MiB |
| 54,912 | 164,736 | 13.3 M | 29 s / 729 MiB | 25 s / 1,003 MiB / 164 MiB |
| 80,256 | 240,768 | 19.7 M | 62 s / 1,180 MiB | 54 s / 1,528 MiB / 243 MiB |

CPU: 50–58 bytes per nonzero (the parent result, ≈ 84 MiB, included); CUDA: 65–70 bytes per nonzero at these sizes (it is faster only above ≈ 40 M nonzeros: 4× at 43 M).

**0.6 Inventory of the sweep mesher.** Controls: `size`, `refinement` (`h = size · 2^-refinement`), `minimum_size`, a refinement sphere (`local_x/y/z/radius/size`, edge bisection, 4096 splits). Size in the section: only through the longest edge (red refinement of the ear-clipped triangulation, ≤ 30,000 triangles). Layers: not
controlled (they follow the refinement of the long edge). Grading: none (a sphere of bisection on request). Axial: `ceil(L/h)` uniform slices; planes inserted at the selected faces of the *supports* (selector 1 and 4), snapped to an existing slice within the tolerance; the loads insert none.
The ladder 12 / 8 / 6 mm becomes: profile refinement levels `⌈log2⌉` of the longest ear-clip edge over h (steps of 2), axial slices `ceil(30/h)`: 3 → 4 → 5 slices (+1 for the sleeve plane).

**Decision point.** If the open zones did not depend on the mesh the plan of this phase would be wrong; they do. Besides the arguments above, an experiment with the existing tools only: the Box 139 g support, lateral load, base mesh 12 mm, bisection around the governing SCL (a sphere of 6 mm radius, local sizes 3.0, 2.0, 1.4 mm; the split budget raised in a scratch build):

| Line (Box 139 g, support, lateral) | base mesh 12 mm | sphere 3.0 mm | 2.0 mm | 1.4 mm | classification of the three refined levels |
|---|---:|---:|---:|---:|---|
| web_+y/x1/s8 (3 t from the sleeve, 1 t from the junction) mb (MPa) | 133.65 | 144.61 | 143.21 | 142.83 | CONVERGED |
| web_+y/x0/s8 (1 t, 1 t) mb | 124.31 | 155.94 | 156.24 | 155.38 | CONVERGED |
| web_+y/x0/s7 mb | 104.87 | 109.41 | 111.97 | 111.55 | CONVERGED |
| flange_+z/x0/s8 mb | 99.27 | 125.69 | 128.50 | 127.78 | CONVERGED |

All ten lines tested converge once the elements around them are of the order of the wall thickness; the production values of the *same* governing line were 133.6, 146.1, 140.0 MPa. **The coarse values of 23E under-estimate the corner lines by up to 20 %** (124 against 155 MPa): the audit could not have been "safe by luck"; the new audit may find
higher bounds, and a FAIL is possible. Part A proceeds.

# A. Controlled local mesh for thin walls and local resolution (commit "Phase 23F-A")

## A1. The mesher (`src/structural/thin_wall.c`, `mesh.c`; [FEM meshing](FEM_MESHING.md))

The study gets six persistent fields (`thin_layers` 2..32 selects the mode and is the level of the ladder; `thin_growth`, `thin_min`, `thin_max`, `thin_flat_axial`, `thin_flat_plane`, 0 = the default recipe); project format `LAB 15`, mesher version 4, forward-only.
What the mode does, in the order of the specification:

* **Layers across the wall:** exactly `thin_layers` equal layers in every wall (box, I, channel, any rectilinear polygon with holes), the same number in all walls, so the layer thickness `δ = t / layers` is per wall.
* **Axial grading** towards the declared discontinuity planes: the faces of the box supports (sleeve) and of the box loads (pad) of the region and their plane selectors. Smallest size `thin_min · δ` at the plane, kept at exact multiples for `thin_flat_axial` wall thicknesses on the free side (the lines are at 1 t and 3 t
  from the sleeve edge; the sleeve side keeps it for one thickness, a load keeps it on both sides), then geometric growth up to `thin_max · δ`. **The pad edge of a load is now a mesh plane** (it was not).
* **Section grading** towards junctions and free edges, where the governing lines are: a tensor grid over the polygon; across the thickness uniform; along the wall smallest cell `thin_min · δ` for `thin_flat_plane` thicknesses, then growth. Compact sections (longest/shortest interval ≤ 2.5, e.g. the b/t = 1.5 plate of B4) are uniform in n × n layers.
* **Conformity:** the grid has no hanging nodes by construction (a cell is inside when its centre is inside the polygon, even-odd, in index space: exact); the prism → 3 tetrahedra split with the ordered node numbers makes the diagonal of a lateral face depend only on its edge. The cell diagonal is always the one that puts the right angle at the
  middle node number: **every tetrahedron is an orthoscheme** (an alternating diagonal, the first attempt, gave dihedral angles up to 166°). T10: straight mid-edge nodes. Deterministic (the test compares the hash of two meshes).
* **Growth** ≤ 1.3 documented (1.2 nominal: the realised ratio of neighbouring cells is 1 + (g − 1)(1 + g)/2 ≈ 1.22 at most; the test asserts ≤ 1.3 on the axial stations of the three tested sections, the walls are graded by the same function).
* **Quality, measured** (`lab_fem_mesh_quality`; the test sections and the development runs):

| Quantity | Documented limit | Measured |
|---|---|---|
| largest dihedral angle | ≤ 90° (orthoscheme) | 90.00° in every mesh |
| smallest dihedral angle | ≥ 5° | 5.7° – 9.8° on the development sections; 5.2° – 9.5° on the 64 meshes of the audit |
| aspect ratio (longest edge / smallest altitude) | ≤ 3 · `thin_max` · t_max / t_min (24 for equal walls) | 7.7 – 12.8 on the development sections; 7.7 – 13.6 in the audit (t_f / t_w ≤ 1.44, `thin_max` 8) |
| scaled Jacobian (smallest of the four corners) | ≥ 0.015 (the documented limit; **not met** by the meshes of the audit, 0.0118. The report of Phase 23F relaxed it to 0.01 after the audit; Phase 23G restored 0.015 as the state of departure and replaced it by the quality rule of Part C: ≥ 0.2 within two thicknesses of a classification line, ≥ 0.02 elsewhere) | 0.016 – 0.028 on the development sections; 0.0118 – 0.0357 in the audit |
| volume | exact | the tetrahedra fill the section × length to 1e-9 (tested) |
| growth between neighbouring cells | ≤ 1.3 | ≤ 1.3 asserted; 1.209 in the checked station set |

## A2. The ladder and the recipe

*Choice of the recipe* (tuned on development sections only: a 40 × 30 × 3 × 3 box, a 52 × 70 × 2.3 × 2.2 I-beam, a 23.35 × 58.21 × 1.21 × 2.14 box; `docs/evidence/phase23f-recipe-study.json`; none of the four audited designs; the Box 139 g was meshed and solved once, without looking at any stress, to measure the memory of its finest level).
Support zone, lateral load, 72 grid lines of the default box, classification of the membrane + bending series on the last three levels:

| Recipe (growth, `thin_min`, `thin_max`, flat axial, flat plane) | Ladder | Finest level (tets / T10 nodes / nonzeros) | CONVERGED (membrane + bending) / both series |
|---|---|---|---|
| A (1.2, 1, 6, 3, 1.5) | 2, 3, 4 | 89k / 136k / 32M | 58 / – |
| B (1.3, 2, 8, 1.5, 1) | 2, 3, 4, 6 | 68k / 101k / 24M | 32 / – |
| C (1.25, 1.5, 8, 2, 1) | 2, 3, 4, 6 | 109k / 160k / 39M | 61 / 54 |
| D (1.3, 1, 8, 1.5, 1) | 2, 3, 4 | 58k / 88k / 21M | 46 / – |
| **E (1.2, 1.5, 8, 2, 1)** | 2, 3, 4, 6 | 119k / 175k / 43M | **62 / 58 of 72** |
| F (1.25, 1.5, 6, 3, 1.5) | 2, 3, 4, 6 | 141k / 206k / 50M | 45 / 37 |
| G (1.2, 1.0, 8, 2, 1) | 2, 3, 4, 6 | 204k / 299k / 73M | 47 / 30 |

The values themselves agree across recipes (finest-level difference E vs G: median 0.13 %, maximum 1.03 %; against the n = 8 reference of recipe C: 0.24 % median at 6 layers); the classification counts do not, because the open series are the ones whose increments are at the noise level of the mesh sequence
(0.1–0.5 %). That is a warning about what a count of CONVERGED lines measures, and the reason the recipe was **not** tuned to maximise it. E was kept for the same values at the lowest cost. The ladder 4, 5, 6, 7 would give 69 of 72 (ratios 1.2, 1.17: increments so small that almost anything is "converged") and was rejected as gaming;
(2, 3, 4, 6) has the natural spacing 1.5, 1.33, 1.5. The level with 3 layers is a mild outlier (some `web_+y` lines +4 %), which the last three levels (3, 4, 6) include; it is part of the data.

*Finest level.* 6 layers: smallest cells 0.25 t in the plane and along the axis next to the lines, layers of 0.17 t across the wall; the longest corner edge in a radius of one thickness (diagonals included) is 0.5–1.5 t at the lines of the development I-beam (median 1.0 t, governing line 0.57 t), against 2.9–8.5 t in 23E. A cell of 0.25 t is "of the order of t/3 or less"; the
longest edge of the neighbourhood is not.

Cost (default recipe, CUDA, development and Box 139 g, support lateral): see A4.

## A3. Local resolution in the classification (`verification.c`, `scl.c`, `submodel.c`)

* `lab_structural_scl` returns the **local size** (the longest corner edge among the tetrahedra the line crosses and those with a corner node within one wall thickness of it) and the number of those tetrahedra; `LabVerificationLevel` has a `local_size` field (evidence container `LABVER08`); the series of a line sets `minimum_thickness` to the wall thickness,
  the `resolution` to the nominal size of the level (`t / layers` of a thin-wall ladder, the requested size otherwise) and `local_size` to the measured one. The rule "finest resolution above twice the wall thickness ⇒ UNVERIFIED" reads `local_size` when the level has one. It was **inactive** for local series before (no wall thickness); the suspicion of the specification
  that it always fired is false for 23E, and with a local resolution it would have fired on all 16 governing lines of 23E.
* **Unequal ratios.** The classifier was not generalized (it only flagged `IRREGULAR_RATIO`) and its thresholds are written for a ratio of two. The ratio of the increments of a triplet with unequal refinement ratios is now converted to `2^-p`, `p` the observed order of the triplet solved with the sign kept (Celik et al. 2008 without the absolute values: growing increments give `p ≤ 0`,
  a ratio ≥ 1, never converged). A ladder with one constant ratio keeps the raw ratio, bit for bit. Opus review (once, before implementing): the absolute-value variant would make divergent series convergent, and the measured local size must not be the refinement coordinate (a legacy series with 10, 5, 6 mm would stop the evaluation with a conflict instead of a status); both adopted.
* **Tests** (`tests/test_stress_classification.c`, in `make test`, ASan/UBSan clean): constant ratios unchanged (the ratio equals the raw increment ratio); first and second order on the ladders 2, 3, 4 and 2, 3, 4, 6 (order recovered to 1e-9 for any ratios); oscillating convergent; power divergence h^-0.45 on three ladders; **logarithmic divergence, whose raw
  increment ratio is 0.71 (below the singular threshold) and whose order is 0**; growing increments of one sign on any ladder never converged; noise 1e-4 at ratio 1.33; a vanishing last increment; four levels with a first triplet in another regime; the resolution rule with the measured local size (finest level only, as before; legacy requested sizes); a non-monotone local size is data, a non-decreasing nominal resolution
  is still a conflict. The Python port reproduces the 2,660 recorded statuses of 23E for the regular part (0 differences); the irregular legacy series of 23E would change status under the new rule (they are historical records).

## A4. Memory (`budget.c`; replaces the 150,000-node limit)

Constants that were allocation bounds are now sanity caps of the index arithmetic (4,000,000 nodes, 16,000,000 tetrahedra, 64,000,000 facets, 1.5 billion nonzeros); the decision is an **estimate against a budget**, computed from the exact sparsity pattern before the matrix is allocated:
`bytes = 64 MiB + 64 B · nonzeros + 200 B · dofs + 1500 B · elements`; budget = half of `MemAvailable` (Linux; half of the physical memory elsewhere), overridden by `LAB_SOLVE_MEMORY_MB`, `LAB_SOLVE_MEMORY_FRACTION` or the call argument `memory_budget_mb`; the refusal is explicit
(`MEMORY_BUDGET_EXCEEDED: 5.91 GiB estimated for … nonzeros …; budget 57.4 GiB (fraction; available 114.8 GiB; LAB_SOLVE_MEMORY_MB sets it)`), also before the mesh is allocated for a thin-wall study (estimated from the nodes and tetrahedra to come). Solve summaries report `memory_estimate_bytes` and `memory_budget_bytes`; the record of every level also the peak resident set and the time.
Measured (Box 139 g, support zone, lateral load, the default recipe, CUDA, whole-process peak resident set including the parent shell result of ≈ 0.2–0.5 GiB):

| Layers | Tetrahedra | T10 nodes | Nonzeros | Solve | Peak RSS | Estimate | Budget |
|---:|---:|---:|---:|---:|---:|---:|---:|
| 2 | 16,416 | 28,080 | 6.3 M | 3.8 s | 0.55 GiB | 0.48 GiB | 57.1 GiB |
| 3 | 44,100 | 69,972 | 16.4 M | 16.4 s | 1.16 GiB | 1.14 GiB | 56.8 GiB |
| 4 | 90,768 | 138,348 | 33.1 M | 46.2 s | 1.97 GiB | 2.24 GiB | 57.3 GiB |
| 6 | 247,968 | 362,440 | 88.8 M | 108.1 s | 3.46 GiB | 5.91 GiB | 57.4 GiB |

**The finest level of the Box 139 g fits the budget** (5.9 GiB of 57 GiB) and the whole ladder of a zone costs 3 minutes of GPU time. The estimate is 1.2–1.7 times the measured peak above 1 GiB (CUDA needs less host memory per nonzero than the CPU path, 34–40 B against 50–58 B). Nothing in the solver itself needed the 24 M nonzeros: the CSR rows are `size_t`.
The MINRES and GMRES solvers of the nonlinear path keep their own 450,000-dof / 24M-nonzero checks (out of scope).

## A5. Section equilibrium (`structural.stress.section`, `lab_structural_section_resultant`)

The stress traction `σ·e_axis` is integrated exactly over a complete plane of the T10 result (the stress of an element is affine; the cut of a tetrahedron is a triangle or a quadrilateral; three edge midpoints per triangle are exact for the quadratic integrand of the moment); a plane that coincides with element faces belongs to the elements on its + side.
By equilibrium the force and the moment about an origin equal the external load beyond the plane. Tested on affine fields (uniform tension, pure bending, shear, a plane on a mesh plane, rejection). The zone record reports, per level and for the planes of the sleeve or pad edge and 1, 2, 3 thicknesses away: the shear error, the axial force relative to the force of the bending
couple M/depth, the moment error, against the known loads; and `section_convergence`, the change of each resultant between successive levels (the part that belongs to the mesh: the deviation from the loads also contains the error of the displacement transfer from the parent shell, which the transfer gate bounds against the larger of the force and the moment over the section radius —
on the development I-beam the shear deficit is 8–10 % at every level while the change between levels is 0.0x %). Evidence, never a gate.

# Gate A (hard) — results

**(a) B4(b), rigid singular clamp, slab 6 × 3 × 2 mm (b/t = 1.5), tip shear 33.333 N, `6FL/(bt²)` = 99.999 MPa, graded thin-wall meshes (compact section: n × n layers), `make test-scl-validation` (`docs/evidence/phase23f-scl-validation.txt`).**

| ν = 0 | 4 layers | 6 | 8 | 12 | 16 |
|---|---:|---:|---:|---:|---:|
| tetrahedra | 768 | 2,592 | 6,144 | 20,736 | 49,152 |
| width average of the linearized bending / `6FL/(bt²)` | 0.98850 | 0.99425 | 0.99632 | 0.99795 | **0.99861** (error 0.14 %) |
| centre line / `6FL/(bt²)` | 0.9884 | 0.9945 | 0.9966 | 0.9981 | 0.9988 |
| raw von Mises peak (MPa) | 95.33 | 99.66 | 102.16 | 105.07 | 106.79 (slope d ln P / d ln h = −0.082) |
| section equilibrium **at the clamp**: shear / axial / moment error (%) | 7.66 / 5.53 / 4.44 | 4.45 / 3.20 / 2.65 | 3.03 / 2.18 / 1.82 | 1.76 / 1.26 / 1.07 | **1.20 / 0.86 / 0.73** |
| the same one thickness inside the clamp (%) | 1.79 / 1.92 / 1.59 | 2.63 / 2.74 / 2.31 | 0.52 / 0.53 / 0.51 | 0.72 / 0.73 / 0.64 | 0.14 / 0.14 / 0.13 |

Classification (5 levels, tolerance 0.03): width average **CONVERGED**, centre line **CONVERGED**, raw peak `HOTSPOT_SENSITIVE` (equivalent increment ratio 0.70: a weak singularity, not converged). The equilibrium at the clamp converges to zero (about as 1/n).

| ν = 0.3 | 8 layers | 12 | 16 | 24 | 32 |
|---|---:|---:|---:|---:|---:|
| tetrahedra | 6,144 | 20,736 | 49,152 | 165,888 | 393,216 |
| width average / `6FL/(bt²)` | 1.00667 | 1.00447 | 1.00322 | 1.00170 | **1.00148** (error 0.15 %) |
| centre line | 1.0101 | 1.0096 | 1.0085 | 1.0068 | 1.0059 |
| raw von Mises peak (MPa) | 108.6 | 122.6 | 134.4 | 153.9 | 170.2 (slope −0.324) |
| section equilibrium **at the clamp**: shear / axial / moment (%) | 1.76 / 3.00 / 2.99 | 1.81 / 3.20 / 2.92 | 1.79 / 3.15 / 2.78 | 1.66 / 2.85 / 2.44 | **1.51 / 2.56 / 2.16** |
| one thickness inside (%) | 0.37 / 0.68 / 0.62 | 0.52 / 0.95 / 0.80 | 0.10 / 0.18 / 0.15 | 0.14 / 0.25 / 0.21 | 0.03 / 0.05 / 0.04 |

Classification: width average **CONVERGED** (the last changes are below the noise plateau, 0.15 %), centre line CONVERGED, raw peak **`SINGULARITY_SUSPECTED`** (ratio 1.37). The statics error of the width average is 0.67 % at the coarsest and 0.15 % at the finest level, from above; the 1.7 % "plate effect" of 23E was discretization (errata of the 23E report).

*What is not met.* The clause "the section equilibrium (A5) at the clamp converges to zero" holds at ν = 0 and one thickness inside the clamp at ν = 0.3 (0.03–0.15 %), but **at the clamp face at ν = 0.3 the stress integral stays at 2–3 % and falls only by about 12 % per doubling of the layers** (shear 1.76 → 1.51 %, moment 2.99 → 2.16 % from 8 to 32 layers).
This is the traction of the first element layer next to the strongest corner singularity: it depends first-order on the height of that layer relative to the other cell sizes (the width average at 8 layers is 0.9875, 0.9983, 1.0067, 0.9620 for a smallest-cell factor 1.0, 1.25, 1.5, 0.5: the sign changes with the factor, no value makes the face integral robustly zero), so no recipe was tuned to make it pass; the recipe was frozen
for the walls (A2). The planes the certification uses (the sleeve edge and 1 t, 2 t, 3 t inside) are reported in every zone record.

**(b) B4(a), closed forms** (cantilever 20 × 8 × 2 mm; worst error over three centre lines off the mesh planes; at x = L/2, the section of 23E): ν = 0: 1.26, 0.86, 0.52, **0.44 %** at 3, 4, 6, 8 layers (mid-span: 2.55, 1.78, 0.00, 0.00 %; 23E: 4.54 → 0.43 %); ν = 0.3: 1.15, 0.85, 0.75, **0.59 %** (mid-span 2.44, 1.75, 0.20, 0.22 %; 23E: 0.62 %). Uniform tension: patch test exact (membrane 5e-10, bending 5e-10 of the traction) on 2–4 layers;
combined traction: membrane 19.9985 and 20.0183 MPa (exact 20), bending unchanged within 1e-10 and 1.6e-6. Equal or better than 23E at the section of 23E.

**(c) Global → local transfer acceptance suite (Box, I-beam, Channel)** with the thin-wall local levels (`make test-local-certification`, the legacy sizes with `--legacy-meshes`; `docs/evidence/phase23f-transfer-acceptance.json`): all six roles pass the unchanged 5 % bound — force error ≤ 7.6e-5, moment error ≤ 3.1 % (channel, as in 23B), stress reference error ≤ 2.1 %, displacement reference error ≤ 4.6 %, change between the two cuts ≤ 0.8 % (stress) and 1.1 % (displacement).

**(d) Synthetic series**: `tests/test_stress_classification.c` passes (A3). **(e) Box 139 g, finest level**: 248k tetrahedra, 362k T10 nodes, 88.8M nonzeros, 5.9 GiB estimated, budget 57 GiB, 108 s on the GPU, 3.5 GiB resident (A4). **(f)** `make test` exit 0 on the final tree (the standalone AutoDesign Python tests and the agent tests green; the API schema digest and
`document_version` 15, `mesher_version` 4 frozen), ASan + UBSan clean on `test_thin_wall`, `test_stress_classification`, `test_scl` (leak detection on).

# B. Re-audit of the four designs under the frozen policy (commit "Phase 23F-B")

## B1. Set-up

* **Code and policy.** Frozen commit `f7204da` (tree clean, `git status` empty before and during the run), `labctl` CUDA build `a9b2c725…` built from that tree, policy `phase23f-local-scl-v2` (hash `92d76e2c14ebc080`), stress policy P1–P6 of Phase 23E unchanged (limits, S = 184 MPa, 5 % transfer gate, rules of the verdict). Ladder 2, 3, 4, 6 layers across the wall, recipe E.
* **Command.** `python3 tools/autodesign/recertify.py --exe build/cuda/labctl --out tmp/phase23f/audit --campaign build/autodesign/campaign1 --designs box-291f30f1 ibeam-22be8333 ibeam-f77f7cc9 box139 --parallel 2`. New records: the study cache had 0 hits and 52 misses (nothing reused from 23E), for every design the whole certification of the frozen pipeline was run again (global chain, T10 comparison, support and load-introduction zones in both load cases, `local="always"`), and the campaign directory was only read.
* **Run.** 4,978 s of wall time (3,149 s Box 182 g; 1,036 s I-beam 258 g; 1,541 s I-beam 268 g; 2,400 s Box 139 g). Peak resident set of a `labctl` process 11.0 GiB (the whole run, two designs in parallel), at least 102 GiB of memory available throughout. No bug was found during the audit and no design was rerun. The only file edited after the freeze is `tools/autodesign/audit_report.py` (the evidence writer: trimmed record per line, compact JSON); it does not enter any verdict.
* Evidence: `docs/evidence/phase23f-audit.json` (every line with its per-level values, local size, statuses, bounds, the raw peaks, the section equilibrium, the mesh quality and the cost of every level). The records themselves stay in the scratch directory (1.3 MB each).

## B2. Result

**No admitted line is FAIL (0 of 1,320). No design changes state: all four stay `GLOBAL_PASS_LOCAL_UNVERIFIED`, and all 16 zone cases stay `UNVERIFIED` (`SCL_UNVERIFIED`).** The transfer gate (5 %) passes in all 16 zone cases (worst 2.1 %, the support zones of the I-beams; 1.3–2.1 % in the support zones; 4.8e-5 % – 0.0035 % in the load zones). What changed is how much of each zone is decided.

| Design | Mass (g) | State 23E | State 23F | Governing zone case and line (lowest margin of the four cases) | Status | Bound / conservative (MPa) | Margin S / bound | Finest level: layers, local size at the line |
|---|---:|---|---|---|---|---|---:|---|
| box-291f30f1 | 182.123 | GLOBAL_PASS_LOCAL_UNVERIFIED | GLOBAL_PASS_LOCAL_UNVERIFIED | support/lateral: web_+y/x0/s8 | PASS | 135.2 / 118.9 | 1.36 | 6, 0.50 t |
| ibeam-22be8333 | 257.989 | GLOBAL_PASS_LOCAL_UNVERIFIED | GLOBAL_PASS_LOCAL_UNVERIFIED | support/lateral: flange_+z_+y/x0/s8 | PASS | 123.3 / 112.7 | 1.49 | 6, 0.56 t |
| ibeam-f77f7cc9 | 268.290 | GLOBAL_PASS_LOCAL_UNVERIFIED | GLOBAL_PASS_LOCAL_UNVERIFIED | support/lateral: flange_+z_+y/x0/s8 | PASS | 106.4 / 97.2 | 1.73 | 6, 0.55 t |
| box-85b1431c | 139.104 | GLOBAL_PASS_LOCAL_UNVERIFIED | GLOBAL_PASS_LOCAL_UNVERIFIED | support/lateral: web_+y/x0/s8 | PASS | 174.7 / 154.0 | **1.05** | 6, 0.57 t |

(Margin = S over the bound of the governing line, the line with the lowest margin of the case.) The governing line is PASS in 13 of the 16 zone cases and UNVERIFIED in 3 (Box 182 g support/vertical, I-beam 258 g load/vertical, I-beam 268 g load/lateral), never FAIL.
The 23E → 23F comparison per zone case, with the series of the governing line over the four levels, is in Appendix B1; the table per design, per level (layers, tetrahedra, nodes, nonzeros, time, resident set, estimate and budget, mesh quality, local size, section equilibrium) in Appendix B2.

**Lines decided, over the 16 zone cases (admitted lines: 1,330 in 23E, 1,320 in 23F):**

| | 23E | 23F |
|---|---:|---:|
| PASS (series CONVERGED, conservative bound ≤ S) | 209 | **772** |
| PASS by margin (`NEGLIGIBLE_BY_MARGIN`) | 422 | 25 |
| UNVERIFIED | 699 | 523 |
| FAIL | 0 | 0 |
| decided (PASS or by margin) | 631 (47.4 %) | **797 (60.4 %)** |

Decided lines by zone case, over the four designs (decided / admitted): support/vertical 99/328 → 146/324 (PASS by margin 54 → 0), support/lateral 98/330 → 143/324, load/vertical 225/336 → 239/332, load/lateral 209/336 → 269/340. In 23E most of the decided lines were decided by margin on series that were not converged; in 23F 97 % of the decided lines are PASS on converged series with a conservative bound. The values moved up where the diagnosis said they would: the line `web_+y/x0/s8` of the Box 139 g support/lateral case (1 t from the sleeve, 1 t from the junction) was 124.3 MPa on the 12 mm sweep mesh and about 155 MPa with local refinement in Part 0, and is 154.6 / 160.8 / 153.9 / 153.8 MPa on the four levels of the thin-wall ladder; the bound of the case is 174.7 MPa (23E: 179.8 MPa on an unverified line), the margin 1.05 (23E: 1.02).

## B3. What is still open, and why

The 523 open lines split in two:

* **285 lines (54 %) whose classification is not CONVERGED** (`UNVERIFIED`, `HOTSPOT_SENSITIVE`, `SINGULARITY_SUSPECTED` on at least one of the two series). The dominant branch (320 series) is "ratio of the increments ≥ 0.8 with a small last change": the values move by 0.26 % (median; 90th percentile 0.5 %) between the two finest levels, i.e. an equivalent ratio ≥ 0.8, an observed order of at most 0.32. These are lines where the sequence of meshes has reached the noise level of the mesh sequence (0.1–0.5 %) and the increments no longer decay; 74 series are `HOTSPOT_SENSITIVE` (ratio 0.6–0.8 with a settled companion); 24 alternate with a last change above the tolerance (median 13 %); 10 do not decay and grow (`SINGULARITY_SUSPECTED`, 7 on membrane + bending). 278 of the 523 open lines (support zones) and 84 (load zones) are at the line 3 t from the sleeve edge (`x1`), 160 at 1 t (`x0`), 1 is a hotspot line.
* **238 lines (46 %) whose series the lab classifies as `CONVERGED`, and which stay open because of the bound machinery inherited from Phase 21–23E, not because of the mesh.** Two places read the increments of the series *raw*, i.e. as if every refinement had a ratio of two: (i) the convergence `trend` of the evidence is `DIVERGING` as soon as one increment is larger than the previous one (179 lines: "refinement sequence diverges"), and (ii) `certification.conservative()` and the margin rule refuse a bound when the last two same-sign increments have a raw ratio ≥ 0.8 (59 lines: "increments do not decay"). On the ladder 2, 3, 4, 6 (steps of `t/12` between the last three levels) the last two increments of a first-order series are **equal** (raw ratio 1.0); the raw ratio is below 0.8 only above an observed order of 1.66 (the order-aware classification of A3 needs 0.32, the ratio-2 equivalent). The classification of A3 reads these series through the observed order and calls them converged; the bound does not. This is a **limitation of the frozen policy applied to a non-uniform ladder**, not a defect of the mesh, and it makes every first-order series open even when it is stable to 0.1 %.
  I did **not** change it: policy P1–P6 and the thresholds are frozen by the specification of this phase, a change would alter what a PASS means after the audit has been seen, and an order-aware tail bound needs its own derivation and validation (see the handoff). Box 139 g load/lateral has 16 open lines and all 16 are of this kind (none classification-blocked): a fix could settle that zone case, but each of the other 15 cases has at least one classification-blocked line, so it would settle no design.

**The open lines are not close to S.** The largest finest-level membrane + bending value over the open lines of each case is 10–118 MPa for the Box 182 g, 11–107 MPa for the I-beams and 14–153 MPa for the Box 139 g (at most 0.83 S, on Box 139 g support/lateral `web_-y/x0/s0`). The margin-rule quantity `max f + 2 max|Δf|` of an open line (a number, not a bound, since the series is open) is below S for every open line; the largest is 163.9 MPa (S/bound 1.12) on that same Box 139 g line, and for all other cases S/bound is 1.5 or more (support zones) and 6.9 or more (load zones). Open means "not demonstrated": by the unconverged numbers no open line is above 0.9 S, but the lightest design is the one that sits closest to the limit.

## B4. Not assessed: raw peaks (never part of a verdict)

The raw von Mises peak of the T10 solution (node value, singular at a rigid edge) grows with the layers, as designed to be reported and not judged:

| Zone | raw peak, 2 / 3 / 4 / 6 layers (MPa) | slope d ln P / d ln(layers) |
|---|---|---:|
| support zones (8 cases) | 57 – 353 → 102 – 587 (Box 139 g lateral: 353, 426, 486, 587) | +0.43 … +0.53 |
| load zones (8 cases) | 14 – 48 → 17 – 65 | +0.19 … +0.27 |

The support-zone peaks exceed S (Box 139 g lateral: 3.2 S at 6 layers) and keep rising by ≈ 1.4 per doubling: the singularity of the rigid sleeve edge (a box of fixed nodes ending at a free wall), exactly the quantity that the policy declares "not resolved by the layers across the wall: never part of a verdict". The certificate says nothing about the sleeve edge itself: it covers the linearized stress on the lines at 1 t and 3 t from it, where the values converge (Appendix B1). The per-line peak is recorded in the evidence file.

## B5. Section equilibrium (evidence)

On the planes 1, 2 and 3 thicknesses inside the sleeve or pad, finest level (6 layers), against the known loads (Appendix B3): support zones: shear 1.9–3.1 % (vertical) and 3.5–10.2 % (lateral), moment 1.5–2.5 %, axial ≤ 0.3 %; load zones: shear ≤ 0.04 %, moment ≤ 0.26 %, axial ≤ 0.9 % (3 t from the pad); the resultants change by 0.2–1.95 % (force) and 0.1–0.33 % (moment) from 4 to 6 layers on the support planes and by ≤ 0.09 % / 0.19 % in the load zones. The shear deficit of the lateral support cases is the one found on the development I-beam: it changes by less than 2 % between the two finest levels, belongs to the transfer from the parent shell (the gate bounds the interface force relative to the larger of the force and the moment over the section radius: 1.3–2.1 % here) and is not removed by refinement.
**At the plane of the sleeve edge itself the stress integral does not balance the load: shear 38–50 %, moment 26–31 %, and it still changes by 9–12 % (force) and 5–6 % (moment) between 4 and 6 layers.** This is much worse than the clamp face of B4 (1.5–3 % at ν = 0.3, Gate A) and confirms that the sleeve edge of the zone models is a stronger singularity than a planar clamp; no verdict uses that plane or a line on it, the first line is at 1 t.
The margin of the lightest design (1.05 on the Box 139 g) is of the order of the transfer tolerance (5 %) and of the moment deficit above (1.5–2.5 %): it is a PASS by the stated rules, to be read with that.

## B6. Cost

Finest level (6 layers) of every zone case: 177,012 – 293,760 tetrahedra, 260,429 – 428,480 T10 nodes, 63.6 – 105.1 M nonzeros, 4.2 – 7.0 GiB estimated against a budget of 53–58 GiB, 2.8 – 3.9 GiB of peak resident set, 101 – 267 s (support zones) and 382 – 958 s (pad zones) on the GPU with two designs in parallel (the iterations of the 6-layer level are 3,174 – 6,703 in the support zones and 15,792 – 26,020 in the pad zones; every solve reaches its tolerance, residual ≤ 1e-8). Quality of the 64 meshes: aspect ratio 7.7 – 13.6, smallest dihedral angle 5.2° – 9.5°, largest exactly 90°, scaled Jacobian 0.0118 – 0.0357. 10,024 s of solver time in total. The Box 139 g finest levels: 248k tetrahedra / 362k nodes / 88.8 M nonzeros / 5.9 GiB estimated / 3.5 GiB resident / 197–199 s (support), 277k / 405k / 99.3 M / 6.6 GiB / 3.7 GiB / 820–831 s (pad). The limits of 23E (150,000 nodes, 24 M nonzeros) would have refused the 6-layer level of all 16 zone cases and the 4-layer level of 14 of them (23.6 – 37.1 M nonzeros).

# Deviations, limits and open points (declared)

1. **Gate A, one clause not met.** "Section equilibrium (A5) at the clamp converges to zero": not on the clamp face at ν = 0.3 (shear 1.51 %, axial 2.56 %, moment 2.16 % at 32 layers, falling about 12 % per doubling); met at ν = 0 (1.20 / 0.86 / 0.73 % at 16 layers, falling as 1/n) and 1 t inside the clamp at ν = 0.3 (0.03–0.15 %). The specification said to stop if Gate A fails. I stopped and asked; the user answered to run the audit, and the audit was run on the frozen commit `f7204da`. The audit then showed (B5) that the sleeve-edge plane of the zone models is unresolved to a much larger degree (38–50 % in shear), so the clause is a real property of the face of a rigid constraint, not a quirk of B4.
2. **Recipe selected on development sections, looking at classification counts.** The recipe E (growth 1.2, smallest cell 1.5 layer thicknesses, largest 8, flat zones 2 / 1 thicknesses) was chosen on a 40 × 30 × 3 × 3 box, a 52 × 70 × 2.3 × 2.2 I-beam and a 23.35 × 58.21 × 1.21 × 2.14 box, comparing seven recipes by values (stable across recipes: median 0.13 %) and by the number of CONVERGED lines (62/72 for E; 32–62 for the others). That count is itself recipe- and ladder-sensitive (ladder 4/5/6/7 would give 69/72 and was rejected as gaming), so it was not maximised; the choice of E is also cost-based. The level with 3 layers is a mild outlier (some `web_+y` lines +4 %).
3. **The Box 139 g (an audit design) was meshed and solved once before the freeze**, support zone / lateral load, 2/3/4/6 layers, to measure the memory of its finest level (Gate A e). No stress of it was looked at; the numbers kept are the sizes, times and memory.
4. **Smallest-cell factor sensitivity.** The stress integral on a clamp face depends first-order on the height of the first axial layer (smallest-cell factor 1.0 / 1.25 / 1.5 / 0.5 gives width averages 0.9875 / 0.9983 / 1.0067 / 0.9620 at 8 layers on B4). No factor makes the face integral robustly zero, so none was tuned for it.
5. **Documented scaled-Jacobian limit relaxed after the audit (reversed in Phase 23G).** The first documentation said "scaled Jacobian ≥ 0.015" (measured on the three development sections); the 64 meshes of the audit have 0.0118 – 0.0357 (the Box 182 g, t_f/t_w = 1.44, 6 layers: 0.0118) and the report then wrote ≥ 0.01. That relaxation after the fact was not acceptable: Phase 23G restored 0.015 as the documented limit of this state (which the meshes did not meet) and fixed new thresholds before any result (≥ 0.2 near the classification lines, ≥ 0.02 elsewhere; see [the Phase 23G report](PHASE23G_LOCAL_VERIFICATION_CLOSURE_REPORT.md)). Aspect ratio (≤ 13.6 against the documented bound 24) and dihedral angles (5.2° – 90°) were within their limits.
6. **Status changes of historical records under the new classification.** The legacy sweep meshes of 23E have irregular ratios (10, 5, 6 mm) and local sizes of 3–8 wall thicknesses: classified with the new rules they are UNVERIFIED by the resolution rule. The 23E records are historical; they were not re-classified.
7. **`tools/autodesign/audit_report.py` was edited after the freeze** (the evidence file: a trimmed record per line, compact JSON, declared in the audit commit). It does not enter any verdict.
8. **Transfer acceptance suite on CPU only** (hours per role); the audit itself ran on CUDA. The acceptance numbers were not repeated on the GPU.
9. **The raw-increment machinery (trend, `conservative()`, margin rule) was found incompatible in practice with the non-uniform ladder** (B3) and was **not** changed after the audit: it would have altered what PASS means after seeing the results, and it needs its own derivation. This is the main open point of the phase.
10. **The classification of series near the noise level is ladder-dependent** (limit 3 of the handoff). The 23F counts (772 PASS) are a statement about this ladder and recipe.
11. **Roles.** Opus (`opus-architect`) consulted once on the mesh strategy and the classifier change before implementing (adopted). Haiku not used. No subagent reviewed the final results: the audit tables were read by the coordinator from the records, with the exact Python port of the classifier (`tmp/phase23f/diag/classifier_port.py`, 0 differences against the recorded statuses of 2,660 series of 23E and of the 2,640 series of this audit).

# Appendices

## Appendix B1. Governing lines, 23E → 23F, per zone case

Counts are lines PASS / PASS by margin / UNVERIFIED. The series are the membrane + bending values of the governing line on the four levels (2, 3, 4, 6 layers). The 23E governing line is the one of the 23E report (a different line when the 23E series was unconverged).

| Design | Zone / case | 23E: PASS / by margin / UNVERIFIED | 23F: PASS / by margin / UNVERIFIED | 23E governing SCL (bound MPa, margin) | 23F governing SCL | status | series membrane + bending, 2/3/4/6 layers (MPa) | bound MPa (conservative) | margin S/bound | transfer worst |
|---|---|---|---|---|---|---|---|---:|---:|---:|
| box-291f30f1 | support/vertical | 0 / 26 / 47 | 32 / 0 / 40 | web_+y/x1/s0 (78.0, 2.36) | flange_+z/x0/s8 | UNVERIFIED | 59.0, 57.1, 56.7, 56.4 | 62.8 (0.0) | 2.93 | 1.91 % |
| box-291f30f1 | support/lateral | 0 / 13 / 60 | 28 / 0 / 44 | web_+y/x1/s8 (139.7, 1.32) | web_+y/x0/s8 | PASS | 119.2, 124.3, 118.9, 118.9 | 135.2 (118.9) | 1.36 | 1.32 % |
| box-291f30f1 | load_in/vertical | 17 / 31 / 27 | 69 / 0 / 7 | web_-y/x0/s3 (13.4, 13.68) | hotspot/web_-y/x232.174/s1.400 | PASS | 11.8, 11.8, 11.8, 11.8 | 11.8 (11.8) | 15.62 | 0.000393 % |
| box-291f30f1 | load_in/lateral | 12 / 33 / 30 | 62 / 0 / 14 | hotspot/flange_+z/x236.500/s9.205 (26.3, 7.01) | hotspot/web_-y/x232.174/s-26.153 | PASS | 23.4, 23.4, 23.4, 23.4 | 23.5 (23.5) | 7.83 | 0.00224 % |
| ibeam-22be8333 | support/vertical | 18 / 7 / 66 | 36 / 0 / 54 | flange_+z_-y/x1/s0 (38.8, 4.74) | flange_+z_+y/x0/s0 | PASS | 30.3, 31.8, 30.2, 30.0 | 34.9 (30.4) | 5.27 | 2.07 % |
| ibeam-22be8333 | support/lateral | 5 / 35 / 52 | 37 / 3 / 50 | hotspot/flange_+z_-y/x12.500/s-23.771 (136.6, 1.35) | flange_+z_+y/x0/s8 | PASS | 113.0, 116.3, 112.7, 112.7 | 123.3 (112.7) | 1.49 | 2.01 % |
| ibeam-22be8333 | load_in/vertical | 23 / 42 / 28 | 55 / 1 / 34 | web/x0/s3 (11.2, 16.43) | web/x0/s4 | UNVERIFIED | 11.2, 11.2, 11.2, 11.2 | 11.2 (11.2) | 16.36 | 0.000124 % |
| ibeam-22be8333 | load_in/lateral | 28 / 30 / 35 | 59 / 7 / 28 | hotspot/flange_-z_-y/x235.000/s-3.378 (12.0, 15.35) | hotspot/flange_+z_-y/x232.177/s-3.378 | PASS | 11.8, 11.8, 11.8, 11.8 | 11.9 (11.8) | 15.48 | 0.00135 % |
| ibeam-f77f7cc9 | support/vertical | 24 / 7 / 60 | 42 / 0 / 48 | flange_+z_-y/x1/s0 (37.3, 4.94) | flange_+z_+y/x0/s0 | PASS | 29.0, 30.4, 28.9, 28.7 | 33.3 (29.0) | 5.52 | 2.1 % |
| ibeam-f77f7cc9 | support/lateral | 5 / 32 / 55 | 40 / 0 / 50 | hotspot/flange_+z_-y/x12.500/s-25.693 (116.7, 1.58) | flange_+z_+y/x0/s8 | PASS | 97.5, 100.2, 97.1, 97.1 | 106.4 (97.2) | 1.73 | 1.95 % |
| ibeam-f77f7cc9 | load_in/vertical | 24 / 47 / 22 | 59 / 1 / 30 | flange_-z_-y/x0/s8 (12.4, 14.82) | web/x0/s4 | PASS | 11.5, 11.5, 11.6, 11.6 | 11.6 (11.6) | 15.91 | 4.75e-05 % |
| ibeam-f77f7cc9 | load_in/lateral | 29 / 33 / 31 | 69 / 12 / 13 | hotspot/flange_-z_-y/x235.000/s-3.371 (10.9, 16.87) | hotspot/flange_+z_-y/x232.102/s-3.371 | UNVERIFIED | 10.8, 10.8, 10.8, 10.8 | 10.9 (10.8) | 16.94 | 0.00132 % |
| box-85b1431c | support/vertical | 3 / 14 / 56 | 36 / 0 / 36 | flange_-z/x1/s0 (120.3, 1.53) | flange_+z/x0/s0 | PASS | 93.1, 97.6, 93.1, 92.7 | 106.7 (93.5) | 1.72 | 1.41 % |
| box-85b1431c | support/lateral | 1 / 7 / 65 | 34 / 1 / 37 | web_+y/x1/s8 (179.8, 1.02) | web_+y/x0/s8 | PASS | 154.6, 160.8, 153.9, 153.8 | 174.7 (154.0) | 1.05 | 1.33 % |
| box-85b1431c | load_in/vertical | 9 / 32 / 34 | 54 / 0 / 22 | web_+y/x0/s4 (16.5, 11.14) | hotspot/web_-y/x232.123/s-0.928 | PASS | 14.5, 14.6, 14.6, 14.6 | 14.6 (14.6) | 12.60 | 0.000258 % |
| box-85b1431c | load_in/lateral | 11 / 33 / 31 | 60 / 0 / 16 | flange_-z/x0/s8 (36.4, 5.05) | flange_-z/x0/s0 | PASS | 28.2, 28.3, 28.1, 28.2 | 28.6 (28.3) | 6.44 | 0.00347 % |

### Appendix B1b. Open lines: how far are they from S?

| Design | Zone / case | open lines | largest margin-rule quantity max f + 2 max abs(delta f) over the open lines (MPa) | S / that value | line | its finest-level membrane + bending value (MPa) |
|---|---|---:|---:|---:|---|---:|
| box-291f30f1 | support/vertical | 40 | 62.8 | 2.93 | flange_+z/x0/s8 | 56.4 |
| box-291f30f1 | support/lateral | 44 | 120.3 | 1.53 | web_-y/x0/s8 | 118.2 |
| box-291f30f1 | load_in/vertical | 7 | 10.2 | 18.11 | web_-y/x0/s1 | 10.3 |
| box-291f30f1 | load_in/lateral | 14 | 14.8 | 12.45 | flange_+z/x1/s2 | 14.7 |
| ibeam-22be8333 | support/vertical | 54 | 28.4 | 6.48 | flange_-z_+y/x0/s2 | 27.2 |
| ibeam-22be8333 | support/lateral | 50 | 97.1 | 1.89 | flange_+z_+y/x1/s7 | 95.2 |
| ibeam-22be8333 | load_in/vertical | 34 | 11.2 | 16.36 | web/x0/s4 | 11.2 |
| ibeam-22be8333 | load_in/lateral | 28 | 10.7 | 17.17 | flange_-z_+y/x0/s1 | 11.0 |
| ibeam-f77f7cc9 | support/vertical | 48 | 27.9 | 6.59 | flange_-z_+y/x0/s1 | 27.1 |
| ibeam-f77f7cc9 | support/lateral | 50 | 83.3 | 2.21 | flange_+z_+y/x0/s7 | 77.7 |
| ibeam-f77f7cc9 | load_in/vertical | 30 | 11.4 | 16.12 | web/x0/s2 | 11.4 |
| ibeam-f77f7cc9 | load_in/lateral | 13 | 10.9 | 16.94 | hotspot/flange_+z_-y/x232.102/s-3.371 | 10.8 |
| box-85b1431c | support/vertical | 36 | 98.5 | 1.87 | flange_-z/x0/s0 | 92.2 |
| box-85b1431c | support/lateral | 37 | 163.9 | 1.12 | web_-y/x0/s0 | 153.1 |
| box-85b1431c | load_in/vertical | 22 | 14.4 | 12.80 | web_+y/x0/s4 | 14.4 |
| box-85b1431c | load_in/lateral | 16 | 26.8 | 6.87 | flange_+z/x0/s5 | 28.3 |

## Appendix B2. Per design: zones, levels, cost, quality, local size, section equilibrium

#### State of the designs (as printed by `audit_report.py --tables`)

| Design | Mass (g) | State in 23E | State now | Governing zone case and SCL | Margin S/bound | Finest level: layers, local size |
|---|---:|---|---|---|---:|---|
| box-291f30f1 | 182.123 | GLOBAL_PASS_LOCAL_UNVERIFIED | **GLOBAL_PASS_LOCAL_UNVERIFIED** | support_zone/lateral: web_+y/x0/s8 (PASS) | 1.36 | 6 layers, 0.5 t |
| ibeam-22be8333 | 257.989 | GLOBAL_PASS_LOCAL_UNVERIFIED | **GLOBAL_PASS_LOCAL_UNVERIFIED** | support_zone/lateral: flange_+z_+y/x0/s8 (PASS) | 1.49 | 6 layers, 0.56 t |
| ibeam-f77f7cc9 | 268.290 | GLOBAL_PASS_LOCAL_UNVERIFIED | **GLOBAL_PASS_LOCAL_UNVERIFIED** | support_zone/lateral: flange_+z_+y/x0/s8 (PASS) | 1.73 | 6 layers, 0.55 t |
| box-85b1431c | 139.104 | GLOBAL_PASS_LOCAL_UNVERIFIED | **GLOBAL_PASS_LOCAL_UNVERIFIED** | support_zone/lateral: web_+y/x0/s8 (PASS) | 1.05 | 6 layers, 0.57 t |

##### box-291f30f1 — box {"H": 59.459, "W": 25.564, "tf": 2.111, "tw": 1.465}

Outcome `GLOBAL_PASS`, design state **GLOBAL_PASS_LOCAL_UNVERIFIED**, wall 3149 s, policy phase23f-local-scl-v2 (92d76e2c14ebc080), commit f7204da.

| Zone | Case | Status | Reason | SCLs admitted | PASS / by margin / UNVERIFIED / FAIL | Governing SCL (bound MPa, margin) | Series (mb, MPa) and statuses | Transfer worst | Time (s) |
|---|---|---|---|---:|---|---|---|---:|---:|
| support_zone | vertical | UNVERIFIED | SCL_UNVERIFIED | 72 | 32 / 0 / 40 / 0 | flange_+z/x0/s8 (62.8, 2.93) | 59.0, 57.1, 56.7, 56.4 CONVER/UNVERI | 1.91 % | 373.8 |
| support_zone | lateral | UNVERIFIED | SCL_UNVERIFIED | 72 | 28 / 0 / 44 / 0 | web_+y/x0/s8 (135, 1.36) | 119.2, 124.3, 118.9, 118.9 CONVER/CONVER | 1.32 % | 369.4 |
| load_introduction | vertical | UNVERIFIED | SCL_UNVERIFIED | 76 | 69 / 0 / 7 / 0 | hotspot/web_-y/x232.174/s1.400 (11.8, 15.6) | 11.8, 11.8, 11.8, 11.8 CONVER/CONVER | 0.000393 % | 1491 |
| load_introduction | lateral | UNVERIFIED | SCL_UNVERIFIED | 76 | 62 / 0 / 14 / 0 | hotspot/web_-y/x232.174/s-26.153 (23.5, 7.83) | 23.4, 23.4, 23.4, 23.4 CONVER/CONVER | 0.00224 % | 1498 |

| Zone/case | Layers | Tets | Nodes | nnz (M) | Solve (s) | Peak RSS (MiB) | Estimate / budget (GiB) | Aspect max | Dihedral min..max | Local size at the governing SCL (mm, t) | Section: shear / moment error at x = pad+1t (%) | Section change to the previous level (%) |
|---|---:|---:|---:|---:|---:|---:|---|---:|---|---|---|---|
| support_zone/vertical | 2 | 16800 | 28700 | 6.439 | 4.086 | 582.4 | 0.486 / 57.8 | 9.75 | 7.45..90 | 2.39, 1.13 t | 0.69 / 1.07 |  |
| support_zone/vertical | 3 | 46656 | 73920 | 17.3 | 19.85 | 1293 | 1.2 / 57.9 | 10.3 | 7.44..90 | 1.63, 0.773 t | 1.45 / 1.51 | 2.10 / 0.45 |
| support_zone/vertical | 4 | 96288 | 146556 | 35.08 | 65.38 | 2075 | 2.37 / 58 | 11.8 | 6.58..90 | 1.3, 0.614 t | 1.78 / 1.72 | 0.72 / 0.21 |
| support_zone/vertical | 6 | 264960 | 386880 | 94.87 | 267.1 | 3714 | 6.3 / 57.8 | 13.6 | 5.22..90 | 1.08, 0.513 t | 2.02 / 1.92 | 0.42 / 0.20 |
| support_zone/lateral | 2 | 16800 | 28700 | 6.439 | 4.121 | 582.6 | 0.486 / 57.9 | 9.75 | 7.45..90 | 1.96, 1.34 t | 2.82 / 0.8 |  |
| support_zone/lateral | 3 | 46656 | 73920 | 17.3 | 19.78 | 1293 | 1.2 / 57.7 | 10.3 | 7.44..90 | 1.28, 0.877 t | 4.17 / 1.27 | 3.12 / 0.52 |
| support_zone/lateral | 4 | 96288 | 146556 | 35.08 | 65.01 | 2076 | 2.37 / 57.5 | 11.8 | 6.58..90 | 0.976, 0.666 t | 4.81 / 1.43 | 1.07 / 0.17 |
| support_zone/lateral | 6 | 264960 | 386880 | 94.87 | 265.6 | 3714 | 6.3 / 56.1 | 13.6 | 5.22..90 | 0.736, 0.502 t | 5.33 / 1.61 | 0.71 / 0.18 |
| load_introduction/vertical | 2 | 17640 | 30100 | 6.757 | 8.979 | 655.7 | 0.507 / 57.2 | 12.2 | 6.16..90 | 5.9, 4.03 t | 0.00587 / 0.0193 |  |
| load_introduction/vertical | 3 | 50112 | 79296 | 18.57 | 138.9 | 1601 | 1.28 / 57 | 10.3 | 7.44..90 | 4.08, 2.78 t | 0.00154 / 0.00134 | 0.04 / 0.02 |
| load_introduction/vertical | 4 | 101952 | 155052 | 37.14 | 355 | 2133 | 2.51 / 54.8 | 11.8 | 6.58..90 | 3.24, 2.21 t | 0.0046 / 0.00694 | 0.01 / 0.01 |
| load_introduction/vertical | 6 | 293760 | 428480 | 105.1 | 957.6 | 3995 | 6.98 / 56.2 | 13.6 | 5.22..90 | 2.28, 1.55 t | 0.00544 / 0.00762 | 0.00 / 0.00 |
| load_introduction/lateral | 2 | 17640 | 30100 | 6.757 | 8.895 | 655.5 | 0.507 / 56.8 | 12.2 | 6.16..90 | 2.63, 1.8 t | 0.00392 / 0.125 |  |
| load_introduction/lateral | 3 | 50112 | 79296 | 18.57 | 152 | 1601 | 1.28 / 56.4 | 10.3 | 7.44..90 | 1.88, 1.28 t | 0.00121 / 0.0263 | 0.06 / 0.15 |
| load_introduction/lateral | 4 | 101952 | 155052 | 37.14 | 411.1 | 2132 | 2.51 / 53.5 | 11.8 | 6.58..90 | 1.69, 1.15 t | 0.00295 / 0.0644 | 0.01 / 0.04 |
| load_introduction/lateral | 6 | 293760 | 428480 | 105.1 | 909.6 | 3994 | 6.98 / 58.1 | 13.6 | 5.22..90 | 1.36, 0.925 t | 0.00198 / 0.067 | 0.00 / 0.01 |

##### ibeam-22be8333 — ibeam {"H": 69.608, "bf": 51.935, "tf": 2.196, "tw": 2.363}

Outcome `GLOBAL_PASS`, design state **GLOBAL_PASS_LOCAL_UNVERIFIED**, wall 1036 s, policy phase23f-local-scl-v2 (92d76e2c14ebc080), commit f7204da.

| Zone | Case | Status | Reason | SCLs admitted | PASS / by margin / UNVERIFIED / FAIL | Governing SCL (bound MPa, margin) | Series (mb, MPa) and statuses | Transfer worst | Time (s) |
|---|---|---|---|---:|---|---|---|---:|---:|
| support_zone | vertical | UNVERIFIED | SCL_UNVERIFIED | 90 | 36 / 0 / 54 / 0 | flange_+z_+y/x0/s0 (34.9, 5.27) | 30.3, 31.8, 30.2, 30.0 CONVER/CONVER | 2.07 % | 175.8 |
| support_zone | lateral | UNVERIFIED | SCL_UNVERIFIED | 90 | 37 / 3 / 50 / 0 | flange_+z_+y/x0/s8 (123, 1.49) | 113.0, 116.3, 112.7, 112.7 CONVER/CONVER | 2.01 % | 176.2 |
| load_introduction | vertical | UNVERIFIED | SCL_UNVERIFIED | 90 | 55 / 1 / 34 / 0 | web/x0/s4 (11.2, 16.4) | 11.2, 11.2, 11.2, 11.2 CONVER/CONVER | 0.000124 % | 538 |
| load_introduction | lateral | UNVERIFIED | SCL_UNVERIFIED | 94 | 59 / 7 / 28 / 0 | hotspot/flange_+z_-y/x232.177/s-3.378 (11.9, 15.5) | 11.8, 11.8, 11.8, 11.8 CONVER/CONVER | 0.00135 % | 543.8 |

| Zone/case | Layers | Tets | Nodes | nnz (M) | Solve (s) | Peak RSS (MiB) | Estimate / budget (GiB) | Aspect max | Dihedral min..max | Local size at the governing SCL (mm, t) | Section: shear / moment error at x = pad+1t (%) | Section change to the previous level (%) |
|---|---:|---:|---:|---:|---:|---:|---|---:|---|---|---|---|
| support_zone/vertical | 2 | 11700 | 20305 | 4.512 | 2.577 | 486.5 | 0.359 / 58 | 8.33 | 8.89..90 | 2.83, 1.29 t | 1.43 / 1.5 |  |
| support_zone/vertical | 3 | 32040 | 51373 | 11.93 | 11.37 | 931.6 | 0.847 / 58 | 10 | 7.43..90 | 1.92, 0.875 t | 1.51 / 1.61 | 2.10 / 0.12 |
| support_zone/vertical | 4 | 67200 | 103275 | 24.58 | 45.35 | 1785 | 1.68 / 58 | 9.8 | 7.36..90 | 1.59, 0.725 t | 1.76 / 1.77 | 0.26 / 0.16 |
| support_zone/vertical | 6 | 181440 | 266747 | 65.14 | 101.2 | 2903 | 4.35 / 56.9 | 11.1 | 7.12..90 | 1.24, 0.565 t | 2.09 / 2.07 | 0.60 / 0.30 |
| support_zone/lateral | 2 | 11700 | 20305 | 4.512 | 2.57 | 486.6 | 0.359 / 57.9 | 8.33 | 8.89..90 | 2.83, 1.29 t | 7.75 / 1.97 |  |
| support_zone/lateral | 3 | 32040 | 51373 | 11.93 | 11.37 | 931.7 | 0.847 / 57.8 | 10 | 7.43..90 | 1.92, 0.875 t | 9.05 / 2.01 | 1.60 / 0.08 |
| support_zone/lateral | 4 | 67200 | 103275 | 24.58 | 45.4 | 1785 | 1.68 / 58.1 | 9.8 | 7.36..90 | 1.59, 0.725 t | 9.62 / 2.17 | 0.58 / 0.17 |
| support_zone/lateral | 6 | 181440 | 266747 | 65.14 | 101.4 | 2904 | 4.35 / 58 | 11.1 | 7.12..90 | 1.24, 0.565 t | 10.2 / 2.5 | 0.68 / 0.33 |
| load_introduction/vertical | 2 | 11700 | 20305 | 4.512 | 4.837 | 571.6 | 0.359 / 57.9 | 8.29 | 8.89..90 | 7.82, 3.31 t | 0.0132 / 0.0527 |  |
| load_introduction/vertical | 3 | 33642 | 53879 | 12.53 | 24.32 | 1154 | 0.886 / 57.7 | 12.7 | 5.74..90 | 6.19, 2.62 t | 0.00457 / 0.0217 | 0.09 / 0.07 |
| load_introduction/vertical | 4 | 69888 | 107325 | 25.56 | 110.3 | 1812 | 1.74 / 57.7 | 9.8 | 7.36..90 | 4.69, 1.98 t | 0.00166 / 0.0112 | 0.01 / 0.01 |
| load_introduction/vertical | 6 | 191808 | 281775 | 68.84 | 381.9 | 3004 | 4.59 / 57 | 11.1 | 7.12..90 | 3.2, 1.36 t | 0.00114 / 0.0224 | 0.00 / 0.01 |
| load_introduction/lateral | 2 | 11700 | 20305 | 4.512 | 5.112 | 571.8 | 0.359 / 58 | 8.29 | 8.89..90 | 3.19, 1.45 t | 0.00631 / 0.0396 |  |
| load_introduction/lateral | 3 | 33642 | 53879 | 12.53 | 25.6 | 1154 | 0.886 / 57.7 | 12.7 | 5.74..90 | 2.61, 1.19 t | 0.00304 / 0.0121 | 0.17 / 0.05 |
| load_introduction/lateral | 4 | 69888 | 107325 | 25.56 | 113.4 | 1812 | 1.74 / 57.8 | 9.8 | 7.36..90 | 2.14, 0.975 t | 0.00244 / 0.00378 | 0.03 / 0.01 |
| load_introduction/lateral | 6 | 191808 | 281775 | 68.84 | 385.3 | 3004 | 4.59 / 58.3 | 11.1 | 7.12..90 | 1.73, 0.786 t | 0.00482 / 0.00668 | 0.01 / 0.01 |

##### ibeam-f77f7cc9 — ibeam {"H": 69.492, "bf": 55.847, "tf": 2.231, "tw": 2.28}

Outcome `GLOBAL_PASS`, design state **GLOBAL_PASS_LOCAL_UNVERIFIED**, wall 1541 s, policy phase23f-local-scl-v2 (92d76e2c14ebc080), commit f7204da.

| Zone | Case | Status | Reason | SCLs admitted | PASS / by margin / UNVERIFIED / FAIL | Governing SCL (bound MPa, margin) | Series (mb, MPa) and statuses | Transfer worst | Time (s) |
|---|---|---|---|---:|---|---|---|---:|---:|
| support_zone | vertical | UNVERIFIED | SCL_UNVERIFIED | 90 | 42 / 0 / 48 / 0 | flange_+z_+y/x0/s0 (33.3, 5.52) | 29.0, 30.4, 28.9, 28.7 CONVER/CONVER | 2.1 % | 271.4 |
| support_zone | lateral | UNVERIFIED | SCL_UNVERIFIED | 90 | 40 / 0 / 50 / 0 | flange_+z_+y/x0/s8 (106, 1.73) | 97.5, 100.2, 97.1, 97.1 CONVER/CONVER | 1.95 % | 267.6 |
| load_introduction | vertical | UNVERIFIED | SCL_UNVERIFIED | 90 | 59 / 1 / 30 / 0 | web/x0/s4 (11.6, 15.9) | 11.5, 11.5, 11.6, 11.6 CONVER/CONVER | 4.75e-05 % | 909.6 |
| load_introduction | lateral | UNVERIFIED | SCL_UNVERIFIED | 94 | 69 / 12 / 13 / 0 | hotspot/flange_+z_-y/x232.102/s-3.371 (10.9, 16.9) | 10.8, 10.8, 10.8, 10.8 CONVER/CONVER | 0.00132 % | 931.8 |

| Zone/case | Layers | Tets | Nodes | nnz (M) | Solve (s) | Peak RSS (MiB) | Estimate / budget (GiB) | Aspect max | Dihedral min..max | Local size at the governing SCL (mm, t) | Section: shear / moment error at x = pad+1t (%) | Section change to the previous level (%) |
|---|---:|---:|---:|---:|---:|---:|---|---:|---|---|---|---|
| support_zone/vertical | 2 | 11880 | 20615 | 4.582 | 2.44 | 493.2 | 0.364 / 54.1 | 7.77 | 9.47..90 | 2.97, 1.33 t | 1.28 / 1.46 |  |
| support_zone/vertical | 3 | 32040 | 51373 | 11.93 | 10.71 | 933.7 | 0.847 / 53.7 | 10.1 | 7.29..90 | 2.02, 0.904 t | 1.25 / 1.58 | 2.73 / 0.13 |
| support_zone/vertical | 4 | 64512 | 99225 | 23.6 | 75.37 | 1763 | 1.62 / 54.3 | 10.2 | 7.21..90 | 1.5, 0.671 t | 1.8 / 1.86 | 1.69 / 0.28 |
| support_zone/vertical | 6 | 177012 | 260429 | 63.57 | 168 | 2864 | 4.24 / 55.6 | 11.1 | 7.25..90 | 1.23, 0.549 t | 1.94 / 2.09 | 0.53 / 0.23 |
| support_zone/lateral | 2 | 11880 | 20615 | 4.582 | 2.466 | 493.4 | 0.364 / 54.1 | 7.77 | 9.47..90 | 2.97, 1.33 t | 7 / 1.91 |  |
| support_zone/lateral | 3 | 32040 | 51373 | 11.93 | 10.69 | 933.9 | 0.847 / 53.6 | 10.1 | 7.29..90 | 2.02, 0.904 t | 8.24 / 1.93 | 1.56 / 0.07 |
| support_zone/lateral | 4 | 64512 | 99225 | 23.6 | 72.53 | 1763 | 1.62 / 54.1 | 10.2 | 7.21..90 | 1.5, 0.671 t | 8.82 / 2.28 | 0.94 / 0.35 |
| support_zone/lateral | 6 | 177012 | 260429 | 63.57 | 161.6 | 2864 | 4.24 / 53.3 | 11.1 | 7.25..90 | 1.23, 0.549 t | 9.3 / 2.48 | 0.49 / 0.20 |
| load_introduction/vertical | 2 | 11880 | 20615 | 4.582 | 5.096 | 576.6 | 0.364 / 57.8 | 7.72 | 9.47..90 | 7.13, 3.13 t | 0.00836 / 0.0409 |  |
| load_introduction/vertical | 3 | 32040 | 51373 | 11.93 | 22.72 | 1104 | 0.847 / 56.5 | 9.8 | 7.29..90 | 6.09, 2.67 t | 0.0105 / 0.0618 | 0.11 / 0.10 |
| load_introduction/vertical | 4 | 67200 | 103275 | 24.58 | 156.8 | 1788 | 1.68 / 55.8 | 10.2 | 7.21..90 | 4.63, 2.03 t | 0.00545 / 0.036 | 0.10 / 0.10 |
| load_introduction/vertical | 6 | 193104 | 283751 | 69.31 | 690.8 | 3016 | 4.62 / 52.8 | 11.1 | 7.25..90 | 3.06, 1.34 t | 0.000468 / 0.00867 | 0.04 / 0.04 |
| load_introduction/lateral | 2 | 11880 | 20615 | 4.582 | 5.024 | 577.1 | 0.364 / 57.7 | 7.72 | 9.47..90 | 3.29, 1.48 t | 0.0042 / 0.0144 |  |
| load_introduction/lateral | 3 | 32040 | 51373 | 11.93 | 22.43 | 1105 | 0.847 / 56.3 | 9.8 | 7.29..90 | 2.66, 1.19 t | 0.00465 / 0.0193 | 0.17 / 0.03 |
| load_introduction/lateral | 4 | 67200 | 103275 | 24.58 | 157.2 | 1788 | 1.68 / 56.1 | 10.2 | 7.21..90 | 2.33, 1.05 t | 0.00334 / 0.0144 | 0.17 / 0.03 |
| load_introduction/lateral | 6 | 193104 | 283751 | 69.31 | 711.9 | 3016 | 4.62 / 54 | 11.1 | 7.25..90 | 1.77, 0.795 t | 0.00101 / 0.0037 | 0.07 / 0.02 |

##### box-85b1431c — box {"W": 25.0, "H": 51.4, "tw": 1.4, "tf": 1.4}

Outcome `GLOBAL_PASS`, design state **GLOBAL_PASS_LOCAL_UNVERIFIED**, wall 2400 s, policy phase23f-local-scl-v2 (92d76e2c14ebc080), commit f7204da.

| Zone | Case | Status | Reason | SCLs admitted | PASS / by margin / UNVERIFIED / FAIL | Governing SCL (bound MPa, margin) | Series (mb, MPa) and statuses | Transfer worst | Time (s) |
|---|---|---|---|---:|---|---|---|---:|---:|
| support_zone | vertical | UNVERIFIED | SCL_UNVERIFIED | 72 | 36 / 0 / 36 / 0 | flange_+z/x0/s0 (107, 1.72) | 93.1, 97.6, 93.1, 92.7 CONVER/CONVER | 1.41 % | 300.6 |
| support_zone | lateral | UNVERIFIED | SCL_UNVERIFIED | 72 | 34 / 1 / 37 / 0 | web_+y/x0/s8 (175, 1.05) | 154.6, 160.8, 153.9, 153.8 CONVER/CONVER | 1.33 % | 297.7 |
| load_introduction | vertical | UNVERIFIED | SCL_UNVERIFIED | 76 | 54 / 0 / 22 / 0 | hotspot/web_-y/x232.123/s-0.928 (14.6, 12.6) | 14.5, 14.6, 14.6, 14.6 CONVER/CONVER | 0.000258 % | 1097 |
| load_introduction | lateral | UNVERIFIED | SCL_UNVERIFIED | 76 | 60 / 0 / 16 / 0 | flange_-z/x0/s0 (28.6, 6.44) | 28.2, 28.3, 28.1, 28.2 CONVER/CONVER | 0.00347 % | 1091 |

| Zone/case | Layers | Tets | Nodes | nnz (M) | Solve (s) | Peak RSS (MiB) | Estimate / budget (GiB) | Aspect max | Dihedral min..max | Local size at the governing SCL (mm, t) | Section: shear / moment error at x = pad+1t (%) | Section change to the previous level (%) |
|---|---:|---:|---:|---:|---:|---:|---|---:|---|---|---|---|
| support_zone/vertical | 2 | 16416 | 28080 | 6.295 | 3.905 | 566.7 | 0.476 / 58.3 | 9.55 | 7.4..90 | 1.86, 1.33 t | 2.36 / 1.03 |  |
| support_zone/vertical | 3 | 44100 | 69972 | 16.36 | 16.57 | 1184 | 1.14 / 58.3 | 11.3 | 7.16..90 | 1.22, 0.871 t | 2.19 / 0.453 | 3.95 / 0.65 |
| support_zone/vertical | 4 | 90768 | 138348 | 33.09 | 67.09 | 2015 | 2.24 / 58.4 | 11.2 | 7.17..90 | 0.921, 0.658 t | 2.88 / 1.38 | 3.12 / 0.98 |
| support_zone/vertical | 6 | 247968 | 362440 | 88.82 | 199.2 | 3543 | 5.91 / 58.4 | 11.1 | 7.31..90 | 0.773, 0.552 t | 2.98 / 1.47 | 1.07 / 0.10 |
| support_zone/lateral | 2 | 16416 | 28080 | 6.295 | 3.871 | 566.5 | 0.476 / 58.3 | 9.55 | 7.4..90 | 1.89, 1.35 t | 2.72 / 0.944 |  |
| support_zone/lateral | 3 | 44100 | 69972 | 16.36 | 16.38 | 1184 | 1.14 / 57.9 | 11.3 | 7.16..90 | 1.26, 0.901 t | 2.2 / 0.459 | 7.41 / 0.61 |
| support_zone/lateral | 4 | 90768 | 138348 | 33.09 | 66.2 | 2015 | 2.24 / 58 | 11.2 | 7.17..90 | 0.946, 0.675 t | 3.46 / 1.31 | 5.93 / 0.96 |
| support_zone/lateral | 6 | 247968 | 362440 | 88.82 | 197 | 3543 | 5.91 / 56.8 | 11.1 | 7.31..90 | 0.796, 0.569 t | 3.54 / 1.47 | 1.95 / 0.18 |
| load_introduction/vertical | 2 | 18144 | 30960 | 6.95 | 8.779 | 653.5 | 0.519 / 58.3 | 10.2 | 7.4..90 | 5.72, 4.08 t | 0.00385 / 0.0191 |  |
| load_introduction/vertical | 3 | 45864 | 72716 | 17.01 | 35.3 | 1468 | 1.18 / 58 | 11.3 | 7.16..90 | 4.27, 3.05 t | 0.00845 / 0.0375 | 0.13 / 0.06 |
| load_introduction/vertical | 4 | 96624 | 147132 | 35.21 | 206.8 | 2073 | 2.38 / 57.9 | 11.2 | 7.17..90 | 3.3, 2.36 t | 0.00194 / 0.00699 | 0.10 / 0.04 |
| load_introduction/vertical | 6 | 277488 | 405080 | 99.34 | 830.9 | 3829 | 6.6 / 58.3 | 11.1 | 7.31..90 | 2.33, 1.67 t | 0.0073 / 0.0139 | 0.04 / 0.02 |
| load_introduction/lateral | 2 | 18144 | 30960 | 6.95 | 8.904 | 653.8 | 0.519 / 58.2 | 10.2 | 7.4..90 | 1.86, 1.33 t | 0.0188 / 0.119 |  |
| load_introduction/lateral | 3 | 45864 | 72716 | 17.01 | 36.06 | 1468 | 1.18 / 57.9 | 11.3 | 7.16..90 | 1.22, 0.871 t | 0.0458 / 0.223 | 0.22 / 0.34 |
| load_introduction/lateral | 4 | 96624 | 147132 | 35.21 | 205.5 | 2073 | 2.38 / 58.2 | 11.2 | 7.17..90 | 0.921, 0.658 t | 0.00887 / 0.0458 | 0.16 / 0.27 |
| load_introduction/lateral | 6 | 277488 | 405080 | 99.34 | 820.3 | 3830 | 6.6 / 56.6 | 11.1 | 7.31..90 | 0.773, 0.552 t | 0.017 / 0.0937 | 0.07 / 0.14 |



## Appendix B3. Raw peaks and section equilibrium

#### Raw peak (NOT_ASSESSED, never part of a verdict) and hotspot per level

| Design | Zone / case | raw peak von Mises per level, 2/3/4/6 layers (MPa) | slope d ln P / d ln(layers) | hotspot node (finest) von Mises (MPa) | at the governing line, peak tensor von Mises per level (MPa) |
|---|---|---|---:|---:|---|
| box-291f30f1 | support/vertical | 140, 169, 194, 235 | +0.47 | 183 | 5.1, 5.2, 4.1, 3.8 |
| box-291f30f1 | support/lateral | 278, 334, 382, 462 | +0.46 | 361 | 13.4, 18.8, 10.3, 9.8 |
| box-291f30f1 | load_in/vertical | 14, 15, 16, 18 | +0.25 | 14 | 0.0, 0.0, 0.0, 0.0 |
| box-291f30f1 | load_in/lateral | 42, 47, 51, 56 | +0.27 | 42 | 0.5, 0.3, 0.3, 0.3 |
| ibeam-22be8333 | support/vertical | 60, 74, 86, 107 | +0.53 | 81 | 3.2, 5.7, 3.2, 3.0 |
| ibeam-22be8333 | support/lateral | 194, 230, 260, 312 | +0.43 | 249 | 6.1, 8.4, 2.2, 1.6 |
| ibeam-22be8333 | load_in/vertical | 14, 16, 16, 17 | +0.21 | 15 | 0.0, 0.0, 0.0, 0.0 |
| ibeam-22be8333 | load_in/lateral | 15, 16, 17, 19 | +0.23 | 16 | 0.1, 0.0, 0.0, 0.0 |
| ibeam-f77f7cc9 | support/vertical | 57, 71, 82, 102 | +0.53 | 77 | 3.1, 5.4, 3.1, 2.9 |
| ibeam-f77f7cc9 | support/lateral | 168, 199, 225, 270 | +0.43 | 216 | 5.4, 7.4, 1.9, 1.4 |
| ibeam-f77f7cc9 | load_in/vertical | 15, 18, 16, 19 | +0.19 | 15 | 0.0, 0.0, 0.0, 0.0 |
| ibeam-f77f7cc9 | load_in/lateral | 14, 15, 16, 17 | +0.23 | 14 | 0.1, 0.0, 0.0, 0.0 |
| box-85b1431c | support/vertical | 214, 258, 295, 357 | +0.47 | 281 | 8.7, 16.1, 8.6, 7.9 |
| box-85b1431c | support/lateral | 353, 426, 486, 587 | +0.46 | 462 | 16.4, 23.2, 12.5, 11.8 |
| box-85b1431c | load_in/vertical | 17, 19, 21, 22 | +0.23 | 17 | 0.0, 0.0, 0.0, 0.0 |
| box-85b1431c | load_in/lateral | 48, 55, 60, 65 | +0.27 | 50 | 0.6, 0.4, 0.3, 0.2 |

#### Section equilibrium at the four planes (finest level 6 layers; error against the known loads; change from 4 to 6 layers of the resultants)

| Design | Zone / case | plane: sleeve/pad edge | +1 t | +2 t | +3 t |
|---|---|---|---|---|---|
| box-291f30f1 | support/vertical | shear 38.48 / axial 0.66 / moment 26.38 %; change 9.63 / 5.13 % | shear 2.02 / axial 0.01 / moment 1.92 %; change 0.42 / 0.20 % | shear 2.00 / axial 0.01 / moment 1.91 %; change 0.21 / 0.18 % | shear 2.02 / axial 0.02 / moment 1.91 %; change 0.23 / 0.18 % |
| box-291f30f1 | support/lateral | shear 42.83 / axial 1.03 / moment 27.38 %; change 11.37 / 5.42 % | shear 5.33 / axial 0.02 / moment 1.61 %; change 0.71 / 0.18 % | shear 5.31 / axial 0.01 / moment 1.58 %; change 0.48 / 0.18 % | shear 5.33 / axial 0.03 / moment 1.55 %; change 0.50 / 0.18 % |
| box-291f30f1 | load_in/vertical | shear 0.00 / axial 0.00 / moment 0.00 %; change 0.00 / 0.00 % | shear 0.01 / axial 0.04 / moment 0.01 %; change 0.00 / 0.00 % | shear 0.00 / axial 0.01 / moment 0.00 %; change 0.01 / 0.01 % | shear 0.04 / axial 0.29 / moment 0.08 %; change 0.05 / 0.04 % |
| box-291f30f1 | load_in/lateral | shear 0.00 / axial 0.00 / moment 0.00 %; change 0.00 / 0.01 % | shear 0.00 / axial 0.09 / moment 0.07 %; change 0.00 / 0.01 % | shear 0.00 / axial 0.02 / moment 0.02 %; change 0.02 / 0.08 % | shear 0.03 / axial 0.67 / moment 0.26 %; change 0.09 / 0.19 % |
| ibeam-22be8333 | support/vertical | shear 37.92 / axial 0.53 / moment 28.49 %; change 9.44 / 5.55 % | shear 2.09 / axial 0.02 / moment 2.07 %; change 0.60 / 0.30 % | shear 2.08 / axial 0.01 / moment 2.06 %; change 0.23 / 0.22 % | shear 2.01 / axial 0.06 / moment 2.07 %; change 0.21 / 0.23 % |
| ibeam-22be8333 | support/lateral | shear 49.78 / axial 1.38 / moment 30.83 %; change 9.96 / 5.87 % | shear 10.18 / axial 0.03 / moment 2.50 %; change 0.68 / 0.33 % | shear 10.18 / axial 0.03 / moment 2.41 %; change 0.60 / 0.22 % | shear 10.18 / axial 0.07 / moment 2.33 %; change 0.59 / 0.22 % |
| ibeam-22be8333 | load_in/vertical | shear 0.01 / axial 0.09 / moment 0.03 %; change 0.01 / 0.02 % | shear 0.00 / axial 0.07 / moment 0.02 %; change 0.00 / 0.01 % | shear 0.00 / axial 0.06 / moment 0.02 %; change 0.04 / 0.05 % | shear 0.04 / axial 0.46 / moment 0.04 %; change 0.06 / 0.04 % |
| ibeam-22be8333 | load_in/lateral | shear 0.01 / axial 0.30 / moment 0.01 %; change 0.04 / 0.01 % | shear 0.00 / axial 0.15 / moment 0.01 %; change 0.01 / 0.01 % | shear 0.00 / axial 0.11 / moment 0.00 %; change 0.06 / 0.02 % | shear 0.04 / axial 0.89 / moment 0.12 %; change 0.09 / 0.06 % |
| ibeam-f77f7cc9 | support/vertical | shear 38.59 / axial 0.50 / moment 28.59 %; change 9.65 / 5.54 % | shear 1.94 / axial 0.10 / moment 2.09 %; change 0.53 / 0.23 % | shear 1.97 / axial 0.03 / moment 2.10 %; change 0.37 / 0.27 % | shear 1.98 / axial 0.02 / moment 2.10 %; change 0.25 / 0.25 % |
| ibeam-f77f7cc9 | support/lateral | shear 48.05 / axial 1.30 / moment 30.72 %; change 9.72 / 5.82 % | shear 9.30 / axial 0.04 / moment 2.48 %; change 0.49 / 0.20 % | shear 9.26 / axial 0.03 / moment 2.43 %; change 0.46 / 0.25 % | shear 9.26 / axial 0.02 / moment 2.37 %; change 0.42 / 0.24 % |
| ibeam-f77f7cc9 | load_in/vertical | shear 0.00 / axial 0.01 / moment 0.00 %; change 0.04 / 0.04 % | shear 0.00 / axial 0.03 / moment 0.01 %; change 0.04 / 0.04 % | shear 0.00 / axial 0.12 / moment 0.03 %; change 0.04 / 0.06 % | shear 0.04 / axial 0.46 / moment 0.05 %; change 0.06 / 0.04 % |
| ibeam-f77f7cc9 | load_in/lateral | shear 0.00 / axial 0.03 / moment 0.00 %; change 0.08 / 0.01 % | shear 0.00 / axial 0.05 / moment 0.00 %; change 0.07 / 0.02 % | shear 0.00 / axial 0.20 / moment 0.01 %; change 0.06 / 0.02 % | shear 0.04 / axial 0.80 / moment 0.12 %; change 0.09 / 0.05 % |
| box-85b1431c | support/vertical | shear 40.58 / axial 0.72 / moment 27.94 %; change 10.09 / 5.57 % | shear 2.98 / axial 0.15 / moment 1.47 %; change 1.07 / 0.10 % | shear 3.08 / axial 0.08 / moment 1.54 %; change 0.52 / 0.23 % | shear 2.99 / axial 0.05 / moment 1.52 %; change 0.32 / 0.20 % |
| box-85b1431c | support/lateral | shear 45.98 / axial 0.87 / moment 27.86 %; change 12.46 / 5.53 % | shear 3.54 / axial 0.28 / moment 1.47 %; change 1.95 / 0.18 % | shear 3.69 / axial 0.15 / moment 1.52 %; change 0.98 / 0.26 % | shear 3.52 / axial 0.11 / moment 1.49 %; change 0.85 / 0.24 % |
| box-85b1431c | load_in/vertical | shear 0.00 / axial 0.10 / moment 0.01 %; change 0.06 / 0.02 % | shear 0.01 / axial 0.09 / moment 0.01 %; change 0.04 / 0.02 % | shear 0.01 / axial 0.12 / moment 0.01 %; change 0.05 / 0.02 % | shear 0.03 / axial 0.24 / moment 0.07 %; change 0.05 / 0.03 % |
| box-85b1431c | load_in/lateral | shear 0.00 / axial 0.15 / moment 0.06 %; change 0.08 / 0.13 % | shear 0.02 / axial 0.16 / moment 0.09 %; change 0.07 / 0.14 % | shear 0.02 / axial 0.20 / moment 0.10 %; change 0.08 / 0.15 % | shear 0.02 / axial 0.52 / moment 0.16 %; change 0.08 / 0.11 % |


## Appendix C. Mesh around the governing lines of the 23E audit (Part 0.3)

Reproduced with a probe program kept in the scratch directory (not committed; it links `liblab.a` and calls the sweep mesher; the counts agree exactly with the audit meshes of 23E). "max edge near" is the longest corner edge among the tetrahedra within one wall thickness of the line.

| Design | Zone/case | SCL | t (mm) | level | layers across t | axial extent (mm) | along-wall extent (mm) | max edge near (mm) | max edge/t | elements crossed |
|---|---|---|---:|---|---:|---:|---:|---:|---:|---:|
| box-291f30f1 | support/vertical | web_+y/x1/s0 | 1.465 | h=12 (4608 tets) | 8.0 | 10.00 | 7.43 | 12.31 | 8.4 | 24 |
| box-291f30f1 | support/vertical | web_+y/x1/s0 | 1.465 | h=8 (7680 tets) | 8.0 | 5.00 | 7.43 | 8.96 | 6.1 | 24 |
| box-291f30f1 | support/vertical | web_+y/x1/s0 | 1.465 | h=6 (36864 tets) | 16.0 | 6.00 | 3.72 | 7.06 | 4.8 | 48 |
| box-291f30f1 | support/lateral | web_+y/x1/s8 | 1.465 | h=12 (4608 tets) | 8.0 | 10.00 | 7.43 | 12.46 | 8.5 | 30 |
| box-291f30f1 | support/lateral | web_+y/x1/s8 | 1.465 | h=8 (7680 tets) | 8.0 | 5.00 | 7.43 | 8.96 | 6.1 | 28 |
| box-291f30f1 | support/lateral | web_+y/x1/s8 | 1.465 | h=6 (36864 tets) | 16.0 | 6.00 | 3.72 | 7.06 | 4.8 | 49 |
| box-291f30f1 | load/vertical | web_-y/x0/s3 | 1.465 | h=12 (4608 tets) | 8.0 | 10.00 | 7.43 | 12.46 | 8.5 | 29 |
| box-291f30f1 | load/vertical | web_-y/x0/s3 | 1.465 | h=8 (6144 tets) | 8.0 | 7.50 | 7.43 | 10.56 | 7.2 | 28 |
| box-291f30f1 | load/vertical | web_-y/x0/s3 | 1.465 | h=6 (30720 tets) | 16.0 | 6.00 | 3.72 | 7.06 | 4.8 | 50 |
| box-291f30f1 | load/lateral | hotspot/flange_+z/x236.500/s9.205 | 2.111 | h=12 (4608 tets) | 8.0 | 10.00 | 3.20 | 10.50 | 5.0 | 25 |
| box-291f30f1 | load/lateral | hotspot/flange_+z/x236.500/s9.205 | 2.111 | h=8 (6144 tets) | 8.0 | 7.50 | 3.20 | 8.15 | 3.9 | 25 |
| box-291f30f1 | load/lateral | hotspot/flange_+z/x236.500/s9.205 | 2.111 | h=6 (30720 tets) | 16.0 | 6.00 | 1.60 | 6.21 | 2.9 | 56 |
| ibeam-22be8333 | support/vertical | flange_+z_-y/x1/s0 | 2.196 | h=12 (5760 tets) | 8.0 | 10.00 | 6.49 | 11.92 | 5.4 | 24 |
| ibeam-22be8333 | support/vertical | flange_+z_-y/x1/s0 | 2.196 | h=8 (38400 tets) | 16.0 | 7.50 | 3.25 | 8.17 | 3.7 | 58 |
| ibeam-22be8333 | support/vertical | flange_+z_-y/x1/s0 | 2.196 | h=6 (46080 tets) | 16.0 | 6.00 | 3.25 | 6.82 | 3.1 | 60 |
| ibeam-22be8333 | support/lateral | hotspot/flange_+z_-y/x12.500/s-23.771 | 2.196 | h=12 (5760 tets) | 8.0 | 10.00 | 6.49 | 10.56 | 4.8 | 26 |
| ibeam-22be8333 | support/lateral | hotspot/flange_+z_-y/x12.500/s-23.771 | 2.196 | h=8 (38400 tets) | 16.0 | 5.00 | 3.25 | 5.96 | 2.7 | 51 |
| ibeam-22be8333 | support/lateral | hotspot/flange_+z_-y/x12.500/s-23.771 | 2.196 | h=6 (46080 tets) | 16.0 | 6.00 | 3.25 | 6.82 | 3.1 | 58 |
| ibeam-22be8333 | load/vertical | web/x0/s3 | 2.363 | h=12 (5760 tets) | 8.0 | 10.00 | 8.15 | 12.91 | 5.5 | 27 |
| ibeam-22be8333 | load/vertical | web/x0/s3 | 2.363 | h=8 (30720 tets) | 16.0 | 7.50 | 4.08 | 8.54 | 3.6 | 60 |
| ibeam-22be8333 | load/vertical | web/x0/s3 | 2.363 | h=6 (38400 tets) | 16.0 | 6.00 | 4.08 | 7.25 | 3.1 | 54 |
| ibeam-22be8333 | load/lateral | hotspot/flange_-z_-y/x235.000/s-3.378 | 2.196 | h=12 (5760 tets) | 8.0 | 10.00 | 6.49 | 11.92 | 5.4 | 42 |
| ibeam-22be8333 | load/lateral | hotspot/flange_-z_-y/x235.000/s-3.378 | 2.196 | h=8 (30720 tets) | 16.0 | 7.50 | 3.25 | 8.17 | 3.7 | 108 |
| ibeam-22be8333 | load/lateral | hotspot/flange_-z_-y/x235.000/s-3.378 | 2.196 | h=6 (38400 tets) | 16.0 | 6.00 | 3.25 | 6.82 | 3.1 | 75 |
| ibeam-f77f7cc9 | support/vertical | flange_+z_-y/x1/s0 | 2.231 | h=12 (5760 tets) | 8.0 | 10.00 | 6.98 | 12.20 | 5.5 | 21 |
| ibeam-f77f7cc9 | support/vertical | flange_+z_-y/x1/s0 | 2.231 | h=8 (38400 tets) | 16.0 | 7.50 | 3.49 | 8.27 | 3.7 | 58 |
| ibeam-f77f7cc9 | support/vertical | flange_+z_-y/x1/s0 | 2.231 | h=6 (46080 tets) | 16.0 | 6.00 | 3.49 | 6.94 | 3.1 | 58 |
| ibeam-f77f7cc9 | support/lateral | hotspot/flange_+z_-y/x12.500/s-25.693 | 2.231 | h=12 (5760 tets) | 8.0 | 10.00 | 6.98 | 10.64 | 4.8 | 26 |
| ibeam-f77f7cc9 | support/lateral | hotspot/flange_+z_-y/x12.500/s-25.693 | 2.231 | h=8 (38400 tets) | 16.0 | 5.00 | 3.49 | 6.10 | 2.7 | 51 |
| ibeam-f77f7cc9 | support/lateral | hotspot/flange_+z_-y/x12.500/s-25.693 | 2.231 | h=6 (46080 tets) | 16.0 | 6.00 | 3.49 | 6.94 | 3.1 | 58 |
| ibeam-f77f7cc9 | load/vertical | flange_-z_-y/x0/s8 | 2.231 | h=12 (5760 tets) | 8.0 | 10.00 | 6.98 | 12.20 | 5.5 | 37 |
| ibeam-f77f7cc9 | load/vertical | flange_-z_-y/x0/s8 | 2.231 | h=8 (30720 tets) | 16.0 | 7.50 | 3.49 | 8.27 | 3.7 | 76 |
| ibeam-f77f7cc9 | load/vertical | flange_-z_-y/x0/s8 | 2.231 | h=6 (38400 tets) | 16.0 | 6.00 | 3.49 | 6.94 | 3.1 | 64 |
| ibeam-f77f7cc9 | load/lateral | hotspot/flange_-z_-y/x235.000/s-3.371 | 2.231 | h=12 (5760 tets) | 8.0 | 10.00 | 6.98 | 12.20 | 5.5 | 40 |
| ibeam-f77f7cc9 | load/lateral | hotspot/flange_-z_-y/x235.000/s-3.371 | 2.231 | h=8 (30720 tets) | 16.0 | 7.50 | 3.49 | 8.27 | 3.7 | 100 |
| ibeam-f77f7cc9 | load/lateral | hotspot/flange_-z_-y/x235.000/s-3.371 | 2.231 | h=6 (38400 tets) | 16.0 | 6.00 | 3.49 | 6.94 | 3.1 | 74 |
| box-85b1431c | support/vertical | flange_-z/x1/s0 | 1.400 | h=12 (4608 tets) | 8.0 | 10.00 | 3.12 | 10.48 | 7.5 | 24 |
| box-85b1431c | support/vertical | flange_-z/x1/s0 | 1.400 | h=8 (7680 tets) | 8.0 | 5.00 | 3.12 | 5.90 | 4.2 | 25 |
| box-85b1431c | support/vertical | flange_-z/x1/s0 | 1.400 | h=6 (36864 tets) | 16.0 | 6.00 | 1.56 | 6.20 | 4.4 | 54 |
| box-85b1431c | support/lateral | web_+y/x1/s8 | 1.400 | h=12 (4608 tets) | 8.0 | 10.00 | 6.42 | 11.89 | 8.5 | 31 |
| box-85b1431c | support/lateral | web_+y/x1/s8 | 1.400 | h=8 (7680 tets) | 8.0 | 5.00 | 6.42 | 8.14 | 5.8 | 28 |
| box-85b1431c | support/lateral | web_+y/x1/s8 | 1.400 | h=6 (36864 tets) | 16.0 | 6.00 | 3.21 | 6.81 | 4.9 | 51 |
| box-85b1431c | load/vertical | web_+y/x0/s4 | 1.400 | h=12 (4608 tets) | 8.0 | 10.00 | 6.42 | 0.00 | 0.0 | 26 |
| box-85b1431c | load/vertical | web_+y/x0/s4 | 1.400 | h=8 (6144 tets) | 8.0 | 7.50 | 6.42 | 9.88 | 7.1 | 25 |
| box-85b1431c | load/vertical | web_+y/x0/s4 | 1.400 | h=6 (30720 tets) | 16.0 | 6.00 | 3.21 | 6.81 | 4.9 | 50 |
| box-85b1431c | load/lateral | flange_-z/x0/s8 | 1.400 | h=12 (4608 tets) | 8.0 | 10.00 | 3.12 | 10.48 | 7.5 | 27 |
| box-85b1431c | load/lateral | flange_-z/x0/s8 | 1.400 | h=8 (6144 tets) | 8.0 | 7.50 | 3.12 | 8.12 | 5.8 | 24 |
| box-85b1431c | load/lateral | flange_-z/x0/s8 | 1.400 | h=6 (30720 tets) | 16.0 | 6.00 | 1.56 | 6.20 | 4.4 | 56 |
