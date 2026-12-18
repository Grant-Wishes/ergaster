# Shell stress semantics and verification

Shell stress verification answers one question: *which stress number can be trusted, and why*. A shell
result is a set of RAW element values. Everything else (recovered values, regional statistics,
percentiles, classifications) is derived from them and is named as such. Nothing derived ever replaces
the raw record, and no maximum is silently removed.

## What the shell solver reports

Each flat MITC4 element reports, at its **centroid** (one point, ξ = η = 0):

| Quantity | Symbol | Unit | Meaning |
| --- | --- | --- | --- |
| membrane resultants | Nxx, Nyy, Nxy | N/m | in-plane force per unit width, from the mid-surface strain |
| bending resultants | Mxx, Myy, Mxy | N | moment per unit width, from the curvatures (D t³/12 κ) |
| transverse shear resultants | Qx, Qy | N/m | 5/6 G t γ from the MITC4 tied shear strain |
| top / mid / bottom plane stress | σxx, σyy, σxy | Pa | σ_mid = N/t, σ_top = σ_mid + 6M/t², σ_bottom = σ_mid − 6M/t² |
| surface von Mises | σvm | Pa | plane-stress von Mises of top and bottom; the larger is `maximum_stress` |

Convention: the element frame is x = member axis, y = along the wall (from the first to the last section
node of the wall), normal = x × y. **Top is the +normal side**, bottom the −normal side. Tension is positive.
Box walls are generated with outward normals; I and channel walls use the explicit oriented wall
conventions of [Shell FEM](SHELL_FEM.md). Qx is negative for a downward load on a strip with +z normal
(`Qx = k G t (w,x + θy)`).

Not reported, and therefore never certified from a shell: transverse shear and through-thickness stress in
the von Mises value, 3D joint stress, stress at a wall junction in the corner volume, and the artificial
drilling stiffness (which is excluded from every physical recovery). The element law yields exactly the
analytic strip bending stress at the centroid (`tests/test_shell_verification.c`: 315 000 Pa top/bottom
against 315 000 Pa theory) and a constant membrane field exactly.

## RAW versus RECOVERED

* **RAW** is the element-centroid record above. All certification metrics use RAW values.
* **RECOVERED** is a per-wall, area-weighted nodal average of the raw centroid values of the elements that
  share a node *and the same wall* (`lab_shell_recover_corners`). Elements of one wall share one local
  frame, so the components are comparable; a junction node is recovered once per wall and never mixes
  frames. It exists for visualization and for the Zienkiewicz–Zhu style **recovery error indicator**
  `η = sqrt(Σ A |σ_recovered(centroid) − σ_raw|² / Σ A |σ_recovered|²)`.
* Recovery never writes into a result. `structural.result.probe` with `recovered: true` returns the four
  corner values *next to* the raw record; the indicator is a diagnostic (it decreases with refinement
  where the field is smooth: 5.9 % → 3.0 % → 1.7 % → 0.9 % for the B box support region).

## Quantities that converge, and quantities that may not

| Class | Examples | Expectation |
| --- | --- | --- |
| robust | displacement, strain energy, reactions, section (end-region) displacement, region-mean stress | converge with the mesh; verified by the ordinary refinement study |
| region statistic | maximum or percentile over an *explicit* region away from singularities | converges when the field there is smooth |
| potentially singular | peak at a sharp support, a point/nodal load, a re-entrant corner, an abrupt constraint | **not** expected to converge; classified, never forced |

A nodal point force on a plate produces a logarithmic stress singularity; a fully constrained face meeting a
free surface produces a weak power-law singularity. Their raw maxima grow with every refinement. Smoothing
them away would hide a real feature, and refining until a number "looks stable" would manufacture one.

## Explicit stress metrics (VerificationStudy)

Structural metric 10 is a stress statistic over an **explicit box** of SI metres, tested against element
centroids: component `axis` 0–2 is the normal stress n·σ·n along that global axis (worst top/bottom fibre for
shells, section fibre estimate for beams, centroid stress for T10), 3 is von Mises; statistic 0 maximum,
1 measure-weighted mean, 2 weighted percentile, **3 nominal support stress**. Metric 1 stays the global raw von
Mises peak. Every study level stores, next to the governing value: the global raw peak and its
location/origin, the region mean and 95th percentile, the region element count and the recovery indicator.

