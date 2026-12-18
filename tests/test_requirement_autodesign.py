#!/usr/bin/env python3
"""B5: the core and the AutoDesign certification agree on the global gates of the Box box-85b1431c (W 25, H 51.4, tw = tf = 1.4 mm, 139.104 g).

    python3 tests/test_requirement_autodesign.py build/release/labctl [--report build/requirement-autodesign.json]

For every global gate of tools/autodesign/certification.py (vertical displacement, nominal support stress in both load cases, first natural frequency, buckling in both load cases) the study is run
exactly as AutoDesign runs it (evidence.run_study, UNCHANGED) and the very same session is then asked, through the Engineering API, for the verdict of a requirement with the same limit
(`requirement.evaluate`). Two independent implementations (Python, C) read the same real levels: the verdict, the value, the error band and the conservative end must agree. The one deliberate
difference is stated and checked, not hidden: AutoDesign combines the nominal shear into the stress (sqrt(s^2 + 3 t^2)), the core limits the nominal NORMAL stress and its scope says so; the
comparison for the stress is therefore against stress_gate(tau = 0), and the table shows what the shear costs. Nothing in AutoDesign is modified: its modules are imported and the host class
is wrapped only so that the session survives the call (run_study closes it).
"""
import json
import math
import sys
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "tools" / "autodesign"))
import certification as C    # noqa: E402
import evidence as E         # noqa: E402
import labclient             # noqa: E402
import problem as P          # noqa: E402
from bootstrap import bootstrap   # noqa: E402

exe = next((a for a in sys.argv[1:] if not a.startswith("--")), "build/release/labctl")
report_path = Path(sys.argv[sys.argv.index("--report") + 1]) if "--report" in sys.argv else ROOT / "build" / "requirement-autodesign.json"
DESIGN = {"W": 25.0, "H": 51.4, "tw": 1.4, "tf": 1.4}


class KeptHost(labclient.LabHost):
    """run_study closes its host when the evidence is in; the session is wanted for the comparison, so closing is deferred."""
    instances = []

    def __init__(self, *a, **k):
        super().__init__(*a, **k)
        KeptHost.instances.append(self)

    def close(self):
        pass

    def really_close(self):
        super().close()


E.LabHost = KeptHost
reg = P.certified_regions(DESIGN)
MAP = {"displacement": 0, "nominal": 1}   # not used: kept for readability of the table below
rows = []


def core_requirement(host, ids, study, verification, **fields):
    created = host.call("requirement.set", version=1, count=1, study=[study], evidence=[verification], **fields)
    item = host.data("requirement.evaluate", id=created["result_id"])["items"][0]
    return item


def status(verdict):
    return {"MEETS": C.PASS, "FAILS": C.FAIL, "UNDETERMINED": C.UNVERIFIED}[verdict]


def check(name, gate, item, tolerance=1e-9):
    case = item["cases"][0]
    assert status(item["verdict"]) == gate["status"], (name, item["verdict"], gate, case)
    row = {"gate": name, "python": gate["status"], "core": item["verdict"], "confidence": item["confidence"]["level"], "why": case["why"], "levels": case["levels"]}
    if "conservative" in gate and gate["conservative"] is not None:
        assert case["band"] is not None, (name, case)
        for key, mine in (("fine", case["value"]["value"]), ("band", case["band"]["value"]), ("conservative", case["conservative"]["value"]), ("optimistic", case["optimistic"]["value"])):
            if key in gate:
                assert math.isclose(abs(mine), abs(gate[key]), rel_tol=tolerance), (name, key, mine, gate[key])
        row.update(value=case["value"]["value"], band=case["band"]["value"], conservative=case["conservative"]["value"], limit=case["margin"] and item["limit"].get("limit", {}).get("value"))
        row["margin_low"] = case["margin"]["low"]["value"] if case["margin"] else None
    else:
        assert case["band"] is None, (name, case, gate)
    rows.append(row)
    return row


def run_gate(tag, metric, **kw):
    KeptHost.instances.clear()
    with tempfile.TemporaryDirectory(dir=ROOT / "tmp") as work:
        ids, base = bootstrap(exe, P.FAMILIES["box"], Path(work) / "base")
        record = E.run_study(exe, base, ids, DESIGN, metric, work, tag, compute="cpu", idealization=2, **kw)
        host = KeptHost.instances[-1]
        try:
            assert record["ok"], record
            verification = host.data("verification.study.list")["items"][-1]["id"]
            return ids, record, host, verification
        except Exception:
            host.really_close()
            raise


def gate_of(kind, record, limit, upper, magnitude=False):
    if kind == "numeric":
        return C.numeric_gate(record, limit, upper, magnitude)
    if kind == "stress":
        return C.stress_gate(record, limit)       # tau = 0: the core limits the normal stress
    return C.mode_gate(record, limit, upper)


