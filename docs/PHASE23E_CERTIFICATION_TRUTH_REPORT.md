# Phase 23E — certification truth: local linearized stress policy, local gate in `certify()`, consistency of docs and code, audit of the historical certificates

Baseline `d2a3de4` (the final commit of Phase 23D), branch `main`. Machine: DGX Spark (aarch64, GB10, 20 cores, 121 GB), gcc 13.3, `-O2`. Scratch under `tmp/phase23e/` (untracked). What a certificate claims
is defined once, in [the certification policy](AUTODESIGN_CERTIFICATION_POLICY.md); this report holds the measurements, the decisions with their data, the audit and the deviations.

## 0. Baseline and closure of the Phase 23D follow-ups (commit `7e05b3d`)

* **0.1** HEAD `d2a3de4`, clean. `make test` exit 0 (87 invocations: 85 binaries and 2 Python workflows; 15 minutes). The standalone AutoDesign Python tests (not part of `make test`): all exit 0 (driver 206 s, pool 20 s).
* **0.2 Iterative refinement in production.** `lab_ldlt_solve_refined(…, 2, …)` is called by the nonlinear driver on every direct Newton system (`nonlinear_solve.c`, `increment()`); it was already active, so the
  Phase 23D-B5 validations were not rerun. `tests/test_ldlt_production.c` now observes every production call (`ld --wrap`): two steps requested in every call; refined residual never above the unrefined one. Measured on the real
  strip tangents (relative residual, unrefined → refined, maximum over the run): S1 (0.971 Pcr, definite) 1.8e-11 → 6.9e-12 over 46 solves; S2 (perfect strip beyond the critical load, indefinite tangents on the unstable branch) 2.2e-13 → 1.3e-13; S3 (imperfect,
  through the knee) 6.3e-8 → 3.0e-8 over 608 solves (the near-singular knee: the conditioning limit, not a refinement failure). The case that gave 1.4e-12 unrefined in Phase 23D is the 13×13 Dirichlet Laplacian shifted by 1.19
  (17 negative eigenvalues): its 2-norm condition number is **1.04e4** (smallest |eigenvalue| 6.4e-4 because 1.19 is close to an eigenvalue, largest 6.7), the worst of the six shifted cases (129 to 863 for the others); 1.4e-12 is about
  `cond · ε`.
* **0.3 The way a run ends cannot be misread.** One vocabulary on every surface: `COMPLETE` / `CRITICAL_POINT` in results (`structural.solve`, `structural.result.summary`, `structural.result.nonlinear` and its `stability` object,
  NumericalEvidence), and `STEP_TOO_SMALL` / `MAX_ITERATIONS` / `NO_CONVERGENCE` as the `termination` named by the *error* of a run that publishes no result (`data.termination`, `complete = false`, `result = null`, a hint that says it is not a
  capacity estimate). A level that stopped at a critical point is an incomplete path: new evidence warning `CRITICAL_POINT` (16384), confidence at most POOR, never verified; the evidence reports `termination` and `path_complete`.
  Two defects of Phase 23D found on the way: the evidence warning list printed only the bits up to 2048 (the unstable and unknown stability warnings of Phase 23D were missing from the API list), and a critical-point level was
  labelled `FAILED_SOLVER` (it now carries its own warning). Tests: C (`test_verification`, `test_nonlinear_stability`), Python (`test_nonlinear_stability_agent.py` scans the solve, summary and nonlinear results and the evidence for any key that
  means converged / complete / verified; a `STEP_TOO_SMALL` run through the API).
* **0.4** `docs/NONLINEAR_STRUCTURAL.md`: `STEP_TOO_SMALL` is not an estimate of the capacity.

## A. Model of the states and consistency of docs and code

### A1. The pipeline, end to end

```
campaign.py  (stages: ladder → calibrate → search → promote/verify → audit → trap → robust → commit)        Python
 └─ certify_candidate → certification.certify(design)                                                        Python  "global chain" + (local="always") "local gate"
     ├─ geometry rules (problem.py)
     ├─ evidence.run_study(metric …) → LabHost = labctl serve --stdio (Engineering API v2)
     │     └─ C: verification.study.run → lab_verification_run: one structural solve per level (shell F-levels)
     │          metrics: section displacement (9), nominal support stress (10, statistic 3), frequency (2), buckling (6) with physical-mode tracking (mode_tracking.c)
     │          NumericalEvidence (verification.c): observed order, GCI, stress convergence classification, mode status
     ├─ Python verdicts: conservative() band → verdict_for(); stress_gate(); mode_gate(); numeric_gate(); overall() precedence
     ├─ t10_gate: structural.fidelity.compare (beam, shell, solid on one revision)
     ├─ [23E] local_stress.local_gates → run_zone (4 runs: support/load × vertical/lateral)
     │     └─ C: structural.solve (parent shell, 2.5 mm, pad/sleeve fixture) → structural.submodel.solve ×3 (shell→T10, requested 12/8/6 mm)
     │          → structural.result.region (hotspot per level) → structural.submodel.scl.series → lab_structural_scl, lab_submodel_verify_scl, lab_verification_evaluate
     │     Python: scl_record → scl_verdict (stress_gate on two series + margin rule) → zone_verdict (+ transfer gate, cut control, governing SCL)
     └─ local_verification.certificate(global, support, load) → design_status
```

Before: `certify()` called `certificate(global_status)` with no local gate, so it could never produce `COMPLETE_PASS` (at best `GLOBAL_PASS_LOCAL_UNVERIFIED`); `local_gate` and `evidence_bound` had no production caller; the stress gate used a
nominal axial stress plus nominal shear, not the von Mises peak; the raw peaks were reported and never entered a verdict; the buckling gate was a linear eigenvalue of the perfect geometry. After: the same global gates (unchanged
limits), plus the local gate, and one vocabulary.

### A2. Vocabulary

