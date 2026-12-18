# AutoDesign certification policy: the single source of truth

This document defines **what a certificate of a boom design claims**: the vocabulary of states, the global gates with their numbers, the local stress policy
(Phase 23E; local mesh Phase 23F; bounds, nodal-force components and mesh quality Phase 23G), the idealizations every certificate declares, what is not covered, and the rules of evidence classes, dominance, censoring, time budget and
robustness (Phases 21). Other documents ([fidelity ladder](AUTODESIGN_FIDELITY.md), [buckling identity](BUCKLING_VERIFICATION.md), [calibration](AUTODESIGN_CALIBRATION.md),
[recovery](AUTODESIGN_CAMPAIGN_RECOVERY.md), [load/boundary submodeling](LOAD_BOUNDARY_SUBMODELING.md)) describe mechanisms and refer here for rules; none restates a rule.
Code: `tools/autodesign/{certification,richardson,local_stress,local_verification,ranking,robust,budget,campaign}.py` and `problem.py` (every limit). The Phase 23E measurements,
the re-audit of the historical certificates and the deviations are in [the Phase 23E report](PHASE23E_CERTIFICATION_TRUTH_REPORT.md).

# Part I. State of a design, gates and the local stress policy

## I.1 Vocabulary

**A gate** is `PASS`, `FAIL` or `UNVERIFIED`. `PASS`: the conservative end of its uncertainty band meets the limit and the evidence is usable. `FAIL`: even the *optimistic* end
violates the limit, an established physical violation. `UNVERIFIED`: anything else (no usable evidence, a band wider than 25 % of the value, a series that does not decay, an unidentified
mode). A gate that did not produce evidence because the run ended has an *execution status*, `TIMEOUT`, `SOLVER_FAILED` or `MODEL_INVALID`: censored evidence, never a statement about the design
(Part II, section 5). `NOT_REQUIRED` marks a gate the family policy does not require.

**A design** is in exactly one of four states (`certification.certify(...)["design_status"]`, `local_verification.certificate`):

| State | Meaning |
| --- | --- |
| `INFEASIBLE` | at least one gate, global or local, is `FAIL` |
| `UNVERIFIED` | no gate fails and the evidence of a global gate is missing or untrustworthy (an execution outcome is reported next to it as `execution_outcome`) |
| `GLOBAL_PASS_LOCAL_UNVERIFIED` | every required global gate `PASS`; the local zones are not both `PASS` (not run, or `UNVERIFIED`) |
| `COMPLETE_PASS` | every required global gate and both local zones (support zone, load introduction) `PASS` |

`GLOBAL_PASS` is the verdict of the **global chain alone** (`outcome`, `verified`, and the campaign evidence class of the same name): it is not a complete certificate. An unresolved local zone is never
waived and never turns a global pass into a failure.

**Robustness** is a separate attribute of the global level of the nominal design: `ROBUST_DEMONSTRATED` (N, the number of geometries that meet every limit and the one-sided 95 % Clopper–Pearson
lower bound are stated; Part II, section 7), `ROBUST_FAILED` (a sampled geometry violates a limit, or the scatter model is below its target), `ROBUST_NOT_ASSESSED`. The local zones are **not**
re-verified on the sampled geometries.

No other state exists: the former `FEASIBLE` (the name of the global verdict, now `GLOBAL_PASS`), `CERTIFIED` (the name of the evidence class, now `GLOBAL_PASS`), `GLOBAL_FAIL`, `LOCAL_FAIL`, `GLOBAL_UNVERIFIED_LOCAL_UNVERIFIED` and the hotspot class `SINGULAR` were duplicates or never produced.

## I.2 The pipeline

`certify` (certification.py) runs, on the nominal design, in this order and stops expensive studies after an established violation: geometry rules → section displacement and nominal support stress,
both load cases → tracked modal → tracked buckling, both load patterns → (family policy) the T10 comparison → (`local="always"`) the support zone and the load-introduction zone, each in both load cases. The
numerical studies are the lab's own `VerificationStudy` (3 or 4 shell sizes, Richardson/GCI, mode tracking in C), resumable through a study cache keyed by the binary; the verdicts are Python
(`certification.py`, `local_stress.py`); the campaign (`campaign.py`) only decides *which* designs to certify. The Phase 23E report draws the whole map with the files and the data that cross the Python/C boundary.

## I.3 Global gates and their numbers

All limits are in `problem.py`; the allowable is read from **one** definition, `SIGMA_ALLOW = YIELD / SAFETY_FACTOR` = 276 MPa / 1.5 = **184 MPa** (a test scans the sources for a second copy).

| Gate | Quantity | PASS requires |
| --- | --- | --- |
| geometry | family rules (cavity, clear web) | margins ≥ 0 |
| displacement_vertical | section (end-region) displacement magnitude, 3 shell sizes | conservative bound ≤ 2 mm |
| stress_nominal_support_{vertical,lateral} | axial stress of the free field over [D, L − D] fitted by a straight line and extrapolated to the support, combined with the nominal shear as √(σ² + 3τ²) | status `CONVERGED` (or `HOTSPOT_BOUNDED`), conservative bound ≤ S |
| modal | tracked lowest mode or cluster | identity established, lower bound ≥ 400 Hz |
| buckling_{vertical,lateral} | tracked critical mode or cluster, 4 levels, the more conservative of the tracked and the identity-free lowest-factor series | identity established, lower bound ≥ 1.5 |
| t10 | beam / shell / T10 comparison of one revision | box: required; open sections: selective (final candidate, or `solid="always"`) |

