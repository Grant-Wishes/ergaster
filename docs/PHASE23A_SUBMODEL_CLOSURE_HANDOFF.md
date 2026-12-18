# Phase 23A — shell/solid junction diagnosis and Claude handoff

**SUBMODEL VALIDATION READY: NO.** The bounded investigation is complete; the
5% moment bound is unchanged. No nonlinear shell work was started. The previous
Phase 23 stops remain scientifically justified.

## Baseline and outcome

The first repository command, `git rev-parse HEAD`, returned
`5d59c5d1947499bbbdffe81adceab2b7e74bb624`, on clean `main`. Work began on
2026-10-18 at 15:46 UTC, in `/data/lab`, with scratch in `/data/lab/tmp`.

The original **6.216945%, 7.447106%, 9.083951%** I-beam moment discrepancies
were reproduced at cuts 18, 30 and 42 mm **before editing code**. The component
in error is **My**, the strong-axis bending moment. Reference-point errors,
solid cut-node double counting and reaction assembly errors are ruled out by
independent numerical checks below.

One causal source of the deficit is now isolated: the global I-shell represents
**76 mm² / Iy = 2825.333333 mm⁴**, while the native solid represents
**72 mm² / Iy = 2656 mm⁴**. The web extends between flange midsurfaces and
therefore counts material already represented by the flanges. A manufactured
pure-bending test reproduces the moment deficit analytically, including Q4
membrane-shear discretization and the explicit drilling penalty. The compatible
junction mapping and T10 solve recover the expected solid moment in that test.

This explains a persistent roughly 6% floor for the base I-section, **not every
part of the combined-load, cut-dependent 6.22–9.08% discrepancy**. That remaining
increment is retained as unresolved evidence. A correct section/connection
repair needs physical wall extents and work-conjugate offsets; it is not a
reference-point adjustment or empirical stiffness multiplier. No production
physics was changed during this bounded task.

## Exact fixture and reproduction

Baseline I: length 60 mm, width 12 mm, height 16 mm, web/flanges 2 mm,
E = 200 GPa, nu = 0.3. The shell has h = 3 mm and six DOFs per node. The T10
support submodel has h = 3 mm, starts at x = 0 and ends at the selected cut.
The actual mixed-cut semantics are preserved: fixed solid start, prescribed
axial cut displacement, complementary transverse resultant/axial torque.
The global fixed end constrains translations and rotations. The remote end
load is Fz = -10 N and My = +0.2 N·m about (60, 0, 0) mm. Thus the expected
section My at 18/30/42 mm is 0.62/0.50/0.38 N·m.

```sh
make build/release/bench_phase23_submodel build/release/bench_phase23a_junction
# Original fixture: three full references plus the support cut/refinement study.
build/release/bench_phase23_submodel 2 1 2 1
# Minimal solved component audit, no full-reference sweep.
build/release/bench_phase23a_junction 2 1 .018 .003 .003
# Pure bending, 1 N.m, no resultant force.
build/release/bench_phase23a_junction 2 0 .018 .003 .003
# Manufactured parent, nu=0; explicitly NOT a solved global equilibrium field.
build/release/bench_phase23a_junction 2 0 .018 .003 .003 .012 .016 .002 .002 0 1
# One additional matched full-solid Channel reference, no local sweep.
build/release/bench_phase23a_junction --full-channel .002
```

The component-audit positional arguments are
`FAMILY CASE CUT GLOBAL_H LOCAL_H WIDTH HEIGHT WEB FLANGE NU ANALYTIC`.
Family 2 = I, 3 = Channel; case 0 = pure My, 1 = combined load. Defaults after
the first five arguments are the baseline dimensions, nu = 0.3, analytic = 0.
Cuts must be unloaded shell rows, greater than 12 mm and less than 60 mm.
All JSON quantities are SI. Exact commands and measurements are retained in
[the diagnostic evidence](evidence/phase23a-junction-results.json); the original
reproduction is in [the baseline record](evidence/phase23a-ibeam-before.jsonl).

