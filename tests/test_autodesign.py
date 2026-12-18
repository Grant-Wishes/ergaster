"""AutoDesign smoke test: optimiser, closed-form oracle, GCI and one real lab evaluation.

    python3 tests/test_autodesign.py [build/release/labctl]

Offline parts need no lab. The integration part drives `labctl serve --stdio` through the
public Engineering API v2 and checks the FEM against Euler-Bernoulli + shear theory.
"""
import math
import random
import sys
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(ROOT / "tools" / "autodesign"))
import evidence      # noqa: E402
import moo           # noqa: E402
import problem as P  # noqa: E402
import theory        # noqa: E402

exe = sys.argv[1] if len(sys.argv) > 1 else str(ROOT / "build/release/labctl")


def test_nsga2_zdt1():
    def batch(xs):
        out = []
        for x in xs:
            g = 1 + 9 * sum(x[1:]) / (len(x) - 1)
            f = [x[0], g * (1 - math.sqrt(x[0] / g))]
            out.append((f, max(0.0, f[0] + f[1] - 1.2), None))     # constraint cuts the front's tail
        return out
    pop, _ = moo.nsga2(batch, [(0, 1)] * 6, 40, 60, random.Random(1))
    front = moo.pareto_front(pop)
    err = max(abs(i.f[1] - (1 - math.sqrt(i.f[0]))) for i in front)
    assert len(front) >= 20 and all(i.cv == 0 for i in front) and err < 0.05, (len(front), err)


def test_hypervolume():
    assert abs(moo.hypervolume_2d([(1, 3), (2, 2), (3, 1)], (4, 4)) - 6.0) < 1e-12


def test_section_properties():
    props = theory.section_properties(P.BOX.section(dict(W=40, H=30, tw=3, tf=3)))
    assert abs(props["A_mm2"] - 384) < 1e-9 and abs(props["Iy_mm4"] - 50832) < 1e-6 and abs(props["Iz_mm4"] - 81392) < 1e-6
    ref = theory.reference(P.BOX, dict(W=40, H=30, tw=3, tf=3))
    assert abs(ref["disp_z_euler_m"] - 1.4850e-3) < 2e-7 and abs(ref["mass_kg"] - 0.2592) < 1e-9
    ibeam = theory.section_properties(P.IBEAM.section(dict(bf=40, H=40, tw=3, tf=3)))
    assert abs(ibeam["A_mm2"] - (2 * 40 * 3 + 34 * 3)) < 1e-9


def test_section_translation_and_winding():
    ring=P.CHANNEL.section(dict(bf=30,H=40,tw=3,tf=3))[0][0]
    base=theory.section_properties([(ring,[])])
    shifted=theory.section_properties([([(y+123,z-37) for y,z in reversed(ring)],[])])
    for key in ('A_mm2','Iy_mm4','Iz_mm4'):
        assert abs(shifted[key]/base[key]-1)<1e-11
    assert abs(base['Iz_mm4']-25442.13829787234)<1e-8
    assert abs(shifted['cy_mm']-base['cy_mm']-123)<1e-11


def test_celik_gci():
    # Synthetic p = 2 sequence: f(h) = 1 + 0.5 h^2 with a constant ratio of 2.
    h = [0.4, 0.2, 0.1]
    f = [1 + 0.5 * x * x for x in h]
    g = evidence.celik_gci(f, h)
    assert abs(g["order"] - 2.0) < 1e-6 and abs(g["extrapolated"] - 1.0) < 1e-9, g
    assert evidence.celik_gci([1.0, 1.1, 1.0], h) is None            # oscillatory -> withheld


def test_geometry_rules():
    assert all(m >= 0 for _, m in P.BOX.geometry_checks(dict(W=40, H=30, tw=3, tf=3)))
    assert any(m < 0 for _, m in P.BOX.geometry_checks(dict(W=20, H=20, tw=9, tf=3)))      # no cavity left


def test_lab_evaluation_vs_theory():
    from bootstrap import bootstrap
    from evaluator import Evaluator
    from labclient import LabHost
    design = dict(W=40, H=30, tw=3, tf=3)
    (ROOT / "tmp").mkdir(exist_ok=True)
    with tempfile.TemporaryDirectory(dir=ROOT / "tmp") as tmp:
        ids, base = bootstrap(exe, P.BOX, tmp)
        with LabHost(exe, base, "smoke") as host:
            ev = Evaluator(host, ids)
            m = ev.evaluate(design, "F2")
            t4 = ev.evaluate(design, "T4")
            ref = theory.reference(P.BOX, design)
            # Shell tracks Timoshenko within 3 %; linear tetrahedra lock and are far too stiff (the trap).
            assert abs(m["disp_z_m"] / ref["disp_z_timoshenko_m"] - 1) < 0.03, (m["disp_z_m"], ref)
            assert abs(m["mass_kg"] / ref["mass_kg"] - 1) < 1e-6
            assert t4["disp_z_m"] < 0.6 * ref["disp_z_timoshenko_m"], t4["disp_z_m"]
            assert m["certification_eligible"] and not t4["certification_eligible"]
            assert "T4 cannot certify" in t4["model_warning"]
            assert m["solver_evidence"]["lateral"]["reused"]
            assert m["solver_evidence"]["lateral"]["assembly_reused"]
            assert host.sessions_opened >= 1 and host.total_experiments == 4
            host.close_session()


def test_numerical_failures_are_not_constraints():
    def batch(xs):
        return [([x[0], 1-x[0]], 0, {"numerically_valid": x[0] > .2,
                                      "outcome": "UNVERIFIED" if x[0] > .2 else "SOLVER_FAILED"}) for x in xs]
    pop, archive = moo.nsga2(batch, [(0, 1)], 12, 2, random.Random(4), seeds=[[0], [.5], [1]])
    assert any(not i.info["numerically_valid"] for i in archive)
    assert all(i.info["numerically_valid"] for i in pop)
    assert all(i.info["numerically_valid"] for i in moo.pareto_front(archive))


