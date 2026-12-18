#!/usr/bin/env python3
"""Compare two campaign directories (a campaign and its replay, or a resumed campaign and an uninterrupted one).

    python3 tools/autodesign/compare_campaigns.py --a tmp/c1 --b tmp/c2 --out docs/evidence/phase21-replay.json

Determinism here means what the campaign can promise: with the same seed, project, settings and backend policy the candidate GENERATION is identical (same designs, same stable
identities), the evidence CLASS of every candidate is identical, and every numerical result agrees to a floating-point tolerance (the device reduces in a different order from run
to run; the tolerance is stated, not assumed). Wall-clock quantities (seconds, scheduling order, budget grants that depend on measured speed) are reported but not compared.
"""
import argparse
import json
import math
from pathlib import Path

GATES = ("displacement_vertical", "stress_nominal_support_vertical", "stress_nominal_support_lateral", "modal", "buckling_vertical", "buckling_lateral")


def load(directory, name):
    p = Path(directory) / f"{name}.json"
    return json.loads(p.read_text()) if p.exists() else None


def rel(a, b):
    if a is None or b is None:
        return None if a == b else math.inf
    scale = max(abs(a), abs(b), 1e-300)
    return abs(a - b) / scale


def compare(a_dir, b_dir, tolerance=1e-3):
    out = {"a": str(a_dir), "b": str(b_dir), "tolerance": tolerance, "checks": {}, "differences": []}

    def check(name, ok, detail=None):
        out["checks"][name] = {"ok": bool(ok), **({"detail": detail} if detail is not None else {})}
        if not ok:
            out["differences"].append({"check": name, "detail": detail})

    arch_a, arch_b = load(a_dir, "archive"), load(b_dir, "archive")
    ids_a = {c["id"]: c for c in arch_a["candidates"]}
    ids_b = {c["id"]: c for c in arch_b["candidates"]}
    check("same_candidate_identities", set(ids_a) == set(ids_b), {"only_a": sorted(set(ids_a) - set(ids_b))[:10], "only_b": sorted(set(ids_b) - set(ids_a))[:10], "n": [len(ids_a), len(ids_b)]})
    common = sorted(set(ids_a) & set(ids_b))
    status_diff = [{"id": i, "a": ids_a[i]["status"], "b": ids_b[i]["status"]} for i in common if ids_a[i]["status"] != ids_b[i]["status"]]
    check("same_evidence_class_for_every_candidate", not status_diff, status_diff[:10])
    reason_diff = [{"id": i, "a": ids_a[i].get("reason"), "b": ids_b[i].get("reason")} for i in common if ids_a[i].get("reason") != ids_b[i].get("reason")]
    check("same_reason_for_every_candidate", not reason_diff, reason_diff[:10])
    mass_diff = max((rel(ids_a[i]["mass_kg"], ids_b[i]["mass_kg"]) or 0.0 for i in common), default=0.0)
    disp_diff = max((rel(ids_a[i]["disp_m"], ids_b[i]["disp_m"]) or 0.0 for i in common), default=0.0)
    check("masses_identical", mass_diff <= 1e-12, mass_diff)
    check("screening_deflections_within_tolerance", disp_diff <= tolerance, disp_diff)
    check("same_fronts", arch_a["fronts"] == arch_b["fronts"], {"a": arch_a["fronts"], "b": arch_b["fronts"]})
    gate_stats = {}
    for family in ("box", "ibeam", "channel"):
        va, vb = load(a_dir, f"verify-{family}"), load(b_dir, f"verify-{family}")
        if va is None and vb is None:
            continue
        check(f"{family}_verification_present_in_both", va is not None and vb is not None)
        if va is None or vb is None:
            continue
        ca, cb = {c["id"]: c for c in va["candidates"]}, {c["id"]: c for c in vb["candidates"]}
        check(f"{family}_same_certified_candidates", set(ca) == set(cb), {"a": sorted(ca), "b": sorted(cb)})
        for cid in sorted(set(ca) & set(cb)):
            ga, gb = ca[cid]["structural_gates"], cb[cid]["structural_gates"]
            check(f"{cid}_same_outcome", (ga["outcome"], ga["reason"]) == (gb["outcome"], gb["reason"]), {"a": [ga["outcome"], ga["reason"]], "b": [gb["outcome"], gb["reason"]]})
            check(f"{cid}_same_gate_statuses", {n: g["status"] for n, g in ga["gates"].items()} == {n: g["status"] for n, g in gb["gates"].items()},
                  {"a": {n: g["status"] for n, g in ga["gates"].items()}, "b": {n: g["status"] for n, g in gb["gates"].items()}})
            for gate in GATES:
                if gate in ga["gates"] and gate in gb["gates"] and ga["gates"][gate].get("conservative") is not None and gb["gates"][gate].get("conservative") is not None:
                    d = rel(ga["gates"][gate]["conservative"], gb["gates"][gate]["conservative"])
                    gate_stats.setdefault(gate, []).append(d)
                    check(f"{cid}_{gate}_bound_within_tolerance", d <= tolerance, d)
                if gate.startswith("buckling") and gate in ga["gates"] and gate in gb["gates"]:
                    check(f"{cid}_{gate}_same_mode_status", ga["gates"][gate].get("mode_status") == gb["gates"][gate].get("mode_status"),
                          [ga["gates"][gate].get("mode_status"), gb["gates"][gate].get("mode_status")])
        check(f"{family}_same_winner", (va.get("winner") or {}).get("id") == (vb.get("winner") or {}).get("id"), [(va.get("winner") or {}).get("id"), (vb.get("winner") or {}).get("id")])
    ra, rb = load(a_dir, "robust"), load(b_dir, "robust")
    if ra and rb:
        check("same_robust_winner", (ra.get("robust") or {}).get("id") == (rb.get("robust") or {}).get("id"), [(ra.get("robust") or {}).get("id"), (rb.get("robust") or {}).get("id")])
        for family, wa in (ra.get("family_winners") or {}).items():
            wb = (rb.get("family_winners") or {}).get(family)
            if wb and wa["mc"].get("ok") and wb["mc"].get("ok"):
                same = (wa["mc"]["geometry"]["passes"], wa["mc"]["evaluated"]) == (wb["mc"]["geometry"]["passes"], wb["mc"]["evaluated"])
                check(f"{family}_robust_sample_identical", same and wa["mc"]["seed"] == wb["mc"]["seed"],
                      [wa["mc"]["geometry"]["passes"], wb["mc"]["geometry"]["passes"]])
                check(f"{family}_robust_model_estimate_within_tolerance", (rel(wa["mc"]["model"]["estimate"], wb["mc"]["model"]["estimate"]) or 0.0) <= tolerance)
    ca_, cb_ = load(a_dir, "commit"), load(b_dir, "commit")
    if ca_ and cb_:
        check("same_committed_candidate", ca_.get("candidate") == cb_.get("candidate"), [ca_.get("candidate"), cb_.get("candidate")])
        check("both_commits_consistent", bool(ca_.get("verification", {}).get("consistent")) and bool(cb_.get("verification", {}).get("consistent")))
    audit_a, audit_b = load(a_dir, "audit"), load(b_dir, "audit")
    if audit_a and audit_b:
        check("same_audit_counts", audit_a["guard"]["status"] == audit_b["guard"]["status"], [audit_a["guard"]["status"], audit_b["guard"]["status"]])
    out["gate_bound_relative_differences"] = {g: {"n": len(v), "max": max(v), "mean": sum(v) / len(v)} for g, v in gate_stats.items()}
    out["identical"] = all(c["ok"] for c in out["checks"].values())
    out["checks_total"] = len(out["checks"])
    out["checks_failed"] = len(out["differences"])
    return out


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--a", required=True)
    parser.add_argument("--b", required=True)
    parser.add_argument("--out", required=True)
    parser.add_argument("--tolerance", type=float, default=1e-3)
    args = parser.parse_args()
    result = compare(args.a, args.b, args.tolerance)
    Path(args.out).parent.mkdir(parents=True, exist_ok=True)
    Path(args.out).write_text(json.dumps(result, indent=1, default=str) + "\n")
    print(json.dumps({k: v for k, v in result.items() if k not in ("checks",)}, indent=1, default=str)[:3000])


if __name__ == "__main__":
    main()