*What these gates are not.* The stress gate is **not** the von Mises peak: it is a nominal stress, extrapolated from a converged reference region to the support, combined with the nominal shear;
the raw von Mises peak (singular at a rigid support) is reported with its convergence status and `certified: false` and never enters a verdict. The buckling gate is the **linear eigenvalue factor of the perfect
geometry**, with no imperfection and no knock-down; it is not a collapse strength.

*Bands (global gates, constant refinement ratio two).* `conservative()`: band = max(2·|last change|, GCI, 1.25·|d|·R/(1 − R) when the last two increments of one sign have ratio R > 2/3); no bound when R ≥ 0.8 (increments that hardly decay), when the band
exceeds 25 % of the value, or when a solve did not converge to its tolerance, the sequence diverges or fewer than three levels are correlated. `verdict_for`: PASS if the conservative end meets the limit, FAIL if even the
optimistic end violates it, else UNVERIFIED.

*The FAIL branch of a series that is not converged* (`stress_gate`, tested). `SINGULARITY_SUSPECTED` and an unbounded `HOTSPOT_SENSITIVE` can establish a violation when the optimistic end of the band is above the limit:
increments of one sign that do not decay make every later level at least as high, so the finest value minus the band is a lower bound, and the band of an oscillating maximum covers the oscillation. An `UNVERIFIED`
stress status is never FAIL: its numbers may be an artifact (a straight-line fit that does not describe the field, too few elements, an alternating series that has not settled). Before Phase 23E this last case was FAIL
and untested; it was an unsound inference and was corrected before the audit.

## I.4 Local stress policy (Phase 23E)

**P1.** Local stress is certified by **linearization through the wall thickness** (stress classification lines, SCL): the decomposition of ASME VIII-2 Part 5, Annex 5-A into membrane, bending and peak. The ASME
*allowable values* are not used. **P2.** Conservative limits with S the allowable above: the von Mises equivalent of the *membrane* stress ≤ S and of *membrane + bending*, the larger of the two faces, ≤ S. No factor 1.5 on
bending, no primary / secondary distinction: everything is treated as primary. **P3.** The peak (total − linearized) is computed and reported, status `NOT_ASSESSED`; fatigue is out of scope; the peak never enters a
verdict. **P4.** Every certificate declares its idealizations (I.6). **P5.** Local verification is of the nominal design only; the robust stage stays global. **P6.** The audit of historical certificates may downgrade them;
rules are not adapted to results. (Phase 23G: the final audit under this policy leaves all four audited designs `GLOBAL_PASS_LOCAL_UNVERIFIED` with no admitted SCL, no PASS and no FAIL; see [the Phase 23G report](PHASE23G_LOCAL_VERIFICATION_CLOSURE_REPORT.md) and the [handoff](PHASE23G_HANDOFF.md).)

*Linearization* (`src/structural/scl.c`, API `structural.stress.scl`). The SCL is a straight segment across the wall, from the outer to the inner face, perpendicular to the mid-plane; its frame is built from the geometry
(n along the thickness, t1 the axial direction, t2 = n × t1). The stress of a T10 element is affine, so the integrals are computed **exactly element by element**: the segment is clipped against every tetrahedron, the
breakpoints merged, each sub-interval assigned to a single element (a face shared by two elements never counts twice; the element on the side away from the discontinuity owns a line lying on a face), and integrated with the
two-point Gauss rule. *Membrane* = mean of the six components. *Bending* = the linear part with the same moment, for the **in-plane components only** (t1t1, t2t2, t1t2): the through-thickness components (nn, t2n, nt1) have no
moment resultant in shell theory and are membrane-only; the six-component variant is reported as a diagnostic and never decides. The equivalent stresses are von Mises. A Simpson option with an explicit number of intervals exists
for convergence studies only. Validation against closed forms on real T10 solves is in the Phase 23E report (`make test-scl-validation`).

*Positions* (`local_stress.py`, fixed before the solves, from the geometry and the zone, identical at every mesh level):

* **Grid.** Every wall segment of the section (box 4, I-beam 5, channel 3) gets 9 equispaced stations along its clear width, the end stations at `1 · t` from the plane of the inner face of the adjacent wall or from the free
  edge, on the side of the wall: never inside the t × t corner square and never on the face of the adjacent wall (a line that ends at a re-entrant corner converges slowly). Axial stations: support at 1 t and 3 t from the
  end of the rigid sleeve (nothing inside the sleeve); load at 1 t before the pad and in the middle of the pad. The grid is the product of the two (72 / 90 / 54 SCLs per zone and load case).
* **Hotspots.** For every refinement level the position of the maximum von Mises in the admitted window is projected on a wall (not closer than 1 t to the discontinuity, not on the free end) and the union of these positions adds SCLs,
  evaluated on **every** level.
