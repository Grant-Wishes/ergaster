# Standard benchmarks

These benchmarks compare Ergaster’s results with reference values from NAFEMS and published papers. This page records the cases run so far, how they are built,
and what the results say. Each case has its own script in `tools/validation/`, which rebuilds the project through the
Engineering API and reruns it.

| Case | Script | Result |
|---|---|---|
| NAFEMS LE1, elliptic membrane | `nafems_le.py --case=LE1` | +0.21 % (graded, 48k DOFs) |
| NAFEMS LE10, thick plate under pressure | `nafems_le.py --case=LE10` | 0.76 % and 2.25 % (two graded meshes) |
| NAFEMS T4, 2D heat transfer with convection | `nafems_t4.py` | +0.0052 K |
| NAFEMS FV32, tapered membrane, six frequencies | `nafems_fv32.py` | all within 0.04 % (150k DOFs) |
| Lamé thick cylinder | `lame_cylinder.py` | bore hoop stress +0.68 %, mid-wall −0.28 % |
| Kirsch plate with a hole | `kirsch_hole.py` | K_t −0.42 % |
| Lid-driven cavity, Re 400 and 1000 (Ghia et al.) | `ghia_cavity.py` | 128²: centreline rms 0.0016 / 0.0040, vortex strength −0.37 % / −0.34 % |

The cases run on a 16 GB Mac M4 unless stated; every solve takes seconds except the cavity, which steps in time.

## NAFEMS LE1 and LE10

`python3 tools/validation/nafems_le.py [build/release/labctl] [--quick] [--case=LE1|LE10]`.

### The cases

Both use a quarter of an elliptic annulus. The inner ellipse is (x/2)² + y² = 1 and the outer one is (x/3.25)² + (y/2.75)² = 1,
in metres. The material is E = 210 GPa and ν = 0.3.

| Case | Model | Loads and supports | Target |
|---|---|---|---|
| **LE1**, elliptic membrane | plate 0.1 m thick, plane stress | uniform **outward** pressure 10 MPa on the outer edge; ux = 0 on x = 0, uy = 0 on y = 0 | σyy at D = (2, 0) = **92.7 MPa** |
| **LE10**, thick plate under pressure | plate 0.6 m thick (z from 0 to 0.6) | 1 MPa on the top face (z = 0.6), towards −z; ux = 0 on x = 0, uy = 0 on y = 0; outer elliptic face fixed in x and y; uz = 0 on its mid-thickness line (z = 0.3) | σyy at D = (2, 0, 0.6) = **−5.38 MPa** |

**Sources for the targets.** The NAFEMS report "The Standard NAFEMS Benchmarks" (TNSB, Rev. 3, 1990) and G.A.O. Davies,
R.T. Fenner and R.W. Lewis, "Background to Benchmarks", NAFEMS 1993. Neither is freely available. They are restated by:
- the Abaqus Benchmarks Manual (LE1, LE10);
- Altair OptiStruct verification problems OS-V 0010 and OS-V 0060;
- Ansys VMFEBSTA-LE1;
- COMSOL's "Thick Plate Stress Analysis".

### How they are built

The sketch has no ellipse (lines, rectangles, circles, arcs and polygons; a polygon takes at most 32 points). Each quarter
ellipse is therefore a chain of straight lines at equal steps of the parametric angle, and the boundary is faceted. The first
inner segment next to D is 1 m × (π/2)/n long: 49 mm with 32 inner segments.

**Supports and loads**
- The symmetry supports are world planes (selector 1).
- The outward pressure of LE1 is one record per outer segment: selector 0, the side face of that line in the extrusion, with
  negative inward pressure.
- The outer face of LE10 is fixed the same way, one support per segment.
- Its mid-thickness line is fixed in z at the segment end points: selector 3, one point each. This is a singular support;
  COMSOL notes the same and that it leaves the stress at D unaffected.

**Elements.** T10, swept from the triangulated profile (uniform red refinement to the target size, see `FEM_MESHING.md`).
The solves use the direct Cholesky.

