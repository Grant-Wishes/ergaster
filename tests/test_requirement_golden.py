#!/usr/bin/env python3
"""Golden vectors of the conservative verdict: certification.py (AutoDesign, unchanged) against tests/fixtures/requirements/golden.json.

    python3 tests/test_requirement_golden.py               # recompute every expectation with certification.py and compare with the file
    python3 tests/test_requirement_golden.py --regenerate  # rewrite the file from certification.py (review the diff: it is the oracle of the C implementation)

The same file is read by tests/test_requirement.c, which runs the C port (lab_evidence_gate: usable, conservative, verdict_for, stress_gate, mode_gate and celik_gci) on the same series and demands the
same status and the same numbers. The two implementations therefore cannot drift apart without a test failing, and a rule that Python raises on (increments of exactly the same size: a ratio of 1) is kept out
of the vectors on purpose: the C answers "no bound" there, a decision documented in docs/REQUIREMENTS.md.
"""
import json
import math
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "tools" / "autodesign"))
import certification as C   # noqa: E402  (AutoDesign is imported, never modified)

GOLDEN = ROOT / "tests" / "fixtures" / "requirements" / "golden.json"


def ladder(values, resolutions=None, lowest=None, converged=True, residual=1e-10, tolerance=1e-8):
    resolutions = resolutions or [8e-3 / 2 ** i for i in range(len(values))]
    return [{"resolution": resolutions[i], "value": v, "lowest_value": (lowest[i] if lowest else v), "converged": converged, "residual": residual, "solver_tolerance": tolerance}
            for i, v in enumerate(values)]


def vector(name, kind, levels, limit, upper, magnitude=False, trend="MONOTONIC", gci=None, stress=None, mode=None):
    return {"name": name, "kind": kind, "levels": levels, "limit": limit, "upper": upper, "magnitude": magnitude, "trend": trend, "gci_absolute": gci,
            "stress": stress or {"status": "CONVERGED", "increment_ratio": 0.0}, "mode": mode or {"status": "TRACKED"}}


V = []
# ---- numeric gates (displacement, temperature, an untracked frequency)
down = [-1.2e-3, -1.1e-3, -1.05e-3, -1.0e-3 * 1.0125]            # downward displacement, magnitude converging from above; ratios 0.5
V += [vector("displacement converging, passes", "numeric", ladder([-1.40e-3, -1.20e-3, -1.10e-3, -1.05e-3]), 2e-3, True, magnitude=True),
      vector("displacement converging, fails", "numeric", ladder([-3.40e-3, -3.20e-3, -3.10e-3, -3.05e-3]), 2e-3, True, magnitude=True),
      vector("displacement band straddles the limit", "numeric", ladder([-2.30e-3, -2.10e-3, -2.02e-3, -1.99e-3]), 2e-3, True, magnitude=True),
      vector("displacement, sign taken as magnitude, passes", "numeric", ladder(down), 2e-3, True, magnitude=True),
      vector("two levels only", "numeric", ladder([1.0, 0.9]), 2.0, True),
      vector("a level that did not converge", "numeric", ladder([1.4, 1.2, 1.1, 1.05], converged=False), 2.0, True),
      vector("a level whose residual exceeds its tolerance", "numeric", ladder([1.4, 1.2, 1.1, 1.05], residual=1e-6), 2.0, True),
      vector("diverging trend", "numeric", ladder([1.0, 1.2, 1.5, 1.9]), 5.0, True, trend="DIVERGING"),
      vector("slow decay, ratio 0.7: the tail rule widens the band", "numeric", ladder([1.0, 1.1, 1.17, 1.219]), 2.0, True),
      vector("slow decay, ratio 0.7: the tail band exceeds 25 %", "numeric", ladder([2.0, 1.7, 1.49, 1.343]), 2.0, True),
      vector("increments hardly decay (ratio 0.85): no bound", "numeric", ladder([2.0, 1.7, 1.445, 1.23]), 3.0, True),
      vector("increments hardly decay but negligible", "numeric", ladder([1.0, 1.0000001, 1.00000018, 1.000000255]), 2.0, True),
      vector("accelerating increments (ratio 1.5, tiny)", "numeric", ladder([1.0, 1.0 + 1e-9, 1.0 + 2.5e-9, 1.0 + 6.25e-9]), 2.0, True),
      vector("band above 25 % of the value", "numeric", ladder([4.0, 2.0, 1.2, 0.9]), 9.0, True),
      vector("value zero accepts any band", "numeric", ladder([0.4, 0.1, 0.02, 0.0]), 1.0, True),
      vector("oscillating series", "numeric", ladder([1.2, 0.9, 1.1, 0.98]), 2.0, True, trend="OSCILLATORY"),
      vector("GCI wider than twice the last change", "numeric", ladder([1.30, 1.15, 1.07, 1.04]), 1.5, True, gci=0.12),
      vector("GCI makes the band straddle", "numeric", ladder([1.30, 1.15, 1.07, 1.04]), 1.12, True, gci=0.12),
      vector("temperature below its limit", "numeric", ladder([352.0, 348.0, 346.0, 345.0]), 360.0, True),
      vector("temperature above its limit", "numeric", ladder([372.0, 368.0, 366.0, 365.0]), 360.0, True)]
