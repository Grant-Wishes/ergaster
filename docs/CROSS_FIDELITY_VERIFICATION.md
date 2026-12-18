# Cross-fidelity verification: Beam, Shell and T10 on one design revision

Beam, shell and solid models answer different questions. A cross-fidelity comparison is therefore never a
single percentage: it is a set of quantities, each compared pairwise with declared allowances and a stated
cause. `structural.fidelity.compare` (`src/structural/cross_fidelity.c`) implements this for three frozen
results of **one** design revision. No correction factor is applied anywhere.

## Equivalence comes first

A response difference means nothing until the models describe the same object under the same loading.
The comparison classifies these preconditions before any response:

| Precondition | Compared | Declared allowance |
| --- | --- | --- |
| mass | each result's integrated mass | roundoff; an I section's shell overlap `tw·tf` is `EXPECTED_MODEL_DIFFERENCE` |
| centroid, second moments | beam: analytic section in the global frame; shell: exact thin-wall midsurface integral including the thickness term; solid: exact tetrahedron integral `V/20(Σz² + (Σz)²)` | **the declared idealization** (below): `|ideal − exact|`, computed analytically from the wall midlines of the explicit idealization, not a percentage |
| applied resultant | sum of nodal loads along the axis | 1e-8 relative |
| support reaction | sum of nodal reactions along the axis | 1e-6 relative |

### The declared idealization (Phase 20)

The shell models a section by its wall midlines (`lab_reduced_walls`): the web of an I section runs to the flange midlines and overlaps them, the box
corners are missing, the channel junction counts the web half thickness twice. Beam and T10 represent the sharp-corner section. The difference is
deterministic, so the allowance is **computed**, not chosen: the comparison evaluates the walls analytically (area, centroid, both second moments with
the thickness term, independent of the mesh) and allows `|ideal − exact|` (+0.1 % and 1e-6). A mesh that differs from its own declared walls exceeds it
and is `IDEALIZATION_MISMATCH`. Phase 19 used `2 (t/ℓ)²`, a corner term that is right for a box (−0.059 % for candidate B) and wrong for an I section
(+3.08 % about y for 40 × 40 × 3 × 3 mm, junction overlap) where it would have declared a mismatch. The mass row uses the same area ratio
(box and channel exact).

**Phase 24B (0.2): the I section is declared with its physical clear web.** Since commit `14cad5a` the shell draws the web of an I section between the flanges, `H − 2 tf` long, with work-conjugate
offsets, so the mesh IS the sharp-corner section (shell, Beam and T10 agree to 1e-14). The declared walls of this comparison had stayed on the old flange-midline web (+3.08 % inertia, +2.63 %
mass for 40 × 40 × 3 × 3 mm), so the allowance of the I rows was a stale 1.3–1.8 % that would have excused a real 3 % error of the shell. `lab_reduced_clear_web` / `lab_reduced_clear_web_z`
(`reduced_mesh.c`) are now the single definition of that web: the mesh builder and `declared()` both ask them, so the walls that are declared are the walls that are drawn. For the I section the allowance
of mass and both second moments is now round-off (1e-9 … 1e-6). Impact measured on the four audited designs (`box-291f30f1`, `box-85b1431c`, `ibeam-22be8333`, `ibeam-f77f7cc9`, both load cases, Beam / Shell F3 / T10 F4,
276 pairs): no classification changed, no precondition flag changed, observed differences identical to the last digit; only 24 allowances (I-beam mass and second moments) are tighter. Report:
[PHASE24B_REPORT.md](PHASE24B_REPORT.md).

A violated precondition is `IDEALIZATION_MISMATCH` and every response difference is then attributed to it
rather than reported as an unexplained model difference. The shell midsurface of a box with outer W×H and wall
t lies at (W − tw)×(H − tf), the thickness expansion is explicit, and the section area and mass are exact; the
thin-wall inertia differs from the exact sharp-corner box by a second-order corner term (−0.72 % for the 40×30×3
box, −0.059 % for candidate B).

## Classes

