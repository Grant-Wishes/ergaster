# Phase 23 continuation — transfer audit before implementation

Starting commit: `4b84bf01d262e3a7b57f3e1f29caf2e5d8f632ad`, clean `main`.
The previous Part A stop remains valid. This continuation preserves that evidence.

## Existing equations and topology

`reduced_mesh.c` makes rectangular MITC4 quads on straight prismatic wall
midsurfaces. Nodes carry six GLOBAL components `(u, theta)`; theta is an
infinitesimal axial rotation vector, not Euler angles. Element frame e0 follows
the extrusion, e1 follows the wall, e2=e0 cross e1. The local bending strains
are `(theta_y,x, -theta_x,y, theta_y,y-theta_x,x)` and transverse shear is
`(w,x+theta_y, w,y-theta_x)` with MITC4 tying. Thickness is symmetric about
the wall midsurface. Shell drilling stabilization is not an extra physical
junction constitutive law.

Wall endpoints at a junction share actual mesh node indices and therefore the
same translation and rotation. Box corners have two incident wall branches;
I flange/web intersections have three (two coplanar flange branches). Channel
corners have two. No CAD overlap welding is involved in this connectivity.

`submodel.c` projects P onto each eligible wall, bilinearly interpolates u and
theta, then reconstructs `u_w(P)=u_mid+theta cross (P-P_mid)`. The wall footprint
extends by half the maximum section thickness; the normal offset must be within
half that wall's thickness plus mapping tolerance. The nearest eligible wall
wins; equal-distance selection depends on element traversal. At an intersection,
shared midsurface DOFs do not imply compatible off-midsurface reconstructions.
The pre-existing diagnostic compares incident nonparallel wall reconstructions.

Local T10 START/END facets belonging to a truncated extrusion select cut nodes,
including quadratic midside nodes. Selection is a node bitmap: each solid DOF is
written only once. Thus the defect is NOT two simultaneous scalar assignments:
it is a multivalued parent trace followed by an arbitrary wall choice. Physical
retained supports are applied separately; conflicts with cut prescriptions fail.
All three translations at each selected cut node are fixed. This also suppresses
thickness-normal deformation left unresolved by a plane-stress shell. The native
solver supports global scalar masks, not arbitrary direction constraints/MPCs.

Discrete interface actions sum retained-side shell element K*u edge forces and
couples about the same reference as local reactions, when the cut is on an
unloaded shell row. Loaded/interior rows retain an explicitly flagged centroid
estimate. This correction must remain. Kinematic continuity does not prove force
or moment equilibrium: both must be measured after solving the solid.

## Numerical baseline reproduction

Reproduction: `tmp/phase23-continuation/before.c`, compiled against the accepted
release library before production edits; output copied to continuation evidence.
Box: L=60,W=12,H=16,tw=tf=2 mm. Shared midsurface line y=5,z=7 mm.
Prescribe `u=(.001*x,-.0003*y,-.0003*z)`, theta=0. At
P=(30,5.5,7.5) mm:

- side wall 1: `(2.9999999999999997e-5,-1.4999999999999996e-6,-2.2499999999999996e-6)` m;
- top wall 2: `(3.0000000000000001e-5,-1.6499999999999997e-6,-2.0999999999999998e-6)` m;
- top minus side: approximately `(0,-1.5e-7,+1.5e-7)` m;
- norm: `2.12132034356e-7` m;
- opposite 1e-10 m perturbations across wall ownership: `2.12132076782e-7` m jump.

Infinitesimal rigid-motion mapping error is 4.47028007668e-19 m and reconstructed
symmetric strain 4.4408920985e-16. These necessary checks do not validate the
nonrigid transfer or finite rotations.

## Proposed bounded reconstruction to test

Anchor a common transverse affine jet at the actual shared junction line, with
its interpolated u_J and theta_J. For each incident branch take the one-sided
midsurface translation derivative g_w in its outward unit direction v_w.
Fit a transverse correction B by minimizing
`sum_w thickness_w * ||B v_w - (g_w-theta_J cross v_w)||^2`.
The two-dimensional normal matrix must have full rank. The common field is
`u_J + theta_J cross r + B r`, r transverse to the junction line. This preserves
shared line displacement and infinitesimal rigid modes algebraically. Equal
physical branch weights are independent of mesh enumeration; three-branch
junctions retain an explicit fit residual. It does not infer a universal
thickness strain from Poisson's ratio.

Use the common field throughout the overlap core. A documented compact transition
to the original single-wall reconstruction is required outside that core; there
must be no ownership switch where any original field still contributes. Record
both the original mismatch and the correction/fit residual. Large residuals and
ambiguous/overlapping junction neighborhoods must not silently certify.
The approximation has a physical length scale and must be tested against full
solids and cut/refinement studies; a smooth interpolation alone is not proof.

Directional constraints will be evaluated separately. Releasing a wall-normal
component outside a central thickness band is a bounded established approach,
but at a junction the incident normals differ and require an explicit compatible
constraint basis. Complementary zero traction is an assumption, not the global
transverse shear. See the primary [shell-to-solid theory](https://docs.software.vt.edu/abaqusv2025/English/SIMACAETHERefMap/simathe-c-submodeling.htm).
No directional scheme or mixed traction is accepted merely because it lowers a
stress peak. Retain force/moment, raw peaks, local energy and separate error axes.

## Additional support-mesh defect found during reference review

The initial padded fixture had a 30.47% last-step support-probe displacement change
in its full-solid reference. The requested sleeve boundary was x=6 mm, but the
4 mm uniform sweep had no corner-node layer there. Facet-based support selection
therefore stopped at x=4 mm. A quadratic midside node at x=6 mm does not fix this:
the support selector requires the facet corner vertices to be inside its region.
The 3 mm sweep included x=6 mm and represented a different effective clamp.

The same mechanism affects the 139 g Box's 10 mm sleeve in local spans whose
uniform axial cells do not divide 10 mm. For a 30 mm local span at requested
6 mm, the old clamp stopped at 6 mm, leaving 24 mm free instead of 20 mm. This
explains a substantial part of the previous shear sensitivity; it must be fixed
before calling that sensitivity a junction incompatibility or a physical failure.

Mesher version 3 inserts axial support-region boundaries for native axis-aligned
extrusions. Existing layers may be retained within the declared selection
tolerance only if they are actually selectable by the support. Oblique box cuts
are outside this bounded insertion scheme. Plane supports normal to the sweep
are included. Mesh budgets remain unchanged. Support selection geometry is now
part of the mesh-cache key; temperature/prescribed displacement values do not
change that key. Tests check actual selected support reach and cache invalidation.
The old padded comparisons are preserved as pre-fix evidence, not certified
full-solid references. Affected padded and 139 g support cases are repeated.
