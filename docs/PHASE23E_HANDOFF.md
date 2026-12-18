# Phase 23E handoff — certification truth

Baseline `d2a3de4`, branch `main`. Commits: `7e05b3d` (23E-0), `752aed4` (23E-AB, the policy, frozen before the audit), the audit commit and the final documentation commit. Measurements, decisions and deviations:
[the Phase 23E report](PHASE23E_CERTIFICATION_TRUTH_REPORT.md). What a certificate claims: [the certification policy](AUTODESIGN_CERTIFICATION_POLICY.md) (the only place where rules are stated).

## Current state

* **Vocabulary.** Gate `PASS / FAIL / UNVERIFIED`; design `INFEASIBLE / UNVERIFIED / GLOBAL_PASS_LOCAL_UNVERIFIED / COMPLETE_PASS` (`certify(...)["design_status"]`); `GLOBAL_PASS` is the global chain alone (`outcome`, `verified`, the ranking class);
  robustness `ROBUST_DEMONSTRATED / ROBUST_FAILED / ROBUST_NOT_ASSESSED`, global level only. Every certificate carries `idealizations` and `certification_scope`.
* **Local gate.** `certify(..., local="always")` runs the support zone and the load-introduction zone in both load cases (`local_stress.run_zone`: parent shell 2.5 mm with the 10 mm pad / sleeve fixture, three T10 solves of requested size 12 / 8 / 6 mm, span 30 mm, exact
  stress classification lines on a grid at 1 t from junctions and edges plus the hotspot union on every level). The default is `local="never"`: campaigns still certify the global chain only and a campaign candidate is `GLOBAL_PASS`.
* **C core.** `src/structural/scl.c` (`lab_structural_scl`), `lab_submodel_verify_scl`, `lab_boundary_cut_owner`; API `structural.stress.scl`, `structural.submodel.scl.series` (64 lines per call; the client sends 24 because of the 4,095-byte audit record of a call), evidence metrics 4 and 5;
  refinement quantity `STRESS_LINEARIZED`, container `LABVER07` (forward-only). Nonlinear terminations are one vocabulary (`COMPLETE`, `CRITICAL_POINT` in results; `STEP_TOO_SMALL`, `MAX_ITERATIONS`, `NO_CONVERGENCE` in errors); evidence has `termination`, `path_complete` and the warning `CRITICAL_POINT` (16384).
* **Audit.** The four designs (Box 182.1 g, I-beam 258.0 g and 268.3 g, Box 139.104 g) are `GLOBAL_PASS_LOCAL_UNVERIFIED`: the global gates reproduce Campaign 1, no zone is FAIL, the zones are open (section C of the report).
* **Tests.** `make test` (89 invocations; adds `test_scl`, `test_ldlt_production`); `make test-scl-validation` (about 4 minutes, real T10 solves); `tests/test_local_stress.py`, `tests/test_local_verification.py`, `tests/test_autodesign*.py` (not part of `make test`; `tools/validate.py` runs them).

## Known limits

1. **The local verdicts cannot verify the lines closest to a rigid support edge** with the available mesh: the sweep mesher has about one tetrahedron across the wall, the requested sizes 12 / 8 / 6 mm produce a non-geometric, partly quantized sequence of effective meshes
   (4608 → 7680 → 36864 elements for the box support; 5760 → 38400 → 46080 for the I-beam), the T10 solve is limited to 150,000 nodes and 24 million nonzeros (3.2 mm does not fit; 8 / 5.6 / 4 mm fits and still leaves most lines open), and the increments of such a series are not a convergence sequence.
   The result is honest (UNVERIFIED), not a verdict on the structure. A regular ladder needs a mesher with controlled refinement (graded towards the support and the pad edge, several layers across the wall).
2. **The margin rule is conservative about growth**: a series whose increments keep one sign with ratio ≥ 0.8 is never waived, however small (lines at 11 MPa are open for that reason). A rule that bounds the growth of a series far below S would need its own validation; it was not introduced after the audit.
3. **Idealizations** (declared in every certificate): rigid clamp and rigid pad, sharp corners, linear buckling of the perfect geometry, no plastic collapse, no fatigue, constant through-thickness layers, nominal design only. The global gates use the legacy fixture (traction on the walls, fixed end); the zones use the pad / sleeve fixture.
4. **B4(b) is met with a stated reading** (section B4 of the report): ν 0 within 0.07 % of 6FL/(bt²); ν 0.3 within 1.7 % with the plate effect; the finest meshes are limited by the sparse solver.
5. **A `STEP_TOO_SMALL` end is not a capacity**; arc length does not exist.

## What extending the verification needs

* **Local verification in the robust stage.** The robust stage evaluates 40 perturbed geometries with F2 ratios applied to certified bounds. A local zone costs about 35 to 100 s per case (four cases per design): 40 geometries would be 1.5 to 4 hours per design and would still be open for the reason in limit 1. The ratio device
  (response of a perturbed geometry over the nominal one) is not available for lines that move with the walls. Do limit 1 first; then choose between a subset of geometries (the extremes of the tolerance box) and a local surrogate.
* **Local verification in a campaign.** `certify(local="always")` for the finalists only (the commit stage already certifies the lightest candidates one by one); `local_runner` is the hook for a pool. The policy hash is in the record: a change of any constant changes it.
* **Nonlinear phase.** The submodel pipeline requires a *linear* parent and a linear T10 local study; a nonlinear shell parent cannot drive it (`submodel.c`, `model.c` validation). For a local gate on the nonlinear path the load-factor bracket of Phase 23D (`critical.load_lo` is a conservative load) gives the load at which the linear local fields would be evaluated; transferring the displacements of a nonlinear parent
  to a T10 cut needs the finite-rotation transfer that is not implemented, and plasticity (J2) would need the local study to be nonlinear too. Arc length is the prerequisite for any capacity statement.

## Open points

* A controllable (graded, multi-layer) T10 mesher for thin walls, and a ladder with a regular ratio, are the single highest-value next step for the local gate.
* Decide whether the global gates should be run with the pad / sleeve fixture of the zones (one idealization instead of two).
* The campaign `report.py` shows `design_status` nowhere yet; the UI shows none of the local tables.
* `structural.stress.linearize` (Phase 22) is kept for replaying earlier evidence only.
* The Phase 20 identity rules stand unchanged (cluster window 25 %, decision with data in section A3).

## Things not to change

* The constants of `local_stress.POLICY` once a campaign uses them: they define what a certificate means and they are hashed.
* The rule that a stress series which is `UNVERIFIED` never establishes a violation (section A5).
* The order in the zone verdict: FAIL before transfer before cut before open SCLs before the governing SCL.