## Current equations and conventions

### Shell and junction reconstruction

Each shell node stores global `(ux, uy, uz, theta_x, theta_y, theta_z)`.
Rotations are infinitesimal axial vectors. For a wall, `e0` follows the member,
`e1` follows the wall, and `e2 = e0 × e1`. Thickness is symmetric about its
midsurface. Both displacement and rotation blocks use this same local/global
rotation. The I web has `e1 = +z`, `e2 = -y`; the horizontal flange branches
have `e1 = +y`, `e2 = +z`. Channel branches can reverse directions; their
element frames, not assumed global signs, are used in assembly.

`shell.c:strains` implements membrane strains
`[u0,0, u1,1, u0,1 + u1,0]`, curvatures
`[theta1,0, -theta0,1, theta1,1 - theta0,0]`, and MITC4 transverse shear
corresponding to `w,0 + theta1`, `w,1 - theta0`.
For plane-stress D, `N = t D epsilon`, `M = t³ D kappa / 12`, and top/bottom
stress is `D epsilon ± t D kappa / 2`. These signs and thickness factors are
consistent with `u_solid = u_mid + theta × offset`.

At a junction, `junction.c:lab_submodel_junction` uses shared source edge DOFs
`uJ, thetaJ`. Incident one-sided in-plane gradients `g_a` and transverse unit
directions `d_a` define the thickness-weighted projection

```
min_C sum_a t_a |C d_a - (g_a - thetaJ × d_a)|²
u_common(r) = uJ + thetaJ × r + C r_transverse
```

The two transverse columns of C come from a 2×2 normal matrix. Shared edge
translation/rotation are anchored, not averaged. The common field is used in
the core and smoothly blended to ordinary wall reconstruction outside it.
The core radius is maximum incident thickness divided by minimum nonzero
incident-angle sine; the transition ends at twice that radius. Missing shared
DOFs, rank deficiency and overlapping active junction transitions are rejected.
The weighted gradient residual and displacement correction are retained.
Projection residual has strain/gradient units; it is not a displacement error.

### Shell section actions and transfer

`submodel.c:interface_resultant` can form the constitutive estimate

```
F_wall = sign * width * (e0*N00 + e1*N01 + e2*Q0)
C_wall = sign * width * (e1*M00 - e0*M01)
M_about_R = C_wall + (x_wall - R) × F_wall
```

However, **the audited cuts use `discrete_section`**, not this centroid
estimate. It sums retained-side shell element `K_e u_e` actions at the cut
row, including rotational nodal actions and their lever arms. This is the
discrete virtual-work resultant, including the drilling stabilization. It is
valid here because the cut-row elements have no external loads. Loaded rows
must not silently use it without equivalent-load partitioning.

`mixed_traction` takes transverse force and axial torque about `(cut,0,0)` and
uses the existing consistent distributing-load integration on the solid cut.
Axial displacement is prescribed. Axial force and the two bending moments
are responses of the local solid, not independently imposed tractions. Thus
force closure of the prescribed transverse load does not imply bending-moment
closure of the imposed axial displacement trace.

### Solid section actions and common reference

`lab_submodel_equilibrium` marks the cut facets' nodes in a bitmap, then visits
each selected node **once**. Its reference R is the unweighted selected-node
mean, not the physical area centroid. The **same R** is passed to both sides.
For this mixed cut, solid action is `reaction + applied_cut_force`, i.e. `K u`
for this nonthermal fixture. Solid nodes have three DOFs; moment is `r × f`.
The physical fixed-end reactions are not included in the cut-node selection.

The diagnostic independently reassembles adjacent T10 element actions, compares
them to the stored reactions plus applied load, integrates cut geometry with
degree-two triangular quadrature, and checks duplicate facets by sorted corner
IDs. It also reports recovered-stress traction integration separately. That
strong-form traction integral is **not equilibrated** and must not replace
the weak/nodal action used for the gate.

