#!/usr/bin/env python3
"""Tables and the trimmed evidence file of a re-audit run by ``recertify.py`` (Phase 23E, 23F and 23G records). Standard library only.

    python3 tools/autodesign/audit_report.py <audit_dir> --tables > tables.md
    python3 tools/autodesign/audit_report.py <audit_dir> --evidence docs/evidence/phase23g-audit.json --phase 23G --previous docs/evidence/phase23f-audit.json

``--tables`` prints, per design, the global gates, one row per zone case (state, counts, governing line, transfer, time) and, for Phase 23F records, one
row per level (layers, elements, nodes, solve time, resident set, estimate, local size at the governing line, section equilibrium, mesh quality). The evidence file keeps what a
reader needs to check a verdict without the 1.3 MB of raw records: every SCL with its series and statuses and (23F) the local size.
"""
import argparse
import json
from pathlib import Path

MPA = 1e6
ORDER = {"box-291f30f1": 0, "ibeam-22be8333": 1, "ibeam-f77f7cc9": 2, "box-85b1431c": 3}


def load(audit):
    records = [json.loads(p.read_text()) for p in sorted((Path(audit) / "records").glob("*.json")) if p.name.split("-")[0] in ("box", "ibeam", "channel")]
    records.sort(key=lambda r: ORDER.get(r["id"], 9))
    return records


def fmt(v, scale=1.0, digits=3):
    return "—" if v is None else f"{v * scale:.{digits}g}"


def zones_of(record):
    return ((record.get("certification") or {}).get("local") or {}).get("zones") or {}


def governing(case):
    return (case.get("verdict") or {}).get("governing") or {}