**Reading σyy at D.** It is the membrane tensor of a 0.1 mm stress classification line that starts at D (`structural.stress.scl`)
and is rotated to the y axis. The T10 stress is affine inside an element, so this is the raw stress at D to within its gradient
times 0.05 mm. It is never smoothed or extrapolated.

### Results (3 Dec 2026, Mac M4)

| Case | Element size | Segments outer/inner | DOFs | σyy at D | Target | Difference |
|---|---|---|---|---|---|---|
| LE1 | 0.20 m | 24 / 32 | 266,409 | 96.61 MPa | 92.7 | +4.2 % |
| LE1 | 0.15 m | 32 / 48 | 380,457 | **95.00 MPa** | 92.7 | **+2.5 %** |
| LE10 | 0.30 m | 24 / 32 | 114,495 | −6.21 MPa | −5.38 | 15.4 % |
| LE10 | 0.25 m | 32 / 48 | 294,219 | **−5.881 MPa** | −5.38 | **9.31 %** |

**Graded mesh at D.** These runs use a refinement sphere centred on D (the `local_*` study fields) on the coarse base size.
Since 3 Dec 2026 an extrusion is graded in the sweep itself:
- the profile becomes constrained Delaunay and is refined by Ruppert's algorithm to a size field and a shape bound;
- the slices follow the same field, never closer than a quarter of the study size.

| Case | Base size | Sphere radius / size | Segments outer/inner | DOFs | σyy at D | Target | Difference | Smallest quality |
|---|---|---|---|---|---|---|---|---|
| LE1 | 0.20 m | 0.30 m / 0.05 m | 24 / 96 | 34,755 | 93.00 MPa | 92.7 | +0.33 % | 0.22 |
| LE1 | 0.20 m | 0.30 m / 0.03 m | 24 / 96 | 48,390 | **92.90 MPa** | 92.7 | **+0.21 %** | 0.20 |
| LE10 | 0.30 m | 0.40 m / 0.10 m | 24 / 96 | 56,880 | **−5.42 MPa** | −5.38 | **0.76 %** | 0.14 |
| LE10 | 0.30 m | 0.30 m / 0.06 m | 24 / 96 | 77,622 | −5.50 MPa | −5.38 | 2.3 % | 0.02 |

Every graded solve takes one or two seconds. For LE10 the commercial fine meshes give −5.64 MPa (Abaqus C3D20) and −5.72 MPa
(COMSOL), and both graded rows lie outside that interval. Both local size and sphere radius change.
The smaller error at 56,880 DOFs cannot establish convergence.

**The path to this mesher.** The same sphere first bisected the finished tetrahedra: LE1 +1.2 % with 608,025 DOFs, LE10 2.8 % with
480,786 DOFs, and slivers of quality 0.003. A longest-edge bisection of the profile came next: LE1 +0.01 % with 358,620 DOFs, LE10
1.6 % with 565,488. Its triangles inherited the fans of the ear-clipped base: 64 % of the LE1 profile triangles were below a
normalized quality of 0.3, and half the tetrahedra were below a scaled Jacobian of 0.02. Delaunay refinement now reaches the same
accuracy with about seven times fewer DOFs, and no tetrahedron is below 0.02 in the first three rows. In the fourth, the slice of
the mid-thickness point supports (z = 0.3) falls close to a graded slice; the thin layer between them holds the low-quality
elements.

**Against the uniform meshes.** They needed 380,457 DOFs for +2.5 % (LE1) and 294,219 DOFs for 9.31 % (LE10).

Every solve reached a true relative residual below 1e-10. The smallest tetrahedron quality was 0.07–0.10, above the 0.05
warning level. Each solve took one or two seconds.

**Commercial codes with second-order elements, from the manuals above:**
- **LE1:** OptiStruct Tetra10 95.96 MPa (coarse) and 95.28 MPa (fine); Hex20 87.46 and 91.01; Abaqus CPS8 92.81 (fine).
- **LE10:** OptiStruct Tetra10 5.74 and 5.03 MPa; COMSOL −5.72 MPa (coarse); Abaqus C3D20 −5.64 MPa (fine).

