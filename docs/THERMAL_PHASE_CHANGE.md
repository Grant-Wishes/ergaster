# Solid-liquid phase change in transient thermal FEM

Phase 25B adds melting and solidification to the transient spatial thermal FEM (`src/thermal/fem_solve.c`): the enthalpy method,
with the latent heat of a material released or absorbed over a mushy interval.

## Model

- **Record:** `thermal.phase` (one per base material, which needs a thermal material): `solidus` and `liquidus` (K) and the
  `latent_heat` (J/kg). The liquid fraction f rises linearly from 0 at the solidus to 1 at the liquidus. A pure substance melts at
  one temperature: give it a narrow interval. The validation asks for 0 < solidus, liquidus >= solidus + 0.01 K and a latent heat
  from 1 J/kg to 1e9 J/kg; at most 32 phase-change materials take part in one study.
- **Studies:** transient thermal FEM studies only; a steady study ignores the records.
- **Capacity:** with phase change the capacity matrix is lumped (HRZ: the diagonal of the consistent matrix scaled to the element
  volume), as phase-change codes do. Lumping keeps each node's latent term on its own row and avoids the spurious undershoots of a
  consistent capacity next to a sharp front. Studies without phase change keep the consistent matrix and are unchanged.
- **Nodes:** the latent mass rho L of each element is lumped on its nodes in the same way. A node shared by several phase-change
  materials takes the phase of its largest latent mass.
- **Step:** backward Euler on the enthalpy u(T) = c T + Lm f(T) of each node:
  R(T) = (u(T) - u_old) / dt + K T - s = 0 on the free nodes. R is the gradient of a strictly convex energy, so the step is a
  generalized Newton iteration, (K + diag(u'(T)) / dt) d = -R, with an exact line search on that energy along d. Every iteration
  lowers the energy whatever the kinks of f at the solidus and the liquidus, and once every node sits on its final branch the full
  step is taken.
  - The tangent depends only on which nodes are mushy, so it is rebuilt and refactored only when that set changes.
  - The linear solves are inexact while the iterate is far from the solution: relative tolerance 1e-3 times the last move (K),
    between the study tolerance and 1e-6. The last iterations, whose moves are tiny, solve to the study tolerance.
  - Converged when no node moves by more than 1e-8 K; the step is refused after 200 iterations (reduce dt).
- **Energy:** the stored energy of the result is sensible plus latent. The heat balance includes the latent term, so heat in =
  stored is checked as for any transient study.

## Result

- **Fields:** the nodal liquid fraction of the final state, next to the temperature.
- **Diagnostics:** the latent energy, the molten volume, the Newton iterations and the tangent factorizations over all steps.
- **Storage:** a result with phase change adds `phase.bin` to its directory (magic `LABPH001`, checksummed): the liquid fraction
  field and the diagnostics. Every other result keeps its files unchanged.
- **API:** `thermal.phase.set`, `thermal.phase.list` and `thermal.phase.inspect` edit the records (schema digest refrozen:
  322 tools). `thermal_fem.result.summary` gains a `phase_change` block (latent and sensible energy, molten volume, liquid
  fraction range, Newton iterations, tangent factorizations), and `thermal_fem.result.probe` returns the `liquid_fraction` of the
  node. The console command `thermal.phase ID MATERIAL VERSION SOLIDUS LIQUIDUS LATENT_HEAT` (ID 0 creates) sets a record.

## Project format

A project with `thermal.phase` records is written as **LAB 21**: LAB 20 plus `THERMAL_PHASE id material version solidus liquidus
latent_heat` lines. Every other project stays LAB 20, with unchanged files and hashes. Both formats are read.

## Validation

`tests/test_thermal_phase.c` (`make test-thermal-phase`) compares the one-phase Stefan problem with Neumann's closed form: a slab
at its melting temperature with one face raised to T_w melts with the front at X(t) = 2 lambda sqrt(alpha t),
lambda exp(lambda^2) erf(lambda) = St / sqrt(pi), St = cp (T_w - T_m) / L. The same law holds for the solidification of a liquid
at its melting temperature with a cold face.

| case (0.5 m x 0.1 m x 0.1 m bar, T4, h 0.02 m, rho = cp = k = 1, L = 100 J/kg, 0.02 K interval, St 0.5, 200 steps of 2.5e-4 s) | expected | measured |
|---|---|---|
| melting, face raised by 50 K | front 0.20786 m | 0.20830 m (0.21 %); latent energy = rho L X A to 1e-9; heat in = stored to 2.2e-12 |
| solidification, face lowered by 50 K | front 0.20786 m | 0.20830 m (0.21 %); heat out = stored to 5.0e-11 |

The front only reaches 0.21 m, and ahead of it the solid stays at the melting temperature, so the length of the bar beyond does
not enter the solution. On the Mac M4 the test takes about 16 s; the melting run uses 1341 Newton iterations, 913 tangent
factorizations and 34,901 PCG iterations on 6534 nodes.

The test also checks the record validation (a thermal material is needed, the interval is at least 0.01 K, the latent heat is
positive, one record per material), the console command, the LAB 21 and LAB 20 project roundtrip, and the `phase.bin` result
roundtrip.

## Limits

- No convection in the melt: the liquid conducts like the solid, with the same conductivity and specific heat.
- No change of density or volume on melting.
- No undercooling or kinetics: the liquid fraction is a function of the temperature only.
- The mesh stays fixed; the front is resolved by the liquid fraction, not tracked.
- A solid that sits exactly at its solidus, as in the Stefan test, costs several Newton iterations per step: the unstructured T4
  mesh lets its nodes dip about 1 mK below the solidus near the front, and those nodes sit on the kink of f.
