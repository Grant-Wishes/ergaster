# Engineering loads, boundaries and local structural verification

Phase 22 adds explicit engineering boundary definitions and one-way Beam/Shell → T10 submodels to the existing C17 FEM. It does not change legacy load records implicitly. All coordinates, forces, moments, lengths and stresses in the API are SI.

## Audit and compatibility

Before Phase 22, load type 0 split a resultant equally among selected nodes; type 4 did the same for reduced nodal moments. Type 6 already integrated uniform resultant traction over solid boundary facets or shell free edges. Types 1/2 are traction/pressure, 3 is gravity and 5 is a line load. The new implementation retains these paths when no engineering boundary refers to the source. An ordinary Fixed support remains available.

Solid supports constrain selected translation components. Reduced supports constrain selected translation/rotation components. Semantic start/end/wall, construction plane, coordinate point and box selectors are persistent engineering definitions. No new public node-ID setup is required.

A `structural.boundary` record refers to one existing load or support source. It adds the reference point, moment, integration surface, physical zone reach and mandatory provenance. One boundary per source avoids conflicting meanings. New records use the current forward-only project format; old projects without them keep their old semantics. NumericalEvidence uses LABVER05; unsupported old evidence formats are explicitly rejected. Local result provenance is a checksummed LABSUB04 (transfer version 4) companion to the existing immutable structural result.

## Loads and coupling

| kind | Engineering meaning |
|---|---|
| 0 | Uniform measure-distributed resultant |
| 1 | Remote force and moment, weighted distributing coupling |
| 2 | Uniform compressive bearing traction on a plane |
| 3 | Fixed region |
| 4 | Pinned reduced coordinate point: three translations fixed, rotations free |
| 5 | Roller region: one global-axis translation fixed |
| 6 | Prescribed rigid reference motion on a region |

For loads, the source supplies `x,y,z` resultant force in N. The boundary supplies `mx,my,mz` in N·m about `ox,oy,oz`. `surface=0` means solid facets or shell free edges; `surface=1` means shell faces. A beam uses one section station and six generalized forces. `zone` is an explicit physical reach in metres; it is independent of mesh size. The source must be force type 0 or 6; incompatible combinations are rejected.

On the selected continuum measure Ω, let A=∫dΩ, c=∫x dΩ/A, r=x−c, and

```
Mc = Mref − (c − reference) × F
J  = ∫ (|r|² I − r⊗r) dΩ
J ω = Mc
t(x) = F/A + ω × r
fi = ∫ Ni(x) t(x) dΩ
```

This is a bounded minimum traction-norm distributing load, not a free rigid-body MPC. It introduces only the affine traction needed to carry the requested force and moment. A three-dimensional surface is integrated consistently with its original T3/T6 shapes; a flat shell uses Q4 shapes; shell edges use linear shapes. A box cuts faces geometrically, with a bounded convex polygon clip and degree-three triangle integration. Partial free edges are clipped parametrically and integrated with two Gauss points. A pad wholly inside an element need not contain mesh nodes. Force and moment are checked before the assembled vector is published. Degree-three triangle quadrature has a negative centroid weight; this is an exact consistent integration rule, not a negative bearing pressure.

Rank-deficient regions must be able to carry the requested couple. On a shell straight edge, the null-direction couple is integrated into the shell rotational DOFs. Unsupported solid couples fail. A beam receives the eccentric couple `(reference−station)×F+M`. Bearing mode requires a nonzero force normal to a planar selected face and compression against the outward normal; it is not unilateral contact and cannot certify separation, bolts or friction.

Surface clipping resolves the load definition, not the stress field: refining the mesh is still necessary. A remote force has the declared moment at its reference point; simply moving that point without updating its moment changes the engineering load.

## Supports and resultants

Fixed, pinned and roller semantics are explicit. A remote support prescribes

```
u(P) = Ureference + θreference × (P − reference)
```

and the reduced rotational DOFs where present. This is an infinitely stiff prescribed-motion sleeve/fixture. It is not a flexible support or a general reference DOF with free components. General MPC condensation, elastic connectors and contact hardware are outside this implementation. Pinned support is restricted to a reduced coordinate point; solid users can combine roller regions to define a stable pin-like restraint. Rigid-rank and conflicting-motion checks remain active.