Moment reference shifts use
`M_B = M_A + (A - B) × F`. The sign of the vector matters.
The diagnostic recomputes both sides directly at B = `(cut+5, 1, -2)` mm,
then verifies this identity independently.

## Component audit: original I, combined load, cut 18 mm

Common R = `(18.0000000000004, -0.308641975309, approximately 0)` mm.
The area centroid and shell midsurface section centroid are both `(18,0,0)` mm
to roundoff. The nonzero Mx below comes from this common y-reference offset.

| Quantity | Shell | Solid | Solid minus shell |
|---|---:|---:|---:|
| Fx, N | 3.64031e-8 | -0.00511359251 | -0.00511362891 |
| Fy, N | -1.80123e-9 | 1.15597e-8 | 1.33609e-8 |
| Fz, N | -9.99999998496 | -9.99999998114 | 3.81591e-9 |
| Mx, N·m | -0.003086419756 | -0.003086419618 | 1.37806e-10 |
| **My, N·m** | **0.620000000068** | **0.581454481947** | **-0.038545518121** |
| Mz, N·m | -4.06706e-11 | -3.88787731e-5 | -3.88787325e-5 |

The production force discrepancy is **0.008402889%**. Its denominator is
`max(|F_global|, |M_global|/cut_radius, 1 N)`. Relative to the actual 10 N force,
the discrepancy is **0.051136289%**, almost entirely the 5.11 mN axial residual.
Transverse-force agreement is near solver tolerance; axial force is small but
not zero and is not concealed by calling all components roundoff.
The moment denominator is `max(|M_global|, 0.001 N·m)`.

Moving from R to the physical centroid changes Mx by about +0.00308642 N·m.
It changes the solid Mz by about -1.57827e-6 N·m due to its axial residual.
It cannot remove the 0.0385455 N·m **My** deficit. Shell and solid reference-shift
identities close to 8.58e-18 and 3.34e-16 N·m for this case.

| Contribution about R | Bottom flange | Web | Top flange |
|---|---:|---:|---:|
| Shell Fx, N | -37.597921466 | 1.28e-8 | +37.597921489 |
| Shell Fz, N | -0.018758828 | -9.962482329 | -0.018758828 |
| Shell My, N·m | 0.264917422272 | 0.090165155359 | 0.264917422437 |
| Solid owned-node My, N·m | 0.261302115840 | 0.058695013155 | 0.261457352952 |

The solid nodal partition assigns shared boundary nodes to the flange first,
once. It is bookkeeping, **not a unique physical flange/web traction split**.
The full JSON also contains a separate physical face-quadrature partition.
The total shell rotational nodal couple is My = 0.003465585569 N·m; the rest
comes from force lever arms. Thus omitting nodal couples cannot explain the
observed discrepancy and is not an acceptable correction.

There are 640 cut facets, 3840 facet-node visits and 1377 unique cut nodes;
duplicate cut facets = 0. Independent solid element assembly agrees with the
stored cut actions to roughly 1e-12 N / 1e-14 N·m in this case. Over all
30 component cases, the largest differences were 1.12e-10 N and
3.20e-13 N·m. The independently integrated face area is 72 mm².
The recovered-stress integral instead gives Fz ≈ -12.0472 N and
My ≈ 0.584349 N·m: it is not an alternative conservative force calculation.

Interface half-work is 8.0000831712e-6 J versus strain energy
8.0000831716e-6 J. This checks work accounting; it does **not** prove that the
imposed boundary field is the correct physical one or quantify artificial
constraint energy against a universal threshold.

## Causal analytic section check

For width W, height H, web tw and flange tf, the native I-section is

