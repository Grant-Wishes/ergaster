# Structural sections

Section is a material-independent project record. Local y spans width and local z spans height. Dimensions are SI. Rectangle, box, symmetric I, and channel have exact sharp-corner area, centroid and centroidal Iy/Iz from composite rectangles. The channel centroid is offset toward its web. All four have centroidal principal y/z axes because each is symmetric about the horizontal mid-plane.

Each dimension can use a literal or a stable CAD length-parameter reference. A reference takes precedence and must evaluate to a positive valid dimension. Section and CAD can therefore share one design-variable definition without maintaining separate beam/shell parameter sets.

Rectangle torsion uses the converged odd-term Saint-Venant series. Box torsion uses the single-cell thin-wall Bredt approximation `J=4 Am² / integral(ds/t)`. I/channel torsion uses the thin open-wall approximation `sum(b t³)/3`. Open-section warping is not modeled **in the beam element** (the section record carries analytic thin-wall shear-centre and warping-constant references, see the end of this page). The reported approximation flag distinguishes these assumptions; torsion values are not exact for arbitrary thick-walled open sections.

Shear areas use explicit 5/6 rectangular-wall corrections: rectangle 5A/6; box two flange/web areas; I/channel two flanges for y shear and the web for z shear. These are engineering approximations, not an independently solved shear-stress distribution. Local joints and eccentric channel loading need shell/solid assessment.

`lab_section_properties` validates dimensions and computes area A (m²), Iy/Iz/J (m⁴), effective shear areas (m²), centroid offsets, and stress-recovery extrema. There is no arbitrary-section mesher or external section library.

Phase 20: for the I and channel families `lab_section_properties` also returns the thin-wall **shear-centre offset** from the centroid (`sc_y`, `sc_z`; zero for the doubly symmetric I, 20.3 mm outside the web for the 30 × 40 × 3 × 3 mm channel) and the **warping constant** `cw`, closed forms on the wall midlines (`cw = t_f b_f³ h²/24` for the I,
`t_f h² b³/12 · (3 b t_f + 2 h t_w)/(6 b t_f + h t_w)` for the channel; `e = 3 b² t_f/(h t_w + 6 b t_f)` from the web midline), validated in `tests/test_open_section.c` against an independent derivation. They are an analytic reference
(`warping_model = 1`, `structural.section.properties.open_section`) for explaining Beam-versus-Shell differences ([Open-section fidelity](OPEN_SECTION_FIDELITY.md)); the beam element still has its axis on the centroid and Saint-Venant torsion only.


For the symmetric I, W and H are outer dimensions, tw is web thickness and tf is flange thickness. With c=H−2tf, `A=2 W tf+tw c`, `Iy=[W H³−(W−tw)c³]/12`, `Iz=[2 tf W³+c tw³]/12`. Both centroid coordinates and Iyz vanish. Phase 23B shell regions use this identical material partition, with explicit reference-line offsets; beam section equations are unchanged.
