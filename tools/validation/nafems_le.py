#!/usr/bin/env python3
"""NAFEMS linear-elastic benchmarks LE1 (elliptic membrane) and LE10 (thick plate under pressure) with T10 solids.

Reference values (NAFEMS, "The Standard NAFEMS Benchmarks", TNSB Rev. 3, 1990; G.A.O. Davies, R.T. Fenner, R.W. Lewis,
"Background to Benchmarks", NAFEMS 1993), as restated by the vendors' verification manuals (Abaqus Benchmarks Manual LE1/LE10,
Altair OptiStruct OS-V 0010/0060, Ansys VMFEBSTA-LE1, COMSOL "Thick Plate Stress Analysis"):

  Geometry (both): a quarter of an elliptic annulus, inner ellipse (x/2)^2 + y^2 = 1, outer ellipse (x/3.25)^2 + (y/2.75)^2 = 1 (m).
  Material: E = 210 GPa, nu = 0.3.
  LE1:  thickness 0.1 m, plane stress; uniform OUTWARD pressure 10 MPa on the outer edge; symmetry ux = 0 on x = 0, uy = 0 on y = 0.
        Target: sigma_yy at D = (2, 0) (the inner ellipse on the x axis) = 92.7 MPa.
  LE10: thickness 0.6 m (z from 0 to 0.6 here); uniform pressure 1 MPa on the upper face (z = 0.6), towards -z; symmetry ux = 0 on
        x = 0, uy = 0 on y = 0; the outer ellipse face fixed in x and y; uz = 0 on the line of the outer face at mid-thickness (z = 0.3).
        Target: sigma_yy at D = (2, 0, 0.6) (top face, inner ellipse on the x axis) = -5.38 MPa.

The Ergaster sketch has lines, rectangles, circles, arcs and polygons but no ellipse: each quarter ellipse is a chain of straight
segments (equal steps of the parametric angle), so the boundary is faceted; the curves are refined until the faceting no longer
moves the result. The outward pressure of LE1 is applied segment by segment (selector 0, side faces of the extrusion, one load per
outer segment, pressure < 0 = outward). sigma_yy at D is the membrane tensor of a 0.1 mm stress classification line that starts at D:
the T10 stress is affine inside an element, so the average over that line is the value at D to within its gradient times 0.05 mm.
The result is RAW element stress, never smoothed. Usage: python3 tools/validation/nafems_le.py [build/release/labctl] [--quick]"""
import json
import math
import shutil
import subprocess
import sys
import time
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "tools/autodesign"))
from labclient import LabHost  # noqa: E402

A_IN, B_IN, A_OUT, B_OUT = 2.0, 1.0, 3.25, 2.75
YOUNG, POISSON = 210e9, 0.3
TARGETS = {"LE1": 92.7e6, "LE10": -5.38e6}


def ellipse(a, b, n, reverse=False):
    pts = [(a * math.cos(0.5 * math.pi * k / n), b * math.sin(0.5 * math.pi * k / n)) for k in range(n + 1)]
    pts[0], pts[-1] = (a, 0.0), (0.0, b)
    return pts[::-1] if reverse else pts


def geometry(path, case, thickness, n_out, n_in):
    """Console script: one closed chain of lines B -> (outer) -> C -> D' -> (inner) -> A -> B. Returns the outer line indices."""
    outer = ellipse(A_OUT, B_OUT, n_out)                 # (3.25,0) .. (0,2.75)
    inner = ellipse(A_IN, B_IN, n_in, reverse=True)      # (0,1) .. (2,0)
    chain = outer + inner + [outer[0]]
    f = lambda v: f'"{v:.15g} m"'
    lines = ["begin", f'part.create "NAFEMS {case}"', f'sketch.create 1 XY "{case} elliptic annulus quarter"']
    for (x1, y1), (x2, y2) in zip(chain[:-1], chain[1:]):
        lines.append(f"sketch.line 2 {f(x1)} {f(y1)} {f(x2)} {f(y2)}")
    lines += [f'feature.extrude 2 {f(thickness)} "{case} thickness"', "commit", f'save "{path}"']
    script = path.with_suffix(".labscript")
    script.write_text("\n".join(lines) + "\n")
    return script, list(range(n_out)), len(chain) - 1