**What the numbers say**
- Both cases converge towards their targets as the mesh is refined.
- LE1 at 0.15 m is already within the band of the commercial quadratic tetrahedra.
- LE10 depends on mesh grading and stress recovery. See both graded runs above.

**Not run on this machine.** The next levels exceed the default solve budget of a 16 GB machine, which is half of its free
memory. LE1 at 0.11 m needs 2.1 M DOFs (9.5 GiB estimated) because the sweep then adds a second layer. LE10 at 0.2 m needs
6.4 GiB. Ergaster refused both before allocating anything (`MEMORY_BUDGET_EXCEEDED`). They belong to the next x86/CUDA
session, with `LAB_SOLVE_MEMORY_MB` set for that host.

### Limits found by these cases

- **Profile mesh bound.** Until 3 Dec 2026 the 2D profile mesh stopped at 30,000 triangles, 50,000 edges and 50,000 points
  (`src/structural/profile.c`, since 13 Oct). That stopped LE1 at 0.2 m elements. The bounds are now 400,000 triangles before a
  refinement level and 1 M points. Whether a mesh may be solved is still decided by the study's memory estimate, before the
  matrix exists.
- **Uniform refinement.** The sweep mesher refines the whole profile uniformly. It cannot grade the mesh towards D, so most
  degrees of freedom go to regions where the stress is smooth. A graded mesh would reach the same accuracy with far fewer DOFs.
- **Local refinement.** A refinement sphere bisected the finished tetrahedra: at most 4096 edge splits (since Phase 10), and
  the result had slivers (quality 0.003 at the LE10 point).
  - Since 3 Dec 2026, native extrusions are graded in the sweep instead. Revolutions and thin-wall sweeps still use the
    bisection, now with a budget of 65,536 splits.
  - Point supports (selector 3) now get a slice at their axial position, as plane and box supports already did, so a graded
    sweep keeps a node under them.
- **Sketch solver bound.** A sketch holds at most 128 elements (`MAX_ELEMENTS`, `src/cad/solver.c`; the dense constraint solver).
  The chain of lines is therefore at most 24 outer + 96 inner segments plus the two straight edges (122 elements).
  - Above that the solver reports "sketch exceeds 128-element solver bound", but the Engineering API only surfaces "input feature
    has no valid evaluated geometry". The reason should reach the caller.
  - The bound is left as is: the dense solver's cost grows with it.
- **No ellipse in the sketch.** The faceted boundary is a geometric approximation, small next to the element size at these
  levels.

## NAFEMS T4: two-dimensional heat transfer with convection

`tools/validation/nafems_t4.py`, using the spatial thermal FEM on T10 solids.

**Set-up.** Conductivity 52 W/(m K); convection 750 W/(m² K) to 0 °C; a plate 0.6 m (x) × 1.0 m (y).
- y = 0 is held at 100 °C.
- x = 0 is insulated.
- x = 0.6 and y = 1.0 convect.
- Target: T at E = (0.6, 0.2) = **18.25 °C** for comparison throughout this repository. Some descriptions round it to 18.3 °C.

**Sources.** The Abaqus Benchmarks Manual (T4) and Altair OptiStruct OS-V 0120 confirm the constants and the target. The plate
dimensions and the position of E come from secondary descriptions; the result below is itself evidence that they match.

**Model.**
- The plate is a thin extrusion (0.02 m) with insulated faces, so the field is two-dimensional.
- The profile is a chain of lines with a vertex at E, so a node sits exactly there.
- The temperature is the nodal value, never interpolated.

| Element size | Nodes | T at E | Target | Difference |
|---|---|---|---|---|
| 0.10 m | 4,851 | 18.262 °C | 18.25 °C | +0.012 K |
| 0.05 m | 18,915 | **18.2552 °C** | 18.25 °C | **+0.0052 K** |
| 0.025 m | 74,691 | 18.2540 °C | 18.25 °C | +0.0040 K |

The last level is omitted with `--quick`. Abaqus reports 18.91 °C (+3.3 %) for its fine CPS4RT mesh on the same case.

