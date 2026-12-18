# Phase 10 — fluids, CFD and thermal coupling

Host: Linux ARM64 / NVIDIA DGX Spark. Starting accepted main:
`07b15066d54ced79a96b8582257e1d898c649d15`. No Mac transfer or native Mac validation.
No AI model, system installation or external fluid solver was used.

## Fluid media and network model

Independent stable-ID medium, node, component, CFD study and boundary tables use
Command Core validation/history, drafts and v7 persistence. Media carry constant
rho, dynamic viscosity, cp, conductivity, reference Kelvin and provenance.
Examples are synthetic/unverified. Component ports a/b have pressure (gauge Pa)
and signed volume flow (m³/s), with mass flow derived from density. Scene parents
and graphical lines do not define connections. Cycles and branches are supported.

Circular pipe losses use Hagen–Poiseuille below Re = 2300 and Darcy–Weisbach/Haaland
above Re = 4000, with a documented transition blend/warning. Minor K losses,
K/opening² valves (exact zero-flow closure), ideal pressure pumps and quadratic
pump curves are implemented. Reservoirs fix gauge pressure/temperature; vented
tanks add hydrostatic head and explicit fill/drain volume. Transients are
quasisteady, not water hammer. Tank exhaustion fails instead of producing
negative mass.

Steady assembly uses pressures and flows, signed continuity, finite-difference
Jacobian, pivoted shared LU and residual-decreasing Newton. Rank is checked even
for zero initial residual. Missing datums and disconnected closed-valve networks
fail. Limits: 1024 nodes/components, 2048 unknowns, 100 Newton iterations.

## Network thermal transport and multiphysics

Backward Euler mixed-volume enthalpy transport follows signed flow. Thermal
sources and explicit hA exchange are applied to finite nodes. Reservoir transport,
solid exchange, source energy and stored energy have independent diagnostics.
The Simulation Instance advances fluid at thermal intervals (default 50 ms), holds
solid temperatures during fluid stepping, and passes opposite joules to the solid
thermal solve. Existing electrical substeps, mechanical clock and winding R(T)
feedback remain separate. No-fluid numerical behavior stays on its accepted path.
Pump hydraulic power is measured, not silently converted into battery load/heat.

The motor fixture contains parametric arm/base, materials/mass, mechanics/joint,
battery/driver/controller/motor, winding/case/battery thermal nodes, pump, pipes,
cold plate, radiator and reservoir. This is one project through existing APIs.

## CFD model, grid and discretization

Dedicated 2D Cartesian MAC finite volumes are distinct from render, collision
and FEM representations. Cell-centered pressure/temperature and face velocities
use conservative first-order upwind transport, central diffusion and explicit
Euler momentum prediction. Pressure projection solves `-lap(p)=-rho div(u*)/dt`
using shared CSR/CG with true-residual verification and IC(0). Structural FEM's
Jacobi default and regression are preserved. There is no external sparse package.

No-slip/moving walls, velocity inlet, pressure outlet, symmetry/slip and paired
periodic boundaries are implemented. Closed domains fix one pressure datum and
reject incompatible flux. Disconnected fluid pockets and obstacles touching
open/periodic faces fail clearly. Flow-rate BCs can be converted to uniform inlet
velocity using area; there is no separate flow-inlet type.

Combined advection/diffusion stability is checked. Oversized direct steps fail;
bounded runs reduce dt and retry forcing-induced projected-CFL failures. Fields,
time and exchange energy publish only after successful numerical work. A steady
indicator requires small velocity and temperature changes; it is not a claim of
grid convergence. Diagnostics include divergence, momentum change, pressure
iterations/residual, CFL, mass imbalance, thermal balance, Reynolds and timings.

Temperature solves conservative upwind advection/central diffusion. Boundaries
support insulation, fixed K, inward heat flux, and explicit lumped-solid hA
exchange. The step API returns opposite joules for a solid thermal solver; UI/API
bounded CFD runs hold supplied thermal snapshots. This is not full conjugate heat
transfer. CAD obstacle walls are presently insulated.

