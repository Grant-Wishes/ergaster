# Cartesian incompressible laminar CFD

This page describes the retained two-dimensional laminar formulation. The common current solver version is 3. The 3D laminar path provides minmod transport, automatic stability-limited stepping and strict steady convergence. See [CFD_3D.md](CFD_3D.md). Existing 2D validation and force integration remain supported.

The formulation on this page is bounded **2D incompressible Newtonian laminar
flow** (`nz=0`, `flow_model=0`), extruded by a declared depth for volume/force/heat
units. Other paths are documented separately: 3D laminar MAC
([CFD_3D.md](CFD_3D.md)), SST-2003m RANS (`flow_model=1`,
[TURBULENCE_RANS.md](TURBULENCE_RANS.md), [K_OMEGA_SST.md](K_OMEGA_SST.md)) and
subsonic inviscid ideal-gas Euler (`flow_model=2`,
[COMPRESSIBLE_CFD.md](COMPRESSIBLE_CFD.md)). No path models free surface or
moving mesh. The spatial interface to thermal FEM is one-way, not validated
bidirectional conjugate heat transfer
([CONJUGATE_HEAT_TRANSFER.md](CONJUGATE_HEAT_TRANSFER.md)).

Pressure and temperature live at finite-volume cell centers; velocity components
live on staggered faces (MAC). Momentum uses conservative first-order upwind
fluxes (`advection=0`), central viscous diffusion and explicit Euler prediction. A nonincremental
projection solves `-laplacian(p) = -rho div(u*)/dt`, then corrects face velocities.
The sorted CSR/CG implementation with IC(0) preconditioning is shared with structural FEM. True
residual is checked before acceptance. Closed domains fix one pressure reference;
nonzero net prescribed boundary flux is rejected. Disconnected fluid pockets
require separate studies.

Boundary faces support no-slip/moving walls, prescribed velocity, pressure
outlet, slip and paired periodic directions. Temperature uses conservative
upwind enthalpy advection and central diffusion. Walls support insulation,
fixed temperature, specified inward heat flux and explicit lumped-solid hA
exchange. Boundary heat input and stored-fluid energy are separately recorded.

Explicit stepping is restricted by combined advective/diffusive stability.
`lab_cfd_step` rejects an oversized step; bounded `lab_cfd_run` reduces each step
within the configured maximum. A snapshot is not called steady unless measured
both velocity change and temperature change per time are below 1e-7 in SI units
for at least ten accepted steps. This stopping indicator is not a proof of
mesh convergence. A forcing-induced increase in projected velocity also
triggers step rejection; bounded runs halve and retry at most 24 times.

CAD classification is independent of rendering and FEM. It currently accepts
Z-aligned XY extrusions, including analytic profile holes and transformed copies
that preserve the extrusion axis. Cell centers are classified against analytic
profiles. Boundaries are stair steps: thin details can be lost and curved-wall
accuracy depends on grid size. Other geometry returns unsupported geometry.
A content hash of the canonical definition makes results stale after edits.