def build(exe, out, case, size, n_out, n_in, local=None):
    """local: (radius, size) of a refinement sphere centred on D, or None."""
    thickness = 0.1 if case == "LE1" else 0.6
    lab = out / f"{case}-{size:g}-{n_out}-{n_in}{'-local' if local else ''}.lab"
    if lab.exists():
        shutil.rmtree(lab)
    script, outer_lines, n_lines = geometry(lab, case, thickness, n_out, n_in)
    run = subprocess.run([exe, "--script", str(script)], capture_output=True, text=True)
    if run.returncode:
        raise RuntimeError(f"geometry script failed:\n{run.stdout[-1500:]}\n{run.stderr[-800:]}")
    host = LabHost(exe, lab, f"nafems-{case}", solve_timeout=7200.0)
    host.open_session(f"NAFEMS {case} benchmark")
    host.call("draft.create")
    part = host.data("part.list")["items"][0]["id"]
    # the script creates, in order: part 1, sketch 2, the chain's lines 3 .. 2 + n_lines, then the extrusion
    elements = [str(3 + i) for i in range(n_lines)]
    feature = str(3 + n_lines)
    expected = 0.25 * math.pi * (A_OUT * B_OUT - A_IN * B_IN) * thickness
    volume = host.data("part.inspect", id=part)["volume_m3"]
    assert abs(volume - expected) < 0.02 * expected, (volume, expected)   # the faceted annulus, within 2 % of the exact one
    material = host.call("material.set", name="NAFEMS steel (E 210 GPa, nu 0.3)", density=7800.0)["result_id"]
    smat = host.call("structural.material.set", material=material, version=1, young=YOUNG, poisson=POISSON, expansion=1.2e-5,
                     reference_temperature=293.15, provenance="NAFEMS LE1/LE10 benchmark constants")["result_id"]
    study = host.call("structural.study.set", version=1, type=0, iterations=40000, modes=1, refinement=0, size=size,
                      minimum_size=1e-7, tolerance=1e-10, name=f"NAFEMS {case}", element_order=2, preconditioner=4,
                      idealization=0)["result_id"]
    if local:
        host.call("structural.study.set", id=study, local_x=A_IN, local_y=0.0, local_z=0.5 * thickness if case == "LE1" else thickness,
                  local_radius=local[0], local_size=local[1])
    region = host.call("structural.region.set", study=study, part=part, material=smat, temperature=293.15)["result_id"]
    bc = lambda **k: host.call("structural.bc.set", study=study, region=region, tolerance=1e-7, **k)
    bc(selector=1, axis=0, coordinate=0.0, mask=1)                       # x = 0: ux = 0
    bc(selector=1, axis=1, coordinate=0.0, mask=2)                       # y = 0: uy = 0
    if case == "LE1":
        bc(selector=1, axis=2, coordinate=0.0, mask=4)                   # z = 0 face: uz = 0 (in-plane problem, free thinning)
        for k in outer_lines:                                            # outward 10 MPa on every outer segment
            host.call("structural.load.set", study=study, region=region, selector=0, generator=feature, element=elements[k],
                      role=2, side=0, type=2, pressure=-10e6, tolerance=1e-7)
    else:
        for k in outer_lines:                                            # outer face fixed in x and y
            bc(selector=0, generator=feature, element=elements[k], role=2, side=0, mask=3)
        for (x, y) in ellipse(A_OUT, B_OUT, n_out):                      # uz = 0 on the outer mid-thickness line (its mesh nodes)
            bc(selector=3, px=x, py=y, pz=0.3, mask=4)
        host.call("structural.load.set", study=study, region=region, selector=1, axis=2, coordinate=0.6, type=2, pressure=1e6,
                  tolerance=1e-7)
    host.call("draft.commit")
    return host, study, thickness


