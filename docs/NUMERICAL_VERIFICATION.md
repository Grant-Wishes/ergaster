# Numerical verification

The project-owned C17 kernel in `lab/verification.h` accepts 1–16 levels,
ordered from coarse to fine. The refinement coordinate is mesh spacing, timestep,
algebraic tolerance, or coupling interval. Every level records metric value and
units, design/result identities, solver/model versions, measured residual and
acceptance tolerance, validity warnings, and whether conservation was measured.
The caller must normalize the design identity by excluding **only** the studied
refinement coordinate. Structural integration independently compares the frozen
project definitions and sampled temperatures before constructing evidence.

Results include absolute differences and relative differences normalized by the
larger magnitude of adjacent values. The tolerance test requires two successive
changes below `absolute_tolerance + relative_tolerance * scale`. Trend is reported
separately: monotonic, oscillatory, diverging, stationary, or insufficient. Small
oscillations can meet the tolerance test, but cannot receive GOOD confidence.

For equal refinement ratios r > 1.01 and nonzero, monotonically shrinking
successive differences, observed order is `p = log(|d_old/d_new|)/log(r)`.
Richardson's estimate is `f_fine + d_new/(r^p-1)`. Three levels estimate p;
four or more permit consistency checks between orders from successive triplets.
Orders differing by more than 20% disable extrapolation. Algebraic-tolerance
studies never receive discretization extrapolation. Roundoff-sized differences,
failed solves, irregular ratios, or oscillation also disable it. These restrictions
are deliberate; a three-point fit alone does not prove an asymptotic regime.