def test_assess_takes_its_verdict_from_the_evidence_chain_only():
    """Phase 21: the evidence chain of certification.certify is the only source of a verdict. The modal diagnostics of the batch (F2/F3 modal solves) are
    recorded, and a failure of those diagnostics changes nothing about a certification that passed; an uncertified chain is never turned into a pass."""
    from campaign import Campaign
    import ranking
    from concurrent.futures import ThreadPoolExecutor
    from types import SimpleNamespace
    c = object.__new__(Campaign)
    c.archive, c.log, c.cert_pool = ranking.Archive(), (lambda *args: None), ThreadPoolExecutor(2)
    metrics = {"mass_kg": .2, "disp_z_m": .001, "nominal_stress_z_Pa": 1, "nominal_stress_y_Pa": 1, "f1_rayleigh_Hz": 1000}
    design = dict(W=40, H=30, tw=3, tf=3)
    candidate = {"design": design, "x": [40, 30, 3, 3], "F3": metrics, "F1": metrics, "g_F3": {}, "mass_cad_kg": .139}
    limits = {"delta_max": .002, "f_min": 100, "sigma_allow": 100}
    chain = {"gates": {"displacement_vertical": {"status": "PASS", "fine": -.00105, "optimistic": .00104, "conservative": .00106}}, "seconds": 1.0, "outcome": "GLOBAL_PASS",
             "reason": "ALL_EXPLICIT_GATES_PASSED", "verdict": {}}
    try:
        for modal_ok, verified in ((False, True), (True, False), (True, True), (False, False)):
            c.family_farm = lambda key, ok=modal_ok: SimpleNamespace(evaluate_many=lambda *args, **kw: [
                {"ok": ok, "outcome": "SOLVER_FAILED", "metrics": {"f1_modal_Hz": 1000, "modal_Hz": [1000], "f1_rayleigh_Hz": 1000}}])
            gates = dict(chain, verified=verified, outcome="GLOBAL_PASS" if verified else "UNVERIFIED")
            c.certify_candidate = lambda key, d, lim, tag, solid="policy", g=gates: g
            row = c.assess("box", [candidate], limits, "unit")[0]
            assert row["verified"] is verified and (("modal" in row) == modal_ok), (modal_ok, verified, row["verified"])
            assert row["disp_upper"] == .00106 and abs(row["evidence_factor"] - 1.06) < 1e-9
    finally:
        c.cert_pool.shutdown()


def test_buckling_gate_requires_refinement_and_convergence():
    from certification import conservative
    record = {"ok": True, "evidence": {"criterion_met": True, "levels": [
        {"value": value, "converged": True, "residual": 1e-8, "solver_tolerance": 1e-6}
        for value in (2.1, 2.02, 2.0)]}}
    values, _ = conservative(record, False)
    assert abs(values["conservative"] - 1.96) < 1e-12 and values["criterion_met"]
    record["evidence"]["levels"][-1]["converged"] = False
    assert conservative(record, False)[0] is None                       # a solve that did not converge to its tolerance gives no bound
    record["evidence"]["levels"][-1]["converged"] = True
    del record["evidence"]["levels"][0]
    assert conservative(record, False)[0] is None                       # fewer than three correlated levels give no bound


def _record(values, stress="CONVERGED", mode="TRACKED", trend="MONOTONIC", ok=True, outcome=None):
    if not ok:
        return {"ok": False, "outcome": outcome}
    levels = [{"resolution": h, "value": v, "converged": True, "residual": 1e-10, "solver_tolerance": 1e-6, "raw_peak_Pa": v}
              for h, v in zip((.01, .005, .0025), values)]
    return {"ok": True, "evidence": {"criterion_met": True, "trend": trend, "levels": levels, "GCI_absolute": 0.0,
                                     "stress_evidence": {"status": stress, "peak_origin": "SUPPORT"},
                                     "mode_tracking": {"status": mode, "minimum_mac": .99, "order_switches": 0},
                                     "dropped_levels": 0, "confidence": "GOOD", "evidence_verified": True}}


def _study(overrides=None):
    """Realistic passing evidence per (metric, region): section .8 mm, stress 50/30 MPa, 600 Hz, buckling 11."""
    overrides = overrides or {}
    def run(*args, **kwargs):
        metric, tag = args[4], args[6]
        key = tag.split("-", 1)[-1] if "-" in tag else tag
        for pattern, record in overrides.items():
            if pattern in tag:
                return record
        values = {"section_displacement": (-.00081, -.00080, -.00080), "stress_region": (50e6, 50.2e6, 50.3e6),
                  "von_mises": (60e6, 80e6, 105e6), "energy": (.78, .79, .79), "frequency": (610., 601., 599.), "buckling": (12.5, 11.7, 11.5)}[metric]
        if metric == "stress_region" and "band" in tag:
            values = (30e6, 30.2e6, 30.1e6)       # reported, not a gate
        stress = "SINGULARITY_SUSPECTED" if metric == "von_mises" else "CONVERGED"
        return _record(values, stress=stress)
    return run


def test_certification_chain_requires_every_gate():
    from certification import certify
    from unittest.mock import patch
    passing_t10 = {"status": "PASS", "reasons": []}
    with patch("certification.evidence.run_study", side_effect=_study()), patch("certification.t10_gate", return_value=passing_t10):
        gates = certify(exe, "unused", {"family": "box"}, dict(W=40, H=30, tw=3, tf=3), Path("tmp"), "unit", regions=False)
    assert gates["verified"] and gates["outcome"] == "GLOBAL_PASS" and gates["reason"] == "ALL_EXPLICIT_GATES_PASSED", gates["reason"]
    for name in ("geometry", "displacement_vertical", "stress_nominal_support_vertical", "stress_nominal_support_lateral", "modal", "buckling_lateral", "t10"):
        assert gates["gates"][name]["status"] == "PASS", name
    # The singular raw peak is recorded with its status and origin but is not a certified quantity.
    assert gates["local_hotspots"]["peak_vertical"]["raw_peak_status"] == "SINGULARITY_SUSPECTED"
    assert gates["local_hotspots"]["peak_vertical"]["certified"] is False and gates["local_hotspots"]["peak_vertical"]["origin"] == "SUPPORT"
    # Remove any one required gate: not certified, and the solid gate is never reached without the others.
    assert "support_band_mean_Pa_vertical" in gates["reported"] and "displacement_lateral_m" in gates["reported"]
    for pattern, expected in (("section_vertical", "displacement_vertical"), ("nominal_lateral", "stress_nominal_support_lateral"),
                              ("nominal_vertical", "stress_nominal_support_vertical"), ("modal", "modal"), ("buckling_lateral", "buckling_lateral")):
        weak = _record((1, 1, 1), stress="HOTSPOT_SENSITIVE", mode="MODE_CORRELATION_UNCERTAIN")
        weak["evidence"]["levels"] = weak["evidence"]["levels"][:2]
        called = []
        with patch("certification.evidence.run_study", side_effect=_study({pattern: weak})), \
             patch("certification.t10_gate", side_effect=lambda *a, **k: called.append(1) or passing_t10):
            gates = certify(exe, "unused", {"family": "box"}, dict(W=40, H=30, tw=3, tf=3), Path("tmp"), "unit", regions=False)
        assert not gates["verified"] and gates["outcome"] == "UNVERIFIED" and not called and gates["gates"][expected]["status"] == "UNVERIFIED", (pattern, gates["outcome"])
    # A selected solid check that disagrees is a failed gate, not a pass.
    with patch("certification.evidence.run_study", side_effect=_study()), patch("certification.t10_gate", return_value={"status": "FAIL", "reasons": ["IDEALIZATION_MISMATCH"]}):
        gates = certify(exe, "unused", {"family": "box"}, dict(W=40, H=30, tw=3, tf=3), Path("tmp"), "unit", regions=False)
    assert not gates["verified"] and gates["outcome"] == "INFEASIBLE" and gates["reason"] == "t10"


