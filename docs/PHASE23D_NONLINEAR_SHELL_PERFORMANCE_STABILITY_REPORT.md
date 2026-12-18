# Phase 23D — nonlinear shell: fast exact element, direct LDLT with inertia, stability of equilibria

Baseline `af3d4ad39742c639498596fd743ae2b5cef33180` (main). Machine: DGX Spark, aarch64 Linux, GB10, gcc 13.3.0,
`-O2 -g` as in the Makefile, **single thread** for every timing. Raw logs: `tmp/phase23d/` (baseline, partA, partB,
suite_A, suite_B, suite_C). Handoff and boundaries: [PHASE23D_HANDOFF.md](PHASE23D_HANDOFF.md).

## 1. Gates

| Gate | Measured | Threshold | Result |
|---|---|---|---|
| A-ACCURACY force, production vs long-double oracle (78 states, 3 geometries) | max 3.14e-12 | 1e-10 | PASS |
| A-ACCURACY tangent (Frobenius) | max 9.8e-16 | 1e-9 | PASS |
| A-ACCURACY tangent symmetry | production exactly symmetric (0); oracle 4.1e-16 | consistent with oracle | PASS |
| A-ACCURACY FD tangent test of 23C (existing threshold 2e-7) | 6.9e-15 / 2.0e-11 / 4.0e-11 / 6.1e-11 (baseline 7.0e-15 / 1.5e-11 / 3.4e-11 / 4.3e-11) | 2e-7 | PASS |
| A-ACCURACY 23C validations (plate 0.257 %, cantilever 0.0054 %/0.0057 %, linear limit, objectivity) | identical to the printed precision; see 3.4 | within 1e-8 or explained | PASS |
| A-ACCURACY full suite | 82 invocations, exit 0 (baseline 79, + 3 new) | green | PASS |
| A-PERFORMANCE element (forces + exact tangent, A4 states) | **10.4 us** worst, 10.2 us mean (self-contained call 28.7 us) | <= 150 us | PASS |
| A-PERFORMANCE strip16 total | **0.680 s** (MINRES) / **0.100 s** (direct LDLT) | <= 5 s (baseline 72.6 s) | PASS |
| A-PERFORMANCE assembly scaling | 10.1–10.9 us per call from 64 to 1600 elements | linear in elements | PASS |
| B2 inertia (all non-degenerate cases) | exactly equal to dense Jacobi eigenvalues in 10 cases (random SPD, six shifted Laplacians, S1 = 0, S2 = 1 negative) and to the known inertia in 3 more | exact | PASS |
| B2 residual, well-conditioned cases | refined solve <= 3.8e-14 (raw <= 1.4e-12, see 4.2) | <= 1e-12 | PASS (refined) |
| B2 finest shell mesh of the ladder: time / memory | Box 1.25 mm, 142 308 DOF: **7.1 s / 848 MiB** envelope (RSS 974 MB) | <= 10 s and <= 2 GB | PASS |
| B5a S1 (0.971 Pcr) | 10 increments, all STABLE | all STABLE | PASS |
| B5b S2 perfect, stop_at_critical | critical point, bracket [2.470312, 2.471875] contains Pcr_lin 2.471197; deviation of the midpoint -0.0042 % | within 1 % of Pcr_lin | PASS |
| B5b S2 continue_flagged | 4 increments beyond the bracket, all UNSTABLE with n_neg = 1 | UNSTABLE, n_neg = 1 | PASS |
| B5c S3 imperfect (Fz 1e-3), direct | 82 accepted / 5 rejected, passes 0.99 lambda_cr, completes, n_neg = 0 everywhere | completes, n_neg = 0 | PASS |
| B5d elastica, tip rotation error, finest mesh | +0.199 / +0.018 / -0.001 % (Fz 1e-3), -0.009 / -0.006 / -0.002 % (Fz 1e-4) at P/Pcr_E = 1.1 / 1.3 / 1.6 | <= 1 % | PASS |
| B5d convergence | successive changes shrink by 0.25 at every level (second order) | decreasing | PASS |
| B5e strip16 + 23C validations with the direct solver | identical to Part A to the printed precision (largest 6.8e-9 in a derived limit-case ratio) | 1e-8 or explained | PASS |
| Full suite on the final tree | exit 0, 85 + 2 invocations, 137 PASS | green | PASS |

## 2. Element: cost, accuracy, structure

### 2.1 Cost (baseline vs after)

| Quantity | Baseline | Phase 23D-A | Factor |
|---|---:|---:|---:|
| `lab_nonlinear_shell_element`, A4 states, per call | 7 155–8 901 us | 9.5–10.4 us (cached reference); 28.6 us self-contained | 750–850x |
| strip16: assembly | 71.97 s (260 assemblies) | 0.049 s (143 assemblies) | 1 470x |
| strip16: tangent solve | 0.658 s (MINRES) | 0.629 s (MINRES) / 0.037 s (LDLT incl. inertia) | 1x / 18x |
| strip16: total | 72.6 s | 0.680 s / 0.100 s | 107x / 726x |
| stack per call | 637 KB | 30.7 KB (+7.3 KB stress recovery); 45 KB worst path | 14x less |

