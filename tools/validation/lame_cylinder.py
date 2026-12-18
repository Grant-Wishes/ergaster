#!/usr/bin/env python3
"""Lamé thick-walled cylinder under internal pressure, plane strain, with T10 solids against the exact solution.

A quarter of the wall (inner radius a, outer radius b) in the XY plane, extruded by t in z. The inner face carries the pressure
p; ux = 0 on x = 0 and uy = 0 on y = 0 (symmetry); uz = 0 on z = 0 and z = t (plane strain). Exact (Lamé):
  sigma_theta(r) = p a^2 / (b^2 - a^2) (1 + b^2 / r^2),  sigma_r(r) = p a^2 / (b^2 - a^2) (1 - b^2 / r^2),
  sigma_z = nu (sigma_r + sigma_theta) = 2 nu p a^2 / (b^2 - a^2).
Errors are relative to the exact value, except sigma_r: it vanishes at the outer surface, so its error is relative to p.
The stresses are read on the x axis (theta = 0, where sigma_theta = sigma_yy and sigma_r = sigma_xx) as the membrane tensor of a
0.1 mm stress classification line (RAW affine T10 stress, as in nafems_le.py), at mid-thickness.
Usage: python3 tools/validation/lame_cylinder.py [build/release/labctl] [--quick]"""
import json
import shutil
import subprocess
import sys
import time
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "tools/autodesign"))
from labclient import LabHost  # noqa: E402

A, B, T, P, YOUNG, POISSON = 0.1, 0.2, 0.02, 100e6, 210e9, 0.3
K = P * A * A / (B * B - A * A)


def exact(r):
    return {"sigma_theta": K * (1 + B * B / (r * r)), "sigma_r": K * (1 - B * B / (r * r)), "sigma_z": 2 * POISSON * K}


def build(exe, out, size):
    lab = out / f"lame-{size:g}.lab"
    if lab.exists():
        shutil.rmtree(lab)
    f = lambda v: f'"{v:.15g} m"'
    lines = ["begin", 'part.create "Lame cylinder"', 'sketch.create 1 XY "Quarter wall"',
             f'sketch.arc 2 0 0 {f(A)} "0 deg" "90 deg"',                 # 3: inner arc (a,0) -> (0,a)
             f"sketch.line 2 0 {f(A)} 0 {f(B)}",                          # 4: x = 0
             f'sketch.arc 2 0 0 {f(B)} "90 deg" "-90 deg"',               # 5: outer arc (0,b) -> (b,0)
             f"sketch.line 2 {f(B)} 0 {f(A)} 0",                          # 6: y = 0
             f'feature.extrude 2 {f(T)} "Wall length"', "commit", f'save "{lab}"']
    script = lab.with_suffix(".labscript")
    script.write_text("\n".join(lines) + "\n")
    run = subprocess.run([exe, "--script", str(script)], capture_output=True, text=True)
    if run.returncode:
        raise RuntimeError(f"geometry script failed:\n{run.stdout[-1500:]}")
    host = LabHost(exe, lab, "lame", solve_timeout=3600.0)
    host.open_session("Lame thick cylinder")
    host.call("draft.create")
    part = host.data("part.list")["items"][0]["id"]
    material = host.call("material.set", name="Lame steel (E 210 GPa, nu 0.3)", density=7800.0)["result_id"]
    smat = host.call("structural.material.set", material=material, version=1, young=YOUNG, poisson=POISSON, expansion=1.2e-5,
                     reference_temperature=293.15, provenance="Lame benchmark constants")["result_id"]
    study = host.call("structural.study.set", version=1, type=0, iterations=40000, modes=1, refinement=0, size=size,
                      minimum_size=1e-7, tolerance=1e-10, name="Lame plane strain", element_order=2, preconditioner=4,
                      idealization=0)["result_id"]
    region = host.call("structural.region.set", study=study, part=part, material=smat, temperature=293.15)["result_id"]
    bc = lambda **k: host.call("structural.bc.set", study=study, region=region, tolerance=1e-7, **k)
    bc(selector=1, axis=0, coordinate=0.0, mask=1)
    bc(selector=1, axis=1, coordinate=0.0, mask=2)
    bc(selector=1, axis=2, coordinate=0.0, mask=4)
    bc(selector=1, axis=2, coordinate=T, mask=4)
    host.call("structural.load.set", study=study, region=region, selector=0, generator="7", element="3", role=2, side=0, type=2,
              pressure=P, tolerance=1e-7)
    host.call("draft.commit")
    return host, study


def stress(host, result, r):
    """sigma_xx, sigma_yy, sigma_zz at (r, 0, T/2): membrane of a 0.1 mm line inward from the surface, or centred inside."""
    z = 0.5 * T
    x0, x1 = (r, r + 1e-4) if r <= A + 1e-12 else (r - 1e-4, r) if r >= B - 1e-12 else (r - 5e-5, r + 5e-5)
    v = host.data("structural.stress.scl", id=result, start=[x0, 0.0, z], end=[x1, 0.0, z], axial=[0.0, 0.0, 1.0])
    f = v["wall_frame"]
    basis = [f["axial"], f["tangent"], f["normal"]]
    m = v["membrane_tensor_Pa"]
    S = [[m[0], m[3], m[5]], [m[3], m[1], m[4]], [m[5], m[4], m[2]]]
    comp = lambda axis: sum(basis[i][axis] * S[i][j] * basis[j][axis] for i in range(3) for j in range(3))
    return {"sigma_r": comp(0), "sigma_theta": comp(1), "sigma_z": comp(2)}


def main():
    exe = next((a for a in sys.argv[1:] if not a.startswith("--")), str(ROOT / "build/release/labctl"))
    out = ROOT / "build/lame"
    out.mkdir(parents=True, exist_ok=True)
    sizes = [0.02, 0.01] + ([] if "--quick" in sys.argv else [0.005])
    rows = []
    for size in sizes:
        t = time.time()
        host, study = build(exe, out, size)
        try:
            result = host.solve(study)
            for r in (A, 0.5 * (A + B), B):
                got, ref = stress(host, result["id"], r), exact(r)
                row = dict(size_m=size, dofs=result.get("dofs"), r_m=r, seconds=round(time.time() - t, 1),
                           **{f"{k}_MPa": round(got[k] / 1e6, 4) for k in got},
                           **{f"{k}_exact_MPa": round(ref[k] / 1e6, 4) for k in ref},
                           **{f"{k}_error_percent": round(100 * (got[k] - ref[k]) / (P if k == "sigma_r" else abs(ref[k])), 3) for k in got})
                rows.append(row)
                print(json.dumps(row), flush=True)
        finally:
            host.close()
    (out / "lame_cylinder.json").write_text(json.dumps(rows, indent=1) + "\n")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