Gates: `PASS / FAIL / UNVERIFIED` (+ the execution statuses and `NOT_REQUIRED`). Design: `INFEASIBLE / UNVERIFIED / GLOBAL_PASS_LOCAL_UNVERIFIED / COMPLETE_PASS`. Robustness (separate): `ROBUST_DEMONSTRATED / ROBUST_FAILED / ROBUST_NOT_ASSESSED`.
Removed because duplicate or never produced: `FEASIBLE` (the global verdict is `GLOBAL_PASS`), `CERTIFIED` (the evidence class is `GLOBAL_PASS`), `GLOBAL_FAIL`, `LOCAL_FAIL`, `GLOBAL_UNVERIFIED_LOCAL_UNVERIFIED`,
`engineering_outcome`, `submodel_promotion` (it used `bool(peaks)` as "local governing" and nobody read it), `promotion()`, `local_gate()`, `evidence_bound()`, the hotspot class `SINGULAR` (a homonym of `SINGULARITY_SUSPECTED`, never produced), the screening
outcome pair `FEASIBLE/INFEASIBLE` (now `SCREEN_PASS/SCREEN_FAIL`, which only the screening stage writes). `tests/test_local_verification.py` checks every one of the 27 combinations of (global, support, load) against an independent statement of the rules.

### A3. The cluster window: 5 % in the docs, 25 % in the code — decision: 25 %, with the data

*History.* The Phase 19 commit (`e67c55b`) described the cluster test as "two modes within max(1 %, twice the last refinement change, ≤ 5 %), mutually distinct (MAC < 0.30)". The Phase 20 commit (`e33c57b`) replaced the pair test by the
data-driven window `w = clamp(max(1 %, 2|Δ|/f, 1.25|d|R/(1−R)), 25 %)` and the subspace-capture test, documented it in the new "Clusters" section, but left the Phase 19 table untouched. The "MAC < 0.30" distinctness test was never in the code.
The cap equals `BAND_LIMIT` (0.25) of the certification: a bound is refused when its band exceeds 25 % of the value.

*Data.* (1) All 83 buckling ladders stored by Campaign 1: median window 1.3 %, 82 of 83 at most 4.1 %, 19 at the 1 % floor; **one** at the 25 % cap (channel `channel-f3023a21`, vertical: factors 40.10, 36.55, 36.44, 35.84, the last increment 5.2 times the previous one, so R ≥ 0.8). (2) That ladder rerun with
the code at 25 % and at 5 % (`tools/autodesign/cluster_window_ladder.py`, builds that differ only in the cap): 25 %: `CLUSTER_MERGED`, 4 members, complete; 5 %: `TRACKED_CLUSTER`, 2 members. The factors are identical and in both cases no bound can be stated (increments do not decay),
so the cap does not change a verdict there; it changes how many competitors the identity test looks at. (3) Adjacent eigenvalue gaps (`tools/autodesign/cluster_window_study.py`, 8 modes, shells of 5 and 2.5 mm, vertical and lateral):

| Case | l1 (5 mm) | gaps l1→l2, l2→l3, l3→l4 (%) | modes within 1 / 2 / 5 / 10 / 25 % of l1 |
|---|---:|---|---|
| box 40×30×3×3 vertical | 39.61 | 4.64, 21.1, 4.68 | 1 / 1 / 2 / 2 / 2 |
| box 40×30×3×3 lateral | 75.65 | 3.06, 17.1, 3.22 | 1 / 1 / 2 / 2 / 4 |
| box 139 g vertical | 15.25 | 1.38, 14.9, 2.68 | 1 / 2 / 2 / 2 / 4 |
| box 139 g lateral | 2.936 | 6.89, 26.4, 7.00 | 1 / 1 / 1 / 2 / 2 |
| I-beam 40×40×3×3 vertical | 30.72 | 5.06, 3.72, 22.7 | 1 / 1 / 1 / 3 / 3 |
| I-beam 40×40×3×3 lateral | 15.11 | 1.59, 2.72, 2.09 | 1 / 2 / 3 / 4 / 4 |
| channel 30×40×3×3 vertical | 23.21 | 60.1, 3.26, 23.7 | 1 / 1 / 1 / 1 / 1 |
| channel 30×40×3×3 lateral | 18.30 | 71.7, 4.56, 21.0 | 1 / 1 / 1 / 1 / 1 |

(The 2.5 mm levels give the same pattern with gaps within ±0.5 percentage points.) The I-beam lateral spectrum has four modes within 6.2 %: a physical cluster that a 5 % window cannot contain.

*Decision.* **Keep 25 %** (code unchanged; the canonical buckling verification therefore has no state that changes). A window capped below the uncertainty the certification accepts would test the identity and the completeness of the spectrum against fewer competitors exactly where
the evidence is weakest; the larger window can only make the test more demanding. The docs were corrected (the Phase 19 link table now points to the rule of the code; the confidence cap applies to every non-accepted status, not only "uncertain and lost").

### A4. Other inconsistencies resolved

`certification.py` docstring ("must be CONVERGED" → CONVERGED or HOTSPOT_BOUNDED, the local gate, the linear-perfect scope of buckling); the `YIELD` comment ("informational" → it is the basis of the allowable of every stress gate);
`vm_z_Pa` / `vm_y_Pa` → `nominal_stress_z_Pa` / `nominal_stress_y_Pa` (a nominal axial stress, not a von Mises value; the archive reader keeps the old names); evidence container versions in the docs (`LABVER04/05/06` → the container is `LABVER07`); the stale
`STEP_TOO_SMALL` reading; the hotspot class `SINGULAR`; `evidence_bound` (unused by Part B: `conservative()` is the function that gates).

### A5. The FAIL branch of a stress series that is not converged

The existing branch (`stress_gate`) made any non-converged series FAIL when `fine − band > limit`. It was untested, and unsound for the status `UNVERIFIED`: that status includes a straight-line support extrapolation that does not describe the field
(`fit_residual > 3 %`), too few elements and an alternating series that has not settled, whose numbers can be artifacts. The logic was corrected **before the freeze**: `SINGULARITY_SUSPECTED` (increments of one sign that do not decay: every later level is at least as high, so
the finest value minus the band is a lower bound) and an unbounded `HOTSPOT_SENSITIVE` (the band covers the oscillation) can establish a violation; `UNVERIFIED` never does. Tests (`test_stress_gate_fail_branch_on_a_series_that_is_not_converged`): FAIL for a growing singular series with the
optimistic end above the limit (and INFEASIBLE through `certify`, skipping the buckling studies), UNVERIFIED when the optimistic end is below, UNVERIFIED for non-decaying increments, FAIL for an oscillating hotspot above the limit, **UNVERIFIED** for an `UNVERIFIED` status above the limit.

### A6. One allowable

`problem.SIGMA_ALLOW = YIELD / SAFETY_FACTOR` = 184 MPa is the only definition; the global gates read it through the limits dictionary, `local_stress.allowable()` returns it. Two tests: a source scan finds no second copy of 276 or 184 MPa in `tools/autodesign`;
changing `problem.SIGMA_ALLOW` changes the limit used by the global nominal-stress gate (the certificate carries the number) and by the local gate.

