#!/usr/bin/env python3
"""Kirsch: a plate with a circular hole under uniaxial tension, with T10 solids and a graded sweep at the hole.

Reference: Kirsch (1898) gives K_t = 3 at the hole edge of an infinite plate (sigma_yy at (r, 0) under far-field sigma_yy). The
plate here is 20 hole diameters wide; Heywood's finite-width formula (net K_tn = 2 + (1 - d/W)^3, gross K_tg = K_tn / (1 - d/W))
gives K_tg = 3.008 for d/W = 0.05, which is the target (within the ~0.3 % accuracy of that formula).

A quarter of a thin plate (plane stress): hole radius r = 0.01 m, half-width 0.2 m, half-length 0.4 m, thickness 0.0005 m
(t/r = 0.05: a plate as thick as the hole radius has a mid-plane K_t a few per cent above the plane-stress value, a known
three-dimensional effect, and gave 3.047 at 0.5 mm);
ux = 0 on x = 0, uy = 0 on y = 0, uz = 0 on z = 0; traction sigma_0 = 100 MPa (+y) on y = 0.4. The mesh is graded at the hole
edge point (r, 0) by a local refinement sphere. sigma_yy at (r, 0) is the membrane of a 0.01 mm stress classification line from
that point (RAW affine T10 stress). Usage: python3 tools/validation/kirsch_hole.py [build/release/labctl]"""
import json
import shutil
import subprocess
import sys
import time
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "tools/autodesign"))
from labclient import LabHost  # noqa: E402

R, HW, HL, T, S0 = 0.01, 0.2, 0.4, 0.0005, 100e6
D_W = 2 * R / (2 * HW)
TARGET = (2 + (1 - D_W) ** 3) / (1 - D_W)        # Heywood gross K_t, 3.008 for d/W = 0.05


def build(exe, out, base, radius, local):
    lab = out / f"kirsch-{base:g}-{local:g}.lab"
    if lab.exists():
        shutil.rmtree(lab)
    f = lambda v: f'"{v:.15g} m"'
    lines = ["begin", 'part.create "Kirsch plate"', 'sketch.create 1 XY "Quarter plate"',
             f'sketch.arc 2 0 0 {f(R)} "0 deg" "90 deg"',          # 3: hole (r,0) -> (0,r)
             f"sketch.line 2 0 {f(R)} 0 {f(HL)}",                   # 4: x = 0
             f"sketch.line 2 0 {f(HL)} {f(HW)} {f(HL)}",            # 5: y = HL (loaded)
             f"sketch.line 2 {f(HW)} {f(HL)} {f(HW)} 0",            # 6: x = HW (free)
             f"sketch.line 2 {f(HW)} 0 {f(R)} 0",                   # 7: y = 0
             f'feature.extrude 2 {f(T)} "Plate thickness"', "commit", f'save "{lab}"']
    script = lab.with_suffix(".labscript")
    script.write_text("\n".join(lines) + "\n")
    run = subprocess.run([exe, "--script", str(script)], capture_output=True, text=True)
    if run.returncode:
        raise RuntimeError(f"geometry script failed:\n{run.stdout[-1500:]}")
    host = LabHost(exe, lab, "kirsch", solve_timeout=3600.0)
    host.open_session("Kirsch plate")
    host.call("draft.create")
    part = host.data("part.list")["items"][0]["id"]
    material = host.call("material.set", name="Kirsch steel (E 210 GPa, nu 0.3)", density=7800.0)["result_id"]
    smat = host.call("structural.material.set", material=material, version=1, young=210e9, poisson=0.3, expansion=1.2e-5,
                     reference_temperature=293.15, provenance="Kirsch benchmark constants")["result_id"]
    study = host.call("structural.study.set", version=1, type=0, iterations=40000, modes=1, refinement=0, size=base,
                      minimum_size=1e-7, tolerance=1e-10, name="Kirsch plane stress", element_order=2, preconditioner=4,
                      idealization=0)["result_id"]
    host.call("structural.study.set", id=study, local_x=R, local_y=0.0, local_z=0.5 * T, local_radius=radius, local_size=local)
    region = host.call("structural.region.set", study=study, part=part, material=smat, temperature=293.15)["result_id"]
    bc = lambda **k: host.call("structural.bc.set", study=study, region=region, tolerance=1e-8, **k)
    bc(selector=1, axis=0, coordinate=0.0, mask=1)
    bc(selector=1, axis=1, coordinate=0.0, mask=2)
    bc(selector=1, axis=2, coordinate=0.0, mask=4)
    host.call("structural.load.set", study=study, region=region, selector=1, axis=1, coordinate=HL, type=1, x=0.0, y=S0, z=0.0,
              tolerance=1e-8)
    host.call("draft.commit")
    return host, study


def main():
    exe = next((a for a in sys.argv[1:] if not a.startswith("--")), str(ROOT / "build/release/labctl"))
    out = ROOT / "build/kirsch"
    out.mkdir(parents=True, exist_ok=True)
    rows = []
    for base, radius, local in [(0.02, 0.02, 0.002), (0.02, 0.02, 0.001), (0.02, 0.02, 0.0005)]:
        t = time.time()
        host, study = build(exe, out, base, radius, local)
        try:
            result = host.solve(study)
            z = 0.5 * T
            v = host.data("structural.stress.scl", id=result["id"], start=[R, 0.0, z], end=[R + 1e-5, 0.0, z], axial=[0.0, 0.0, 1.0])
            f = v["wall_frame"]
            basis = [f["axial"], f["tangent"], f["normal"]]
            m = v["membrane_tensor_Pa"]
            S = [[m[0], m[3], m[5]], [m[3], m[1], m[4]], [m[5], m[4], m[2]]]
            syy = sum(basis[i][1] * S[i][j] * basis[j][1] for i in range(3) for j in range(3))
            kt = syy / S0
            row = dict(base_m=base, sphere_m=radius, local_m=local, dofs=result.get("dofs"), kt=round(kt, 4), target=round(TARGET, 4),
                       kirsch_infinite=3.0, error_percent=round(100 * (kt - TARGET) / TARGET, 3),
                       minimum_quality=result.get("minimum_quality"), seconds=round(time.time() - t, 1))
        finally:
            host.close()
        rows.append(row)
        print(json.dumps(row), flush=True)
    (out / "kirsch_hole.json").write_text(json.dumps(rows, indent=1) + "\n")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
