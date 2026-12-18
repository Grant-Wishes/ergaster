#!/usr/bin/env python3
"""Cross-platform numerical reference for the Mac cycle (CPU only): measure on one machine, compare two measurements.

    python3 tools/mac_cycle_numeric.py measure --build build/release --out tmp/mac_cycle/numeric-mac.json [--root DIR] [--sections gates,demo,arc_csv]
    python3 tools/mac_cycle_numeric.py compare MAC.json DGX.json [--rel 1e-9] [--markdown table.md]

`measure` writes every number with full precision (the API returns shortest round-trip doubles):

  gates    the global gates of the Box box-85b1431c (W 25, H 51.4, tw = tf = 1.4 mm, 139.104 g) at the shell levels F2 (10 mm) and F3 (5 mm): the static pair
           (section displacement, nominal support stress, mass), the modal frequencies and the buckling factors of both load patterns, through the same
           Evaluator the AutoDesign certification uses;
  demo     the nine studies of examples/nonlinear-arc-length-demo.lab solved on the CPU: critical points (type, load factor, bracket, tests, eigenvalues),
           branches, terminations, the last point of every branch, the three linear buckling factors;
  arc_csv  the curves that tests/test_arc_length writes with ARC_CSV_DIR (C1 strip, C2 imperfect strip, C4 arc-length refinement): %.17g per increment.

`compare` flattens both files and reports, per quantity, the relative difference (|a-b| / max(|a|,|b|)): 1e-9 for physical quantities, EXACT for integers and
strings (inertia, counts of critical points, DOF, element counts, mesh hashes). Exit code 1 when something is outside its tolerance.
"""
import argparse
import csv
import json
import math
import os
import platform
import shutil
import subprocess
import sys
import tempfile
import time
from pathlib import Path


def flatten(value, prefix=""):
    out = {}
    if isinstance(value, dict):
        for key, item in value.items():
            out.update(flatten(item, f"{prefix}.{key}" if prefix else str(key)))
    elif isinstance(value, list):
        for index, item in enumerate(value):
            out.update(flatten(item, f"{prefix}[{index}]"))
    else:
        out[prefix] = value
    return out


SKIP = ("seconds", "timing", "elapsed", "_ms", "wall", "time_s", "solve_time", "assembly", "linear_s", "constitutive", "contact_s", "path", "token", "session")


def keep(key):
    low = key.lower()
    return not any(part in low for part in SKIP)


def measure_gates(root, build, out, results):
    sys.path.insert(0, str(root / "tools" / "autodesign"))
    from bootstrap import bootstrap            # noqa: E402
    from evaluator import Evaluator, LEVELS    # noqa: E402
    from labclient import LabHost              # noqa: E402
    import problem as P                        # noqa: E402
    exe = str((root / build / "labctl").resolve())
    design = dict(W=25, H=51.4, tw=1.4, tf=1.4)
    ids, base = bootstrap(exe, P.FAMILIES["box"], out / "gates-base")
    case = out / "gates-case.lab"
    shutil.rmtree(case, ignore_errors=True)
    shutil.copytree(base, case)
    gates = {}
    host = LabHost(exe, case, "gates", compute="cpu", request_timeout=600, solve_timeout=900)
    try:
        ev = Evaluator(host, ids)
        for level in ("F2", "F3"):
            m = ev.evaluate(design, level, modal=True)
            b = ev.buckling(level)
            gates[level] = dict(
                mass_kg=m["mass_kg"], disp_z_m=m["disp_z_m"], disp_y_m=m["disp_y_m"],
                nominal_stress_z_Pa=m["nominal_stress_z_Pa"], nominal_stress_y_Pa=m["nominal_stress_y_Pa"],
                raw_peak_vm_z_Pa=m["raw_peak_vm_z_Pa"], raw_peak_vm_y_Pa=m["raw_peak_vm_y_Pa"],
                f_rayleigh_z_Hz=m["f_rayleigh_z_Hz"], f_rayleigh_y_Hz=m["f_rayleigh_y_Hz"], modal_Hz=m["modal_Hz"],
                buckling_factors=[c["factor"] for c in b["cases"]], buckling_residuals=[c["residual"] for c in b["cases"]],
                nodes=m["nodes"], dofs=m["dofs"], elements=m["elements"], mesh_hash=m["mesh_hash"],
                residual=m["residual"], equilibrium=m["equilibrium"], modal_residual=m["modal_residual"])
    finally:
        host.close()
    results["gates"] = gates


