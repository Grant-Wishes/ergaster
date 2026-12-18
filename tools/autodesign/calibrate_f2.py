#!/usr/bin/env python3
"""Calibrate the Shell F2 screening level against the finest static shell level of the certification ladder (Phase 20).

    python3 tools/autodesign/calibrate_f2.py --exe build/cuda/labctl --out docs/evidence/phase20-f2-calibration.json

For each open-section family: a fixed-seed Latin hypercube of feasible designs plus the corners of the design box. For each design F2
(family policy mesh, static pair + modal) and the reference (shell 2.5 mm, static pair + modal) are evaluated on the same revision. The
signed relative errors feed split-conformal one-sided bands (calibration.py). Half of the designs calibrate, the other half audit the bands.
Buckling is NOT calibrated: 10 mm-class elements put three to six elements across a local plate, the coarse level is not the same mode
(Phase 19) and its error is large; a small subset is only measured and reported (--buckling-subset).
"""
import argparse
import itertools
import json
import random
import shutil
import threading
import time
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

import calibration
import policy as POL
import problem as P
from bootstrap import bootstrap
from evaluator import Evaluator
from labclient import LabHost, LabError, failure_outcome
from moo import latin_hypercube

QUANTITIES = ("disp_v", "disp_l", "stress_v", "stress_l", "f1")


def design_set(family, count, seed):
    bounds = family.bounds()
    designs = [family.as_dict(x) for x in latin_hypercube(count, bounds, random.Random(seed))]
    corners = [family.as_dict(c) for c in itertools.product(*[(lo, hi) for lo, hi in bounds])]
    feasible = []
    for design in designs + corners:
        if all(margin >= 0 for _, margin in family.geometry_checks(design)):
            feasible.append(design)
    return feasible


def metrics(evaluator, design, key):
    m = evaluator.evaluate(design, key, modal=False)
    modal = evaluator.modal(evaluator.level_for(design, key), modes=3)
    return {"disp_v": m["disp_z_m"], "disp_l": m["disp_y_m"], "stress_v": m["nominal_stress_z_Pa"], "stress_l": m["nominal_stress_y_Pa"],
            "f1": min(modal["modal_Hz"]), "mass_kg": m["mass_kg"], "mesh_size_m": m["mesh_size_m"], "dofs": m["dofs"], "seconds": m["seconds"]}


def private_copy(base, workdir, tag):
    """A host owns its project directory (a writer lock): parallel evaluations each work on their own copy of the base project."""
    copy = Path(workdir) / f"{tag}.lab"
    if copy.exists():
        shutil.rmtree(copy)
    Path(str(copy) + ".writer.lock").unlink(missing_ok=True)
    shutil.copytree(base, copy)
    return copy


def one(exe, base, ids, design, slots, compute, workdir="tmp/phase20/calibration/copies", tag="d"):
    out = {"design": design}
    try:
        project = private_copy(base, workdir, tag)
        with LabHost(exe, project, f"cal-{ids['family']}", request_timeout=900, solve_timeout=900, compute=compute, gpu_slots=slots) as host:
            ev = Evaluator(host, ids)
            ev._ensure_budget(3)
            out["F2"] = metrics(ev, design, "F2")
            ev._ensure_budget(3)
            out["REF"] = metrics(ev, design, "REF")
    except LabError as err:
        out["error"] = f"{failure_outcome(err.code)}: {err}"
    return out


def buckling_pair(exe, base, ids, design, slots, compute, workdir="tmp/phase20/calibration/copies", tag="b"):
    """Lowest factor of both load patterns at the F2 mesh and at 2.5 mm (single solves, no tracking): measured, never used to reject."""
    out = {"design": design}
    try:
        project = private_copy(base, workdir, tag)
        with LabHost(exe, project, f"calb-{ids['family']}", request_timeout=1800, solve_timeout=1800, compute=compute, gpu_slots=slots) as host:
            ev = Evaluator(host, ids)
            for key in ("F2", "REF"):
                level = ev.level_for(design, key)
                res = {}
                for case, study in (("vertical", "buckling_study"), ("lateral", "buckling_lateral_study")):
                    ev._ensure_budget(2)
                    ev._set_parameters(design)
                    r = ev._solve(ids[study], level, modes=1)
                    res[case] = host.data("structural.mode.list", id=r["id"])["buckling_factors"][0]
                out[key] = res
    except LabError as err:
        out["error"] = f"{failure_outcome(err.code)}: {err}"
    return out