```
A_native = 2 W tf + tw (H - 2 tf)
Iy_native = [W H³ - (W - tw)(H - 2 tf)³] / 12
Iy_shell = 2 W tf [(H - tf)²/4 + tf²/12] + tw (H - tf)³/12
```

The extra shell area is `tw*tf`; the extra Iy is
`tw*((H-tf)³ - (H-2tf)³)/12`. Here these are 4 mm² and 169.333333 mm⁴.
The shell/native Iz values are 585.333333 / 584 mm⁴. This is a source-section
model difference, not duplicated solid mesh ownership. For this base geometry,
even eliminating axial mesh error leaves the pure-bending relative moment
deficit `1 - Iy_native/Iy_shell = 5.993393%`, above the 5% gate.

The diagnostic imposes the following **manufactured** nu=0 parent field:

```
k = 1 / (E Iy_native)
ux = k x z; uy = 0; uz = -k x²/2; theta_y = k x
```

It overwrites only the diagnostic parent displacement vector. It is not a
global solve, load case certificate or candidate result. At the cut, the
compatible reconstruction gives the correct axial trace; the solid transverse
DOFs remain free. The native T10 solid's exact bending moment is 1 N·m.

The Q4 web's interpolated quadratic uz produces parasitic membrane shear
`gamma_xz = k*(x - x_element_center)`. At nu=0 this adds effective
`Iy_shear = A_web*hx²/24`, with `A_web = tw*(H-tf)`. The drilling residual is
half that shear, and its penalty is `1e-3 G`, adding `Iy_drill = Iy_shear/4000`.
Therefore the predicted discrete shell My is

```
(Iy_shell + A_web*hx²/24*(1 + 1e-3/4)) / Iy_native
```

| Parent hx | Predicted/measured shell My, N·m | Solid My, N·m | Discrepancy |
|---|---:|---:|---:|
| 3 mm | 1.067709321662 | 1.000000000000 | 6.341550% |
| 1.5 mm | 1.064743595476 | 1.000000000000 | 6.080675% |

Both 18 and 42 mm cuts reproduce these values. Across the I and Channel
manufactured cases, the analytic shell prediction residual is at most
3.11e-15 N·m and the local solid residual at most 1.30e-11 N·m. The assertions
are 1e-9 and 1e-7 N·m respectively; these are diagnostic identities, not relaxed
engineering certification tolerances. A genuinely solved nu=0 I parent under
pure 1 N·m also gives a local moment of approximately 0.9365845 N·m, consistent
with the stiffness ratio. Refining only the local solid cannot correct this.

## I-beam cases and remaining discrepancy

All rows use nu=0.3 and global/local h=3/3 mm unless shown otherwise. There is
no production before/after improvement: these are additional diagnostic cases.

| Geometry and load | 18 mm cut moment error | 42 mm cut moment error | 5% bound |
|---|---:|---:|---|
| Original I, pure My | 5.878829% | 6.132263% | FAIL |
| Original I, Fz + My | 6.216945% | 9.083951% | FAIL |
| W14/H20/tw1.5/tf2.5 mm, pure My | 3.765649% | 4.025405% | PASS for these moments |
| Same changed section, Fz + My | 3.542587% | 5.626657% | FAIL at farther cut |
| Original I, Fz + My, global h1.5 mm | 5.773633% | 8.589826% | FAIL |
| Original I, Fz + My, nu=0 | 6.939772% | 9.620395% | FAIL |
| Original I, Fz + My, nu=0, global h1.5 mm | 6.615186% | 9.196774% | FAIL |

Local refinement alone at the 18 mm combined cut changes the moment error
from 6.216945% to 6.419340%; selected stress changes from 1.958240 to
1.953390 MPa, while raw peak increases from 2.602549 to 2.746130 MPa.
The original reproduced full-solid reference gives 2.061075 MPa on the selected
path, so this is not selected-stress closure either. The original cut study's
selected-stress error is 4.99–5.39% and displacement error 3.17–3.97%.

