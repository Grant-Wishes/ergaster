# Layered J2 plasticity in the corotational shell (Phase 25A)

The nonlinear shell of Phase 23 (CR-MITC4, rectangular flat elements, exact tangent, direct LDLT with inertia, arc length) can now yield. A region whose structural material has a plastic record (`structural.plastic`: yield stress, linear
isotropic hardening modulus, calibrated equivalent plastic strain limit) is a **layered J2 shell**: the membrane and bending response of every element is the integral through the thickness of a plane-stress J2 law, with the history of every
layer kept per Gauss point and advanced only when an increment is accepted. Everything else of the 23 shell is unchanged: the corotational frame and the exponential map of the rotations (large rotations, exact), the transverse shear (MITC4,
elastic), the drilling penalty (elastic), the loads, the supports, the direct solver and the arc length.

This page is the formulation, the field of validity and the limits. The numbers that validate it are in [the Phase 25A report](PHASE25A_REPORT.md); the requirement built on it is [COLLAPSE_REQUIREMENT.md](COLLAPSE_REQUIREMENT.md).

## What it models, and what it does not

| Modelled | Declared elastic or absent |
|---|---|
| J2 (von Mises) yield, associative flow, isotropic linear hardening (perfect plasticity when the hardening modulus is 0) | transverse shear stays elastic (5/6 G t), with a diagnostic of how much it would matter (`shear_ratio`) |
| plane stress in every layer (the thickness strain is the plastic incompressibility, never needed) | the drilling rotation keeps its artificial penalty (`1e-3 G t`), small against the plastic membrane tangent |
| large rotations with small corotational strains | no finite-strain plasticity: the total strain at a surface is checked against 5 % (`LAB_SHELL_STRAIN_FIELD`, warning 128) and the equivalent plastic strain against the calibrated limit of the material (`plastic_limit`, warning 256) |
| monotone loading, elastic unloading, reverse yielding with an expanded elastic range (isotropic hardening) | no kinematic hardening (no Bauschinger effect), no rate effects, no temperature-dependent properties (shell studies refuse property tables), no damage, fracture or fatigue |

## Section and element

At each of the 2x2 in-plane Gauss points of an element the generalized strain `(eps_m, kappa)` is `B q` with the same `B` matrices as the elastic element (`lab_shell_local_strains`), and the strain of a layer at `z` is
`eps(z) = eps_m + z kappa` (engineering shear). The through-thickness rule is Gauss-Lobatto with `n` points (`structural.nonlinear.shell_layers`, 3 to 41, default 11): both surfaces are points of the rule, so the **first yield at a surface
is captured exactly**; the rule integrates `z^0` and `z^2` exactly, so with a yield stress tending to infinity the layered element is the elastic element to rounding (`test_nonlinear_shell_plastic element`: force 5e-16, tangent 1e-15).
The section resultants are `N = sum w_k sigma_k`, `M = sum w_k z_k sigma_k` and the section tangent `[Dmm Dmb; Dbm Dbb] = sum w_k [1 z; z z^2] C_k`, with `C_k` the algorithmic tangent of the layer. The corotational element then
needs nothing else: `f = J^T f_L`, `K_t = J^T K_L J + sum_i (f_L)_i H_i`, with the layered `f_L` and `K_L` replacing `K q` and `K` (the membrane-bending coupling of a plastic section is handled by a compressed 16 x 16 contraction over
`(dx, dy, phix, phiy)` of the four nodes; shear and drilling keep their grouped contraction, so the elastic path is bit-identical).

Layers per element: `4 Gauss points x n layers` records of 48 bytes (`ep[3]`, equivalent plastic strain, dissipation, plastic work). The Box at 2.5 mm (6 k elements, 11 layers) holds 12.7 MB of history.

## Return mapping in plane stress