The CAD classifier accepts evaluated Z-aligned XY extrusions, including analytic
profile holes and supported transformed copies. Cell-center classification gives
stair-step boundaries and a visible warning; unsupported CAD fails. Thin/curved
geometry requires refinement. Whole-definition fingerprint plus study/settings
invalidates a reusable classification cache conservatively after edits.

## Forces, fields and visualization

Pressure and tangential viscous forces integrate over a CAD obstacle, or outer
walls without an obstacle. They are outputs; mechanical force export/moving-body
FSI are not implemented. Raw cell probing exposes pressure, face-averaged velocity,
temperature, divergence and vorticity. Quarter-cell Euler streamlines and glyphs
are bounded derived visualizations.

The shared Phase 7 UI has contextual Fluids setup in BUILD/SIMULATE/ANALYZE,
canonical field inspector, medium/node/component/study/BC editing, network
schematic, solve controls, bounded CFD stepping/cancel, immutable snapshots and
comparison/storage. Maps include SI legends, auto/manual range, grid/classification,
velocity vectors, streamlines and continuity history. Aspect ratio is physical;
256² drawing is explicitly sampled 2×2 to bound canvas use while probes retain all
cells. Dark/Light typography/icons/themes and other workspaces remain intact.

## Validation and convergence

| Case | Numerical evidence |
|---|---|
| Laminar circular pipe | Relative flow error 0 at printed precision |
| Series/parallel branches | Continuity and 5 Pa midpoint within 1e-9 |
| Minor loss | Relative flow error1.49e-13 |
| Valve/elevation | Partial opening, exact closure, hydrostatic zero-flow checks |
| Haaland | Re = 100000, roughness/D=.001, f=.0219662140140766 |
| Pump/system curve | Relative operating-flow error 2.22e-16 |
| Tank drain | Relative volume error 2.90e-7 after 1000 steps |
| Network thermal rise | 1.01859164 K matches Q/(mass_flow cp); energy−2.82e-8 J |
| Couette 8²/16² | Maximum velocity errors 7.23e-12 /5.33e-15 m/s |
| Poiseuille 8²/16² | Maximum errors.001953125 /.00048828125 m/s; factor 4 reduction |
| Ghia Re100 16²/32² | Centerline L2 0.02870656→.0144679352 m/s; fine max 0.0226667471 |
| Cavity vortex 32² | (.609375,.75), reference (.6172,.7344); divergence 4.61e-11/s |
| Diffusion 8²/16² | Maximum errors.0960292→.0239046 K; factor≈4 reduction |
| Heated channel | Outlet rise.399999998 K vs.4 K; mass imbalance 6.04e-15 kg/s |
| Channel thermal energy | Residual−2.35e-10 J |
| CFD/lumped wall | Equal/opposite energy residual−2.66e-11 J |
| CAD obstacle | 16 solid cells, pressure drag 0.0453602 N, viscous 0.0237028 N; divergence1.37e-10/s |

Cavity numerical reference facts and citation are in
`tests/fixtures/cfd-ghia-re100.csv`: Ghia, Ghia & Shin, JCP 48 (1982), 387–411,
DOI 10.1016/0021-9991(82)90058-4. Refinement is demonstrated at bounded laminar
scales, not claimed as universal CFD verification. Same-platform deterministic
reruns, slip preservation, cache invalidation and immutable result round trips
are covered separately.

## Agent loop and design comparison

195 API v1 tools include 24 additive fluid tools with their own frozen schema digest.
Persistent `.set` tools use draft/Command Core; network/CFD/runtime results do not
enter history. Inspections expose SI units, validity warnings, hashes and stale
results. Original, thermal and structural API schema digests remain unchanged.