The oracle on the same machine: 7.16–8.90 ms per call, so the production/oracle ratio measured by
`bench_nonlinear_shell_element` is 752–854x (time per call inside the driver: 10.4 us in strip16, 10.1–10.9 us on the plates). The 117 redundant reassemblies of the line search (45 % of 260) are gone:
143 assemblies for 143 Newton iterations, the same path (26 increments, 143 Newton iterations, 0 rejected, 0
line-search rejections, identical energy 9.22878523 and work 9.23812973).

### 2.2 Scaling (plate, protocol A5 of 23D-0: 13.49, one increment, 5 Newton iterations)

| Plate | DOF | Elements | Baseline assembly (9 asm) | s/assembly baseline | Phase 23D-A assembly (5 asm) | us/call | Phase 23D-B total (LDLT) |
|---|---:|---:|---:|---:|---:|---:|---:|
| 8x8 | 486 | 64 | 4.86 s | 0.540 s | 0.0034 s | 10.2 | 0.017 s |
| 12x12 | 1014 | 144 | 11.07 s (23D-0) | 1.230 s | 0.0076 s | 10.2 | 0.041 s |
| 16x16 | 1734 | 256 | 19.53 s | 2.169 s | 0.0135 s | 10.1 | 0.060 s |
| 22x22 | 3174 | 484 | 37.34 s (23D-0) | 4.149 s | 0.0274 s | 10.9 | 0.097 s |
| 28x28 | 5046 | 784 | 60.55 s | 6.728 s | 0.0415 s | 10.2 | 0.199 s |
| 40x40 | 10086 | 1600 | 123.79 s | 13.754 s | 0.0852 s | 10.1 | 0.649 s |

Assembly is linear in the elements (10.1–10.9 us per call from 64 to 1 600 elements, baseline 8.43–8.59 ms). The reuse of
the accepted line-search trial removed 4 of the 9 assemblies of this protocol (5 remain; the direct solver adds the one
zero-load assembly of the definiteness check, 6).

### 2.3 Why this tangent and not another

The three options named in the specification were weighed against the structure of the existing code.

* **Block-structured AD (chosen).** The oracle's cost came from carrying a 24x24 Hessian through every operation in
  binary128. But a deformation coordinate `d_a = e_j . (x_a - c) - ref` depends only on the frame (a function of the two
  mean edge vectors `w = (A, B)`, 6 variables, linear in the 12 translations) and on `s_a = x_a - c` (3 variables); a
  rotation coordinate `phi_a = log(Ec exp(theta_a) R0)` depends only on `w` and `theta_a` (6 + 3 variables). Jets of 3, 6
  and 9 variables with packed Hessians (45 entries instead of 576) reproduce exactly the same mathematics, so the new
  element is the old one with the dependency structure removed rather than a new derivation, and the oracle test is a
  bit-for-bit statement about the same function. The chain to the 24 DOFs is the exact linear map `w = W u_t`,
  `s_a = u_a - mean(u)`, `theta_a = theta_a`; the geometric stiffness `sum_i (Kq)_i H_i` is accumulated in that
  small variable space and projected once. `K` is block diagonal in {dx, dy, phiz} and {dz, phix, phiy} (checked at
  construction), which halves the work of `K J` and `J^T K J`.
* **Hand-derived exp/log derivatives (Battini–Pacoste, Felippa–Haugen).** Faster in principle (a few microseconds) but
  it re-derives a published formulation with its own closed-form second derivatives of the logarithm and the frame;
  every term would need the same oracle validation, and 10 us already leaves 15x margin on the gate. Not worth the risk.
* **Extended precision on an explicit algorithm (double-double jets).** Unnecessary, see 2.4.

### 2.4 Precision: displacement-relative values instead of extended precision

A direct translation to `double` passed the force/tangent gate at the states of the specification but failed the
Phase 23C small-load families: the line search uses the potential energy `U - lambda F.u` and, with `q` computed as
`R^T(x - c) - R0^T(X - c0)`, the rounding of the large coordinates (error `eps |X|`, independent of the
deformation) makes `U` noisy at relative size `eps/|q|`; at loads of 1e-3 the Armijo test could not discriminate and
the Newton step was rejected ("Newton residual backtracking failed" in `strip(8, .001)` and in the 1 % linear-limit
case). This is exactly why Phase 23C used `long double` for the kinematic values.

The fix is not extended precision. The 24 local coordinates are evaluated in **displacement-relative form**:

* `d_aj = (e_j - axes_j) . X_a' + e_j . du_a` with `e - e0` from the exact increments of the edge vectors
  (`dA`, `dB` straight from `u`, normalisation differences written as `dA/|A| - A0 (|A|-|A0|)/(|A||A0|)`,
  `|A|-|A0| = (2 A0.dA + |dA|^2)/(|A|+|A0|)`, same for the normal), plus the smooth constant mismatch `e0 - axes`;
* `phi = f(c) * skew(M - I)` with `M - I = dQ + E1 + dQ E1`, `dQ_ij = (e_i - axes_i) . axes_j`, `E1 = a [theta']x +
  b [theta']x^2` (series for `|theta|^2 < 1`, so `1 - cos` never cancels), and `f(c) = phi/(2 sin phi)` by its power
  series near the identity.

