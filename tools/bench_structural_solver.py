#!/usr/bin/env python3
"""Bounded A/B/C structural regression through Engineering API v2. No optimization."""
import argparse
import json
import shutil
import sys
import time
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "tools/autodesign"))
from bootstrap import bootstrap
from evaluator import Evaluator, Fidelity, LEVELS
from labclient import LabHost, LabError
import problem as P


def run(exe, directory, case, backend="auto", level="F3", policy=4, modal=False, timeout=120):
    fixtures = json.loads((ROOT / "tests/fixtures/structural_solver_cases.json").read_text())
    directory = Path(directory)
    directory.mkdir(parents=True, exist_ok=True)
    ids, base = bootstrap(str(exe), P.BOX, directory / "base")
    project = directory / f"{case}-{backend}-{level}.lab"
    shutil.copytree(base, project, dirs_exist_ok=True)
    host = LabHost(str(exe), project)
    record = dict(case=case, backend_requested=backend, level=level, policy=policy,
                  design=fixtures["cases"][case], modal=modal, results={})
    try:
        evaluator = Evaluator(host, ids)
        start = time.perf_counter()
        evaluator._set_parameters(record["design"])
        record["parameter_seconds"] = time.perf_counter() - start
        start = time.perf_counter()
        host.call("compute.backend.set", compute=backend)
        record["backend_discovery_seconds"] = time.perf_counter() - start
        fidelity = Fidelity(level, 2, LEVELS[level].size_m, policy)
        start = time.perf_counter()
        for kind in (["modal"] if modal else ["static", "lateral"]):
            study = ids[kind + "_study"]
            evaluator._configure(study, fidelity, 3 if modal else None)
            host.call("structural.study.set", id=study, iterations=40000, tolerance=1e-8)
            tick = time.perf_counter()
            result = host.solve(study, timeout=timeout)
            result["wall_seconds"] = time.perf_counter() - tick
            if modal:
                result["eigenpairs"] = host.data("structural.mode.list", id=result["id"])
            record["results"][kind] = result
        record["candidate_seconds"] = time.perf_counter() - start
        record["ok"] = True
    except LabError as error:
        record.update(ok=False, error=error.code, message=str(error))
    finally:
        try:
            status = Path(f"/proc/{host.proc.pid}/status").read_text()
            record["peak_rss_kib"] = next(int(line.split()[1]) for line in status.splitlines() if line.startswith("VmHWM:"))
        except (OSError, StopIteration):
            record["peak_rss_kib"] = None
        host.close()
    return record


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--exe", default="build/cuda/labctl")
    parser.add_argument("--out", default="build/phase17/workloads")
    parser.add_argument("--cases", default="A,B,C")
    parser.add_argument("--backend", choices=["cpu", "cuda", "auto"], default="auto")
    parser.add_argument("--level", choices=list(LEVELS), default="F3")
    parser.add_argument("--policy", type=int, choices=range(5), default=4)
    parser.add_argument("--modal", action="store_true")
    args = parser.parse_args()
    records = [run(args.exe, args.out, case, args.backend, args.level, args.policy, args.modal)
               for case in args.cases.split(",")]
    output = Path(args.out) / "results.json"
    output.write_text(json.dumps(records, indent=2) + "\n")
    for r in records:
        print(r["case"], r["backend_requested"], r["ok"], r.get("candidate_seconds"),
              [(k, v["iterations"], v["residual"], v.get("solver", {}).get("reused"))
               for k, v in r["results"].items()], flush=True)
    return 0 if all(r["ok"] for r in records) else 1


if __name__ == "__main__":
    raise SystemExit(main())
