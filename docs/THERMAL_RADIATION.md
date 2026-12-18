# Surface-to-ambient radiation

Lumped thermal boundary type 3 uses `coefficient` as emissivity epsilon in [0,1],
`area` in m², and `temperature` as the large environment temperature in kelvin.
The outward power is

    Q = epsilon sigma A (T^4 - Tambient^4)
    sigma = 5.670374419e-8 W m^-2 K^-4

The sign reverses when the environment is warmer. A fixed-temperature node still
reports the heat supplied/removed by its thermostat. Multiple radiation
boundaries sum independently; a positive-emissivity boundary anchors a steady
thermal component.

Backward Euler solves the nonlinear temperature at each step. Newton uses the
positive tangent 4 epsilon sigma A T^3, the existing matrix-free thermal PCG,
and residual backtracking with a positive-kelvin admissibility check. Failure
leaves committed thermal state unchanged. Temperature-dependent radiative power
is recomputed each iteration, not frozen at the initial temperature.

The test suite checks steady radiation, mixed convection/radiation, and transient
cooling against a refined RK4 integration of the scalar ODE. The backward-Euler
error decreases approximately linearly with timestep. Energy bookkeeping uses
accepted endpoint heat flux, consistent with backward Euler.

This models a surface seeing a large isothermal environment. It does not model
view factors, participating media, spectral properties or ray tracing. Spatial
thermal FEM radiation integration is not yet implemented.

Residual diagnostics separately report the assembly-roundoff bound
8 machine_epsilon times the local equation magnitude. It accounts for Kelvin-state
subtraction in stiff/coupled timesteps; it is not a relaxed material/validation
tolerance. Newton iteration and backtracking counts, residual and roundoff bound
are available in runtime diagnostics and experiment channels.