def test_stress_status_decides_the_governing_gate():
    from certification import certify
    from unittest.mock import patch
    design = dict(W=40, H=30, tw=3, tf=3)
    for status in ("SINGULARITY_SUSPECTED", "UNVERIFIED"):
        record = _record((50e6, 50.2e6, 50.3e6), stress=status)
        with patch("certification.evidence.run_study", side_effect=_study({"nominal_vertical": record})):
            gates = certify(exe, "unused", {"family": "box"}, design, Path("tmp"), "unit", regions=False)
        gate = gates["gates"]["stress_nominal_support_vertical"]
        assert gate["status"] == "UNVERIFIED" and status in gate["reason"] and not gates["verified"], (status, gate)
    # A hotspot-sensitive maximum certifies only through its geometric tail bound, and says so.
    record = _record((50e6, 51e6, 51.7e6), stress="HOTSPOT_SENSITIVE")
    record["evidence"]["stress_evidence"]["increment_ratio"] = .7
    with patch("certification.evidence.run_study", side_effect=_study({"nominal_vertical": record})), patch("certification.t10_gate", return_value={"status": "PASS"}):
        gates = certify(exe, "unused", {"family": "box"}, design, Path("tmp"), "unit", regions=False)
    gate = gates["gates"]["stress_nominal_support_vertical"]
    tail = .7e6 * .7 / .3 * 1.25
    assert gate["status"] == "PASS" and gate["evidence_strength"] == "HOTSPOT_BOUNDED" and gate["band"] >= tail - 1, gate
    # Sequences that hardly decay carry no bound at all, and a decaying-but-slow one is widened by its geometric tail.
    from certification import conservative
    creeping = _record((100e6, 100.5e6, 100.95e6))
    assert conservative(creeping, True)[0] is None and "do not decay" in conservative(creeping, True)[1]
    slow = _record((100e6, 103e6, 105.1e6))                                         # R = 0.7 -> tail 1.25 * 2.1 * 0.7/0.3
    values, why = conservative(slow, True)
    assert values and abs(values["band"] - 1.25 * 2.1e6 * (2.1 / 3) / (1 - 2.1 / 3)) < 1e3, values
    accelerating = _record((100e6, 100.4e6, 101.6e6))                                 # R = 3: increments grow
    assert conservative(accelerating, True)[0] is None
    # Nominal shear F/A of the shear-carrying walls enters as sqrt(s^2 + 3 t^2).
    from certification import nominal_shear
    assert abs(nominal_shear("box", design, False) - 1000 / (2 * 3 * 30 * 1e-6)) < 1e-6
    assert abs(nominal_shear("ibeam", dict(bf=40, H=40, tw=3, tf=3), False) - 1000 / (3 * 40 * 1e-6)) < 1e-6
    record["evidence"]["stress_evidence"]["increment_ratio"] = 0                    # no decay information: no bound, no certificate
    with patch("certification.evidence.run_study", side_effect=_study({"nominal_vertical": record})):
        gates = certify(exe, "unused", {"family": "box"}, design, Path("tmp"), "unit", regions=False)
    assert gates["gates"]["stress_nominal_support_vertical"]["status"] == "UNVERIFIED" and not gates["verified"]
    # A converged stress above the allowable is a physical failure (the optimistic end already violates it).
    record = _record((200e6, 202e6, 202.6e6))
    with patch("certification.evidence.run_study", side_effect=_study({"nominal_vertical": record})):
        gates = certify(exe, "unused", {"family": "box"}, design, Path("tmp"), "unit", regions=False)
    assert gates["gates"]["stress_nominal_support_vertical"]["status"] == "FAIL" and gates["outcome"] == "INFEASIBLE"
    assert gates["plan"] and "skipped" in gates["plan"][0]                    # expensive buckling studies not wasted


def test_stress_gate_fail_branch_on_a_series_that_is_not_converged():
    """A series that is not CONVERGED can establish a violation only when its status says what the numbers are worth (Phase 23E, A5)."""
    from certification import stress_gate, PASS, FAIL, UNVERIFIED
    limit = 184e6

    def gate(values, status, ratio):
        record = _record(values, stress=status)
        record["evidence"]["stress_evidence"]["increment_ratio"] = ratio
        return stress_gate(record, limit)
    # growing increments of one sign (ratio 0.75): every later level is at least as high, so fine - band is a lower bound: above the limit is a violation
    g = gate((220e6, 236e6, 248e6), "SINGULARITY_SUSPECTED", .75)
    assert g["status"] == FAIL and g["optimistic"] > limit and "SINGULARITY_SUSPECTED" in g["reason"], g
    # the optimistic end below the limit: not established
    g = gate((160e6, 172e6, 181e6), "SINGULARITY_SUSPECTED", .75)
    assert g["status"] == UNVERIFIED and g["optimistic"] < limit < g["conservative"], g
    # increments that do not decay carry no bound at all: UNVERIFIED, never FAIL
    assert gate((220e6, 240e6, 258e6), "SINGULARITY_SUSPECTED", .9)["status"] == UNVERIFIED
    # an unbounded hotspot-sensitive maximum (oscillating): the band covers the oscillation
    assert gate((200e6, 201e6, 200.5e6), "HOTSPOT_SENSITIVE", 0.0)["status"] == FAIL
    assert gate((170e6, 171e6, 170.5e6), "HOTSPOT_SENSITIVE", 0.0)["status"] == UNVERIFIED
    # UNVERIFIED (fit that does not describe the field, too few elements, an alternating series that has not settled): the numbers may be an artifact
    g = gate((200e6, 201e6, 201.3e6), "UNVERIFIED", 0.0)
    assert g["status"] == UNVERIFIED and g["optimistic"] > limit, g
    # the converged violation is still a failure, and a converged value below the limit still passes
    assert gate((200e6, 201e6, 201.3e6), "CONVERGED", 0.0)["status"] == FAIL and gate((100e6, 100.4e6, 100.5e6), "CONVERGED", 0.0)["status"] == PASS
    # at the certify level the failure is a physical infeasibility and the expensive buckling studies are not started
    from certification import certify
    from unittest.mock import patch
    record = _record((220e6, 236e6, 248e6), stress="SINGULARITY_SUSPECTED")
    record["evidence"]["stress_evidence"]["increment_ratio"] = .75
    with patch("certification.evidence.run_study", side_effect=_study({"nominal_vertical": record})):
        gates = certify(exe, "unused", {"family": "box"}, dict(W=40, H=30, tw=3, tf=3), Path("tmp"), "unit", regions=False)
    assert gates["outcome"] == "INFEASIBLE" and gates["design_status"] == "INFEASIBLE" and gates["gates"]["stress_nominal_support_vertical"]["status"] == FAIL
    assert gates["plan"] and "skipped" in gates["plan"][0]


