# Quadratic tetrahedral elasticity

Structural studies retain T4 (`element_order` 0 or 1). Order 2 selects T10.
Corner barycentric functions are `Li(2Li−1)` and edge functions `4LiLj`.
Edge ordering is 01,12,02,03,13,23. The constitutive convention remains
xx,yy,zz,xy,yz,xz with engineering shear strain.

The existing independent swept tetra mesh is elevated using a sorted unique edge
map. Adjacent elements share one midpoint. Boundary facets become six-node
triangles and preserve CAD provenance. Geometry remains **affine**: midside nodes
lie on the planar tetra edges. Curved CAD surfaces are represented by refined
chords, not a curved isoparametric map. Mesher version 2 hashes element order and
all nodes/connectivity. Cache identity includes local refinement settings.

T10 stiffness uses the symmetric four-point degree-two tetra rule; gradients
are linear. Uniform thermal loads use the same exact integration. Consistent
mass uses exact barycentric polynomial moments, not row-sum lumping (which would
give negative T10 vertex masses). The exported positive nodal mass visualization
uses diagonal/HRZ scaling; the modal solver uses the **consistent operator**.
T4 modal mass remains the previous lumped baseline.

Traction/pressure integrates quadratic boundary functions: zero vertex load and
one third per midside node for a constant planar traction. Uniform body force
has −1/20 volume at vertices and 1/5 at edge nodes. These signed consistent
loads are intentional; replacing them with uniform positive nodal loads is wrong.

Static results retain centroid strain/stress and separate raw four-point
integration data. Energy integrates the quadratic strain product. Optional nodal
stress recovery is volume-weighted centroid averaging, a visualization quantity;
it does not overwrite integration-point stresses. The viewport subdivides each
quadratic boundary facet into four display triangles and labels raw centroid maps.

`preconditioner=0` retains Jacobi; `1` requests shifted IC(0), `2` nodal block
Jacobi, `3` bounded threshold incomplete LDLᵀ and `4` AUTO. Factor shifts and
fallbacks are explicit evidence; physical stiffness is never regularized.
See [structural strategy](STRUCTURAL_SOLVER_STRATEGY.md). An earlier measured
8,505-DOF T10 bending case used
2,376 Jacobi iterations versus 636 IC(0) iterations. The 59,823-DOF case used
4,833 versus 1,342. These measurements justify offering IC(0), not assuming every
elasticity matrix admits an unshifted incomplete factorization.

Block inverse subspace iteration uses two mass-orthogonalization passes,
Rayleigh–Ritz extraction and residual-controlled inner tolerances, with an explicit
relative eigen residual below 1e−6. See [modal solver](MODAL_SOLVER.md).
Every accepted pair records its residual;
M-orthogonality must be below 1e−8. A failed inner solve or eigen residual publishes
no result. Mode amplitudes remain arbitrary.

Local h-refinement uses a user sphere (`local_x/y/z`, `local_radius`, `local_size`). Since 3 Dec 2026 a native extrusion is graded in the sweep (see FEM_MESHING.md); revolutions and thin-wall sweeps bisect the finished tetrahedra.
Selected longest edges are bisected in **every** incident tetra and boundary face.
This preserves conformity and references. The centroid-in-sphere criterion is a
geometric targeting heuristic, not an a posteriori certified error estimator.
The bounded implementation allows 4,096 edge splits per build, 150k nodes and 600k
elements. Quadratic elevation follows refinement.

Initial Linux evidence (synthetic elastic cantilever from Phase 9):

| Element / DOFs | Tip displacement | Relative beam-reference error | First-mode error |
|---|---:|---:|---:|
| T4 / 8,505 (accepted baseline) | 2.47572186 μm | 17.48% | 14.67% |
| T10 / 8,505 | 2.99337740 μm | 0.2208% | 0.4182% |
| T4 / 58,956 (accepted baseline) | 2.84065329 μm | 5.31% | — |
| T10 / 59,823 | 3.00340009 μm | 0.1133% | 0.1833% |

Euler–Bernoulli reference displacement is 3 μm and frequency 363.551080 Hz.
Finite-width clamp/shear effects mean this beam approximation is not an exact
three-dimensional continuum solution. Quadratic polynomial patch error was
4.44e−16; axial displacement error 3.70e−18 m. Local refinement (96→897 tetra)
preserved the axial solution to 1.41e−17 m. These are case-specific evidence.
