#!/usr/bin/env python3
"""NAFEMS FV32: the cantilevered tapered membrane, the first six in-plane natural frequencies, with T10 solids.

As restated by the verification manuals (NAFEMS "Selected Benchmarks for Natural Frequency Analysis", 1987): a trapezoidal
plate 10 m long, 5 m wide at the clamped edge x = 0 and 1 m wide at the free edge x = 10, symmetric about y = 2.5; thickness
0.05 m; E = 200 GPa, nu = 0.3, rho = 8000 kg/m3. The edge x = 0 is clamped and only in-plane motion is allowed, so the
modes are those of a plane-stress membrane. Targets: 44.623, 130.03, 162.70, 246.05, 379.90, 391.44 Hz.

The plate is a T10 extrusion of the trapezoid (z from 0 to t). The face x = 0 is fixed in x, y and z; the face z = 0 is fixed
in z. That removes the bending modes and leaves the thickness free to change, so the in-plane field is plane stress; the
membrane frequencies do not depend on the thickness. The frequencies are the modal study's own (structural.mode.list).
Usage: python3 tools/validation/nafems_fv32.py [build/release/labctl] [--quick]"""
import json
import shutil
import subprocess
import sys
import time
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "tools/autodesign"))
from labclient import LabHost  # noqa: E402

L, B0, B1, T = 10.0, 5.0, 1.0, 0.05
E, NU, RHO = 200e9, 0.3, 8000.0
TARGET_HZ = [44.623, 130.03, 162.70, 246.05, 379.90, 391.44]


def build(exe, out, size):
    lab = out / f"fv32-{size:g}.lab"
    if lab.exists():
        shutil.rmtree(lab)
    f = lambda v: f'"{v:.15g} m"'
    lo, hi = 0.5 * (B0 - B1), 0.5 * (B0 + B1)
    chain = [(0, 0), (L, lo), (L, hi), (0, B0), (0, 0)]
    lines = ["begin", 'part.create "NAFEMS FV32"', 'sketch.create 1 XY "Tapered membrane"']
    lines += [f"sketch.line 2 {f(x1)} {f(y1)} {f(x2)} {f(y2)}" for (x1, y1), (x2, y2) in zip(chain[:-1], chain[1:])]
    lines += [f'feature.extrude 2 {f(T)} "Membrane thickness"', "commit", f'save "{lab}"']
    script = lab.with_suffix(".labscript")
    script.write_text("\n".join(lines) + "\n")
    run = subprocess.run([exe, "--script", str(script)], capture_output=True, text=True)
    if run.returncode:
        raise RuntimeError(f"geometry script failed:\n{run.stdout[-1500:]}")
    host = LabHost(exe, lab, "fv32", solve_timeout=3600.0)
    host.open_session("NAFEMS FV32")
    host.call("draft.create")
    part = host.data("part.list")["items"][0]["id"]
    material = host.call("material.set", name="NAFEMS FV32 steel", density=RHO)["result_id"]
    smat = host.call("structural.material.set", material=material, version=1, young=E, poisson=NU, expansion=1.2e-5,
                     reference_temperature=293.15, provenance="NAFEMS FV32 constants")["result_id"]
    study = host.call("structural.study.set", version=1, type=1, iterations=40000, modes=6, refinement=0, size=size,
                      minimum_size=1e-7, tolerance=1e-10, name="FV32 in-plane modes", element_order=2, preconditioner=4,
                      idealization=0)["result_id"]
    region = host.call("structural.region.set", study=study, part=part, material=smat, temperature=293.15)["result_id"]
    bc = lambda **k: host.call("structural.bc.set", study=study, region=region, tolerance=1e-8, **k)
    bc(selector=1, axis=0, coordinate=0.0, mask=7)     # x = 0: clamped
    bc(selector=1, axis=2, coordinate=0.0, mask=4)     # z = 0: no out-of-plane motion
    host.call("draft.commit")
    return host, study


def main():
    exe = next((a for a in sys.argv[1:] if not a.startswith("--")), str(ROOT / "build/release/labctl"))
    out = ROOT / "build/nafems_fv32"
    out.mkdir(parents=True, exist_ok=True)
    rows = []
    for size in [1.0, 0.5] + ([] if "--quick" in sys.argv else [0.25]):
        t = time.time()
        host, study = build(exe, out, size)
        try:
            result = host.solve(study)
            modes = host.data("structural.mode.list", id=result["id"])
            hz = modes["frequencies_Hz"]
            row = dict(size_m=size, dofs=result.get("dofs"), minimum_quality=result.get("minimum_quality"),
                       frequencies_Hz=[round(v, 3) for v in hz], target_Hz=TARGET_HZ,
                       error_percent=[round(100 * (v - r) / r, 3) for v, r in zip(hz, TARGET_HZ)],
                       eigen_residual_max=max(modes["eigen_residuals"]), seconds=round(time.time() - t, 1))
        finally:
            host.close()
        rows.append(row)
        print(json.dumps(row), flush=True)
    (out / "nafems_fv32.json").write_text(json.dumps(rows, indent=1) + "\n")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
