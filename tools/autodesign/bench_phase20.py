#!/usr/bin/env python3
"""Phase 20 timings through the public Engineering API for the open-section fidelity ladder.

    python3 tools/autodesign/bench_phase20.py --exe build/cuda/labctl --out docs/evidence/phase20-measurements.json

Run it on an otherwise idle machine; every value is wall-clock seconds of one call including assembly, solve, recovery and (for the device) transfers.
Per family (I reference 40 x 40 x 3 x 3 mm and channel reference 30 x 40 x 3 x 3 mm, L = 250 mm, 1000 N):

  beam advisory   F1 static pair, F1 pair + modal (4 modes)
  Shell F2        the family mesh: static pair, static pair + 3 modes
  refined Shell   F3 (5 mm) static pair, static pair + 4 modes
  buckling        one load pattern at 10 / 5 / 2.5 mm, 6 coarse modes and 4 finest-level modes, CPU against CUDA
  correlation     lab_mode_track on the sampled modes of the real levels (cluster capture + principal angles), measured as part of
                  ``build/<mode>/test_mode_tracking --benchmark``
  selective T10   F4 static pair and the classified comparison with modal pairing
"""
import argparse
import json
import statistics
import time
from pathlib import Path

import problem as P
from bootstrap import bootstrap
from evaluator import Evaluator, LEVELS
from labclient import LabHost

DESIGNS = {"ibeam": dict(bf=40, H=40, tw=3, tf=3), "channel": dict(bf=30, H=40, tw=3, tf=3)}


def varied(design, index):
    """A new revision at every repeat so that no repeat can reuse anything of the previous one."""
    return dict(design, tw=design["tw"] + 0.002 * (index + 1))


def timed(function, repeats=3):
    values = []
    for index in range(repeats):
        start = time.perf_counter()
        function(index)
        values.append(time.perf_counter() - start)
    return {"median_s": statistics.median(values), "min_s": min(values), "max_s": max(values), "repeats": repeats}


class Section:
    """A host with its own session allowance: one section never exhausts the next."""

    def __init__(self, exe, base, ids, name, compute="auto"):
        self.host = LabHost(exe, base, f"bench20-{name}", request_timeout=1800, solve_timeout=1800, compute=compute)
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


def modal_pair(evaluator, design, key, modes):
    evaluator._ensure_budget(3)
    evaluator.evaluate(design, key)
    evaluator.modal(evaluator.level_for(design, key), modes=modes)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--exe", default="build/cuda/labctl")
    parser.add_argument("--out", required=True)
    parser.add_argument("--workdir", default="tmp/phase20/bench")
    args = parser.parse_args()
    result = {"gpu_note": "device idle, FP64", "repeats": "median of 3 unless stated; every repeat is a new revision (tw + 2 um per repeat)", "families": {}}
    for key, design in DESIGNS.items():
        ids, base = bootstrap(args.exe, P.FAMILIES[key], Path(args.workdir) / key)
        out = result["families"].setdefault(key, {"design_mm": design})
        with Section(args.exe, base, ids, f"{key}-beam") as sec:
            ev = sec.evaluator
            ev.evaluate(design, "F1")                        # warm: device discovery and first-use costs
            out["beam_advisory_static_pair"] = timed(lambda i: (ev._ensure_budget(2), ev.evaluate(varied(design, i), "F1")))
            out["beam_advisory_with_modal_4"] = timed(lambda i: modal_pair(ev, varied(design, i), "F1", 4))
        with Section(args.exe, base, ids, f"{key}-f2") as sec:
            ev = sec.evaluator
            ev.evaluate(design, "F2")
            out["shell_F2_mesh_mm"] = ev.level_for(design, "F2").size_m * 1e3
            out["shell_F2_static_pair"] = timed(lambda i: (ev._ensure_budget(2), ev.evaluate(varied(design, i), "F2")))
            out["shell_F2_with_modal_3"] = timed(lambda i: modal_pair(ev, varied(design, i), "F2", 3), repeats=2)
        with Section(args.exe, base, ids, f"{key}-f3") as sec:
            ev = sec.evaluator
            ev.evaluate(design, "F3")
            out["shell_F3_static_pair"] = timed(lambda i: (ev._ensure_budget(2), ev.evaluate(varied(design, i), "F3")))
            out["shell_F3_with_modal_4"] = timed(lambda i: modal_pair(ev, varied(design, i), "F3", 4), repeats=2)
        buckling = {}
        for size_mm in (10, 5, 2.5):
            for backend in ("cpu", "cuda"):
                with Section(args.exe, base, ids, f"{key}-b{size_mm}{backend}") as sec:
                    host, ev = sec.host, sec.evaluator
                    ev._set_parameters(design)
                    for modes in (2, 4, 6):
                        ev.study_state.clear()
                        host.call("compute.backend.set", compute=backend)
                        host.call("structural.bc.set", id=ids["buckling_clamp"], mask=63)
                        host.call("structural.study.set", id=ids["buckling_study"], size=size_mm / 1000, idealization=2, element_order=2, preconditioner=4, modes=modes)
                        start = time.perf_counter()
                        summary = host.solve(ids["buckling_study"], compute=backend)
                        buckling[f"{size_mm}mm_{backend}_{modes}modes"] = {"wall_s": time.perf_counter() - start, "dofs": summary["dofs"], "iterations": summary["iterations"],
                                                                         "backend": summary["compute"]["backend"], "modes_returned": len(host.data("structural.mode.list", id=summary["id"])["buckling_factors"])}
        out["buckling_solve"] = buckling
        with Section(args.exe, base, ids, f"{key}-t10") as sec:
            host, ev = sec.host, sec.evaluator
            ev._ensure_budget(8)
            beam = ev.evaluate(design, "F1")
            bm = ev.modal(LEVELS["F1"], modes=4)
            shell = ev.evaluate(design, "F3")
            sm = ev.modal(ev.level_for(design, "F3"), modes=4)
            start = time.perf_counter()
            solid = ev.evaluate(design, "F4")
            out["selective_T10_static_pair_s"] = time.perf_counter() - start
            out["selective_T10_warnings"] = solid["warnings"]
            reg = P.certified_regions(design)

            def compare(_):
                return host.data("structural.fidelity.compare", beam=beam["result_ids"]["vertical"], shell=shell["result_ids"]["vertical"], solid=solid["result_ids"]["vertical"],
                                 beam_modal=bm["modal_result_id"], shell_modal=sm["modal_result_id"], axis=2, stress_axis=0, section_lo=reg["section"][0],
                                 section_hi=reg["section"][1], stress_lo=reg["free_field"][0], stress_hi=reg["free_field"][1])
            out["fidelity_compare_with_modal_pairing"] = timed(compare, repeats=5)
    Path(args.out).parent.mkdir(parents=True, exist_ok=True)
    Path(args.out).write_text(json.dumps(result, indent=1) + "\n")
    print(json.dumps({k: {n: (v.get("median_s") if isinstance(v, dict) and "median_s" in v else None) for n, v in fam.items() if isinstance(v, dict)} for k, fam in result["families"].items()}, indent=1))


if __name__ == "__main__":
    main()