def tables(records, previous=None):
    previous = {d["id"]: d for d in (previous or {}).get("designs", [])}
    out = ["## State of the designs\n", "| Design | Mass (g) | State in the previous audit | State now | Governing zone case and SCL | Margin S/bound | Finest level: layers, local size |", "|---|---:|---|---|---|---:|---|"]
    for r in records:
        c = r.get("certification") or {}
        gov = None
        for zone, zr in zones_of(r).items():
            for case, cr in zr["cases"].items():
                g = governing(cr)
                if g and (gov is None or (g.get("margin") or 1e9) < (gov[2].get("margin") or 1e9)):
                    gov = (zone, case, g, cr)
        before = (previous.get(r["id"]) or {}).get("design_status", "—")
        if gov:
            zone, case, g, cr = gov
            line = next((s for s in cr["scls"] if s["id"] == g["id"]), {})
            sizes = (line.get("local_size_over_thickness") or [None])[-1]
            fine = cr["levels"][-1]
            finest = f"{fine.get('layers', '—')} layers, {fmt(sizes, 1, 2)} t" if sizes else "—"
            out.append(f'| {r["id"]} | {r["mass_kg"] * 1e3:.3f} | {before} | **{c.get("design_status")}** | {zone}/{case}: {g["id"]} ({g.get("status")}) | {fmt(g.get("margin"), 1, 3)} | {finest} |')
        else:
            out.append(f'| {r["id"]} | {r["mass_kg"] * 1e3:.3f} | {before} | **{c.get("design_status")}** | — | — | — |')
    out.append("")
    for r in records:
        c = r.get("certification") or {}
        out.append(f'### {r["id"]} — {r["family"]} {json.dumps({k: round(v, 3) for k, v in r["design_mm"].items()})}\n')
        out.append(f'Outcome `{c.get("outcome")}`, design state **{c.get("design_status")}**, wall {r["wall_seconds"]:.0f} s, policy {r["policy"]} ({r["policy_hash"]}), commit {r["commit"][:7]}.\n')
        out.append("| Zone | Case | Status | Reason | SCLs admitted | PASS / UNVERIFIED / FAIL | Governing SCL (bound MPa, margin, bounded?) | Series (mb, MPa) and statuses | Open reasons | Transfer worst | Time (s) |")
        out.append("|---|---|---|---|---:|---|---|---|---|---:|---:|")
        for zone, zr in zones_of(r).items():
            for case, cr in zr["cases"].items():
                v = cr.get("verdict") or {}
                counts = v.get("status_counts") or {}
                g = governing(cr)
                line = next((s for s in cr.get("scls", []) if s["id"] == g.get("id")), {})
                series = ", ".join(f"{x / MPA:.1f}" for x in line.get("membrane_bending_vm_Pa", []))
                statuses = "/".join(str((line.get("series_status") or {}).get(k, (line.get("verdict", {}).get(k) or {}).get("stress_status", "—")))[:6] for k in ("membrane_bending", "membrane")) if line else "—"
                t = cr.get("transfer") or {}
                out.append(f'| {zone} | {case} | {cr.get("status")} | {cr.get("reason")} | {v.get("admitted", "—")} | {counts.get("PASS", 0)} / {counts.get("UNVERIFIED", 0)} / {counts.get("FAIL", 0)} | '
                           f'{g.get("id", "—")} ({fmt(g.get("bound_Pa"), 1 / MPA)}, {fmt(g.get("margin"), 1, 3)}, {"bound" if g.get("bounded") else "value only"}) | {series} {statuses} | {json.dumps(v.get("open_reasons") or {})} | {fmt(t.get("worst_discrepancy"), 100)} % | {fmt(cr.get("seconds"), 1, 4)} |')
        out.append("")
        if any("layers" in cr["levels"][0] for zr in zones_of(r).values() for cr in zr["cases"].values() if cr.get("levels")):
            out.append("| Zone/case | Layers | Tets | Nodes | nnz (M) | Solve (s) | Peak RSS (MiB) | Estimate / budget (GiB) | Aspect max | Dihedral min..max | Local size at the governing SCL (mm, t) | Section: shear / moment error at x = pad+1t (%) | Section change to the previous level (%) |")
            out.append("|---|---:|---:|---:|---:|---:|---:|---|---:|---|---|---|---|")
            for zone, zr in zones_of(r).items():
                for case, cr in zr["cases"].items():
                    g = governing(cr)
                    line = next((s for s in cr.get("scls", []) if s["id"] == g.get("id")), {})
                    conv = cr.get("section_convergence") or []
                    for k, lv in enumerate(cr.get("levels", [])):
                        m = lv.get("mesh") or {}
                        ls = (line.get("levels") or [None] * (k + 1))[k] or {}
                        sec = (lv.get("section_equilibrium") or [{}, {}])[1] if len(lv.get("section_equilibrium") or []) > 1 else {}
                        change = ""
                        if k and len(conv) > 1:
                            change = f'{100 * conv[1]["force_change"][k - 1]:.2f} / {100 * conv[1]["moment_change"][k - 1]:.2f}'
                        out.append(f'| {zone}/{case} | {lv.get("layers")} | {lv.get("elements")} | {lv.get("nodes")} | {fmt(lv.get("nonzeros"), 1e-6, 4)} | {fmt(lv.get("seconds"), 1, 4)} | {fmt(lv.get("peak_rss_MiB"), 1, 4)} | '
                                   f'{fmt(lv.get("memory_estimate_bytes"), 2 ** -30, 3)} / {fmt(lv.get("memory_budget_bytes"), 2 ** -30, 3)} | {fmt(m.get("aspect_ratio_max"), 1, 3)} | {fmt(m.get("dihedral_min_deg"), 1, 3)}..{fmt(m.get("dihedral_max_deg"), 1, 4)} | '
                                   f'{fmt(ls.get("local_size"), 1e3, 3)}, {fmt((ls.get("local_size") or 0) / ls["thickness"] if ls.get("thickness") and ls.get("local_size") else None, 1, 3)} t | '
                                   f'{fmt(sec.get("shear_error"), 100, 3)} / {fmt(sec.get("moment_error"), 100, 3)} | {change} |')
            out.append("")
    return "\n".join(out)


