# Phase 23B — physical I-section junction closure and Claude handoff

**SUBMODEL VALIDATION READY: YES for the bounded Phase 23B transfer gate.**

All twelve solved I-beam cases pass the unchanged 5% interface-moment bound:
three geometries, pure bending and combined shear/bending, two cuts each.
Channel remains below 5% and numerically unchanged. Section area, mass,
centroid and both inertias now match the physical I-section at analytic
precision. No moment multiplier, load adjustment or tolerance relaxation was used.

This resolves the source-section blocker isolated in Phase 23A. The earlier
Phase 23 stops were scientifically correct. This is **not** a general hotspot
certificate or completion of the original, broader Phase 23 Part A refinement
programme. Channel local peaks and the 139.104 g Box still require fixture-level
local refinement. Box remains **LOCAL_UNVERIFIED**; recertification was not
attempted. No nonlinear shells, continuation, imperfections or postbuckling
were implemented. AutoDesign's conservative local certification policy was
not changed.

## Baseline and scope

First command: `git rev-parse HEAD`.
Starting commit: `f62fa2477404e02bff0eeff29a743f7d6c7bac10`, clean `main`.
Source implementation commit: `14cad5a` (full hash in the evidence manifest).
Work stayed in `/data/lab`; scratch is `/data/lab/tmp/phase23b`.
Work began at 16:21:28 UTC on 2026-10-18 and completed within the requested
35–50 minute maximum. No production dependency, external FEM package or second solver was added.
Neither `/data/ai` nor `/data/monitoring` was modified.

The prior [Phase 23A handoff](PHASE23A_SUBMODEL_CLOSURE_HANDOFF.md) and all its
historical evidence remain intact. The new fixture JSON, test logs, commands
and content hashes are in [evidence/phase23b](evidence/phase23b/manifest.json).
The historical original I combined-load discrepancies were 6.216945%,
7.447106%, 9.083951% at cuts 18, 30, 42 mm. This task uses 18 and 42 mm.

## Physical section, reference topology and exact invariants

Current `section.c` and native CAD define W and H as **outer dimensions**,
tw as web thickness and tf as each flange thickness. The symmetric I consists
of two W × tf rectangles and the disjoint tw × (H−2tf) clear web. Local x is
the span, y the width and z the height. The web normal is −y; flange branch
normals are +z for increasing-y branches. Thickness is symmetric about each
physical shell midsurface. Shell DOFs are global translations and infinitesimal
axial-vector rotations `(ux,uy,uz,theta_x,theta_y,theta_z)`.

Let `c = H−2tf`. The physical section equations are:

```
A  = 2 W tf + tw c
Iy = [W H^3 − (W−tw) c^3] / 12
Iz = [2 tf W^3 + c tw^3] / 12
cy = cz = Iyz = 0
mass/length = density A
```

The old shell web extended between flange midsurfaces, from
`z=−(H−tf)/2` to `+(H−tf)/2`. Its material height was H−tf; it duplicated a
half-flange thickness at each end. Its excess area was tw tf and its excess
Iy was `tw [(H−tf)^3−(H−2tf)^3]/12`. This is material overlap, not an
integration or moment-reference error.

The corrected flange midsurfaces remain `z=±(H−tf)/2`, with full thickness tf.
The physical web spans `z=±c/2`. Interior web DOFs lie on that clear-web
midsurface. The two web endpoint reference lines remain shared with the
flanges at `z=±(H−tf)/2`. Their explicit physical-minus-reference offsets are
`r=∓tf/2 e_z`; all other nodes have zero offset. Thus physical material meets
at the flange inner face, while shared reference DOFs retain a welded linear
connection through the half-flange offset. No extra material or stiffness is
assigned to the offset itself.

`lab_reduced_walls` continues to describe **reference junction topology**.
Physical geometry is obtained through `lab_reduced_point`. Do not substitute
clear-web endpoints into the reference junction table without also changing
the common-line reconstruction. The physical shell sampling grid separately
uses clear-web extents.