* **Cut.** SCLs closer than `d_cut = max(3 t_max, coarsest requested local size)` to the artificial boundary of the submodel are not admitted. The span (30 mm of 250) is chosen so that no grid station is (rounded up to 10 mm).
  After the solves, if an admitted SCL has a piece in a tetrahedron that owns a node of the cut at any level, the span is **doubled once** and the zone re-run; if it persists the zone is `UNVERIFIED` (`SCL_IN_CUT_ZONE`).
  The span is never enlarged because the governing SCL is excluded (that rule would depend on the result).
* **Zones.** Support zone: parent shell (2.5 mm) with the 10 mm remote pad and 10 mm rigid sleeve fixture, local T10 span from the clamp, four graded thin-wall meshes of 2, 3, 4 and 6 layers across every wall (below). Load introduction: the same
  at the tip. Both load cases (vertical, lateral).

*Local mesh, quality, local resolution and bounds (Phase 23G; policy `phase23g-local-scl-v3`).* The positions, the limits P1–P6 and the transfer gate did not change. What changed is the mesh, the quality gate on it, the nodal-force variant of the traction components on conforming planes and the discretization bound; the margin rule and every rule that read raw increments are gone.

* **Mesh procedure** ([FEM meshing](FEM_MESHING.md), mesher version 5). The local span is meshed by the thin-wall sweep: a tensor grid over the rectilinear section with `layers` equal layers across every wall (`delta = t / layers`) and, along the axis, the stations of the planes of the sleeve and of the pad. The tetrahedra are the six orthoscheme tetrahedra of a box cell (prism → three, always the diagonal that puts the right angle at the middle index; every dihedral angle ≤ 90°); their smallest scaled Jacobian is a function of the three sides of the cell only (1 for the thickness, `a` and `b`: ≥ 0.21 when `a`, `b` ∈ [0.75, 1.5], ≈ 0.05 at 1 : 1.5 : 5). So: (i) **along the walls** the cells are uniform, `k · layers` of them with `k = ceil(length / (1.5 t))` fixed by the geometry; (ii) **along the axis**, inside the *near zones* (the free side of every plane of a sleeve or a pad over `thin_flat_axial` thicknesses of the thickest wall, set per zone to reach the far end of the admitted window plus the radius `2 t` of the neighbourhoods; the sleeve side over 2 thicknesses; half a thickness more on each side), every segment between two forced stations is cut into `k · layers` equal cells, `k` the smallest integer that keeps the tetrahedra above the construction target 0.21 against every cell of the section; (iii) the forced stations are the planes themselves, the planes `k t_i` (k = 1, 3) of the classification lines of every distinct wall thickness on the free side (thinnest wall first; a plane that would need a cell below the quality window is not provided and the lines of that wall are then not on a mesh plane), and the ends of the union of the near zones; (iv) outside the near zones the size grows by 1.2 per cell up to 4 layer thicknesses (the far field: aspect limited by that cap). The ladder is `layers` = 2, 3, 4, 6, the cells of the near zones and along the walls are **exactly similar** across the levels (their sizes are proportional to `1 / layers`: the nominal size `t / layers` and the measured local size of a line are the same coordinate up to rounding, which the bound relies on), and the meshes are deterministic. Cost (tetrahedra at 6 layers): Box 182 g 1.31 M / 1.48 M (support / load), Box 139 g 1.18 M / 1.52 M, I-beams 0.70–0.85 M. The solver iteration cap is 100,000 (the validated maximum).
* **Quality gate** (Phase 23G, thresholds fixed before any result). Scaled Jacobian (smallest of the four corners, |det| / product of the three edge lengths, `lab_fem_mesh_quality`): **≥ 0.2 for every tetrahedron that comes within `2 t_max` of any stress classification line** (the lines of the grid and the hotspot lines of every level, exact distance between the segment and the tetrahedron, `structural.mesh.quality`), **≥ 0.02 for every tetrahedron**. A level below a threshold makes the zone `UNVERIFIED` (`MESH_QUALITY_BELOW_THRESHOLD`); the thresholds are not relaxed (in 23F the documented limit 0.015 was not met by the audit meshes, 0.0118, and the document was relaxed afterwards: that is what this gate replaces).
* **Local resolution.** `lab_structural_scl` returns the *local size* of a line: the longest corner edge among the tetrahedra the line crosses and those with a corner node within one wall thickness of it. The series of a line carries, per level, the nominal resolution `t / layers` and the measured local size. A line whose finest-level local size is larger than twice the wall is `UNVERIFIED` (`RESOLUTION_ABOVE_TWICE_THE_WALL`), whatever the series says.
* **Memory.** The local solves have no node limit; the memory of every solve is estimated from its exact sparsity pattern and refused above the budget (half of the available memory; FEM meshing document). The record of every level reports the estimate, the budget, the peak resident set and the time.
* **Section equilibrium** (evidence, never a gate). For the complete sections of the local model (the sleeve or pad plane and one, two and three wall thicknesses away; the nodal variant only on those that are mesh planes) the record reports the stress integral (`structural.stress.section`) and the nodal-force traction (`structural.stress.plane`) against the known loads: transverse force, axial force relative to the force of the bending couple, moment; the nodal sums against the sum of (reaction + force) beyond the plane (the identity, at round-off whatever the tolerance of the solver); and the exact three-part split of the deviation — `transfer_error` (known load against what the cut transmits), `solver_residual` (what the cut transmits against the nodal traction) and `integration_deficit` (the stress integral against the nodal traction: the part that the integral misses at a rigid edge). `section_convergence` is the change of the resultants between successive levels.