def collect_arc(host, study, title):
    result = host.data("structural.solve", id=study, compute="cpu")
    nonlinear = result.get("nonlinear", {})
    arc = nonlinear.get("arc_length") or {}
    pages, offset = [], 0
    while True:
        page = host.data("structural.curve", id=result["id"], offset=offset, limit=64)
        pages += page["increments"]
        offset = page["next"]
        if offset >= page["total"]:
            break
    accepted = [v for v in pages if v["accepted"]]
    last = {}
    for v in accepted:
        last[v.get("branch", 0)] = v
    return dict(title=title, complete=result.get("complete"), termination=result.get("termination"), nodes=result.get("nodes"),
                dofs=result.get("dofs"), elements=result.get("elements"), maximum_displacement_m=result.get("maximum_displacement_m"),
                mass_kg=result.get("mass_kg"), increments=len(pages), accepted=len(accepted),
                stability=nonlinear.get("stability", {}).get("summary"), unstable_increments=nonlinear.get("stability", {}).get("unstable_increments"),
                critical_points=arc.get("critical_points", []), branches=arc.get("branches", []),
                critical_point_count=arc.get("critical_point_count"), final_branch=arc.get("final_branch"),
                last_per_branch={str(k): v for k, v in last.items()},
                first_increments=accepted[:3])


def measure_demo(root, build, out, results):
    sys.path.insert(0, str(root / "tools" / "autodesign"))
    from labclient import LabHost              # noqa: E402
    exe = str((root / build / "labctl").resolve())
    project = out / "demo-case.lab"
    shutil.rmtree(project, ignore_errors=True)
    shutil.copytree(root / "examples" / "nonlinear-arc-length-demo.lab", project)
    demo = {}
    with LabHost(exe, project, "numeric-demo", compute="cpu", solve_timeout=900) as host:
        host.open_session("Cross-platform numerical reference: the demo project")
        host.call("draft.create")
        studies = {item["name"]: item["id"] for item in host.data("structural.study.list")["items"]}
        arcs = [t for t in studies if "arc length" in t or "Strip imperfect" in t]
        for index, title in enumerate(arcs):
            if index and index % 3 == 0:          # eight experiments per session: renew
                host.call("draft.discard")
                host.open_session("Cross-platform numerical reference: the demo project, next batch")
                host.call("draft.create")
            demo[title] = collect_arc(host, studies[title], title)
        host.call("draft.discard")
        host.open_session("Cross-platform numerical reference: linear buckling factors")
        host.call("draft.create")
        for title, study in studies.items():
            if "linear buckling" in title:
                solved = host.data("structural.solve", id=study, compute="cpu")
                modes = host.data("structural.mode.list", id=solved["id"])
                demo[title] = dict(title=title, buckling_factors=modes["buckling_factors"], eigen_residuals=modes.get("eigen_residuals"),
                                   nodes=solved.get("nodes"), dofs=solved.get("dofs"), elements=solved.get("elements"))
        host.call("draft.discard")
    results["demo"] = demo


def measure_arc_csv(root, build, out, results):
    binary = (root / build / "test_arc_length").resolve()
    folder = out / "arc_csv"
    shutil.rmtree(folder, ignore_errors=True)
    folder.mkdir(parents=True)
    curves = {}
    env = dict(os.environ, ARC_CSV_DIR=str(folder), TMPDIR=str(root / "tmp"))
    for mode in ("c1", "c2", "c4"):
        subprocess.run([str(binary), mode], cwd=root, env=env, check=True, stdout=subprocess.DEVNULL)
    for path in sorted(folder.glob("*.csv")):
        rows = list(csv.reader(path.open()))
        header = rows[0]
        curves[path.stem] = [{name: (float(cell) if _is_number(cell) else cell) for name, cell in zip(header, row)} for row in rows[1:]]
    results["arc_csv"] = curves


def _is_number(text):
    try:
        float(text)
        return True
    except ValueError:
        return False


def measure(args):
    root = Path(args.root).resolve()
    out = Path(args.out).resolve()
    out.parent.mkdir(parents=True, exist_ok=True)
    scratch = out.parent / (out.stem + "-work")
    scratch.mkdir(parents=True, exist_ok=True)
    os.environ.setdefault("TMPDIR", str(root / "tmp"))
    os.environ.setdefault("LAB_STATE_DIR", str(scratch / "state"))
    os.environ.setdefault("LAB_RESOURCE_DIR", str(root))
    results = dict(host=dict(system=platform.system(), machine=platform.machine(), python=platform.python_version()),
                   commit=subprocess.run(["git", "rev-parse", "HEAD"], cwd=root, capture_output=True, text=True).stdout.strip() or "(archive copy)")
    timings = {}
    for name in args.sections.split(","):
        start = time.monotonic()
        try:
            {"gates": measure_gates, "demo": measure_demo, "arc_csv": measure_arc_csv}[name](root, args.build, scratch, results)
        except Exception as error:     # a failed section is recorded, never silently dropped
            results[name] = dict(ERROR=f"{type(error).__name__}: {error}")
        timings[name] = time.monotonic() - start
        print(f"{name}: {timings[name]:.1f} s", flush=True)
    results["timings_s"] = timings
    out.write_text(json.dumps(results, indent=1) + "\n")
    print("written", out)