## Lamé thick cylinder (exact solution)

`tools/validation/lame_cylinder.py`.

**Set-up.** Internal pressure p = 100 MPa on a wall with a = 0.1 m and b = 0.2 m, in plane strain; E = 210 GPa, ν = 0.3. The
model is a quarter wall with symmetry planes and uz = 0 on both end faces. The inner arc is a sketch arc.

**Exact solution.**
- σθ = p a²/(b²−a²)(1 + b²/r²)
- σr = p a²/(b²−a²)(1 − b²/r²)
- σz = 2ν p a²/(b²−a²)
- The stresses are read on the x axis at mid-length, with the same 0.1 mm stress classification line as LE1.

**Errors.** They are relative to the exact value. For σr the error is relative to p, because σr vanishes at the outer
surface.

| Element size | DOFs | r | σθ | σr | σz |
|---|---|---|---|---|---|
| 0.02 m | 29,529 | a (inner) | 169.46 MPa (+1.7 %) | −98.56 (1.4 %) | 21.27 (+6.3 %) |
| 0.02 m | 29,529 | (a+b)/2 | 91.62 (−1.1 %) | −25.57 (0.4 %) | 19.81 (−0.9 %) |
| 0.02 m | 29,529 | b (outer) | 62.15 (−6.8 %) | −0.71 (0.7 %) | 18.43 (−7.8 %) |
| 0.01 m | 380,655 | a (inner) | **167.80 (+0.68 %)** | −100.22 (0.22 %) | 20.26 (+1.3 %) |
| 0.01 m | 380,655 | (a+b)/2 | **92.33 (−0.28 %)** | −25.83 (0.10 %) | 19.95 (−0.24 %) |
| 0.01 m | 380,655 | b (outer) | 64.54 (−3.2 %) | −0.45 (0.45 %) | 19.22 (−3.9 %) |

The exact values are 166.67 / 92.59 / 66.67 MPa for σθ, −100 / −25.93 / 0 MPa for σr and 20 MPa for σz.

**What the results say.** Every component converges.
- The surface stresses, which are raw stresses at the corner where the symmetry plane meets the free arc, converge more slowly
  than the mid-wall ones (first order at the outer corner).
- The next level, 0.005 m, would be about 3 M DOFs, beyond a 16 GB host.
- A graded sweep at the corner is the economical refinement.

## Kirsch: plate with a circular hole under tension

`tools/validation/kirsch_hole.py`.

**Set-up.** A quarter plate with hole radius r = 0.01 m, half-width 0.2 m (d/W = 0.05) and half-length 0.4 m, under a far
traction of 100 MPa. The model is plane stress: thickness 0.5 mm (t/r = 0.05), with uz = 0 on z = 0. The mesh is graded at
the hole edge with a refinement sphere of 0.02 m.

**Target.** Kirsch gives K_t = 3 for an infinite plate. Heywood's finite-width correction gives K_tg = 3.008 for d/W = 0.05; that
formula is good to about 0.3 %. σyy at (r, 0) is read with a 0.01 mm stress classification line.

| Size at the hole | DOFs | K_t | Target | Difference | Smallest quality |
|---|---|---|---|---|---|
| 2 mm | 35,703 | 2.929 | 3.008 | −2.6 % | 0.096 |
| 1 mm | 72,351 | 2.990 | 3.008 | −0.59 % | 0.097 |
| 0.5 mm | 203,823 | **2.995** | 3.008 | **−0.42 %** | 0.098 |

With the longest-edge bisection, before the Delaunay refinement, the same column needed 111,915 / 213,435 / 505,530 DOFs
(2.851 / 2.965 / 2.998) at a smallest quality of 0.002–0.006.

**Two things this case found.**
- **Re-entrant chord vertices.** In the first graded meshes the hole stayed the coarse polygon of the base sampling: 8 chords of
  0.2 rad. Bisection put the boundary midpoints on the chords, so each chord vertex was a re-entrant corner of the material.
  K_t grew without bound under refinement: 2.91, 3.09, 3.31. Boundary midpoints on circular arcs now go onto the arc, which
  gave the converging column above. The chord midpoint remains the fallback if the move would invert a triangle.
