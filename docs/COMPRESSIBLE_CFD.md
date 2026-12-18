# Subsonic ideal-gas Euler

The separate `flow_model=2` runtime advances cell-centred conservative variables
rho, rho*u, rho*v, rho*w and rho*E. It does not use the incompressible pressure
projection. The current supported equations are **inviscid Euler**, with a
calorically perfect ideal gas. Viscous compressible Navier–Stokes, no-slip gas
walls, gas wall heat transfer and compressible SST are not implemented.

The EOS is p=(gamma-1)(rhoE-rho|u|²/2), T=p/(rho R), a=sqrt(gamma p/rho).
Derived cv=R/(gamma-1), cp=gamma R/(gamma-1); medium cp is not a second gas EOS.
The study records gamma, R, initial absolute pressure and temperature. Initial
rho follows the EOS. Pressure is absolute in probes, results and plots.

A single conservative face flux is added with opposite signs to adjacent cells.
Rusanov flux uses the maximum |normal velocity|+sound speed. First-order states
or primitive-variable minmod MUSCL reconstruction feed SSP-RK2 time integration.
The state is published only after both stages pass positivity and finite-value
checks. No nonphysical density/energy clamping is concealed. A CFL rejection can
retry with a smaller recorded step; invalid physical states return an error.
The multidimensional bound sums (|u_a|+a)/h_a, with configured CFL <=0.5.

Supported boundaries:

- Paired periodic faces and reflecting slip/adiabatic walls.
- Subsonic inlet: total absolute pressure, total temperature, inward direction.
  The magnitude of the BC velocity vector is **not** a prescribed speed.
  An outgoing acoustic invariant determines the entering speed.
- Subsonic outlet: prescribed static absolute pressure, interior entropy and
  outgoing acoustic invariant. Backflow and sonic outlet states are rejected.

No-slip or thermal-wall requests are rejected explicitly. Mach >=1 is rejected;
Mach >0.8 warns about the boundary of the validated subsonic regime. Very low
Mach (<0.03) warns that the incompressible path is preferable. A subsonic state
check does not certify arbitrary shocks or discontinuities; smooth flows are
the validated target.

`test_compressible` checks small acoustic waves, a finite-amplitude smooth
isentropic simple wave before steepening, 32/64/128 refinement, 3D extrusion,
characteristic uniform duct, conservation, CFL failure, physical-state failure,
continuation and portable result round-trip. The analytic simple wave transports
the Riemann invariant with its local characteristic speed. See the primary
[Clawpack Euler derivation](https://www.clawpack.org/riemann_book/html/Euler.html).
No solver code or runtime dependency is imported from Clawpack.

`examples/cfd-subsonic-duct.labscript` demonstrates the total/static pressure
conventions. Periodic mass, momentum and energy balances use the same numerical
face fluxes as the update. Boundary-flow balances subtract integrated fluxes;
they are not inferred only from sampled centre velocities.

CFL refinement isolates SSP-RK2 at a fixed grid using the first-order spatial
flux, avoiding minmod switch changes as a confounding temporal effect. The
separate 32/64/128 spatial study tests limited MUSCL. Both use the existing
VerificationStudy evidence and record conservative balances. Observed order is
case-specific; it is not a blanket second-order accuracy claim for limited
reconstruction near extrema.
