# Model cards and validity

`include/lab/model_card.h` exposes immutable, project-owned cards for Battery,
DCMotor, Diode, Controller and Coupling. Cards have a name, independent version,
equations, assumptions, parameters, validity notes, references and concrete
validation description. `e.model NAME` inspects them. The cards are compiled
metadata; documents store model/version references and parameters rather than
untrusted executable model text. There is no model-card parser or plugin ABI.

Warnings are explicit runtime outputs: motor limits / unequal SI Ke and Kt,
empty or invalid battery voltage, diode exponent continuation, controller output
saturation, and overly large L/R coupling intervals. Circuit, mixed runtime and
coupling diagnostics expose their warning masks. Experiments capture warnings.
A warning is not a claim of certified physical validity. Nonfinite state, singular
systems, failed Newton convergence and minimum-step exhaustion fail the run.

Generic materials and functional devices remain engineering models with documented
bounds. No temperatures, semiconductor fidelity or hardware MCU timing are implied.

Phase 8 adds project-owned `ThermalNetwork` and `ThermalElectricalCoupling` model
cards (version 1): isothermal nodes, explicit conductances and convection,
backward Euler, partitioned I²R deposition and linear temperature-dependent
resistance. These particular lumped models do not represent spatial FEM/CFD and require users to
refine coupling intervals. Battery thermal behavior is internal-resistance loss
only. Material thermal provenance/validity and per-node limit metadata are
persistent definitions, not certified ratings. No thermal presets claim measured
hardware provenance.

Phase 9 adds `T4Elasticity`, `StructuralStatic`, `StructuralModal` and
`Thermoelastic` to the same discoverable model-card registry. Structural warning
bits: 1 near incompressibility (nu>0.45), 2 quality<0.05, 4 concentrated/nodal
load stress risk, 8 displacement above 5% of the largest element edge, 16 mesh
convergence not established by an individual solve, 32 sampled temperature
outside thermal material validity, 64 unprestressed modal result (static loads/
thermal eigenstrain excluded). A convergence result is a separate immutable
assessment; it does not rewrite prior result warnings. Linear studies do not model yielding. The separate nonlinear J2 cards define that regime; no yield certification is implied.

## Fluid cards (model 1)

The canonical model-card registry now exposes IncompressibleNewtonian,
FluidPipe, FluidPump, FluidNetworkTransient, CartesianProjection, FluidThermal
and FluidSolidExchange. They declare constant rho/mu/cp/k, gauge pressure and
signed flow, Haaland/laminar transition assumptions, synthetic pump curve,
quasisteady tank dynamics, MAC/upwind/central projection, enthalpy transport and
explicit user-specified hA coupling. Example media are unverified/synthetic;
no certified water/air property table is implied. CFD Re>1000 and CAD stair-step
warnings accompany results through UI/API. No turbulence or acoustic model is
silently substituted. See FLUID_NETWORKS.md, CFD.md and FLUID_THERMAL_COUPLING.md.

## Phase 11 actionable numerical limits

Runtime cards add T10Elasticity, ThermalFEM, StrongCoupling and
NumericalVerification. StructuralModal, StructuralStatic, Thermoelastic and
CartesianProjection now describe their version-2 implementations. Assumption
warnings propagate through raw results and NumericalEvidence.

Structural checks: nu>.45 (locking risk), poor tetra quality, nodal-force stress
singularity risk, displacement >5% of body bounding extent, raw strain component
>1%, and declared material temperature limits. These are screening thresholds,
not a yield/failure criterion. Arbitrary modal amplitude is informational; it does
not alone invalidate modal convergence. Thermal FEM checks material temperature
limits; CFD retains Reynolds/CFL/mass checks; electrical current/voltage/model-range
checks now also expose an assembly-roundoff residual floor. Unknown validity is
not converted to a claim of certified model use.

## Advanced structural cards

The runtime registry includes NonlinearStatic, GeometricElasticity,
J2PerfectPlastic, J2IsotropicHardening, AmbientRadiation,
DeformablePlaneContact and PlasticHeatPulse. Their equations, parameter units,
validation and rejected combinations are inspectable through existing Model Card
APIs. Nonlinear warning 256 marks plastic strain beyond the configured calibration
limit; 512 requests independent plastic/contact mesh evidence. Temperature-table
clamping warns; reject is the default. Nonpositive Jacobian and unsupported J2 /
finite-rotation or contact combinations are errors, not warnings.

Contact warnings 1024/2048 screen excessive penetration and penalty conditioning.

## Advanced-fluid model cards