| W/H/tw/tf (mm) | Old A (mm²) | Corrected/reference A | Old Iy (mm⁴) | Corrected/reference Iy | Old Iz (mm⁴) | Corrected/reference Iz |
|---|---:|---:|---:|---:|---:|---:|
| 12/16/2/2 | 76 | 72 | 2825.333333 | 2656 | 585.333333 | 584 |
| 18/16/2/2 | 100 | 96 | 4009.333333 | 3840 | 1953.333333 | 1952 |
| 14/20/1.5/2.5 | 96.25 | 92.5 | 6065.755208 | 5817.708333 | 1148.255208 | 1147.552083 |

The regression integrates physical midsurface position, transverse strip
variance and through-thickness variance independently. Relative A/Iy/Iz and
consistent-mass errors are below 1e−12. At density 7800 kg/m³, mass per length
is respectively 0.5616, 0.7488 and 0.7215 kg/m. A rotated-axis case also passes;
centroids remain within 2.5e−18 m and Iyz within 1.5e−25 m⁴. Principal axes
remain the analytic section y/z axes. These are exact geometric/material
invariants, not a claim that finite-mesh Q4 bending stiffness is exact.

## Work-conjugate offset equations

For reference DOFs q and physical midsurface DOFs p, with
`r = x_p − x_r`:

```
u_p = u_r + theta × r
q_p = T q_r,   T = [ I  −[r]x ; 0  I ]
f_r = Tᵀ f_p
F_r = F_p
M_r = M_p + r × F_p
K_r = Tᵀ K_p T
Mass_r = Tᵀ Mass_p T
Kg_r = Tᵀ Kg_p T
```

The moment sign follows directly from virtual work:
`F·δu_p + M_p·δtheta = F·δu_r + (M_p+r×F)·δtheta`.
For changing a resultant reference from A to B, use
`M_B=M_A+(x_A−x_B)×F`. The offset couples are already in reference nodal
actions: summing them with **physical** rather than reference moment arms
would apply the shift twice.

The physical element is the existing linear MITC4, evaluated with physical
points. Both stiffness and consistent mass are condensed to reference DOFs.
Stress recovery first applies T to displacement. Initial-stress geometric
stiffness is transformed by the identical congruence. This includes the
existing drilling regularization, without changing its coefficient.

Physical face/edge quadrature maps every equivalent nodal force with its own
`r×F` contribution. Gravity, direct face loads and the legacy equivalent-edge
load path use the same convention. Connectivity still determines exposed
edges, so offset junction seams are not reclassified as loaded free edges.
Fixed reference translations **and rotations** fix the physical endpoint.
Arbitrary physical-edge rollers were not added as a new MPC facility; existing
support masks still refer to reference DOFs.

Patch validation (CPU): rigid translation/rotation/combined reproduction
**2.16840434497e−19 m**, virtual-work error **2.08166817117e−17 J**,
K congruence relative error **2.22735458549e−13**. Axial strain, pure bending,
transverse shear, eccentric force/couple resultants and consistent mass pass.
The older Box/I/Channel common-junction patch remains **4.47028007668e−19 m**
with zero ownership-order error. These are infinitesimal rigid-motion patches,
not finite-rotation shell objectivity tests.

## Shell-to-solid mapping and interface actions

Away from a junction, `map_diagnostic` interpolates **physical** nodal
translations `u_r+theta×r`, then adds the interpolated rotation cross the
solid point's through-thickness offset. The common junction jet remains
anchored to the single shared reference line, using incident reference-DOF
one-sided derivatives. This is deliberate: it represents the connection
reference field, while the regular wall interpolation represents the physical
wall. Its thickness-weighted projection, blending and residual diagnostics
are unchanged. No projection residual is erased to obtain acceptance.

At an unloaded shell cut row, `discrete_section` sums transformed `K_r q_r`
actions of the retained element side. Each reference node contributes its
force, nodal couple and reference-point lever arm. The constitutive-centroid
fallback uses physical geometry and the original shell N/M/Q signs. All
fixtures here use the discrete cut-row result, avoiding centroid stress
integration error as the interface equilibrium oracle.

The T10 side selects each cut node once. For mixed cuts, its interface action
is **reaction plus the explicitly applied complementary traction**. Independent
T10 element `K u` sums agree. Raw recovered-stress traction integration remains
a separate diagnostic; it is not substituted for discrete equilibrium.
Duplicate cut facets remain zero. Both shell and solid shift-reference
identities close within 1.2e−15 N·m in the bounded fixtures.

