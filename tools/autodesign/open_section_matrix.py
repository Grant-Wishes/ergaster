#!/usr/bin/env python3
"""Phase 20 deterministic Beam / Shell comparison matrix for open thin-walled sections (I and channel).

    python3 tools/autodesign/open_section_matrix.py --exe build/cuda/labctl --out docs/evidence/phase20-open-section-matrix.json

For each fixed design: F1 (beam), F2 (shell 10 mm) and F3 (shell 5 mm) section displacement for the vertical (web) and lateral
(flange) tip load, the end-section twist, the first modal frequencies, the mass and the classified ``structural.fidelity.compare``
rows. Nothing is fitted: the matrix reports what each model says and which analytic open-section effect (see ``vlasov.py``)
explains the difference. Every design runs in its own host, so one failure never contaminates the next.
"""
import argparse
import json
import math
import time
from pathlib import Path

from bootstrap import bootstrap
from evaluator import Evaluator, LEVELS
from labclient import LabHost, LabError
import problem as P
import vlasov

# (label, family, bf, H, tw, tf) in mm. Spans thick-ish, moderate and very thin walls, narrow/wide flanges, short/tall webs.
DESIGNS = [
    ("I-ref", "ibeam", 40, 40, 3, 3), ("I-thick", "ibeam", 30, 40, 6, 6), ("I-thick-wide", "ibeam", 50, 60, 5, 5),
    ("I-moderate", "ibeam", 40, 50, 3, 3), ("I-tall", "ibeam", 30, 60, 3, 2), ("I-thin", "ibeam", 40, 40, 1.5, 1.5),
    ("I-thin-tall", "ibeam", 30, 70, 1.4, 1.4), ("I-thin-wide", "ibeam", 60, 50, 1.2, 1.2), ("I-thin-web", "ibeam", 40, 60, 1.4, 3),
    ("I-thin-flange", "ibeam", 50, 40, 4, 1.4), ("I-narrow", "ibeam", 15, 30, 2, 2), ("I-lhs", "ibeam", 37.63, 42.83, 2.161, 1.46),
    ("C-ref", "channel", 30, 40, 3, 3), ("C-thick", "channel", 30, 40, 6, 6), ("C-thick-wide", "channel", 50, 60, 5, 5),
    ("C-moderate", "channel", 40, 50, 3, 3), ("C-tall", "channel", 30, 60, 3, 2), ("C-thin", "channel", 30, 40, 1.5, 1.5),
    ("C-thin-tall", "channel", 30, 70, 1.4, 1.4), ("C-thin-wide", "channel", 60, 50, 1.2, 1.2), ("C-thin-web", "channel", 30, 60, 1.4, 3),
    ("C-thin-flange", "channel", 40, 40, 4, 1.4), ("C-narrow", "channel", 15, 30, 2, 2), ("C-wide-flange", "channel", 60, 40, 3, 3),
]


def keys(family):
    return ("bf", "H", "tw", "tf")


def tip_boxes(family, design):
    """Boxes (m) selecting the end-section nodes of the two flange tips and of the web."""
    bf, h, tw, tf = (design[key] * 1e-3 for key in ("bf", "H", "tw", "tf"))
    x = P.BOOM_LENGTH_M
    big = 1.0
    y_tip = (bf * 0.85, big) if family == "channel" else (bf * 0.5 * 0.85, big)
    top = ([x - 1e-6, y_tip[0], 0], [x + 1e-6, y_tip[1], big])
    bottom = ([x - 1e-6, y_tip[0], -big], [x + 1e-6, y_tip[1], 0])
    if family == "ibeam":      # both tips on both sides: use the +y side only (the section is doubly symmetric)
        pass
    return top, bottom


def twist(host, result_id, family, design):
    """End-section twist from the lateral displacement of the two flange tips: v = -theta z."""
    top, bottom = tip_boxes(family, design)
    vt = host.data("structural.result.region", id=result_id, lo=top[0], hi=top[1], axis=1, statistic=0)["displacement"]["mass_weighted_mean_m"]
    vb = host.data("structural.result.region", id=result_id, lo=bottom[0], hi=bottom[1], axis=1, statistic=0)["displacement"]["mass_weighted_mean_m"]
    lever = (design["H"] - design["tf"]) * 1e-3
    return (vb - vt) / lever


def beam_twist(host, result_id):
    node = host.data("structural.mesh.inspect", id=result_id) if False else None
    return None


