# Phase 15 — Advanced fluid physics

Implementation and validation are complete for the supported regimes below.
This report distinguishes measured numerical evidence from model validity and
explicitly records capabilities that remain unsupported or unvalidated.

## Architecture and host

Work began on main at `a1e70ea6369e04a0879406ecb025d1907325066f`.
The actual baseline was project format 10 and Engineering API v2. Architecture,
Phase 13 debt, Phase 14 and existing fluid/verification/compute documentation
were reviewed before implementation. No blocking general refactor was needed.

The three execution paths share authoritative study/grid/result contracts:
existing laminar MAC projection; incompressible SST-2003m; and a separate
conservative ideal-gas Euler runtime. Constitutive closure is separate from SST
transport. No compressibility conditionals were inserted into the laminar
pressure projection, and existing laminar equations/tolerances are retained.

Detected host: NVIDIA GB10, compute capability 12.1, driver 580.178.04;
nvcc 13.0.88 / CUDA toolkit 13.0. `nvidia-smi` reports total GPU memory as N/A
on this shared-memory host. CUDA reports `integrated=true`, 130,661,134,336
device-visible bytes and driver/runtime/toolkit API version 13000. Device
allocations retain explicit logical ownership.
C17 production code, optional CUDA, macOS source isolation and CPU reference
execution remain intact. No Mac transfer/native validation was performed.

## K-omega SST

