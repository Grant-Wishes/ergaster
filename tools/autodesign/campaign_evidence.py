#!/usr/bin/env python3
"""Compact, committed evidence of a bounded campaign (Phase 20): the decisions and the numbers behind them, without the per-level raw dumps.

    python3 tools/autodesign/campaign_evidence.py --summary tmp/phase20/campaign/summary.json --audit tmp/phase20/rejection-audit.json \
        --out docs/evidence/phase20-campaign.json
"""
import argparse
import json
from pathlib import Path


# Archives written before Phase 23E name the nominal support stress after a von Mises value it never was.
LEGACY_KEYS = {"nominal_stress_z_Pa": "vm_z_Pa", "nominal_stress_y_Pa": "vm_y_Pa"}


def _get(record, key):
    return record.get(key, record.get(LEGACY_KEYS.get(key, key)))


def rounded(value, digits=6):
    if isinstance(value, float):
        return float(f"{value:.{digits}g}")
    if isinstance(value, dict):
        return {k: rounded(v, digits) for k, v in value.items()}
    if isinstance(value, list):
        return [rounded(v, digits) for v in value]
    return value


def gate_view(gate):
    keys = ("status", "limit", "fine", "conservative", "band", "mode_status", "stress_status", "evidence_strength", "binding", "reason", "detail")
    out = {k: gate[k] for k in keys if gate.get(k) is not None}
    if "cluster" in gate:
        cluster = gate["cluster"]
        out["cluster"] = {k: cluster.get(k) for k in ("members", "window", "complete", "splits", "merges", "subspace_minimum")}
        out["levels"] = [{"mm": l["resolution"] * 1e3, "critical": l["critical_factor"], "lowest": l["lowest_factor"], "match": l["match_to_previous"], "cluster": l["cluster_size"],
                          "span": l["identity_span"], "load_zone": l["load_zone_energy"]} for l in cluster.get("levels", [])]
    return out


def candidate_view(r):
    out = {"family": r["family"], "label": r["label"], "design_mm": r["design"], "outcome": r["outcome"], "reason": r.get("reason"), "stage": r.get("stage")}
    if "beam" in r:
        out["beam"] = {k: _get(r["beam"], k) for k in ("mass_kg", "disp_z_m", "disp_y_m", "f1_modal_Hz", "nominal_stress_z_Pa", "nominal_stress_y_Pa")}
    if "f2" in r:
        out["f2"] = {k: _get(r["f2"], k) for k in ("mass_kg", "mesh_size_m", "disp_z_m", "disp_y_m", "f1_modal_Hz", "nominal_stress_z_Pa", "nominal_stress_y_Pa", "seconds")}
    if "promotion" in r:
        out["promotion"] = {k: v for k, v in r["promotion"].items() if k in ("decision", "reasons", "margins", "flags", "calibrated", "role", "note")}
    c = r.get("certification")
    if c:
        out["certification"] = {"verified": c["verified"], "outcome": c["outcome"], "reason": c["reason"], "seconds": r.get("certification_seconds"),
                                "gates": {name: gate_view(g) for name, g in c["gates"].items()}, "explanation": c.get("explanation"),
                                "hotspots": {k: {"status": v.get("raw_peak_status"), "origin": v.get("origin")} for k, v in c.get("local_hotspots", {}).items()},
                                "reported": c.get("reported")}
    if r.get("audit_pairs"):
        out["audit_pairs"] = r["audit_pairs"]
    if r.get("selective_solid"):
        s = r["selective_solid"]
        out["selective_solid"] = {k: s.get(k) for k in ("status", "reasons", "solid_displacement_m", "solid_mesh_size_m", "mass_kg")}
    if r.get("beam_advisory_comparison"):
        a = r["beam_advisory_comparison"]
        out["beam_advisory"] = {"role": a.get("role"), "limitation_rows": a.get("limitation_rows"), "beam_Hz": a.get("beam", {}).get("f_modal_Hz"), "shell_F3_Hz": a.get("shell_F3", {}).get("f_modal_Hz"),
                                "unexplained": {k: v.get("unexplained_quantities") for k, v in a.get("cases", {}).items()}}
    return out


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--summary", required=True)
    parser.add_argument("--audit", default=None)
    parser.add_argument("--out", required=True)
    args = parser.parse_args()
    s = json.loads(Path(args.summary).read_text())
    out = {k: s[k] for k in ("scope", "compute", "limits", "calibration", "calibrated_families", "wall_seconds", "evaluated", "certified", "certification_attempts", "families",
                             "audit", "best_certified_mass_kg_by_family", "candidates_per_minute") if k in s}
    certs = {}
    for r in s["candidates"]:
        if r.get("certification"):
            certs.setdefault(r["family"], []).append(r["certification_seconds"])
    out["certification_seconds"] = {k: {"n": len(v), "median": sorted(v)[len(v) // 2], "min": min(v), "max": max(v)} for k, v in certs.items()}
    if args.audit:
        a = json.loads(Path(args.audit).read_text())
        out["rejection_audit"] = {k: a[k] for k in ("scope", "rejected", "audited", "false_rejections", "rejected_quantity_confirmed")}
    out["candidates"] = [candidate_view(r) for r in s["candidates"]]
    text = json.dumps(rounded({k: v for k, v in out.items() if k != "candidates"}), indent=1)
    head = text[:text.rindex("}")].rstrip()
    body = ",\n".join("  " + json.dumps(rounded(c), separators=(",", ":"), default=str) for c in out["candidates"])
    Path(args.out).write_text(head + ',\n "candidates": [\n' + body + "\n ]\n}\n")


if __name__ == "__main__":
    main()