Vector notation `sigma = (s_x, s_y, tau)`, `eps = (e_x, e_y, gamma)` with **engineering** shear, so that `sigma . eps` is the work density. The von Mises stress is `sigma^T A sigma`, `A = [[1,-1/2,0],[-1/2,1,0],[0,0,3]]`; the flow
is `d eps^p = dlam A sigma / sigma_vm` and `dlam` is the increment of the equivalent plastic strain `kappa`. With `Y(kappa) = Y0 + H kappa`, `e = eps - eps^p_n` and backward Euler:

    sigma = Xi(theta) e,    Xi = (C^-1 + theta A)^-1,    theta = dlam / Y(kappa + dlam),    sigma^T A sigma = Y(kappa + dlam)^2     (one scalar equation in dlam)

`C^-1` and `A` share their eigenvectors, the sum and the difference of the normal components and the shear, with eigenvalues `c = ((1-nu)/E, (1+nu)/E, 2(1+nu)/E)` and `a = (1/2, 3/2, 3)`, so `Xi = diag(1/(c_i + theta a_i))` in that basis: no
matrix is inverted. The equation is strictly decreasing in `dlam` (derivative `-2 (Y_n/Y^2) sigma^T A Xi A sigma - 2 Y H < 0`, positive at 0 exactly when the trial yields, negative at infinity), so Newton safeguarded by bisection always finds its
root; it stops at `|phi| <= 1e-13 Y^2` followed by one polishing step. The consistent tangent, from differentiating `sigma = Xi e` and the consistency condition,

    C_alg = Xi - (Xi A sigma)(Xi A sigma)^T / ( Y^3 H / Y_n + sigma^T A Xi A sigma )

is symmetric and has `C_alg A sigma = 0` for perfect plasticity. The plastic work is the integral of the yield stress over the equivalent plastic strain, `Y0 dkappa + H/2 (kappa_new^2 - kappa_old^2)`, exactly as in the solid kernel, and the
dissipation is `Y0 dkappa`.

**The on-surface rule.** A layer with `kappa > 0` whose elastic trial lies within `1e-9` of the yield surface from inside is treated as plastic with a zero multiplier. Re-evaluating an accepted state (a restore, a probe at its end) lands on the
yield surface to the last bit, where a strict test would pick the elastic or the plastic tangent at random; with the rule the tangent is the **continuum** elastoplastic tangent, the one the next infinitesimal increment sees, and it is the limit of
the algorithmic tangent of a vanishing increment (`test_shell_plastic`: 1.8e-10 of E).

## Plasticity and the path-following drivers

* **History.** The trial history of every assembly is written to a scratch array; `commit` copies it to the result only for an accepted point. Rejected steps, Newton iterates, line-search trials and the probes of the localization of a critical point
  all start from the committed history of the last accepted point. Elastic unloading needs nothing special (the layer is inside its surface, `kappa` and the plastic strain are kept, the dissipation never decreases).
* **Line search.** The merit function of the load-controlled driver for a plastic shell is the **incremental potential** of the backward Euler update, `elastic energy + (plastic work since the last accepted point) - lambda F.u`: its gradient is the
  internal force and its Hessian the algorithmic tangent (checked by differences in `test_nonlinear_shell_plastic element`). The elastic energy alone is not a potential once a layer yields. The arc-length corrector of a plastic run backtracks on the
  residual (the same Armijo rule), because a full Newton step across the boundary between plastic loading and elastic unloading cycles between the soft and the stiff branch.
* **Stability and the predictor use the continuum tangent of the reached state.** The algorithmic tangent of the step that reached a plastic state carries the factor `1 - 3 mu dkappa / q` of that step (about 30 % for a plastic strain increment of
  1e-3): it is softer than what an infinitesimal continuation sees, so an inertia or a predictor taken from it would be wrong by a finite amount however short the next step. Classification, eigenpairs and the predictor tangent are therefore
  taken from `assemble_continuum`: every element evaluated again with the layer history the last assembly produced as the committed history (the layers on their surface count as loading, the others as elastic). The Newton iteration itself
  uses the algorithmic tangent, which is the exact derivative of the residual. The first inertia change of the continuum tangent is Hill's lower bound for the loss of uniqueness of an elastoplastic solid.