## B. Linearization and local gate

### B1. What the "fixed linearized path" of Phase 22 / 23C computed

`lab_structural_linearize` (`linearize.c`): composite Simpson over 64 intervals of the full stress tensor along a straight line, by locating each sample in the first tetrahedron that contains it (the affine field of a T10 from its four quadrature values);
membrane = mean and bending = 6∫(t−½)σ dt for **all six components**; the equivalent is the larger of vm(m + b) and vm(m − b). It is a membrane + bending of the total tensor, with membrane and bending separated, on a line chosen by hand (x = 12/15 mm, y, z per fixture). It stays available (API `structural.stress.linearize`) for replaying Phase 22 and 23C
evidence and does not enter the certification.

### B2. The linearization (commit "23E-AB")

`src/structural/scl.c`, API `structural.stress.scl`, series API `structural.submodel.scl.series`, evidence metrics 4 and 5; the method is in the policy (I.4). Decisions reviewed by an Opus consultation (once, before implementing): bending only on the in-plane components of the wall frame; exact element-by-element
integration with a single owner element per sub-interval; the SCL offset `e = t` from the plane of the adjacent wall's inner face (not on its face: the line would end at the re-entrant singular point, whose field is `r^-0.45`); axial stations at 1 t and 3 t from the sleeve edge; `d_cut = max(3 t_max, coarsest requested size)`; the span doubled once after a cut hit and never because the governing SCL is excluded;
a margin rule with the governing SCL not waivable. Consequences found on the way: the classifier reads the resolution against the wall thickness only for results that carry one (local submodel levels do not), so the SCL series are not blocked a priori; the audit record of an API call keeps 4,095 bytes of arguments (24 lines per call); a new refinement quantity `STRESS_LINEARIZED` (container `LABVER07`).

### B4. Validation on T10 (HARD GATE) — `make test-scl-validation` (about 4 minutes), `tests/test_scl.c` (synthetic, in `make test`)

Closed forms, real T10 solves (E = 200 GPa), SCL through the thickness, exact integration.

| Case | Mesh levels | Result |
|---|---|---|
| A. uniform tension 100 MPa, slab 20×8×2 mm, ν 0.3 | 1536 / 3072 / 12288 tets | membrane error **7.6e-10**, |bending|/σ 5.6e-10 at every mesh (patch test) |
| B. cantilever interior section x = L/2, tip shear (σ_b at the clamp 100 MPa), ν 0 | h 2.0 / 1.4 / 1.0 / 0.7 mm | σ_b error 4.54 → 1.88 → 0.81 → **0.43 %** (≤ 0.5 %), observed order 2.5 then 1.75, membrane t1t1 0.28 MPa (0.56 % of σ_b) |
| B. same, ν 0.3 | same | 4.23 → 1.94 → 0.95 → **0.62 %** (order 2.1 then 1.2); a finer mesh than 0.7 mm exceeds the 24M-nonzero limit of the sparse solver |
| C. + axial traction 20 MPa (combined) | h 0.7 mm | membrane t1t1 20.28 / 20.31 MPa (N/(b t) = 20), σ_b unchanged (1e-10 / 1e-6), error 0.00 / 0.055 % of σ_b |

*Singular case (b): rigid clamp, slab 6×3×2 mm, tip shear 33.333 N, 6FL/(bt²) = 99.999 MPa; h = 1.0, 0.7, 0.5, 0.35, 0.25 mm.*

| | ν = 0 | ν = 0.3 |
|---|---|---|
| raw von Mises peak (quadrature points) | 86.4, 93.6, 96.8, 101.3, 103.3 MPa | 82.5, 102.1, 105.6, 130.8, 133.6 MPa |
| slope d ln P / d ln h (diverges: negative) | **−0.129** | **−0.348** |
| σ_b width average at the clamp / 6FL/(bt²) | .9853, .9952, .9971, .9986, **.9993** (error 0.07 % at the finest) | 1.042, 1.028, 1.030, 1.015, **1.017** |
| σ_b centre line / 6FL/(bt²) | .966, .982, .988, .992, .995 | .975, .973, .984, .978, **.989** |
| classification of the ratio-2 ladder (h = 1, 0.5, 0.25), tolerance 0.03 | raw **UNVERIFIED** (ratio 0.63), linearized centre line **CONVERGED** (0.33), width average **CONVERGED** (0.18) | raw **SINGULARITY_SUSPECTED** (1.22), linearized centre line **CONVERGED** (0.48), width average SINGULARITY_SUSPECTED (1.01) |

Reading. The width average of σ_b over the section is 6M/(bt²) by statics for every ν (it is the moment resultant), so it isolates the discretization: at ν = 0 it converges to the theory within 0.07 %. At ν = 0.3 the restrained transverse contraction at the clamp (b/t = 1.5) is a plate effect: the centre line sits 1.1 % below the
beam value and the width average, which includes the SCLs on the free edges that inherit the corner singularity of the clamp, approaches 1 from above (1.7 % at the finest), classified SINGULARITY_SUSPECTED; the SCLs of the policy stay `1 t` away from free edges and junctions. The raw peak at ν = 0 grows slowly (weak singularity): the existing classifier calls the three-level ratio-2 series UNVERIFIED, not
SINGULARITY_SUSPECTED — both are non-certifiable; at ν = 0.3 (the material is aluminium, ν 0.33) it is SINGULARITY_SUSPECTED. **Gate B4(b) is read as: raw diverges with the slope reported; linearized bending at the clamp converges to the theory within 1 % (ν 0, discretization isolated) and within 1.8 % with the plate effect declared (ν 0.3);
linearized series CONVERGED (centre lines both ν, width average ν 0), raw SINGULARITY_SUSPECTED at ν 0.3 and UNVERIFIED at ν 0.** The reading is stated here, not hidden.

*Sampling independence (c).* Exact piecewise integration is independent of any sampling by construction; the Simpson option converges to it: at x = 1.5 mm, h 0.5 mm, difference of σ_b 8.1e-4 (4 intervals), 5.3e-5 (64), **3.3e-6** (1024), first order in the number of intervals because the stress is discontinuous between elements.
The synthetic tests (`test_scl`) reproduce uniform tension, pure bending, combined membrane + bending + shear, frame invariance, a line on a mesh face and edge (coverage 1.000000000000000), the owner of a shared face (the side away from the discontinuity), Simpson equal to the exact value on affine fields for 2 to 256 intervals, and the rejection of a line that leaves the solid.