def rounded(value, digits=6):
    """Six significant digits: the committed evidence is for reading, not for bit-exact replay."""
    if isinstance(value, float):
        return float(f"{value:.{digits}g}")
    if isinstance(value, dict):
        return {k: rounded(v, digits) for k, v in value.items()}
    if isinstance(value, list):
        return [rounded(v, digits) for v in value]
    return value


def summarize(rows):
    done = [r for r in rows if "error" not in r]
    errors = {q: [(r["F2"][q] - r["REF"][q]) / r["REF"][q] for r in done] for q in QUANTITIES}
    calib = [r for i, r in enumerate(done) if i % 2 == 0]
    audit = [r for i, r in enumerate(done) if i % 2 == 1]
    cal_errors = {q: [(r["F2"][q] - r["REF"][q]) / r["REF"][q] for r in calib] for q in QUANTITIES}
    aud_errors = {q: [(r["F2"][q] - r["REF"][q]) / r["REF"][q] for r in audit] for q in QUANTITIES}
    full = calibration.bands(errors)
    half = calibration.bands(cal_errors)
    coverage = {q: calibration.audit(aud_errors[q], half[q] if half[q]["pessimism"] is not None else None) for q in QUANTITIES}
    return {"designs": len(rows), "evaluated": len(done), "failed": len(rows) - len(done), "bands": full,
            "audit": {"calibration_designs": len(calib), "audit_designs": len(audit), "coverage_of_half_set_bands": coverage, "half_set_bands": half}}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--exe", default="build/cuda/labctl")
    parser.add_argument("--out", required=True)
    parser.add_argument("--workdir", default="tmp/phase20/calibration")
    parser.add_argument("--count", type=int, default=30, help="Latin hypercube designs per family (plus the feasible corners)")
    parser.add_argument("--seed", type=int, default=20)
    parser.add_argument("--workers", type=int, default=4)
    parser.add_argument("--gpu-slots", type=int, default=2)
    parser.add_argument("--compute", default="auto")
    parser.add_argument("--buckling-subset", type=int, default=6)
    parser.add_argument("--families", default="ibeam,channel")
    parser.add_argument("--from-json", default=None, help="re-summarize the rows of an earlier run (no solves): the statistics are a pure function of the rows")
    args = parser.parse_args()
    if args.from_json:
        data = json.loads(Path(args.from_json).read_text())
        for fam in data["families"].values():
            fam["summary"] = summarize(fam["rows"])
        Path(args.out).parent.mkdir(parents=True, exist_ok=True)
        Path(args.out).write_text(json.dumps(rounded(data), indent=1) + "\n")
        return
    slots = threading.Semaphore(args.gpu_slots)
    work = Path(args.workdir)
    result = {"scope": "Shell F2 (family policy mesh) against the finest static shell level of the certification ladder, 2.5 mm",
              "alpha": 0.1, "seed": args.seed, "reference": "shell 2.5 mm", "families": {}}
    started = time.monotonic()
    for key in args.families.split(","):
        family = P.FAMILIES[key]
        ids, base = bootstrap(args.exe, family, work / key)
        designs = design_set(family, args.count, args.seed)
        with ThreadPoolExecutor(max_workers=args.workers) as pool:
            rows = list(pool.map(lambda item: one(args.exe, base, ids, item[1], slots, args.compute, work / key / "copies", f"d{item[0]}"), enumerate(designs)))
        subset = designs[:args.buckling_subset]
        with ThreadPoolExecutor(max_workers=args.workers) as pool:
            buck = list(pool.map(lambda item: buckling_pair(args.exe, base, ids, item[1], slots, args.compute, work / key / "copies", f"b{item[0]}"), enumerate(subset)))
        errors = []
        for b in buck:
            if "error" in b:
                continue
            for case in ("vertical", "lateral"):
                errors.append((b["F2"][case] - b["REF"][case]) / b["REF"][case])
        result["families"][key] = {"policy": {"beam_role": POL.policy_for(key).beam_role, "screening": POL.policy_for(key).screening_level},
                                   "summary": summarize(rows), "rows": rows,
                                   "buckling_measured": {"note": "single-solve lowest factor, F2 mesh against 2.5 mm; coarse levels may follow a different mode; reported, never used to reject",
                                                         "rows": buck, "signed_relative_error_F2_minus_REF": errors}}
        print(key, json.dumps({q: {k: v for k, v in b.items() if k in ("n", "pessimism", "optimism", "max", "min")} for q, b in result["families"][key]["summary"]["bands"].items()}), flush=True)
    result["wall_seconds"] = time.monotonic() - started
    Path(args.out).parent.mkdir(parents=True, exist_ok=True)
    Path(args.out).write_text(json.dumps(rounded(result), indent=1) + "\n")


if __name__ == "__main__":
    main()