*Nominal support stress* (statistic 3) borrows the reference-region extrapolation of hot-spot-stress practice, but
with an important difference: IIW hot-spot stress extrapolates locally and keeps the structural concentration, while this
value is the **nominal** section stress at the support and deliberately removes it. The per-slab envelope of the RAW axial stress over a converged reference region (slab width = half the
mesh edge, at least four slabs) is fitted by a straight line and evaluated at the support station (the
position along the axis of the nearest node carrying a reaction). It never reads the singular value at the
clamp, it is insensitive to which element centroid happens to fall nearest a region edge (a plain maximum over
a region is not: for a linear field it carries a sawtooth of slope × element size), and for candidate B it
reproduces the beam-theory root stress within 0.2 % (40.10 to 40.18 against 40.148 MPa) at every mesh level. The fit
residual is reported; a region without a support reaction or with fewer than four slabs is an explicit error.

Related explicit metrics: 7 strain energy, 8 support reaction along an axis, 9 mass-weighted mean
displacement of the nodes inside a box (the *section displacement* of an end region).

## Classification of the governing stress metric

`lab_verification_evaluate` classifies the stress sequence (levels coarse → fine, increments `d_k`, ratio
`R = d_last/d_prev`, `tol` = the study's relative tolerance, default 2 %):

| Status | Rule |
| --- | --- |
| `CONVERGED` | same-sign increments with R ≤ 0.6, last change ≤ 1.5 tol, GCI ≤ 2.5 tol; or last change ≤ 0.25 tol; or alternating with a swing ≤ 0.5 tol and a settled robust companion |
| `HOTSPOT_SENSITIVE` | slow geometric decay 0.6 < R < 0.8, or a bounded alternation up to tol, or the maximum moves by more than twice the fine size — while the region mean has settled |
| `SINGULARITY_SUSPECTED` | same-sign increments that do not decay: R ≥ 0.8 (and previous R ≥ 0.8 when four levels exist) with a change above 0.25 tol, or a change above 2.5 tol with R ≥ 0.7. A logarithmic singularity gives R ≈ 1, a power law R > 1 |
| `UNVERIFIED` | fewer than three levels, a failed solve, fewer than 20 region elements, an unresolved wall, a large alternation, or an unsettled robust companion |

*Phase 23F.* The ratio `R` above is the one of a refinement ratio of two. When the ratios between the levels are not all equal, `R` is replaced by `2^-p`, `p` the observed order of the triplet solved with the sign kept
(`(f3 - f2) / (f2 - f1) = (h3^p - h2^p) / (h2^p - h1^p)`); a ladder with one constant ratio keeps the raw `R`. The "unresolved wall" rule (resolution on the finest level above twice the wall thickness) reads the measured
local size of the elements around a fixed line when the level has one. See [numerical verification](NUMERICAL_VERIFICATION.md) and the [certification policy](AUTODESIGN_CERTIFICATION_POLICY.md).

`SINGULARITY_SUSPECTED` caps the numerical confidence at POOR, `HOTSPOT_SENSITIVE` and `UNVERIFIED` at FAIR.
`lab_evidence_verified` is true only for a CONVERGED stress with GOOD confidence. The origin of the raw peak
(`SUPPORT`, `LOAD_INTRODUCTION`, `OTHER`: within three element edges of a supported or loaded node) is
recorded so the *right reason* for a non-converged peak is visible.

## Measured behaviour (candidate B box, web-load equivalent, 10/5/2.5/1.25 mm)

| Metric | Values (MPa) | Status |
| --- | --- | --- |
| global raw peak (support) | 42.4 → 49.8 → 60.2 → 78.9 | SINGULARITY_SUSPECTED, origin SUPPORT |
| support-band maximum, x ≤ 15 mm | 45.7 → 53.7 → 65.1 → 78.9 | SINGULARITY_SUSPECTED |
| support-band **mean** | 29.4 → 29.9 → 29.8 → 29.7 | CONVERGED |
| free-field maximum, 15 mm ≤ x ≤ L − depth | 38.3 → 37.4 → 37.7 | CONVERGED (beam theory at the same station 37.5); sawtooth from the region edge |
| **nominal support stress** (fit of x ∈ [D, L − D], statistic 3) | 40.095 → 40.159 → 40.182 | CONVERGED, GOOD; beam-theory root 40.148 (A box: 73.37 → 74.05 → 74.22, theory 73.77) |
| direct nodal tip loading, raw peak | 102.0 → 135.4 → 165.0 | SINGULARITY_SUSPECTED, origin LOAD_INTRODUCTION |

The Phase 18 conclusion that the shell stress failed to converge *at the clamp* was incomplete: with the
original equal-share nodal tip load the maximum was at the **tip**, a point-load singularity on the flange.
With a statically equivalent load the maximum moves to the support, where the idealized rigid clamp is again
a (weak) singularity. The converged, physically meaningful numbers are the free-field maximum and the
support-band mean.

## Certification policy for stress

AutoDesign certifies the **nominal support stress**, never the global raw peak:

* reference region x ∈ [D, L − D] (D = largest section dimension; both Saint-Venant zones excluded), statistic 3,
  both load cases;
* a CONVERGED metric certifies with a conservative bound `fine + max(2|last change|, GCI)`; a
  HOTSPOT_SENSITIVE metric certifies only through the geometric tail bound `1.25 |d| R/(1−R)` and is marked
  `HOTSPOT_BOUNDED`; SINGULARITY_SUSPECTED and UNVERIFIED never certify;
* the global raw peak, the support-band mean (x ≤ 0.25 D) and the strain energy are reported with status and
  origin and are flagged `certified: false`;
* the support zone x ∈ [0, D] and the load-introduction zone x ∈ [L − D, L] are declared **not certified**: the
  local stress there is set by the real clamp and fitting, which this analysis does not model. A nominal stress
  below the allowable does not prove the clamp or the load fitting.

Why not the support-band mean or the free-field maximum starting at 0.25 D? For the thin candidate C the
support-band mean is itself slightly singular (116.1 → 116.3 → 118.6 MPa, increment ratio 11.7) and a free-field
region starting at 0.25 D still contains the clamp boundary layer (the mean changes 1.9 % at the finest level
while the same mean over x ∈ [60, 190] mm is monotone: 28.86, 29.62, 29.66, 29.67 MPa). The disturbance
extends about one section depth from the clamp, like the load-introduction zone.

### Declared limits of the nominal support stress

* **Linear moment.** The fit is a straight line, exact for a tip load. A distributed load (self-weight, inertia) makes the
  moment quadratic and a linear extrapolation under-estimates the support value (≈ 20 % for a uniform load fitted over
  0.1 L–0.9 L). The relative RMS misfit of the fit is stored per level (`fit_residual`); above 3 % the stress metric is
  `UNVERIFIED`. Distributed loads need a quadratic reference fit before this metric is applicable.
* **Prismatic reference.** Section changes, doublers, holes or taper inside [0, D] are not seen by the extrapolation.
* **Combined stress.** The metric is the normal stress along the member. AutoDesign combines it with the nominal shear of the
  shear-carrying walls, `sqrt(σ² + 3τ²)` (the two maxima do not coincide, so this is conservative); torsion is not present in
  the two load cases.
* **Support detail.** Shear lag, restrained warping and the clamp concentration are excluded by design. The reported support-band
  mean is a diagnostic of the idealization, not a stress concentration factor, and no support or load detail is certified.

## Phase 22 engineering boundaries

Explicit remote/distributed load regions, support semantics, raw/local stress
evidence, measured mode-region participation and global-to-local T10 transfer
are documented in [LOAD_BOUNDARY_SUBMODELING.md](LOAD_BOUNDARY_SUBMODELING.md).
Legacy Direct load behavior and Phase 20 cluster tracking remain available.
A load/support-dominated mode remains recorded and does not acquire an automatic
artifact exemption.