Strong support constraints act on mesh nodes. Their represented extent therefore requires boundary-conforming mesh and refinement review. Load pads, in contrast, use clipped continuum integration. A prescribed rigid sleeve has a real stiffness assumption and can create a sharp support-edge stress singularity.

`structural.boundary.resultants` exposes requested/applied resultants, support reaction, application measure, force/moment transfer errors and whole-model equilibrium residuals about the boundary reference. `structural.boundary.reactions` pages selected support nodes with positions, reaction forces and nodal couples. Load inspection also reports reactions on its contributing FE nodes; shared-node reactions are not attributed to an individual load by superposition. Moment resultants include lever arms and reduced nodal couples; summed force alone is insufficient.

## Zones, hotspots and modes

LoadIntroductionZone and SupportZone bounds come from an actual load/support source and its declared physical reach, with source ID and provenance. Box loads use their physical box; supports use constrained-node bounds. Overlap is assigned to the support first, avoiding double-counted participation. These zones are metadata, never a silent stress exclusion.

Hotspot classes are GLOBAL_STRUCTURAL, LOAD_INTRODUCTION, SUPPORT_ZONE, GEOMETRIC_NOTCH, SINGULARITY_SUSPECTED and UNCLASSIFIED. Native box/I/channel sharp re-entrant corner provenance is recognized from the declared section topology, orientation and wall thickness; a corner tag does not establish failure or a singularity. Single-result classification never asserts SINGULARITY_SUSPECTED: the established Phase 19 refinement evidence supplies that diagnosis. Missing semantic evidence stays unclassified. Raw stress is always retained.

Buckling sampling keeps the Phase 20 canonical grid, MAC, eigenspace/cluster completeness, split/merge and backward tracking. Explicit region participation is

```
fraction(region) = ∑region w |u|² / ∑all w |u|²
```

with canonical surface measure for shell modes. Beam sampling includes the existing radius-scaled rotational components. This is a modal field norm, **not strain energy**. The old field name `load_zone_energy` is retained for compatibility, but its meaning is disclosed. A least-squares rigid translation/rotation fit per section also measures the fraction due to section distortion; >0.5 labels local structural plate behavior. This is a diagnostic, not a buckling failure exemption.

At ≥0.8 participation, load/support modes receive LOAD_ZONE_MODE / SUPPORT_ZONE_MODE. Their factors are retained. No eigenvalue is discarded merely because it is local. Moving to a later structural eigenvalue requires independent proof that the earlier mode represents fixture idealization, including a stable tracked structural cluster and a separate local-region decision. This phase conservatively leaves that gate unverified when such proof is absent; it does not automate an artifact exemption.

## Stress metrics

Shell results retain RAW top/mid/bottom centroid tensors and N/M/Q resultants. Solid results retain centroid and quadrature stress; the reported global VM raw peak scans the quadrature field. Regional maximum, area/volume-weighted mean, percentile, explicit probes and nominal section-envelope extrapolation remain distinct quantities.