The exact selected variant is SST-2003m: strain-based production/viscosity
limiter and omission of the isotropic turbulent normal-stress term. This is
not an unnamed SST-like approximation. Constants, F1/F2, cross diffusion,
production limiting and equations are in [K_OMEGA_SST.md](K_OMEGA_SST.md), with
primary [Turbulence Modeling Resource provenance](https://tmbwg.github.io/turbmodels/sst.html).

Runtime owns k, omega, eddy viscosity, closure coefficients, trial fields and
cached wall distance. Initial/inlet k and omega are explicit; the optional
intensity/length conversion is documented. Positive floors and point-implicit
losses protect transport. Clipping counts, viscosity-ratio warnings and invalid
states are exposed. Material/project definitions are never mutated by stepping.

Transport is a segregated steady pseudo-time process: closure and k/omega
trial, MAC momentum/projection, temperature, then commit. First-order upwind
and central variable-coefficient diffusion are used for turbulence transport.
The configured relaxation applies to the transport increment. Residuals are
undamped source-minus-sink divided by max(local, inlet variable), in s^-1;
small dt cannot manufacture convergence. Failed flow steps do not commit trial
k/omega or floor counts. This is not validated time-accurate URANS.

## Wall treatment and RANS convergence

Only wall-resolved SST is implemented. Exterior planar distances are exact;
obstacle distances use deterministic Eikonal fast sweeping, with half-cell wall
seeds and grid-refinement verification. Distance is computed once per frozen
runtime/grid/BC definition. Stair-step geometry is approximate.

Wall k=0 and omega=60 nu/(beta1 d^2) use the documented near-wall treatment.
Wall shear is molecular mu times the half-cell tangential velocity gradient.
Friction velocity and y+ use that shear; min/area-mean/max, target-area fraction
and warnings are available to UI/API. Default maximum accepted first-cell y+
is 2, recorded in the study. There are no wall functions.

Steady acceptance combines velocity/temperature rate of change, divergence,
pressure residual, mass imbalance and both turbulence-equation residuals.
Model validity is separate: current quantitative empirical coverage is a
periodic plane channel near Re_tau=178.12. Other configurations warn explicitly,
even if numerically converged. No flat-plate or separated-flow accuracy claim
is made. Uniform Cartesian grids and explicit momentum diffusion make resolved
high-Re boundary layers expensive; those benchmarks remain unvalidated.
The 128/192/256 channel run takes about 124/415/966 s, with 0.410/0.915/1.595
million accepted pseudo-time steps, demonstrating this current cost directly.

## Turbulent thermal transport

The explicit constant-Pr_t closure uses alpha_t=nu_t/Pr_t, default Pr_t=0.9.
Internal diffusion uses face-averaged eddy viscosity; resolved wall heat flux
uses molecular conductivity. The heated-channel test compares solved flux
against an independent series-resistance integration of the effective
conductivity and checks the energy balance. This verifies transport, not the
empirical correctness of a universal turbulent heat-flux closure.

`fluid.result.wall_thermal` and the thermal interface inspector expose solved
heat flow, area-mean wall temperature, Re, Pr, effective h and Nu. Reference
T, U and L are supplied explicitly. Heat is positive into fluid. A zero wall-to-
reference temperature difference marks h undefined. The inferred coefficient
is postprocessing and never silently replaces the thermal boundary condition.

## Compressible CFD

The independent finite-volume path stores rho, rho*u, rho*v, rho*w and rho*E.
Calorically perfect gas EOS: p=(gamma-1)(rhoE-rho|u|²/2), T=p/(rho R),
a=sqrt(gamma p/rho), cv=R/(gamma-1), cp=gamma R/(gamma-1).
These equations are **inviscid Euler**, not viscous Navier–Stokes.

Rusanov face flux is shared by the two neighbouring conservation updates.
First-order reconstruction remains available; primitive minmod MUSCL plus
SSP-RK2 is the higher-order path. Positivity and finiteness are checked before
publication; there is no concealed density/pressure clipping. Multidimensional
CFL includes sound speed. Stage CFL failures can retry a smaller recorded step;
invalid physical states fail explicitly. Mach >=1 is rejected, >0.8 warns,
and <0.03 recommends the incompressible path.

Supported BCs are paired periodic, slip/adiabatic walls, characteristic subsonic
inlet with total pressure/temperature and direction, and static-pressure outlet.
Backflow, sonic states, no-slip/isothermal gas walls and compressible SST are
rejected. Acoustic and smooth simple-wave references use the ideal-gas
Riemann invariants; [reference derivation](https://www.clawpack.org/riemann_book/html/Euler.html).
No external solver code or library is used.

## CFD and thermal FEM interface

A solved CFD wall flux maps conservatively to a complete coincident semantic
CAD surface, then to the existing T4/T10 thermal FEM nodal source vector.
Positive transferred heat enters the solid. Snapshot heat is held constant in
a target transient solve; it is not synchronized transient CHT.

Reverse spatial wall-temperature transfer and strongly iterated spatial CHT
are NOT IMPLEMENTED. Existing laminar CFD/lumped thermal strong coupling is
retained with its explicit-h assumptions. It is not relabelled as spatial CHT.
No interface-coupling convergence claim is made for a one-way exchange.
Fluid-network Darcy/minor-loss and pump models remain separate from RANS;
no turbulence PDE is inserted into the 1D network solver. Fan specialization,
Boussinesq buoyancy and temperature-table fluid properties are not added.
The new incompressible models retain constant density/material properties.

## Fluid to structural load transfer

The stable interface definition references source study, target study and CAD
region/generator/element/role/side, not transient mesh triangle IDs. Complete
exterior planar walls are the supported mapping geometry. Rasterized facet
bounds avoid a full cell-by-facet search. Midpoint face tractions distribute
through T4/T10 surface shape functions, preserving force and first moment.
The driven-duct release acceptance maps 512 wall samples in 9.15 ms,
measured separately from the structural solve. The solid must lie outside
the selected wall normal. Incomplete/noncoincident
surfaces, stale definitions and missing provenance fail explicitly.

Pressure reference subtraction and pressure/shear toggles are explicit.
Molecular resolved-wall shear and pressure contribute independently. Applied
nodal forces enter the existing linear FEM solve. Reference coordinates remain
unchanged: this is ONE-WAY CFD to structure, not moving/deforming FSI.
Source study/definition/grid identity, mesh hash, time, resultant force/moment,
heat and mapping errors are retained with the target result. The source identity
is not a content hash of every CFD field; archive the source CFD result alongside
the target when retaining a reproducible result chain. Two-dimensional extrusion has one
depth sample and correspondingly limited through-depth mapping accuracy.

## Numerical validation and verification

The channel reference is Moser, Kim and Mansour (1999), Physics of Fluids 11,
943–945. The original [Re_tau=178.12 profile](https://turbulence.oden.utexas.edu/data/MKM/chan180/profiles/chan180.means)
has bulk U/u_tau=15.6787309836. A small unmodified data subset is stored with
provenance; internet access is not needed at runtime.

| Case | Measured value |
|---|---|
| SST, 96 wall cells, fully steady | bulk 16.0521854; DNS error 2.3819%; friction error 4.5989%; y+ 1.85542 |
| SST, 128 wall cells, fully steady | bulk 15.9902197; DNS error 1.9867%; friction error 3.8580%; y+ 1.39156 |
| SST, 192 wall cells, fully steady | bulk 15.8469202; DNS error 1.0727%; friction error 2.1114%; y+ 0.927708 |
| SST, 256 wall cells, fully steady | bulk 15.7229531; DNS error 0.28205%; friction error 0.56173%; y+ 0.695781 |
| SST profile, 256 wall cells | normalized L2 discrepancy 1.3208% over 17 original DNS locations; maximum absolute U/u_tau difference 0.46891 |
| 3D heated SST, 96 wall cells | wall flux 0.556568316 W/m²; resistance-reference relative error 1.0885e-8; energy residual -3.74e-16 J |
| SST thermal CTD, Re_tau=180 / Pr=.71 / 128 wall cells | Nu 12.9267651 vs published correlation 12.0385206: 7.37835% discrepancy; y+ 1.40625 |
| Acoustic MUSCL, 32/64/128 | RMS/perturbation amplitude 0.04390264 / 0.01436227 / 0.004575845 |
| Acoustic first-order, 32 | RMS/perturbation amplitude 0.1878033 |
| Acoustic 32/64/128 phase error | 0.0099642 / 0.00297706 / 0.000788777 rad |
| Smooth isentropic, 32/64/128 | normalized RMS 0.04388598 / 0.01436942 / 0.004577321 |
| Gas periodic conservation | mass below 1.1e-14; total energy below 6.4e-14 in test SI units |
| Characteristic subsonic uniform duct | max p/rho/Mach state error 8.88e-16 |
| Acoustic spatial VerificationStudy | observed order 1.59383; MONOTONIC, FAIR |
| Gas CFL .4/.2/.1 at fixed grid | MONOTONIC; observed temporal order 1.79763; last relative amplitude change 1.8436e-5 |
| Hydrostatic wall transfer | 100 N; mapped force/moment errors order 1e-13 N / Nm |
| Driven square duct transfer | 0.05 N normal, 0.0025 N shear; mapping error below 5e-17 N |
| Manufactured Couette transfer | 0.002 N viscous force, error below 1e-14 N |
| CFD to thermal FEM | 7.999692808 W; T4/T10 maxima 308.0484 / 308.0865 K vs 307.9997 K; energy balance below 1.1e-11 |

The independent thermal comparison uses Tsukahara et al.,
[arXiv:1406.0586](https://arxiv.org/pdf/1406.0586), Eq. 8 and Fig. 7:
constant wall-temperature difference, Pr=.71 and Re_tau=180.
Nu=0.014 Re_bulk^0.8 Pr^0.5 uses full channel height and wall-to-bulk temperature
difference. The unchanged Pr_t=.9 model differs by 7.38%, within the declared
15% comparison bound. This is a correlation comparison, not a digitized exact
DNS value or a universal heat-transfer tolerance. The solved heat flux is
0.505741984 W/m², with resistance error 4.05e-9 and energy residual -4.66e-13 J.

The 96/128/192 SST sequence reduces DNS discrepancy but its successive changes
grow; VerificationStudy correctly reports DIVERGING/non-asymptotic evidence.
This warning is retained rather than converted into a green mesh-independence
claim. The finer 128/192/256 study is MONOTONIC/GOOD, with 0.78228% final bulk change.
Its unequal refinement ratios retain a warning and preclude this framework's Richardson/GCI estimate. Grid convergence does not
remove the SST model discrepancy. The profile L2 discrepancies at
128/192/256 wall cells are 2.44268% / 1.71301% / 1.32080%; the maximum
pointwise discrepancy is not monotonic, so no such claim is made.

CFL refinement isolates SSP-RK2 with first-order spatial flux at fixed grid;
separate MUSCL grid refinement covers limited reconstruction. No universal
second-order claim is inferred from one scalar metric. Existing shared
VerificationStudy/NumericalEvidence remains the only verification framework.

## UI, Analyze and Engineering API

The Phase 7 design system is retained. Study selection distinguishes laminar,
SST-2003m and inviscid ideal gas; advanced controls remain typed inspector fields.
Maps/probes include k, omega, eddy viscosity, y+, wall shear, density, Mach and
total energy with units. The BC inspector distinguishes gas total-condition
inlets from incompressible velocity inlets. Native fluid acceptance includes
32 checks spanning laminar, SST and Euler selectors/results/maps. Gas status
shows wave CFL/Mach rather than projection CG diagnostics. Auto-range guards
relative roundoff (64 machine epsilons) and labels numerically uniform fields;
raw result fields and manual ranges are unchanged. Wall quality, equation residuals and model warnings
are visible. The surface-transfer panel previews F/M and runs the destination
structural/thermal solve; structural results enter the existing Analyze workspace.

API v2 records/mutations use Command Core, bounded sessions, permissions and
isolated drafts. `fluid.cfd.run` can continue a matching immutable result without
mutating it. Interface preview/transfer, wall heat diagnostics and existing
result queries expose evidence. No raw CUDA operations or unrestricted shell
were exposed to Agents.

The long cooling Agent acceptance compares acceleration 0.8 and 1.0 after
300020 accepted steps per candidate. Both have steady flow/temperature,
converged k/omega, valid y+ and energy checks. At a prescribed 320 K hot wall,
heat removal rises 5034.1903 to 5565.6840 W; pump power rises 22.49596 to
32.10437 W. Unverified candidates are rejected in the bounded fast workflow.
The final acceptance also uses the linear constant-property response
G=Q/(320-300) to estimate an isothermal component's steady temperature under
5300 W heat input, requiring T<=320 K and pump power<=34 W. Candidate A
reaches 321.0560 K and fails the temperature limit; B reaches 319.0453 K at
32.1044 W and passes both limits. This explicit
uniform-solid assumption is not bidirectional spatial CHT; no experimental h
is invented. The linear scalar response is used only in its validated
constant-property/no-buoyancy regime. Heat capacity and conductivity are scaled
together (cp=10000 J/(kg K), k=100 W/(m K)), preserving diffusivity/Pr while
reducing the omitted pumping/viscous heat to below 0.61% of the imposed load.
Pumping dissipation is an explicit unmodelled thermal source; the reported
energy residual closes the passive-scalar equation, not total mechanical-plus-
thermal system energy. No material certification is implied by these synthetic values. The independent API load acceptance
runs CFD, checks residuals, previews mapped loads, solves T10 and checks provenance
and equilibrium. Drafts are discarded after comparison.

## CUDA profiling and performance

Release FP64 measurements use two warmup steps and three independent repeated
runs after the regression processes finished; physics, grid and pressure tolerance are the same. CPU IC(0) and CUDA
Jacobi report their differing iteration counts. Large SST pressure work dominates
CPU runtime, so the existing CUDA CSR pressure solve is reused. Momentum,
k/omega, closure, wall diagnostics and turbulent thermal transport remain CPU.
The pressure matrix stays on device; RHS/solution cross the boundary per step.
This is explicitly a pressure-only hybrid, not device-resident full RANS.

| SST size | CPU step s | CUDA-hybrid step s | CPU init s | CUDA init s | measured steps |
|---|---:|---:|---:|---:|---:|
| 32³ | 0.0992522 | 0.0657608 | 0.0334323 | 0.340476 | 20 |
| 64³ | 1.36828 | 0.541779 | 0.274287 | 0.581724 | 10 |

Median whole-study wall time includes initialization, two warmup steps, all
measured steps and transfers: 32³ CPU 2.22676 s / hybrid 1.78897 s (1.24×);
64³ CPU 16.8493 s / hybrid 7.10269 s (2.37×). Steady step speedup at 64³ is
2.53×. Median CUDA device pressure execution is 1.73064 s for the 64³ run;
this is separate from end-to-end wall time. These short performance windows
are not converged engineering solutions. AUTO chooses the
hybrid only on measured GB10 at >=262144 3D cells. Smaller/other-device AUTO
stays CPU; explicit CUDA is available. Gas AUTO is CPU; explicit CUDA fails.

At 64³, pressure takes 9.85168 s CPU versus 1.61291 s hybrid per ten steps,
with last pressure iterations 172 versus 531. CPU k and omega transports are
about 0.13 s each per ten steps; porting those was not the dominant opportunity.
Euler flux dominates its CPU update: about 0.05695 s/step at 32³ and 0.44789
s/step at 64³. No compressible GPU speedup is claimed.

Three canonical heated CPU/CUDA SST comparisons have maximum observed deltas:
pressure 5.44e-13 Pa, temperature 1.41e-11 K; turbulence fields are smaller.
The documented field comparison limit is 1e-7 absolute/relative and the physical
pressure tolerance remains unchanged. Divergence stays below 1.4e-12 and energy
discrepancy below 4e-15 J. Independent repeated CUDA runs of each canonical case had zero measured
absolute field difference. This repeatability result is separate from bitwise
CPU/GPU identity. Existing laminar/FEM/thermal CUDA paths remain regression gates.

## Memory and ownership

Largest measured new workload: 64³ cells. New 96³/128³ cases were not tested. SST tracked host numerical arrays
are 111,974,840 bytes; pressure device peak is 38,766,600 bytes. Euler tracked
arrays are 31,735,640 bytes at 64³. These exclude process/toolkit overhead.
The 64³ Euler process peak RSS is 33,204 KiB. The maximum SST process RSS
across three repeats is 111,320 KiB CPU / 230,856 KiB CUDA hybrid (including
toolkit overhead). At 64³ the hybrid uploads 76,513,288 bytes and downloads
25,320,480 bytes over initialization, warmup and ten measured steps.
AUTO selection and a separate full-field CPU comparison pass at 32³/64³;
the latter has maximum temperature delta 5.96e-10 K and omega delta
7.09e-10 s^-1, below the documented limits. CUDA error/cleanup paths use the existing backend contract;
there are no new device kernels or runtime libraries.

## Persistence, caches and failure testing

Current project **LAB 11 only**, Engineering API v2 only. No migration chain.
Current CFD result is LAB_CFD_RESULT 3 / LABCFD03, with explicit portable FP64
encoding for turbulence/gas fields and diagnostics. Structural result framing
version 4 retains its FEM payload; thermal fields use LABHTF03. Both carry a
required LABXFR01 provenance sidecar, empty when no transfer exists. No raw
C struct serialization and no alternate CUDA result format.

Wall distance/runtime representations are derived from frozen grid/BC identity.
Changed definitions reject continuation/transfer; old caches regenerate rather
than migrate. Current parsers reject incompatible versions, dimensions,
nonfinite data, invalid gas/turbulence controls and checksum corruption.

Injection exercises 217 fluid allocation failures and 1119/1121 T4/T10 mapping
allocation failures, preserving project revision and publishing no partial
mapped result. Each advanced result receives 128 deterministic binary mutations.
Failed turbulence/pressure trials preserve accepted state; gas stages publish
only after checks. NaN/Inf, nonpositive gas properties, invalid SST controls,
unsupported BC/model combinations and stale mappings are tested.

## Regression and sanitizers

Release/debug current C suites and workflows are PASS. All 62 current C
executables passed the initial GCC ASan/UBSan run in 4036.7 s. The final complete
Clang ASan/UBSan C matrix passed in 1248.2 s, followed by all 13 Python workflows,
eight native workspace acceptances and eight portability/vendor/generated-file
checks. The driven transfer workflow passed in 121.6 s. Release native acceptance
passed all eight workspaces in Dark and Light; debug passed all eight in Dark. CUDA release/debug and all 30 canonical, API,
native and device-checker gates are PASS; memcheck, racecheck, initcheck and
synccheck report no errors. Racecheck reports no hazards or warnings. The final gas-label/native-map
follow-up rebuilt CPU debug/sanitized/CUDA release/CUDA debug/CUDA-free
applications and passed six focused CPU/CUDA native theme runs; no numerical
solver equations changed in that follow-up. The subsequent statement-layout
warning fixes were rebuilt in CPU release/debug, CUDA release/debug and the
CUDA-free configuration, followed by six native theme checks and rebuilt
shared-compute/SST CUDA equivalence tests, all PASS.
CPU CUDA-free build with nonexistent nvcc/CUDA_HOME: PASS.
Release/debug core each passed 62 C executables (358.6 / 1451.6 s).
The focused new SST/gas/transfer/allocation suites passed combined ASan/UBSan.
The independent ngspice 42 development oracle passed 85 comparisons, with
maximum discrepancy 0.0002779601 V. Existing finest T10 cantilever error is
0.113336413%; modal error is 0.183275275%, retaining the previous tolerances.
The GCC sanitized 3D heated-channel reference has 6.1078e-9 K outlet error,
zero mass imbalance and 1.5987e-14 J energy discrepancy. The Clang finest T10
cantilever/modal errors are 0.113336397% / 0.183275309%, confirming the same
scientific bounds across the two instrumented compiler paths.
No tolerance was relaxed to accommodate GPU execution or new physics.
The two new Python acceptance workflows use per-process project copies under
build, preventing concurrent writer-lock collisions and fixture mutation.
Original hydrostatic/thermal assertions remain intact beside the added driven
duct acceptance. Its first sanitizer run reached the default 600 s Agent session
timeout during the driven-duct solve, after hydrostatic/thermal transfer passed.
Both the original 600 s and subsequent 1800 s timeout failures are archived
in `build/phase15-transfer-timeout.log` and `build/phase15-transfer-timeout-1800.log`.
The driven case now requests the existing bounded 3600 s maximum and runs four
immutable 500-step continuations, exposing progress while retaining all 2000
steps. Release/debug reproduce the previous final fields and mapped loads. Production timeout defaults, step
counts, grids and numerical tolerances are unchanged. The GCC 13 retry was stopped after a separate owned diagnostic process
identified dominant ASan fake-stack allocation overhead (three CFD steps in
about 30 s). No numerical assertion or sanitizer error triggered that stop.
The complete sanitizer matrix was rebuilt and passed with installed Clang
18.1.3, explicit stack-use-after-return detection, ASan and UBSan; no instrumentation
was disabled. GCC successes and timeout/interruption logs remain archived. No new sanitizer suppression was added. Device checker results are separate
from CPU ASan/UBSan; neither is substituted for the other.

## Supported and unsupported regimes

| Regime | Status / limit |
|---|---|
| Incompressible laminar 2D/3D | Existing supported reference and CUDA paths retained |
| Incompressible SST-2003m 2D/3D | Wall-resolved steady path; empirical channel coverage near Re_tau 178; other flows warn |
| Turbulent thermal scalar | Constant-Pr_t closure; scalar resistance/energy validation; no universal Nu correlation claim |
| Smooth subsonic ideal-gas flow | Euler, 2D/3D, acoustic/isentropic/uniform-duct validation |
| One-way CFD to linear structural FEM | Complete coincident planar CAD wall, T4/T10, force/moment conservation |
| One-way CFD to thermal FEM | Same bounded interface, conservative snapshot heat source |
| Wall functions / flat-plate or separated-flow validation | NOT IMPLEMENTED / NOT VALIDATED |
| Compressible viscous / SST | UNSUPPORTED |
| Bidirectional spatial CHT / moving-body or deforming-mesh FSI | UNSUPPORTED |
| LES, DES, DNS, multiphase, shock/supersonic engineering use | UNSUPPORTED |
| Boussinesq / natural convection / fan specialization | NOT IMPLEMENTED |

## Dependencies, preservation and Git

No new production dependency. Validation-only addition: Ubuntu arm64
`libclang-rt-18-dev` 1:18.1.3-1ubuntu1, downloaded from ports.ubuntu.com and
extracted under `/data/lab/tmp/clang-runtime/root`, without installing a system
package. Archive SHA256:
`beeaeb2d07108677b2c1b6c4dd18501538e103d585f461cd736cd5f4fc6b98a8`.
The compiler is the existing Clang 18.1.3. Its resource directory is explicitly
set to the extracted `usr/lib/llvm-18/lib/clang/18`, with the installed Clang
include directory retained. `ASAN_OPTIONS=detect_stack_use_after_return=1` and
`UBSAN_OPTIONS=halt_on_error=1` are set for the full matrix. Two misleading-
indentation warnings were fixed by separating adjacent statements in CFD setup
and profile triangulation; their control flow is unchanged.
Existing CUDA runtime/toolchain remains optional;
no external CFD, sparse, RANS or FEM runtime was added. No models downloaded.
All project changes remain under /data/lab; /data/ai and /data/monitoring were not
modified. No Mac cycle, branch, second repository or history rewrite.

Milestone on main: `b8f439d` adds the advanced-fluid execution paths, semantic
interfaces, current formats, UI/API and focused validation. The final milestone,
"Complete advanced-fluid validation and bounded engineering documentation",
contains the extended references, Agent/sanitizer hardening, final UI checks and
this report. Its exact revision is the final terminal summary / repository HEAD.
No prior history was rewritten.

Status: **ready for documented engineering use within the supported matrix**.
This is not a universal industrial CFD or general CHT/FSI capability.

## Next recommendation

Broaden independent SST model validation and thermal-interface verification
before widening engineering claims. Resolved separated/external-flow meshes,
broader turbulent heat-transfer references and bidirectional spatial interface
mapping remain material limitations. No next phase, LES, multiphase, shock flow,
moving FSI, new domain or general cleanup was started automatically.