def test_design_status_follows_the_global_chain_and_the_local_zones():
    from certification import certify
    from unittest.mock import patch
    design = dict(W=40, H=30, tw=3, tf=3)
    passing_t10 = {"status": "PASS", "reasons": []}

    def runner(table):
        def run(zone, case):
            status = table.get((zone, case), table.get(zone, "PASS"))
            return {"zone": zone, "case": case, "status": status, "reason": f"unit {status}"}
        return run

    def go(local, table=None, overrides=None):
        with patch("certification.evidence.run_study", side_effect=_study(overrides)), patch("certification.t10_gate", return_value=passing_t10):
            return certify(exe, "unused", {"family": "box"}, design, Path("tmp"), "unit", regions=False, local=local, local_runner=runner(table or {}))
    # no local run: the best state is GLOBAL_PASS_LOCAL_UNVERIFIED, whatever the global chain says
    g = go("never")
    assert g["outcome"] == "GLOBAL_PASS" and g["verified"] and g["design_status"] == "GLOBAL_PASS_LOCAL_UNVERIFIED" and not g["complete_verified"]
    assert isinstance(g["local"]["zones"], str) and "NOT_RUN" in g["local"]["zones"] and g["local"]["policy_hash"]
    assert "engineering_outcome" not in g and "submodel_promotion" not in g
    assert g["robustness"]["status"] == "ROBUST_NOT_ASSESSED" and any("rigid" in text for text in g["idealizations"]) and any("perfect geometry" in text for text in g["idealizations"])
    # both zones PASS in both load cases: a complete certificate
    g = go("always")
    assert g["design_status"] == "COMPLETE_PASS" and g["complete_verified"] and g["local"]["zones"]["support_zone"]["status"] == "PASS"
    # one zone open in one case: the zone is open, the design is not complete, and it is not a failure
    g = go("always", {("load_introduction", "lateral"): "UNVERIFIED"})
    assert g["design_status"] == "GLOBAL_PASS_LOCAL_UNVERIFIED" and g["local"]["zones"]["load_introduction"]["status"] == "UNVERIFIED"
    # a local violation makes the design infeasible although the global chain passed
    g = go("always", {"support_zone": "FAIL"})
    assert g["outcome"] == "GLOBAL_PASS" and g["design_status"] == "INFEASIBLE" and g["engineering_certificate"]["gates"]["support_zone"] == "FAIL"
    # an open global gate is not repaired by passing zones
    weak = _record((1, 1, 1), stress="HOTSPOT_SENSITIVE", mode="MODE_CORRELATION_UNCERTAIN")
    weak["evidence"]["levels"] = weak["evidence"]["levels"][:2]
    g = go("always", overrides={"modal": weak})
    assert g["outcome"] == "UNVERIFIED" and g["design_status"] == "UNVERIFIED"
    # an execution outcome is censored evidence: the design is UNVERIFIED and the outcome is named
    g = go("never", overrides={"modal": {"ok": False, "outcome": "TIMEOUT", "error": "unit"}})
    assert g["outcome"] == "TIMEOUT" and g["design_status"] == "UNVERIFIED" and g["execution_outcome"] == "TIMEOUT"
    try:
        go("sometimes")
    except ValueError:
        pass
    else:
        raise AssertionError("local must be never or always")


def test_the_global_stress_gate_reads_the_allowable_of_the_problem():
    import problem as PR
    from certification import certify
    from unittest.mock import patch
    saved = PR.SIGMA_ALLOW
    seen = []
    import certification as CE
    real = CE.stress_gate
    try:
        PR.SIGMA_ALLOW = 100e6
        with patch("certification.stress_gate", side_effect=lambda record, limit, tau=0.0: seen.append(limit) or real(record, limit, tau)), \
             patch("certification.evidence.run_study", side_effect=_study()), patch("certification.t10_gate", return_value={"status": "PASS", "reasons": []}):
            gates = certify(exe, "unused", {"family": "box"}, dict(W=40, H=30, tw=3, tf=3), Path("tmp"), "unit", regions=False)
    finally:
        PR.SIGMA_ALLOW = saved
    assert seen and all(v == 100e6 for v in seen), seen
    assert gates["gates"]["stress_nominal_support_vertical"]["limit"] == 100e6        # and the same number is in the certificate


def test_discrepancy_is_guidance_and_disables_when_unstable():
    import discrepancy
    from campaign import Campaign
    designs = [[30 + i, 40 + i, 2 + .1 * i, 2 + .1 * i] for i in range(6)]
    stable = discrepancy.calibrate(designs, {"disp": [1.02, 1.03, 1.025, 1.04, 1.03, 1.035], "vm": [1.1, 1.12, 1.11, 1.15, 1.1, 1.13]})
    assert stable["stable"] and stable["guidance_only"] and 1.0 <= stable["disp"] <= 1.05 and set(stable["uncertainty"]) == {"disp", "vm"}
    metrics = {"disp_z_m": 1e-3, "disp_y_m": 2e-3, "nominal_stress_z_Pa": 5e7, "nominal_stress_y_Pa": 6e7, "mass_kg": .3, "f1_rayleigh_Hz": 500}
    inside = Campaign.adapt(metrics, stable, designs[2])
    assert inside["correction_applied"] and inside["disp_z_m"] > metrics["disp_z_m"]
    outside = Campaign.adapt(metrics, stable, [200, 40, 2, 2])                      # extrapolation beyond the calibrated range
    assert not outside["correction_applied"] and outside["disp_z_m"] == metrics["disp_z_m"] and "range" in outside["correction_note"]
    unstable = discrepancy.calibrate(designs, {"disp": [1.0, 1.9, 1.1, 2.4, 1.0, 1.05], "vm": [1.1] * 6})
    assert not unstable["stable"] and "spread" in unstable["reason"]
    assert not Campaign.adapt(metrics, unstable, designs[0])["correction_applied"]
    assert not discrepancy.calibrate(designs[:2], {"disp": [1, 1]})["stable"]        # too few samples
    assert not Campaign.adapt(metrics, None)["correction_applied"]


