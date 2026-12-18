# Incompressible RANS

`flow_model=1` selects SST-2003m on the existing 2D/3D Cartesian MAC grid.
`flow_model=0` retains the laminar reference path. `flow_model=2` selects a
separate inviscid ideal-gas solver; it cannot also select SST.

The model owns k, omega, nu_t, blending/diffusion coefficients, trial buffers
and cached wall distance. These are runtime data. The project stores controls
and boundary definitions, never iteration scratch. SST has a measured CUDA pressure-only hybrid: transport remains CPU FP64,
pressure PCG uses the existing CUDA CSR backend. AUTO selects that hybrid only
on GB10 at >=262144 3D cells. Euler remains CPU-only and rejects explicit CUDA.
Existing laminar CUDA support is retained.

Read [SST equations](K_OMEGA_SST.md) and [wall treatment](WALL_TREATMENT.md).
Steady status requires the existing momentum-change, temperature-change,
continuity, pressure-solver and mass-balance checks **and** both undamped
k/omega equation residuals. Wall validity remains a separate condition.
A converged bad-wall result is not an acceptable validated candidate.

Heat transport uses `alpha_eff = k_molecular/(rho cp) + nu_t/Pr_t`, with
recorded Pr_t=0.9 by default and an explicit override. Internal diffusion uses
face-averaged eddy viscosity; resolved wall flux uses molecular conductivity
and the half-cell temperature gradient. No arbitrary h is substituted for
this solved flux. The Pr_t closure is empirical and constant; it does not
resolve turbulent heat-flux anisotropy.

`examples/cfd-sst-channel.labscript` is a periodic, pressure-gradient-driven
plane channel with cross-stream heat transfer between 300 K and 320 K walls.
The heated test compares its steady heat flux with an independent series-
resistance integration of the solved effective conductivity and checks energy
balance. This verifies scalar transport; it is not an independent experimental
validation of Pr_t or a general duct Nusselt correlation.

Run `build/release/test_sst --refinement` for the 128/192/256 wall-normal
DNS comparison. Individual runs use `build/release/test_sst 128 180`. Add `0 heat` for the cross-stream thermal case, or use `1`
instead of `0` for the extruded 3D channel. The default test is a bounded
closure/transport/rollback smoke; it must not be mistaken for the long reference.
The higher resolution runs take substantially longer because momentum diffusion
is explicit. No wall function, transition model, LES, DES or DNS is implemented.

A separate model-envelope warning is emitted outside periodic plane channels
with resolved Y walls, slip Z extrusion and friction Reynolds number 150–185.
That narrow neighbourhood reflects current reference coverage; residual and y+
checks alone do not remove the warning for cavities, external flow or separation.

Independent thermal comparison: `test_sst 128 150 0 reference` uses Re_tau=180,
Pr=.71 and the constant-temperature-difference correlation in
[Tsukahara et al., Eq.8/Fig.7](https://arxiv.org/pdf/1406.0586).
The measured Nu discrepancy is 7.38% with unchanged Pr_t=.9; see the Phase15
report for the definition, comparison bound and numerical balance.

Temperature is a passive scalar: viscous and pumping dissipation are not heat
sources in this model. Engineering cooling cases should have small Eckert/
Brinkman effects or account separately for that omitted source. The Agent
acceptance preserves diffusivity/Pr while scaling cp/k so pump power is below
0.61% of imposed component heat. Canonical normalized DNS/scalar checks are
mathematical transport comparisons, not full mechanical/thermal energy closure.
