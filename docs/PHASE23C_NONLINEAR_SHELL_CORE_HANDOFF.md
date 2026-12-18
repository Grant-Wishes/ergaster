# Phase 23C — local certification and nonlinear shell core

> **Superseded in part by [Phase 23D](PHASE23D_HANDOFF.md):** the kinematic `long double` jets, the MINRES-only tangent
> solver and the missing stability classification described below were replaced; the formulation, validation values and
> scope stand. This file is kept as the historical record of the Phase 23C state.

Starting commit: `140c0cf01f83fb76a47b687a0e2812e861c9ef57`, branch `main`.

## Part A — bounded local certification

LOCAL SUBMODEL CERTIFICATION READY: YES (2026-10-18).

This gate establishes the transfer mathematics and classification policy for the
bounded native Box/I/Channel fixtures. It does not certify every local peak.
The Phase 23B clear-web geometry, work-conjugate offsets and transfer revision 4
are unchanged.

The permanent suite is `make test-local-certification`. Its source is
`tests/bench_phase23c_local.c`; `tests/run_phase23c.py` checks force, moment,
fixed physical stress path, displacement, two cuts, two or three local meshes,
rigid kinematics and stale-parent invalidation. Evidence from this run is in
`tmp/phase23c/acceptance.json` and the family JSONL files. Box/I use 4/3 mm
local meshes; Channel uses 4/3/2 mm. Cuts retain 30 or 42 mm of the 60 mm member.
The full-solid reference has the same physical section, loads and sleeve support.

| Fixture | Worst interface moment error | Selected path/reference error | Displacement/reference error |
|---|---:|---:|---:|
| Box | 2.191832% | 1.489703% | 1.848864% |
| I-beam | 0.601748% | 0.501572% | 0.577598% |
| Channel | 3.231669% | 1.600681% | 4.518196% |

The acceptance bound remains 5%. Fine-mesh cut changes are at most 0.579161%
for selected stress and 1.292924% for displacement. Every fixture passes stale
parent invalidation. The Box/I test is a bounded regression, not a claim of
three-level local asymptotic convergence.

### Channel hotspot interpretation

The stress certification metric is the maximum von Mises of membrane plus
linear bending on the fixed physical through-thickness path, evaluated using
`lab_structural_stress_linearize`. Paths are at x=12 mm (support) or x=48 mm
(load), y=2 mm, z=6..8 mm. Raw quadrature maxima, path raw maxima, regional
volume-weighted values and junction regional values remain separate. There is
no implemented solid nodal recovery: the fixture reports `recovered: null`.
No smoothing is substituted for a raw peak.

The load-end selected paths are CONVERGED/GOOD at both cuts. The support-end
30 mm path is CONVERGED/GOOD; the 42 mm path is oscillatory/FAIR despite small
changes. Raw support peaks grow under refinement: last relative changes about
6.04% and 6.08%, giving SINGULARITY_SUSPECTED/POOR under the existing convergence
policy. Load-end submodel raw peaks are FAIR or HOTSPOT_SENSITIVE and mostly lie on elements
incident to actual artificial-cut nodes. At the 42 mm cut the 3 mm mesh
peak instead lies in the physical load zone; this movement is part of the
HOTSPOT_SENSITIVE evidence. Cut-adjacent peaks are labeled
SUBMODEL_TRANSFER_BOUNDARY, with the submodel definition as source. This
classification uses tetrahedron containment and cut-node ownership, not a
distance-based exclusion. Peaks and all convergence gates are retained. The Channel therefore
remains LOCAL_UNVERIFIED for peak certification; its transfer gate passes.
The full-solid support peak is located on the physical support zone, and grows
from about 5.60 to 5.97 MPa between the 3 and 2 mm meshes. The selected support
path is stable at about 2.11 MPa. This is evidence of a support-edge singularity,
not proof that the physical fixture can carry arbitrary load.

The fine Channel junction-region means (MPa) are 2.0193 full solid versus
2.0615/2.0418 local at the load-end physical band, and 2.8822 full solid versus
2.9826/2.9631 local at the support-end band (30/42 mm retained spans). Regional
volume means and maxima are also retained. These fixed-region comparisons
support transfer closure; they do not certify the growing raw support-edge
maximum. T10 recovered nodal stress is explicitly unavailable.