def main():
    cases = []
    # 1. vertical section displacement: metric 9 along Z over the section box, a modulus <= DELTA_MAX
    ids, record, host, verification = run_gate("b5-disp", "section_displacement", levels=3, initial=0.01, relative_tolerance=0.03, region=reg["section"], axis=2)
    gate = gate_of("numeric", record, P.DELTA_MAX_M, True, magnitude=True)
    item = core_requirement(host, ids, ids["static_study"], verification, quantity=1, qualifier=3, sense=0, limit_source=0, limit=P.DELTA_MAX_M, unit="mm", region=1,
                            x0=reg["section"][0][0], y0=reg["section"][0][1], z0=reg["section"][0][2], x1=reg["section"][1][0], y1=reg["section"][1][1], z1=reg["section"][1][2],
                            name="Vertical section displacement at most 2 mm")
    check("displacement_vertical", gate, item); host.really_close()
    # 2. nominal support stress, both load cases: metric 10, statistic 3, axis 0 over the free field
    for case, lateral in (("vertical", False), ("lateral", True)):
        ids, record, host, verification = run_gate(f"b5-stress-{case}", "stress_region", levels=3, initial=0.01, relative_tolerance=0.03, lateral=lateral, region=reg["free_field"], axis=0, statistic=3)
        study = ids["lateral_study"] if lateral else ids["static_study"]
        gate = gate_of("stress", record, P.SIGMA_ALLOW, True)
        item = core_requirement(host, ids, study, verification, quantity=0, qualifier=0, sense=0, limit_source=0, limit=P.SIGMA_ALLOW, unit="MPa", axis=0, name=f"Nominal stress at the support, {case}")
        row = check(f"stress_nominal_support_{case}", gate, item)
        # what the nominal shear costs (AutoDesign's addition, outside the scope of the core's requirement)
        tau = C.nominal_shear("box", DESIGN, lateral)
        with_shear = C.stress_gate(record, P.SIGMA_ALLOW, tau)
        row["with_nominal_shear_python"] = with_shear["status"]; row["nominal_shear_Pa"] = tau
        scope = {s["code"] for s in item["cases"][0]["scope"]["not_verified"]}
        assert "not_shear_combination" in scope, scope
        host.really_close()
    # 3. first natural frequency
    ids, record, host, verification = run_gate("b5-modal", "frequency", levels=3, initial=0.01, relative_tolerance=0.03)
    gate = gate_of("mode", record, P.F1_MIN_HZ, False)
    item = core_requirement(host, ids, ids["modal_study"], verification, quantity=3, sense=1, limit_source=0, limit=P.F1_MIN_HZ, unit="Hz", name="First natural frequency at least 400 Hz")
    check("modal", gate, item); host.really_close()
    # 4. linear buckling factor, both load cases (the ladder of AutoDesign: four levels ending near 1/20 of the narrowest plate)
    start, count, _ = P.buckling_ladder(DESIGN)
    for case, lateral in (("vertical", False), ("lateral", True)):
        ids, record, host, verification = run_gate(f"b5-buckling-{case}", "buckling", levels=count, initial=start, relative_tolerance=0.03, lateral=lateral)
        study = ids["buckling_lateral_study"] if lateral else ids["buckling_study"]
        gate = gate_of("mode", record, P.BUCKLING_FACTOR_MIN, False)
        item = core_requirement(host, ids, study, verification, quantity=2, sense=1, limit_source=0, limit=P.BUCKLING_FACTOR_MIN, unit="", name=f"Buckling factor at least 1.5, {case}")
        check(f"buckling_{case}", gate, item); host.really_close()
        assert {s["code"] for s in item["cases"][0]["scope"]["verified"]} >= {"linear_stability", "perfect_geometry"}
        assert "not_collapse" in {s["code"] for s in item["cases"][0]["scope"]["not_verified"]}
    report_path.parent.mkdir(parents=True, exist_ok=True)
    report_path.write_text(json.dumps({"design": DESIGN, "commit_note": "core vs tools/autodesign/certification.py on the same real levels", "gates": rows}, indent=1) + "\n")
    agree = sum(1 for r in rows if status(r["core"]) == r["python"])
    print(f"PASS the core and AutoDesign agree on {agree}/{len(rows)} global gates of the Box 139.104 g ({', '.join(r['gate'] + '=' + r['core'] for r in rows)}); table in {report_path.relative_to(ROOT) if report_path.is_relative_to(ROOT) else report_path}")


if __name__ == "__main__":
    try:
        main()
    finally:
        for h in KeptHost.instances:
            try:
                h.really_close()
            except Exception:
                pass