The combined-load excess survives nu=0, so Poisson restraint is not its sole
cause. The I junction gradient projection residual is about 1.27e-6, with
maximum corrections about 7.2 nm for the base nu=0.3 cases. It is nonzero and
must not be silently discarded. The axial trace contains global shear/warping
and local wall deformation beyond the uniform-curvature analytic state.

## Channel bounded follow-up

The Channel does **not** have the I-section's 4 mm² excess area: its shell and
native areas are both 72 mm². Its shell Iy is 2628 rather than 2656 mm⁴.
The wall partition exchanges flange-root and web material at different lever
arms. Under the manufactured nu=0 field, shell My is 0.993412132907 at h3 mm
and 0.990446406721 at h1.5 mm, while solid My is 1 N·m. The same analytic
shear/drilling equation predicts both. This validates the audited algebra;
it does not imply identical physical section stiffness.

The limited global/local 2×2 check at cut 18 mm gives:

| Global/local h, mm | Selected stress, MPa | Raw peak, MPa | Moment error |
|---|---:|---:|---:|
| 3 / 3 | 2.249225 | 5.746910 | 2.885780% |
| 3 / 2 | 2.243941 | 6.105049 | 2.669608% |
| 1.5 / 3 | 2.258882 | 5.823060 | 3.679443% |
| 1.5 / 2 | 2.258303 | 6.184017 | 3.462184% |

Local selected stress changes by 0.235% or 0.026%, but raw peak grows by
6.23% or 6.20%. Global refinement changes selected stress by 0.43–0.64%.
This is consistent with a locally resolving selected metric and an unresolved
peak; two meshes do not establish a singularity or certify the hotspot.
The two-branch gradient residual is effectively zero, which is expected for
two independent transverse directions and is not independent accuracy proof.

At global/local h3/3 mm, moving the cut from 18 to 42 mm changes selected
stress from 2.249225 to 2.129209 MPa (5.34%) and displacement by 7.43%.
Moment errors remain below 5% (2.885780% and 3.380438%). The fixed probe is
at x=12 mm, so these boundaries are 6 and 30 mm away from it.

The added full-solid h2 mm reference has 152439 DOFs / 34560 T10 elements.
Selected stress is 2.110114 MPa, only 0.170% above the accepted h3 mm reference
of 2.106533 MPa; raw peak grows from 5.601125 to 5.971782 MPa. Against this
new reference, the h3/3 mm submodel has selected-stress/displacement errors
of 6.59%/9.38% at the near cut and 0.905%/1.426% at the far cut. Even the fine
near-cut matrix entry has 7.02%/11.59% errors. **Local mesh refinement cannot
repair an inadequate cut location.** Additional middle/far refinement records
are retained in the evidence JSON; their interpretation is summarized below.

The additional middle-cut/far-refinement results are:

| Cut / local h, mm (global h3 mm) | Moment error | Selected stress, MPa | Stress error vs full h2 | Displacement error vs full h2 |
|---|---:|---:|---:|---:|
| 30 / 3 | 3.013103% | 2.141147 | 1.470662% | 2.134892% |
| 42 / 2 | 3.231669% | 2.131721 | 1.023971% | 2.288908% |

Moving from the middle to far cut at h3 changes selected stress by 0.558%,
considerably less than the near-to-middle change. Far-cut local refinement
changes selected stress by 0.118%, but the raw peak still increases from
5.723905 to 6.094467 MPa. This is useful convergence direction, not closure of
all metrics. Channel shell/native centroids also differ: y = -1.638889 versus
-1.666667 mm; Iy values above are about the common z=0 axis. The component
record retains actual centroids and origin-based Iz, so future asymmetric
section/torsion work must not silently substitute one centroid for the other.

Channel remains locally unverified. The data supports investigating cut
placement and the unresolved raw support/junction peak separately. It does
not support declaring the peak a harmless singularity or assuming only one
more local refinement is required.