### 139.104 g Box

Final status: **LOCAL_UNVERIFIED**.

| Fresh global Shell result | Vertical | Lateral |
|---|---:|---:|
| Maximum displacement | 1.023489 mm | 3.142508 mm |
| Raw shell stress | 110.145429 MPa | 181.709883 MPa |
| First modal frequency | 484.512713 Hz | 484.512713 Hz |
| Tracked fine eigen-buckling factor | 14.947005 | 3.001425 |
| Buckling evidence | POOR, criterion not met | FAIR, criterion not met |

The finest modes retain support-zone participation of 87.46% and 62.29%; the
tracked cluster/subspace information is preserved. This recheck does not assert
that every global gate passes. The local and buckling uncertainties both remain.
 The current load/support definitions were
re-solved in both vertical and lateral studies with 30/60 mm retained spans
and 12/8/6 mm local targets. Completed interfaces remain below 5%; the largest
moment discrepancy is about 2.64%. At 30 mm, the lateral support selected path
is 140.945 / 145.502 / 140.717 MPa, whereas raw peaks are
179.334 / 191.891 / 280.651 MPa. The vertical support path is
75.727 / 82.397 / 77.176 MPa. These oscillating local metrics cannot certify the
local region. Long finest submodels hit the existing 24-million-nonzero limit
or bounded 118-second solve cancellation. No tolerance or resource limit was
relaxed. Runtime of the bounded Box recheck was 568.854 seconds.

Raw stress above an allowable at an unresolved support edge does not alone
establish PHYSICALLY_INFEASIBLE. Nor does a passing global model establish
RECERTIFIED. Results and explicit path definitions are retained in
`tmp/phase23c/box139/results.json`.

### Frozen certification policy

`tools/autodesign/local_verification.py` distinguishes the global gate from
load, support, junction and local-submodel gates. A certificate records the
configured required local gates. All required gates must be PASS to complete
a certificate; an omitted required junction remains UNVERIFIED. A global pass
with unresolved locals is GLOBAL_PASS_LOCAL_UNVERIFIED. Tests cover a required
junction, failure, missing evidence and invalid gate configuration.

## Part B — implementation and validation

The Part A gate passed before nonlinear production code was added. The core is
CR-MITC4 v1, integrated into the existing Phase 14 nonlinear driver. No
arc-length, imperfection, nonlinear-buckling or postbuckling implementation was
added. The earlier Phase 23 stops remain valid historical decisions; this work
builds on the Phase 23B transfer closure rather than deleting or weakening it.

### Exact formulation and conventions

Files: `src/structural/nonlinear_shell.c`, `include/lab/nonlinear_shell.h`, and
the separated reference forms in `src/structural/shell.c`.

Each reference node has six coordinates `(u_x,u_y,u_z,theta_x,theta_y,theta_z)`.
`theta` is a **total spatial rotation vector**, in radians. Its director/frame
rotation is `R_i = exp([theta_i]x)`, evaluated with Rodrigues' formula and
small-angle series. Newton adds a correction to this coordinate chart; it does
not treat the vector as three infinitesimal Euler angles. The total rotation
norm must remain below `pi - 1e-6`. There is no hidden director history: every
trial reconstructs rotations from its own total coordinates. Thus restoring
accepted coordinates restores all rotation/director state.

Let `R0` contain the reference element frame as columns. The reference must be
one of the existing rectangular planar quads. Reference coordinates `X_i` are
never overwritten. Current coordinates are `x_i=X_i+u_i`; `c0` and `c` are the
four-node centroids. The current first axis is the normalized mean of the two
opposite longitudinal edges. The normal is the normalized cross product of
that axis and the mean transverse edges; the second axis completes a right
handed frame `Rc`. This construction is objective under a superposed rigid
rotation. The deformation coordinates are

```
d_i = Rc^T (x_i-c) - R0^T (X_i-c0)
phi_i = log(Rc^T exp([theta_i]x) R0)
q_local = [d_0,phi_0,...,d_3,phi_3]
```

