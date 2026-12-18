# Buckling and modal verification by physical-mode and cluster tracking

Phase 20 extends the one-to-one tracking of Phase 19 to **clusters of nearly degenerate modes** (see
[Clusters](#clusters-nearly-degenerate-modes-phase-20)). Inside a nearly degenerate eigenspace the eigenvectors are an arbitrary basis
(rotated, mixed, reordered between meshes), so a low MAC between two single vectors does not mean the physical mode changed. The critical factor
is still the *lowest* factor of the cluster, never an average.

Eigenvalue *index* is not mode identity. Under mesh refinement the order of close modes can change,
a coarse mesh can stiffen an oscillating mode more than a smooth one, and a local wall mode can be
represented by a different shape on a coarse mesh. A refinement study that compares "eigenvalue #1 on
mesh A" with "eigenvalue #1 on mesh B" can follow two different physical modes and report a convergence
that is not there — or hide one that is. Phase 19 tracks the **physical mode** and verifies *its* factor.

## Canonical sampling

Every computed beam/shell mode is sampled on one physical grid that depends only on the explicit
idealization, never on the mesh (`src/structural/mode_tracking.c`):

* shell: span station × wall arclength, midpoint rule, 64 cells along the span and about one cell per
  `L/64` of wall length (3–128 per wall); weights are surface areas (m²); the sample is the bilinearly
  interpolated global translation (3 components) of the element that contains the point;
* beam: 96 stations, weights are lengths, the sample is the interpolated translation plus the rotation
  scaled by the section radius, so a torsion mode (no centreline translation) is visible;
* beam and shell levels of the same design produce identical grids, so two meshes are compared at the same
  material points. The cost is sub-millisecond (0.16 % → 0.005 % of the buckling solve from 3.7k to 54k DOFs;
  `build/release/test_mode_tracking --benchmark`).

## Modal Assurance Criterion

`MAC(a, b) = (aᵀWb)² / ((aᵀWa)(bᵀWb))` with the surface-measure weights W. It is sign and amplitude
invariant (the eigenvector sign and the K-normalization are arbitrary), 1 for the same shape and 0 for
orthogonal shapes. Tests cover permuted order, flipped sign, a 37× amplitude change and 2 % noise.

## Tracking

Levels run coarse → fine. The tracked mode is the **lowest mode of the finest level**, followed backwards: each finer tracked shape is matched to every mode of the next coarser level (MAC between the
canonical samples). The link rule (single mode, cluster, ambiguous, uncertain, lost) is the table "Link between two levels" in [Clusters](#clusters-nearly-degenerate-modes-phase-20), which is exactly
`lab_mode_track` in `src/structural/mode_tracking.c`: a single-mode link needs MAC ≥ 0.90, a **reciprocal** best match (no finer mode correlates better with the coarse mode by more than 0.05) and no unexplained
competitor (a coarse mode above max(0.70, best − 0.2) with no better partner among the finer modes) outside the identity span; inside the span a competitor makes the link a cluster; below 0.90 the
coarse modes of the window must span the finer mode (capture ≥ 0.80 to accept the link, ≥ 0.90 to call it verified); between 0.80 and 0.90 a single mode is accepted for continuity but the study is
`MODE_CORRELATION_UNCERTAIN`; below 0.80 the physical mode is lost at that level. (The Phase 19 table of this section, with a 5 % window and a "MAC < 0.30" distinctness test, described a rule that Phase 20
replaced; the distinctness test was never in the code.)

A level with a lost mode is re-solved once with more modes (6 → 8 buckling, → 12 modal) before it is
removed. Coarse levels whose shape correlates below 0.90 with the next finer level (a mesh too coarse to
represent the wall mode) are **trimmed**, never averaged into the series; `dropped_levels` records it. At
least three correlated levels must remain. Every kept level is also checked against the finest tracked
mode directly (a drifting chain is flagged `DRIFT`).

Requested modes per level are 6 (coarse) and 4 (finest: the tracked mode is its lowest, the others show whether its cluster is complete; re-solved with 8 when every computed mode lies inside the cluster window) — the block subspace
iteration (15 vectors) converges eight buckling modes in reasonable time; ten hit its outer-iteration limit, and since Phase 20 a buckling solve returns the converged leading modes instead of failing when a trailing mode of a dense cluster does not converge.

## Evidence recorded for every level

mesh size and DOF count, the factor of the tracked mode, `lowest_value` (the sorted index 0, to expose
`MODE_ORDER_CHANGED`), the sorted rank of the tracked mode, the physical eigen residual, the correlated
previous mode, MAC to the previous level, the runner-up MAC, relative change and flags
`SWITCHED/CLUSTER/AMBIGUOUS` (Phase 20 adds `DRIFT/SPLIT/MERGED`, the cluster size, identity span, principal-angle diagnostics and load-zone energy; [Clusters](#clusters-nearly-degenerate-modes-phase-20)). The evidence status is

| Status | Condition |
| --- | --- |
| `TRACKED` | ≥ 3 levels, all links ≥ 0.90, no switching |
| `TRACKED_CLUSTER` | verified; a link or the finest level is a cluster, the factor is the cluster minimum |
| `MODE_ORDER_CHANGED` | verified; correlated, but the tracked mode changed sorted position |
| `CLUSTER_SPLIT`, `CLUSTER_MERGED` | verified; the cluster lost / gained members between levels with a stable subspace |
| `MODE_CORRELATION_UNCERTAIN` | a link below 0.90, an ambiguous link, drift, or fewer than three correlated levels |
| `CLUSTER_CORRELATION_UNCERTAIN` | the same on a cluster link (capture 0.80–0.90) |
| `CLUSTER_TRUNCATED` | every computed mode of the finest level lies inside the cluster window: a member may be missing |
| `LOAD_ZONE_MODE` | the tracked mode has 0.80 or more of its energy in the load-introduction zone |
| `MODE_LOST` | a link below 0.80 inside the retained chain |

Every status that is not accepted (`MODE_CORRELATION_UNCERTAIN`, `CLUSTER_CORRELATION_UNCERTAIN`, `CLUSTER_TRUNCATED`, `LOAD_ZONE_MODE`, `MODE_LOST`) raises the warning `MODE_CORRELATION_UNCERTAIN`, caps the confidence at POOR and makes `lab_evidence_verified` false; the agent-facing
`evidence_verified` field is false. A weakly correlated mode is **never silently certified**.

## Validation

* synthetic analytic modes sin(mπx/a)·sin(nπy/b): permuted, sign-flipped, scaled, noisy, clustered, ambiguous
  and lost cases (`tests/test_mode_tracking.c`);
* simply supported plate under uniaxial compression, a/b = 1.42 (> √2, two half waves lowest, analytic
  k = 4.4878 against 4.5123 for one half wave). On the 1/6 mesh the *lowest* eigenvalue (4.6989) is the one-
  half-wave mode; the physical mode is #2 (4.7384). On the 1/12 and 1/24 meshes it is #1. Tracked: rank
  `[1, 0, 0]`, MAC 0.9995 and 1.0000, factors 4.7384 → 4.5404 → 4.4910 (analytic 4.4878, +0.07 %), status
  `MODE_ORDER_CHANGED`. By sorted index the coarsest value (4.6989) would belong to the other physical mode, so the first refinement step would compare two different shapes;
* candidate B box: factor 12.56 → 11.71 → 11.47 (order 1.9, Richardson 11.38) with MAC 0.98 and 0.999;
* beam modal studies keep working because torsion is included: without the rotation components a
  torsion-dominated first mode had no translational signature and was paired with the wrong mode.

## Clusters (nearly degenerate modes, Phase 20)

Long thin plates (a web with a/b near 6, a flange outstand with a/b above 10) have buckling modes with different axial half-wave counts whose factors are nearly equal
(k(m) = (m b/a + a/(m b))² is flat near its minimum). Measured on the I-beam reference (40 × 40 × 3 × 3 mm, 5 mm shell): the lowest three vertical modes (relative gaps 4.4 % and 2.7 %) are local buckles of the flange outstands at different axial positions
(energy: top flange 56 %, bottom flange 30 %, web 13 %; amplitude centroid 0.72–0.80 of the span), and the lowest four lateral modes (within 5.3 %) are the outstands of the compressed half of the flanges (96 % of the energy). Their eigenvectors are
K/Kg-orthogonal, **not** W-orthogonal: two modes of the I-beam of Phase 19 have MAC 0.84–0.95 *with each other*, which is why the runner-up of the
lowest mode had MAC 0.86 and the study was rejected as ambiguous although the lowest mode was perfectly identified (MAC 0.997–1.000 with its
partner on the next level).

**Window.** `w = clamp(max(1 %, 2 |last relative change of the lowest factor|, geometric tail 1.25 |d| R/(1−R)), 25 %)`, from the identity-free series
of lowest factors (`R ≥ 0.8` gives the maximum). It is the discretization uncertainty of the critical factor on the finest levels, the same band the
certification applies. It is never widened by the larger error of a coarse level, and there is no fixed 5 % cap: a larger uncertainty widens the
set of modes that must be computed (completeness), so it can never make the identity test easier without making the evidence more demanding.

**Why the cap is 25 % and not 5 % (Phase 23E decision, with data).** The window is the discretization uncertainty of the lowest factor, so every mode inside it can still be the critical one. The certification refuses
any bound whose band exceeds 25 % of the value (`BAND_LIMIT`), so a bound can be stated for an uncertainty of up to 25 %; a window capped at 5 % would test the identity (and the completeness of the spectrum) against fewer
competitors exactly where the evidence is weakest. Measured: of the 83 buckling ladders of Campaign 1, 82 have a window of at most 4.1 % (median 1.3 %) and one, a channel whose increments grow (ratio 5.2), is at the 25 % cap; at a 5 % cap
that ladder is `TRACKED_CLUSTER` with 2 members instead of `CLUSTER_MERGED` with 4, and in both cases no bound can be stated. The lowest adjacent gaps of the canonical designs (box 40×30×3×3, box 139 g, I-beam and
channel references; 5 and 2.5 mm shells, 8 modes) are 1.4 % to 71 %; the I-beam lateral spectrum has four modes within 6.2 % (gaps 1.5, 2.6, 2.0 %), a physical cluster that a 5 % window cannot contain. Code and docs now agree on 25 %.
The numbers are in the [Phase 23E report](PHASE23E_CERTIFICATION_TRUTH_REPORT.md).

**Completeness at the finest level.** The finest level requests 4 modes. If every computed mode lies inside the window of the lowest factor, a member
may be missing: the level is re-solved once with 8 (the block-subspace limit); if the spectrum is still not closed the study is `CLUSTER_TRUNCATED`
(UNVERIFIED). The same is checked on coarse levels (a window cluster that reaches the last computed mode cannot exclude competitors).
The buckling solver returns the leading eigenpairs that reached the physical residual 1e-6 when trailing modes of a dense cluster do not within the
160 outer iterations (warning `PARTIAL_SPECTRUM`, `mode_count` below the request); a returned mode is always fully converged, and a
partial result whose modes all lie inside the window is `CLUSTER_TRUNCATED` for the same reason.

**Link between two levels** (tracked finer mode φ, coarse modes ψ_j):

| Situation | Link |
| --- | --- |
| best MAC ≥ 0.90, the best match is *reciprocal* (no finer mode correlates better with it by more than 0.05) and no competitor | single mode; value = that mode's factor |
| competitors: another coarse mode with MAC > max(0.70, best − 0.2) whose own best partner among the finer modes is NOT φ (explained = a finer neighbour correlates better by more than 0.05) | outside the window: `AMBIGUOUS` (two candidates with different values); inside the window: part of the cluster |
| best MAC < 0.90 but the coarse modes inside the window span φ: capture ‖P_S φ‖² ≥ 0.90 | `CLUSTER` link; value = the cluster **minimum** |
| capture 0.80–0.90 | uncertain (`CLUSTER_CORRELATION_UNCERTAIN`) |
| below 0.80, or competitor/reciprocity failure | ambiguous or lost; a leading coarse level that is not clean is trimmed |

**Subspace metric.** `S` = at most 4 coarse modes nearest to the best match inside the window. Their unit-normalised Gram matrix `G` (canonical
metric W) is diagonalised with a project-owned Jacobi iteration (8×8 at most; no LAPACK); directions below 1e-2 of a unit vector are dependent
(the MAC noise floor of a converged mesh) and dropped; the capture is `bᵀG⁺b` with `b_i = ⟨ψ_i, φ⟩/(‖ψ_i‖‖φ‖)`. This is invariant to sign, permutation
and any rotation or mixing inside the span, and equals the MAC for one mode. Principal angles between the cluster of a level and the cluster of the next
level (singular values of `Q_aᵀ W Q_b` via the same Jacobi) are reported as diagnostics (`subspace_min`, `subspace_mean`: smallest and mean squared cosine),
not as the gate: a full-cluster minimum would gate on the noise-dominated weak direction.

**Events.** A cluster that loses members from one level to the next finer one is a `SPLIT`, one that gains members a `MERGE` (counted, flagged on the
level, never a failure by themselves). **Drift** (`DRIFT`): a retained level that correlates below 0.80 with the finest tracked mode (or its capture) is
uncertain even if every consecutive link was good.

**Load-introduction zone.** The share of the mode's energy in the last D/L of the span is recorded (`load_zone_energy`); at 0.80 or more the critical mode
describes how the load is applied, not the member (`LOAD_ZONE_MODE`, UNVERIFIED, reported rather than excluded: the zone is declared not certified).

**Status vocabulary** (precedence from the top): `MODE_LOST`, `LOAD_ZONE_MODE`, `CLUSTER_TRUNCATED`, `CLUSTER_CORRELATION_UNCERTAIN` / `MODE_CORRELATION_UNCERTAIN`
(never verified); then the verified statuses `MODE_ORDER_CHANGED`, `CLUSTER_SPLIT`, `CLUSTER_MERGED`, `TRACKED_CLUSTER` (critical factor is the cluster minimum),
`TRACKED`. `lab_mode_status_accepted` is the single definition of "verified identity".

**Certified factor.** The gate takes the more conservative of two conservative bounds: that of the tracked series (identity evidence licenses the use of
a convergence band) and that of the identity-free lowest-factor series (needs no correlation: by the min–max principle the lowest eigenvalue of a conforming
discretization converges from above whatever the mode shapes do). If either has no bound the gate is UNVERIFIED. The two coincide when the lowest mode is the tracked one;
they differ when a coarse level has a different, lower mode (the plate with a/b = 1.42), and the smaller bound binds.

**Validation** (`tests/test_mode_tracking.c`): a two-mode cluster 0.3 % apart rotated by 0°, 35°, 60° and 75° between four levels (single-vector MAC to the finest
mode below 0.80, capture and principal angles above 0.99); the Phase 19 parallel-neighbour case (non-orthogonal explained runner-up, not ambiguous); controls that must
fail — another family inside the window (lost), a partial overlap (capture 0.83: uncertain), two candidates with different factors (ambiguous, also when the
coarse level's own error is 20 %), a non-reciprocal best match, a coarse level that returned one mode, a cluster that fills every computed mode (truncated),
dependent vectors (rank 1, no NaN); and finite-element simply supported plates with a/b = √6 (k(2) = k(3) = 25/6 exactly), 2.42 and 2.47 (the two orders of
the pair): tracked factor within 0.6 % of the analytic minimum, conservative bound not above it, statuses `TRACKED_CLUSTER`, `CLUSTER_MERGED`, `MODE_ORDER_CHANGED`.

## Certification

The buckling factor multiplies the entire reference load pattern (perfect geometry, linear material, small prebuckling response): it is **not collapse strength**. The gate that uses the tracked factor (the more conservative of
the tracked series and the identity-free lowest-factor series, a lower bound of at least 1.5 for **both** load patterns, a tight enough band, a non-diverging sequence, an established identity) is defined once, in the
[certification policy](AUTODESIGN_CERTIFICATION_POLICY.md#i3-global-gates-and-their-numbers). The pass threshold was not loosened by any phase; the stricter requirement is the shape correlation. Mesh ladder: four
levels ending at roughly a twentieth of the narrowest plate (5, 2.5 or 1.25 mm).

## Phase 22 engineering boundaries

Explicit remote/distributed load regions, support semantics, raw/local stress
evidence, measured mode-region participation and global-to-local T10 transfer
are documented in [LOAD_BOUNDARY_SUBMODELING.md](LOAD_BOUNDARY_SUBMODELING.md).
Legacy Direct load behavior and Phase 20 cluster tracking remain available.
A load/support-dominated mode remains recorded and does not acquire an automatic
artifact exemption.