The separate-process public-protocol test discovers tools, inspects the motor,
creates a draft, tries 2/4/6 mm tube diameters, runs three ten-second coupled
experiments, reads channels, compares immutable results and commits the selected
candidate with undo/redo. It also runs/remeshes/probes/compares two CFD studies.
A synthetic 296.706 K threshold selects the 6 mm candidate. Final winding temperatures:
296.7086253,296.7071489,296.7052762 K. Pump powers:1.9513e-6,2.85595e-5,1.05565e-4 W.
The cooling benefit is only 0.003349 K over ten seconds; this is a bounded workflow
validation, not a real hardware optimization claim. No AI model was needed.
Observable public actions/results are retained in ignored build audit JSON.

## Performance

Release `bench_fluids` on DGX ARM64; each network is a closed pump/pipe loop.
CFD cost is averaged over five startup projections, not a converged flow run.

| Case | Setup | Solve / step | Last pressure iterations | Estimated runtime buffers |
|---|---:|---:|---:|---:|
| Network 100 components | 0.052 ms | 0.595 ms solve | 1 Newton | 0.887 MB |
| Network 500 components | 0.176 ms | 15.685 ms solve | 1 Newton | 20.400 MB |
| CFD 64×64 | 0.293 ms | 10.674 ms/step | 120 | 0.933 MB |
| CFD 128×128 | 1.061 ms | 77.897 ms/step | 237 | 3.670 MB |
| CFD 256×256 | 4.580 ms | 642.478 ms/step | 470 | 14.600 MB |

Pressure alone costs 10.347 / 76.728 / 637.792 ms per step. Momentum costs
0.174 / 0.564 / 2.264 ms; thermal transport 0.055 / 0.224 / 0.905 ms. IC(0)
reduces iterations from the Jacobi baseline 399/790/1576 to 120/237/470, but
serial triangular work offsets much of that saving. No speedup claim beyond the
measured wall times is made. Sparse CFD scales substantially better in memory
than a dense pressure matrix; further pressure preconditioning is future work.
The 500-component dense network is fast at this validated scale, so its dense
baseline is retained. Entire benchmark peak RSS: **30,380 KiB**, measured by
`/usr/bin/time -v`; per-runtime memory estimates include the frozen definition
and CG workspace but exclude allocator overhead and process libraries.

Two coupled 50-second cases each perform 100,000 mechanics steps and 1,000
thermal/fluid intervals, with independently substepped electrical/controller
execution. Wall time 1.989 / 1.973 s (50,268 / 50,692 mechanics steps/s); estimated
instance buffers 106,176 bytes. Winding temperature is 297.423931 K with 2 mm
tube and 297.298652 K with 6 mm tube: **0.125279 K reduction**, at pump power
1.9513e-6 versus 1.05565e-4 W. Case temperatures 294.032982 / 293.908322 K;
cold-plate fluid 293.967158 / 293.390970 K; radiator fluid 293.156278 / 293.221217 K.
Final motor currents −1.19162474 / −1.19096907 A and accumulated copper loss
169.266338 / 169.239699 J reflect the retained motor sign convention and load.
Fluid/solid energy residual magnitudes are below 1.6e-10 J. These are synthetic
engineering tradeoffs; no real cooling hardware is certified. Benchmark logs:
`build/phase10-benchmark-final.log` and `build/phase10-benchmark-resources.log`.

## Persistence and result storage

Document 7 / operations 7 / dynamic simulation 4; unchanged v1–v6 load chain, explicit
save to 7. Fluid/network/CFD/classifier/coupling versions 1. Generated grids are not
manifest records. Fluid time-series metadata 4 records three new model versions;
non-fluid metadata 3 and earlier load compatibility remain. CFD result format 1
stores frozen definition, inspectable metadata, explicit little-endian uint64 /
IEEE binary64 fields and bounded diagnostic history. Exact length, dimensions,
versions, finite state, definition/grid identity and checksum are verified.
No raw struct dump. Completed directories cannot be overwritten. Failed writes
can leave unpublished partial directories, which loaders reject.