Every term is O(|u|) and the result has relative accuracy ~eps in |u| instead of eps/|u|. The derivatives (jets) do
not need this: they multiply values of order one. With it the FD tangent test returns to the baseline noise
(6.9e-15…6.1e-11) and all Phase 23C validations reproduce the printed numbers. Where the specification's rigid
states (`phi = 1e-8 … 2.5 rad`) have zero deformation, both implementations return the rounding noise of the input state
(oracle 1e-24…1e-16 of a force scale, production ~1e-16 of `|K0| L`): the comparison there is an absolute bound,
see 3.1. Limit: for states with strain below ~1e-9 of the element size the production noise is relative to the input
representation `eps |u|` and is no worse than the input itself.

## 3. Accuracy

### 3.1 Production vs oracle (78 states: rigid rotations 0, 1e-8, 1e-4 (series branch), 0.1, 0.5, 1.5, 2.5 rad; membrane,
bending, shear at strains 1e-2, 1e-3, 1e-6; combined rotation + deformation at 0.1, 0.5, 1.5, 2.5 rad; random; three
geometries 2x1 t=0.02 (E=2e8), 0.625x0.5 t=0.1 (E=1.2e6), 0.4x0.9 t=0.005 in a rotated 3D plane (E=69e9))

| Category | States | Force | Tangent | Energy | Local q | Asymmetry prod / oracle |
|---|---:|---:|---:|---:|---:|---:|
| rigid rotation | 21 | 2.6e-12 | 7.2e-16 | 1.1e-19 | 4.7e-16 | 0 / 4.1e-16 |
| membrane | 9 | 6.8e-13 | 7.6e-16 | 3.6e-11 | 1.3e-16 | 0 / 6.1e-16 |
| bending | 9 | 6.8e-13 | 6.1e-16 | 1.5e-13 | 1.3e-16 | 0 / 4.2e-16 |
| transverse shear | 9 | 6.8e-13 | 6.7e-16 | 2.0e-12 | 1.3e-16 | 0 / 3.3e-16 |
| rotation + deformation | 24 | 3.1e-12 | 7.1e-16 | 6.0e-13 | 4.8e-16 | 0 / 4.0e-16 |
| random | 6 | 2.7e-13 | 7.7e-16 | 1.1e-13 | 1.3e-16 | 0 / 3.8e-16 |

Force: `|df| / max(|f_oracle|, 1e-4 |K0|_F L)`. For states whose force is below that floor (rigid and tiny strains) the
oracle itself holds only the rounding noise of the double input, so the criterion is the absolute bound
`|df| <= 1e-14 |K0|_F L`; the raw (unfloored) relative error over every state that has a real deformation is at most
5.4e-13. Energy is `max_s |dU_s| / max(U, floor)`. 12 rejection cases (non-finite state, rotation outside the
pi chart, inverted corner, severe warping, collapsed chord, relative rotation beyond the logarithm chart, skewed or
1 um warped reference, zero thickness, negative Young, Poisson 0.5, non-finite thickness) and NULL arguments return the
same code and message as the oracle and leave the output untouched. Repeated calls are bitwise identical (every
state), and so are two complete solves (displacements, reactions, residuals, energy; `determinism` mode of
`test_nonlinear_shell_solve`).

### 3.2 Long-double audit (A4)

Policy: production numerics must not depend on the width of `long double` (binary128 on aarch64 Linux, binary64 on
Apple Silicon, x87 80 bit on x86). Inventory of every use in `src`, `include`, `tools`, `tests` before this phase
(29 source lines in 9 files besides `nonlinear_shell.c`, 2 test mentions), purpose, influence, hot path, and outcome:

| Site | Purpose | Affects reported results | Hot path | Outcome |
|---|---|---|---|---|
| `structural/nonlinear_shell.c` (jets, `sinl`, `acosl`, …) | kinematic values of the corotational element | yes (all nonlinear shell results) | **yes** (98.8 % of the 8.6 ms) | removed; displacement-relative double evaluation (2.4); old code = test-only oracle |
| `cad/tessellate.c:9`, `structural/profile.c:8` | 2D orientation predicate (ear clipping, point in triangle) | yes, in near-degenerate polygons | loops of ear clipping | `lab_orient2d`: error-free differences + double-double products, sign exact unless below ~2^-100 of the product |
| `cad/profile.c:8` | cross product for loop area/orientation | yes | no | `lab_cross_difference` (Kahan, <= 1.5 ulp) |
| `mechanics/mass.c:13,22` | Gauss–Legendre boundary-integral accumulator for area/moments | yes (mass properties) | no | `LabSum` (double-double accumulation of double terms) |
| `structural/metrics.c:111` | sum of nodal reactions | yes | no | `LabSum` |
| `structural/cross_fidelity.c:82,83,87,119,120` | torque/force resultants, torsion fraction | yes (cross-fidelity rows) | no | `LabSum` with exact `a*b` products |
| `structural/boundary.c:113,206,231` | transfer-pad area and first moments, mode-region fractions, rigid-fit residual | yes (transfer evidence) | no | `LabSum` / `lab_sum_ratio` |
| `structural/solve.c:196` | thermoelastic strain-energy accumulation and sign test | yes (negative-energy guard) | no | `LabSum` |
| `structural/mode_tracking.c` (14 lines) | weighted inner products, MAC, zone fractions, cluster Gram/cross matrices | yes (identity of buckling modes, certification evidence) | moderate (samples x modes) | `LabSum`; the small `wdot`/division chains in double |
| `tests/oracle_nonlinear_shell.c`, header, bench message | the oracle (intentionally `long double`), one comment, one printed label | test-only | — | kept, documented as test-only |