The existing reference MITC4 bilinear forms are separated into membrane,
bending, tied transverse shear, and drilling stabilization matrices `K_s`.
They retain the same quadrature, 5/6 shear factor and explicit 1e-3 Gt drilling
coefficient. The energy and its exact derivatives are

```
U_s = 1/2 q_local^T K_s q_local
f_int = J^T K q_local
K_t = J^T K J + sum_a (K q_local)_a H(q_local_a)
J = d(q_local)/d(q_global),  K = sum_s K_s
```

This is an energy-derived **small-corotated-strain, large-rotation** formulation,
not a finite-strain shell material law and not a linear element with updated
coordinates. The second term and the rotation/frame derivatives in `J` are
required geometric/transformation terms. An element-private, fixed-size
second-order differentiator evaluates these derivatives. It is not a new solver
framework or dependency. Production residuals/tangents do not use finite
differences; independent finite differences are used only in tests.

Kinematic scalar values use C `long double` to avoid subtractive loss in thin,
small-load bending. Jet derivatives, sparse assembly and the solve use double.
This choice is measured on DGX Spark; other platforms with a narrower
`long double` must rerun the linear-limit tests. It is an optimization target,
not permission to relax tolerances or replace the tangent with a fitted one.

The element rejects collapsed chords, projected corner area ratios <=0.05,
relative director/frame rotations with cosine below -0.95, severe element
warping (local out-of-plane coordinate >0.25 of the shorter reference edge),
and rotation-chart violations. These are bounded formulation diagnostics,
not failure allowables. The existing large-strain warning is also raised for
large midsurface corotated strains. Failed evaluations leave the caller's
output unchanged.

### Shared Newton driver and work

`src/structural/nonlinear_solve.c` dispatches shell element assembly within the
same Newton, adaptive stepping, secant prediction, line search, rollback,
progress callback and commit loop used by nonlinear solids. Shell translational
and rotational convergence norms use the fixed reference bounding-box length:
rotation corrections are multiplied by L, generalized moments divided by L.
This keeps residual and correction norms dimensionally consistent.

For a descent Newton direction, conservative elastic shells use Armijo decrease
of `Pi=U-lambda*F_ref dot q`. This avoids the severe thin-shell membrane/bending
bias of a residual-norm merit. A non-descent direction retains the existing
residual merit. Acceptance still requires **both** configured residual and
correction tolerances. The solid merit and constitutive paths are unchanged.
The same CPU MINRES tangent solve is used; all its matrix-vector products now
use the existing compensated sparse multiply. This fixed a reproducible
fine-strip true-residual stagnation without modifying the operator or tolerance.
Only the IC preconditioner receives the existing shift, never the tangent.

Both force factors and prescribed-coordinate factors use the existing
`structural.path` records. Failed increments restore accepted coordinates and
trial fields are never published. Failure and cancellation return no result;
the Project revision is unchanged. Shell state allocation, cancellation after
an accepted increment, forced increment failure, rollback and successful repeat
are covered by 63 allocation-failure points plus explicit failure tests.

The external work is the accepted-path trapezoidal integral, including
prescribed reactions. Its difference from internal energy is therefore
step-size dependent; it is not expected to vanish exactly at a finite load step.
Membrane, bending, shear and drilling energies are stored separately. Drilling
is explicitly stabilization energy, not physical membrane energy.

### Loads, supports, reactions and bounded scope

Supported: isotropic elastic zero-offset rectangular-reference shells; dead
reference distributed force/traction, reference-direction pressure, gravity,
and Phase 22 distributed/remote force patterns whose assembled rotational
loads vanish. Pressure is **not follower pressure**. The API test proves equal
response for physically identical reference traction, pressure and gravity.
Load factors act on the reference load pattern, not an updated current-area
pressure. Ordinary fixed/pinned/roller constraints and prescribed translation
coordinates use the existing selection architecture.

Explicitly excluded: J2, contact, composites/hyperelastic shell materials,
thermal fields/property tables, nonzero material offsets, applied nodal
couples, and moving remote-support reference rotations. In particular the
Phase 23B I-beam offset formulation remains validated **for linear models**;
its finite-rotation load work has not been asserted merely by reusing the linear
`theta cross r` formula. The nonlinear driver rejects those offsets. No model
parameter or physical load is scaled to avoid this restriction.