Absolute GCI is `1.25 * |d_new|/(r^p-1)` where extrapolation is available.
Relative GCI is unavailable at a zero finest value. These are estimates under a
power-law error model, not universal physical accuracy or probability statements.
Method reference: NASA/NPARC, [Examining Spatial (Grid) Convergence](https://www.grc.nasa.gov/www/wind/valid/tutorial/spatconv.html).

Aligned field comparison provides weighted RMS difference, relative L2, and
maximum difference. The caller must project differing meshes onto a common
sampling domain; the kernel does not silently compare unrelated array indices.
Balances explicitly account for incoming, outgoing, stored, and model-sink terms.
An unmeasured balance is not reported as zero error.

The bounded callback runner publishes results only after every level and evidence
validation succeeds. It checks cancellation between levels; solver callbacks own
cancellation within long solves and candidate isolation. Runtime evidence does not
modify Project Definition or create undo entries.

`structural.convergence` consumes frozen structural result IDs; `verification.suggest`
proposes deterministic checks by domain. Both use the canonical Engineering API.
The structural ANALYZE panel's Verify results action displays the same evidence.
The existing `structural.convergence` response retains its fields and adds
`numerical_evidence`. Persistent verification definitions are included in the current project document (LAB 20, or LAB 21 with dynamics or phase-change records; see [PROJECT_FORMAT.md](PROJECT_FORMAT.md)).

## Integrated study execution

`verification.study.set` creates/edits a stable definition through Command Core;
`verification.study.run` executes 3–8 isolated levels. Domains are structural,
spatial thermal FEM, CFD and simulation experiments. The base project is frozen;
only the declared numerical control changes between levels. Neither simulation
steps nor evidence create design undo entries. Failed/cancelled studies publish
no partially successful confidence label. API experiment/step budgets apply.

Structural metrics are maximum displacement, raw maximum von Mises or first
frequency. Thermal FEM uses maximum temperature. CFD metrics are center velocity,
maximum speed, pressure difference at x/L=.25 and .75 on the centerline, or
centerline temperature at x/L=.75. These fixed physical probes use interpolation.
Simulation metrics use an explicit experiment channel kind and stable source ID.
Physical duration is held fixed. Time steps must divide that duration; the actual
rounded step is recorded. Spatial CFD studies use a common conservative timestep
for the finest requested grid, and all levels use it. A CFL rejection fails the
study rather than silently changing its refinement coordinate. A tolerance study
of simulation currently refines electrical error tolerance and requires devices.

CFD balance is the maximum of dimensionless mass and accumulated energy residuals,
normalized separately. Closed zero-flow mass uses a 1e-12 kg/s normalization floor;
energy uses max(1 J, absolute accumulated transfers/storage). Structural equilibrium
and thermal FEM balances retain their solver normalization. Unmeasured conservation
is explicitly marked. The report is a metric-specific criterion, not a field norm
unless aligned field data were explicitly supplied to the norm API.

Numerical Quality is additive to the established workspaces. Verify study / Verify
CFD run bounded refinements, display per-level residuals and changes, and explain
why extrapolation is unavailable. Frozen revision differences remain visible.
`verification.refine_mesh` / `verification.refine_timestep` update the definition
via Command Core. `verification.result.inspect`, `verification.result.inspect`, result
inspection/comparison and immutable result storage use the same canonical API.

Comparison normalizes known numerical settings before checking design definitions.
Unknown changes remain design/analysis differences; a changed material or load is
never called mesh refinement. Different confidence/warning evidence is exposed.
`verification.suggest` is deterministic advice, not an AI or physical certification.
Large spatial solves currently block the authoritative event loop; cancellation
is checked between those solves and between CFD/mechanical time steps.

`LABVER08` (Phase 23F: `local_size` per level; `LABVER07` in Phase 23E; `LABVER06` in Phase 23D, `LABVER05` in Phase 22, `LABVER04` in Phase 20) stores frozen definition identity, bounded refinement records and their
versions using explicit little-endian uint64/binary64 and an FNV-1a checksum.
Confidence is recomputed on load from numeric evidence. NaN/Inf, bad versions,
counts, order, identity, truncation and checksum failures are rejected.

Simulation-level solver residual is the maximum of contact complementarity velocity
normalized by 1e-5 m/s and the circuit's dimensionless physical-equation residual;
its threshold is 1. Thermal energy balance is normalized by max(1 J, absolute
stored/generated/environmental energy). This combines acceptance ratios rather
than quantities with incompatible units. The API returns each balance tolerance.

Loose thermal exchange is scheduled on integer mechanical ticks. Coupling studies
record `ceil(requested_interval/mechanical_dt)*mechanical_dt` (minimum one tick).
Repeated effective intervals fail the decreasing-resolution requirement. This
prevents apparent convergence from refining below the scheduler's actual resolution.

API evidence summaries expose the absolute/relative acceptance criteria and refinement
kind. Equal qualification requires matching confidence/warnings, kind, level count,
units and acceptance tolerances. Different user thresholds are not equivalent
numerical evidence just because the classification labels happen to match.

## Execution backend and evidence

`lab_verification_execute_compute` accepts CPU/CUDA/AUTO. Explicit CUDA runs
supported structural, spatial heat and CFD refinements through the same solver
contracts; unsupported domains return an explicit error. AUTO resolves CPU for
the complete run so refinement levels do not silently change execution backend.
All previous convergence, Richardson and GCI applicability rules still apply.

`LabNumericalEvidence.backend_equivalence` is optional measured evidence from
`lab_compute_equivalence`: count, maximum absolute difference, relative L2,
absolute/relative thresholds and pass/fail. It is not a probability or analytic
accuracy estimate. A normal solve leaves it unmeasured. Verification storage can
preserve explicitly measured evidence in the checksummed `LABEQV01` companion;
old results without it remain unmeasured. Execution provenance uses `LABCMP01`.
Neither companion changes backend-neutral scientific fields or the project document.

## Nonlinear studies

Refinement kind 4 varies the maximum/initial load-path increment for
NONLINEAR_STATIC. Existing mesh and tolerance refinements also run the nonlinear
study. Structural metrics additionally include maximum equivalent plastic strain,
final support/prescribed reaction and plastic work. Every level must complete its
Newton path; force and correction criteria remain separately inspectable in the
nonlinear result. A converged global displacement does not certify localized
plastic strain or contact pressure. Inspect these metrics independently.

## Advanced-fluid evidence

CFD verification uses the same `LabVerificationStudy` and evidence evaluator.
SST levels require momentum/continuity steady status and undamped k/omega
transport convergence. Wall-quality warnings remain visible separately from
residual convergence. Do not assign a fake physical error bar to RANS closure
uncertainty. Irregular grid ratios do not produce Richardson/GCI estimates.

Euler refinement uses acoustic wave-speed restrictions, accepted physical
states and conservative mass/energy balance. Transient convergence is not a
claim of steady flow. The acoustic test also evaluates a three-level study of
normalized RMS error against the known analytic wave. SST supports a pressure-only CUDA hybrid with unchanged convergence tests.
Euler rejects CUDA selection; AUTO records CPU rather than changing schemes.

## Structural solver evidence

Each structural refinement level retains its full SPD evidence: requested and
selected preconditioner, scaling range, RCM bandwidth, factor entries/pivots/shift,
bounded retry outcomes, true-residual checks/replacements, backend, and assembly /
factor reuse. Invalid or nonfinite evidence is rejected by current serialization.
This is runtime evidence, not a new project definition or legacy migration.
AUTO fixes the structural backend after the first level. Solver convergence and
mesh convergence remain separate: Phase 17's 139 g smoke candidate solved cleanly
but failed the unchanged 2% displacement refinement criterion. It was not verified.

## Reduced structural evidence

Existing mesh VerificationStudy applies to beam element length and shell surface size.
Structural metric 6 is the lowest positive buckling factor; metric 2 is frequency.
Eigen residuals use the physical 1e-6 acceptance, static solves retain their configured
tolerance. A change of idealization is a model change, never merely a mesh refinement.
`structural.result.compare` exposes cross-model identity separately; no Richardson/GCI
claim is made across beam, shell and solid formulations. AutoDesign requires independent
stress, displacement, frequency and buckling refinement gates.

## Phase 19: explicit structural metrics, singularity-aware stress, tracked modes

Structural metrics 7–10 were added to the existing VerificationStudy; there is no second verification system.
7 strain energy, 8 support reaction along an axis, 9 mass-weighted mean displacement of the nodes in an explicit
SI box (the *section displacement*), 10 a stress statistic (maximum, measure-weighted mean or weighted percentile
of the normal stress along an axis, or von Mises) over the element centroids in an explicit box. The box, axis,
statistic and percentile are persistent definition fields (LAB 16, unchanged in LAB 17). Metric 1 remains the global raw peak.

`LabNumericalEvidence` gained `stress_status` (`CONVERGED`, `HOTSPOT_SENSITIVE`, `SINGULARITY_SUSPECTED`,
`UNVERIFIED`, from the increment ratio of the governing sequence and the settledness of its region mean),
`stress_ratio`, `stress_origin` (`SUPPORT`, `LOAD_INTRODUCTION`, `OTHER`), `mode_status` (`TRACKED`,
`MODE_ORDER_CHANGED`, `MODE_CORRELATION_UNCERTAIN`, `MODE_LOST`; Phase 20 adds the cluster statuses below), `mode_minimum_mac` and `mode_switches`. Each level
records the RAW stress (global peak and position, region mean and percentile, recovery indicator) and the
tracked-mode record. Metrics 2 (reduced modal) and 6 (buckling) follow the physical mode by MAC; see
[Buckling and modal verification](BUCKLING_VERIFICATION.md). The classification rules and thresholds are in
[Shell stress semantics and verification](SHELL_VERIFICATION.md).

**Stress series with unequal refinement ratios and a local resolution (Phase 23F).** The thresholds on the ratio of successive increments (0.6, 0.7, 0.8) are written for a refinement ratio of two (a series of order `p` has the ratio `2^-p`). When
the ratios between the levels are not all equal (a ladder in an integer number of wall layers) the classification solves the observed order `p` of each triplet from `(f3 - f2) / (f2 - f1) = (h3^p - h2^p) / (h2^p - h1^p)` by bisection on `[-10, 20]`
(the GCI procedure for non-uniform refinement of Celik et al. 2008, but without the absolute values: growing increments give `p ≤ 0`) and applies the thresholds to `2^-p`; one constant ratio keeps the raw ratio, bit for bit. A level may carry `local_size` (the measured size of the
elements around a fixed line); the Phase 20 rule *resolution on the finest level larger than twice the wall thickness ⇒ `UNVERIFIED`* reads it instead of the requested `resolution` when present. `resolution` must still decrease strictly from level to level (the nominal size; a measured size is data, not an ordering).

Warning bits added: 256 `STRESS_SINGULAR`, 512 `STRESS_HOTSPOT`, 1024 `MODE_UNCERTAIN`, 2048 `STRESS_UNVERIFIED`.
`lab_evidence_verified` (agent field `evidence_verified`) is true only for a converged criterion with GOOD
confidence, a CONVERGED stress for stress quantities and a correlated tracked mode for mode quantities. The
numerical evidence container was `LABVER05` in Phase 22 (it is now `LABVER08`; Phase 22 added support participation and section distortion to the Phase 20 fields). A singular raw peak is classified, never extrapolated or
smoothed; `verification.study.run` accepts `timeout_s` and cancels cooperatively.

## Phase 20: cluster evidence, identity-free lowest factor, completeness

Tracked-mode studies (metrics 2 and 6) follow a physical mode *or a cluster of nearly degenerate modes*; the algorithm, thresholds and validation are in
[Buckling and modal verification](BUCKLING_VERIFICATION.md#clusters-nearly-degenerate-modes-phase-20). Evidence added to the persistent record (`LABVER04`,
forward-only from `LABVER03`; no migration, old evidence is regenerated):

* study: `cluster_window` (relative), `finest_cluster` (modes of the finest level inside the window), `cluster_complete`;
* every level: `cluster_size`, `identity_span` (coarse modes that explained the finer mode), `subspace_min` / `subspace_mean` (smallest and mean squared cosine of the principal angles
  between its cluster and the next finer one), `load_zone_energy` (share of the mode's energy in the load-introduction zone), and the flags `CLUSTER`, `AMBIGUOUS`, `DRIFT`, `SPLIT`, `MERGED`
  next to `SWITCHED`; `mac_previous` is the subspace capture on a cluster link; `lowest_value` (the identity-free lowest factor) is stored for every level;
* evidence: `mode_status` extended with `TRACKED_CLUSTER`, `CLUSTER_SPLIT`, `CLUSTER_MERGED`, `CLUSTER_CORRELATION_UNCERTAIN`, `CLUSTER_TRUNCATED`, `LOAD_ZONE_MODE`;
  `cluster_members`, `cluster_splits`, `cluster_merges`, `subspace_minimum`. `lab_mode_status_accepted` defines which statuses are verified identities; UNCERTAIN, TRUNCATED,
  LOST and LOAD_ZONE_MODE cap the confidence at POOR.

The refinement runner decides AUTO per level (a 2k-DOF first level used to pin a 114k-DOF finest level to the CPU: 495 s became 268 s for the I-beam reference, the result is
the same algorithm), requests 4 modes on the finest level (re-solved with 8 when the cluster fills the computed spectrum) and accepts the converged leading modes of a buckling solve whose trailing modes
did not converge in 160 outer iterations (warning bit 8192 `PARTIAL_SPECTRUM`; never an unconverged mode). A leading coarse level whose link is not clean (below 0.90, ambiguous, drift) is trimmed, and at least three correlated
levels must remain. JSON: `mode_tracking.cluster {members, window, complete, splits, merges, subspace_minimum}` and, per level, `mode {cluster_size, identity_span, subspace_min, subspace_mean, load_zone_energy, drift, split, merged}`.


## Phase 21: what the AutoDesign campaign may claim

The campaign adds no numerical method; it constrains what is *claimed* from the evidence the laboratory produces.

* A candidate is `GLOBAL_PASS` only through the explicit global gates of `certification.certify` (and `COMPLETE_PASS` only with the local zones too: [certification policy](AUTODESIGN_CERTIFICATION_POLICY.md)); an unverified, censored or budget-refused candidate stays a hypothesis and never displaces a certified one. A certain gate
  `FAIL` is not hidden by a later `TIMEOUT`.
* A `TIMEOUT` is censored evidence: recorded with the budget it was censored at, repeated only for a larger budget, never a physical statement, never learned from.
* The Shell F2 screening bands were validated on 334 held-out designs and on 87 further optimiser-like designs (new seeds): no miss on the side that decides rejections, no false rejection
  in 232 F2 rejections ([calibration](AUTODESIGN_CALIBRATION.md)). F2 never certifies; its single-solve buckling differs from the 2.5 mm single solve by −4.5 … +6.2 % and is never used to reject.
* The robustness statement counts independent physical experiments only (the geometry sample) with a Clopper–Pearson bound; the exact scale response to E, density and load is a labelled model estimate; 0.99
  is not demonstrable with 40 experiments and is not claimed ([policy](AUTODESIGN_CERTIFICATION_POLICY.md#7-robustness-robustpy)).

## Phase 22 local evidence

`structural.submodel.evidence` links the fixed parent study/revision/mesh/definition
hashes, transfer hash/version, local mesh levels and selected metric. It applies
the same NumericalEvidence confidence gates plus measured interface force/moment
balance. Metrics include regional mean stress, strain energy, interface force
and an explicit membrane-plus-bending stress path. The raw peak remains present.
Changed global or transfer definitions reject stale evidence. See
[load boundaries and submodels](LOAD_BOUNDARY_SUBMODELING.md).

## Phase 23 independent submodel error budget

Local NumericalEvidence still answers convergence of its selected quantity at a fixed parent and cut. It cannot establish independence from global mesh, cut position or junction reconstruction. Retain separate global discretization, global model-form, projection/transfer, local discretization and hotspot uncertainties. Transfer version 3 records compatible junction projection residual/correction, explicit cut policy and interface work/traction alongside the original competing-wall and centroid/discrete section evidence. A force-controlled mixed direction can close its resultant by construction while bending reactions and displacements still disagree; this is not a general transfer certificate. `SUBMODEL_VERIFIED` remains scoped to independent fixture/metric closure. The general gate is **NO**; see [Phase 23](PHASE23_NONLINEAR_SHELL_POSTBUCKLING_REPORT.md).

## Equilibrium stability of nonlinear shell levels (Phase 23D)

A load-step or tolerance study of a nonlinear **shell** records, per level, the worst stability class of the accepted path
(`stability`: 0 not applicable, 1 stable, 2 unstable, 3 unknown), the negative eigenvalues of the final tangent, the
termination and the load-factor bracket of the first inertia change. The evidence reports `stability_status`, the number of
unstable/unknown/critical-point levels and the warnings `LAB_VERIFY_UNSTABLE_EQUILIBRIUM` (4096),
`LAB_VERIFY_STABILITY_UNKNOWN` (8192) and, since Phase 23E, `LAB_VERIFY_PATH_INCOMPLETE` (16384, text `CRITICAL_POINT: ...`; the evidence
reports `termination` = `COMPLETE` or `CRITICAL_POINT` and `path_complete`). A level that ended at a critical point carries the value of
the last stable equilibrium, not of the requested load: the confidence is at most POOR and `lab_evidence_verified` is false. An unstable level caps the confidence at POOR and blocks `lab_evidence_verified`;
unknown stability caps it at FAIR; a level that stopped at a critical point never converged and is never verified evidence. Solids and linear studies are
`NOT_APPLICABLE`. The container is `LABVER07` (Phase 23E: the quantity `STRESS_LINEARIZED`).

## Stress classification lines as numerical evidence (Phase 23E)

The series of one stress classification line (SCL) at a fixed physical position over the refined local results is evidence of the quantity `STRESS_LINEARIZED`: the equivalent (von Mises) stress of the membrane or of
membrane + bending, metrics 5 and 4 of `structural.submodel.evidence` (and the 64-line batch `structural.submodel.scl.series`). It is classified like a stress (`CONVERGED`, `HOTSPOT_SENSITIVE`,
`SINGULARITY_SUSPECTED`, `UNVERIFIED`, the same rules and tolerance as the regional and peak stress) without the regional element count and without the moving-maximum test: a fixed line cannot move. Its companion series
(`region_mean`) is the membrane equivalent. In Phase 23E the resolution of a level was the requested local size and the sequence (12 / 8 / 6 mm) was not geometric (irregular ratio, no GCI). Since Phase 23F a level of a graded thin-wall ladder (`thin_layers`) has the nominal resolution `t / layers` of the wall of the line (exact, strictly decreasing ratios; unequal ratios are read through the signed observed order, below) and carries the MEASURED local size of the elements around the line, which the resolution rule reads.
The raw peak (`total_vm_maximum`, `peak_difference`, `peak_tensor`) is returned for the report only.

## Collapse load factor of an elastoplastic shell path (Phase 25A)

Structural **metric 12**, kind 0 (mesh ladder), is the collapse load factor of the arc-length path of a nonlinear shell study with a plastic material (unit `1`): the load factor of the first of a confirmed limit point, the
exhaustion of the plastic strain allowable, a bifurcation or an unclassified loss of stability, or, when none happened, the largest stable load factor reached (a lower bound). Each level also records what ended its path
(`collapse_event`), the first-yield load factor, the largest plastic strain up to the event, the allowable and the work balance (`LABVER09`). The judgement of the series, with the rules that make a collapse load a *clean* quantity (the levels agree
on the event) or a *censored* one (only a proved lower bound), is in [COLLAPSE_REQUIREMENT.md](COLLAPSE_REQUIREMENT.md). The accuracy evidence of a plastic path is the mesh, the increment (step halving) and the work balance;
**the number of layers through the thickness is not covered by any of them** and should be varied by hand ([PLASTICITY_SHELL.md](PLASTICITY_SHELL.md)).

## Step sensitivity of an arc-length path (Phase 23H)

A `kind = 4` study of a nonlinear shell study under `arc_length` control refines the dimensionless arc length (`arc_initial = arc_maximum = initial / ratio^level`, `arc_minimum` shortened if needed). Structural metric 11
is the load factor of critical point number `axis` (0 to 3, 0 = the first one met along the fundamental path), unit `1`. The level `stability` is the class of the path **up to the first critical point** (the unstable fundamental branch beyond a
bifurcation is expected, not a defect of the level) and the level `termination` is 0 when the run ended by a requested stop, 1 when it left a partial path. A study whose levels do not all find that critical point fails with "metric is unavailable".

A level of an arc-length study that ended on a **partial** path (`ARC_STEP_TOO_SMALL`, `ARC_NO_CONVERGENCE`, `ARC_CAPACITY`) is an incomplete path like a level that stopped at a critical point, with its own warning (`PARTIAL_PATH`) and counter (`partial_path_levels`); the evidence names the first such termination. A requested stop (`LAMBDA_TARGET`, `MAX_DISPLACEMENT`, `MAX_STEPS`, `MAX_PATH_LENGTH`, `LAMBDA_NONPOSITIVE`, `MAX_CRITICAL_POINTS`) is a complete path.

## Zero changes, growing ladders and ladders that refine every direction (UI-4 v0.1, 17 Dec 2026)

Two findings of the live agent sessions on the demos (docs/READABLE_MODEL.md, "v0.1: the three gaps"): a beam that is exact at every level read DIVERGING, and the displacement of the
solid L bracket read DIVERGING (UNDETERMINED) at every thickness.

**Zero changes** (`lab_verification_evaluate`, `LAB_VERIFICATION_ZERO_CHANGE` in `include/lab/verification.h`). A change between two levels at or below

    max(64 eps |f|,  1e-6 x (absolute_tolerance + relative_tolerance x |f|))

is a **zero change**: the roundoff of the value itself, or a millionth of the change the study accepts as converged. Before, only the first term counted, and a direct solve is not that exact:
its error is the roundoff amplified by the condition of the system. The strut of the demo (a beam idealization, exact at every level for a tip load) gave its buckling factor with changes of
1.25e-14, then 5.07e-14 between levels; the second is larger than the first, so the ladder read DIVERGING and the requirement UNDETERMINED. A zero change never makes a trend OSCILLATORY or
DIVERGING, never yields an observed order and raises `LAB_VERIFY_ROUNDOFF` (no extrapolation); a ladder of zero changes is STATIONARY. The reported absolute and relative changes stay the raw
ones, and the acceptance test (`criterion_met`) is unchanged. Why a millionth: a change that small cannot move a verdict (the band of `lab_evidence_bound` is at least twice the last change, here
two millionths of the tolerance) and it is far above the noise of the solves of this product (1e-11 relative on the strut, against 3e-8 for the 3 % tolerance of a demo ladder); a change above it
is still read as a trend, so a ladder whose changes grow above the floor stays DIVERGING. The bound of a requirement (`lab_evidence_bound`) uses the same floor: two equal steps that are zero
changes have no geometric tail (certification.py divides by `1 - R` and cannot take R = 1; the C said "no bound"), and the band is `2 |d|`. Tests: `test_verification` (identical values, growing
and alternating noise, growth above the floor, a ladder that converges into the noise), `test_requirement` (a STATIONARY ladder is judged; two noise steps of exactly the same size).

**A ladder whose changes grow.** When a numeric or modal requirement meets a DIVERGING ladder, the reason says by how much the changes grew (`refinement sequence diverges: its changes grow
(0.6245 mm, then 1.338 mm)`) and, for a solid of linear tetrahedra, the usual cause: T4 elements are far too stiff in bending until several span the thickness, so their ladder is not in its
asymptotic range at any affordable mesh (the L bracket at 8 mm: 0.43, 1.05, 2.39 mm with T4 at 20, 10, 5 mm, against 7.10, 7.23, 7.27 mm with T10 and 7.8 mm for the beam formula of its arm).
That is the honest answer for T4: no estimator can call such a ladder converged. It is not a singularity: the quantity is the displacement at the tip of the arm, and the stress singularity of
the re-entrant corner does not stop a displacement from converging (the T10 ladder does, at order 1.9).

**Mesh ladders refine every direction** (`lab_verification_level_apply`, `src/structural/mesh.c`). A swept solid is meshed as its profile, refined (red refinement) until the longest edge is
at most h, times `ceil(length / h)` slices along the sweep. Halving h adds exactly one red level to the profile, but the slices of a sweep thinner than h stay at one: a ladder of 20, 10, 5 mm
on the 8 mm L bracket had 1, 1, 2 layers through the thickness (4, then 8 times the elements), so its first refinement never refined the bending direction: the T10 ladder of a straight arm read
DIVERGING (7.498, 7.598, 7.763 mm) and the T4 ladder of a 4 mm bracket, one layer at every level, CONVERGED to the locked one-layer answer (2.27, 2.97, 3.18 mm, the true deflection about 60 mm).
A structural mesh ladder of ratio 2 on a solid sweep (no idealization, no thin-wall layers, no refinement sphere) now writes level k as the first level refined k times (`size` = `initial`,
`refinement` = k: the same h as before), and a refined native extrusion has `ceil(length / size) * 2^refinement` slices. Every level has eight times the elements of the one before, the measured
resolution halves, and the ladders converge where they physically should: the straight arm 7.498, 7.722, 7.787 mm (order 1.8, extrapolated 7.81 mm, the beam formula 7.8125 mm), the L bracket at
order 1.6 to 2.0 for every thickness from 8 to 22 mm (at 20 mm: 0.476, 0.487, 0.490 mm, MEETS a limit of 0.5 mm). The meshes of a level 0, of other ratios (the profile cannot follow them), of beams,
shells, thin-wall and graded sweeps, revolutions (their 0.2 rad floor) and heat ladders are unchanged; a ladder whose sweeps hold a whole number of `initial` gets the same meshes as before.
Of the suites run (the C tests of the ladders and the agent workflows of `tools/validate.py` that solve them), only the bracket of `examples/structural-bracket.labscript` (150 mm swept at 20 mm) meshes differently (16 and 32 slices instead of 15 and 30), with the same verdicts. A ladder
result computed before this change on a sweep that does not hold a whole number of `initial` is still current for the store (the dependency is recomputed from its frozen definition with this
code, and the producer version was not raised so that no other result goes out of date): run it again. Test: `test_verification_run` (the arm at 8 mm with T10 converges to the beam value, the
4 mm plate with T4 no longer converges to the locked answer; eight times the elements and half the resolution at every level).
