# Candidate reference data — NOT verified, used by no test

These files are **candidates** for the hinged cylindrical roof gate (C3 of Phase 23H, deferred to the phase that makes curved geometries
representable). They are third-party transcriptions of a published table. **They have not been checked against the primary source and must
not be used as a reference until they are.** No test reads them.

Primary source (not reachable when these files were collected; the publisher page is paywalled and the open-access copy sits behind a
Cloudflare challenge): K.Y. Sze, X.H. Liu, S.H. Lo, *Popular benchmark problems for geometric nonlinear analysis of shells*, Finite Elements in
Analysis and Design 40(11) (2004) 1551-1569, DOI 10.1016/j.finel.2003.11.001. Open-access copy listed by Semantic Scholar:
`http://hub.hku.hk/bitstream/10722/54269/2/92945.pdf` (HKU Scholars Hub record 10722/54269, CC BY-NC-ND).

## `sze2004_hinged_roof_t6.35_dolfiny.csv` (36 rows, columns `P` in N, `Wc` in mm)

* Source: `demo/continuation/tdc_shell_naghdi_cylindrical_roof_sze2004.csv` of the Dolfiny repository (`fenics-dolfiny/dolfiny`, LGPL-3.0),
  `https://raw.githubusercontent.com/fenics-dolfiny/dolfiny/main/demo/continuation/tdc_shell_naghdi_cylindrical_roof_sze2004.csv`,
  last commit of that file `86550eb7ee4269f8de58b519c23020a6565d5a19` (2026-05-11), accessed **2026-10-21**, SHA-256 of the file
  `3c4495a9c4db2bd2554796305c51966bbe90e28447ad13eff6b2f27b54e1ce8a`.
* What the source says about it (comment of `tdc_shell_naghdi_cylindrical_roof.py`): "Sze (2004) Table 9d reference data (S4R, 24x24 mesh,
  P_max = 3000)"; geometry "Fig. 9a of Sze 2004": radius R = 2540, axial half-length L = 254, half opening angle 0.1 rad, thickness h = 6.35,
  E = 3102.75, nu = 0.3, straight side edges hinged (zero displacement, rotations free), point load at the crown; `Wc` is the vertical displacement
  of the crown. The reference is therefore a **numerical solution (ABAQUS S4R element, 24 x 24 mesh) sampled at discrete loads**, not an analytic
  limit load: the extrema of the sampled values (maximum 585.9 N at 12.892 mm, minimum -386.4 N at 15.778 mm) are not the limit loads of the curve.
* Shape of the curve: the displacement goes back from 17.008 mm to 14.451 mm while the load falls from 24.9 to -342.6 N (snap-back), then the
  load rises again.

## `sze2004_hinged_roof_t6.35_comsol.csv` (8 rows)

* Source: COMSOL Multiphysics 6.4, "Postbuckling Analysis Using an Incremental Arc Length Method", Table 1 "Comparison between target and
  computed data" (column "Load" and "Displacement target"), described as "target data from Ref. 1" = Sze, Liu, Lo 2004;
  `https://doc.comsol.com/6.4/doc/com.comsol.help.models.sme.postbuckling_shell_arclength/postbuckling_shell_arclength.html`, accessed **2026-10-21**.
  Thickness 6.35 mm, radius 2.54 m, edges 0.508 m (angular span 0.2 rad), straight edges hinged, quarter model.

## The two transcriptions do NOT agree completely

Seven of the eight COMSOL pairs are rows of the Dolfiny file. The eighth differs: at `Wc` = 15.501 mm COMSOL prints `P` = **485.1** N, Dolfiny has
**501.3** N (its neighbours are 541.8 N at 15.050 mm and 396.9 N at 16.145 mm, so both values are plausible). One of the two has a transcription
error; only the primary source can say which.

## Not found

No tabulated values for the thickness **12.7 mm** variant (Kratos wiki page "Hinged cylindrical roof snapthrough" shows it as a plot only,
with L = 254, R = 2540, theta = 0.1, h = 12.7, E = 3102.75, nu = 0.3).

## Remarks for the phase that uses them

* Which model Sze et al. use (quarter with symmetry conditions, or the whole panel) has to be read from the paper: on the whole panel a thin shell can
  show an asymmetric bifurcation before the first limit point, and the gate "only limit points" could then be false by construction.
* Compare curves, not extrema: the distance between the computed curve and the sampled reference in the load-displacement plane normalised by the
  ranges (the distance of each reference point to the polyline of the computed path, scaled by the extents of the reference in P and Wc), and the
  crown displacement at the sampled loads on the same branch; a limit load read from a sampled table is a lower bound of the maximum of the curve.