Nodal rotational reactions are conjugate to the total rotation-vector chart.
`lab_nonlinear_shell_spatial_moment` converts them to spatial torque:

```
m = J_left(theta)^(-T) Q
  = Q + 1/2 theta cross Q + A theta cross (theta cross Q)
A = [1 - (angle/2) cot(angle/2)] / angle^2
```

`boundary.c` uses these torques and **current** nodal positions for nonlinear
reaction equilibrium. Requested/applied reference load-transfer conservation
remains a reference-configuration statement. The large-strip current force and
moment closure is approximately 1.4e-15 and 3.4e-15, respectively. Rotational
virtual work is checked independently by differencing rotation matrices.

Submodel creation still requires a **linear** global result. Phase 23C does
not claim a nonlinear global-to-local T10 transfer. The existing local and
regional stress tools continue to reject unsupported nonlinear results.
Shell section stresses are in the **current corotating element frame**.
The native display uses current geometry/normals; initial geometry remains
available as the reference overlay.

### Integration, persistence and API/UI

`idealization=SHELL (2)`, `analysis=NONLINEAR_STATIC (type 2)` uses the existing
structural study architecture. Explicit settings must use `geometric=1`.
The Advanced inspector sets this for a new nonlinear Shell configuration.
The existing analysis selector, step/tolerance/line-search fields and increment
plot are reused; no continuation or imperfection controls were added.

Grouped API v2 tools are unchanged in identity: `structural.study.set`,
`structural.nonlinear.set`, `structural.path.set`, `structural.solve`,
`structural.result.nonlinear`, `structural.curve`, result summary/probe/store.
Evidence adds formulation version and separate energies. Element probes report
the current corotating frame reconstructed from the frozen result definition.
Node probes expose both spatial reaction torque and its rotation-vector-conjugate
value. Nonlinear nodal stress recovery is explicitly unsupported until tensor
transport between current element frames is validated. A separate
`CorotationalMITC4Shell` model card records the scope.

The nonlinear companion payload is now **LABNL002, version 2**, including the
formulation discriminator and four energy fields. Dimension validation handles
six-DOF reduced meshes. LABNL001 is explicitly unsupported under the project's
forward-only policy; old nonlinear results must be recomputed. Linear result,
mesh and submodel payload versions are unchanged. Shell and solid current
roundtrips pass; existing format validation remains active.

### Scientific validation

`tests/test_nonlinear_shell.c`:

- Rigid translation, 90-degree rotation, arbitrary-axis 2.4-radian rotation,
  and combined motion: maximum local deformation 1.682e-16; maximum energy
  6.148e-25 J at E=2e8 Pa. Maximum stress 6.96e-8 Pa is roundoff relative to E.
- Superposed rigid motion of an already deformed state: energy change 5.11e-14
  relative, so objectivity is tested beyond the undeformed patch.
- Zero-state tangent agrees with existing linear MITC4 to 1.63e-16 relative.
- Independent directional central differences at four small/deformed states
  and a large rotated state: maximum relative tangent error **2.17e-9**.
- Energy-gradient check, positive/finite state checks, distortion and unchanged
  output on failure; spatial-reaction virtual-work error 2.04e-9.

`tests/test_nonlinear_shell_solve.c`:

- Prescribed axial membrane displacement: 2,000,000 N reaction against the
  analytic isotropic membrane solution.
- Three decreasing-load linear-limit families (bending strip, pressure plate,
  combined axial/transverse strip). Final relative differences at factor .01
  are 3.26e-8, 4.88e-8 and 2.35e-5; all decrease with load.
