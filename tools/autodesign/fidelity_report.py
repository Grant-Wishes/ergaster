#!/usr/bin/env python3
"""Beam / Shell / T10 on one design revision, before and after equivalent load introduction.

    python3 tools/autodesign/fidelity_report.py --family box --design '{"W":51.8963,"H":59.7784,"tw":1.41402,"tf":1.6367}' \
        --out tmp/phase19/fidelity-B.json

"before" reproduces the Phase 18 definition (the resultant split in equal shares over the end nodes, maximum
displacement and maximum raw stress as the response). "after" applies the same resultant as a uniform traction
on the shear-carrying walls and compares the explicit section displacement and free-field stress, classified by
``structural.fidelity.compare``. No correction factor is used anywhere.
"""
import argparse
import json
import time
from pathlib import Path

from bootstrap import bootstrap
from evaluator import Evaluator
from labclient import LabHost
import problem as P


def legacy_loads(host, ids):
    """Phase 18 loading: total force over every node of the end plane, for all three representations."""
    for key, lateral in (("static", False), ("lateral", True)):
        first, *rest = ids[f"{key}_loads"]
        host.call("structural.load.set", id=first, selector=1, axis=0, coordinate=P.BOOM_LENGTH_M, tolerance=1e-6, type=0,
                  px=0, py=0, pz=0, hx=0, hy=0, hz=0, **({"y": -P.TIP_LOAD_N, "z": 0} if lateral else {"z": -P.TIP_LOAD_N, "y": 0}))
        for load_id in rest:     # the second wall load is replaced by a zero nodal force on the same plane
            host.call("structural.load.set", id=load_id, selector=1, axis=0, coordinate=P.BOOM_LENGTH_M, tolerance=1e-6, type=0,
                      px=0, py=0, pz=0, hx=0, hy=0, hz=0, y=0, z=0)


def run(exe, base, ids, design, compute, legacy):
    out = {"loading": "equal-share nodal force on the end plane (Phase 18)" if legacy else "uniform traction on the shear-carrying walls"}
    with LabHost(exe, base, "fidelity", request_timeout=1800, solve_timeout=1800, compute=compute) as host:
        evaluator = Evaluator(host, ids)
        if legacy:
            evaluator._apply_loads = lambda design: None     # keep the Phase 18 loading for every representation
            legacy_loads(host, ids)
        levels = {}
        for key in ("F1", "F2", "F3", "F4"):
            began = time.perf_counter()
            metrics = evaluator.evaluate(design, key)
            metrics["wall_seconds"] = time.perf_counter() - began
            levels[key] = {k: metrics[k] for k in ("mass_kg", "disp_z_m", "disp_y_m", "disp_max_z_m", "disp_max_y_m", "nominal_stress_z_Pa", "nominal_stress_y_Pa",
                                                   "raw_peak_vm_z_Pa", "raw_peak_vm_y_Pa", "dofs", "elements", "wall_seconds", "result_ids")}
            levels[key]["stress_regions"] = metrics["stress_regions"]
        out["levels"] = levels
        reg = P.certified_regions(design)
        out["comparison"] = {}
        for case, lateral in (("vertical", False), ("lateral", True)):
            out["comparison"][case] = host.data(
                "structural.fidelity.compare", beam=levels["F1"]["result_ids"][case], shell=levels["F3"]["result_ids"][case],
                solid=levels["F4"]["result_ids"][case], axis=1 if lateral else 2, stress_axis=0,
                section_lo=reg["section"][0], section_hi=reg["section"][1], stress_lo=reg["free_field"][0], stress_hi=reg["free_field"][1])
        host.close_session()
    return out


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--exe", default="build/release/labctl")
    parser.add_argument("--family", default="box", choices=list(P.FAMILIES))
    parser.add_argument("--design", required=True, help="JSON design in millimetres")
    parser.add_argument("--compute", default="auto", choices=("auto", "cpu", "cuda"))
    parser.add_argument("--out", required=True)
    parser.add_argument("--no-legacy", action="store_true")
    args = parser.parse_args()
    design = json.loads(args.design)
    ids, base = bootstrap(args.exe, P.FAMILIES[args.family], Path(args.out).with_suffix(".bootstrap"))
    result = {"family": args.family, "design": design}
    if not args.no_legacy:
        result["before"] = run(args.exe, base, ids, design, args.compute, True)
    result["after"] = run(args.exe, base, ids, design, args.compute, False)
    Path(args.out).write_text(json.dumps(result, indent=1) + "\n")
    after = result["after"]["levels"]
    print(json.dumps({key: {"disp_z_mm": round(value["disp_z_m"] * 1e3, 4), "disp_y_mm": round(value["disp_y_m"] * 1e3, 4)} for key, value in after.items()}))


if __name__ == "__main__":
    main()