## Deterministic fixtures and results

Span 60 mm, E=200 GPa, nu=0.3, global shell h=3 mm, local T10 h=3 mm.
Support submodel occupies x=0 to cut. The global x=0 end is fixed in all six
reference DOFs; the solid start is fixed in its three translations. Mixed cut
policy 2 prescribes axial displacement and transfers transverse resultant
and axial torque. No new full-Dirichlet restriction was added.
Pure bending is My=+1 N·m. Combined loading is Fz=−10 N and My=+0.2 N·m about
(60,0,0) mm. Expected My is 0.62 N·m at cut 18 mm and 0.38 N·m at cut 42 mm.

Percentages below are the existing vector-norm moment discrepancy, normalized
by the shell moment norm (floor 1e−3 N·m), **not a fitted component ratio**.

| Geometry (mm) | Pure, cut 18 | Pure, cut 42 | Combined, cut 18 | Combined, cut 42 |
|---|---:|---:|---:|---:|
| 12/16/2/2 | 0.163732% | 0.103022% | 0.990526% | 0.464005% |
| 18/16/2/2 | 0.243173% | 0.007181% | 1.429567% | 0.909038% |
| 14/20/1.5/2.5 | 0.365006% | 0.090345% | 1.577411% | 1.019199% |

All are below the unchanged **5%** bound. Historical base pure bending was
5.878829% / 6.132263%, and combined loading 6.216945% / 9.083951% at the same
cuts. The previous cut-dependent growth disappears for these tests. No
unresolved combined-load failure remains in this bounded matrix.

### Base I component audit, cut 18 mm

Both sides use `R=(0.018000000000000415, −0.00030864197530864224,
−1.6503179037978339e−19) m`, the existing unique-cut-node arithmetic mean.
The physical area centroid is `(0.018,0,0) m` to roundoff. The nonzero Mx is
therefore the expected reference shift of Fz, not a torsion defect. At cut
42 mm the exact common reference is stored in that fixture's JSON.

| Combined component | Shell | Solid | Solid−shell |
|---|---:|---:|---:|
| Fx (N) | −9.32324e−10 | −0.00877460827 | −0.00877460734 |
| Fy (N) | 1.16924e−10 | 1.39195e−8 | 1.38026e−8 |
| Fz (N) | −10.0000000005 | −9.99999999669 | 3.78490e−9 |
| Mx (N·m) | −0.003086419753 | −0.003086419605 | 1.47386e−10 |
| My (N·m) | 0.619999999995 | 0.626141170741 | 0.006141170746 |
| Mz (N·m) | −4.72199e−12 | −4.48819780e−5 | −4.48819732e−5 |

Pure bending at the same reference and cut gives:

```
Shell F = (−2.92990e−9, 6.33111e−10, 2.36273e−9) N
Shell M = (1.32547e−12, 0.999999999988, −1.08289e−11) N·m
Solid F = (−0.00919501535, 7.19457e−9, 9.13079e−10) N
Solid M = (1.83966e−10, 1.001637121473, −2.53520984e−5) N·m
My component discrepancy = 0.163712%; vector moment discrepancy = 0.163732%.
```

Full vectors and each wall's force/moment contribution are archived, along with both solid ownership and raw-stress
integration partitions. Do not compare these partitions as if complementary
traction had to follow the shell's web/flange distribution exactly: the mixed
cut imposes the stated resultant, while the prescribed axial field carries
bending.

Across the I matrix, the existing normalized force discrepancy is at most
**0.023946%**. Its normalization is
`max(|F_global|, |M_global|/cut_radius, 1 N)`; pure bending cannot use a nearly
zero force norm. In combined cases, the largest absolute axial mismatch is
0.011959 N (0.119589% of the 10 N shear load); prescribed transverse components
close within 1.1e−7 N. The small axial residual is a displacement-controlled reaction difference,
not an applied-force conservation error. Discrete asymmetric sampling and
mesh effects remain candidate contributors, rather than proven corrections. It decreases at the farther cut in each I geometry. Its detailed
partition should remain visible in future refinements; it is not claimed to
be roundoff-level inter-model force agreement.