*Traction components from nodal forces* (`src/structural/plane.c`, `structural.submodel.scl.series` field `nodal`). For a line that lies on a **conforming mesh plane** (a plane `x · t1 = c` that no element straddles) at **every level** the traction components of the section, `sigma_t1t1`, `sigma_t1t2` and `sigma_t1n`, are also computed from the nodal forces of the elements on the free side (`t1`, away from the discontinuity): the internal force of a T10 element `f_e,i = ∫ B_iᵀ σ dV` (four-point rule, exact for the affine stress), summed at the nodes of the plane. By virtual work `f_i = − ∫ N_i (σ t1) dS` plus the equilibrium defect of the element, so the sums weighted by a tent `ψ(s)` of half-width `w = 0.5 t` along the wall and by `ψ ξ` (ξ across the thickness from the mid-surface) are the weak moments of the traction; `σ t1 = m + b (2 ξ / t)` in the strip is obtained from the exact 2 × 2 system of the integrals of the interpolated virtual fields over the faces of the plane (a degree-4 rule), so that uniform tension, bending and shear that are affine on the plane are reproduced exactly (patch test 1e-11). Membrane = `m`, bending amplitude = `b` (the linear part with the same moment; the through-thickness shear is membrane-only); the components that are not tractions on the plane (`t2t2`, `nn`, `t2n`) come from the stress integration; the equivalent stresses are von Mises as before. The **verdict uses both variants**: a line has four series (membrane + bending and membrane, each by stress integration and by nodal forces), each goes through the gate below, the line passes only if all pass and its conservative value is the largest. Lines that are not on a conforming plane at every level (the hotspot lines, the lines on the loaded surface at the middle of the pad, the lines of a wall whose plane would need a cell below the quality window) use the stress integration only, and the record says so (`nodal_plane.conforming`). The equilibrium of the whole plane is exact by construction (identity at round-off); what is local is the distribution along the width, which converges like the energy (Babuška–Miller extraction) and is not pointwise.