`src/core/compensated.h` provides `LabSum` (TwoSum / `fma` TwoProduct, ~106 bits), `lab_cross_difference` and
`lab_orient2d`; `tests/test_compensated.c` checks them against 128-bit integer arithmetic (200 000 near-collinear
triples with 22 170 exactly collinear: 0 sign disagreements; difference of products exact on 100 000 cancelling
cases; total cancellation `1e16 + 1 - 1e16` x 1000 exact). The two-suite comparison (baseline vs Part A) matched 2 128
printed numbers: 28 differ beyond 1e-9 and every one is a timing, a count, a finite-difference noise value or a
roundoff-level quantity; no physical result changed (cantilever tips, errors, frequencies, plate and strip values are
identical). `grep -rn "long double" src include tools` now finds only the explanatory comment in `compensated.h`.

## 4. Direct solver (B1–B2)

### 4.1 Design

Skyline (envelope) `LDL^T` without pivoting on the free DOFs. Symbolic phase: reverse Cuthill–McKee of the free-DOF
graph (the existing routine, now exported as `lab_sparse_reorder`), envelope per row, exact memory and flop
estimate before any numeric storage, refusal with `estimate.refused` against a configurable budget. Numeric phase: row
by row, inner products over contiguous envelope segments with four partial sums (fixed association order, so
deterministic), pivot rule `|d_i| <= 1e-12 * (largest entry of row i)` is quasi-null, element growth
`max(|g_ij|, |d_i|)/row scale` above 1e3 marks the inertia unreliable (`GROWTH`), a quasi-null or non-finite pivot
stops the factorization with the original DOF index, value and scale. Multi-RHS solve and a refinement helper
(double-double residual). Sylvester's law gives `n_neg`, `n_pos`, `n_quasi_null`, `log|det|` and its sign.

### 4.2 Validation (`tests/test_ldlt.c`)

| Case | n | LDLT (neg/pos) | Dense Jacobi | log\|det\| error | residual raw / refined |
|---|---:|---|---|---:|---|
| random SPD, 10 % fixed | 60/230/400 | 0/54, 0/209, 0/363 | same | 3.9e-15 / 1.9e-14 | 2.8e-16…4.9e-16 |
| 13x13 Laplacian − 0.37 I (3 negative) | 169 | 3/166 | 3/166 | 3.2e-14 | 2.3e-14 / 8.9e-16 |
| − 1.19 I (17) | 169 | 17/152 | same | 6.6e-14 | **1.4e-12** / 3.8e-14 |
| − 2.43 I (37) | 169 | 37/132 | same | 9.0e-14 | 3.8e-14 / 1.5e-15 |
| − 3.77 I (76) | 169 | 76/93 | same | 7.6e-13 | 3.3e-13 / 5.3e-16 |
| − 5.11 I (120) | 169 | 120/49 | same | 1.2e-13 | 2.3e-13 / 2.0e-15 |
| − 7.31 I (161) | 169 | 161/8 | same | 3.7e-14 | 6.0e-14 / 9.1e-16 |
| 20x20 Laplacian − 3.3 I (141, analytic) | 400 | 141/259 | analytic | — | 1.9e-13 / 4.9e-16 |
| strip tangent **S1** (0.971 Pcr): lambda_min 6.714e-4, cond 6.7e8 | 288 free | 0/288 | 0/288 | 1.4e-11 | 1.8e-9 / 9.6e-10, error vs LU 1.2e-11 |
| strip tangent **S2** (1.62 Pcr): lambda_min −1.512e-2 | 288 free | 1/287 | 1/287 | 4.1e-13 | 2.3e-11 / 1.6e-11, error vs LU 6.4e-11 |

The residual of the unrefined solve of an indefinite matrix without row exchanges is up to 1.4e-12 (one case just above
the 1e-12 of the specification); two refinement steps (a sparse product and a triangular solve, used by the driver)
bring every well-conditioned case to <= 3.8e-14. On the near-singular S1 and on S2 the residual and the error are the
reported conditioning limits. Singular matrices: the Neumann Laplacian stops at a quasi-null pivot (value −2.2e-15,
scale 2), a zero diagonal entry at its DOF (17), a non-finite entry as `NONFINITE`, and `lab_ldlt_solve` refuses to
use such a factor. A tiny leading pivot of an indefinite matrix (`[[1e-8,1],[1,1e-8]]`) reports `GROWTH` 1e8 with the
correct counts flagged unreliable. Multi-RHS equals repeated single solves bitwise, repeated factorizations and a
re-factorization with scaled values (log det shift 145.560907918 = n log 2) are consistent, the budget refusal returns the
estimate with `refused = true`.