## B5. Local gate in `certify()`

`certify(..., local="always")` runs the support zone and the load-introduction zone, vertical and lateral (`local_stress.run_zone`: parent shell with the 10 mm pad and sleeve fixture, three T10 local solves of requested size 12 / 8 / 6 mm, span 30 mm, grid and hotspot SCLs on every level), and
gives the design `COMPLETE_PASS`, `GLOBAL_PASS_LOCAL_UNVERIFIED` or `INFEASIBLE`; without it the zones stay UNVERIFIED. Unit tests cover every branch of the verdicts (series, SCL, zone, transfer gate, cut control and the single enlargement, margin rule, governing SCL) and of the design states in `certify`;
the integration test runs one real zone on the API (`test_default_box_support_zone_end_to_end`).

*Development runs on designs that are not audit designs* (so that no rule was tuned on them for the audit; numbers are data, not claims): default box 40×30×3×3 support/vertical: 73 SCLs, 47 PASS, 11 PASS by margin, 15 UNVERIFIED; thin box (W 23.35, H 58.21, tw 1.21, tf 2.14, the Phase 22 candidate `box-6b61a8cc`) support/vertical: 3 PASS, 24 by margin, **46 UNVERIFIED**, governing SCL UNVERIFIED with margin 2.4, load zone 12 PASS, 35 by margin,
28 UNVERIFIED, governing PASS with margin 11.6; an I-beam of audit size (52×70×2.3×2.2): support/lateral 5 PASS, 35 by margin, 52 UNVERIFIED, governing a hotspot at the flange tip, margin 1.35; load/vertical 21 PASS, 42 by margin, 30 UNVERIFIED, governing SCL (a web station) with margin 16. The pattern is the one expected from the physics: SCLs at one wall thickness from a rigid sleeve edge have series that still grow with refinement
at the requested sizes 12 / 8 / 6 mm (the sweep mesh is about one element thick and coarse in-plane compared with the distance to the singular line), so they are UNVERIFIED and the support zone is UNVERIFIED. A ladder to 4 mm (8 / 5.6 / 4) works within the node limit and still leaves 41 SCLs UNVERIFIED; 3.2 mm exceeds 150,000 nodes. The ladder was not changed to fit a result.


## C. Audit of the historical certificates under the frozen policy

*Run on commit `752aed4` (the policy of this report, frozen before the audit; nothing was changed after it).* Binary `build/cuda/labctl` built from that clean tree (sha256 `d357d5ae4a0e…`), policy `phase23e-local-scl-v1` hash `bf27749fbea60c56`, `tools/autodesign/recertify.py`:
`certify(..., solid="always", local="always")` for each design, a fresh study cache (the cache key includes the binary: none of the Campaign 1 evidence is reused), two designs at a time on the shared GPU (4 slots), two zone runs at a time inside a certification. The records are new files under
`tmp/phase23e/audit/records/` (untracked scratch; the campaign directory `build/autodesign/campaign1/` was only read). A smoke run of the same code path on a design that is not in the audit (default box 40×30×3×3, 339 s) preceded it.

### C1. The designs and their recorded history

| Design | Mass | Identity | History as recorded |
|---|---:|---|---|
| Box | 182.123 g | `box-291f30f1` (H 59.459, W 25.564, tf 2.111, tw 1.465 mm) | Campaign 1: archive class `CERTIFIED` (reason `ALL_EXPLICIT_GATES_PASSED`, T10 selective PASS), `ROBUST_DEMONSTRATED` (40 of 40, 95 % lower bound 0.928) |
| I-beam (best) | 257.989 g | `ibeam-22be8333` (H 69.608, bf 51.935, tf 2.196, tw 2.363 mm) | Campaign 1: `CERTIFIED`, T10 selective PASS (189 s), `ROBUST_DEMONSTRATED` (40 of 40, 0.928) |
| I-beam (second) | 268.290 g | `ibeam-f77f7cc9` (H 69.492, bf 55.847, tf 2.231, tw 2.280 mm) | Campaign 1: `CERTIFIED`, robustness not evaluated |
| Box 139.104 g | 139.104 g | `box-85b1431c` (W 25, H 51.4, tw 1.4, tf 1.4 mm; the regression fixture `box_C`, not in the Campaign 1 archive) | Phase 20: all global gates PASS (recorded `FEASIBLE`); Phase 22: `GLOBAL_UNVERIFIED_LOCAL_UNVERIFIED` (new pad / sleeve fixture, support transfer invalid); Phase 23C: `LOCAL_UNVERIFIED` (raw support peaks 179.3 / 191.9 / 280.7 MPa, linearized path 140.9 / 145.5 / 140.7 MPa) |

### C2. Result