| Model | Current formulation | Evidence / limitations |
|---|---|---|
| Incompressible SST | SST-2003m, constant density, symmetric eddy stress | Plane channel Re_tau=178.12; 128/192/256 refinement; no general separation/transition claim |
| Wall treatment | Resolved molecular wall gradient, cached Cartesian distance | y+ target 2 default; coarse walls warned; no wall functions |
| Turbulent heat | Constant Pr_t=0.9 default, alpha_t=nu_t/Pr_t | Cross-stream heated channel transport and energy checks; Pr_t empirical uncertainty remains |
| Ideal gas | Conservative inviscid Euler, Rusanov, minmod, SSP-RK2 | Smooth subsonic acoustic/isentropic/duct cases; no viscous gas or shock accuracy claim |
| Thermal surface transfer | Conservative planar flux to thermal FEM | One-way snapshot source; no validated reverse spatial CHT |
| Structural load transfer | Planar semantic CAD map preserving force/moment | One-way LINEAR_STATIC; no geometry feedback or moving FSI |

Full equations and controls: `K_OMEGA_SST.md`, `WALL_TREATMENT.md`,
`COMPRESSIBLE_CFD.md`, `CONJUGATE_HEAT_TRANSFER.md`,
`FLUID_STRUCTURE_LOAD_TRANSFER.md`. Compressible SST, LES/DES/DNS, multiphase,
transonic/supersonic applications and deforming-mesh FSI are unsupported.

Advanced incompressible temperature remains passive-scalar transport: no viscous
or pump-dissipation heat is added. Low Eckert/Brinkman effects are an applicability
assumption. Scalar energy balance excludes that explicitly omitted source.

## Reduced structural idealizations

| Model | Equations / implementation | Validated scope | Limits |
| --- | --- | --- | --- |
| Timoshenko beam | 3D 2-node, six DOFs/node; axial EA, torsion GJ, two EI bending and corrected GA shear terms; exact static interpolation | Axial, torsion, slender/deep cantilever, distributed load, 3D frame, first mode, Euler columns | Prismatic isotropic linear material; **centroid axis, Saint-Venant torsion only**: no restrained warping, no shear-centre kinematics, no bending-torsion coupling (I and channel: advisory, see [Open-section fidelity](OPEN_SECTION_FIDELITY.md)); no local wall instability, nonlinear beam/contact/plasticity |
| Sections | Composite-rectangle area/centroid/I; rectangular torsion series, box Bredt, open-wall sum(bt³)/3 | Rectangle/box/I/channel; independent polygon area/inertia oracle | Thin-wall torsion/shear-area approximations are explicit; no arbitrary section mesher. Phase 20: I and channel carry the thin-wall closed forms of the **shear centre and warping constant** (`sc_y`, `sc_z`, `cw`) as an analytic reference; the beam element does not use them |
| Rectangular MITC4 shell | Plane-stress membrane, Reissner–Mindlin bending, tied transverse shear; 2x2 quadrature; explicit drilling penalty 1e-3 Gt | Flat rectangular patch/strip/pressure plate; thickness/span 0.1–0.001 strip tests; modal and plate buckling refinement | No arbitrary curved/skew/warped quads, composites, nonlinear shells, shell contact, through-thickness stress or general midsurface extraction |
| Shell recovery | N (N/m), M (N), Q (N/m); top/mid/bottom plane stresses | Raw centroid quantities; top/bottom distinction | No smoothing-based certification; clamp/connection peaks may be mesh-sensitive or singular |
| Linear buckling | Preload then K+lambda KG; beam axial KG, shell membrane initial-stress KG; shared block eigensolver | Two Euler end conditions, classical compressed plate; prismatic wall modes | Perfect geometry, linear material, small prebuckling response; not ultimate strength, imperfections, postbuckling, initial bending-moment coupling or general beam lateral-torsional buckling |
| Structural idealization | Explicit Part→region→section/frame→dedicated mesh | Prismatic common sections, literal or CAD-linked dimensions | Model choice is inspectable; heuristics never silently convert CAD or establish validity |

Numerical convergence is distinct from model validity. A depth/span or wall-thickness
ratio is guidance, not a universal pass/fail law. Beam/shell/T10 discrepancies can reflect
section distortion, eccentric loading, clamp effects and different dimensional assumptions.
The channel beam omits shear-center/warping coupling; use shell/solid evidence for eccentric
loads (Phase 20 explains the difference with a closed-form Vlasov model and classifies it, it does not correct it). No candidate is certified from a beam estimate or an unrefined buckling factor.

## Phase 19 verification semantics

| Model | Version | Change |
| --- | --- | --- |
| ShellSurfaceStress | 2 | RAW element-centroid stress versus RECOVERED per-wall nodal average (visualization and error indicator only); explicit region statistics; peak classification; load-introduction zone not certified |
| LinearBuckling | 2 | factor of the tracked physical mode (MAC across meshes, cluster handling, trimming of unresolved coarse levels); weak correlation is `MODE_CORRELATION_UNCERTAIN` |
| NumericalVerification | 2 | structural metrics 7–10, stress and mode evidence integrated in NumericalEvidence |
| StructuralStatic | 4 | box selector, resultant (type 6) loads, `SOLID_THIN_WALL_UNRESOLVED` warning (element edge > 2.5 × 2V/S) |