### 4.3 Performance (`tests/bench_ldlt.c`; zero-state tangent, root fixed; time includes no assembly)

| Case | Nodes | Elements (DOF) | Envelope height | Envelope entries | Envelope MiB | Symbolic s | Numeric s | Solve s | G mult-add/s | RSS MB | Inertia (neg/pos) | Residual |
|---|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|---|---:|
| plate 8x8 | 81 | 64 (486) | 101 | 25056 | 0.2 | 0.000 | 0.000 | 0.000 | 1.91 | 3 | 0/432 | 2.6e-12 |
| plate 16x16 | 289 | 256 (1734) | 197 | 197256 | 1.5 | 0.001 | 0.004 | 0.000 | 3.48 | 6 | 0/1632 | 6.2e-12 |
| plate 28x28 | 841 | 784 (5046) | 341 | 1053876 | 8.1 | 0.001 | 0.020 | 0.000 | 6.41 | 15 | 0/4872 | 1.4e-11 |
| plate 40x40 | 1681 | 1600 (10086) | 485 | 3070848 | 23.5 | 0.003 | 0.082 | 0.002 | 6.70 | 34 | 0/9840 | 9.5e-12 |
| strip 16 | 51 | 32 (306) | 35 | 6696 | 0.1 | 0.000 | 0.000 | 0.000 | 1.88 | 3 | 0/288 | 1.7e-11 |
| Box 10 mm | 416 | 400 (2496) | 185 | 266892 | 2.1 | 0.001 | 0.003 | 0.000 | 5.55 | 7 | 0/2400 | 8.3e-13 |
| Box 5 mm | 1530 | 1500 (9180) | 353 | 1833408 | 14.1 | 0.002 | 0.031 | 0.001 | 6.44 | 24 | 0/9000 | 1.9e-12 |
| Box 2.5 mm | 6060 | 6000 (36360) | 713 | 14465988 | 110.6 | 0.013 | 0.461 | 0.011 | 6.77 | 143 | 0/36000 | 3.1e-12 |
| Box 1.25 mm | 23718 | 23600 (142308) | 1409 | 110965116 | 847.7 | 0.081 | 7.135 | 0.092 | 6.54 | 974 | 0/141600 | 2.6e-12 |
| I-beam 5 mm | 1275 | 1200 (7650) | 371 | 1281486 | 9.8 | 0.002 | 0.020 | 0.001 | 6.31 | 19 | 0/7500 | 4.5e-12 |
| I-beam 2.5 mm | 4949 | 4800 (29694) | 731 | 9939084 | 76.1 | 0.010 | 0.286 | 0.007 | 6.68 | 102 | 0/29400 | 1.2e-11 |
| I-beam 1.25 mm | 19296 | 19000 (115776) | 1433 | 76511016 | 584.6 | 0.058 | 4.388 | 0.066 | 6.63 | 685 | 0/115200 | 2.1e-11 |
| Channel 2 mm | 620 | 570 (3720) | 239 | 510732 | 3.9 | 0.001 | 0.007 | 0.000 | 6.01 | 10 | 0/3600 | 4.5e-12 |
| Channel 1 mm | 2257 | 2160 (13542) | 443 | 3510216 | 26.9 | 0.004 | 0.078 | 0.002 | 6.61 | 40 | 0/13320 | 2.7e-12 |
| Channel 0.5 mm | 8833 | 8640 (52998) | 875 | 27473940 | 210.0 | 0.023 | 1.200 | 0.022 | 6.67 | 256 | 0/52560 | 1.4e-11 |

The numeric phase runs at about 6.5 G multiply-adds/s per core; the inertia column shows the free DOFs, all positive in the
zero state. The Box at 2.5 mm is the finest static shell level (`REF`) of the AutoDesign ladder; the 1.25 mm levels are the
finest buckling levels (I-beam 4.4 s / 585 MiB, Channel at 0.5 mm 1.2 s / 210 MiB). The finest ladder levels fit comfortably: the 1.25 mm
buckling level of the 139 g Box (142 308 DOF, envelope height 1 409) needs 7.1 s and 848 MiB (RSS 974 MB), and
`solver = auto` with the default 1 GiB budget would take it; a larger model falls back to MINRES with the reason in
`solver_note`.

## 5. Driver integration (B3)

* `structural.nonlinear`: `solver`, `stability_policy`, `critical_tolerance`, `direct_memory_mb` (zero = default),
  `LAB 14`. `auto` = direct when the estimate fits; `direct` = error when it does not; `iterative` = MINRES+IC(0).
  Shells only: a solid study with `solver = direct` is rejected at validation; solids keep MINRES+IC(0).
* Symbolic phase once per run, numeric every iteration; the pristine tangent is factored (fixed rows are not part of
  the system, no identity rows), the correction is refined twice; a quasi-null or non-finite pivot inside Newton is a
  recoverable failure of the increment (cutback).
* The stale "GMRES" messages in `solve.c` and `reduced_solve.c` now name the solver actually used.
* Zero-load check before the path: negative or quasi-null pivots, or a relative asymmetry of the tangent above 1e-9,
  stop the run with `LAB_FEM_SINGULAR` ("mechanism or badly constrained").

## 6. Stability of equilibria (B4–B5)

