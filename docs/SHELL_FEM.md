# Flat shell FEM

Shell (`idealization=2`) has a dedicated quadrilateral surface mesh with six global nodal DOFs. The current element is a flat, rectangular Reissner–Mindlin shell: bilinear plane-stress membrane, bending rotations, and MITC4 transverse shear tying. It is not a membrane-only element. Warped, skew, degenerate and extreme-aspect-ratio quadrilaterals are rejected rather than silently flattened.

For local coordinates x,y and thickness coordinate z, the displacement convention is `u(z)=u0+z theta_y`, `v(z)=v0-z theta_x`. Curvatures are `[theta_y,x, -theta_x,y, theta_y,y-theta_x,x]`; transverse shears are `[w,x+theta_y,w,y-theta_x]`. Membrane and bending use 2x2 Gauss integration. Shear x is tied at `(xi,eta)=(0,+/-1)` and interpolated in eta; shear y at `(+/-1,0)` and interpolated in xi. On rectangular elements the covariant metric factors are constant. The shear correction is 5/6.

Drilling rotation has an explicit constraint penalty `1e-3 G t [theta_z - (v,x-u,y)/2]²` in the stiffness quadratic form. It is artificial stabilization, not physical drilling stiffness. Its consistent artificial inertia is `1e-3 rho t³/12`. Physical membrane/bending/shear results exclude the penalty. Rotation/objectivity and mesh refinement tests guard its use; distorted general quadrilateral claims do not follow from the rectangular implementation.

Consistent mass uses bilinear translations with rho t and physical in-plane rotary inertia rho t³/12. Modal analysis shares the existing generalized eigensolver. Static and eigen solutions use Phase 17 scaling, RCM, robust preconditioning, and true residual checks; CUDA changes only numerical execution.

Loads are global surface traction (Pa), pressure opposite the declared shell normal (Pa), consistent boundary line load (N/m), total nodal force/moment, and gravity. Constraints reuse structural translation/rotation masks. Normal direction defines the top (+t/2) and bottom (-t/2) sides. The box generator uses outward normals; open-section normals are explicit oriented wall conventions.

Recovery reports centroid membrane resultants N (N/m), bending resultants M (N), transverse shear resultants Q (N/m), and top/mid/bottom in-plane stresses (Pa). Surface von Mises excludes through-thickness and transverse shear stresses. This does not certify local 3D joints or through-thickness stress. Peak stress requires its own refinement; global displacement convergence alone is insufficient.

Canonical tests cover a membrane patch, rigid-motion null energy, strip bending refinement, a simply supported square plate under uniform pressure, plate modal frequency, and plate compression buckling. The thin-plate pressure reference is `w_center=0.004062352660675 q a⁴/D`, D=Et³/[12(1-nu²)]. The fundamental square-plate frequency is `pi/a² sqrt(D/rho t)`. Thick/thin-limit and prismatic cross-model evidence are reported separately.

MITC background and coordinate conventions: [developer description of MITC4 shell tying](https://www.sesamx.io/blog/shell_finite_element/). Ergaster currently restricts geometry to rectangular flat elements and does not claim the full distorted/curved element capability described there.

The recorded strip thin-limit validation spans t/L=0.1 to 0.001. An exploratory t/L=0.0001 solve stagnated and is not claimed validated. Raw peaks at a support or under a concentrated load are singularities of the idealization and are classified, not refined to convergence (see [Shell stress semantics and verification](SHELL_VERIFICATION.md)); the Phase 18 conclusion that the box stress failed at the clamp was incomplete — with nodal tip loading the peak was at the load.

Phase 19: the stress record above is the **RAW** record. Its sign and frame conventions, the separate
RECOVERED layer, the explicit region statistics and the singularity-aware classification are specified in
[Shell stress semantics and verification](SHELL_VERIFICATION.md). A nodal force on a thin wall is a point-load
singularity, not a mesh-converging quantity; apply the resultant as a uniform traction on the shear-carrying
walls (load type 6 with a box selector) to compare shell with beam and solid.

Phase 23 continuation adds a shared-line anchored transverse junction projection and explicit full/directional/mixed cut policies. Infinitesimal rigid/membrane/bending/shear/torsion-like patches remove the original ownership jump. Phase 23B removes I-section web/flange material overlap with a physical clear web and work-conjugate offsets: `u_p=u_r+theta×r`, `f_r=Tᵀf_p`, `K_r=TᵀK_pT` (also mass and geometric stiffness). Physical geometry and fields drive recovery, quadrature, submodel interpolation, modal sampling and rendering; reference DOFs carry transformed forces and moments. Fixed reference translations and rotations imply a fixed physical endpoint. An arbitrary physical-edge roller is not a newly supported offset MPC.

The bounded I/Channel transfer gate is now YES; complete local hotspot/refinement certification, including the 139 g Box, remains pending. See [Phase 23B evidence and scope](PHASE23B_IBEAM_JUNCTION_CLOSURE_HANDOFF.md). At the end of Phase 23B, the shell remained linear MITC4; the Phase 23C extension is described below.

## Phase 23C nonlinear core

`idealization=2`, `type=2` selects CR-MITC4 v1, with the existing nonlinear
settings, path, solve, curve and result tools. An explicit nonlinear settings
record must set `geometric=1`. The first validated scope is rectangular-reference,
zero-offset isotropic elastic shells with dead reference force loads (including
reference-direction pressure, gravity and distributed/remote force patterns).
Applied nodal couples, offset junctions, moving remote-support rotations,
contact and thermal property tables are rejected. A pressure does
not follow the current normal. See [exact kinematics and validation](PHASE23C_NONLINEAR_SHELL_CORE_HANDOFF.md).

Later phases extend this element; the rejections above still hold. Phase 25A adds
layered J2 plasticity: a material with a plastic record makes the shell a layered
J2 shell ([PLASTICITY_SHELL.md](PLASTICITY_SHELL.md)). Phase 23D classifies
stability from the tangent inertia and Phase 23H adds arc-length path following
([NONLINEAR_STRUCTURAL.md](NONLINEAR_STRUCTURAL.md)). There, shell bifurcation and
post-buckling are marked validated on a flat cantilever strip against the exact
elastica. Local plate buckling of a thin-walled box is exercised, not benchmarked.
Snap-through and snap-back of curved shells are not validated.