Cross-fidelity differences (`structural.fidelity.compare`) are classified as `AGREEMENT`, `DISCRETIZATION_DIFFERENCE`,
`EXPECTED_MODEL_DIFFERENCE`, `IDEALIZATION_MISMATCH`, `UNEXPLAINED`, `NOT_APPLICABLE` or (Phase 20) `EXPECTED_OPEN_SECTION_BEAM_LIMITATION` against declared allowances; shell, beam and solid
are not interchangeable truths ([Cross-fidelity verification](CROSS_FIDELITY_VERIFICATION.md)).

## Phase 20 semantics

| Model | Version | Change |
| --- | --- | --- |
| LinearBuckling | 3 | identity of the critical mode **or cluster** of nearly degenerate modes: subspace capture (Gram matrix, Jacobi, K/Kg non-orthogonality), window tied to the uncertainty of the lowest factor, reciprocity and competitor rules, completeness at the finest level (4 → 8 modes), converged leading modes of a partial spectrum, load-zone energy; statuses `TRACKED_CLUSTER`, `CLUSTER_SPLIT`, `CLUSTER_MERGED`, `CLUSTER_CORRELATION_UNCERTAIN`, `CLUSTER_TRUNCATED`, `LOAD_ZONE_MODE` |
| NumericalVerification | 3 | cluster window/completeness, per-level cluster size, identity span, principal-angle diagnostics and load-zone energy (`LABVER04`); AUTO decided per refinement level |
| BeamSection | 2 | thin-wall shear centre and warping constant of the I and channel (analytic reference; the beam element is unchanged) |
| CrossFidelity | 2 | declared idealization (exact allowance from the wall midlines), class `EXPECTED_OPEN_SECTION_BEAM_LIMITATION` explained by the Vlasov twist and torsion/coupled frequencies, beam modes paired with shell modes by shape |
| ShellF2Screening | 1 | Shell working mesh sized by the section (≥ 6 elements across the bending-carrying wall); calibrated one-sided split-conformal bands; never certifies |

**Validity of the Vlasov reference:** uniform wall thickness on the midlines, rigid section (no distortion), cantilever with a clamped warping-restrained root and a free tip, `t ≪ b`; twist within 11 % of the shell
over the 12 channel designs of the matrix. It is never used for a result, a band or a verdict.


## Phase 22 load introduction and submodels

The runtime registry adds `DistributingCoupling`, `LoadIntroductionStress` and
`GlobalLocalSubmodel`. Their equations, conserved quantities, Saint-Venant
interpretation, parent-result provenance and local-certification limits are
specified in [LOAD_BOUNDARY_SUBMODELING.md](LOAD_BOUNDARY_SUBMODELING.md).
A raw local peak and a regional/linearized quantity are separate evidence;
a balanced transfer alone does not certify a local load pad or support.

## Phase 23 submodel validation finding

`GlobalLocalSubmodel` version 3 documents the common-junction affine projection, its retained fit residual and explicit experimental cut policies. At that continuation, general-use validation remained **NOT READY**. The original corner jump is removed; source model-form error, support equilibrium, global/local refinement, cut sensitivity and hotspot uncertainty remain independent. See [Phase 23 continuation](PHASE23_NONLINEAR_SHELL_POSTBUCKLING_REPORT.md). That continuation did not start nonlinear shells or postbuckling.

Phase 23C adds `CorotationalMITC4Shell` as a separate bounded isotropic-elastic
model card. Reference geometry is immutable; nodal rotation vectors use the
exponential map. The energy gradient and Hessian include the corotational
transformation derivatives. Validation, load conventions and explicit excluded
combinations are documented in
[the Phase 23C handoff](PHASE23C_NONLINEAR_SHELL_CORE_HANDOFF.md).
Phase 23D keeps the formulation and scope, replaces the long-double second-order differentiator by a double
block-structured one (about 10 us per element call; the old implementation is a test-only oracle), adds the direct
skyline LDLT with inertia, the stability classification of load-controlled equilibria and critical-point bracketing
to the card, and moves its handoff to [PHASE23D_HANDOFF.md](PHASE23D_HANDOFF.md).
The linear MITC4, offset junction and eigen-buckling cards retain their scopes.

Phase 23C now passes the bounded Box/I/Channel transfer acceptance suite.
General local peak certification remains separate: Channel and the 139.104 g
Box still carry LOCAL_UNVERIFIED. Nonlinear shell offsets and nonlinear
global-to-local transfer remain outside the validated scope.