- **Thickness.** With the plate as thick as the hole radius (t = 5 mm and uz = 0 on z = 0, so a symmetric 10 mm plate), the
  value at mid-thickness converged to about 3.05. That is the known three-dimensional rise of the mid-plane K_t above the
  plane-stress value, not an error. The plane-stress comparison needs the thin plate.

## NAFEMS FV32: cantilevered tapered membrane

`tools/validation/nafems_fv32.py`, using the modal study on T10 solids.

**Set-up.**
- A trapezoid 10 m long. It is 5 m wide at the clamped edge x = 0 and 1 m wide at the free edge, symmetric about its axis:
  corners (0, ±2.5) and (10, ±0.5).
- Thickness 0.05 m; E = 200 GPa, ν = 0.3, ρ = 8000 kg/m³.
- The edge x = 0 is clamped, and only in-plane motion is allowed.

**Targets:** the first six natural frequencies, 44.623, 130.03, 162.70, 246.05, 379.90 and 391.44 Hz.

**Sources.** The targets come from NAFEMS, "Selected Benchmarks for Natural Frequency Analysis" (1987), and the Standard NAFEMS
Benchmarks (TNSB, Rev. 3, 1990). Neither is freely available. Three restatements agree with each other digit for digit:
- the Abaqus Benchmarks Guide 4.4.7, which also gives the corner coordinates in its input files;
- the DIANA Verification Manual 3.1.6;
- Altair OptiStruct OS-V 0440.

Only Abaqus states the thickness. The membrane frequencies do not depend on it.

**Model.**
- The plate is a T10 extrusion of the trapezoid.
- The face x = 0 is fixed in x, y and z; the face z = 0 is fixed in z.
  - That removes the bending modes.
  - It leaves the thickness free to change, so the in-plane field is plane stress.
  - The manuals use plane-stress membrane elements instead.
- The frequencies are the modal study's own (`structural.mode.list`), each accepted at an eigen-residual below 1e-6.

| Element size | DOFs | f1 | f2 | f3 | f4 | f5 | f6 | Largest difference |
|---|---|---|---|---|---|---|---|---|
| 1.0 m | 9,801 | 44.700 | 130.18 | 162.96 | 246.16 | 380.00 | 392.09 | +0.17 % |
| 0.5 m | 38,025 | 44.659 | 130.09 | 162.83 | 246.05 | 379.77 | 391.75 | +0.08 % |
| 0.25 m | 149,769 | **44.639** | **130.05** | **162.76** | **246.02** | **379.74** | **391.59** | **0.04 %** |
| target | | 44.623 | 130.03 | 162.70 | 246.05 | 379.90 | 391.44 | |

Each solve takes 1–11 seconds.

**Second-order elements in the manuals** (Hz):
- Abaqus CPS8, 32 elements: 44.636, 130.14, 162.72, 246.63, 382.02, 391.55 (up to +0.56 %).
- Abaqus CPS6: 44.624, 130.04, 162.70, 246.09, 379.99, 391.45.
- DIANA CT12M, 64 elements: 44.649, 130.23, 162.73, 246.96, 382.75, 391.63.

**What the numbers say**
- Every frequency falls monotonically under refinement, as a conforming mesh with consistent mass must.
- Modes 1, 2, 3 and 6 approach their targets from above.
- Modes 4 and 5 settle 0.01 % and 0.04 % below theirs. The targets are given to five digits, and the thin 3D plate is not
  exactly the plane-stress membrane, so this is at the precision of the comparison.

**Not run on this machine.** The next level (0.125 m, about 600k DOFs) took the iterative path within the Mac's default solve
budget and was stopped after 9 minutes on one core.

## Lid-driven cavity (Ghia, Ghia & Shin 1982)

`tools/validation/ghia_cavity.py`, using the 2D laminar CFD ([CFD](CFD.md)).