def sigma_yy_at_d(host, result, case, thickness):
    z = 0.5 * thickness if case == "LE1" else thickness - 1e-9
    v = host.data("structural.stress.scl", id=result, start=[A_IN, 0.0, z], end=[A_IN + 1e-4, 0.0, z], axial=[0.0, 0.0, 1.0])
    frame = v["wall_frame"]
    t1, t2, n = frame["axial"], frame["tangent"], frame["normal"]
    m = v["membrane_tensor_Pa"]                       # t1t1, t2t2, nn, t1t2, t2n, nt1
    T = [[m[0], m[3], m[5]], [m[3], m[1], m[4]], [m[5], m[4], m[2]]]
    basis = [t1, t2, n]
    yv = [b[1] for b in basis]                        # components of the global y axis in the wall frame
    return sum(yv[i] * T[i][j] * yv[j] for i in range(3) for j in range(3)), v


def main():
    exe = next((a for a in sys.argv[1:] if not a.startswith("--")), str(ROOT / "build/release/labctl"))
    quick = "--quick" in sys.argv
    out = ROOT / "build/nafems"
    out.mkdir(parents=True, exist_ok=True)
    # Levels sized for the default solve budget of a 16 GB machine (half of the free memory). Below the plate thickness the sweep
    # adds layers and the system grows eightfold (LE1 at 0.1 m: 2.1 M DOFs, 9.5 GiB estimated); a larger host can add levels.
    plan = {"LE1": [(0.2, 24, 32), (0.15, 32, 48)] + ([] if quick else [(0.11, 48, 64), (0.2, 24, 96, (0.3, 0.05)), (0.2, 24, 96, (0.3, 0.03))]),
            "LE10": [(0.3, 24, 32), (0.25, 32, 48)] + ([] if quick else [(0.2, 48, 64), (0.3, 24, 96, (0.4, 0.1)), (0.3, 24, 96, (0.3, 0.06))])}
    # a fourth entry is a refinement sphere centred on D: (radius, element size), graded runs that fit the same budget
    only = [a.split("=", 1)[1] for a in sys.argv[1:] if a.startswith("--case=")]
    if only:
        plan = {k: v for k, v in plan.items() if k in only}
    if not plan:
        raise SystemExit("No matching benchmark")
    rows = []
    failed = skipped = 0
    for case, levels in plan.items():
        for level in levels:
            size, n_out, n_in = level[:3]
            local = level[3] if len(level) > 3 else None
            t = time.time()
            host, study, thickness = build(exe, out, case, size, n_out, n_in, local)
            try:
                try:
                    result = host.solve(study)
                except Exception as error:   # a refused level (memory budget) is recorded, not fatal
                    limited = getattr(error, "code", "") == "MEMORY_BUDGET_EXCEEDED" or "MEMORY_BUDGET_EXCEEDED:" in str(error)
                    skipped += int(limited)
                    failed += int(not limited)
                    row = dict(case=case, size_m=size, outer_segments=n_out, inner_segments=n_in, local=local,
                               status="memory_limit" if limited else "failed", error=str(error)[:300])
                    rows.append(row)
                    print(json.dumps(row), flush=True)
                    continue
                summary = host.data("structural.result.summary", id=result["id"])
                s, scl = sigma_yy_at_d(host, result["id"], case, thickness)
                row = dict(case=case, size_m=size, outer_segments=n_out, inner_segments=n_in, local=local, dofs=summary.get("dofs"),
                           elements=summary.get("elements"), sigma_yy_D_MPa=s / 1e6, target_MPa=TARGETS[case] / 1e6,
                           error_percent=100 * (s - TARGETS[case]) / abs(TARGETS[case]), residual=summary.get("residual"),
                           minimum_quality=summary.get("minimum_quality"), seconds=round(time.time() - t, 1),
                           scl_coverage=scl["integration"]["coverage"])
            finally:
                host.close()
            rows.append(row)
            print(json.dumps(row), flush=True)
    (out / "nafems_le.json").write_text(json.dumps(rows, indent=1) + "\n")
    solved = len(rows) - skipped - failed
    print(f"Levels solved {solved}, memory limited {skipped}, failed {failed}", file=sys.stderr)
    return int(bool(failed) or not solved)


if __name__ == "__main__":
    raise SystemExit(main())