def slim(s):
    """One SCL for the evidence file: positions, the per-level values (integration and nodal forces), the local size, the statuses, bands and orders of the four series, the peak (NOT_ASSESSED) as one number per level."""
    v = s.get("verdict") or {}
    names = ("membrane_bending", "membrane", "nodal_membrane_bending", "nodal_membrane")
    series = {}
    for name in names:
        g = v.get(name)
        if isinstance(g, dict):
            r = g.get("richardson") or {}
            series[name] = {k: g.get(k) for k in ("status", "reason", "stress_status", "fine", "band", "conservative", "optimistic", "evidence_strength")}
            series[name].update(band_literal=r.get("band_literal"), orders=r.get("orders"), governing=r.get("governing"), richardson=r.get("status"))
    peak = s.get("peak") or {}
    nodal = s.get("nodal_plane") or {}
    return {"id": s["id"], "wall": s.get("wall"), "kind": s.get("kind"), "x": s.get("x"), "along": s.get("along"), "admitted": s.get("admitted"), "discard_reason": s.get("discard_reason"),
            "membrane_bending_vm_Pa": s.get("membrane_bending_vm_Pa"), "membrane_vm_Pa": s.get("membrane_vm_Pa"), "nodal_conforming": nodal.get("conforming"),
            "nodal_membrane_bending_vm_Pa": s.get("nodal_membrane_bending_vm_Pa"), "nodal_membrane_vm_Pa": s.get("nodal_membrane_vm_Pa"), "local_size_m": s.get("local_size_m"),
            "local_size_over_thickness": s.get("local_size_over_thickness"), "cut_pieces": s.get("cut_pieces"), "peak_tensor_vm_Pa": peak.get("tensor_vm_Pa"), "peak_status": peak.get("status"),
            "status": v.get("status"), "reason": v.get("reason"), "conservative_Pa": v.get("conservative_Pa"), "value_Pa": v.get("value_Pa"), "series": series}


def evidence(records, phase, previous_path):
    previous = json.loads(Path(previous_path).read_text()) if previous_path else None
    designs = []
    for r in records:
        c = r.get("certification") or {}
        zones = {}
        for zone, zr in zones_of(r).items():
            zones[zone] = {"status": zr["status"], "reason": zr["reason"], "cases": {}}
            for case, cr in zr["cases"].items():
                zones[zone]["cases"][case] = {k: cr.get(k) for k in ("status", "reason", "span_m", "d_cut_m", "admitted_x_m", "transfer", "verdict", "seconds", "cut_problem", "quality_problem", "flat_axial", "section_planes_m", "section_convergence", "layers", "thin_wall")
                                              if k in cr}
                zones[zone]["cases"][case]["levels"] = [{k: lv.get(k) for k in lv if k not in ("result_id",)} for lv in cr.get("levels", [])]
                zones[zone]["cases"][case]["scls"] = [slim(s) for s in cr.get("scls", [])]
        designs.append({"id": r["id"], "name": r["name"], "family": r["family"], "design_mm": r["design_mm"], "mass_kg": r["mass_kg"], "historical": r["historical"], "wall_seconds": r["wall_seconds"],
                        "outcome": c.get("outcome"), "reason": c.get("reason"), "design_status": c.get("design_status"), "execution_outcome": c.get("execution_outcome"),
                        "global_gates": {k: {kk: g.get(kk) for kk in ("status", "fine", "band", "optimistic", "conservative", "limit", "mode_status", "stress_status", "evidence_strength", "reason")} for k, g in (c.get("gates") or {}).items()},
                        "zones": zones, "state_in_previous_audit": next((d["design_status"] for d in (previous or {}).get("designs", []) if d["id"] == r["id"]), None)})
    first = records[0]
    return {"phase": phase, "policy": first["policy"], "policy_hash": first["policy_hash"], "commit": first["commit"], "exe_fingerprint": first.get("exe_fingerprint"), "designs": designs}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("audit")
    parser.add_argument("--tables", action="store_true")
    parser.add_argument("--evidence")
    parser.add_argument("--phase", default="23G")
    parser.add_argument("--previous")
    args = parser.parse_args()
    records = load(args.audit)
    previous = json.loads(Path(args.previous).read_text()) if args.previous else None
    if args.tables:
        print(tables(records, previous))
    if args.evidence:
        data = evidence(records, args.phase, args.previous)
        summary = Path(args.audit) / "summary.json"
        if summary.exists():
            data["run"] = {k: v for k, v in json.loads(summary.read_text()).items() if k != "designs"}
        Path(args.evidence).write_text(json.dumps(data, separators=(",", ":"), default=str) + "\n")


if __name__ == "__main__":
    main()
