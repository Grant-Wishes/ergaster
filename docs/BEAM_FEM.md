# 3D beam FEM

Beam is an explicit structural study idealization (`idealization=1`). It uses a dedicated two-node line mesh with six global DOFs per node: `ux uy uz rx ry rz`. Translation is in metres and rotation in radians. The reference CAD remains authoritative; section and centerline are an explicitly declared engineering idealization.

The local x axis follows the member, y follows the supplied section orientation after orthogonal projection, and z is x cross y. A nearly parallel orientation is rejected. The stiffness is the closed-form, two-node Timoshenko frame element: axial EA/L, Saint-Venant torsion GJ/L, and two bending/shear planes with `phi = 12 EI/(G As L²)`. It approaches Euler–Bernoulli bending as phi tends to zero without the locking of equal-order fully integrated displacement/rotation interpolation. G is derived from the existing isotropic material, `E/[2(1+nu)]`.

Mass uses consistent linear interpolation of translation and section rotary inertia. This is an explicit Timoshenko kinetic-energy approximation, not a Hermite Euler–Bernoulli consistent mass. Modal results require element-length refinement. The existing block subspace eigensolver and Phase 17 SPD strategy own the numerical solution.

Loads include total nodal force, total nodal moment, uniform global line load (N/m), and gravity. Uniform line loads include consistent end moments. Constraints use the existing structural masks: translations 1/2/4 and rotations 8/16/32. Plane, point, region, and idealization start/end selection are supported. A solid facet is not silently converted to a line load. Uniform/spatial thermal loads are currently rejected for reduced models.

Beam recovery reports local nodal actions at both ends in order Fx,Fy,Fz,Mx,My,Mz (N and Nm). These are forces exerted by the element at its nodes; the end signs differ under uniform tension. Normal-stress estimates combine axial force and bending moments about centroidal section axes. Local connections, stress concentrations, constrained warping, shear-center coupling in channels, and transverse/torsional stress certification are outside this model.

`make test-reduced-structural` covers axial loading, slender/deep Timoshenko bending, Saint-Venant torsion, uniform line loading, modal frequency, and Euler-column buckling. Slender frequency is compared with `1.8751040687²/(2 pi L²) sqrt(EI/rho A)`. See the Phase 18 report for recorded errors and cross-model applicability.

Formulation background: [TU Delft Timoshenko beam equations and locking](https://teachbooks.tudelft.nl/computational-modelling/structural_linear/timoshenko.html). Ergaster implements the closed-form frame stiffness, not the fully integrated equal-order element illustrated there.

Phase 20 audit for open sections: the element has no warping DOF and no shear-centre offset, so an I or channel section is represented by its centroid axis with Saint-Venant torsion. The first beam mode of an I section is the torsion mode without warping
(282 Hz for 40 × 40 × 3 × 3 mm; with restrained warping 568 Hz), and a load that misses the shear centre produces no twist of the centroid. These are model limits, classified rather than corrected; AutoDesign treats the beam as advisory for these families. See [Open-section fidelity](OPEN_SECTION_FIDELITY.md).

