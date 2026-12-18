#!/usr/bin/env python3
"""Audit of the Shell F2 rejections of a bounded campaign (Phase 20): was every rejected candidate really infeasible?

    python3 tools/autodesign/audit_rejections.py --summary tmp/phase20/campaign/summary.json --out docs/evidence/phase20-rejection-audit.json

Rejected designs never receive a refined solve in the campaign, so they could never show that F2 was wrong. This tool evaluates every F2-rejected
candidate at the reference level of the calibration (shell 2.5 mm, static pair + three modes) and checks, for the quantity that caused the
rejection, that the limit is also violated there. A refined result inside the limit would be a FALSE REJECTION (the cost of the one-sided
bands); the count is reported with the number of audited candidates.
"""
import argparse
import json
import shutil
import threading
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

import problem as P
import screening
from bootstrap import bootstrap
from calibrate_f2 import metrics, private_copy
from evaluator import Evaluator
from labclient import LabHost, LabError, failure_outcome


def audit_one(exe, base, ids, record, limits, slots, compute, workdir, tag):
    out = {"family": record["family"], "label": record["label"], "design": record["design"], "f2_reasons": [r["quantity"] for r in record["promotion"]["reasons"]]}
    try:
        project = private_copy(base, workdir, tag)
        with LabHost(exe, project, "audit", request_timeout=900, solve_timeout=900, compute=compute, gpu_slots=slots) as host:
            ev = Evaluator(host, ids)
            ev._ensure_budget(3)
            ref = metrics(ev, record["design"], "REF")
    except LabError as err:
        out["error"] = f"{failure_outcome(err.code)}: {err}"
        return out
    refined = {"disp_z_m": ref["disp_v"], "nominal_stress_z_Pa": ref["stress_v"], "nominal_stress_y_Pa": ref["stress_l"], "f1_modal_Hz": ref["f1"]}
    rows = {name: {"value": value, "limit": limit, "violated": (value > limit) if upper else (value < limit)}
            for name, value, limit, upper in screening.screened_quantities(refined, record["family"], record["design"], limits)}
    out["refined"] = rows
    out["rejected_quantities_still_violated"] = {q: rows[q]["violated"] for q in out["f2_reasons"]}
    out["false_rejection"] = not any(rows[q]["violated"] for q in out["f2_reasons"]) and not any(row["violated"] for row in rows.values())
    return out


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--exe", default="build/cuda/labctl")
    parser.add_argument("--summary", required=True)
    parser.add_argument("--out", required=True)
    parser.add_argument("--workdir", default="tmp/phase20/audit")
    parser.add_argument("--workers", type=int, default=4)
    parser.add_argument("--compute", default="auto")
    args = parser.parse_args()
    summary = json.loads(Path(args.summary).read_text())
    limits = summary["limits"]
    slots = threading.Semaphore(2)
    work = Path(args.workdir)
    bases = {key: bootstrap(args.exe, P.FAMILIES[key], work / key) for key in ("ibeam", "channel")}
    rejected = [r for r in summary["candidates"] if r.get("stage") == "rejected at F2"]
    with ThreadPoolExecutor(max_workers=args.workers) as pool:
        rows = list(pool.map(lambda item: audit_one(args.exe, bases[item[1]["family"]][1], bases[item[1]["family"]][0], item[1], limits, slots, args.compute,
                                                    work / item[1]["family"] / "copies", f"a{item[0]}"), enumerate(rejected)))
    done = [r for r in rows if "error" not in r]
    result = {"scope": "F2-rejected candidates re-evaluated at the calibration reference (shell 2.5 mm)", "rejected": len(rejected), "audited": len(done),
              "false_rejections": [r["label"] + "/" + r["family"] for r in done if r["false_rejection"]],
              "rejected_quantity_confirmed": sum(all(r["rejected_quantities_still_violated"].values()) for r in done),
              "errors": [r for r in rows if "error" in r], "candidates": rows}
    Path(args.out).parent.mkdir(parents=True, exist_ok=True)
    Path(args.out).write_text(json.dumps(result, indent=1, default=str) + "\n")
    print(json.dumps({k: v for k, v in result.items() if k != "candidates"}, indent=1, default=str))


if __name__ == "__main__":
    main()