def test_buckling_failure_is_not_certified_or_published():
    from certification import certify
    from campaign import Campaign
    from unittest.mock import patch
    low = _record((1.12, 1.08, 1.07))
    with patch("certification.evidence.run_study", side_effect=_study({"buckling_vertical": low})), patch("certification.t10_gate", return_value={"status": "PASS"}):
        gates = certify(exe, "unused", {"family": "box"}, dict(W=40, H=30, tw=3, tf=3), Path("tmp"), "unit", regions=False)
    assert not gates["verified"] and gates["outcome"] == "INFEASIBLE"
    assert gates["reason"] == "BUCKLING_GATE_FAILED" and gates["gates"]["buckling_vertical"]["status"] == "FAIL"
    # Uncorrelated tracked mode is missing evidence, never a pass and never infeasibility.
    lost = _record((12.5, 11.7, 11.5), mode="MODE_CORRELATION_UNCERTAIN")
    with patch("certification.evidence.run_study", side_effect=_study({"buckling_vertical": lost})):
        gates = certify(exe, "unused", {"family": "box"}, dict(W=40, H=30, tw=3, tf=3), Path("tmp"), "unit", regions=False)
    assert gates["outcome"] == "UNVERIFIED" and gates["reason"] == "BUCKLING_UNVERIFIED" and "MODE_CORRELATION_UNCERTAIN" in gates["gates"]["buckling_vertical"]["reason"]
    c = object.__new__(Campaign)
    try:
        c.commit_design("box", {}, "invalid", gates=gates)
    except ValueError:
        pass
    else:
        raise AssertionError("buckling-invalid candidate reached publication")


def test_modal_failures_keep_their_own_names():
    from certification import certify
    from unittest.mock import patch
    for outcome, detail in (("TIMEOUT", "MODAL_TIMEOUT"), ("SOLVER_FAILED", "MODAL_SOLVER_FAILED"), ("MODEL_INVALID", "MODAL_MODEL_INVALID")):
        with patch("certification.evidence.run_study", side_effect=_study({"modal": _record(None, ok=False, outcome=outcome)})):
            gates = certify(exe, "unused", {"family": "box"}, dict(W=40, H=30, tw=3, tf=3), Path("tmp"), "unit", regions=False)
        gate = gates["gates"]["modal"]
        assert gate["status"] == outcome and gate["detail"] == detail and gates["outcome"] == outcome and not gates["verified"], gate
        assert gates["outcome"] != "INFEASIBLE"                                # an execution failure is never physics


def test_conservative_bound_semantics():
    from certification import conservative, verdict_for
    record = _record((12.5, 11.7, 11.5))
    values, why = conservative(record, False)
    assert why == "" and abs(values["band"] - .4) < 1e-12 and abs(values["conservative"] - 11.1) < 1e-12
    assert verdict_for(values, 1.5, False) == "PASS" and verdict_for(values, 11.3, False) == "UNVERIFIED" and verdict_for(values, 12.0, False) == "FAIL"
    wide = _record((5.0, 9.0, 3.0), trend="OSCILLATORY")
    values, why = conservative(wide, False)
    assert values is None and "exceeds" in why                                # a band that is mostly uncertainty is not evidence


def test_evidence_failure_semantics():
    from certification import certify
    from labclient import failure_outcome
    from unittest.mock import patch
    for code, outcome in (("TIMEOUT", "TIMEOUT"), ("INVALID", "MODEL_INVALID"), ("FEM_NONCONVERGENCE", "SOLVER_FAILED")):
        assert failure_outcome(code) == outcome
        with patch("certification.evidence.run_study", return_value={"ok": False, "outcome": outcome}):
            gate = certify(exe, "unused", {}, {}, Path("tmp"), "unit", regions=False)
        assert gate["outcome"] == outcome and not gate["verified"]


def test_campaign_deadline_stops_before_another_solve():
    from labclient import LabHost, LabError
    from certification import certify
    import threading, time
    host = object.__new__(LabHost)
    host._lock, host.request_timeout, host.deadline = threading.Lock(), 120, time.monotonic()-1
    killed=[]; host.kill=lambda: killed.append(True)
    try:
        host.rpc("tool.call")
    except LabError as err:
        assert err.code == "TIMEOUT" and killed
    else:
        raise AssertionError("expired campaign started another request")
    gate=certify(exe,"unused",{},{},Path("tmp"),"deadline",deadline=time.monotonic()-1)
    assert not gate["verified"] and gate["reason"] == "CAMPAIGN_TIME_BUDGET"


def test_dead_host_reports_its_cause_and_t10_uses_a_private_project():
    """Phase 19: three certifications of one family ran concurrently, the T10 gate opened the shared base project and the second
    host died with PROJECT_BUSY, reported only as 'host terminated'. The cause must be visible and the project private."""
    import os, stat
    from labclient import LabHost, LabError
    from certification import t10_gate
    with tempfile.TemporaryDirectory() as tmp:
        tmp = Path(tmp)
        fake = tmp / "fake-labctl"
        fake.write_text("#!/bin/sh\necho \"$3\" >> \"%s\"\necho 'PROJECT_BUSY: project already owned' >&2\nexit 1\n" % (tmp / "loaded.txt"))
        fake.chmod(fake.stat().st_mode | stat.S_IXUSR)
        base = tmp / "base.lab"
        base.mkdir()
        (base / "manifest").write_text("LAB 20\n")
        try:
            t10_gate(str(fake), base, {}, dict(W=40, H=30, tw=3, tf=3), 20, "cpu", None, None,
                     {"delta_max": .002, "f_min": 400, "sigma_allow": 1.84e8}, workdir=tmp / "evidence", tag="x")
        except LabError as err:
            assert err.code == "HOST_DEAD" and "exit 1" in str(err) and "PROJECT_BUSY" in str(err), str(err)
        else:
            raise AssertionError("a dead host must be an error")
        loaded = (tmp / "loaded.txt").read_text().split()
        assert loaded == [str(tmp / "evidence" / "verify-x-t10.lab")], loaded      # never the shared base project
        assert (tmp / "evidence" / "verify-x-t10.lab" / "manifest").exists()


def test_family_policy_table_and_f2_mesh():
    import policy as POL
    assert POL.policy_for("box").beam_role == POL.SCREEN and POL.policy_for("box").screening_level == "F1" and POL.policy_for("box").t10 == POL.REQUIRED
    for key in ("ibeam", "channel"):
        pol = POL.policy_for(key)
        assert pol.beam_role == POL.ADVISORY and pol.screening_level == "F2" and pol.t10 == POL.SELECTIVE and pol.f2_adaptive and not pol.requires("t10")
        assert "buckling_vertical" in pol.required_gates and pol.beam_limitations
    assert POL.policy_for("box").requires("t10")
    try:
        POL.policy_for("tube")
    except KeyError:
        pass
    else:
        raise AssertionError("an unknown family has no policy")
    box, ibeam = POL.policy_for("box"), POL.policy_for("ibeam")
    assert POL.f2_size_m(box, dict(W=40, H=30, tw=3, tf=3)) == 0.010                       # the box keeps the Phase 19 F2
    assert abs(POL.f2_size_m(ibeam, dict(bf=40, H=40, tw=3, tf=3)) - 40e-3 / 6) < 1e-15     # six elements across the narrower of flange and depth
    assert POL.f2_size_m(ibeam, dict(bf=15, H=30, tw=2, tf=2)) == 0.0025                    # lower clamp: 15/6 = 2.5 mm
    assert POL.f2_size_m(ibeam, dict(bf=15, H=20, tw=2, tf=2)) == 0.0025                    # never below 2.5 mm
    assert POL.f2_size_m(ibeam, dict(bf=60, H=70, tw=3, tf=3)) == 0.010                     # never above 10 mm
    assert POL.f2_size_m(ibeam, dict(bf=40, H=40, tw=3, tf=3)) == POL.f2_size_m(ibeam, dict(bf=40, H=40, tw=3, tf=3))   # deterministic