*Discretization bound* (`tools/autodesign/richardson.py`; the global gates, whose ladders have the constant ratio two, keep `certification.conservative`). The levels `k` (coarse → fine) have the sizes `h_k` and the values `f_k`. For a triplet the signed observed order `p` solves `(f_f − f_m)/(f_m − f_c) = (h_f^p − h_m^p)/(h_m^p − h_c^p)` (Celik et al. 2008, the sign kept: growing increments give `p ≤ 0`), and the Grid Convergence Index of its finest level is `GCI = F_s |f_f − f_m| / (r^p_used − 1)`, `r = h_m/h_f`, `F_s = 1.25`, `p_used = min(p_obs, 2)`. **That literal band is not sufficient**: it is exact for a pure power law and under-estimates the error as soon as a higher-order term is comparable. `f = f0 + h^0.3 + h^1.3` on the ladder 2, 3, 4, 6 has `p_obs` = 1.05 and 0.98 (coherent under any tolerance) and a literal band of 0.667 against a true error of 0.959: over a range of `h` of 3 the series cannot be told from `h^1`; the synthetic suite found 296 violations of the literal rule. The observed order of three or four values cannot certify the order of the tail, so **it is used only to admit a series, and the band is computed at the order floor `p = 0.3`** (below which a series is declared non-asymptotic): `band = F_s |d2| / (r^0.3 − 1)` for the larger of the two triplets. For `e = C h^p (1 + a h)`, `a` of the sign of `C` and `p ≥ 0.3`, `e_m/e_f ≥ r^0.3`, so `|d2|/(r^0.3 − 1) ≥ |e_f|` even without `F_s`: the same-sign higher-order term that defeats the literal rule is covered, and the band is never smaller than the literal one (`band_literal` is recorded). A series is **admitted** only if, at the nominal values and at the 2⁴ corners of the relative noise cube `±η |f|` (`η = 3·10⁻⁴`), in each of the two coordinates (the nominal `t/layers` and the measured local size; the band is the larger, a measured size that is not strictly decreasing gives no bound and is not replaced by the nominal one): (1) there are at least four levels (the last four are used; three levels have no coherence check); (2) the three increments have the same sign and none vanishes — a sign change proves a scatter of at least `|d|/2` and the data give no upper bound on it, so an **oscillating series gets no band and no extrapolation: UNVERIFIED**; (3) `0.3 ≤ p_A, p_B ≤ 3` for the triplets (1-2-3) and (2-3-4); (4) `p_B ≤ p_A + 0.5` (a fine triplet that is faster than the coarse one is the signature of a hump). The band must not exceed 25 % of the value (as the global gates). *Premises, written into every bound*: `f_k = f0 + C h_k^p (1 + O(h))`, `p ≥ 0.3`, increments of one sign, relative noise at most `η`, no scatter from non-nested meshes (such scatter shows as a sign change). `η` is the one premise about the data that the solver can be measured against: the solver noise of the line values (tolerance 1e-8 against 1e-11 on the same mesh, development I-beam, 90 lines) is 1·10⁻⁷ (median) and 8·10⁻⁷ (maximum) for lines above 10 MPa (2·10⁻⁴ for lines of 0.05 MPa, 3·10⁻⁴ of S, which no verdict depends on); the synthetic gate tests noise up to 1·10⁻⁴; the assumed value is 3·10⁻⁴. The departure of a series from a smooth three-parameter law (the power law through the levels 4, 6, 8 against the value at 5 layers; noise and model misfit together) is 1.2·10⁻⁴ (median), 4.3·10⁻⁴ (90th percentile), 6.9·10⁻⁴ (maximum) on the same lines and levels 2, 3, 4, 5, 6, 8: a series that departs by more than `η` shows incoherent or out-of-range orders and gets no bound, which is the intended reading. (A first draft assumed 5·10⁻⁴; with it no pure power law of any order and amplitude is admitted on the ladder 2, 3, 4, 6, i.e. the machine would have been vacuous whatever the data; 3·10⁻⁴ is the largest value that keeps zero violations in every family of the suite, including noise of 1·10⁻² and orders below the floor, and admits some.) A line is PASS if the conservative end `fine + band` ≤ S and the lab's classification is `CONVERGED` or `HOTSPOT_SENSITIVE` (label `HOTSPOT_BOUNDED`; a series the lab did not classify, the nodal one, passes on the bound alone), FAIL if the optimistic end `fine − band` exceeds S (unless the classification is `UNVERIFIED`), otherwise UNVERIFIED with the reason (`OSCILLATORY`, `ORDER_OUT_OF_RANGE`, `ORDERS_INCOHERENT`, `BAND_TOO_WIDE`, `TOO_FEW_LEVELS`, `SIZES_INVALID`, `SERIES_NOT_USABLE`, `RESOLUTION_ABOVE_TWICE_THE_WALL`, `LOCAL_SIZE_MISSING`, `BOUND_ABOVE_LIMIT`). **There is no margin rule**: the 23E rule (`max f + 2 max |Δf| ≤ 0.5 S`) was derived for a ratio of increments below 0.8 and had no sound base for the oscillating and non-asymptotic series it was meant to waive; a re-derivation on a monotone, admitted series is just the normal bound, so the rule was removed and with it `GOVERNING_SCL_BY_MARGIN_ONLY`. Synthetic validation (gate A2, `tests/test_richardson_bounds.py`): 24,132 deterministic series, zero bounds whose band misses the true limit, zero divergent series with a bound; the utility (fraction of the convergent grid that gets a bound) is reported by ladder, order and higher-order term.

*Verdict.* Per SCL the series over the refinement levels go through the lab's convergence classification (tolerance 0.03 as the global gates, with the signed observed order for unequal ratios) and the gate above. An SCL is PASS if all its series are, FAIL if any is, otherwise UNVERIFIED. **Zone**: FAIL if any admitted SCL is FAIL; otherwise PASS only if the transfer gate passes (the interface force and moment of the finest level within 5 % of the global section, measured, not stale), no SCL fell in the cut, every level meets the quality thresholds and every admitted SCL is PASS; otherwise UNVERIFIED with the reason (the counts of the reasons of the open series are listed). The record of a zone lists every SCL with its series, status, conservative bound, discarded SCLs with the reason, the peaks (`NOT_ASSESSED`), the governing SCL (the largest conservative bound or, for a line without a bound, its largest finest-level value, with `bounded` saying which) and its margin S / bound, the quality of every level, the equilibrium of the sections, and the policy hash (`local_stress.policy_hash()`, a digest of every constant above).

## I.5 What a design state claims, in one line each

`COMPLETE_PASS`: on the nominal design, the global response meets displacement, nominal support stress, frequency and linear buckling with conservative discretization bounds, and the stress of the support and
load-introduction zones, linearized through the wall, converges and meets S, under the idealizations below. `GLOBAL_PASS_LOCAL_UNVERIFIED`: the first half of that sentence only. Neither is a safety certificate.

## I.6 Idealizations declared by every certificate, and what is not covered

The certificate carries `idealizations` (`local_stress.POLICY["idealizations"]`) and `certification_scope`:

* the support is a **rigid clamp** (a sleeve of infinite stiffness): it is a singular boundary, values at its edge depend on this idealization and overestimate the edge moment; the load is introduced by a rigid-body pad;
* section corners are **sharp** (zero radius) and no fillet can be modelled;
* buckling is the **linear eigenvalue of the perfect geometry**, no imperfection, no knock-down, no post-buckling;
* **no plastic-collapse check**, no J2 on the submodels; **fatigue not assessed**;
* the local mesh has 2 to 6 layers across every wall (near the classification lines isotropic cells of about one layer thickness, scaled Jacobian ≥ 0.2): the linearization is exact for the affine element field; the peak (the non-linear part of the through-thickness stress) is reported and is `PEAK_NOT_RESOLVED` (it would need the notch geometry, which the sharp corners do not have);
* local verification is of the **nominal design**; the robustness stage is global.