Applied remote-load conservation is a different test: relative force/moment
errors are **9.73e−16 / 7.55e−15** on physical I edges and surfaces, with
reaction equilibrium below the unchanged test tolerance 1e−6.

The base combined axial/bending selected-path stress is 2.096439 MPa at 18 mm
and 2.066366 MPa at 42 mm. The preserved Phase 23A full-solid reference at the
same h gives 2.061075 MPa. This is approximately 1.716% / 0.257% disagreement;
it is not a new full-solid refinement study. Projection residual at the near
cut is 1.36745e−6, correction 7.44869e−9 m; these remain in evidence.

### Manufactured section check

The nu=0 manufactured field uses `k=1/(E Iy_physical)`,
`ux=k x z`, `uz=−k x²/2`, `theta_y=k x`. It is explicitly **not** a solved
global equilibrium field. The solid recovers My=1 N·m. The corrected shell
recovers the analytic discrete value 1.003389401356 N·m, leaving a 0.337795%
relative discrepancy. The remaining term is the known Q4 axial interpolation
shear plus drilling contribution:

```
Delta Iy = A_clear_web hx² / 24 * (1 + 1e−3/4)
```

For hx=3 mm this is 9.00225 mm⁴, not the former 169.333333 mm⁴ material
overlap. The prediction is asserted at 1e−9 N·m and the T10 result at 1e−7
N·m, unchanged from Phase 23A. Do not remove this term by empirical scaling.

## Channel, Box and canonical regression

Channel combined moment errors at 18/42 mm are **2.885780% / 3.380438%**,
numerically identical before and after. Channel physical-section approximation
and local raw hotspot refinement were not changed or declared resolved.
No large Channel matrix was run.

Cheap Box junction patches and reduced static/modal/buckling regression pass.
The known 139.104 g Box was not rerun or recertified: its lateral peak/refinement
questions are outside this bounded I-section repair.

Phase 22 canonical selected stress remains **0.749127%** (existing assertion
<0.75% unchanged). This fresh run has 18,207 local plus 156 global DOFs versus
84,099 full-solid DOFs: 4.57981× fewer, about 12.69× faster in this run.
These timings are observational, not a dedicated performance campaign.

## Validation, build and reproducibility

Native application and labctl build with the existing C17 warnings-as-errors
configuration. Focused release regression passes:

- `test_shell_offsets`, `test_submodel_closure`, `test_submodel_transfer`;
- `test_boundary_submodel`, `test_reduced_elements`, `test_reduced_structural`;
- `test_mode_tracking`, `test_shell_verification`, `test_open_section`;
- `test_formats`, `bench_phase22`, the 15-run Phase 23B fixture gate;
- `test_reduced_agent.py`, `test_boundary_agent.py`, and native structural
  acceptance (82 checks), preserving the Phase 16.1 UI.

The new offset I modal/buckling check also exercises physical mode sampling:
CPU first frequency 1001.308403 Hz, first eigenvalue buckling factor
1491.155266, residuals 1.06e−7 and 7.97e−9, self-MAC=1. Cluster tracking
algorithms were not changed; the physical sampling coordinates/fields now
include offsets.

Focused **ASan+UBSan PASS**, with the established usable clang runtime:

```sh
make -j6 BUILD=build/sanitize \
 CC='clang -resource-dir=/data/lab/tmp/clang-runtime/root/usr/lib/llvm-18/lib/clang/18 -isystem /usr/lib/llvm-18/lib/clang/18/include' \
 CFLAGS='-std=c17 -O1 -g -Wall -Wextra -Wpedantic -Werror -fno-omit-frame-pointer -fsanitize=address,undefined' \
 build/sanitize/test_shell_offsets build/sanitize/test_submodel_closure \
 build/sanitize/test_submodel_transfer build/sanitize/test_boundary_submodel \
 build/sanitize/test_mode_tracking build/sanitize/bench_phase23a_junction
# Run each with:
# ASAN_OPTIONS=detect_stack_use_after_return=1:halt_on_error=1
# UBSAN_OPTIONS=halt_on_error=1
```