def test_conformal_bands_are_exact_order_statistics():
    import calibration
    values = list(range(1, 10))                                                            # n = 9, alpha = 0.1 -> ceil(10 * 0.9) = 9th smallest
    assert calibration.conformal_quantile(values, .1) == 9 and calibration.conformal_quantile(list(range(1, 9)), .1) is None   # n = 8: no finite guarantee
    assert calibration.conformal_quantile(list(range(1, 20)), .1) == 18                   # n = 19 -> ceil(20 * 0.9) = 18
    one = calibration.one_sided([-.02, -.01, -.03, .005, -.015, -.02, -.01, -.025, -.012, -.02], .1)   # F2 mostly LOWER than the reference
    assert one["n"] == 10 and one["order_statistic"] == 10 and abs(one["lower"] - .03) < 1e-15 and abs(one["higher"] - .005) < 1e-15
    bands = calibration.bands({"disp_v": [-.02] * 10, "f1": [.01] * 10})
    # displacement: F2 higher is worse (pessimism = 0 here), frequency: F2 lower is worse (pessimism = 0, optimism = how much higher it can be)
    assert bands["disp_v"]["pessimism"] == 0 and abs(bands["disp_v"]["optimism"] - .02) < 1e-15
    assert bands["f1"]["pessimism"] == 0 and abs(bands["f1"]["optimism"] - .01) < 1e-15
    assert calibration.bands({"disp_v": [-.02] * 5})["disp_v"]["pessimism"] is None        # too few points: no band, hence no rejection
    assert calibration.audit([-.01, -.02, .0], {"higher": 0.0, "lower": .02}) == 1.0 and calibration.audit([-.05], {"higher": 0, "lower": .02}) == 0.0


def _f2_metrics(disp=.0016, axial=60e6, lateral=80e6, f1=520.):
    return {"disp_z_m": -disp, "nominal_stress_z_Pa": axial, "nominal_stress_y_Pa": lateral, "f1_modal_Hz": f1}


def test_f2_screening_rejects_only_what_is_certain():
    import screening
    limits = {"delta_max": .002, "f_min": 400.0, "sigma_allow": 184e6}
    design = dict(bf=40, H=40, tw=3, tf=3)
    band = lambda pessimism, optimism, n=36: {"n": n, "pessimism": pessimism, "optimism": optimism}
    calibrated = {q: band(0.0, .02) for q in ("disp_v", "stress_v", "stress_l", "f1")}
    # A violation at F2 where F2 is never pessimistic is certain: rejected with the quantity named.
    r = screening.screen(_f2_metrics(disp=.0023), "ibeam", design, limits, calibrated)
    assert r["decision"] == screening.REJECT and r["reasons"][0]["quantity"] == "disp_v" and r["role"] == "ADVISORY", r
    r = screening.screen(_f2_metrics(f1=380.), "ibeam", design, limits, calibrated)
    assert r["decision"] == screening.REJECT and r["reasons"][0]["quantity"] == "f1"
    # If F2 can be 3 % pessimistic, a 1 % violation is not certain: promoted as uncertain, never rejected.
    pessimistic = dict(calibrated, disp_v=band(.03, .02))
    r = screening.screen(_f2_metrics(disp=.00202), "ibeam", design, limits, pessimistic)
    assert r["decision"] == screening.UNCERTAIN and not r["reasons"], r
    # Without a finite calibration nothing can be rejected on that quantity (no invented percentages).
    assert screening.screen(_f2_metrics(disp=.004), "ibeam", design, limits, {})["decision"] == screening.UNCERTAIN
    assert screening.screen(_f2_metrics(disp=.004), "ibeam", design, limits, dict(calibrated, disp_v=band(None, None, 5)))["decision"] == screening.UNCERTAIN
    # Passing with margin even after the optimism of F2: likely feasible. Passing narrowly: promoted, uncertain.
    assert screening.screen(_f2_metrics(), "ibeam", design, limits, calibrated)["decision"] == screening.LIKELY
    assert screening.screen(_f2_metrics(disp=.00197), "ibeam", design, limits, calibrated)["decision"] == screening.UNCERTAIN
    # The F2 buckling factor is only a flag: close to the requirement is uncertain, never a rejection.
    r = screening.screen(_f2_metrics(), "ibeam", design, limits, calibrated, buckling_f2=2.0)
    assert r["decision"] == screening.LIKELY and "BUCKLING_NEAR_REQUIREMENT" in r["flags"]
    # Stress enters with the nominal shear: sqrt(s^2 + 3 t^2) with F / (shear-carrying wall area).
    quantities = {n: v for n, v, _, _ in screening.screened_quantities(_f2_metrics(axial=100e6), "ibeam", design, limits)}
    tau = 1000 / (3 * 40 * 1e-6)
    assert abs(quantities["stress_v"] - math.sqrt(100e6 ** 2 + 3 * tau ** 2)) < 1.0


def _cluster_record(values, lowest, status="TRACKED_CLUSTER", cluster=None):
    record = _record(values, mode=status)
    for level, low in zip(record["evidence"]["levels"], lowest):
        level["mode"] = {"lowest_value": low, "mac_previous": .99, "cluster_size": 2, "identity_span": 2, "subspace_min": .99, "load_zone_energy": .1}
    record["evidence"]["mode_tracking"].update(cluster=cluster or {"members": 2, "window": .0125, "complete": True, "splits": 0, "merges": 0, "subspace_minimum": .99,
                                                                   "critical_factor_rule": "minimum factor of the cluster, never an average"})
    record["evidence"]["mode_tracking"]["status"] = status
    return record