## 139.104 g Box and gate

The Box remains **LOCAL_UNVERIFIED**, unchanged. Its lateral local peaks and
refinement evidence are incomplete. No production transfer/support path was
changed, so another expensive Box solve would not test a new formulation and
was deliberately omitted. The previous Box records remain authoritative for
its measured global/local values; they were not relabeled as new results.

**SUBMODEL VALIDATION READY: NO.** I-beam moment closure fails the unchanged
5% bound, and Channel cut/hotspot closure is incomplete. Rigid compatibility,
reference shifts and action bookkeeping pass. These are necessary checks,
not a substitute for equivalence of the global and local physical models.

## Recommended next mathematical step for Claude

1. **Repair source-section mechanics first.** Prototype a bounded I-junction
   with the physical clear web `H-2tf`, joined to the flange midsurface through
   offsets of tf/2. Retain one shared junction reference translation/rotation,
   but use `u_face = uJ + thetaJ × offset` at the physical web edge. Derive the
   work-conjugate element transformation T: `K_reference = Tᵀ K_physical T`,
   `f_reference = Tᵀ f_physical`. Demonstrate native A/Iy/Iz and exact rigid
   modes before a member solve. This is a proposed formulation, not implemented
   or validated here. An equivalent variational section partition is possible
   if its junction load path and rigid modes are demonstrated.
2. Apply the same geometry/offset convention consistently to stiffness, mass,
   loads, reactions, stress recovery, geometric stiffness/buckling, source
   mesh hashing and shell→solid mapping. The current shared-node coordinate
   representation does not contain an independent physical edge offset.
   Merely shortening the web would disconnect it; merely reducing its thickness
   cannot preserve both area and inertia. Do not subtract a moment after solve.
3. Repeat the manufactured nu=0 case first. The analytic section discrepancy
   should disappear; quantify the remaining Q4 membrane discretization term
   instead of confusing it with junction transfer. Preserve the drilling
   stabilization until a separately validated alternative is available.
4. Repeat solved pure bending, then Fz+My, using both supplied sections and
   cuts 18/30/42 mm. Only then isolate the residual combined-load trace using
   cross-section warping/axial displacement plots and projection residuals.
   Compare against the matched full solid before changing cut policy.
5. For Channel, continue from the far cut and h2 mm full reference. Resolve
   peak location/ownership and a selected metric separately; preserve raw peak.
   Finish cut/global/local refinement before returning to Box certification.

### Ranked remaining hypotheses

| Priority | Hypothesis / evidence | Next discriminator |
|---|---|---|
| Proven | I shell material overlap gives wrong section stiffness | Work-conjugate physical-edge offset/partition patch and manufactured bend |
| High, residual | Combined-load global axial/warping trace and mixed-cut shear distribution differ from the solid | After section repair, compare full-solid and shell ux(y,z) at each cut, then separate shear-only loading |
| Medium | Non-affine I junction projection contributes to the remaining combined-load error | Retain projection residual/correction; compare recovered trace against full solid, not an arbitrary unprojected wall |
| Medium | Local/support discretization affects peaks and small axial residual | Refine local mesh with a trusted boundary field; report weak equilibrium and raw peak separately |
| Secondary | Poisson restraint at the fixed end | nu=0 already retains the combined error; cannot explain it alone |
| Ruled out here | Different moment references, duplicate cut facets/nodes, missed nodal couples, reaction summation bug | Independent shifts and element-action identities already pass |

## Files, validation and limits

New code: `tests/bench_phase23a_junction.c`, built through the existing Makefile
test/benchmark rule. It reuses `bench_phase23_submodel.c`'s exact fixture and
adds `shell_actions`, `weak_solid`, `inspect`, manufactured bending assertions
and a one-reference Channel mode. No production function was modified.

Relevant production locations for the next change:

- `src/structural/reduced_mesh.c:lab_reduced_walls, region_mesh`: physical versus
  midsurface wall extents, shared DOFs and mesh hashing.
- `src/structural/shell.c:lab_shell_element, lab_shell_recover`: generalized
  strain/resultant conventions, Q4 membrane, MITC4 shear, drilling and Kg.
- `src/structural/junction.c:branch, lab_submodel_junction`: common junction jet.
- `src/structural/submodel.c`: mapping, `discrete_section`, `mixed_traction`,
  `lab_submodel_equilibrium` and the unchanged 5% balance gate.
- `src/structural/boundary.c:lab_resultant` and consistent face loading;
  `src/structural/quadratic.c`: T10 stiffness/shape integration.

Focused release checks passed: `test_submodel_closure`, `test_submodel_transfer`,
`test_boundary_submodel`, `test_reduced_elements`, `test_reduced_structural`,
`test_mode_tracking`, `test_shell_verification`, and `bench_phase22`. The
original Phase 23 I study and the added component/analytic assertions passed
as diagnostic executions; **their engineering moment gate still fails**.

The Phase 22 canonical discrepancy is still **0.749127%**, with the unchanged
`<0.75%` assertion. Junction patch maximum error is **4.47028007668e-19 m**;
order error is zero, and reconstructed rigid strain is 6.66133814775e-16.

ASan and UBSan passed on closure, transfer, boundary, solved and manufactured
component paths, and the added full-reference path. Configuration:
Clang 18 runtime under `tmp/clang-runtime`, `-O1 -fno-omit-frame-pointer
-fsanitize=address,undefined`, `ASAN_OPTIONS=detect_stack_use_after_return=1:halt_on_error=1`,
`UBSAN_OPTIONS=halt_on_error=1`, no suppressions. Forced-CUDA closure, transfer
and the minimal component audit passed using the existing backend. This is
focused validation, **not a newly rerun full regression or CUDA sanitizer matrix**.
The previous full matrices remain preserved in the Phase 23 report.

The base component audit takes about 6 s at the 18 mm cut / 24 s at 42 mm,
including independent diagnostics; concurrent runs affect timings. The added
Channel h2 mm full solve took 38.93 s. The canonical full solid / shell+local
comparison observed 4.57981× fewer combined DOFs and 12.7561× wall-time ratio
on this run; this is not an isolated GPU benchmark. No production dependency
was added. No tolerance, certification policy, API or UI was changed.

### Things not to change to obtain a pass

- Do not relax 5%, the canonical `<0.75%` assertion, or rigid-motion checks.
- Do not scale transferred rotation/moment or overwrite a measured reaction.
- Do not compare moments about different points or hide the force normalizer.
- Do not replace conservative nodal actions with the unequilibrated recovered
  stress integral, or count shared-node actions more than once.
- Do not classify an increasing raw peak as a harmless singularity from two
  meshes, erase projection residuals, or recertify the Box from this audit.
- Do not implement nonlinear shells while the Part A gate remains NO.

## Git and retained artifacts

Diagnostic implementation commit: `1af74953a32c355965284f6893862ce9ec969cd8`
(`Add shell-solid junction moment and section diagnostics`). The documentation/evidence commit follows it on
`main`; obtain its exact hash with
`git log -1 --format=%H -- docs/PHASE23A_SUBMODEL_CLOSURE_HANDOFF.md`.
The final response records the exact final HEAD and clean-tree check.

The [validation manifest](evidence/phase23a-validation.json) records outcomes,
source hashes, scope and archive checksums. The [log archive](evidence/phase23a-logs.tar.gz)
retains build/test logs and original JSON outputs. The [component record](evidence/phase23a-junction-results.json)
contains argument vectors, full force/moment vectors, wall partitions, geometry,
projection diagnostics, raw/selected stresses and energy. No prior evidence
was discarded. Neither `/data/ai` nor `/data/monitoring` was modified.