For every accepted increment of a shell run with the direct solver the converged tangent is factored again for its
inertia and the increment stores `negative`, `quasi_null`, `minimum_scaled_pivot` and `stability`. An inertia change
between two accepted states of a segment with varying load factor triggers the bracket search **before** anything is
committed (the state beyond the change never enters the history); the search bisects the load factor, restarts every
probe from the last accepted state, commits stable same-inertia probes as ordinary increments and stops at the relative
width `critical_tolerance` (default 1e-3). The result of `stop_at_critical` is the last stable equilibrium
(displacements, reactions, forces, energies are those of the load factor `load_lo`, re-assembled after the search),
`complete = false`, `termination = critical_point` and a distinct status message; the call itself returns `LAB_OK` with a
result, so the bracket stays inspectable through the API (a new error code would drop the result).

### 6.1 Strip tables (L=10, b=1, t=0.1, E=1.2e6, nu=0; 16 divisions = 32 elements, 306 DOF; reference load 4)

| Case | Setting | Outcome | Increments | Inertia |
|---|---|---|---|---|
| S1: P = 2.4 (0.971 Pcr), Fz = 1e-3 | auto/stop | complete | 10 accepted, 0 rejected | all STABLE, n_neg 0 |
| S2: perfect, target 4.0 (1.619 Pcr) | stop_at_critical | **critical point**, `complete = false` | 10 accepted, bracket probes 8, 0 unconverged | n_neg 0 → 1 |
| S2 | continue_flagged | complete, path not stable | 14 accepted (4 beyond the bracket) | 4 UNSTABLE with n_neg = 1 |
| S3: Fz = 1e-3, target 4.0 | auto/stop | complete | 82 accepted, 5 rejected | all STABLE, n_neg 0 up to 1.619 Pcr |

S2 bracket: load factor [0.617578125, 0.61796875] (relative width 6.3e-4, tolerance 1e-3 met), i.e. P in
[2.470312, 2.471875] against the linear buckling load 2.471197 (Euler 2.467401). The linear value is **inside** the
bracket (midpoint −0.0042 %). The expected shift of the nonlinear critical load below the linear one (pre-critical
axial strain `P/EA = 2.1e-5`, i.e. 0.002 %) is smaller than the half-width of the bracket (0.03 %), so it cannot be
resolved at this tolerance. Final fields of the stopped path are those of `load_lo`: applied axial force −2.4703125
(expected −2.4703125), tip shortening 2.05859375e-4 (= P L / EA exactly to 1e-4), equilibrium 1.4e-14. Smallest scaled
pivot along S3: 4.9e-3 at load factor 0.636 (1.03 lambda_cr), 7.0e-4 at the end of the path (the tangent never becomes singular on the stable
branch).

Where MINRES stopped at 0.990–0.994 lambda_cr (S3 of 23D-0) the direct solver continues through lambda_cr and to the
end of the path. The stable post-buckling path of the cantilever elastica has no inertia change, as expected.

An important caveat found while testing: with an **exactly symmetric** perfect structure Newton stays on the unstable
trivial branch and the change is detected; with an accidental lateral force (1.5 N against an 8.55 N axial load in the first version of the
API test, left over from the example fixture) or a small imperfection and large steps the path can instead jump to the stable
post-buckling branch with n_neg = 0 — both are legitimate equilibria, and the first is never reported as stable. In the
elastica study with Fz = 1e-4 and load steps of 0.05 the 16-element mesh landed on the unstable fundamental branch past
the knee and the driver stopped at the critical point ("increments 12 … incomplete"); with steps of 0.01 every case
follows the stable path. Tracking an imperfect path through its knee in load control needs steps small compared with the
knee width; this is not hidden by the driver.

### 6.2 Exact elastica (B5d)

`tests/test_elastica.c` computes the exact solution internally: `P/Pcr_E = (2K(p)/pi)^2`, `p = sin(alpha/2)`, tip
deflection `w/L = 2p/K(p)`, shortening `u/L = 2(1 − E(p)/K(p))`, with complete K, E by the arithmetic–geometric mean
and incomplete F, E(phi, p) by Carlson's R_F and R_D (tests against tabulated values, the Legendre relation at 1.3e-15
and Gauss quadrature). The strip carries a dead axial force and a lateral tip force as imperfection. Loads are
P/Pcr_Euler = 1.1, 1.3, 1.6 (also 1.0983, 1.2980, 1.5975 of the discrete linear Pcr 2.47120; Pcr_Euler 2.46740).

