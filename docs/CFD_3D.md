# Cartesian 3D CFD (solver 3)

A FluidStudy with `nz=0` retains the two-dimensional implementation. `nz=4..128`
selects three-dimensional MAC finite volumes; total cells are limited to 2097152.
All three face velocity components participate in momentum, projection and
scalar transport. Pressure and temperature are cell centered. Six external
faces support wall, moving tangential wall, velocity inlet, pressure outlet,
slip, and paired periodic conditions. CAD obstacles use the existing analytic
Z-aligned extrusion classifier at each cell-center slice; arbitrary B-Rep,
moving boundaries and curved boundary fitting are unsupported.

Momentum uses conservative advective face fluxes, central diffusion and explicit
time integration. Pressure uses the shared CSR/CG/IC(0) implementation, reusing
the factorization and warm-starting from the preceding pressure. A closed domain
has one pressure gauge; disconnected pockets and incompatible imposed flux fail.
Pressure-outlet gradients use the half-cell distance. Wall temperature and heat
flux, and explicit hA transfer to a lumped solid, enter conservative energy fluxes.

`advection=0` retains donor-cell upwind. `advection=1` selects piecewise-linear
minmod reconstruction. The tighter advective/diffusive step budget is 0.4 rather
than 0.8. This improves spatial transport while time integration remains first
order. Reconstruction flattens at extrema. The 2D obstacle momentum path retains
the original first-order wall stencil; thermal reconstruction also flattens beside
solid cells. The laminar path has no turbulence closure; SST-2003m (`flow_model=1`)
is separate ([TURBULENCE_RANS.md](TURBULENCE_RANS.md)).

`run` chooses dt from advection, viscous/thermal diffusion and interface heat
transfer, and retries a forcing-induced CFL rejection with bounded halving.
Requested/actual dt and the stability rate are available in diagnostics. Direct
`step` rejects an excessive dt. A steady label additionally requires field-change,
divergence, pressure residual and boundary mass checks, not merely an exhausted
step budget. Three-dimensional UI maps are explicitly labeled central XY slices;
vector glyphs are XY projections. They are not a volumetric rendering or 3D
streamlines. API probing accepts an explicit k index and returns w and z.

Result format LABCFD03 uses explicit little-endian words and binary64 fields,
includes nz, w and new diagnostics, and retains a frozen project definition.
Generated grids, solvers and results remain distinct from CAD/render/FEM meshes.

Validation: plane duct profiles along each of X/Y/Z, conservative inlet
thermal transport, and periodic scalar advection in 2D/3D. At 32 cells per
wavelength, a half-domain translation of a sine has RMS error 0.171407 K with
upwind and 0.0466264 K with minmod. At 64 cells minmod gives 0.0176866 K.
A transported unit step remains within its original range. These checks do not establish universal CFD accuracy.

References: [NASA VULCAN-CFD manual](https://ntrs.nasa.gov/api/citations/20205000767/downloads/NASA-TM-2020-5000767Final.pdf)
for the MUSCL/limiter family; Ergaster's bounded Cartesian implementation is
project owned and not a port of that solver.

A true square duct with no-slip on four side walls is checked against the double
Fourier sine-series solution of `nu*(u_yy+u_zz)=-a`. RMS errors decrease from
0.005276 to 0.001433 m/s on 4²/8² cross-sections. A heated slip-wall channel gives
outlet mean 320 K from `Q=mdot cp deltaT`, errors 1.13e-6 and 6.11e-9 K on 4³/8³.
Integrated thermal imbalance is below 3e-13 J for these cases. Plane-channel tests
exercise all three flow axes. Central-difference vorticity is returned as magnitude
in 3D (signed z component in 2D).

A five-step moving-wall startup benchmark measured ~0.079 s/step at 32³ and
~1.24 s/step at 64³, with 88/182 pressure iterations and ~9.5/74.2 MB recorded
runtime buffers. These are startup cost measurements, not converged cavity claims.
3D external-wall/obstacle force integration is not implemented; API reports
`wall_force_available=false`. The 2D force integration remains available.
3D classification is regenerated rather than reused from the 2D cache.

A finite-height CAD obstacle test leaves upper slices fluid, projects to divergence
below 3e-11 /s and changes solid-cell classification after a width edit. The
current result loader validates the current frozen-definition fingerprint.
Obsolete LABCFD01/02 archives are rejected, without a migration decoder.

The 2D Ghia Re=100 cavity also compares both advection schemes at 16²/32²,
t=30 s and common actual dt=.0025 s: centerline RMS errors are .0287066/.0144679 m/s (upwind) and
.0142180/.00254444 m/s (minmod). Finest maximum minmod discrepancy is
.00604 m/s. `test_cfd_validation --scheme-only` repeats this comparison;
the standard test includes it. Limited reconstruction is not a universal
second-order accuracy claim near walls or discontinuities.

SST now offers a pressure-only CUDA hybrid, distinct from the fully resident
laminar MAC path. See COMPUTE_BACKENDS.md for the measured selection threshold.
