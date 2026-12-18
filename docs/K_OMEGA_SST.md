# SST-2003m

The incompressible RANS path implements the SST-2003m variant documented by the
[NASA Turbulence Modeling Resource](https://tmbwg.github.io/turbmodels/sst.html),
based on Menter, Kuntz and Langtry (2003), *Ten Years of Industrial Experience
with the SST Turbulence Model*. The suffix matters: production uses strain
magnitude and the isotropic turbulent normal stress is omitted from momentum.
This is a constant-density, linear eddy-viscosity model, not a Reynolds-stress
transport model or a compressible turbulence model.

The per-unit-mass equations are

```
Dk/Dt = Pk - beta* k omega + div[(nu + sigma_k nu_t) grad k]
Domega/Dt = gamma Pk/nu_t - beta omega^2
            + div[(nu + sigma_omega nu_t) grad omega]
            + 2(1-F1) sigma_omega2 grad(k).grad(omega)/omega
nu_t = a1 k / max(a1 omega, S F2),   S^2 = 2 Sij Sij
Pk = min(nu_t S^2, 10 beta* k omega)
```

`gamma Pk/nu_t` is evaluated with the analytically cancelled expression at zero
eddy viscosity. Constants are beta*=0.09, a1=0.31; the near/far pairs are
sigma_k=(0.85,1), sigma_omega=(0.5,0.856), beta=(0.075,0.0828),
gamma=(5/9,0.44). Each pair is blended with F1. With distance d,

```
CD = max(2 rho sigma_omega2 grad(k).grad(omega)/omega, 1e-10)
F1 = tanh(min(max(sqrt(k)/(beta* omega d),500 nu/(d^2 omega)),
              4 rho sigma_omega2 k/(CD d^2))^4)
F2 = tanh(max(2 sqrt(k)/(beta* omega d),500 nu/(d^2 omega))^2)
```

`src/fluid/sst.c` contains this pure closure. `rans.c` owns transport, wall
geometry and diagnostics. Momentum receives the divergence of the symmetric
eddy stress, not a spatially constant replacement viscosity. Molecular stress
remains in the existing MAC predictor.

Transport is segregated: old-velocity closure and k/omega transport trial,
MAC predictor/projection, temperature transport, then commit. Upwind transport,
central variable-coefficient diffusion, point-implicit destruction/diagonal
losses and explicit neighbour values form a steady pseudo-time iteration.
This implementation is validated as a steady RANS approach; accurate URANS
frequency/phase predictions have not been established. `turbulence_relaxation`
relaxes the transport increment. Residuals measure the undamped source-minus-
sink equation, normalized by max(local variable, recorded inlet variable).
Small dt or relaxation cannot make that residual disappear.

Inlet/initial k and omega are explicit study values. `lab_sst_initialize`
converts intensity I (fraction), reference speed U and length L using
k=1.5(UI)^2 and omega=sqrt(k)/(0.09^0.25 L). No intensity is inferred from a
material name. Floors, Pr_t, relaxation and tolerances are stored in the study.
Floor events and excessive viscosity ratios are reported. Trial values are
committed only after the flow step succeeds.

The primary internal-flow reference is Moser, Kim and Mansour (1999),
*Physics of Fluids* 11, 943–945, [published channel data](https://turbulence.oden.utexas.edu/MKM_1999.html).
A compact unmodified subset is in `tests/fixtures/fluid/channel180-dns.txt`.
The data use Re_tau=178.12, not exactly 180. Numerical refinement error and
closure-model discrepancy are reported separately. A channel agreement is not
validation of arbitrary separated flow or industrial geometries.