Not covered: nonlinear (including nonlinear-buckling) certification, imperfect or non-rectangular geometry, hardware contact and bolts, flexible supports, thermal stress, welds, fabrication processes, any physical validation, any
code compliance claim. A `STEP_TOO_SMALL` end of a nonlinear run is not a capacity estimate.

# Part II. Evidence classes, dominance, censoring, budget, robustness (Phase 21)

## 1. What was wrong in Phase 20

The full driver compared families by mass alone and against an **unverified** leader: `leader_reference()` took the lightest *screening-feasible* mass of any family already searched
(the beam for the box), and `stage_search` / `stage_verify` skipped a family whose lightest design was more than 15 % / 12 % heavier. Reproduced on the baseline commit with a
deterministic case (`tests/repro_phase20_dominance.py`, which executes the baseline `campaign.py` from git): a box leader of 139 g known only from the beam (nothing certified) makes the driver declare the I-beam (225 g, **0.89 mm**
against the box's 1.145 mm) "dominated" and skip its refinement. Three defects in one rule: the second objective (deflection) was ignored, the leader had no certificate, and
the verdict was written as a finding about the family although it was a decision about cost. Two related ones: `moo.dominates` knew only the scalar violation `cv`, and
`certification.overall` let a `TIMEOUT` of a later gate hide an already established physical `FAIL`.

## 2. Evidence classes

| Class | Meaning | In a front |
| --- | --- | --- |
| `GLOBAL_PASS` | every required gate of `certification.certify` passed (explicit shell, nominal stress, tracked modal, tracked buckling, T10 where the family requires it or the candidate is final) | certified and exploratory |
| `SCREENED` | feasible at the screening level (beam F1 for the box, shell F2 for I and channel, F3 after promotion); evidence missing or not trustworthy. `attempted` + `reason` record a certification that ended `UNVERIFIED` or censored (`BUCKLING_UNVERIFIED`, `BUCKLING_BUDGET_EXCEEDED`, `CLUSTER_TRUNCATED`, `TIMEOUT`…) | exploratory only |
| `INFEASIBLE` | an **established** violation: a certain gate `FAIL` (the optimistic end of its discretisation band still violates the limit), a geometry rule, or a screening violation beyond the calibrated band (`F2_<quantity>`; for the beam a margin below the beam band) | none (ordered by `cv`) |
| `TIMEOUT`, `SOLVER_FAILED`, `MODEL_INVALID` | **censored** evidence about a candidate that has no usable estimate: an execution outcome, not a statement about the design | none; counted per family |

`UNVERIFIED` is a *state of the evidence*, not a verdict: it is never treated as feasible, never as infeasible. A certification attempt that does not conclude (`UNVERIFIED`,
`TIMEOUT`, `SOLVER_FAILED`, `MODEL_INVALID`) leaves the candidate in its class (a hypothesis stays a hypothesis) and records the attempt: the attempt neither rewards nor penalises it.
A violation **inside** the screening band stays `SCREENED` (`violation_within_band`): the screening model is not entitled to reject it.

### Precedence inside one certification (`certification.overall`)

`FAIL` (certain) → execution outcome (`TIMEOUT`, `SOLVER_FAILED`, `MODEL_INVALID`) → `UNVERIFIED` → `GLOBAL_PASS`. A gate is `FAIL` only when even the optimistic end of its band violates the
limit, so a later `TIMEOUT` cannot undo it. The record keeps `open_gates` (every non-passing gate with its status), not only the first reason. A budget refusal is `UNVERIFIED`
(`BUDGET_EXCEEDED_PREDICTED`), not an execution failure.

## 3. Dominance

NSGA-II (`moo.py`) is unchanged: during the search everything is a screening value and Deb's constrained domination on the violation is exactly right. **The classes are the language of
the archive, the fronts, the family decisions and the report**, never of the search operators.

`ranking.dominates(a, b)`, objectives (CAD mass, vertical deflection), both minimised:

1. a censored candidate neither dominates nor is dominated;
2. `INFEASIBLE` never dominates a feasible class; any feasible class dominates `INFEASIBLE`; two `INFEASIBLE` are ordered by `cv`;
3. `SCREENED` never dominates `GLOBAL_PASS`, whatever its mass: missing evidence is not an advantage;
4. among feasible classes the comparison is on **intervals**: `a` dominates `b` when `mass_a ≤ mass_b` and the *conservative* deflection of `a` ≤ the *optimistic* deflection of `b`, with a
   strict inequality somewhere. The interval of a screened candidate is its screening deflection moved by the calibrated band of the screening model (F2: the conformal bands; box:
   the beam band, 5 %, deliberately wider than the 1–2 % measured in Phase 19); that of a certified candidate is its certified bounds. Interval domination is a strict partial order
   (irreflexive, asymmetric, transitive); comparing best estimates of different models would not be, and the test `test_dominance_is_a_strict_partial_order` checks all three properties
   on a random population of every class.

Tests A–G of the task (`tests/test_autodesign_campaign.py`): certified vs lighter unverified; feasible vs physically infeasible; unverified vs solver failure; timeout vs infeasible; two
feasible candidates; violations of different severity; missing evidence.

### Two fronts

* **Certified front** — only `GLOBAL_PASS` candidates; the result.
* **Exploratory front** — `GLOBAL_PASS` + `SCREENED` non-dominated candidates; a **hypothesis**, labelled as such in the report, never quoted as an outcome. A certified candidate is
  never displaced by an unverified one; an unverified one is removed only by a candidate that dominates its *optimistic* point.

Both are computed from `archive.json`, whose records carry the identity, class, level, reason, stage history and the screening decision.

## 4. Family cost skip (replaces the Phase 20 12 % / 15 % rules)

A family may be left unverified for cost only if a **certified** candidate (of another family) dominates the family's **optimistic ideal point**: its lowest mass and its lowest
(band-corrected) deflection taken independently. With the box at 139 g / 1.145 mm and the I-beam at 225 g / 0.89 mm the skip essentially never fires, which is correct: they are not
dominated in (mass, deflection). The decision is recorded as `COST_SKIP` with the round-0 evidence and a note that it is a decision about cost, not a finding about the family; without a
certified leader there is no skip (`NO_CERTIFIED_LEADER`). `family_floor` (default 1) verification rounds run for every family before the rule may apply; `--dominance off` disables it.
Families verify **concurrently** on a shared certification pool (`cert_workers`, with the GPU slots as the only other bound).

**Completion round.** The first round stops at a winner: the winner is the lightest candidate that was *proved*, not the lightest that exists (the buckling ordering of the round may have postponed a light
design whose coarse factor was low). After the first verified candidate, `completion_rounds` (default 1 in the full campaign, 0 in the bounded profile) further rounds are limited to the untested F3-feasible
designs **lighter than the winner**, ignoring the buckling ordering, and subject to the same cost-skip rule. The robust stage found exactly this case in the bounded campaign (184.0 g against the nominal winner 186.3 g).

**Unsupported band.** A candidate outside the calibrated range of the screening model has no supported error band: its deflection interval is the unbounded sentinel `[0, 10⁹]`. It neither dominates nor is
dominated by a certified candidate and never contributes to the optimistic ideal point of a family (no skip is justified by a band that was extrapolated). The ideal point also reflects only what the search
found: it is an optimistic point *of the visited designs*, which the report states.

## 5. Censoring: what a timeout means

A timeout is *censored* evidence: the study did not finish, which says nothing about the design.

* It is recorded as `TIMEOUT` with the **budget it was censored at**; the study cache returns it for the same or a smaller budget and runs the study again only for a larger one.
* It never enters the search population, a constraint violation, `discrepancy.calibrate` or the learned `evidence_factor`. The factor (`certified displacement bound / F3 displacement`,
  used to re-plan the next batch) is learned from the candidates that finished; because slender designs time out more often, the survivors are optimistic — when 25 % or more of the
  candidates of a family are censored the **largest** observed factor replaces the median (`factor_rule` in the round record) and the censored count is reported next to it.
* It is reported separately: per family in `summary.json` (`censored_attempts`), in the archive (`censored`), in the report. Optimiser behaviour does not change with a timeout; there is
  no setting that turns it into a penalty.

## 6. Time budget (`budget.py`)

Per family and study class, `(normal, maximum)` seconds:

| Class | box / I-beam | channel |
| --- | --- | --- |
| static and modal studies (stress, displacement, band, peak, energy, modal) | 600 / 1200 | 600 / 1200 |
| tracked buckling ladder | 900 / 1800 | 900 / 2400 |

A candidate's whole certification is further bounded by the campaign deadline (`--budget`); a study that cannot finish inside what remains is not started (`CAMPAIGN_TIME_BUDGET` →
`TIMEOUT`).