| Fz | P/Pcr_E | Elements | alpha rad | alpha error | w/L error | u/L error | Exact alpha rad (deg) |
|---:|---:|---:|---:|---:|---:|---:|---|
| 0.001 | 1.10 | 16 | 0.860455 | -0.463 % | -0.445 % | -1.100 % | 0.864459 (49.530) |
| 0.001 | 1.10 | 32 | 0.865038 | +0.067 % | +0.047 % | +0.092 % | 0.864459 (49.530) |
| 0.001 | 1.10 | 64 | 0.866176 | +0.199 % | +0.168 % | +0.390 % | 0.864459 (49.530) |
| 0.001 | 1.30 | 16 | 1.406222 | -0.142 % | -0.101 % | -0.469 % | 1.408227 (80.685) |
| 0.001 | 1.30 | 32 | 1.408029 | -0.014 % | -0.011 % | -0.068 % | 1.408227 (80.685) |
| 0.001 | 1.30 | 64 | 1.408478 | +0.018 % | +0.012 % | +0.032 % | 1.408227 (80.685) |
| 0.001 | 1.60 | 16 | 1.839398 | -0.035 % | +0.017 % | -0.268 % | 1.840045 (105.427) |
| 0.001 | 1.60 | 32 | 1.839903 | -0.008 % | +0.006 % | -0.056 % | 1.840045 (105.427) |
| 0.001 | 1.60 | 64 | 1.840029 | -0.001 % | +0.003 % | -0.003 % | 1.840045 (105.427) |
| 0.0001 | 1.10 | 16 | 0.858622 | -0.675 % | -0.626 % | -1.508 % | 0.864459 (49.530) |
| 0.0001 | 1.10 | 32 | 0.863235 | -0.142 % | -0.131 % | -0.312 % | 0.864459 (49.530) |
| 0.0001 | 1.10 | 64 | 0.864381 | -0.009 % | -0.009 % | -0.013 % | 0.864459 (49.530) |
| 0.0001 | 1.30 | 16 | 1.405887 | -0.166 % | -0.116 % | -0.514 % | 1.408227 (80.685) |
| 0.0001 | 1.30 | 32 | 1.407697 | -0.038 % | -0.025 % | -0.113 % | 1.408227 (80.685) |
| 0.0001 | 1.30 | 64 | 1.408148 | -0.006 % | -0.003 % | -0.013 % | 1.408227 (80.685) |
| 0.0001 | 1.60 | 16 | 1.839374 | -0.036 % | +0.016 % | -0.272 % | 1.840045 (105.427) |
| 0.0001 | 1.60 | 32 | 1.839880 | -0.009 % | +0.005 % | -0.060 % | 1.840045 (105.427) |
| 0.0001 | 1.60 | 64 | 1.840006 | -0.002 % | +0.002 % | -0.007 % | 1.840045 (105.427) |

The tip-rotation error on the finest (64 element) mesh is at most 0.2 %, the successive changes of the rotation from 16
to 32 to 64 elements shrink by exactly 0.25 (second-order convergence), and the errors with Fz = 1e-4 decrease
monotonically to 0.009 %. With Fz = 1e-3 the error at P/Pcr_E = 1.1 stops at +0.2 % because that imperfection raises the
converged rotation by 0.208 % (the difference of the two imperfection levels at the finest mesh); at 1.3 the effect is
0.023 % and at 1.6 it is 0.001 %. The comparison is therefore not governed by the imperfection beyond that
explained amount. Tip deflection and shortening agree to 0.17 % and 0.39 % at worst on the finest mesh.

## 7. API, storage, evidence, UI

* `structural.result.nonlinear.stability` (solver used/requested, `inertia_available`, `stability_verified`,
  `stable_path`, `summary`, policy, termination, counters, direct-factor size, `solver_note`, `critical_point` with the
  bracket, the negative eigenvalues of both sides, probes and tolerance flags, and the explicit statement that the
  nature of the point is not classified). `structural.curve` per increment: `negative_eigenvalues`, `quasi_null_pivots`,
  `stability`, `minimum_scaled_pivot`. `structural.solve`: `complete` and `termination` come from the result (they were
  a constant `true`). `LABNL003`, `LABVER06`, `LAB 14` (forward-only, no readers). Python agent tests
  `tests/test_nonlinear_shell_agent.py` and `tests/test_nonlinear_stability_agent.py` (slender perfect strip through the
  Euler load: critical point with a bracket around Euler 6.5797 N — [6.5890, 6.5923] N, +0.17 % —, stored partial result
  `LABNL003`, flagged continuation, unverified iterative path).
* `NumericalEvidence` (`LabVerificationLevel`/`LabNumericalEvidence`): `stability`, `negative_eigenvalues`,
  `termination`, `critical_lower/upper`, `stability_status`, level counters; warnings 4096 (unstable equilibrium) and
  8192 (stability unknown); an unstable level caps confidence at POOR and blocks `lab_evidence_verified`, unknown caps it
  at FAIR; solids and linear studies are not applicable (`tests/test_verification.c`).
* Structural result panel: solver label (LDLT/MINRES/PCG) and a stability line under the increment plot.

## 8. Deviations from the specification and why

1. **Opus consulted once** (Part B: pivot/inertia logic, bracketing, termination representation); not for the element
   tangent: the oracle gate verifies its exactness mechanically (3e-12 / 9e-16). The advice followed: pivot scale by
   row norm, growth control, decide before committing, Newton failure never counted as the unstable side, `LAB_OK` with
   `termination`, bisection only in load-controlled segments, recoverable quasi-null pivots, symmetry check. Not
   followed: `branch_jump_suspected` heuristics (recorded scaled pivot and log determinant are enough for now; documented
   as a limitation).
2. **Haiku not used**: the audit grep and the format/version edits were one-line searches and sed replacements that
   needed no delegation.