# ---- stress gates (AutoDesign's stress_gate WITHOUT the nominal shear: tau = 0)
Pa = 1e6
V += [vector("stress converged, passes", "stress", ladder([150 * Pa, 160 * Pa, 163 * Pa, 164 * Pa]), 184 * Pa, True, stress={"status": "CONVERGED", "increment_ratio": 0.33}),
      vector("stress converged, fails", "stress", ladder([210 * Pa, 205 * Pa, 203 * Pa, 202 * Pa]), 184 * Pa, True, stress={"status": "CONVERGED", "increment_ratio": 0.5}),
      vector("stress converged, band straddles", "stress", ladder([170 * Pa, 178 * Pa, 182 * Pa, 184 * Pa]), 186 * Pa, True, stress={"status": "CONVERGED", "increment_ratio": 0.5}),
      vector("stress hotspot-sensitive, bounded by the geometric tail, passes", "stress", ladder([120 * Pa, 135 * Pa, 144 * Pa, 150 * Pa]), 184 * Pa, True, stress={"status": "HOTSPOT_SENSITIVE", "increment_ratio": 0.66}),
      vector("stress hotspot-sensitive, bounded, still above the limit", "stress", ladder([160 * Pa, 175 * Pa, 184 * Pa, 190 * Pa]), 184 * Pa, True, stress={"status": "HOTSPOT_SENSITIVE", "increment_ratio": 0.66}),
      vector("stress singularity status, decaying increments, optimistic end above the limit: violation established", "stress", ladder([260 * Pa, 280 * Pa, 290 * Pa, 295 * Pa]), 184 * Pa, True, stress={"status": "SINGULARITY_SUSPECTED", "increment_ratio": 1.1}),
      vector("stress singularity status, below the limit: never a pass", "stress", ladder([60 * Pa, 70 * Pa, 75 * Pa, 77.5 * Pa]), 184 * Pa, True, stress={"status": "SINGULARITY_SUSPECTED", "increment_ratio": 1.1}),
      vector("stress singularity status, increments that do not decay: no bound, no violation either", "stress", ladder([260 * Pa, 280 * Pa, 300 * Pa, 322 * Pa]), 184 * Pa, True, stress={"status": "SINGULARITY_SUSPECTED", "increment_ratio": 1.1}),
      vector("stress unverified never fails", "stress", ladder([260 * Pa, 280 * Pa, 290 * Pa, 295 * Pa]), 184 * Pa, True, stress={"status": "UNVERIFIED", "increment_ratio": 1.1}),
      vector("stress hotspot-sensitive, ratio 0.85 is not bounded, optimistic end above the limit: violation established", "stress", ladder([300 * Pa, 330 * Pa, 345 * Pa, 352.5 * Pa]), 184 * Pa, True, stress={"status": "HOTSPOT_SENSITIVE", "increment_ratio": 0.85})]