## Failure testing and regression status

123 injected allocation failures cover graph edits, runtime/CSR/IC0/cache, solver work,
v7 load, CFD result writing/loading and coupled buffers. Failed persistent edits
retain revision/invariants.256 manifest mutations include validated survivors;
128 binary/header/checksum mutations are rejected. Tests also reject invalid grids,
NaN dt, unpaired periodic BCs, unconverged pressure solve and excessive CFL.
An initial instrumented API acceptance exhausted its 512-call audit budget
because of frequent status polling. The API stopped safely. The harness now
polls every two seconds and allows 1200 seconds wall time; call/step limits,
three candidates, simulated duration and numerical assertions are unchanged.
No sanitizer suppression or production budget weakening was used.

Native acceptance tests actual controls, undo/redo, solved field maps, residual
plot, themes and framebuffer. No screenshots were packaged.

Final Linux evidence: **release PASS, debug PASS, ASan PASS, UBSan PASS**.
All 39 C executables (Phases 1–10) pass in all three build modes. Seven Python
protocol/provider/portable-golden/domain workflows pass in all three modes.
Eight native acceptance modes cover Foundation, CAD, mechanics, electronics,
Agent, thermal, structural and fluid: release Dark/Light, debug Dark and combined
ASan/UBSan Dark. Phase 6 platform boundary, Phase 7 design/font/icon behavior,
vendor integrity and all shader/record generators pass. No sanitizer diagnostics
or suppressions were found. Native Mac validation was not performed.

The final aggregate contains 66 successful labeled checks in
`build/phase10-validation.json`. The full matrix was followed by focused fluid
hardening in all modes and the complete native sanitizer matrix; no unrelated
old numerical solver was changed during that hardening. Evidence logs use the
`build/phase10-final-*` prefix. Fluid native acceptance has 16 checks including
framebuffer validation. The new C suites are network analytic/migration, CFD
profiles/determinism/storage, literature/refinement/channel/obstacle validation,
fluid coupling/immutable time-series, and allocation/malformed input failures.
The public fluid-agent loop records observable actions/results in
`build/fluid-agent-audit.json`. Scientific errors are tabulated above rather than
replaced by a vanity assertion total.

## Dependencies, Git and preservation

Zero new production dependencies. No external CFD runtime, GPU solver, new font,
UI framework, AI model or macOS source fork. All work remains under /data/lab;
/data/ai and /data/monitoring were not modified.

Milestones:
- `87490cb` Add fluid domain records, network transport and Cartesian projection solver.
- `823560f` Integrate fluid studies, cooling experiments and scientific UI with shared IC0.
- Final milestone: Harden fluid validation and complete Phase 10 documentation.
  This is the commit containing this report;
  obtain its full immutable hash with `git log -1 --format=%H` after checkout.
  The final response records that exact hash. Branch remains `main`; final
  tracked working tree verified clean after the completion commit.

## Limitations and next sector

2D laminar CFD only; no 3D, turbulence, compressibility, cavitation, multiphase,
free-surface, moving mesh, higher-order transport, AMR or industrial conjugate
heat transfer. No fluid-temperature-dependent properties, controller valve bridge,
automatic convection coefficient, pump electrical model or mechanics force export.
Network thermal storage is explicit mixed node volume, not distributed pipe PDEs.
Network hydraulics uses dense LU with explicit size limits. CFD upwind numerical
diffusion, stair-step geometry, explicit dt and serial pressure solve bound its
accuracy/performance. CFD history is 256diagnostic samples plus final fields, not
unbounded full-field recording. UI results are capped at 8 snapshots per project.

Recommendation only: broaden grid/temporal convergence and controlled heat-transfer
validation before choosing a later acceleration or higher-fidelity fluid phase.
No next sector is implemented automatically.