**Cost model** (frozen constants, `COST`): shell DOFs of a level `1.1 · 6 · midline · L / h²` (validated against 184 measured meshes: ratio 0.80–1.07), PCG iterations
`4000 · (10 mm / h)^0.77`, `1.25 · 10⁻⁷` s (CUDA) / `2 · 10⁻⁷` s (CPU) per DOF-iteration, plus the cluster re-solve of the finest level (×1.25). It states a central value and a range
`[0.2, 2.0] ×`; it is an order-of-magnitude predictor fitted on the measured ladders and it never certifies or rejects a design. Decisions, taken before the study starts:

| Decision | Condition | Grant |
| --- | --- | --- |
| `RUN` | upper estimate ≤ normal | normal |
| `EXTENDED` | upper estimate > normal, lower estimate ≤ maximum | `min(maximum, 1.1 · upper · speed)`; `speed ∈ [1, 3]` is the measured slowness (actual / central) of the **earlier studies of the same candidate** — progress evidence that can only lengthen a grant, so the run/refuse classification depends on frozen constants and the design alone |
| `REFUSED` | lower estimate > maximum | none; the gate is `UNVERIFIED` / `BUDGET_EXCEEDED_PREDICTED`, deterministic |
| `SKIPPED_NOT_CERTIFIABLE` | an earlier ladder of the candidate ended with an unidentifiable cluster (`CLUSTER_TRUNCATED`, `CLUSTER_CORRELATION_UNCERTAIN`, `MODE_CORRELATION_UNCERTAIN`, `MODE_LOST`, `LOAD_ZONE_MODE`) | none: the second ladder is **not run** (gate `UNVERIFIED`, `NOT_RUN_AFTER_UNIDENTIFIED_CLUSTER`). The candidate cannot be certified whatever it says; the only loss is a possible certain `FAIL` of the other load case, which would not change the fate of the candidate |
| `DENIED_EXTENSION` | two candidates of the same **family** ended with an unidentifiable cluster (the pathology is correlated in a region of the design space, not in one candidate) | normal budget, no extension for the rest of the family; a cost decision, recorded |
| exhaustion | the study reaches its grant | `TIMEOUT`, censored, recorded with `mispredicted` when the model said it would fit |