- Large tip-force cantilever: E=1.2e6, nu=0, L=10, width=1, t=.1, F=4.
  [Sze, Liu and Lo (2004), Table 2](https://hub.hku.hk/bitstream/10722/54269/2/92945.pdf)
  gives shortening 3.286 and transverse displacement 6.698. The 8-division
  solution is 3.276218/6.693200 (errors .2977%/.0717%); the 16-division solution
  is 3.286179/6.698379 (errors **.00544%/.00566%**).
- Large-deflection square plate: a=1, h=.01, E=2e8, nu=.316,
  p*a^4/(E*h^4)=134.9. Clamp transverse displacement/rotations and normal
  in-plane edge displacement, but allow tangential edge displacement, matching
  [Levy, NACA TR-740, Table 5](https://ntrs.nasa.gov/citations/19930091819).
  The reference w/h is 1.121. The 4/8/16 meshes give 1.266798 / 1.140208 /
  1.118122, errors 13.006% / 1.7135% / **.2568%**. The coarse result is retained,
  not hidden. Membrane stretching reduces deflection below the linear response.
  The historical reference itself estimates finite series error below 2%.
- Energy/work discrepancy is bounded below .5% in the canonical load paths;
  representative fine-strip discrepancy is .1013%, fine-plate .1818%.
- Current result storage and immutable definition roundtrips are checked.

These validate the stated bounded foundation. They do not establish arbitrary
shell topology, large strain, limit-point traversal, ultimate strength or a
validated nonlinear I/Channel finalist workflow.

### Performance on DGX Spark

CPU reference, optimized C17 release build; no new GPU physics kernel:

| Case | DOFs | Accepted increments | Newton iterations | Assembly | Tangent solve | Total |
|---|---:|---:|---:|---:|---:|---:|
| Cantilever 16 divisions | 306 | 26 | 143 | about 72.1 s | .66 s | 72.8 s |
| Plate 8x8 | 486 | 10 | 46 | 45.4 s | .18 s | 45.6 s |
| Plate 16x16 | 1,734 | 10 | 46 | 182.441 s | 1.177 s | 183.634 s |

The first exact derivative implementation is assembly dominated. Optimize the
bounded jet operations/reference-form caching against these tests before
spending effort on GPU shell kinematics. AUTO uses the CPU nonlinear path;
forced CUDA nonlinear tangents are rejected because the current CUDA structural
path assumes SPD systems. Existing linear/modal/buckling CUDA checks remain
separate. The canonical linear Shell+local T10 comparison in this run retains
0.749127% stress discrepancy, 4.57981x fewer combined DOFs, and 12.68x speedup
(1.506 s combined vs 19.100 s full solid), under its existing <0.75% assertion.

### Exact handoff map and things not to change

- `nonlinear_shell.c`: Rodrigues/logarithm, current frame, deformation jets,
  exact force/Hessian, quality guards, spatial reaction conversion.
- `shell.c:lab_shell_local_parts`: existing reference energies, separated.
- `nonlinear_solve.c:assemble_shell/increment/lab_nonlinear_run`: six-DOF
  integration in the shared driver, conservative merit, work and energy evidence.
- `reduced_solve.c`: nonlinear study routing and explicit unsupported load/
  offset/support combinations. `solve.c` forwards progress observers.
- `nonlinear_storage.c`, `nonlinear.h`, `storage.c`: current nonlinear payload
  and reduced-result dimension checks.
- `boundary.c:current_resultant`: work-conjugate nonlinear torque/current arms;
  `transfer_face_owner`: topological cut-node ownership of artificial-cut hotspots.
- `minres.c`: compensated matvec, unchanged true-residual acceptance.
- `agent/structural.c`, native structural editor/view/acceptance, model cards:
  existing grouped evidence and focused UI extensions.
- `bench_phase23c_local.c`, `run_phase23c.py`, local policy and Box runner:
  permanent Part A fixtures, honest metrics and configured required gates.

Do not change the Phase 23B clear-web/offset mathematics, the 5% interface
bound, the canonical <0.75% stress assertion, raw peak retention, cluster
tracking or the separation of global/local certification to obtain a green
result. Do not interpret a singularity-suspected peak as a waived local gate.
Do not enable applied finite couples or offset junctions without deriving their
external virtual work. Do not mix J2 solid constitutive states into shells.

Claude's intended next sequence is **Arc-length -> Imperfections -> Nonlinear
buckling -> Postbuckling -> AutoDesign finalist gate**, using this same driver.
Before applying that sequence to I/Channel finalists, extend and validate the
finite-rotation offset/load work and local nonlinear-transfer scope. Add load-
step and mesh studies for each new path; preserve the current exact derivative
implementation as an oracle if optimizing it. Box local refinement and fixture
modeling remain pending independently of the nonlinear core.

### Commands and evidence locations

```
make test-local-certification
make test-nonlinear-shell
build/release/test_nonlinear_shell_solve plate16
python3 tools/run_acceptance.py build/release/lab --structural-acceptance
```

The focused matrix and raw logs are under `tmp/phase23c/`: `acceptance.json`,
family JSONL files, `box139/results.json`, `nonlinear-element-final.log`,
`nonlinear-*-published.log`, `nonlinear-plate16-final.log`, `regression/results.json`,
sanitizer matrices, API/UI logs, and CUDA logs. No production dependency was
added. No unrelated CFD/electronics campaign was rerun.


### Final validation and repository record

The implementation and evidence were completed on `main`, from exact baseline
`140c0cf01f83fb76a47b687a0e2812e861c9ef57`. Coherent implementation commits:

- `4a181ff137d41b286d2ab957251f237f790d96ba`: bounded global/local acceptance,
  fresh Box investigation and explicit required local certification gates.
- `705df0522e17e4a7babfc047f83989751ddca6f4`: objective nonlinear shell core,
  shared Newton integration, cut provenance, API/UI, persistence and tests.
- The following documentation commit archives this handoff and the evidence;
  its exact hash is reported in the final delivery (`git log -1`).

| Validation | Result and scope |
|---|---|
| Box/I/Channel permanent acceptance | PASS; unchanged 5% interface bound, two cuts, local refinement, stale invalidation |
| Phase 22 canonical stress | PASS, 0.749127%, unchanged <0.75% assertion |
| Phase 23B rigid/offset reconstruction | PASS; preserved near-machine-precision patch behavior |
| Focused current structural regression | PASS, 17 executables: Beam, linear Shell, T10, modal/buckling clusters, nonlinear solid, plasticity, formats and submodels |
| Nonlinear shell formulation tests | PASS, rigid and superposed motion, energy gradient/Hessian, linear limit, membrane, plate/strip, distortion |
| Nonlinear driver failure paths | PASS, 63 allocation injections, cancellation after acceptance, failed increments, rollback/repeat and unsupported combinations |
| Grouped API v2 | PASS, immutable results, configure/solve/curve/store, current-frame probes, scope rejection and pressure/traction/gravity equivalence |
| Native UI | PASS, 96 checks including nonlinear shell result and increment plot |
| ASan + UBSan | PASS on nonlinear shell element/solve/failure/API, nonlinear solid, general solver, linear shell recovery, submodel and offset paths |
| Existing CUDA structural smoke | PASS, FP64 static/modal/buckling, wall resultants and submodel transfer; nonlinear CUDA not enabled |
| Production dependencies | NONE |

Sanitizers use the established Clang 18 runtime under
`/data/lab/tmp/clang-runtime`, `-fsanitize=address,undefined`,
`-fno-omit-frame-pointer`, `ASAN_OPTIONS=detect_stack_use_after_return=1:halt_on_error=1`
and `UBSAN_OPTIONS=halt_on_error=1`, with no suppressions. An initial nonlinear
solid sanitizer harness timed out at 300 seconds; a 900-second bounded rerun
completed in 348.6 seconds with no finding. It was a harness timeout, not a
scientific tolerance change. Final frame/reaction and cut-node classification
paths were rerun under both sanitizers.

The reviewable records are committed in [docs/evidence/phase23c](evidence/phase23c/manifest.json).
The manifest records hashes for the full family measurements, bounded Box
recheck, canonical data, nonlinear benchmark logs, regression/sanitizer matrices,
API/UI and CUDA smoke. Scratch includes the additional diagnostic iterations.
No scientific tolerance was relaxed. No arc-length, imperfection, nonlinear
buckling, postbuckling or new phase was started.

**Delivery state:** LOCAL SUBMODEL CERTIFICATION READY: YES for the bounded
transfer gate; Channel and 139.104 g Box LOCAL_UNVERIFIED; nonlinear shell core
validated within the explicit scope above. The historical I-beam clear-web and
work-conjugate offset implementation was preserved. Claude owns further
continuation, nonlinear offset work and remaining physical hotspot closure.
