# Small-strain J2 material

The plane-stress version of this law in a layered shell section, with the collapse of the structure it produces, is [PLASTICITY_SHELL.md](PLASTICITY_SHELL.md) and [COLLAPSE_REQUIREMENT.md](COLLAPSE_REQUIREMENT.md) (Phase 25A).

The constitutive kernel is allocation-free and independent of element geometry.
Input is total engineering strain and read-only committed state. Output is trial
stress, consistent tangent and trial history. Failed evaluations leave output
and committed state unchanged.

For elastic trial deviator s, q = sqrt(3/2 s:s), current yield
Y = Y0 + H kappa. When q > Y, the radial return is

    delta_kappa = (q - Y) / (3 G + H)
    s_new = (1 - 3 G delta_kappa / q) s

Plastic strain increment is (3/2) delta_kappa s/q in tensor notation. Engineering
shear components are doubled. The exact derivative of this update supplies the
algorithmic tangent, including the derivative of the radial direction. H is the
hardening modulus with respect to equivalent plastic strain, not the uniaxial
tangent modulus; the latter is E H/(E+H). H=0 is perfect plasticity.

The state separates accumulated plastic work from irreversible dissipation:
for constant properties, Wp increment = Y0 delta_kappa +
H/2 (kappa_new^2-kappa_old^2), dissipation increment = Y0 delta_kappa.
Hardening energy is H kappa^2/2. Temperature-varying properties use values at
the current trial temperature; this is a rate-independent small-strain model,
not a thermodynamic model of phase transitions or annealing.

References: [Simo and Taylor, 1985](https://doi.org/10.1016/0045-7825(85)90070-2)
and [INL radial-return documentation](https://mooseframework.inl.gov/source/materials/RadialReturnStressUpdate.html).
The implementation uses the closed-form linear-hardening return and its analytic
derivative, without an external constitutive package.

`test_plasticity` checks uniaxial loading/yield/hardening/unloading, permanent
strain, arbitrary multiaxial paths, finite-difference tangent, thermal strain and
invalid inputs. `test_nonlinear` exercises actual CAD-derived T4/T10 meshes and
load/unload solves. Isotropic hardening does not model the Bauschinger effect,
kinematic hardening, fatigue, fracture or finite-strain plasticity.