`structural.stress.scl` (Phase 23E) linearizes through a wall thickness with exact element-by-element integration, in-plane bending only, wall frame from the geometry, the peak reported and never assessed; `structural.submodel.scl.series` evaluates up to 64 lines on every refined local result in one call and returns the per-level quantities and the NumericalEvidence of the membrane+bending and the membrane series (metrics 4 and 5 of `structural.submodel.evidence`). The method and its validation: [certification policy, I.4](AUTODESIGN_CERTIFICATION_POLICY.md#i4-local-stress-policy-phase-23e). `structural.stress.linearize` (Phase 22) integrates the tensor on an explicit straight path entirely inside a linear solid, all six components in the bending part, Simpson; it is kept for replaying Phase 22 and 23C evidence and is not used by the certification. With path coordinate t∈[0,1], membrane is ∫σdt and bending amplitude is 6∫(t−½)σdt. Von Mises is evaluated after tensor integration, at membrane ± bending. Composite Simpson integration uses an even 2–256 interval count; affine T10 stress is reconstructed from the four quadrature values. The output includes membrane tensor, bending tensor, linearized fibre stress, sampled path peak and untouched global raw peak. The user must choose a meaningful through-thickness classification path; this tool is not a pressure-vessel code certification.

## Global → local submodel

A `structural.submodel` definition names a static Beam/Shell parent study/region and a matching native CAD part/material in a separate linear T10 study. `begin,end` select a partial fraction of the native extrusion. Retained physical ends need their own explicit loads/supports, and retained body loads must also be specified. Uniform parent/local temperatures must match; spatial thermal-field and lumped thermal-runtime transfer are rejected. Interior cut faces receive displacement transfer. This supports load end, support end and an interior span containing flange/web junctions. It does not decompose arbitrary CAD or crop an isolated flange in the section plane.

Shell transfer is bilinear midsurface translation plus bilinear shell rotation crossed with the actual solid-node offset. Flat wall junctions permit extrapolation along the wall by half the maximum declared wall thickness, to cover the sharp solid junction footprint; normal offset remains bounded by the local wall half-thickness plus mapping tolerance. Phase 23 found this junction convention can produce incompatible one-sided displacement traces even for uniform axial strain with Poisson contraction. Junction mapping remains unverified; refinement alone does not establish consistency. There is no nearest-node fallback. Beam transfer linearly interpolates translation and rotation along the span and applies rigid-section kinematics; a sufficiently refined parent is required to resolve bending curvature. Beam mapping is bounded by span; local geometry must be the matching native part.

Only cut-face nodes receive transferred constraints. Local support conflicts fail. Local result evidence records the parent revision, parent definition and mesh hashes, transfer version/hash, mapped-node count, maximum offset and mapping time. Any changed parent definition invalidates the transfer; changing the local span/transfer definition makes a retained result stale. The parent fingerprint is conservative and may invalidate on unrelated material/geometry edits rather than risk reuse.

Each cut exposes the local reaction and global section resultant about a common reference. Force discrepancy is normalized by max(|F|,|M|/section radius,1 N), so pure couples have a meaningful force scale. Moment discrepancy uses max(|M|,0.001 N·m). Either error above 5% produces SUPPORT_TRANSFER_INVALID and prevents local certification. This tolerance is an acceptance bound, not a promise of physical accuracy. For a cut coinciding with a shell mesh row, retained-side element nodal forces and couples now supply a discrete virtual-work resultant if its adjacent elements carry no external nodal loads. The centroid constitutive estimate is retained separately. Cuts inside elements or adjacent to loads explicitly retain that estimate with `discrete_section_actions=false`; no universal correction is applied. Beam sections retain their end-action interpolation. Refine the parent and investigate cut placement.

Local refinement is independent of the global mesh and uses the existing structural solver and AUTO compute policy. `structural.submodel.evidence` requires 3–16 compatible immutable local results with a fixed parent. Metric 0 is regional mean VM; 1 strain energy; 2 interface force norm; 3 linearized stress along `lo→hi`. The parent/mesh/transfer hashes and raw peak accompany every level. NumericalEvidence applies its existing solver, balance, refinement, trend, GCI and confidence checks. It does not turn one local solve into a certificate.

## API v2 and focused UI

The generated record groups expose `structural.boundary.set/list/inspect` and `structural.submodel.set/list/inspect` (and the registry's usual record operations). Additional tools are:

- `structural.boundary.resultants`, `structural.boundary.reactions`;
- `structural.result.zones`, `structural.stress.linearize` (Phase 22 path method), `structural.stress.scl {id,start,end,axial,samples}` (stress classification line, Phase 23E);
- `structural.submodel.solve {id, global, compute:"auto", timeout_s}`;
- `structural.submodel.result.inspect {id:local_result}`;
- `structural.submodel.evidence {ids,lo,hi,axial,metric,tolerance}` (metrics 4 and 5: the SCL series from `lo` to `hi`);
- `structural.submodel.scl.series {ids,lines,tolerance}`: up to 64 lines of nine numbers (start, end, axial) on every refined local result, one call (a call keeps 4,095 bytes of arguments in its audit record: the client sends 24 lines at a time).

All editing uses Command Core and draft permissions. IDs are discovered from the record API, never guessed. Solve budgets and cooperative deadlines remain enforced. There is no API v1.

Structural setup adds Direct/Distributed/Remote/Bearing, support choices and a local-submodel action. Analyze adds Global/Load zone/Support zone/Local submodel views, with actual zone stress statistics and transfer status. Advanced record fields expose the engineering definitions. The Phase 16.1 navigation and existing result visualization remain intact. Zone means across multiple source boxes can overlap; individual regions are available through the API for nonoverlapping engineering metrics.

## Certification and failure policy

The states of a design (`INFEASIBLE`, `UNVERIFIED`, `GLOBAL_PASS_LOCAL_UNVERIFIED`, `COMPLETE_PASS`), the local gate and its rules are defined once, in the
[certification policy](AUTODESIGN_CERTIFICATION_POLICY.md) (Part I). Here only what the mechanisms provide: a suspected mathematical singularity alone cannot reject the global structure and a resolved physical local
failure cannot disappear behind a global pass; the raw peak of a rigid sleeve or pad edge is reported and never enters a verdict, the local verdict is on stress classification lines (below); an unresolved zone is never
waived. The campaign fields `verified` / `GLOBAL_PASS` keep their nominal **global** scope; `design_status` states the wider one. Changing the fixture invalidates an older certificate. No local T10 is added to cheap
search candidates.

## Reproducing the bounded validation

From the repository root:

```sh
make -j4 all test-boundary-submodel build/release/bench_phase22
build/release/bench_phase22
python3 tests/test_boundary_agent.py build/release/labctl
python3 tests/test_local_verification.py
```

`tests/bench_phase22.c` compares Shell + independently refined local T10 against full fine T10, including end regions and persisted parent provenance. `tools/autodesign/phase22_recheck.py --output tmp/phase22-new-recheck --minutes 30` runs the bounded finalist investigation on the CUDA-enabled executable (build with `make CUDA=1 -j4 all` first). Use a fresh output directory. It is an investigation, not an automatic certificate. The accepted Phase 22 measurements and regression commands are in [the report](PHASE22_LOAD_BOUNDARY_SUBMODELING_REPORT.md).

## Method references

Project-owned implementation and validation are authoritative for this bounded capability. Useful methodological comparisons are the [Abaqus distributing/kinematic coupling documentation](https://docs.software.vt.edu/abaqusv2025/English/SIMACAECSTRefMap/simacst-c-coupling.htm), [submodeling overview](https://docs.software.vt.edu/abaqusv2025/English/SIMACAEANLRefMap/simaanl-c-submodeloverview.htm), and [shell-to-solid pipe example](https://docs.software.vt.edu/abaqusv2025/English/SIMACAEEXARefMap/simaexa-c-shellsolidpipe.htm). Ergaster does not claim equivalence to those implementations or import their FEM code.


## Phase 23 continuation: compatible junctions and bounded cut policies

**SUBMODEL VALIDATION READY: NO.** The continuation removes the original wall-ownership jump but does not close the support, source-model and complete refinement gates. The [current report](PHASE23_NONLINEAR_SHELL_POSTBUCKLING_REPORT.md) preserves and links the original attempt. The flat Phase 22 canonical tolerance remains 0.75%.

At each native shared junction line, `junction.c` takes the common nodal translation/rotation and incident one-sided wall translation gradients. A thickness-weighted transverse least-squares jet defines one displacement field. Shared-line displacement and infinitesimal rigid modes are exact. The transverse normal matrix is two-dimensional; ambiguous topology, overlapping junction patches and rank deficiency fail explicitly. This is not independent wall displacement averaging. Opposite flange-gradient disagreement remains in the fit residual.

For maximum incident thickness t and smallest nonzero incident-angle sine s, the common field occupies radius t/s. A cubic smoothstep transitions to the original single-wall field between t/s and 2t/s. These are explicit interpolation neighborhoods, **not Saint-Venant distances**. No old wall field contributes within the overlap core. Current CAD families have orthogonal junctions; arbitrary intersecting CAD surfaces are not supported. The reconstruction is a bounded affine approximation, not a resolved three-dimensional junction constitutive law.

`structural.submodel.set` exposes `cut_policy`:

- **0 — full displacement:** prescribe the single reconstructed vector at all cut nodes. This retains the Phase 22 flat canonical behavior.
- **1 — directional, experimental:** for axis-aligned shell normals, prescribe all translations in the central 10% thickness band and junction patch; elsewhere prescribe the two wall-tangential components. Require normal anchors. Released normal directions receive zero natural traction; this is not a complete transverse shear transfer.
- **2 — mixed support-end cut, experimental:** retain a physical support end, prescribe extrusion-axis displacement on the cut, and apply transverse force plus extrusion-axis torque on complementary free directions. Use discrete global section actions and the existing consistent distributing-load quadrature. Require an axis-aligned extrusion and an unloaded global mesh row; unsupported cuts fail. Axial force and bending moments remain reactions and are checked, not forced to agree.

No cut policy changes the retained physical support or introduces hidden reference pins. The existing rigid-mode support check prevents an underconstrained local model. No nonlinear parent, thermal field, contact or global/local feedback is supported. Directional policy is restricted explicitly; arbitrary coordinate-direction constraints/MPCs were not added.

`structural.submodel.result.inspect` preserves legacy fields and adds `junction_projection` (incident branch count, fit residual, correction, radius, projected-node count), cut policy/released DOFs, applied interface traction and half interface reaction/traction work. Original competing-wall mismatch remains available. Work is a signed diagnostic, **not a universal artificial-stiffness percentage**. For mixed cuts the legacy `local_reaction` field denotes total interface action: constrained reaction plus applied complementary traction, both about the reported interface reference. The applied contribution is also exposed separately.

Single-result diagnostics prioritize `TRANSFER_EQUILIBRIUM_FAILED`, `JUNCTION_PROJECTION_UNVERIFIED`, legacy `JUNCTION_MAPPING_UNVERIFIED`, `CUT_LOCATION_SENSITIVE`, and `LOCAL_REFINEMENT_UNVERIFIED`. A mathematically compatible projection does not produce `SUBMODEL_VERIFIED`. AutoDesign continues to require independent closure and resolved-hotspot evidence. Raw peaks are never replaced by selected-path/region metrics. Source model-form discrepancy is distinct from global mesh convergence.

The Phase 23 continuation introduced transfer version **3 / LABSUB03**, which checksummed the new evidence. Old result companions require recomputation. The current forward-only `STRUCTURAL_SUBMODEL` record adds an explicit trailing cut policy; newly generated records always contain it. No production dependency or second solver is introduced.

Reproduce patch and cut tests with `make test-submodel-closure test-submodel-transfer`. `bench_phase23_submodel FAMILY CASE POLICY [ROLE]` supports family 0 flat / 1 Box / 2 I / 3 Channel; case 0 moment / 1 force+moment / 2 finite pad+sleeve; policy 0/1/2 as above. Policy 2 uses policy 1 for a load-end region because the mixed cut requires a retained physical support. Optional role 0 load / 1 support bounds execution. Full-solid references use actual native I/Channel polygons, not rectangular proxy CAD. Every local sequence still uses the established NumericalEvidence criteria.

The [primary shell-to-solid theory](https://docs.software.vt.edu/abaqusv2025/English/SIMACAETHERefMap/simathe-c-submodeling.htm) describes central-band and tangential constraints and warns about shear at a driven boundary. Ergaster's junction projection and bounded mixed policy are project-owned approximations with their own incomplete validation; equivalence to another implementation is not claimed.

### Support-conforming axial mesh

Solid mesher version 3 inserts finite support-box axial boundaries and normal
plane-support stations into native axis-aligned extrusion sweeps. This prevents
requested mesh size from changing the effective sleeve length. Snap only within
the declared support selection tolerance and only to an actually selectable
layer. Oblique extrusion/box intersections are not reconstructed by this bounded
scheme. Support selection geometry participates in the mesh-cache key; changing
prescribed values alone does not remesh. Existing node/nonzero budgets remain.
Old mesher-version results require recomputation. Quadratic midside nodes alone
do not establish a conforming facet boundary; the tests inspect selected support
reach explicitly.

## Phase 23B physical I-section offsets

The I web now occupies its physical clear height. Its endpoint translations are obtained from shared flange-reference DOFs by `u_p=u_r+theta×r`. Quadrature integrates physical surfaces/edges and maps loads back with `M_r=M_p+r×F`. Discrete interface actions use the same transformed element stiffness and reference-node moment arms; applying the offset twice would be incorrect. Solid cut actions retain unique-node ownership and the corrected reaction-plus-applied-force convention. The common junction jet remains anchored to the shared reference line. Transfer revision 4 / `LABSUB04` and FEM result format 7 require recomputation of earlier results. See [Phase 23B](PHASE23B_IBEAM_JUNCTION_CLOSURE_HANDOFF.md) for the bounded gate, errors and unresolved hotspot scope.