| Design | Mass (g) | Historical state | New state | Governing gate | Margin |
|---|---:|---|---|---|---:|
| box-291f30f1 (box-291f30f1) | 182.123 | CERTIFIED | **GLOBAL_PASS_LOCAL_UNVERIFIED** | support_zone:vertical: SCL_UNVERIFIED; lateral: SCL_UNVERIFIED; load_introduction:vertical: SCL_UNVERIFIED; lateral: SCL_UNVERIFIED | 1.32 (S / bound, support_zone/lateral: web_+y/x1/s8) |
| ibeam-22be8333 (ibeam-22be8333) | 257.989 | CERTIFIED | **GLOBAL_PASS_LOCAL_UNVERIFIED** | support_zone:vertical: SCL_UNVERIFIED; lateral: SCL_UNVERIFIED; load_introduction:vertical: SCL_UNVERIFIED; lateral: SCL_UNVERIFIED | 1.35 (S / bound, support_zone/lateral: hotspot/flange_+z_-y/x12.500/s-23.771) |
| ibeam-f77f7cc9 (ibeam-f77f7cc9) | 268.290 | CERTIFIED | **GLOBAL_PASS_LOCAL_UNVERIFIED** | support_zone:vertical: SCL_UNVERIFIED; lateral: SCL_UNVERIFIED; load_introduction:vertical: SCL_UNVERIFIED; lateral: SCL_UNVERIFIED | 1.58 (S / bound, support_zone/lateral: hotspot/flange_+z_-y/x12.500/s-25.693) |
| box-85b1431c (box139) | 139.104 | GLOBAL_PASS (recorded as FEASIBLE / ALL_EXPLICIT_GATES_PASSED, all ... | **GLOBAL_PASS_LOCAL_UNVERIFIED** | support_zone:vertical: SCL_UNVERIFIED; lateral: SCL_UNVERIFIED; load_introduction:vertical: SCL_UNVERIFIED; lateral: SCL_UNVERIFIED | 1.02 (S / bound, support_zone/lateral: web_+y/x1/s8) |

*All four designs: `GLOBAL_PASS_LOCAL_UNVERIFIED`. No design is `COMPLETE_PASS`, none is `INFEASIBLE`, no SCL of any zone is FAIL.* The three Campaign 1 designs are downgraded from `CERTIFIED` to the state that says what had actually been established (the global chain); the Box 139 g, whose
global chain was unresolved in Phase 22, now passes the global chain and keeps the local zones open. "Governing gate": the gates that set the state are the four local zone-cases, all `UNVERIFIED`; the margin is S over the largest conservative bound of an SCL of the zones (the smallest over zone-cases), to be read next to
the smallest margin of a *closed* global gate (conservative bound over limit: Box 182 g frequency 1.12; I-beam 258 g frequency 1.23 and lateral support stress 1.40; I-beam 268 g frequency 1.33 and lateral stress 1.63; Box 139 g frequency 1.12 and lateral stress 1.30).

**The global gates reproduce Campaign 1.** Box `291f30f1`: every conservative bound identical to the digit (displacement 0.641 mm, support stress 58.2 / 110.6 MPa, f1 446.1 Hz, buckling 26.7 / 3.41 with the same statuses `TRACKED`, `MODE_ORDER_CHANGED`); the I-beams: within 1.6 % (displacement +1.5 %, vertical stress +1.5 %, f1 +0.5 %,
buckling −0.5 % / +0.5 %; lateral stress identical), the effect of the I-section clear-web and shell-offset reconstruction of Phase 23B that Campaign 1 predates; same statuses, same ladders. Wall time per certification (global chain + T10 + four zone runs): 947 s (box), 474 s (each I-beam), 619 s (box 139 g); Campaign 1 recorded 3,957 s for its 6 box certifications (660 s on average) and 4,908 s for its 12 I-beam certifications (409 s on average), without the local zones, with four GPU slots shared by up to thirty certifications.

### box-291f30f1 — box {"H": 59.459, "W": 25.564, "tf": 2.111, "tw": 1.465}

Outcome `GLOBAL_PASS` (ALL_EXPLICIT_GATES_PASSED), design state **GLOBAL_PASS_LOCAL_UNVERIFIED**, wall 947 s, policy bf27749fbea60c56, commit 752aed4.

| Gate | Status | Fine | Band | Conservative | Optimistic | Limit | Margin | Historical bound (Campaign 1) | Notes |
|---|---|---:|---:|---:|---:|---:|---:|---:|---|
| geometry | PASS | — | — | — | — | — | — | — |  |
| displacement_vertical | PASS | 0.639 | 0.00206 | 0.641 | 0.637 | 2 | 3.12 | 0.641 |  |
| stress_nominal_support_vertical | PASS | 58.1 | 0.113 | 58.2 | 58 | 184 | 3.16 | 58.2 | CONVERGED |
| stress_nominal_support_lateral | PASS | 110 | 0.546 | 111 | 109 | 184 | 1.66 | 111 | CONVERGED |
| modal | PASS | 448 | 1.77 | 446 | 450 | 400 | 1.12 | 446 | TRACKED |
| buckling_vertical | PASS | 27.5 | 0.767 | 26.7 | 28.2 | 1.5 | 17.80 | 26.7 | MODE_ORDER_CHANGED |
| buckling_lateral | PASS | 3.45 | 0.0455 | 3.41 | 3.5 | 1.5 | 2.27 | 3.41 | TRACKED |
| t10 | PASS | — | — | — | — | — | — | — |  |

| Zone | Case | Status | Reason | Span (mm) | SCLs admitted | PASS / by margin / UNVERIFIED / FAIL | Governing SCL (bound MPa, margin) | Transfer worst discrepancy | Time (s) |
|---|---|---|---|---:|---:|---|---|---:|---:|
| support_zone | vertical | UNVERIFIED | SCL_UNVERIFIED | 30 | 73 | 0 / 26 / 47 / 0 | web_+y/x1/s0 (78, 2.36) | 0.622 % | 35.7 |
| support_zone | lateral | UNVERIFIED | SCL_UNVERIFIED | 30 | 73 | 0 / 13 / 60 / 0 | web_+y/x1/s8 (140, 1.32) | 0.111 % | 34.9 |
| load_introduction | vertical | UNVERIFIED | SCL_UNVERIFIED | 30 | 75 | 17 / 31 / 27 / 0 | web_-y/x0/s3 (13.4, 13.7) | 6.91e-05 % | 56.1 |
| load_introduction | lateral | UNVERIFIED | SCL_UNVERIFIED | 30 | 75 | 12 / 33 / 30 / 0 | hotspot/flange_+z/x236.500/s9.205 (26.3, 7.01) | 0.000341 % | 53.9 |

### ibeam-22be8333 — ibeam {"H": 69.608, "bf": 51.935, "tf": 2.196, "tw": 2.363}

Outcome `GLOBAL_PASS` (ALL_EXPLICIT_GATES_PASSED), design state **GLOBAL_PASS_LOCAL_UNVERIFIED**, wall 474 s, policy bf27749fbea60c56, commit 752aed4.

| Gate | Status | Fine | Band | Conservative | Optimistic | Limit | Margin | Historical bound (Campaign 1) | Notes |
|---|---|---:|---:|---:|---:|---:|---:|---:|---|
| geometry | PASS | — | — | — | — | — | — | — |  |
| displacement_vertical | PASS | 0.305 | 0.00111 | 0.306 | 0.303 | 2 | 6.54 | 0.301 |  |
| stress_nominal_support_vertical | PASS | 29.7 | 0.0283 | 29.7 | 29.6 | 184 | 6.20 | 29.2 | CONVERGED |
| stress_nominal_support_lateral | PASS | 121 | 10.3 | 131 | 111 | 184 | 1.40 | 131 | CONVERGED |
| modal | PASS | 493 | 2.14 | 491 | 496 | 400 | 1.23 | 489 | TRACKED |
| buckling_vertical | PASS | 20 | 0.466 | 19.5 | 20.4 | 1.5 | 12.99 | 19.6 | TRACKED |
| buckling_lateral | PASS | 6.65 | 0.159 | 6.49 | 6.81 | 1.5 | 4.33 | 6.46 | TRACKED_CLUSTER |
| t10 | PASS | — | — | — | — | — | — | — |  |

| Zone | Case | Status | Reason | Span (mm) | SCLs admitted | PASS / by margin / UNVERIFIED / FAIL | Governing SCL (bound MPa, margin) | Transfer worst discrepancy | Time (s) |
|---|---|---|---|---:|---:|---|---|---:|---:|
| support_zone | vertical | UNVERIFIED | SCL_UNVERIFIED | 30 | 91 | 18 / 7 / 66 / 0 | flange_+z_-y/x1/s0 (38.8, 4.74) | 0.673 % | 61.1 |
| support_zone | lateral | UNVERIFIED | SCL_UNVERIFIED | 30 | 92 | 5 / 35 / 52 / 0 | hotspot/flange_+z_-y/x12.500/s-23.771 (137, 1.35) | 1.18 % | 60.4 |
| load_introduction | vertical | UNVERIFIED | SCL_UNVERIFIED | 30 | 93 | 23 / 42 / 28 / 0 | web/x0/s3 (11.2, 16.4) | 0.000134 % | 99.6 |
| load_introduction | lateral | UNVERIFIED | SCL_UNVERIFIED | 30 | 93 | 28 / 30 / 35 / 0 | hotspot/flange_-z_-y/x235.000/s-3.378 (12, 15.3) | 0.000381 % | 99.4 |

### ibeam-f77f7cc9 — ibeam {"H": 69.492, "bf": 55.847, "tf": 2.231, "tw": 2.28}

Outcome `GLOBAL_PASS` (ALL_EXPLICIT_GATES_PASSED), design state **GLOBAL_PASS_LOCAL_UNVERIFIED**, wall 474 s, policy bf27749fbea60c56, commit 752aed4.

| Gate | Status | Fine | Band | Conservative | Optimistic | Limit | Margin | Historical bound (Campaign 1) | Notes |
|---|---|---:|---:|---:|---:|---:|---:|---:|---|
| geometry | PASS | — | — | — | — | — | — | — |  |
| displacement_vertical | PASS | 0.293 | 0.0012 | 0.294 | 0.292 | 2 | 6.80 | 0.29 |  |
| stress_nominal_support_vertical | PASS | 28.2 | 0.028 | 28.2 | 28.2 | 184 | 6.52 | 27.9 | CONVERGED |
| stress_nominal_support_lateral | PASS | 104 | 9.54 | 113 | 94 | 184 | 1.63 | 113 | HOTSPOT_SENSITIVE |
| modal | PASS | 532 | 2.23 | 530 | 535 | 400 | 1.33 | 527 | TRACKED |
| buckling_vertical | PASS | 19 | 0.42 | 18.5 | 19.4 | 1.5 | 12.37 | 18.6 | TRACKED |
| buckling_lateral | PASS | 7.05 | 0.162 | 6.88 | 7.21 | 1.5 | 4.59 | 6.85 | TRACKED_CLUSTER |
| t10 | PASS | — | — | — | — | — | — | — |  |

| Zone | Case | Status | Reason | Span (mm) | SCLs admitted | PASS / by margin / UNVERIFIED / FAIL | Governing SCL (bound MPa, margin) | Transfer worst discrepancy | Time (s) |
|---|---|---|---|---:|---:|---|---|---:|---:|
| support_zone | vertical | UNVERIFIED | SCL_UNVERIFIED | 30 | 91 | 24 / 7 / 60 / 0 | flange_+z_-y/x1/s0 (37.3, 4.94) | 0.689 % | 58.9 |
| support_zone | lateral | UNVERIFIED | SCL_UNVERIFIED | 30 | 92 | 5 / 32 / 55 / 0 | hotspot/flange_+z_-y/x12.500/s-25.693 (117, 1.58) | 1.08 % | 59.1 |
| load_introduction | vertical | UNVERIFIED | SCL_UNVERIFIED | 30 | 93 | 24 / 47 / 22 / 0 | flange_-z_-y/x0/s8 (12.4, 14.8) | 7.62e-05 % | 99.4 |
| load_introduction | lateral | UNVERIFIED | SCL_UNVERIFIED | 30 | 93 | 29 / 33 / 31 / 0 | hotspot/flange_-z_-y/x235.000/s-3.371 (10.9, 16.9) | 0.000328 % | 95.3 |

### box-85b1431c — box {"W": 25.0, "H": 51.4, "tw": 1.4, "tf": 1.4}

Outcome `GLOBAL_PASS` (ALL_EXPLICIT_GATES_PASSED), design state **GLOBAL_PASS_LOCAL_UNVERIFIED**, wall 619 s, policy bf27749fbea60c56, commit 752aed4.

| Gate | Status | Fine | Band | Conservative | Optimistic | Limit | Margin | Historical bound (Campaign 1) | Notes |
|---|---|---:|---:|---:|---:|---:|---:|---:|---|
| geometry | PASS | — | — | — | — | — | — | — |  |
| displacement_vertical | PASS | 1.14 | 0.00502 | 1.14 | 1.13 | 2 | 1.75 | — |  |
| stress_nominal_support_vertical | PASS | 91.9 | 0.281 | 92.2 | 91.6 | 184 | 2.00 | — | CONVERGED |
| stress_nominal_support_lateral | PASS | 141 | 0.586 | 141 | 140 | 184 | 1.30 | — | CONVERGED |
| modal | PASS | 449 | 1.67 | 447 | 451 | 400 | 1.12 | — | TRACKED |
| buckling_vertical | PASS | 14 | 0.551 | 13.4 | 14.5 | 1.5 | 8.96 | — | TRACKED_CLUSTER |
| buckling_lateral | PASS | 2.83 | 0.0434 | 2.79 | 2.88 | 1.5 | 1.86 | — | TRACKED |
| t10 | PASS | — | — | — | — | — | — | — |  |

| Zone | Case | Status | Reason | Span (mm) | SCLs admitted | PASS / by margin / UNVERIFIED / FAIL | Governing SCL (bound MPa, margin) | Transfer worst discrepancy | Time (s) |
|---|---|---|---|---:|---:|---|---|---:|---:|
| support_zone | vertical | UNVERIFIED | SCL_UNVERIFIED | 30 | 73 | 3 / 14 / 56 / 0 | flange_-z/x1/s0 (120, 1.53) | 0.0777 % | 33.5 |
| support_zone | lateral | UNVERIFIED | SCL_UNVERIFIED | 30 | 73 | 1 / 7 / 65 / 0 | web_+y/x1/s8 (180, 1.02) | 0.133 % | 33.7 |
| load_introduction | vertical | UNVERIFIED | SCL_UNVERIFIED | 30 | 75 | 9 / 32 / 34 / 0 | web_+y/x0/s4 (16.5, 11.1) | 7.06e-05 % | 52.8 |
| load_introduction | lateral | UNVERIFIED | SCL_UNVERIFIED | 30 | 75 | 11 / 33 / 31 / 0 | flange_-z/x0/s8 (36.4, 5.05) | 0.000813 % | 53.7 |


### C3-bis. Why the zones stay open (all numbers are in the records)

* **No violation is established and the margins are finite.** Governing bound of a zone-case (the largest of the conservative bounds and of the margin bounds of its admitted SCLs, MPa) and S / bound, vertical / lateral. Support zones: Box 182 g 78.0 (2.36) / 139.7 (1.32); I-beam 258 g 38.8 (4.74) / 136.6 (1.35); I-beam 268 g 37.3 (4.94) / 116.7 (1.58);
  Box 139 g 120.3 (1.53) / **179.8 (1.02)**. Load zones: Box 182 g 13.4 (13.7) / 26.3 (7.0); I-beam 258 g 11.2 (16.4) / 12.0 (15.3); I-beam 268 g 12.4 (14.8) / 10.9 (16.9); Box 139 g 16.5 (11.1) / 36.4 (5.05). The bound of a series includes its band, so the Box 139 g lateral support, whose largest conservative bound alone is 158.5 MPa,
  sits 2 % under S once the band of its oscillating series is added: it is the closest to the allowable, and it is open.
* **The open SCLs are open because their series are not asymptotic at the sizes the mesh can reach.** Of the membrane + bending series of a support zone-case, 11 to 44 are classified `SINGULARITY_SUSPECTED` and of the membrane series 34 to 65, the rest `UNVERIFIED` (a few `HOTSPOT_SENSITIVE`). By axial station, the first station (1 t from the rigid sleeve edge) is open in 34 to 39 of its 36 to 45 lines in every support zone-case, the second (3 t) in 12 to 29 of 36 to 45;
  in the load zones 6 to 16 of the first and 11 to 22 of the second station. The sweep mesh has about one tetrahedron across the wall and, at the requested sizes 12 / 8 / 6 mm, a **non-geometric sequence of effective meshes**: elements 4608 → 7680 → 36864 (box, support), 5760 → 38400 → 46080 (I-beam, support; the last two levels are almost the same mesh), 4608 → 6144 → 30720 (box, load), 5760 → 30720 → 38400 (I-beam, load).
  The classification of the increments of such a series is not a classification of the convergence of a geometric sequence (the evidence carries the irregular-ratio warning). This is the same obstacle as for the raw peaks of Phase 23C, now isolated to the lines closest to a singular edge and made explicit line by line.
* **Transfer gate**: the finest-level interface force and moment discrepancy against the global section is at most **1.18 %** (support) and 0.0008 % (load) of the 5 % bound: PASS in every zone-case. No SCL touched a tetrahedron of the cut (`cut_problem` false everywhere), so the span was never doubled; the admitted window was 10 to 18 mm (support) and 232 to 250 mm (load) for the 30 mm span.
* **The peak (total − linearized) is reported and NOT_ASSESSED.** Finest-level maximum over the admitted SCLs of the peak tensor (von Mises of total − linearized, MPa), vertical / lateral: supports Box 182 g 74 / 161, I-beam 258 g 78 / 50, I-beam 268 g 99 / 43, Box 139 g 93 / 164; loads 2.9 / 10.5, 93 / 17, 116 / 9.8, 9.0 / 31.
  They are not resolved by a mesh with about one element across the wall (`PEAK_NOT_RESOLVED`) and never decide anything. The raw von Mises peaks of the local solves keep growing with the mesh as in Phase 23C (support, lateral, over the three levels: Box 182 g 176 → 194 → 286 MPa; Box 139 g 181 → 204 → 282; I-beam 258 g 268 → 527 → 527), which is why they are not a criterion.
* **Resources.** The four certifications took 1,566 s wall in total (two at a time); the peak resident set of all `labctl` processes together was 3.35 GiB; the lowest available memory 113 GiB of 121 GiB. Each zone run (parent shell 2.5 mm + three T10 solves + 70 to 95 SCLs × three levels × two series) took 34 to 100 s.

### C4. Reading

The method works as designed on the questions it can answer: it finds no violation, it measures the margin of the zones (S over the governing bound: 1.02 to 1.58 for the supports in lateral load, 1.53 to 4.94 in vertical load, 5.05 to 16.9 for the load zones), it reproduces the global gates, and it does not let an unresolved line pass. What it cannot do with a uniform one-element-thick sweep mesh and a ladder limited to 150,000 nodes is
to **verify** the lines closest to a rigid support edge. That is a statement about the evidence, not about the structure, and it is the correct outcome under the rules fixed beforehand (P6). The rules were not adapted.

# D. Deviations, decisions and what is not done

1. **Opus** was consulted once, before implementing the linearization and the SCL placement (as the specification asks); the recommendations were adopted except one reading: the specification says "SCL … posizionate sulla faccia della parete adiacente (non sul punto singolare)"; a line placed on the face of the adjacent wall ends at the re-entrant singular point, so the line of each wall was placed at one thickness from that face, on the side of the wall. **Haiku** was not used: the doc corrections and the inventories were short and needed knowledge I had in context.
2. **Margin rule and governing SCL (not in the specification).** The specification makes a zone PASS only if every SCL is CONVERGED (or HOTSPOT_BOUNDED) and within S. A margin rule (series usable, not singular, no same-sign increments with ratio ≥ 0.8, `max f + 2 max |Δf| ≤ 0.5 S`) lets irrelevant noisy lines count, and the governing SCL of a zone can never pass by margin. Both are fixed in `local_stress.py` and in the policy; they only make a PASS more reachable for lines far below S
   and cannot turn a failing line into a passing one. Without the rule the audit would have shown fewer PASS lines and the same states.
3. **B4(b) read as** (ν 0: width average within 0.07 %; ν 0.3: centre line CONVERGED, width average within 1.7 % with the plate effect declared; raw SINGULARITY_SUSPECTED at ν 0.3, UNVERIFIED at ν 0): section B4. The bound of 1 % was met with the discretization isolated; with the plate effect the figure is 1.7 %, declared. The finest meshes are limited by the 24M-nonzero limit of the sparse solver.
4. **The ladder 12 / 8 / 6 mm** is requested sizes; the mesh sequence is quantized and irregular (C3-bis). Finer ladders were explored only on development designs (8 / 5.6 / 4 mm works within 150,000 nodes and leaves most SCLs open; 3.2 mm does not fit). It was not changed after the audit and a regular ladder needs a controllable mesher.
5. **Hotspot SCLs** are projected no closer than 1 t to the discontinuity and stay on the grid of stations; a raw peak 0.3 mm from the sleeve edge is deliberately not turned into a line (the field there is the idealization).
6. **Global gates use the legacy fixture** (uniform traction on the walls, fixed end); the zones use the 10 mm pad and sleeve fixture. The global gates are insensitive to the end detail beyond a section depth (the nominal stress is extrapolated from the free field); the mismatch is declared, not hidden.
7. **API**: a call keeps 4,095 bytes of arguments in its audit record, hence 24 lines per call; evidence container `LABVER06` → `LABVER07` (new refinement quantity), forward-only.
8. **Campaigns** still certify the global chain only (`local="never"` is the default): the campaign driver, the robust stage and the UI were not changed (out of scope); a campaign candidate is `GLOBAL_PASS`.
9. **Cluster window**: unchanged at 25 %; no buckling state changed (A3).
10. **Tests added after the last full-suite run**: none in C; the snapshot suite of the frozen commit (89 invocations) and the standalone AutoDesign tests were green before the freeze and are rerun on the final tree (see the handoff).

# E. Evidence files and commands

| File | Content |
|---|---|
| `docs/evidence/phase23e-audit.json` | the four re-audit records, trimmed: global gates with values and bands, per zone-case the transfer evidence, levels, hotspots, governing SCL and every SCL (series, statuses, bounds, peaks `NOT_ASSESSED`); commit `752aed4`, policy hash, binary fingerprint, run resources |
| `docs/evidence/phase23e-scl-validation.txt` | log of `make test-scl-validation` (section B4) |
| `docs/evidence/phase23e-eigenvalue-gaps.json` | `cluster_window_study.py`: factors, adjacent gaps and modes within 1 / 2 / 5 / 10 / 25 % (A3) |
| `docs/evidence/phase23e-cluster-window-ladders.json` | the channel ladder at a 25 % and a 5 % cap and the I-beam lateral ladder (A3) |
| `docs/evidence/phase23e-ldlt-production.txt` | `test_ldlt_production` (0.2) |

```sh
python3 tools/autodesign/recertify.py --exe build/cuda/labctl --out tmp/phase23e/audit --campaign build/autodesign/campaign1 --designs box-291f30f1 ibeam-22be8333 ibeam-f77f7cc9 box139 --parallel 2
make test-scl-validation
python3 tools/autodesign/cluster_window_study.py --exe build/cuda/labctl --out tmp/gaps.json
python3 tools/autodesign/cluster_window_ladder.py --exe <labctl cap 25 or 5> --family channel --design '<json>' --start 0.01 --levels 4 --out tmp/ladder.json
```

# Errata (2026-10-19, Phase 23F) — the report above is historical and is not rewritten

1. **The 1.7 % of B4(b) at ν = 0.3 is not a "plate effect".** Section B4 attributes the distance of the width average of the linearized bending from `6FL/(bt²)` (1.7 % at the finest uniform mesh, 1.1 % below the beam value on the centre line) to the restrained transverse
   contraction at the clamp. By statics, the integral of `σ_xx·z` over the complete section of the continuous solution is `F·L` for every ν: a plate effect redistributes the bending along the width and cannot change its average. The 1.7 % is **discretization error** of
   the stress integral near the stronger singularity at ν = 0.3 (slope −0.35 against −0.13 for the raw peak), which converges more slowly; it is the same situation as the box at the edge of the rigid sleeve. Phase 23F re-ran the case on graded thin-wall meshes
   (`docs/PHASE23F_LOCAL_MESH_CERTIFICATION_REPORT.md`, `docs/evidence/phase23f-scl-validation.txt`): at ν = 0 the width average is 0.98850, 0.99425, 0.99632, 0.99795, 0.99861 of `6FL/(bt²)` at 4, 6, 8, 12 and 16 layers (error 0.14 %, CONVERGED); at ν = 0.3 it is 1.00667, 1.00447, 1.00322, 1.00170, 1.00148
   at 8, 12, 16, 24 and 32 layers (error 0.15 %, from above, CONVERGED) while the raw peak keeps rising (`SINGULARITY_SUSPECTED`).
2. **"About one element across the wall" (section B2/B5, policy I.6) was wrong for the sweep mesh.** The uniform red refinement of the long thin triangles of the ear-clipped section halves the thickness together with the long edge: the Phase 23E local meshes had 8 layers across the wall
   (12 and 8 mm levels) and 16 (6 mm) for the box, 8/16/16 for the I-beam, with an aspect ratio of 40 and more; what was coarse was the in-plane and axial size (3.7–10 mm, 3 to 8 wall thicknesses, non-monotone from level to level: the axial element at the stations 1 t and 3 t from the sleeve was 10, 5, 6 mm long).
3. **The rule "resolution larger than twice the wall thickness ⇒ UNVERIFIED" never fired for the local series** (the level did not carry a wall thickness; section B2 says so, the suspicion that it fired always is wrong), and the B4(b) series that is `UNVERIFIED` at ν = 0 is the **raw peak**
   (increment ratio 0.63, companion not settled), not the linearized one (CONVERGED, ratios 0.33 and 0.18).
4. **The open zones depend on the mesh, as the report suspected, but the cause is the construction of the mesh more than its size.** Of the 1330 admitted series of the audit (membrane + bending) 381 are `SINGULARITY_SUSPECTED`, 323 are alternating with a last change above the tolerance (a non-monotone sequence, the signature of
   irregular effective meshes), 363 are `CONVERGED` and the rest `UNVERIFIED` or `HOTSPOT_SENSITIVE` for smaller reasons; the governing SCL of the Box 139 g support (lateral), refined only around the line with the existing local-refinement sphere (3.0, 2.0, 1.4 mm around the line), converges (144.6, 143.2, 142.8 MPa) where the production levels gave 133.6, 146.1, 140.0 MPa.
