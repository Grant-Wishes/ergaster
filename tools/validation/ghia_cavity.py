#!/usr/bin/env python3
"""Lid-driven cavity at Re = 400 and 1000 against Ghia, Ghia & Shin (1982), with the 2D laminar CFD through the Engineering API.

Reference: U. Ghia, K.N. Ghia, C.T. Shin, J. Comput. Phys. 48 (1982) 387-411, Table I (u on the vertical centreline), Table II
(v on the horizontal centreline) and the primary-vortex table, read from a scan of the paper and checked digit by digit
against two independent transcriptions (tests/fixtures/cfd-ghia-re400-1000.csv). Their solution is second order on a
129 x 129 grid (the Re = 400 vortex on 257 x 257).

Unit square, lid u = 1 on the top face, no-slip elsewhere, rho = 1, mu = 1/Re. Minmod advection. The run continues in chunks
of simulated time until the largest velocity change over the last chunk is below the steady limit (or a time cap).
The comparison uses the solver's own staggered faces: with an even grid the vertical centreline x = 0.5 carries u faces and the
horizontal one y = 0.5 carries v faces, so only a linear interpolation along the line is needed (the walls and the lid close
it). The stream function is the discrete one of the MAC grid, psi(x_i, y_j) = sum of u dy from the bottom wall; its minimum,
refined by a quadratic fit, is the primary vortex.
Usage: python3 tools/validation/ghia_cavity.py [build/release/labctl] [--re=400|1000] [--n=64,128] [--quick]"""
import json
import shutil
import struct
import subprocess
import sys
import time
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "tools/autodesign"))
from labclient import LabHost  # noqa: E402

REFERENCE = ROOT / "tests/fixtures/cfd-ghia-re400-1000.csv"
VORTEX = {400: (0.5547, 0.6055, -0.113909), 1000: (0.5313, 0.5625, -0.117929)}
SUSPECT = {(400, "v", 0.9063)}      # printed in the paper but off its neighbours' trend; reported, not scored
CHUNK_TIME = {400: 10.0, 1000: 10.0}
TIME_CAP = {400: 80.0, 1000: 150.0}
STEADY = 1e-4                        # largest face-velocity change over one chunk (10 s of simulated time), m/s


def reference():
    rows = {}
    for line in REFERENCE.read_text().splitlines():
        if line.startswith("#") or not line.strip():
            continue
        re_, kind, coordinate, value = line.split(",")
        rows.setdefault(int(re_), []).append((kind, float(coordinate), float(value)))
    return rows


def fields(path):
    """(nx, ny, u, v) from a stored CFD result (fields.bin, LABCFD03): padded (nx+2) x (ny+2) arrays, pitch nx+2."""
    b = Path(path).read_bytes()
    assert b[:8] == b"LABCFD03"
    h = struct.unpack_from("<10Q", b, 8)
    nx, ny, size, samples, nz = h[4], h[5], h[6], h[7], h[8]
    assert nz == 0 and size == (nx + 2) * (ny + 2)
    at = 8 + 80 + 27 * 8 + 5 * 8 + 40 * samples
    vals = struct.unpack_from(f"<{4 * size}d", b, at)
    u = vals[1::4]
    v = vals[2::4]
    return nx, ny, u, v


def centrelines(nx, ny, u, v):
    """u(y) on x = 0.5 and v(x) on y = 0.5 from the staggered faces, closed by the walls and the lid."""
    p = nx + 2
    dx, dy = 1.0 / nx, 1.0 / ny
    I, J = nx // 2, ny // 2
    uy = [(0.0, 0.0)] + [((j - 0.5) * dy, u[j * p + I]) for j in range(1, ny + 1)] + [(1.0, 1.0)]
    vx = [(0.0, 0.0)] + [((i - 0.5) * dx, v[J * p + i]) for i in range(1, nx + 1)] + [(1.0, 0.0)]
    return uy, vx


def interpolate(line, s):
    for (a, fa), (b, fb) in zip(line[:-1], line[1:]):
        if a <= s <= b:
            return fa + (fb - fa) * (s - a) / (b - a)
    raise ValueError(s)


def vortex(nx, ny, u):
    """Minimum of the discrete stream function on the cell corners, refined by a quadratic fit in x and y."""
    p, dy = nx + 2, 1.0 / ny
    psi = [[0.0] * (ny + 1) for _ in range(nx + 1)]
    for i in range(1, nx):
        s = 0.0
        for j in range(1, ny + 1):
            s += u[j * p + i] * dy
            psi[i][j] = s
    value, i, j = min((psi[i][j], i, j) for i in range(1, nx) for j in range(1, ny))
    def fit(fm, f0, fp):
        d = fm - 2 * f0 + fp
        return 0.0 if d <= 0 else 0.5 * (fm - fp) / d
    ox = fit(psi[i - 1][j], value, psi[i + 1][j])
    oy = fit(psi[i][j - 1], value, psi[i][j + 1])
    return (i + ox) / nx, (j + oy) / ny, value


def project(exe, out, re_, n):
    lab = out / f"cavity-re{re_}-n{n}.lab"
    if lab.exists():
        shutil.rmtree(lab)
    script = lab.with_suffix(".labscript")
    script.write_text(f'begin\npart.create "Lid-driven cavity"\ncommit\nsave "{lab}"\n')
    run = subprocess.run([exe, "--script", str(script)], capture_output=True, text=True)
    if run.returncode:
        raise RuntimeError(f"project script failed:\n{run.stdout[-1500:]}")
    return lab