| Class | Meaning |
| --- | --- |
| `AGREEMENT` | within 0.5 % |
| `DISCRETIZATION_DIFFERENCE` | within the summed mesh allowance of the two models (shell 1 %, T10 2 %, 6 % when its elements exceed twice the wall thickness; stress 3 % / 8 %) |
| `EXPECTED_MODEL_DIFFERENCE` | within a documented idealization allowance: beam shear (the 5/6 wall-area correction is ±20 % of the shear compliance), the **declared** idealization difference of the section (below) |
| `IDEALIZATION_MISMATCH` | a precondition above is violated |
| `UNEXPLAINED` | larger than every declared allowance with the preconditions satisfied |
| `NOT_APPLICABLE` | not meaningful for the pair (buckling of a transversely loaded beam; T10 stress when its elements exceed twice the wall thickness; wall time; a beam mode above the computed shell spectrum) |
| `EXPECTED_OPEN_SECTION_BEAM_LIMITATION` | (Phase 20, I and channel) the Beam omits warping torsion and shear-centre kinematics and the difference is **explained by the closed-form Vlasov model**: not a candidate failure, never a certificate (see [Open sections](#open-sections-phase-20)) |

## The Phase 18 discrepancy of candidate B

Phase 18 reported B (W 51.8963, H 59.7784, tw 1.41402, tf 1.6367 mm, L 250 mm, 1000 N) as beam 0.478 mm, T10
0.513 mm and shell 0.960 mm, with shell peak stress growing 102 → 136 MPa under refinement, and left it
unexplained. Source, found by measurement of the end-section nodes:

1. The tip force was split into **equal shares over the end nodes**. About half of it fell on the 52 mm wide
   flanges as out-of-plane point loads. The web nodes at the neutral axis moved 0.465 mm (beam −2.6 %), the
   flange centre moved 0.96 mm: the reported "maximum displacement" was local flange bowing.
2. Under each point load the shell's transverse flange bending stress has a logarithmic singularity: the
   maximum, −94 MPa at 10 mm and −107 MPa at 5 mm, sat in the last element row **at the tip**, not at the
   clamp as Phase 18 inferred. Refinement could not make it converge.
3. T10 with 15 mm elements on a 1.4–1.6 mm wall has one layer across the thickness and cannot represent the
   flange bowing at all, so it "agreed" with the beam; at 10 mm it already moved to 0.586 mm. Its rise toward
   the shell value was the same effect appearing as the mesh resolved the flange.
4. Geometry and mass were never the cause: shell and beam mass agree to 1e-9, the shell midsurface
   dimensions and thickness are exact, and the section inertias agree to 0.06 %.

Equivalent loading removes all of it: the resultant is applied as a uniform traction on the walls that carry
the shear in the load direction (load type 6, box selector 4), the response is the mass-weighted section
displacement (not the local maximum), and the stress is a region statistic.

| Revision B, 1000 N | Beam | Shell 5 mm | T10 15 mm |
| --- | --- | --- | --- |
| Phase 18 (maximum displacement, vertical / lateral, mm) | 0.4779 / 0.6074 | 0.9592 / 1.4490 | 0.5128 / 0.6815 |
| Phase 18 loading, section displacement (mm) | 0.4779 / 0.6074 | 0.6215 / 0.8550 | 0.4727 / 0.6114 |
| **Equivalent loading, section displacement (mm)** | **0.4779 / 0.6074** | **0.4685 / 0.6057** | **0.4606 / 0.5957** |
| Equivalent loading, maximum displacement (mm) | 0.4779 / 0.6074 | 0.4743 / 0.6117 | 0.4669 / 0.6019 |

Vertical: shell − beam −1.98 % (`EXPECTED_MODEL_DIFFERENCE`: the beam's 5/6 shear factor; with the full web
area the beam would give 0.4658 mm, 0.6 % from the shell), solid − shell −1.67 % (`DISCRETIZATION_DIFFERENCE`),
solid − beam −3.62 %. Lateral: shell − beam −0.28 % `AGREEMENT`, solid − shell −1.65 %. Energy follows the same
classes; the free-field axial stress agrees with beam theory within 3.6 % (shell) and T10 stress is withheld
because its element edge is more than ten times the wall thickness. Equivalence preconditions: all satisfied,
zero `IDEALIZATION_MISMATCH`, zero `UNEXPLAINED` (`docs/evidence/phase19-candidate-b.json`).

## Open sections (Phase 20)

The reduced Beam is a 6-DOF Timoshenko element on the **centroid axis** with Saint-Venant torsion. It has no shear-centre kinematics, no warping and no
bending-torsion coupling. For an I or channel section (`lab_section_properties` returns the thin-wall shear centre and warping constant `Cw`; the beam
element does not use them) the comparison therefore carries a closed-form Vlasov reference that **explains** a Beam difference and never corrects one
(`open_section` block of `structural.fidelity.compare`):

* **Load line.** Row `load_torque_about_shear_centre`: the torque of each model's nodal loads about the shear-centre axis. The Beam receives the resultant on its
  centroid axis; shell and solid receive the stated traction on the loaded walls. For a doubly symmetric I and for the lateral load of a channel (line of action on
  the symmetry axis) it is zero in all models. For the web load of a channel it is `F e` (11.7 N·m for the 30 × 40 × 3 mm channel) in shell and solid and `F (y_c − y_sc)`
  in the Beam: the difference is `EXPECTED_OPEN_SECTION_BEAM_LIMITATION`, a statement about how the models receive the load, not an error.
* **Displacement.** A torque `T` about the shear centre twists a clamped-warping-restrained cantilever by `θ = T (L − a tanh(L/a)) / (G J)`, `a = √(E Cw / (G J))`, and the section
  centroid moves by `θ (y_c − y_sc)` along the load axis (`δz = θ (y_c − y_sc)`, `δy = −θ (z_c − z_sc)`). If the Shell-versus-Beam difference was UNEXPLAINED and
  `|observed − predicted| ≤ 15 % |predicted| + allowances`, the row (and the energy, and the stress rows when the shell value exceeds the beam's: restrained-warping normal stress)
  is `EXPECTED_OPEN_SECTION_BEAM_LIMITATION`. The 15 % is an evidence value, not a tuning: over the 12 channel designs of
  [phase20-open-section-matrix.json](evidence/phase20-open-section-matrix.json) the shell shows 0.894–1.052 of the predicted twist displacement (maximum deviation 10.6 %,
  the Vlasov model is a rigid-section closed form and the shell distorts the section). The prediction is reported (`twist_displacement_at_centroid_m`,
  `observed_over_predicted`), never added to a result.
* **Modes.** Pass `beam_modal` and `shell_modal` (modal results of the same revision). The beam mode is expanded on the shell's canonical wall grid with rigid-section
  kinematics `u(P) = u_axis + θ × (P − axis point)` and correlated with each shell mode by the MAC; a pair needs MAC ≥ 0.80. Eigenvalue index is not mode identity: the first beam
  mode of an I section is Saint-Venant torsion (282 Hz for 40 × 40 × 3 × 3 mm) and the first shell mode is lateral bending (427 Hz); the beam mode pairs with the shell
  torsion mode (546 Hz), which restrained warping stiffens (uncoupled Vlasov 568 Hz, −3.8 %). A beam mode **without** a shape partner is `EXPECTED_OPEN_SECTION_BEAM_LIMITATION`
  only if the closed form predicts a shell mode within 15 % of the right frequency: torsion with warping for the I section; the lower of the coupled bending-torsion pair
  `(1 − d²/r0²) ω⁴ − (ω_b² + ω_t²) ω² + ω_b² ω_t² = 0` for the first torsion-dominated mode of a channel (330.2 Hz against the shell's 322.7 Hz), the upper one for its bending mode.
  A beam mode whose frequency (or predicted counterpart) is above the computed shell spectrum is `NOT_APPLICABLE`; anything else stays `UNEXPLAINED` (for example the lateral
  bending of a tall thin-web channel when the shell has web-local modes below it).
* **Sampling, not physics.** Three terms keep the stress and compliance rows honest without hiding anything: the beam recovers its larger element-end fibre stress and reports the element centroid (the maxima of a
  tip-loaded cantilever are compared at the stations they were taken), the largest element-centroid stress of a flange in lateral bending sits half an element inside the extreme fibre
  (`(h/2)/y_max`), and a membrane flange carries its stress at the midsurface (`t_f/H`); the bilinear membrane over-stiffens in-plane bending by `0.45/n²` with n elements across the wall (fitted to the F2/F3 pairs of the matrix).

Over the 24 deterministic designs (12 I, 12 channel; Beam, Shell 10 mm adaptive, Shell 5 mm) the vertical section displacement of the shell against the beam is −9.4 % to −2.7 % for the I section (declared idealization plus shear) and
+36 % to +242 % for the channel (the twist); lateral −5.0 % to −1.0 % (I) and −2.0 % to +1.0 % (channel). The equivalence preconditions are satisfied for all 48 comparisons, there are no
`IDEALIZATION_MISMATCH` and one `UNEXPLAINED` mode pair (the lateral bending of the 30 × 70 × 1.4 × 1.4 mm channel, whose shell has web-local modes below it).

## Where Shell and T10 should not agree closely

* **Load introduction.** A force on a thin wall is a point-load singularity in a plate and a Boussinesq
  singularity in a solid: its peak stress and the local displacement beneath it do not converge in either model.
  T10 is not automatically "truth" there. Only a stated traction on stated walls is comparable.
* **Support.** A fully constrained face meeting free surfaces is a weak singularity in all three models; shell
  and solid peaks differ and both grow with refinement. The support-band mean converges.
* **Corners and junctions.** The shell has no corner volume; its inertia misses a second-order term and its
  stress at a junction is a plate-theory value.
* **Through-thickness effects.** Shell von Mises excludes transverse shear and through-thickness stress.
* **Open sections and the load line.** The reduced beam receives the resultant on its axis; shell and solid receive it
  as a traction on the web, which for a channel does not pass through the shear centre. The shell therefore twists
  (reference channel 30 × 40 × 3 mm: end-section mean vertical displacement 2.44 mm and 3.79 mm at the flange tip,
  against 1.17 mm for the beam), while the lateral case, loaded through the flanges, agrees within 0.4 %
  (3.03 / 3.02 mm). Phase 20 explains this quantitatively (the Vlasov twist predicts 2.443 mm, see [Open sections](#open-sections-phase-20)) and classifies it
  `EXPECTED_OPEN_SECTION_BEAM_LIMITATION`; the beam stays advisory for open sections and the shell decides. The box and the doubly symmetric I section are unaffected.
* **Unresolved walls.** A solid whose element edge exceeds 2.5 times the mean wall thickness (2V/S) raises
  `SOLID_THIN_WALL_UNRESOLVED`; its displacement is a cross-check only.

Certification therefore compares section displacement, energy, free-field region stress, tracked modes and
tracked buckling factors — the quantities each model can legitimately answer — and declares the rest
not certified.
