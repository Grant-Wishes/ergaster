# Open-section fidelity: I and channel booms

Closed boxes are well served by the reduced beam: it is a validated strong cheap predictor and the shell chain certifies. Open thin-walled sections are not: the
reduced beam omits the physics that decides their stiffness, their lowest modes and, for a channel, the sign of the margin. This document records what the beam captures
and omits, how that was quantified against the shell on a deterministic matrix, the screening level (Shell F2) that replaces the beam for these families, and the declared limits.

## 1. What the reduced beam is

A two-node 3D Timoshenko element, six DOF per node, closed-form frame stiffness (axial EA/L, **Saint-Venant** torsion GJ/L, two bending/shear planes with the 5/6 wall-area shear factor),
consistent mass with rotary inertia, nodes on the **centroid axis**, loads at the node on that axis. For the I and channel sections `J = Σ b t³ / 3`.

| The beam captures | The beam omits |
| --- | --- |
| area, mass, centroid; Iy, Iz about the centroidal principal axes (sharp-corner composite rectangles, exact) | **warping torsion**: restrained warping at the clamp raises the torsional stiffness; the beam has Saint-Venant torsion only |
| bending and shear flexibility under a load through the shear centre (both I load cases, the lateral channel load) | **shear-centre kinematics**: a load that misses the shear centre twists the section; the beam applies the resultant on its centroid axis |
| uncoupled bending modes (I: both; channel: lateral) | **bending-torsion coupling** of the monosymmetric channel (shear centre and centroid differ by 20 mm for 30 × 40 × 3 mm) |
| nominal bending stress under a load through the shear centre | the restrained-warping (bimoment) normal stress; local flange/web plate behaviour; section distortion |

Reference axes, stated once: the **section frame** is y across the width, z across the height (`structural.idealization` `ay`, `yy`); I and channel are symmetric about the horizontal mid-plane, so the
centroidal axes are principal for both; the I is also symmetric about the vertical, the **channel is monosymmetric** (web at the low-y face, flanges toward +y); the **centroid** is the beam axis; the
**shear centre** of the I is the centroid, that of the channel lies outside the web at `e = 3 b² t_f / (h t_w + 6 b t_f)` from the web midline (11.7 mm for 30 × 40 × 3 × 3 mm, b = b_f − t_w/2, h = H − t_f), 20.3 mm from the centroid.
The tip load of AutoDesign acts on the web (vertical) and the flanges (lateral); the vertical load of the channel therefore acts 11.7 mm from the shear centre. **Loads are not moved to make the beam match
the shell**: both receive the same resultant, the comparison reports the torque of each model about the shear centre and classifies the difference.

Shear-centre support: **YES in the section record** (thin-wall closed forms for the I and the channel, `lab_section_properties`: `sc_y`, `sc_z`, `cw`; `structural.section.properties` `open_section`),
**NO in the beam element** (`used_by_beam_element: false`, `beam_element_models_warping: false`). A seven-DOF Vlasov beam was not built: the evidence below does not need it (the shell is cheap enough to screen with, 57 ms per static pair at 10 mm),
and a beam with warping would still not represent distortion or the coupled-mode local effects.

## 2. Section property validation

`tests/test_open_section.c` against an independent derivation (`tools/autodesign/vlasov.py`, closed forms on the wall midlines, pure Python): for the I 40 × 40 × 3 × 3 mm A = 342 mm², Iy = 92 146 mm⁴, Iz = 32 076.5 mm⁴,
J = 1026 mm⁴, `Cw = t_f b_f³ h² / 24 = 1.0952e-11 m⁶`, shear centre at the centroid; for the channel 30 × 40 × 3 × 3 mm A = 282 mm², Iz = 25 442 mm⁴ about the centroid 10.117 mm from the web face, J = 846 mm⁴,
`Cw = 6.0754e-12 m⁶`, shear centre 20.332 mm from the centroid outside the web. `tests/test_reduced_elements.c` (area, inertias, J, shear areas, invalid dimensions) and the Phase 18 beam validations (modal 0.082 %, Euler 0.026 %) are unchanged.
The thin-wall closed forms are valid for `t ≪ b`; the matrix runs t up to 6 mm on 15–60 mm sections and the Vlasov twist stays within 11 % of the shell there.