Validation reference: Ghia, Ghia & Shin (1982),
[Journal of Computational Physics 48, 387–411](https://doi.org/10.1016/0021-9991(82)90058-4).

## Pressure solver and computational bounds

The CSR matrix and reusable CG/IC(0) routines live in `src/numerics/sparse.c`.
FEM retains its accepted Jacobi path and its numerical regression. CFD factors
the constant pressure operator once. On the DGX, IC(0) reduces final startup
iterations at 64²/128²/256² from 399/790/1576 to 120/237/470. Serial triangular
solves offset much of the iteration saving; it is not a claimed threefold speedup.
No external sparse package or GPU computation is used.

The explicit velocity/temperature scheme monitors the sum of advective CFL and
viscous/thermal diffusion rates. A rejected step publishes no new fields, time
or wall-exchange energy. Pressure-attempt diagnostics can change on failure.
Direct callers receive a structured CFL error; bounded runs reduce dt. Pressure
CG checks its true relative residual; failure is not accepted as a solution.
Defaults: 32² cells, dt_max=0.001 s, pressure tolerance=1e-9, 4000 iterations.
Limits: 4–256 cells per direction, one connected fluid region, 100000 pressure
iterations. Native UI budgets default to 1000 steps and are editable. API calls
are bounded by session step/time/experiment budgets. CFD calls are synchronous;
the UI performs four steps per frame and permits cancellation between batches.

Periodic faces must be paired and cannot also prescribe external thermal flux.
An obstacle intersecting an inlet, outlet or periodic face is rejected. Obstacle
walls are insulated; explicit solid heat exchange currently belongs to exterior
study faces. Wall pressure and tangential viscous force are integrated on the
CAD obstacle, or on outer walls for a study without an obstacle. These are
outputs in N; moving-body FSI and mechanical-load export are not implemented.

## Cache, results and diagnostics

A one-entry reusable classification cache uses the canonical project fingerprint,
study ID and classifier version. It is deliberately conservative: unrelated
project edits also invalidate it. FNV-1a detects changes/corruption, not malicious
collisions. Generated grids never become CAD. All solves freeze the definition;
completed results remain readable and visibly stale after a design edit.

Results expose raw pressure/temperature, staggered velocity averaged to the
probe cell, divergence, vorticity, flow balance, energy balance, Reynolds number,
pressure iterations/residual, maximum velocity/temperature and timing. A bounded
256-sample diagnostic history accompanies the field snapshot. Full fields at
every time step are not retained. See PROJECT_FORMAT.md for portable binary data.
Re > 1000 produces an outside-validated-laminar-regime warning; this threshold is
a conservative software warning, not a universal transition criterion. Net mass
imbalance above max(1e-10 kg/s, 1e-6 times inlet/outlet mass flow) emits a
CFD_MASS_IMBALANCE warning; no claim of converged mass balance is made for it.

Velocity glyphs and quarter-cell Euler streamlines are derived visualizations.
Streamlines use cell velocity, stop at solids/domain edges and have an explicit
vertex cap. Raw probes are not inferred from the drawing. Maps include Pa, m/s,
K or 1/s legends and auto/manual bounds. Above 128², drawing samples 2×2 blocks
and labels that decimation; full numerical fields and probes are preserved.

## Validation and limitations

Couette's linear profile is reproduced to roundoff at steady state. Periodic
body-force-driven Poiseuille flow has maximum errors 0.001953125 and
0.00048828125 m/s at 8² and 16². Re=100 cavity comparison uses the cited Ghia
paper's selected centerline values in `tests/fixtures/cfd-ghia-re100.csv`;
16²→32² L2 error decreases 0.02870656→0.0144679352 m/s. This first-order upwind
scheme is dissipative. Small 16²/32² benchmarks are correctness checks, not
industrial accuracy claims. 64²–256² benchmarks cover startup projection cost.
Pure diffusion and a heated inlet/outlet channel validate thermal transport.

This 2D laminar path has no adaptive mesh, buoyancy, multiphase, automatic
convection correlation or moving geometry. 3D, minmod reconstruction
(`advection=1`), turbulence closure and compressible flow are separate options
(see [CFD_3D.md](CFD_3D.md) and the advanced paths below). Uniform pressure is gauge-relative; closed domains fix a datum.
Prescribed volume/mass flow is entered as the corresponding uniform velocity
(area is width/depth or height/depth), not a separate boundary type.

## Separate advanced paths

See [RANS](TURBULENCE_RANS.md), [SST](K_OMEGA_SST.md), [wall treatment](WALL_TREATMENT.md), [ideal-gas Euler](COMPRESSIBLE_CFD.md), [thermal interface scope](CONJUGATE_HEAT_TRANSFER.md) and [one-way structural loads](FLUID_STRUCTURE_LOAD_TRANSFER.md). Laminar arithmetic remains the scientific reference for its regime; advanced physics does not silently change existing study definitions.

The legacy domain-scale `Re` diagnostic uses maximum speed and the smallest
domain extent (XY in 2D, XYZ in 3D), not an inferred hydraulic diameter or bulk
velocity. For an engineering heat-transfer comparison use `fluid.result.wall_thermal`
with explicit reference U and L. Channel validation separately states bulk Re
and friction Re_tau; these definitions are not interchangeable.