**Set-up.**
- A unit square. The lid moves at u = 1 on the top face; the other three walls are no-slip.
- ρ = 1 and μ = 1/Re, so Re = UL/ν.
- Minmod advection, with the explicit projection method of the CFD solver.
- The run continues from its own previous result (`fluid.cfd.run` with `initial_result`), in chunks of 10 s of simulated
  time. It stops when the largest face-velocity change over one chunk falls below 1e-4. That happened at t ≈ 53 for Re 400
  and t ≈ 92 for Re 1000. At the end the divergence is below 1.1e-8 s⁻¹ in every case.

**Reference.** U. Ghia, K.N. Ghia and C.T. Shin, J. Comput. Phys. 48 (1982) 387–411:
- Table I, u along the vertical centreline;
- Table II, v along the horizontal centreline;
- the primary-vortex table.

Their solution is second order on a 129 × 129 grid. The values were read from a scan of the paper and checked digit by digit
against two independent transcriptions. They are in `tests/fixtures/cfd-ghia-re400-1000.csv`.

**Comparison.**
- With an even grid, the centrelines carry the solver's own staggered faces: u faces on x = 0.5 and v faces on y = 0.5.
  Only a linear interpolation along each line is needed; the walls and the lid close it.
- The scored points are the 15 interior points of each table, so 30 per Reynolds number. The errors are in units of the lid
  speed.
- The vortex is the minimum of the discrete stream function of the staggered grid: ψ is the running sum of u·dy from the
  bottom wall, on the cell corners. A quadratic fit refines the minimum's position.
- One printed value is reported but not scored: Re 400, v at x = 0.9063. Ghia gives −0.23827, out of the trend of its
  neighbours (−0.44993 at 0.8594, −0.22847 at 0.9453). Both of our grids give about −0.38 there, on that trend.

| Re | Grid | Simulated time | Steps | Centreline rms | Max error | Vortex (x, y) | Distance | ψ min | Vortex strength vs Ghia | Wall time |
|---|---|---|---|---|---|---|---|---|---|---|
| 400 | 64² | 52.6 | 27,369 | 0.0055 | 0.0126 | (0.5562, 0.6086) | 0.0034 | −0.11197 | −1.7 % | 4 min |
| 400 | 128² | 52.9 | 66,289 | **0.0016** | **0.0043** | (0.5550, 0.6060) | **0.0006** | −0.11349 | **−0.37 %** | 60 min |
| 400 | Ghia, 129² | | | | | (0.5547, 0.6055) | | −0.11391 | | |
| 1000 | 64² | 92.3 | 42,467 | 0.0133 | 0.0279 | (0.5321, 0.5676) | 0.0052 | −0.11365 | −3.6 % | 6 min |
| 1000 | 128² | 92.4 | 93,846 | **0.0040** | **0.0103** | (0.5308, 0.5659) | **0.0035** | −0.11752 | **−0.34 %** | 91 min |
| 1000 | Ghia, 129² | | | | | (0.5313, 0.5625) | | −0.11793 | | |

Wall times are on one core of the Mac M4, at low priority, with other work running.

**What the numbers say.**
- Halving the cell size cuts the centreline rms by 3.4 times at both Reynolds numbers. The vortex-strength error falls 4.6
  and 10.7 times. The solution converges toward Ghia's.
- On 128² the vortex centre lies within 0.0035 of Ghia's, under half of their grid spacing (1/128 = 0.0078). That spacing
  limits the precision of their printed location.
- The largest remaining errors are in the thin layer by the right wall (v at x ≥ 0.94), where 128² puts about seven cells.
- Ghia's is itself a numerical solution on 129², not an exact one.

**Re 100** is in the regression suite. It checks the first-order upwind scheme against Ghia's selected centreline values
(`tests/fixtures/cfd-ghia-re100.csv`): the L2 error falls from 0.0287 to 0.0145 between 16² and 32² (see [CFD](CFD.md)).

**Not run on this machine.** 256² needs about eight times the 128² run (4 times the cells, 2 times the steps): 8–12 hours on
one core.