No sanitizer suppression or tolerance relaxation was introduced. The offset
test was rerun after adding its modal/buckling cases. Forced **CUDA PASS**:
`test_shell_offsets`, `test_submodel_transfer`, `test_reduced_compute`, and
base combined I cut 18 mm. The release CPU build's `test_reduced_compute`
correctly skips CUDA; the separate CUDA build supplies the actual GPU evidence.
No new GPU physics kernels were added. Unrelated CFD/electronics/full-project
regression was not rerun in this bounded task.

Reproduce the bounded gate:

```sh
make -j6 build/release/test_shell_offsets build/release/bench_phase23a_junction
build/release/test_shell_offsets
python3 tests/run_phase23b.py build/release/bench_phase23a_junction tmp/phase23b-repeat
# Recheck the archived measurements without running new solves:
python3 tests/run_phase23b.py unused docs/evidence/phase23b/fixtures --verify
```

The runner checks all 15 cases, 5% interface bounds, exact I geometric
invariants, reference shifts and unique cut ownership. It does not certify
hotspots from an equilibrium check alone. The final 15-case matrix took 208.85 seconds on this run. Raw outputs include each command's
arguments, resultants, section integrals, displacement probe, stress,
projection residual, energy and node/facet accounting.

## Files and forward-only provenance

- `reduced_mesh.c:region_mesh`: physical clear web, shared-reference offsets,
  physical measures/frame and offset-inclusive mesh hash.
- `shell.c:lab_reduced_point`, `lab_reduced_translation`,
  `lab_shell_offset_vector`, `lab_shell_offset_matrix`,
  `lab_reduced_shell_element`: kinematic and work-conjugate transforms.
- `reduced_solve.c`: K/M/Kg, recovery, body/face/edge loads and operator hash.
- `boundary.c:shell_patch`, `quadrature`, `lab_boundary_load`: physical
  integration plus equivalent reference couples.
- `submodel.c:map_diagnostic`, `cut_mask`, `interface_resultant`,
  `discrete_section`: physical mapping and consistent interface actions.
- `mode_tracking.c`, `metrics.c`, `cross_fidelity.c`,
  `app/reduced_structural_view.c`: physical geometry/translation consumers.
- `storage.c`, `submodel_storage.c`, public headers and API result summary:
  offset persistence and current provenance versions.
- `tests/test_shell_offsets.c`, `tests/run_phase23b.py` and the existing
  diagnostic/closure tests: focused validation. Makefile includes offset
  patches in normal `make test`.

Structural result format is now **7 / LABFEM06**, with explicit per-element
nodal offset vectors. Reduced mesher version is **3**, submodel transfer
revision **4 / LABSUB04**. Old structural result formats are rejected and
must be recomputed; project definitions/API remain unchanged. Hashes include
offsets, so cached operators and old transfer evidence cannot silently stand
for the new representation. No migration reader was added.

## Next mathematical step for Claude

The diagnosed I-section overlap is resolved; do not repeat that archaeology.
There is no above-5% combined-load residual to tune in the tested matrix.
The next bounded study should keep this representation fixed and separate
**remaining local resolution** from **transfer error**:

1. Take the existing Channel full-solid reference and its highest raw local
   hotspot; refine the local T10 only while keeping a fixed selected path
   away from a true corner singularity. Retain raw peak and selected metric.
2. Repeat one coarse/fine global-shell × coarse/fine local-solid matrix using
   the same mixed cut and at least the two existing cuts. Preserve the
   common-junction projection residual and all force/moment components.
3. Then revisit the Box's lateral support/load path with matched full-solid
   semantics. Only its own refinement evidence can change LOCAL_UNVERIFIED.

For the small remaining I residual, the leading contributors to investigate
if higher accuracy is required are (a) shell/T10 discretization and finite-cut
mixed-boundary effects, (b) affine common-junction reconstruction versus local
three-dimensional deformation, then (c) discrete axial sampling asymmetry.
These are ranked hypotheses, not established corrections. A same-geometry
2D mesh study can separate them. The known manufactured Q4 shear term is
already quantified above. Reference mismatch, duplicate solid facets and the
former material overlap are ruled out for the archived cases.

Do **not** change the 5% gate, the 0.75% canonical tolerance, loads, physical
thickness, drilling coefficient, corrected reaction-plus-traction resultant,
or the distinction between reference and physical moment arms to improve a
number. Do not claim general hotspot certification, nonlinear physics, or
Box recertification from this bounded transfer gate.
