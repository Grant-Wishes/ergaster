#!/usr/bin/env python3
"""Phase 19 timings through the public Engineering API: beam, shell, buckling (CPU versus CUDA), T10 and comparison.

    python3 tools/autodesign/bench_phase19.py --exe build/cuda/labctl --out docs/evidence/phase19-measurements.json

Run it on an otherwise idle machine; every value is wall-clock seconds of one call including assembly, solve,
recovery and (for the device) transfers. Mode-correlation overhead is measured separately by
``build/release/test_mode_tracking --benchmark``.
"""
import argparse
import json
import statistics
import time
from pathlib import Path

from bootstrap import bootstrap
from evaluator import Evaluator, LEVELS
from labclient import LabHost
import problem as P

B = dict(W=51.8963, H=59.7784, tw=1.41402, tf=1.6367)


def varied(index):
    """A new revision each repeat, so no repeat can reuse anything of the previous one (an identical request is also timed once)."""
    return dict(B, tw=B["tw"] + 0.002 * (index + 1))


def timed(function, repeats=3):
    values = []
    for index in range(repeats):
        start = time.perf_counter()
        function(index)
        values.append(time.perf_counter() - start)
    return {"median_s": statistics.median(values), "min_s": min(values), "max_s": max(values), "repeats": repeats}


class Section:
    """A host with its own session allowance (8 sessions of 8 experiments): one section never exhausts the next."""

    def __init__(self, exe, base, ids, name):
        self.host = LabHost(exe, base, f"bench-{name}", request_timeout=1800, solve_timeout=1800, compute="auto")
        self.ids = ids

    def __enter__(self):
        self.host.__enter__()
        self.evaluator = Evaluator(self.host, self.ids)
        return self

    def __exit__(self, *exc):
        try:
            self.host.close_session()
        except Exception:
            pass
        return self.host.__exit__(*exc)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--exe", default="build/cuda/labctl")
    parser.add_argument("--out", required=True)
    parser.add_argument("--workdir", default="tmp/phase19/bench")
    args = parser.parse_args()
    ids, base = bootstrap(args.exe, P.BOX, Path(args.workdir))
    result = {"design": B, "gpu_note": "device idle, FP64", "repeats": "median of 3 unless stated; each repeat is a new revision (tw + 2 um per repeat); an identical request is solved again"}
    with Section(args.exe, base, ids, "evaluate") as sec:
        evaluator = sec.evaluator
        evaluator.evaluate(B, "F1")        # warm: device discovery and first-use costs
        for key in ("F1", "F2", "F3"):
            result[f"evaluate_{key}_static_pair"] = timed(lambda i, key=key: evaluator.evaluate(varied(i), key))
    with Section(args.exe, base, ids, "modal") as sec:
        evaluator = sec.evaluator
        evaluator.evaluate(B, "F1", modal=True)
        result["evaluate_F1_with_modal"] = timed(lambda i: evaluator.evaluate(varied(i), "F1", modal=True))
        result["evaluate_F2_with_modal"] = timed(lambda i: evaluator.evaluate(varied(i), "F2", modal=True), repeats=2)
    with Section(args.exe, base, ids, "solid") as sec:
        sec.evaluator.evaluate(B, "F4")
        start = time.perf_counter()
        sec.evaluator.evaluate(B, "F4")
        result["evaluate_F4_identical_repeat_s"] = time.perf_counter() - start     # same revision again: it is solved again
        result["evaluate_F4_T10_static_pair"] = timed(lambda i: sec.evaluator.evaluate(varied(i), "F4"), repeats=2)
    # Buckling: one study, tracked-mode request sizes, CPU versus CUDA; every pair of solves in its own host.
    buckling = {}
    for size_mm in (10, 5, 2.5):
        for backend in ("cpu", "cuda"):
            with Section(args.exe, base, ids, f"buckling-{size_mm}-{backend}") as sec:
                host, evaluator = sec.host, sec.evaluator
                for modes in (2, 6):
                    evaluator.study_state.clear()
                    host.call("compute.backend.set", compute=backend)
                    host.call("structural.bc.set", id=ids["buckling_clamp"], mask=63)
                    host.call("structural.study.set", id=ids["buckling_study"], size=size_mm / 1000, idealization=2, element_order=2, preconditioner=4, modes=modes)
                    start = time.perf_counter()
                    summary = host.solve(ids["buckling_study"], compute=backend)
                    buckling[f"{size_mm}mm_{backend}_{modes}modes"] = {
                        "wall_s": time.perf_counter() - start, "dofs": summary["dofs"], "iterations": summary["iterations"],
                        "solve_timing": summary.get("timing"), "backend": summary["compute"]["backend"]}
    result["buckling_solve"] = buckling
    # Comparison call on a fresh trio of results.
    with Section(args.exe, base, ids, "compare") as sec:
        host, evaluator = sec.host, sec.evaluator
        trio = {key: evaluator.evaluate(B, key)["result_ids"]["vertical"] for key in ("F1", "F3", "F4")}
        reg = P.certified_regions(B)
        result["fidelity_compare"] = timed(lambda i: host.data(
            "structural.fidelity.compare", beam=trio["F1"], shell=trio["F3"], solid=trio["F4"], axis=2, stress_axis=0,
            section_lo=reg["section"][0], section_hi=reg["section"][1], stress_lo=reg["free_field"][0], stress_hi=reg["free_field"][1]))
        result["region_query"] = timed(lambda i: host.data("structural.result.region", id=trio["F3"], lo=reg["free_field"][0], hi=reg["free_field"][1], axis=0, statistic=3))
    Path(args.out).parent.mkdir(parents=True, exist_ok=True)
    Path(args.out).write_text(json.dumps(result, indent=1) + "\n")
    print(json.dumps({k: (v.get("median_s") if isinstance(v, dict) and "median_s" in v else None) for k, v in result.items() if isinstance(v, dict)}, indent=1))


if __name__ == "__main__":
    main()