RESIDUAL_KEYS = ("residual",)           # convergence residuals: bounded by the solver tolerances (force 1e-7, displacement 1e-8, eigen 1e-6), not physical quantities
SOLVER_TOLERANCE_KEYS = ("step_jump", "dlambda_ds")   # per-step evidence of the last Newton-converged increment: it carries the convergence tolerance of the increment


def classify(a, b, rel, key=""):
    low = key.lower()
    if isinstance(a, (int, float)) and isinstance(b, (int, float)) and not isinstance(a, bool) and not isinstance(b, bool) and a != b:
        if any(part in low for part in RESIDUAL_KEYS) and abs(a) < 1e-6 and abs(b) < 1e-6:
            return "RESIDUAL", abs(a - b) / max(abs(a), abs(b))
        if low.endswith(SOLVER_TOLERANCE_KEYS) and abs(a - b) / max(abs(a), abs(b)) <= 1e-6:
            return "SOLVER_TOL", abs(a - b) / max(abs(a), abs(b))
    if isinstance(a, bool) or isinstance(b, bool) or isinstance(a, str) or isinstance(b, str) or a is None or b is None:
        return ("EQUAL", 0.0) if a == b else ("DIFFERS", math.inf)
    if isinstance(a, int) and isinstance(b, int):
        return ("EQUAL", 0.0) if a == b else ("DIFFERS", abs(a - b) / max(abs(a), abs(b), 1))
    a, b = float(a), float(b)
    if a == b:
        return "EQUAL", 0.0
    diff = abs(a - b) / max(abs(a), abs(b))
    return ("CLOSE" if diff <= rel else "DIFFERS"), diff


def compare(args):
    first = flatten(json.loads(Path(args.first).read_text()))
    second = flatten(json.loads(Path(args.second).read_text()))
    rows, only = [], []
    for key in sorted(set(first) | set(second)):
        if not keep(key) or key.startswith(("host", "commit", "timings_s")):
            continue
        if key not in first or key not in second:
            only.append((key, "first" if key in first else "second"))
            continue
        verdict, diff = classify(first[key], second[key], args.rel, key)
        rows.append((key, first[key], second[key], verdict, diff))
    counts = {}
    for row in rows:
        counts[row[3]] = counts.get(row[3], 0) + 1
    print(f"quantities compared: {len(rows)}  " + "  ".join(f"{k} {v}" for k, v in sorted(counts.items())) + f"  only-in-one {len(only)}")
    worst = sorted((r for r in rows if r[3] in ("CLOSE", "DIFFERS", "SOLVER_TOL")), key=lambda r: -r[4])[: args.show]
    for key, a, b, verdict, diff in worst:
        print(f"  {verdict:7s} rel {diff:.3e}  {key}: {a} <-> {b}")
    for key, side in only[:40]:
        print(f"  only in {side}: {key}")
    if args.markdown:
        with open(args.markdown, "w") as handle:
            handle.write("| quantity | first | second | relative difference | verdict |\n|---|---:|---:|---:|---|\n")
            for key, a, b, verdict, diff in sorted(rows, key=lambda r: (-r[4], r[0])):
                if verdict != "EQUAL" or args.all:
                    handle.write(f"| `{key}` | {a} | {b} | {diff:.3e} | {verdict} |\n")
    return 1 if counts.get("DIFFERS") or only else 0


def main():
    parser = argparse.ArgumentParser()
    sub = parser.add_subparsers(dest="command", required=True)
    m = sub.add_parser("measure")
    m.add_argument("--root", default=str(Path(__file__).resolve().parents[1]))
    m.add_argument("--build", default="build/release")
    m.add_argument("--out", required=True)
    m.add_argument("--sections", default="gates,demo,arc_csv")
    c = sub.add_parser("compare")
    c.add_argument("first")
    c.add_argument("second")
    c.add_argument("--rel", type=float, default=1e-9)
    c.add_argument("--show", type=int, default=60)
    c.add_argument("--markdown")
    c.add_argument("--all", action="store_true")
    args = parser.parse_args()
    sys.exit(measure(args) if args.command == "measure" else compare(args))


if __name__ == "__main__":
    main()