Cantilever torsion with restrained root warping (`lab_open_section_torsion`): `a = √(E Cw/(G J))`, tip twist per torque `(L − a tanh(L/a))/(G J)`, torsion frequencies from
`E Cw θ'''' − G J θ'' − ρ I_p ω² θ = 0` with `θ(0) = θ'(0) = 0`, `θ''(L) = 0`, `G J θ'(L) − E Cw θ'''(L) = 0` (four roots by bracketing and bisection), and for the channel the two coupled
frequencies of the two-mode estimate `(1 − d²/r0²) ω⁴ − (ω_b² + ω_t²) ω² + ω_b² ω_t² = 0`. I 40 × 40 × 3 × 3 mm, L = 250 mm: a = 168.5 mm (L/a = 1.48), Saint-Venant torsion **281.7 Hz** (= the beam's first mode), with warping **567.8 Hz**.

## 3. The deterministic Beam / Shell matrix

`tools/autodesign/open_section_matrix.py` (evidence: [phase20-open-section-matrix.json](evidence/phase20-open-section-matrix.json)): 12 I and 12 channel designs from thick-ish (t = 6 mm) to very thin (1.2 mm), narrow and wide flanges, short and tall webs,
each with the Beam (F1, 25 mm), Shell F2 (family mesh), Shell F3 (5 mm), vertical (web) and lateral (flange) 1000 N tip load, four modes, and the classified `structural.fidelity.compare` (beam against F3, with modal pairing).

| Quantity (shell F3 against beam) | I section | Channel | Cause |
| --- | --- | --- | --- |
| vertical section displacement | −9.4 % to −2.7 % | **+36 % to +242 %** | I: declared idealization (junction overlap raises the shell inertia by 0.9–7.5 %) plus the 5/6 shear factor. Channel: the web load misses the shear centre and the section twists; Vlasov predicts 0.894–1.052 of the observed twist displacement |
| lateral section displacement | −5.0 % to −1.0 % | −2.0 % to +1.0 % | bilinear membrane over-stiffness of the flange in in-plane bending (0.45/n², n elements across the flange) |
| first frequency (shell over beam) | −2 % to **+413 %** | 0 % to **+314 %** | the beam's first mode is Saint-Venant torsion in 10 of 12 designs of each family; the shell's first mode is lateral bending (I) or the coupled bending-torsion mode (channel) |
| torque about the shear centre | 0 in all models | beam 20.3 N·m, shell/solid 11.7 N·m (30 × 40 × 3 × 3) | load line (see §1) |

The beam errs **in both directions** for open sections: I-beam 282 Hz against a shell 427 Hz (the beam would have rejected a design that passes), channel lhs5 411 Hz / 1.26 mm against 334 Hz / 2.21 mm (the beam would have accepted a design that fails).
Preconditions (mass, centroid, both second moments, resultant, reaction) are satisfied in all 48 comparisons; there is no `IDEALIZATION_MISMATCH`; classification and its evidence are in
[Cross-fidelity verification](CROSS_FIDELITY_VERIFICATION.md#open-sections-phase-20). Of the 96 beam modes considered (four per design), 28 are explained open-section limitations, 31 pair with a shell mode within the ordinary allowances,
36 lie above the computed shell spectrum (not claimed) and one is unexplained (the lateral bending of the 30 × 70 × 1.4 × 1.4 mm channel, below which the shell has web-local modes).

**Role of the beam for I and channel: ADVISORY.** Mass, ranking, uncoupled bending, cheap orientation. It does not reject, promote or certify, and a beam/shell disagreement is not a failure of the candidate when it is
`EXPECTED_OPEN_SECTION_BEAM_LIMITATION`. The box keeps the beam as a screening model (validated). See [AutoDesign fidelity](AUTODESIGN_FIDELITY.md#family-policy).

## 4. Shell F2: definition, accuracy, promotion

**Definition.** MITC4 shell; the element size follows the section: `h = min(10 mm, max(2.5 mm, min(flange width, depth)/6))`, i.e. six elements across the narrower of the flange and the web, because in-plane bending of
a wall with the bilinear membrane over-stiffens by about `0.45/n²` (n = 2 across a 15 mm flange with the fixed 10 mm mesh made the lateral displacement 12 % too small and the lateral stress 41 % too small). Deterministic, CPU
reference, AUTO backend (CUDA for eigenproblems from 8 000 DOFs). Static pair + three modes: 0.5–1.5 s.

**Error against the finest static shell level of the certification ladder** (2.5 mm), 46 designs per family (fixed-seed Latin hypercube + feasible corners of the design box), signed relative errors, split-conformal α = 0.1
(order statistic 43 of 46); [phase20-f2-calibration.json](evidence/phase20-f2-calibration.json):

| Quantity | I: range of (F2 − ref)/ref | I: pessimism / optimism | Channel: range | Channel: pessimism / optimism |
| --- | --- | --- | --- | --- |
| section displacement, vertical | −1.17 % … 0 | 0 / 0.48 % | −1.83 % … +0.01 % | 0.01 % / 1.67 % |
| section displacement, lateral | −1.60 % … 0 | 0 / 1.46 % | −1.36 % … 0 | 0 / 0.95 % |
| nominal support stress, vertical | −0.75 % … 0 | 0 / 0.29 % | −10.4 % … +4.5 % | 4.5 % / 8.8 % |
| nominal support stress, lateral | −14.2 % … 0 | 0 / 14.1 % | −12.7 % … 0 | 0 / 10.3 % |
| first frequency (lowest of 3) | 0 … +1.33 % | 0 / 0.77 % | 0 … +0.98 % | 0 / 0.80 % |

"Pessimism" is how much F2 can be *worse* than the reference (displacement and stress higher, frequency lower) and it is taken as the larger of the conformal quantile and the largest value seen; "optimism" is how much F2 can be *better*.
F2 is stiff by construction (it is the coarse member of a convergent sequence), so it is optimistic in almost every design: a violation at F2 is a violation of the refined model. Half of the designs calibrate and half audit the bands:
the half-set bands cover 78–96 % of the held-out errors (nominal 90 %, standard error about 6 % with 23 points); Phase 21 validated them on 334 held-out designs and froze them ([AUTODESIGN_CALIBRATION](AUTODESIGN_CALIBRATION.md)): no miss on the side that decides rejections. Buckling is **not** calibrated and never rejects: the single-solve lowest factor at the F2 mesh against 2.5 mm
differs by −4.5 % … +6.2 % (Phase 21: 24 single-solve comparisons per family and set, generic and optimiser-like; the Phase 20 range of −5 … +15 % came from 12 values), and a coarse level can follow a different mode.

**Promotion** ([AUTODESIGN_FIDELITY](AUTODESIGN_FIDELITY.md#screening-and-promotion-open-sections)): `REJECT_F2` only for a violation that survives the calibrated pessimism, with the quantity named; `PROMOTE_LIKELY` if every quantity passes after the
optimism is applied against it; `PROMOTE_UNCERTAIN` otherwise; ranking by class then mass; F2 never certifies; promoted-and-certified candidates are audited against the bands.

## 5. Certification of open sections

The shell chain of the box applies unchanged (three-level refinement of the section displacement and of the nominal support stress for both load cases, tracked modal, tracked buckling with cluster identity),
with these family-specific points:

* **Torsion enters the displacement gate** through the shell: a channel whose web load twists it is judged on the shell displacement that includes the twist (the reference channel fails at 2.46 mm against 2 mm, correctly).
* **Stress.** The governing metric is the same nominal support stress (RAW slab envelope, straight-line extrapolation to the support) combined with the nominal shear; the raw peak, the support-band mean and the recovered
  indicator are reported separately. The restrained-warping stress of a twisted channel is not linear in x; the fit residual (> 3 % is UNVERIFIED) decides whether the metric is applicable, and the junction peaks stay
  `SINGULARITY_SUSPECTED`/uncertified. Semantic regions are reported (`certification.region_report`, an exact partition of the free-field elements: `web`, `flange_top`, `flange_bottom`; box: `web_a`, `web_b`, `flange_top`, `flange_bottom`), each with its nominal support stress, RAW maximum and mean for both load cases
  ([phase20-regions.json](evidence/phase20-regions.json); I lhs14, vertical: flanges 43.2 MPa, web 36.0 MPa; lateral: flanges 128.1 MPa, web 7.3 MPa; channel lhs2, lateral: flanges 82.5 MPa, web 48.8 MPa). They explain which wall governs; they certify nothing.
* **Buckling clusters.** The long flange outstands (and, in other sections, webs) have clusters of 2–4 modes within 1–5 % (I-beam reference: vertical modes are flange-outstand buckles at different axial positions, lateral modes the outstands of the compressed half-flanges) (§ in [Buckling verification](BUCKLING_VERIFICATION.md#clusters-nearly-degenerate-modes-phase-20));
  the I-beam of Phase 19 that was UNVERIFIED is now TRACKED (vertical: 32.118 → 30.708 → 30.141 → 29.953, match to the previous level 1.000, 0.997, 0.999, 0.928) and its lateral case `TRACKED_CLUSTER` (15.589 → 14.989 → 14.722 → 14.609, cluster of 2, window 1.5 %).
  The Phase 19 ambiguity came from the runner-up (MAC 0.86) being an explained, non-orthogonal neighbour, not from a mode switch or a poor mapping.
* **T10** is selective for these families (§ policy): final candidate, local 3D check, model calibration; the thin-wall solid keeps `SOLID_THIN_WALL_UNRESOLVED` and is judged on displacement and equivalence only.

## 6. Limitations

* The Vlasov model is a closed form for the **I and channel with uniform wall thickness on the midlines**; it explains a difference, it is not a design formula, and it never enters a result, a band or a verdict. It is rigid-section (no distortion), so it over-predicts the twist by up to about 11 %.
* The coupled bending-torsion estimate is a two-mode merger of the uncoupled cantilever frequencies (a few percent for thin sections, 12 % for t = 6 mm).
* The restrained-warping normal stress is neither in the beam nor estimated; the stress rows say so.
* Section distortion and web-local modes are shell physics the beam cannot show; a beam mode they displace stays `UNEXPLAINED` rather than being forced into a class.
* The allowances `0.45/n²`, the 15 % twist and torsion tolerances are evidence values from the matrix (§3, §4), valid for the design box of the matrix (flange 15–60 mm, depth 20–70 mm, walls 1.2–6 mm, L = 250 mm).
* Lateral-torsional buckling (global) is outside the linear local-buckling model of the boom load cases; the lateral load acts through the shear centre and the vertical I load is stable at the factors seen (30 and above).
