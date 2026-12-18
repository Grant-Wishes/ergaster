# Resolved SST walls

The supported strategy is wall-resolved SST. The first cell centre should have
y+ of order one; the recorded acceptance limit defaults to 2. No log-law wall
function is applied on coarse grids. A warning is emitted when the maximum
wall-adjacent y+ exceeds the selected limit.

Exterior Cartesian wall distance is exact. Solid-cell obstacles seed an
Eikonal fast-sweeping distance field on the Cartesian classification. This is
a grid approximation near stair-step corners, not exact CAD distance. Distance
is computed once per frozen runtime/grid/boundary identity, not per timestep.
Changing CAD, grid or boundary definitions creates a new runtime. Old grids or
results cannot supply a current load transfer without matching definition hash.

At a resolved wall k=0. Omega uses 60 nu/(beta1 d1^2), where d1 is the adjacent
cell-centre distance and beta1=0.075. Molecular shear is obtained from the
half-cell tangential velocity difference. `u_tau=sqrt(|tau_w|/rho)` and
`y_plus=d1 u_tau/nu`. Statistics are wall-area weighted and include minimum,
mean, maximum and the fraction of wall area inside the configured target.
The displayed adjacent-cell field uses the largest incident-wall value at a
corner; a wall-area mean is not a volume mean.

Uniform Cartesian spacing limits efficient high-Reynolds boundary-layer
resolution. A low y+ alone does not establish adequate boundary-layer or
separation resolution. Grid refinement, transport convergence and a relevant
model reference remain necessary. Coarse walls are warned about rather than
silently switched to an unvalidated wall function.