def test_cluster_statuses_and_the_conservative_of_two_series():
    from certification import mode_gate, MODE_OK
    for status in ("TRACKED", "MODE_ORDER_CHANGED", "TRACKED_CLUSTER", "CLUSTER_SPLIT", "CLUSTER_MERGED"):
        gate = mode_gate(_cluster_record((12.5, 11.7, 11.5), (12.5, 11.7, 11.5), status), 1.5)
        assert status in MODE_OK and gate["status"] == "PASS" and gate["cluster"]["members"] == 2 and gate["binding"] in ("tracked", "lowest_factor"), (status, gate)
    for status in ("CLUSTER_CORRELATION_UNCERTAIN", "CLUSTER_TRUNCATED", "LOAD_ZONE_MODE", "MODE_LOST", "MODE_CORRELATION_UNCERTAIN"):
        gate = mode_gate(_cluster_record((12.5, 11.7, 11.5), (12.5, 11.7, 11.5), status), 1.5)
        assert gate["status"] == "UNVERIFIED" and status in gate["reason"] and "BUCKLING_UNVERIFIED" in gate["reason"], (status, gate)
    # The certified bound is the more conservative of the tracked-series bound and the identity-free lowest-factor bound.
    gate = mode_gate(_cluster_record((12.5, 11.7, 11.5), (12.0, 10.9, 10.4)), 1.5)
    tracked_bound = 11.5 - max(2 * .2, 0)
    lowest_bound = 10.4 - max(2 * .5, 0)
    assert gate["binding"] == "lowest_factor" and abs(gate["conservative"] - lowest_bound) < 1e-9 and gate["tracked_conservative"] > gate["conservative"], gate
    assert abs(gate["tracked_conservative"] - tracked_bound) < 1e-9
    # A lowest-factor series that does not settle gives no bound at all: UNVERIFIED, whatever the tracked series says.
    gate = mode_gate(_cluster_record((12.5, 11.7, 11.5), (11.0, 10.0, 8.5)), 1.5)
    assert gate["status"] == "UNVERIFIED" and "decay" in (gate["reason"] or "") or gate["status"] == "UNVERIFIED", gate


def test_open_section_policy_certifies_with_the_shell_chain_and_uses_the_solid_selectively():
    from certification import certify
    from unittest.mock import patch
    for key, design in (("ibeam", dict(bf=40, H=40, tw=3, tf=3)), ("channel", dict(bf=30, H=40, tw=3, tf=3))):
        called = []
        with patch("certification.evidence.run_study", side_effect=_study()), patch("certification.t10_gate", side_effect=lambda *a, **k: called.append(1) or {"status": "PASS"}):
            out = certify(exe, "unused", {"family": key}, design, Path("tmp"), "unit", regions=False)
        assert out["verified"] and out["outcome"] == "GLOBAL_PASS" and not called and out["gates"]["t10"]["status"] == "NOT_REQUIRED", (key, out["reason"])
        assert out["family_policy"]["beam_role"] == "ADVISORY" and out["family_policy"]["solid"] == "SELECTIVE" and not any("t10" in line for line in out["explanation"])
        assert any("advisory" in line and "not a failure" in line for line in out["explanation"])
        # Selective solid: the same chain with the solid requested explicitly.
        with patch("certification.evidence.run_study", side_effect=_study()), patch("certification.t10_gate", side_effect=lambda *a, **k: called.append(1) or {"status": "PASS"}):
            out = certify(exe, "unused", {"family": key}, design, Path("tmp"), "unit", solid="always", regions=False)
        assert called and out["verified"] and out["gates"]["t10"]["status"] == "PASS"
        # A solid that disagrees is still a failed gate when it is asked for.
        with patch("certification.evidence.run_study", side_effect=_study()), patch("certification.t10_gate", return_value={"status": "FAIL", "reasons": ["x"]}):
            out = certify(exe, "unused", {"family": key}, design, Path("tmp"), "unit", solid="always", regions=False)
        assert not out["verified"] and out["outcome"] == "INFEASIBLE"
        # A buckling cluster that is not reliably identified is UNVERIFIED, named as such, and the explanation says it is not a failure of the design.
        weak = _cluster_record((12.5, 11.7, 11.5), (12.5, 11.7, 11.5), "CLUSTER_CORRELATION_UNCERTAIN")
        with patch("certification.evidence.run_study", side_effect=_study({"buckling_vertical": weak})):
            out = certify(exe, "unused", {"family": key}, design, Path("tmp"), "unit", regions=False)
        assert out["outcome"] == "UNVERIFIED" and out["reason"] == "BUCKLING_UNVERIFIED" and not out["verified"], out["reason"]
        assert any("not a failure of the design" in line for line in out["explanation"]), out["explanation"]
        # A singular stress peak is an unverified metric; a physical displacement violation is a physical constraint.
        singular = _record((50e6, 50.2e6, 50.3e6), stress="SINGULARITY_SUSPECTED")
        with patch("certification.evidence.run_study", side_effect=_study({"nominal_vertical": singular})):
            out = certify(exe, "unused", {"family": key}, design, Path("tmp"), "unit", regions=False)
        assert any("unverified metric" in line for line in out["explanation"]), out["explanation"]
        bad = _record((-.0024, -.00241, -.00241))
        with patch("certification.evidence.run_study", side_effect=_study({"section_vertical": bad})):
            out = certify(exe, "unused", {"family": key}, design, Path("tmp"), "unit", regions=False)
        assert out["outcome"] == "INFEASIBLE" and any("physical constraint" in line for line in out["explanation"])


def test_campaign_finalists_follow_the_family_policy_and_the_audit_checks_the_band():
    import mini_campaign
    import screening
    def record(label, mass, decision, family="ibeam"):
        return {"family": family, "label": label, "f2": {"mass_kg": mass}, "beam": {"mass_kg": mass}, "beam_feasible": decision != screening.REJECT,
                "promotion": {"decision": decision}}
    records = [record("reference", .23, screening.UNCERTAIN), record("lhs0", .15, screening.LIKELY), record("lhs1", .12, screening.UNCERTAIN),
               record("lhs2", .10, screening.REJECT), record("lhs3", .11, screening.LIKELY), record("lhs4", .09, screening.UNCERTAIN)]
    chosen = [r["label"] for r in mini_campaign.choose_finalists(records, "ibeam", 1, 3)]
    assert chosen == ["reference", "lhs3", "lhs0"], chosen                  # reference first, rejected never, likely-feasible before uncertain, lightest first
    assert "lhs2" not in [r["label"] for r in mini_campaign.choose_finalists(records, "ibeam", 1, 9)]
    box = [dict(r, family="box") for r in [record("A", .26, screening.LIKELY, "box"), record("C", .14, screening.LIKELY, "box"), record("lhs0", .19, screening.LIKELY, "box"),
                                           record("lhs1", .11, screening.LIKELY, "box")]]
    assert [r["label"] for r in mini_campaign.choose_finalists(box, "box", 1, 3)] == ["C", "lhs1"]   # the 139 g regression candidate and the lightest beam-feasible design
    # Audit: a promoted candidate whose F2-versus-refined error leaves the calibrated band is counted.
    bands = {"disp_v": {"higher": .0, "lower": .03}}
    certification = {"gates": {"displacement_vertical": {"fine": 0.0018}}}
    rec = {"family": "ibeam", "design": dict(bf=40, H=40, tw=3, tf=3), "limits": {"delta_max": .002, "f_min": 400.0, "sigma_allow": 184e6},
           "f2": _f2_metrics(disp=.00175)}
    pairs = mini_campaign.audit_pairs(rec, certification, bands)
    assert abs(pairs["disp_v"]["relative_error"] - (.00175 - .0018) / .0018) < 1e-12 and pairs["disp_v"]["inside_band"]
    rec["f2"] = _f2_metrics(disp=.0012)
    assert not mini_campaign.audit_pairs(rec, certification, bands)["disp_v"]["inside_band"]
    assert screening.audit([{"audit_pairs": mini_campaign.audit_pairs(rec, certification, bands)}]) == {"disp_v": {"n": 1, "outside": 1}}