3. The rigid-rotation states of the specification have zero deformation; the force criterion for states below a floor
   is an absolute bound (3.1), declared rather than silently normalised.
4. The **FD tangent errors** of the 23C test changed (6.9e-15…6.1e-11 against 7.0e-15…4.3e-11): the FD reference
   itself is limited by the force noise; the exact tangent agrees with the oracle to 1e-15.
5. "Values coincide within 1e-8": primary values (displacements, energies, errors, counts) coincide to the printed
   precision; derived differences of near-equal quantities (`nonlinear/linear − 1` of the linear-limit families,
   normalised work error) change at the 1e-15 absolute level of the underlying displacement, which is 4e-7 relative to a
   3.3e-8 ratio. Roundoff-level quantities (objectivity local deformation 1e-16, drilling energy 1e-26, reaction noise
   1e-9) are bounded by their test thresholds, not by 1e-8 equality.
6. B2 residual: the raw solve of one indefinite case misses 1e-12 by 41 %; the refined solve used by the driver meets it.
7. B2 performance is evaluated on the finest of all levels, the 1.25 mm buckling level of the Box (the 2.5 mm "REF"
   static level needs 0.46 s and 111 MiB); both pass.
8. Project format bumped to **LAB 14** (the specification asked for the current version to be read from the source:
   it was 13, not 12 as some docs said), `LABNL003`, `LABVER06`; the two checked-in manifests were rewritten.
9. The critical-point stop returns `LAB_OK` with `termination = critical_point` instead of a new error code, so that
   the partial stable result and the bracket remain available through every existing caller; any consumer must check
   `complete`/`termination` (the verification, acceptance and store gates already do).
10. The stability classification is limited to shell studies (the driver is shared with solids, J2 and contact, where a
    zero-load definiteness check could reject models held only by penalty contact).
11. Subtle product behaviour: the `Newton residual backtracking failed` message of a failed shell run is followed, with
    the direct solver, by a sentence stating that inertia monitoring does not classify limit points of load control.

## 9. Regression

| Check | Result |
|---|---|
| Baseline suite, untouched archive of `af3d4ad` (`make test`) | exit 0, 79 test invocations, 128 PASS lines, 17.6 min |
| Suite after Part A | exit 0, 82 invocations, 131 PASS lines |
| **Final suite on the committed tree** (`make test`) | **exit 0, 85 test invocations + 2 Python agent tests, 137 PASS lines, 14.7 min**; every PASS line of the baseline is still present |
| New in the suite | `test_compensated`, `test_nonlinear_shell_accuracy`, `test_nonlinear_shell_solve determinism`, `test_ldlt`, `test_nonlinear_stability`, `test_elastica`, `test_nonlinear_stability_agent.py`; extended `test_nonlinear_shell_agent.py`, `test_verification`, `test_nonlinear_shell_solve` |
| ASan + UBSan (gcc 13, -O1, no suppressions, `detect_stack_use_after_return=1`, `halt_on_error=1`) | no finding on `test_ldlt`, `test_compensated`, `test_nonlinear_shell`, `test_nonlinear_shell_accuracy`, `test_nonlinear_stability`, `test_nonlinear_shell_solve` (strip16, limit, plate, benchmark, determinism), `test_nonlinear_shell_failures` (OOM injection), `test_nonlinear_failures` (solid, 127 allocation faults), `test_verification`, and both Python API tests against a sanitized `labctl` (`tmp/phase23d/partB/sanitizers/`) |
| CUDA build (`make CUDA=1`), `test-cuda`, `test-compute-failures`, `test_compute_agent.py --cuda` | PASS (CPU/CUDA allocation rollback, provenance corruption, discovery and selection) |
| CUDA structural smoke | `test_reduced_compute --check`: static, modal, buckling, solid-beam and shell, CPU/CUDA FP64 parity PASS; shell static/modal/buckling solves on CUDA at h = 8 mm run; `test_boundary_submodel` PASS on the CUDA build; an explicit CUDA request for a nonlinear shell is rejected with the updated message ("... skyline LDLT (or MINRES+IC(0)); the CUDA SPD solver is not applicable") |
| Native UI acceptance (`tools/run_acceptance.py build/release/lab --structural-acceptance`) | 96 checks PASS, including the nonlinear shell result and incremental plot with the new stability line |

After the final suite two blocks were added to `test_nonlinear_stability` (store/load roundtrip of a path that stopped at a
critical point, and the memory-budget behaviour: `auto` falls back to MINRES with the reason in `solver_note` and every
increment `UNKNOWN`, an explicit `direct` request fails with the envelope estimate). Only test code changed; the file was
rebuilt and run on its own (release and ASan+UBSan), not as part of the 14.7 min suite run.

A first run of the suite after the settings change stopped at `test_nonlinear_failures`: `examples/nonlinear-bar.labscript`
still wrote the console record of `structural.nonlinear` with the old eleven fields. The script was updated to the new
sixteen-field record (the new fields default to zero) and the whole suite was rerun from the start, since `make test` is fail-fast.

Timings of the small plates with the direct solver include one-off cold-cache effects of the first assemblies (the 8x8
and 12x12 element timings in the harness read 24 and 22 us/call against 10.1 us from 22x22 on).