The *cluster-completion extension* is inside the prediction: the allowance for the 8-mode re-solve of the finest level the tracker performs when the cluster window is not closed.
Every decision, the observed time and the outcome are recorded per candidate (`budget.json`, `certs/*.json: budget`).

Per-family GPU time is recorded (`performance.study_seconds_by_family` in `summary.json`) so that a family consumed by truncated clusters is visible afterwards.

**The extreme channel** (lhs7, [diagnosis](PHASE21_AUTODESIGN_CAMPAIGN_HARDENING_REPORT.md#extreme-channel)): the lateral ladder costs 944 s, 89 % of it at the 1.25 mm level (419 s) and in the
cluster re-solve (421 s, which returns the *same single mode* — the block eigensolver converges only the lowest, so more modes cannot close the window). It is a pathological but
correctly handled candidate: the factor is non-monotone (69.94 → 66.78 → 65.51 → 68.78), the cluster is truncated, the chain refuses to name a factor. The production budget grants it
what the model says it may need, it completes inside the grant and is `UNVERIFIED` (`CLUSTER_TRUNCATED`); beyond the maximum it would be `TIMEOUT`. The cluster rule is not weakened.

## 7. Robustness (`robust.py`)

The Monte Carlo has two parts of different kind. **Geometry**: N finite-element evaluations (F2, true mode for open sections) with the dimensions perturbed (σ = 0.10 mm, clipped ±0.25 mm) —
the only independent experiments. **Scale**: E (3 %), density (1 %), load (5 %) scale the linear response *exactly* (deflection ∝ P/E, stress ∝ P, frequency ∝ √(E/ρ)); their draws cost nothing
and are never counted in N. Reported, in order of strength:

1. the number of geometries that meet every limit at nominal E, ρ, P and the one-sided 95 % **Clopper–Pearson lower bound** of that fraction (zero failures in 40 samples gives 0.928; a claim of
   0.99 would need 299 independent samples with no failure — the report says so);
2. the smallest sampled margin of each limit;
3. the **model estimate** of the reliability under the stated scatter, labelled as an estimate.

F2 responses are used as **ratios to the nominal F2 response** multiplying the **certified conservative bounds** of the candidate: the level of the statement is the certified one. Numerical
failures of a sample (solver, timeout, invalid model) are counted apart from physical failures; the lower bounds count them as failures, the upper bounds as passes, and the statement says
which. The status is `ROBUST_DEMONSTRATED` (lower bound ≥ 0.90 and model estimate ≥ 0.99; with N = 40 the first condition needs 40 of 40: 39 of 40 gives 0.887), `ROBUST_NOT_DEMONSTRATED` or `UNVERIFIED`. The word is
defined in `robust.DEFINITION`, copied into the commit record with the statement and the seed: it never means a demonstrated reliability of 0.99. A published candidate is labelled `robust` only when its own
Monte Carlo is `ROBUST_DEMONSTRATED`, otherwise `certified`. Seeds are `seed-family-tag`: the sample is reproducible.

**Robust optimum.** Limits are tightened by the measured spread (`Z₉₉ · CV` of deflection and frequency). The lightest *certified* candidate whose certified bounds meet the tightened limits
is the robust optimum within the certified set; the tightened search and verification run if none does (`robust_search = if_needed`) or always (`always`, the bounded profile, to exercise
the stage). The confirmation Monte Carlo is run on the winner.

## 8. Final commit

Candidates are tried lightest first (robust before nominal). Each must pass `certify(solid="always")` — every study is cached, only the T10 comparison runs — and its T10 gate must be `PASS`.
The commit goes through draft → diff → commit → save on a **copy** of the baseline project (`final/<candidate-id>-<label>.lab`); the baseline directory digest is compared before and after
(`baseline_untouched`); the saved project is **reopened in a new host** and its parameters compared with the design, the saved revision with the committed one, and the audit with the
expected sequence (`verification.consistent`).

## 9. Settings

`Settings` (`campaign.py`) holds every size: the defaults are the full campaign, `Settings.bounded()` the Phase 21 integration profile (same stages, small numbers). CLI: `--profile`,
`--budget`, `--verify-k`, `--dominance`, `--family-floor`, `--budget-scale`, `--bands`, `--gpu-concurrency`, `--stages` (`fixtures` runs the Phase 20 regression candidates through the same path).