def test_vlasov_oracle_matches_published_closed_forms():
    import vlasov
    c = vlasov.section("channel", dict(bf=30, H=40, tw=3, tf=3))
    b, h = 28.5e-3, 37e-3
    assert abs(c["e"] - 3 * b * b * 3e-3 / (h * 3e-3 + 6 * b * 3e-3)) < 1e-15                      # e = 3 b^2 tf / (h tw + 6 b tf)
    assert abs(c["cw"] - 3e-3 * h * h * b ** 3 / 12 * (3 * b * 3e-3 + 2 * h * 3e-3) / (6 * b * 3e-3 + h * 3e-3)) < 1e-21
    i = vlasov.section("ibeam", dict(bf=40, H=40, tw=3, tf=3))
    assert i["e"] == 0 and abs(i["cw"] - 3e-3 * (40e-3) ** 3 * (37e-3) ** 2 / 24) < 1e-21
    free = vlasov.open_section("ibeam", dict(bf=40, H=40, tw=3, tf=3))
    assert abs(free["frequencies_Hz"]["torsion_saint_venant_only"] - 281.69) < .01 and abs(free["frequencies_Hz"]["torsion_vlasov_uncoupled"][0] - 567.83) < .01
    twist = vlasov.open_section("channel", dict(bf=30, H=40, tw=3, tf=3))
    assert abs(twist["predicted_section_displacement_mm"] - 2.443) < .005                           # the shell gives 2.44 mm; the beam on its axis 1.17 mm


def test_full_campaign_search_follows_the_family_policy():
    """The full driver screens the box with the beam (F1, Rayleigh frequency, calibration factor) and open sections with the shell F2 and its TRUE lowest mode."""
    from campaign import Campaign
    from types import SimpleNamespace
    calls = []
    def make(level_modal):
        def evaluate_many(designs, level, modal=False, progress=None):
            calls.append((level, modal))
            return [{"ok": True, "outcome": "OK", "metrics": {"mass_kg": .2, "disp_z_m": .0005, "disp_y_m": .001, "nominal_stress_z_Pa": 5e7, "nominal_stress_y_Pa": 6e7,
                                                              "f1_rayleigh_Hz": 900., "f_rayleigh_z_Hz": 900., "f_rayleigh_y_Hz": 950., **level_modal}} for d in designs]
        return SimpleNamespace(evaluate_many=evaluate_many)
    c = object.__new__(Campaign)
    c.state = {"calibration": {}}
    box = P.FAMILIES["box"]
    c.family_farm = lambda key: make({}) if key == "box" else make({"f1_modal_Hz": 380., "modal_Hz": [380., 520.]})
    x_box = [(lo + hi) / 2 for lo, hi in box.bounds()]
    out = Campaign.make_problem(c, box, "F1", None, 0.95)([x_box])[0]
    assert calls[-1] == ("F1", False) and out[2]["metrics"]["f1_rayleigh_Hz"] == 900., (calls, out[2]["metrics"])      # box: unchanged
    ibeam = P.FAMILIES["ibeam"]
    x_i = [(lo + hi) / 2 for lo, hi in ibeam.bounds()]
    out = Campaign.make_problem(c, ibeam, "F2", None, 0.95)([x_i])[0]
    metrics = out[2]["metrics"]
    assert calls[-1] == ("F2", True) and metrics["f1_rayleigh_Hz"] == 380. and "true lowest shell mode" in metrics["frequency_basis"], (calls, metrics)
    assert out[1] > 0 and out[2]["g"]["frequency"] < 0                      # 380 Hz < 400 Hz: infeasible on the TRUE mode although the Rayleigh bending estimate (900 Hz) says feasible
    import policy as POL
    assert POL.policy_for("ibeam").screening_level == "F2" and POL.policy_for("box").screening_level == "F1"


def test_robust_monte_carlo_uses_the_true_mode_for_open_sections():
    """The tolerance Monte Carlo takes the frequency of an open section from the shell mode (scaled by sqrt(E/rho)), not from a bending Rayleigh quotient."""
    from campaign import Campaign
    from types import SimpleNamespace
    seen = []
    def evaluate_many(designs, level, modal=False, progress=None):
        seen.append((level, modal))
        met = {"mass_kg": .2, "disp_z_m": .0004, "disp_y_m": .0008, "nominal_stress_z_Pa": 5e7, "nominal_stress_y_Pa": 6e7, "f1_rayleigh_Hz": 1200., "f_rayleigh_z_Hz": 1200., "f_rayleigh_y_Hz": 1300.}
        if modal:
            met.update(f1_modal_Hz=350., modal_Hz=[350., 600.])
        return [{"ok": True, "outcome": "OK", "metrics": dict(met), "design": d} for d in designs]
    c = object.__new__(Campaign)
    c.seed, c.state = 1, {"calibration": {"ibeam": {"c": .95}, "box": {"c": .95}}}
    c.TOL_MM, c.SCALE_CV = Campaign.TOL_MM, Campaign.SCALE_CV
    c.family_farm = lambda key: SimpleNamespace(evaluate_many=evaluate_many)
    i = Campaign.monte_carlo(c, "ibeam", dict(bf=40, H=40, tw=3, tf=3), n_geometry=4, n_scale=5)
    assert i["ok"] and ("F2", True) in seen and 330. < i["stats"]["f1"]["mean"] < 370. and i["failure"]["frequency"] == 1.0, (seen, i["stats"]["f1"], i["failure"])
    seen.clear()
    b = Campaign.monte_carlo(c, "box", dict(W=40, H=30, tw=3, tf=3), n_geometry=4, n_scale=5)
    assert b["ok"] and ("F2", False) in seen and 1000. < b["stats"]["f1"]["mean"] < 1250., (seen, b["stats"]["f1"])      # box: calibrated Rayleigh estimate (0.95 x the stub's 1200 Hz), not the 350 Hz mode


for name, fn in list(globals().items()):
    if name.startswith("test_") and callable(fn):
        fn()
        print("PASS", name)
print("PASS AutoDesign: optimiser, oracle, GCI and lab-vs-theory evaluation")