# ---- mode gates (buckling factor >= limit, tracked series and identity-free lowest-factor series)
V += [vector("buckling, tracked mode, passes", "mode", ladder([3.60, 3.30, 3.18, 3.14], lowest=[3.60, 3.30, 3.18, 3.14]), 3.0, False),
      vector("buckling, tracked mode, fails", "mode", ladder([2.60, 2.40, 2.32, 2.29], lowest=[2.60, 2.40, 2.32, 2.29]), 3.0, False),
      vector("buckling, band straddles", "mode", ladder([3.30, 3.10, 3.03, 3.01], lowest=[3.30, 3.10, 3.03, 3.01]), 3.0, False),
      vector("buckling, the lowest factor series is the binding one", "mode", ladder([3.60, 3.30, 3.18, 3.14], lowest=[3.40, 3.10, 2.98, 2.94]), 3.0, False),
      vector("buckling, the lowest factor series irregular (no Celik)", "mode", ladder([3.60, 3.30, 3.18, 3.14], lowest=[3.40, 3.5, 3.0, 3.2]), 3.0, False),
      vector("buckling, mode lost: not identified", "mode", ladder([3.60, 3.30, 3.18, 3.14], lowest=[3.60, 3.30, 3.18, 3.14]), 3.0, False, mode={"status": "MODE_LOST"}),
      vector("buckling, cluster tracked", "mode", ladder([30.5, 30.2, 30.1, 30.05], lowest=[30.5, 30.2, 30.1, 30.05]), 29.0, False, mode={"status": "TRACKED_CLUSTER"}),
      vector("buckling, cluster uncertain", "mode", ladder([30.5, 30.2, 30.1, 30.05], lowest=[30.5, 30.2, 30.1, 30.05]), 29.0, False, mode={"status": "CLUSTER_CORRELATION_UNCERTAIN"}),
      vector("frequency above its minimum", "mode", ladder([452.0, 449.5, 448.4, 447.9], lowest=[452.0, 449.5, 448.4, 447.9]), 400.0, False),
      vector("frequency below its minimum", "mode", ladder([352.0, 349.5, 348.4, 347.9], lowest=[352.0, 349.5, 348.4, 347.9]), 400.0, False),
      vector("frequency approaching its minimum from below: the band straddles it", "mode", ladder([440.0, 446.0, 448.5, 449.5], lowest=[440.0, 446.0, 448.5, 449.5]), 450.0, False)]


def record(v):
    return {"ok": True, "evidence": {"levels": [{"resolution": l["resolution"], "value": l["value"], "converged": l["converged"], "residual": l["residual"], "solver_tolerance": l["solver_tolerance"],
                                                 "mode": {"lowest_value": l["lowest_value"]}} for l in v["levels"]],
                                     "trend": v["trend"], **({"GCI_absolute": v["gci_absolute"]} if v["gci_absolute"] is not None else {}), "criterion_met": True,
                                     "stress_evidence": v["stress"], "mode_tracking": {"status": v["mode"]["status"]}}}


def oracle(v):
    r = record(v)
    if v["kind"] == "numeric":
        gate = C.numeric_gate(r, v["limit"], v["upper"], v["magnitude"])
    elif v["kind"] == "stress":
        gate = C.stress_gate(r, v["limit"])
    else:
        gate = C.mode_gate(r, v["limit"], v["upper"])
    out = {"status": gate["status"]}
    for key in ("fine", "band", "optimistic", "conservative"):
        if key in gate and gate[key] is not None:
            out[key] = gate[key]
    return out


def main():
    cases = [dict(v, expect=oracle(v)) for v in V]
    names = [v["name"] for v in V]
    assert len(set(names)) == len(names), "duplicate vector names"
    statuses = {c["expect"]["status"] for c in cases}
    assert statuses == {C.PASS, C.FAIL, C.UNVERIFIED}, statuses   # the corpus must exercise all three outcomes
    text = '{"source":"tests/test_requirement_golden.py (expectations computed by tools/autodesign/certification.py)","vectors":[\n' + ",\n".join(json.dumps(c, separators=(",", ":")) for c in cases) + "\n]}\n"   # one vector per line: a reviewable diff, and small enough for the C reader (64 KiB)
    if "--regenerate" in sys.argv:
        GOLDEN.parent.mkdir(parents=True, exist_ok=True)
        GOLDEN.write_text(text)
        print(f"wrote {GOLDEN.relative_to(ROOT)}: {len(cases)} vectors")
        return
    stored = json.loads(GOLDEN.read_text())["vectors"]
    assert [s["name"] for s in stored] == names, "the vectors changed: run with --regenerate and review the diff"
    for s, c in zip(stored, cases):
        assert s == json.loads(json.dumps(c)), f"{s['name']}: certification.py no longer gives the stored expectation"
    by_kind = {k: sum(1 for c in cases if c["kind"] == k) for k in ("numeric", "stress", "mode")}
    outcomes = {s: sum(1 for c in cases if c["expect"]["status"] == s) for s in sorted(statuses)}
    print(f"PASS requirement golden vectors: {len(cases)} series {by_kind}, outcomes {outcomes}, identical to certification.py")


if __name__ == "__main__":
    main()