def solve(exe, out, re_, n):
    lab = project(exe, out, re_, n)
    host = LabHost(exe, lab, "cavity", request_timeout=600.0, max_experiments=24)
    try:
        host.open_session(f"Ghia cavity Re {re_}", timeout=86400)
        host.call("draft.create")
        medium = host.call("fluid.medium.set", version=1, density=1.0, viscosity=1.0 / re_, specific_heat=1.0, conductivity=1e-3,
                           temperature=300.0, name=f"Cavity fluid Re {re_}", provenance="Ghia et al. 1982: U = L = rho = 1")["result_id"]
        h = 1.0 / n
        dt = 0.8 / (1.0 / h + 4.0 / (re_ * h * h))      # inside the combined advective + diffusive limit
        study = host.call("fluid.study.set", version=1, medium=medium, nx=n, ny=n, width=1.0, height=1.0, depth=1.0, dt=dt,
                          tolerance=1e-10, iterations=100000, temperature=300.0, advection=1, flow_model=0,
                          name=f"Cavity Re {re_} {n}x{n}")["result_id"]
        host.call("fluid.bc.set", study=study, face=3, type=0, u=1.0, thermal=0, temperature=300.0)
        host.call("draft.commit")
        steps = int(round(CHUNK_TIME[re_] / dt))
        result, history, previous = None, [], None
        t0 = time.time()
        while True:
            args = dict(id=study, steps=steps) | (dict(initial_result=result) if result else {})
            summary = host.call("fluid.cfd.run", _timeout=6 * 3600, **args)["data"]
            result = summary["id"]
            stored = host.data("fluid.result.store", id=result)["directory"]
            path = next(p for p in (lab.parent / stored, lab / stored) if p.exists())
            nx, ny, u, v = fields(path / "fields.bin")
            change = None if previous is None else max(max(abs(a - b) for a, b in zip(u, previous[0])),
                                                       max(abs(a - b) for a, b in zip(v, previous[1])))
            previous = (u, v)
            steps = max(1, int(round(CHUNK_TIME[re_] / summary["actual_dt_s"])))   # the solver's own stable step sets the chunk
            history.append(dict(time=round(summary["time_s"], 3), steps=summary["steps"], dt=summary["actual_dt_s"],
                                change=change, divergence=summary["divergence_s_inv"], seconds=round(time.time() - t0)))
            print(json.dumps(dict(re=re_, n=n, **history[-1])), flush=True)
            if (change is not None and change < STEADY) or summary["time_s"] >= TIME_CAP[re_] - 1e-9:
                return nx, ny, u, v, summary, history
    finally:
        host.close()


def compare(re_, nx, ny, u, v, refs):
    uy, vx = centrelines(nx, ny, u, v)
    points, scored = [], []
    for kind, s, value in refs:
        if s in (0.0, 1.0):
            continue
        got = interpolate(uy if kind == "u" else vx, s)
        suspect = (re_, kind, s) in SUSPECT
        points.append(dict(kind=kind, at=s, ghia=value, lab=round(got, 5), error=round(got - value, 5), suspect=suspect))
        if not suspect:
            scored.append(got - value)
    rms = (sum(e * e for e in scored) / len(scored)) ** 0.5
    xc, yc, psi = vortex(nx, ny, u)
    gx, gy, gpsi = VORTEX[re_]
    return dict(points=points, rms=round(rms, 5), max_error=round(max(abs(e) for e in scored), 5), scored=len(scored),
                vortex=dict(x=round(xc, 4), y=round(yc, 4), psi=round(psi, 6), ghia_x=gx, ghia_y=gy, ghia_psi=gpsi,
                            distance=round(((xc - gx) ** 2 + (yc - gy) ** 2) ** 0.5, 4),
                            psi_error_percent=round(100 * (psi - gpsi) / abs(gpsi), 2)))


def main():
    exe = next((a for a in sys.argv[1:] if not a.startswith("--")), str(ROOT / "build/release/labctl"))
    opt = dict(a[2:].split("=", 1) for a in sys.argv[1:] if a.startswith("--") and "=" in a)
    res = [int(x) for x in opt.get("re", "400,1000").split(",")]
    grids = [int(x) for x in opt.get("n", "32" if "--quick" in sys.argv else "64,128").split(",")]
    out = ROOT / "build/ghia_cavity"
    out.mkdir(parents=True, exist_ok=True)
    refs = reference()
    rows = []
    for re_ in res:
        for n in grids:
            nx, ny, u, v, summary, history = solve(exe, out, re_, n)
            row = dict(re=re_, n=n, time_s=round(summary["time_s"], 2), steps=summary["steps"], steady_change=history[-1]["change"],
                       divergence=summary["divergence_s_inv"], seconds=history[-1]["seconds"], **compare(re_, nx, ny, u, v, refs[re_]))
            rows.append(row)
            print(json.dumps({k: row[k] for k in row if k != "points"}), flush=True)
            (out / "ghia_cavity.json").write_text(json.dumps(rows, indent=1) + "\n")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
