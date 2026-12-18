#!/usr/bin/env python3
"""Phase 23E-A3: how close are adjacent buckling eigenvalues, and what does the cluster-window cap do?

    python3 tools/autodesign/cluster_window_study.py --exe build/cuda/labctl --out tmp/phase23e/gaps.json

For each canonical design and load pattern the lowest ``--modes`` buckling factors are computed at shell sizes ``--sizes-mm`` (the
levels of the certification ladder). Reported per case: the factors, the relative gaps g_i = (l_{i+1} - l_i) / l_i between adjacent
modes, and how many modes lie inside a window w of the lowest factor for w in 1, 2, 5, 10, 25 %. That is the whole content of the
question "5 % or 25 %": the cluster tracker (src/structural/mode_tracking.c, cluster_window) uses the window as the set of modes that
can still be the critical one within the discretization uncertainty of the lowest factor.
"""
import argparse
import json
import shutil
import time
from pathlib import Path

import problem as P
from bootstrap import bootstrap
from evaluator import Evaluator, Fidelity
from labclient import LabHost

DESIGNS = {
    "box_ref": ("box", dict(W=40, H=30, tw=3, tf=3)),
    "box139": ("box", dict(W=25, H=51.4, tw=1.4, tf=1.4)),
    "ibeam_ref": ("ibeam", dict(bf=40, H=40, tw=3, tf=3)),
    "channel_ref": ("channel", dict(bf=30, H=40, tw=3, tf=3)),
}
WINDOWS = (0.01, 0.02, 0.05, 0.10, 0.25)


def spectrum(host, ev, ids, design, lateral, size_mm, modes):
    ev._set_parameters(design)
    level = Fidelity("S", 2, size_mm * 1e-3, 4, "", 2)
    study = ids["buckling_lateral_study" if lateral else "buckling_study"]
    start = time.perf_counter()
    result = ev._solve(study, level, modes=modes)
    factors = host.data("structural.mode.list", id=result["id"])["buckling_factors"]
    return {"size_mm": size_mm, "dofs": result["dofs"], "seconds": time.perf_counter() - start, "factors": factors}


def analyse(entry):
    f = entry["factors"]
    entry["gaps"] = [(f[i + 1] - f[i]) / f[i] for i in range(len(f) - 1)]
    entry["modes_within"] = {f"{w:.2f}": sum(1 for x in f if x <= f[0] * (1 + w) + 1e-12) for w in WINDOWS}
    entry["spectrum_span_relative"] = f[-1] / f[0] - 1
    entry["window_reaches_last_computed"] = {f"{w:.2f}": f[-1] <= f[0] * (1 + w) + 1e-12 for w in WINDOWS}
    return entry


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--exe", default="build/cuda/labctl")
    parser.add_argument("--out", required=True)
    parser.add_argument("--workdir", default="tmp/phase23e/gaps")
    parser.add_argument("--sizes-mm", type=float, nargs="+", default=[5.0, 2.5])
    parser.add_argument("--modes", type=int, default=8)
    parser.add_argument("--designs", nargs="+", default=list(DESIGNS))
    args = parser.parse_args()
    out = {"modes": args.modes, "windows": WINDOWS, "cases": {}}
    work = Path(args.workdir)
    for name in args.designs:
        family, design = DESIGNS[name]
        ids, base = bootstrap(args.exe, P.FAMILIES[family], work / name)
        for lateral in (False, True):
            case = out["cases"].setdefault(f"{name}/{'lateral' if lateral else 'vertical'}", {"family": family, "design_mm": design, "levels": []})
            for size in args.sizes_mm:
                project = work / f"{name}-{int(lateral)}-{size}.lab"
                if project.exists():
                    shutil.rmtree(project)
                shutil.copytree(base, project)
                try:
                    with LabHost(args.exe, project, name, request_timeout=3600, solve_timeout=3600) as host:
                        ev = Evaluator(host, ids)
                        case["levels"].append(analyse(spectrum(host, ev, ids, design, lateral, size, args.modes)))
                except Exception as err:      # a failed level is recorded, never dropped silently
                    case["levels"].append({"size_mm": size, "error": str(err)[:300]})
                print(name, "lateral" if lateral else "vertical", size, case["levels"][-1].get("factors", case["levels"][-1].get("error")), flush=True)
                Path(args.out).parent.mkdir(parents=True, exist_ok=True)
                Path(args.out).write_text(json.dumps(out, indent=1) + "\n")


if __name__ == "__main__":
    main()