def run_design(exe, base, ids, family, design, workdir):
    out = {"design": design, "family": family}
    with LabHost(exe, base, f"matrix-{family}", request_timeout=600, solve_timeout=600, compute="auto") as host:
        ev = Evaluator(host, ids)
        for key in ("F1", "F3", "F2"):   # F1 and F3 share one session (result ids are session-local): the comparison needs both
            t0 = time.perf_counter()
            ev._ensure_budget(3)      # a static pair and one modal solve must share a session
            metrics = ev.evaluate(design, key, modal=False)
            modal = ev.modal(ev.level_for(design, key), modes=4)
            row = {"disp_z_m": metrics["disp_z_m"], "disp_y_m": metrics["disp_y_m"], "mass_kg": metrics["mass_kg"], "mesh_size_m": metrics["mesh_size_m"],
                   "modal_Hz": modal["modal_Hz"], "modal_result_id": modal["modal_result_id"], "nodes": metrics["nodes"], "seconds": time.perf_counter() - t0,
                   "nominal_support_Pa": {"vertical": metrics["nominal_stress_z_Pa"], "lateral": metrics["nominal_stress_y_Pa"]},
                   "result_ids": metrics["result_ids"]}
            if key == "F1":
                last = metrics["nodes"] - 1
                for case in ("vertical", "lateral"):
                    node = host.data("structural.result.probe", id=metrics["result_ids"][case], node=last)
                    row.setdefault("tip_rotation_x_rad", {})[case] = node["rotation_rad"][0]
            else:
                row["tip_twist_rad"] = {case: twist(host, metrics["result_ids"][case], family, design) for case in ("vertical", "lateral")}
            out[key] = row
            if key == "F3":
                    reg = P.certified_regions(design)
                    out["compare"] = {}
                    for case, lateral in (("vertical", False), ("lateral", True)):
                        report = host.data("structural.fidelity.compare", beam=out["F1"]["result_ids"][case], shell=out["F3"]["result_ids"][case],
                                           axis=1 if lateral else 2, stress_axis=0, section_lo=reg["section"][0], section_hi=reg["section"][1],
                                           stress_lo=reg["free_field"][0], stress_hi=reg["free_field"][1],
                                           **({"beam_modal": out["F1"]["modal_result_id"], "shell_modal": out["F3"]["modal_result_id"]} if case == "vertical" else {}))
                        out["compare"][case] = {"preconditions": report["equivalence_preconditions_satisfied"], "mismatches": report["idealization_mismatches"],
                                                "unexplained": report["unexplained_differences"], "open_section": report["open_section"], "mode_pairs": report["mode_pairs"],
                                                "rows": {row["name"]: {"values": row["values"], "pairs": row["pairs"]} for row in report["quantities"]}}
        out["analytic"] = vlasov.open_section(family, design)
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


KEPT_ROWS = ("second_moment_about_y", "second_moment_about_z", "end_section_displacement", "strain_energy", "free_field_axial_stress",
             "load_torque_about_shear_centre", "first_frequency")


def compact(record):
    """The committed evidence: what each model says, the Vlasov prediction, the classification of every Shell-versus-Beam row and the mode pairs."""
    if "F1" not in record:
        return record
    out = {"label": record["label"], "family": record["family"], "design_mm": record["design"], "mass_kg": record["F1"]["mass_kg"],
           "section_displacement_mm": {key: {"vertical": record[key]["disp_z_m"] * 1e3, "lateral": record[key]["disp_y_m"] * 1e3} for key in ("F1", "F2", "F3")},
           "tip_twist_rad": {"beam": record["F1"]["tip_rotation_x_rad"], "F2": record["F2"]["tip_twist_rad"], "F3": record["F3"]["tip_twist_rad"]},
           "modal_Hz": {key: record[key]["modal_Hz"] for key in ("F1", "F2", "F3")}, "f2_mesh_mm": record["F2"]["mesh_size_m"] * 1e3,
           "nominal_support_MPa": {key: {c: v / 1e6 for c, v in record[key]["nominal_support_Pa"].items()} for key in ("F1", "F2", "F3")},
           "analytic": record["analytic"], "compare": {}}
    for case, c in record["compare"].items():
        classes = {}
        for name, row in c["rows"].items():
            pair = row["pairs"].get("shell_vs_beam")
            if pair and name in KEPT_ROWS:
                classes[name] = {"class": pair["classification"], "relative_difference": pair["relative_difference"],
                                 "allowance": pair["allowance_discretization"] + pair["allowance_model"]}
        out["compare"][case] = {"preconditions_satisfied": c["preconditions"], "mismatches": c["mismatches"], "unexplained": c["unexplained"],
                                "shell_vs_beam": classes, "open_section": c["open_section"],
                                "mode_pairs": [{k: v for k, v in p.items()} for p in c["mode_pairs"]]}
    return out


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--exe", default="build/cuda/labctl")
    parser.add_argument("--out", required=True)
    parser.add_argument("--workdir", default="tmp/phase20/matrix")
    parser.add_argument("--only", default="", help="comma separated design labels")
    parser.add_argument("--full", action="store_true", help="keep every comparison row (large); the default is the compact evidence")
    args = parser.parse_args()
    work = Path(args.workdir)
    bases = {}
    for fam in (P.IBEAM, P.CHANNEL):
        bases[fam.key] = bootstrap(args.exe, fam, work / fam.key)
    wanted = set(filter(None, args.only.split(",")))
    result = {"scope": "deterministic Beam/Shell comparison of open thin-walled sections; no fitting", "designs": []}
    for label, family, bf, h, tw, tf in DESIGNS:
        if wanted and label not in wanted:
            continue
        design = dict(bf=bf, H=h, tw=tw, tf=tf)
        ids, base = bases[family]
        try:
            record = run_design(args.exe, base, ids, family, design, work)
        except LabError as err:
            record = {"design": design, "family": family, "error": str(err)}
        record["label"] = label
        result["designs"].append(record)
        print(label, {k: (round(record[k]["disp_z_m"] * 1e3, 3) if k in record else None) for k in ("F1", "F2", "F3")}, flush=True)
    if not args.full:
        result["designs"] = [rounded(compact(r)) for r in result["designs"]]
    Path(args.out).parent.mkdir(parents=True, exist_ok=True)
    if args.full:
        Path(args.out).write_text(json.dumps(result, indent=1) + "\n")
    else:                       # one design per line: readable diff, small file
        head = json.dumps({k: v for k, v in result.items() if k != "designs"}, indent=1).rstrip("}\n").rstrip()
        body = ",\n".join("  " + json.dumps(r, separators=(",", ":")) for r in result["designs"])
        Path(args.out).write_text(head + ',\n "designs": [\n' + body + "\n ]\n}\n")


if __name__ == "__main__":
    main()
