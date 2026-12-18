#!/usr/bin/env python3
"""Phase 23E-A3: one tracked buckling ladder through the certification path with a given labctl (used with two builds that differ only in
the cap of the cluster window: 25 % as in the code, 5 % as in the Phase 19 text of BUCKLING_VERIFICATION.md).

    python3 tools/autodesign/cluster_window_ladder.py --exe tmp/phase23e/build-cap25/labctl --family channel \
        --design '{"bf":..,"H":..,"tw":..,"tf":..}' --start 0.01 --levels 4 [--lateral] --out tmp/phase23e/ladder-cap25.json
"""
import argparse
import json
from pathlib import Path

import evidence
import problem as P
from bootstrap import bootstrap


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--exe", required=True)
    parser.add_argument("--family", required=True, choices=sorted(P.FAMILIES))
    parser.add_argument("--design", required=True, help="JSON, millimetres")
    parser.add_argument("--start", type=float, required=True, help="coarsest shell size, metres")
    parser.add_argument("--levels", type=int, default=4)
    parser.add_argument("--lateral", action="store_true")
    parser.add_argument("--out", required=True)
    parser.add_argument("--workdir", default="tmp/phase23e/ladders")
    args = parser.parse_args()
    design = json.loads(args.design)
    work = Path(args.workdir) / Path(args.out).stem
    ids, base = bootstrap(args.exe, P.FAMILIES[args.family], work / "base")
    record = evidence.run_study(args.exe, base, ids, design, "buckling", work, Path(args.out).stem, initial=args.start, levels=args.levels, ratio=2,
                                relative_tolerance=.03, timeout=3600, compute="auto", idealization=2, lateral=args.lateral)
    tracking = record.get("evidence", {}).get("mode_tracking", {})
    summary = {"exe": args.exe, "design": design, "lateral": args.lateral, "ok": record.get("ok"), "error": record.get("error"),
               "status": tracking.get("status"), "cluster": tracking.get("cluster"), "minimum_mac": tracking.get("minimum_mac"),
               "values": [l.get("value") for l in record.get("evidence", {}).get("levels", [])],
               "lowest": [l.get("mode", {}).get("lowest_value") for l in record.get("evidence", {}).get("levels", [])],
               "cluster_size": [l.get("mode", {}).get("cluster_size") for l in record.get("evidence", {}).get("levels", [])],
               "evidence_verified": record.get("evidence", {}).get("evidence_verified"), "record": record}
    Path(args.out).parent.mkdir(parents=True, exist_ok=True)
    Path(args.out).write_text(json.dumps(summary, indent=1, default=str) + "\n")
    print(json.dumps({k: v for k, v in summary.items() if k != "record"}, default=str))


if __name__ == "__main__":
    main()