* **Corners.** A plastic path turns by a finite angle however short the step where the yielding spreads. In a plastic run the three geometric acceptance tests of the arc length (jump, backward, turn) are provisional: a point that fails them is
  classified anyway, and if its inertia differs from the reliable anchor's the failure is overridden and the corner is located as a critical point (counted in `plastic_corner_points`). After three failures in a row, or a failure of an already tiny
  step, a step is tried with a constraint plane normal to the displacement part of the tangent (no load component): it meets a branch along which the displacement keeps growing, rising or falling in load (`plastic_displacement_planes`).
  A path that turns back on itself in displacement (a snap-back of a plastic structure) is not covered; the run stops with the termination `ARC_NO_CONVERGENCE` and the partial path is a lower bound.
* **Localization.** The bisection of a critical point evaluates one-step responses from the history of the last committed point. When the reliable anchor is an earlier point (an unreliable one was accepted since) a probe would be evaluated behind
  its own history; a plastic run then records the crossing as INDETERMINATE between the anchor and the new point with the tolerance not met, and goes on.
* **No branch switching** with a plastic material (validation refuses `arc_branch_switch`): the secondary path of an elastoplastic structure is not that of the elastic tangent. Critical points of the fundamental path are classified as before.

## Energy

A plastic run has the work balance `W_ext = U_elastic + W_plastic` (`energy_residual`; the plastic work includes the hardening energy), with the external work integrated by the trapezoid between accepted points. The balance is computed for every
run, reported as `energy_balance = |residual| / max(W_ext, U_e + W_p)` and enters the numerical evidence of the collapse requirement; the pure-bending and strut runs of the validation have 1.5e-3 and 5e-4. It is accuracy evidence only in
the sense that it falls with the increment; it is not an error bound.

## Cost

Per element and evaluation (one core of the DGX Spark, release build): see the report, section A7. The plastic element does the elastic jets work plus four section evaluations of `n` layers and a 16 x 16 contraction; each classification of a
plastic run assembles once more (the continuum tangent).

## Field of validity

* Total strain at a surface layer up to 5 % (warning beyond), equivalent plastic strain up to the calibrated limit of the material (warning beyond). Large rotations are exact, large strains are not.
* Perfect geometry, rectangular flat elements, zero offsets, dead loads (the 23 limits). A pressure does not follow the current normal.
* Through-thickness error: the section integral of a plastic section converges with the layers at the rate of a kink (`O(h^2)` of the layer spacing for the fibre integral): 11 layers give the fully plastic moment of a rectangular section within
  1.2 % of `M_p`, 21 within 0.15 %, 41 within 0.09 %; **the layer count is not covered by the mesh refinement or the increment halving of the evidence**, so a result whose quantity depends on the fully plastic moment should be run at two layer counts.
* Shell kinematics have a lateral strain linear in `z`; beam theory has a free lateral strain per fibre. In the elastoplastic transition of a narrow strip the shell section is up to 1 % of `M_p` stiffer than the beam formula; fully plastic they coincide.
* The clamp of a shell restrains the deformation of the cross-section where the plastic hinge of a clamped strip forms, so its collapse load is above `M_p / L` (by 13 % for a strip of width twice the thickness): that is shell behaviour, not an error (the limit of
  complete restraint, plane-strain bending of a wide plate, is `2 / sqrt(3) = 1.155` times `M_p`). It was not validated against the solid: the T10 solid with the J2 of Phase 22 cannot follow the plateau under load control, so B3 of the report compares the path up
  to 1.4 of the first yield, where the plastic zone at the clamp is deep. Pure bending with the cross-section free gives `M_p` exactly.
