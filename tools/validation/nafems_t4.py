#!/usr/bin/env python3
"""NAFEMS T4: two-dimensional steady heat transfer with convection, with the thermal FEM on T10 solids.

As restated by the Abaqus Benchmarks Manual (T4) and Altair OptiStruct OS-V 0120 (NAFEMS TNSB Rev. 3, 1990): conductivity
52 W/(m K), convection coefficient 750 W/(m2 K) to an ambient of 0 C, no internal heat. The plate is 0.6 m (x) by 1.0 m (y):
the edge y = 0 is held at 100 C, the edge x = 0 is insulated, the edges x = 0.6 and y = 1.0 convect. Target: the temperature at
E = (0.6, 0.2) is 18.25 C (18.3 C when rounded). The plate dimensions and the position of E come from secondary descriptions (the manuals'
figures were not readable); a result at the target is itself evidence that the set-up matches.

The plate is a thin T10 extrusion (faces z = 0 and z = t insulated, so the field is two-dimensional). The profile is a chain of
lines with a vertex at E, so a node sits exactly there; the temperature is read by scanning the nodes for E.
Usage: python3 tools/validation/nafems_t4.py [build/release/labctl] [--quick]"""
import json
import shutil
import subprocess
import sys
import time
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "tools/autodesign"))
from labclient import LabHost  # noqa: E402

W, H, T, EY = 0.6, 1.0, 0.02, 0.2
KELVIN, TARGET_C = 273.15, 18.25


def build(exe, out, size):
    lab = out / f"t4-{size:g}.lab"
    if lab.exists():
        shutil.rmtree(lab)
    f = lambda v: f'"{v:.15g} m"'
    chain = [(0, 0), (W, 0), (W, EY), (W, H), (0, H), (0, 0)]
    lines = ["begin", 'part.create "NAFEMS T4"', 'sketch.create 1 XY "Plate"']
    lines += [f"sketch.line 2 {f(x1)} {f(y1)} {f(x2)} {f(y2)}" for (x1, y1), (x2, y2) in zip(chain[:-1], chain[1:])]
    lines += [f'feature.extrude 2 {f(T)} "Plate thickness"', "commit", f'save "{lab}"']
    script = lab.with_suffix(".labscript")
    script.write_text("\n".join(lines) + "\n")
    run = subprocess.run([exe, "--script", str(script)], capture_output=True, text=True)
    if run.returncode:
        raise RuntimeError(f"geometry script failed:\n{run.stdout[-1500:]}")
    host = LabHost(exe, lab, "t4", solve_timeout=3600.0)
    host.open_session("NAFEMS T4")
    host.call("draft.create")
    part = host.data("part.list")["items"][0]["id"]
    material = host.call("material.set", name="NAFEMS T4 conductor", density=7800.0)["result_id"]
    host.call("thermal.material.set", material=material, version=1, specific_heat=460, conductivity=52.0, minimum_temperature=200,
              maximum_temperature=500, provenance="NAFEMS T4 constants")
    smat = host.call("structural.material.set", material=material, version=1, young=210e9, poisson=0.3, expansion=1.2e-5,
                     reference_temperature=293.15, provenance="mesh only")["result_id"]
    mesh = host.call("structural.study.set", version=1, type=0, iterations=40000, modes=1, refinement=0, size=size,
                     minimum_size=1e-7, tolerance=1e-10, name="T4 mesh", element_order=2, preconditioner=4, idealization=0)["result_id"]
    region = host.call("structural.region.set", study=mesh, part=part, material=smat, temperature=293.15)["result_id"]
    heat = host.call("thermal_fem.study.set", mesh_study=mesh, version=1, type=0, steps=1, iterations=100000,
                     initial_temperature=293.15, dt=1.0, tolerance=1e-12, source=0, name="NAFEMS T4")["result_id"]
    bc = lambda **k: host.call("thermal_fem.bc.set", study=heat, region=region, selector=1, tolerance=1e-7, flux=0, **k)
    bc(axis=1, coordinate=0.0, type=0, temperature=KELVIN + 100.0, coefficient=0)      # y = 0: 100 C
    bc(axis=0, coordinate=W, type=2, temperature=KELVIN, coefficient=750.0)            # x = 0.6: convection to 0 C
    bc(axis=1, coordinate=H, type=2, temperature=KELVIN, coefficient=750.0)            # y = 1.0: convection to 0 C
    host.call("draft.commit")
    return host, heat


def temperature_at_e(host, result, nodes):
    for i in range(nodes):
        p = host.data("thermal_fem.result.probe", id=result, node=i)
        x, y, _ = p["position_m"]
        if abs(x - W) < 1e-9 and abs(y - EY) < 1e-9:
            return p["temperature_K"] - KELVIN, i
    raise RuntimeError("no node at E")


def main():
    exe = next((a for a in sys.argv[1:] if not a.startswith("--")), str(ROOT / "build/release/labctl"))
    out = ROOT / "build/nafems_t4"
    out.mkdir(parents=True, exist_ok=True)
    rows = []
    for size in [0.1, 0.05] + ([] if "--quick" in sys.argv else [0.025]):
        t = time.time()
        host, heat = build(exe, out, size)
        try:
            result = host.call("thermal_fem.solve", id=heat)["data"]
            nodes = result.get("nodes") or result.get("node_count") or 10**7
            value, node = temperature_at_e(host, result["id"], nodes)
            row = dict(size_m=size, nodes=result.get("nodes"), temperature_E_C=round(value, 4), target_C=TARGET_C,
                       difference_K=round(value - TARGET_C, 5), error_percent=round(100 * (value - TARGET_C) / TARGET_C, 3), node=node, seconds=round(time.time() - t, 1))
        finally:
            host.close()
        rows.append(row)
        print(json.dumps(row), flush=True)
    (out / "nafems_t4.json").write_text(json.dumps(rows, indent=1) + "\n")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
