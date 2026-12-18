"""Local linearized stress policy (tools/autodesign/local_stress.py): positions of the stress classification lines, verdict logic, zone
aggregation, transfer gate, and one end-to-end zone run on the real API.

    python3 tests/test_local_stress.py [build/release/labctl]
"""
import copy
import math
import sys
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "tools" / "autodesign"))
import certification as C       # noqa: E402
import local_stress as L        # noqa: E402
from labclient import LabHost   # noqa: E402
import problem as P             # noqa: E402

exe = sys.argv[1] if len(sys.argv) > 1 else str(ROOT / "build/release/labctl")
MPA = 1e6
BOX = dict(W=40, H=30, tw=3, tf=3)
IBEAM = dict(bf=40, H=40, tw=3, tf=3)
CHANNEL = dict(bf=30, H=40, tw=3, tf=3)
THIN_BOX = dict(W=25, H=51.4, tw=1.4, tf=1.4)


LAYERS4 = (2, 3, 4, 6)


def ser(values, classification="CONVERGED", *, thickness=1.4e-3, measured=None, nominal=None, converged=True):
    """One series of one SCL for ``series_gate``: the nominal size t / layers and the measured local size (decreasing, with ratios unlike the nominal ones, as in the audit)."""
    nominal = nominal or [thickness / n for n in LAYERS4]
    measured = measured or [2.0 * thickness / n for n in LAYERS4]            # exactly similar meshes: the measured local size is 2 t / layers (0.999, 0.666, 0.5, 0.333 t in the dev run)
    return L.series_of(values, nominal, measured, converged, thickness, classification)


def power_series(f0, c, p, d=0.0, layers=LAYERS4):
    """f = f0 + c h^p (1 + d h/h0) on the layers ladder (h = 1/n), the series of a mesh family."""
    h = [1.0 / n for n in layers]
    return [f0 + c * x ** p * (1 + d * x / h[0]) for x in h]


# ------------------------------------------------------------------------------------------------------------- policy constants
def test_one_source_of_truth_for_the_allowable_and_a_hash_that_follows_the_constants():
    assert L.allowable() == P.SIGMA_ALLOW == P.YIELD / P.SAFETY_FACTOR == 184e6
    assert len(L.policy_hash()) == 16 and L.policy_hash() == L.policy_hash()
    saved = copy.deepcopy(L.POLICY)
    try:
        L.POLICY["bounds"]["fs"] = 1.4
        assert L.policy_hash() != saved and L.policy_hash() != "".join(["0"] * 16)
        changed = L.policy_hash()
        L.POLICY.clear()
        L.POLICY.update(copy.deepcopy(saved))
        assert L.policy_hash() != changed
    finally:
        L.POLICY.clear()
        L.POLICY.update(saved)


def test_the_allowable_is_read_from_one_place_by_every_gate():
    import re
    pattern = re.compile(r"\b(276|184)(\.0)?e6\b|\b276000000\b|\b184000000\b")
    offenders = [f.name for f in sorted((ROOT / "tools/autodesign").glob("*.py")) if f.name != "problem.py" and pattern.search(f.read_text())]
    assert offenders == [], offenders                                              # no second copy of the yield strength or of the allowable
    saved = P.SIGMA_ALLOW
    try:
        P.SIGMA_ALLOW = 100e6
        assert L.allowable() == 100e6                                              # the local gate follows the problem definition
    finally:
        P.SIGMA_ALLOW = saved


# ------------------------------------------------------------------------------------------------------------------- geometry
def _inside_wall(wall, line):
    t, c = wall["thickness"], wall["centre"]
    axis = 2 if wall["across"] == "z" else 1
    lo, hi = sorted((line["start"][axis], line["end"][axis]))
    return c - t / 2 <= lo and hi <= c + t / 2 and abs((hi - lo) - t * (1 - 2 * 0.0) * (1 - L.SHRINK)) < 1e-12


def test_grid_positions_are_inside_the_walls_outside_the_corner_squares_and_the_sleeve():
    for family, design in (("box", BOX), ("ibeam", IBEAM), ("channel", CHANNEL), ("box", THIN_BOX)):
        walls = {w["name"]: w for w in L.walls(family, design)}
        for zone in L.ZONES:
            lines = L.grid(family, design, zone)
            assert len({l["id"] for l in lines}) == len(lines)
            assert len(lines) == sum(len(w["stations"]) for w in walls.values()) * 2
            for line in lines:
                wall = walls[line["wall"]]
                assert _inside_wall(wall, line), (family, line["id"])
                lo, hi = wall["range"]
                e = L.OFFSET_FACTOR * wall["thickness"]
                assert lo + e - 1e-12 <= line["along"] <= hi - e + 1e-12           # never in the t x t corner square, never on the face of the adjacent wall
                assert line["start"][0] == line["end"][0] == line["x"]
                if zone == "support_zone":
                    assert line["x"] >= L.PAD_M + wall["thickness"] - 1e-12 and line["axial"] == [1.0, 0.0, 0.0]
                else:
                    assert line["x"] <= P.BOOM_LENGTH_M - L.PAD_M + 1e-12 or abs(line["x"] - (P.BOOM_LENGTH_M - L.PAD_M / 2)) < 1e-12
                    assert line["axial"] == [-1.0, 0.0, 0.0]
    counts = {fam: len(L.grid(fam, d, "support_zone")) for fam, d in (("box", BOX), ("ibeam", IBEAM), ("channel", CHANNEL))}
    assert counts == {"box": 72, "ibeam": 90, "channel": 54}, counts            # 4 / 5 / 3 wall segments x 9 stations x 2 axial stations


def test_station_values_of_the_box():
    walls = {w["name"]: w for w in L.walls("box", BOX)}
    web, flange = walls["web_+y"], walls["flange_+z"]
    assert abs(web["centre"] - 0.0185) < 1e-12 and web["across"] == "y" and abs(web["stations"][0] + 0.009) < 1e-12 and abs(web["stations"][-1] - 0.009) < 1e-12
    assert abs(flange["centre"] - 0.0135) < 1e-12 and flange["across"] == "z" and abs(flange["stations"][0] + 0.014) < 1e-12
    steps = {round(b - a, 12) for a, b in zip(web["stations"], web["stations"][1:])}
    assert steps == {round(0.018 / 8, 12)}                                       # step = clear width / 8, independent of the mesh
    assert L.axial_stations("support_zone", 0.0014) == [0.010 + 0.0014, 0.010 + 3 * 0.0014]
    start = P.BOOM_LENGTH_M - L.PAD_M
    assert L.axial_stations("load_introduction", 0.0014) == [start - 0.0014, start + L.PAD_M / 2]


def test_cut_distance_and_span_follow_the_formulas():
    for family, design in (("box", THIN_BOX), ("ibeam", dict(bf=51.9346, H=69.6078, tw=2.3626, tf=2.1963)), ("box", dict(W=25.5636, H=59.459, tw=1.4652, tf=2.1115))):
        assert abs(L.d_cut(design, family) - 0.012) < 1e-12                      # max(3 t_max, coarsest requested size) with t <= 2.4 mm
        for zone in L.ZONES:
            span = L.span_for(design, family, zone)
            assert span == 0.03, (family, zone, span)
            window = L.admitted_x(zone, span, L.d_cut(design, family))
            xs = [x for w in L.walls(family, design) for x in L.axial_stations(zone, w["thickness"])]
            assert all(window[0] - 1e-12 <= x <= window[1] + 1e-12 for x in xs), (zone, window, xs)   # every grid station is admitted by construction
    assert L.span_for(BOX, "box", "support_zone") == 0.04                        # t = 3 mm: 10 + 9 + 12 = 31 mm -> 40 mm


def test_the_mesh_of_the_policy_is_the_thin_wall_ladder_and_is_hashed():
    assert L.POLICY["name"] == "phase23g-local-scl-v3" and L.LAYERS == (2, 3, 4, 6) and L.CUT_FLOOR_M == 0.012
    assert "margin" not in L.POLICY and L.POLICY["bounds"]["margin_rule"] == "removed"
    base = L.policy_hash()
    old = dict(L.POLICY["mesh"]["thin_wall"])
    try:
        L.POLICY["mesh"]["thin_wall"]["growth"] = 1.3
        assert L.policy_hash() != base                                            # a change of the mesh recipe is a change of what a certificate means
    finally:
        L.POLICY["mesh"]["thin_wall"].update(old)
    assert L.policy_hash() == base


def test_section_planes_and_the_expected_resultant_follow_the_loads():
    window = L.admitted_x("support_zone", 0.03, 0.012)
    planes = L.section_planes("box", THIN_BOX, "support_zone", window)
    assert abs(planes[0] - 0.010) < 1e-12 and len(planes) >= 3 and all(window[0] - 1e-9 <= x <= window[1] + 1e-9 for x in planes)
    load_window = L.admitted_x("load_introduction", 0.03, 0.012)
    load_planes = L.section_planes("box", THIN_BOX, "load_introduction", load_window)
    assert abs(load_planes[-1] - 0.240) < 1e-12 and all(x <= 0.240 + 1e-12 for x in load_planes)
    force, moment = L.expected_resultant("box", THIN_BOX, "vertical", 0.020)
    assert abs(force[2] + P.TIP_LOAD_N) < 1e-9 and abs(force[0]) + abs(force[1]) < 1e-9
    assert abs(moment[1] - P.TIP_LOAD_N * (P.BOOM_LENGTH_M - 0.020)) < 1e-9 and abs(moment[0]) < 1e-9     # M_y = -(L - x) F_z, torque of the symmetric webs cancels
    force, moment = L.expected_resultant("box", THIN_BOX, "lateral", 0.020)
    assert abs(force[1] + P.TIP_LOAD_N) < 1e-9 and abs(moment[2] + P.TIP_LOAD_N * (P.BOOM_LENGTH_M - 0.020)) < 1e-9


def test_hotspot_projection_stays_off_the_singular_lines_and_on_a_wall():
    window = L.admitted_x("support_zone", 0.03, 0.012)
    near_edge = L.project_hotspot("box", THIN_BOX, "support_zone", (0.0103, 0.0121, 0.0257), window)     # the Box 139 peak: 0.3 mm past the sleeve edge, at the outer corner
    assert near_edge["x"] >= L.PAD_M + 0.0014 - 1e-12 and near_edge["kind"] == "hotspot" and near_edge["wall"].startswith(("web", "flange"))
    walls = {w["name"]: w for w in L.walls("box", THIN_BOX)}
    wall = walls[near_edge["wall"]]
    assert wall["stations"][0] - 1e-12 <= near_edge["along"] <= wall["stations"][-1] + 1e-12
    far = L.project_hotspot("box", THIN_BOX, "support_zone", (0.5, 0.0, 0.0257), window)
    assert far["x"] <= window[1] + 1e-12
    load_window = L.admitted_x("load_introduction", 0.03, 0.012)
    start = P.BOOM_LENGTH_M - L.PAD_M
    on_pad_edge = L.project_hotspot("box", THIN_BOX, "load_introduction", (start + 0.0003, 0.0, 0.0257), load_window)
    assert abs(on_pad_edge["x"] - start) >= 0.0014 - 1e-12 and on_pad_edge["axial"] == [-1.0, 0.0, 0.0]
    tip = L.project_hotspot("box", THIN_BOX, "load_introduction", (P.BOOM_LENGTH_M, 0.0, 0.0257), load_window)
    assert tip["x"] <= P.BOOM_LENGTH_M - 0.0014 + 1e-12
    grid = L.grid("box", THIN_BOX, "support_zone")
    merged = L.unique_lines(grid + [dict(grid[3], id="hotspot/dup", kind="hotspot")])
    assert len(merged) == len(grid) and merged[3]["kind"] == "grid"


# ------------------------------------------------------------------------------------------------------------------- verdicts
def test_series_gate_bounds_with_the_order_floor_and_never_reads_raw_increments():
    S = L.allowable()
    # a first-order series on the layers ladder (raw increment ratio 1.0: the old machinery refused it): bounded, PASS
    first = ser(power_series(100 * MPA, 18 * MPA, 1.0))
    gate = L.series_gate(first, S)
    assert gate["status"] == "PASS" and gate["richardson"]["status"] == "BOUNDED" and gate["band"] > 0 and gate["conservative"] <= S
    assert gate["band"] >= gate["richardson"]["band_literal"] > 0                  # the floor band is never smaller than the literal Celik band
    # the same series at a limit its conservative end exceeds but its optimistic end does not: UNVERIFIED, and above the optimistic end: FAIL
    limit = gate["fine"] + 0.5 * gate["band"]
    assert L.series_gate(first, limit)["status"] == "UNVERIFIED"
    assert L.series_gate(first, gate["fine"] - 1.01 * gate["band"])["status"] == "FAIL"
    # a lab classification that is not CONVERGED / HOTSPOT_SENSITIVE never passes; UNVERIFIED never fails
    assert L.series_gate(ser(power_series(100 * MPA, 18 * MPA, 1.0), "SINGULARITY_SUSPECTED"), S)["status"] == "UNVERIFIED"
    assert L.series_gate(ser(power_series(300 * MPA, 54 * MPA, 1.0), "UNVERIFIED"), S)["status"] == "UNVERIFIED"
    hot = L.series_gate(ser(power_series(100 * MPA, 18 * MPA, 0.7), "HOTSPOT_SENSITIVE"), S)
    assert hot["status"] == "PASS" and hot["evidence_strength"] == "HOTSPOT_BOUNDED"
    # a series the lab did not classify (the nodal variant) passes on the bound alone
    assert L.series_gate(ser(power_series(100 * MPA, 18 * MPA, 1.0), None), S)["status"] == "PASS"
    # no bound: oscillation, an order below the floor, growth, fewer than four levels, a solve that did not converge, a missing or unusable local size, a coarse mesh
    osc = L.series_gate(ser([119.2 * MPA, 124.3 * MPA, 118.9 * MPA, 118.9 * MPA]), S)
    assert osc["status"] == "UNVERIFIED" and osc["reason"] == "OSCILLATORY" and osc["band"] is None
    assert L.series_gate(ser(power_series(100 * MPA, 18 * MPA, 0.1)), S)["reason"] in ("ORDER_OUT_OF_RANGE", "ORDERS_INCOHERENT")
    assert L.series_gate(ser([60 * MPA, 80 * MPA, 105 * MPA, 140 * MPA]), S)["status"] == "UNVERIFIED"        # growing: no bound, not PASS
    assert L.series_gate(ser([100 * MPA, 100.4 * MPA, 100.5 * MPA]), S)["reason"] == "SERIES_NOT_USABLE"
    assert L.series_gate(ser(power_series(100 * MPA, 18 * MPA, 1.0), converged=False), S)["reason"] == "SERIES_NOT_USABLE"
    assert L.series_gate(ser(power_series(100 * MPA, 18 * MPA, 1.0), measured=[None] * 4), S)["reason"] == "LOCAL_SIZE_MISSING"
    assert L.series_gate(ser(power_series(100 * MPA, 18 * MPA, 1.0), measured=[8e-3, 6e-3, 5e-3, 3e-3]), S)["reason"] == "RESOLUTION_ABOVE_TWICE_THE_WALL"
    assert L.series_gate(ser(power_series(100 * MPA, 18 * MPA, 1.0), measured=[1e-3, 1.1e-3, 0.9e-3, 0.8e-3]), S)["reason"] == "SIZES_INVALID"   # not strictly decreasing: no fallback to the nominal size


def test_no_margin_rule_and_no_raw_increment_rule_remain():
    import inspect
    source = inspect.getsource(L)
    for word in ("negligible", "NEGLIGIBLE", "margin_bound", "MARGIN_FRACTION", "_by_margin", "GCI_absolute", '["trend"]'):
        assert word not in source, word                                                       # nothing of the margin rule and nothing that reads the lab's raw-increment trend or GCI
    assert not hasattr(L, "negligible") and not hasattr(L, "MARGIN_FRACTION")
    # an irrelevant but noisy line is UNVERIFIED now, however small it is
    noisy = ser([5.0 * MPA, 5.9 * MPA, 5.2 * MPA, 5.4 * MPA], "UNVERIFIED")
    assert L.series_gate(noisy, L.allowable())["status"] == "UNVERIFIED"


def test_scl_verdict_combines_all_the_series_of_a_line():
    S = L.allowable()
    good = L.series_gate(ser(power_series(100 * MPA, 18 * MPA, 1.0)), S)
    bad = L.series_gate(ser(power_series(300 * MPA, 54 * MPA, 1.0)), S)
    open_ = L.series_gate(ser([100 * MPA, 130 * MPA, 99 * MPA, 120 * MPA], "UNVERIFIED"), S)
    assert good["status"] == "PASS" and bad["status"] == "FAIL" and open_["status"] == "UNVERIFIED"
    assert L.scl_verdict({"membrane_bending": good, "membrane": good})["status"] == "PASS"
    assert L.scl_verdict({"membrane_bending": good, "membrane": open_})["status"] == "UNVERIFIED"
    assert L.scl_verdict({"membrane_bending": bad, "membrane": good})["status"] == "FAIL"
    assert L.scl_verdict({"membrane_bending": open_, "membrane": bad})["status"] == "FAIL"                      # a violation established by one series decides
    # the nodal series are part of the verdict: the line passes only if every variant passes; the largest conservative value is reported
    worse = L.series_gate(ser(power_series(140 * MPA, 25.2 * MPA, 1.0), None), S)
    both = L.scl_verdict({"membrane_bending": good, "membrane": good, "nodal_membrane_bending": worse, "nodal_membrane": good})
    assert both["status"] == "PASS" and both["conservative_Pa"] == worse["conservative"] > good["conservative"]
    assert L.scl_verdict({"membrane_bending": good, "membrane": good, "nodal_membrane_bending": open_, "nodal_membrane": good})["status"] == "UNVERIFIED"
    # a line with an unbounded series has no conservative value but a value that ranks it
    assert L.scl_verdict({"membrane_bending": good, "membrane": open_})["conservative_Pa"] is None and L.scl_verdict({"membrane_bending": good, "membrane": open_})["value_Pa"] > 0


def _scl(name, status, bound, *, admitted=True, wall="web", bounded=True):
    return {"id": name, "wall": wall, "kind": "grid", "admitted": admitted,
            "verdict": {"status": status, "conservative_Pa": bound if bounded else None, "value_Pa": bound, "membrane_bending": {"status": status, "reason": None if status == "PASS" else "OSCILLATORY"}}}


def test_zone_verdict_branches():
    S = L.allowable()
    base = [_scl("a", "PASS", 60 * MPA), _scl("b", "PASS", 50 * MPA), _scl("c", "PASS", 20 * MPA)]
    z = L.zone_verdict(base, C.PASS, S)
    assert z["status"] == C.PASS and z["reason"] == "ALL_ADMITTED_SCL_PASS" and z["governing"]["id"] == "a" and abs(z["governing"]["margin"] - S / (60 * MPA)) < 1e-12
    assert z["status_counts"] == {"PASS": 3} and z["governing"]["bounded"] is True
    # one open SCL leaves the zone open, with the reasons counted; an unbounded line is ranked by its value and reported as unbounded
    z = L.zone_verdict(base + [_scl("d", "UNVERIFIED", 90 * MPA, bounded=False)], C.PASS, S)
    assert z["reason"] == "SCL_UNVERIFIED" and z["governing"]["id"] == "d" and z["governing"]["bounded"] is False and z["open_reasons"] == {"OSCILLATORY": 1}
    z = L.zone_verdict(base + [_scl("d", "FAIL", 190 * MPA)], C.UNVERIFIED, S)
    assert z["status"] == C.FAIL and z["reason"] == "PHYSICAL_VIOLATION"
    # a discarded (not admitted) SCL decides nothing but is listed
    z = L.zone_verdict(base + [_scl("e", "FAIL", 190 * MPA, admitted=False)], C.PASS, S)
    assert z["status"] == C.PASS and z["discarded"] == ["e"]
    assert L.zone_verdict(base, C.UNVERIFIED, S)["reason"] == "TRANSFER_UNVERIFIED"
    assert L.zone_verdict(base, C.PASS, S, cut_problem=True)["reason"] == "SCL_IN_CUT_ZONE"
    assert L.zone_verdict(base, C.PASS, S, quality_problem=True)["reason"] == "MESH_QUALITY_BELOW_THRESHOLD"
    assert L.zone_verdict([_scl("e", "PASS", 1, admitted=False)], C.PASS, S)["reason"] == "NO_ADMITTED_SCL"


def test_transfer_gate():
    good = {"status": "LOCAL_UNVERIFIED", "diagnostic_status": "JUNCTION_PROJECTION_UNVERIFIED",
            "interfaces": [{"measured": True, "force_discrepancy": 0.01, "moment_discrepancy": 0.049}, {"measured": False, "force_discrepancy": 9, "moment_discrepancy": 9}]}
    status, details = L.transfer_gate(good)
    assert status == C.PASS and abs(details["worst_discrepancy"] - 0.049) < 1e-12 and details["measured_interfaces"] == 1
    assert L.transfer_gate(dict(good, interfaces=[{"measured": True, "force_discrepancy": 0.01, "moment_discrepancy": 0.051}]))[0] == C.UNVERIFIED
    assert L.transfer_gate(dict(good, status="SUPPORT_TRANSFER_INVALID"))[0] == C.UNVERIFIED
    assert L.transfer_gate(dict(good, status="SUBMODEL_STALE"))[0] == C.UNVERIFIED
    assert L.transfer_gate(dict(good, interfaces=[{"measured": False, "force_discrepancy": 0, "moment_discrepancy": 0}]))[0] == C.UNVERIFIED


def test_cut_problem_only_counts_admitted_scl():
    rec = lambda cuts, admitted: {"admitted": admitted, "cut_pieces": cuts}
    assert not L.cut_problem([rec([0, 0, 0], True), rec([1, 0, 0], False)])
    assert L.cut_problem([rec([0, 0, 0], True), rec([0, 2, 0], True)])


def test_local_gates_aggregate_cases_and_zones():
    calls = []

    def runner(zone, case):
        calls.append((zone, case))
        status = {("support_zone", "vertical"): C.PASS, ("support_zone", "lateral"): C.PASS, ("load_introduction", "vertical"): C.PASS,
                  ("load_introduction", "lateral"): C.FAIL}[(zone, case)]
        return {"zone": zone, "case": case, "status": status, "reason": "x"}
    out = L.local_gates(runner, workers=2)
    assert sorted(calls) == sorted((z, c) for z in L.ZONES for c in ("vertical", "lateral"))
    assert out["support_zone"]["status"] == C.PASS and out["load_introduction"]["status"] == C.FAIL

    def runner2(zone, case):
        if (zone, case) == ("support_zone", "lateral"):
            raise TimeoutError
        return {"zone": zone, "case": case, "status": C.PASS, "reason": "ok"}
    out = L.local_gates(runner2, workers=1)
    assert out["support_zone"]["status"] == C.UNVERIFIED and "CAMPAIGN_TIME_BUDGET" in out["support_zone"]["reason"] and out["load_introduction"]["status"] == C.PASS


def test_the_span_is_doubled_once_and_only_when_an_scl_fell_in_the_cut():
    from unittest.mock import patch
    calls = []

    def fake(cut_first, cut_second):
        def run(exe, base, ids, design, case, zone, workdir, **kwargs):
            calls.append((kwargs.get("span"), kwargs.get("doubled", False)))
            problem = cut_first if len(calls) == 1 else cut_second
            return {"zone": zone, "case": case, "span_m": kwargs.get("span") or 0.03, "cut_problem": problem, "doubled_span": kwargs.get("doubled", False),
                    "status": C.UNVERIFIED if problem else C.PASS, "reason": "SCL_IN_CUT_ZONE" if problem else "ALL_ADMITTED_SCL_PASS"}
        return run
    with patch.object(L, "_run_once", fake(False, False)):
        record = L.run_zone("exe", "base", {}, BOX, "vertical", "support_zone", "w")
    assert calls == [(None, False)] and record["status"] == C.PASS and "first_attempt" not in record      # no problem: one run, no enlargement
    calls.clear()
    with patch.object(L, "_run_once", fake(True, False)):
        record = L.run_zone("exe", "base", {}, BOX, "vertical", "support_zone", "w")
    assert calls == [(None, False), (0.06, True)] and record["status"] == C.PASS and record["doubled_span"] and record["first_attempt"]["span_m"] == 0.03
    calls.clear()
    with patch.object(L, "_run_once", fake(True, True)):
        record = L.run_zone("exe", "base", {}, BOX, "vertical", "support_zone", "w")
    assert len(calls) == 2 and record["status"] == C.UNVERIFIED and record["reason"] == "SCL_IN_CUT_ZONE"                # persists: UNVERIFIED, never a third run
    calls.clear()
    with patch.object(L, "_run_once", fake(True, False)):
        L.run_zone("exe", "base", {}, BOX, "vertical", "support_zone", "w", doubled=True, span=0.06)
    assert len(calls) == 1                                                                                           # an already enlarged run is not enlarged again


def _item(values_mb, values_m, *, nodal=None, thickness=1.4e-3):
    """An SCL item as the API returns it: the line-level data per level and the two series."""
    nominal = [thickness / n for n in LAYERS4]
    sizes = [2.0 * thickness / n for n in LAYERS4]
    levels = [{"resolution": r, "membrane_vm": m, "membrane_bending_vm": v, "surface_vm": [v, v], "peak_tensor": 7 * MPA, "peak_difference": 3 * MPA, "cut_pieces": 0, "pieces": 4, "elements": 3,
               "thickness": thickness, "local_size": size, "layers": n, "nodal": (nodal[k] if nodal else {"conforming": False})}
              for k, (r, m, v, size, n) in enumerate(zip(nominal, values_m, values_mb, sizes, LAYERS4))]

    def view(values):
        return {"levels": [{"resolution": r, "value": v, "converged": True, "residual": 1e-9, "solver_tolerance": 1e-8} for r, v in zip(nominal, values)], "confidence": "FAIR",
                "evidence_verified": True, "stress_evidence": {"status": "CONVERGED", "increment_ratio": 0.5, "robust_increment_ratio": 0.0}}
    return {"levels": levels, "membrane_bending": view(values_mb), "membrane": view(values_m)}


def test_scl_record_discards_outside_the_admitted_window_and_keeps_the_peak_unassessed():
    mb, m = power_series(100 * MPA, 18 * MPA, 1.0), power_series(60 * MPA, 10.8 * MPA, 1.0)
    item = _item(mb, m)
    line = {"id": "web/x0/s0", "wall": "web", "kind": "grid", "x": 0.0114, "along": 0.0, "thickness": 0.0014}
    inside = L.scl_record(line, item, (0.010, 0.018), L.allowable())
    assert inside["admitted"] and inside["verdict"]["status"] == C.PASS and inside["peak"]["status"] == "NOT_ASSESSED" and not inside["nodal_plane"]["conforming"]
    assert set(k for k in inside["verdict"] if isinstance(inside["verdict"][k], dict)) == {"membrane_bending", "membrane"}      # no nodal series off a mesh plane
    outside = L.scl_record(dict(line, x=0.025), item, (0.010, 0.018), L.allowable())
    assert not outside["admitted"] and outside["discard_reason"] == "WITHIN_CUT_EXCLUSION_OR_SLEEVE"
    broken = L.scl_record(line, {"levels": [{"error": "SCL leaves the solid"}, {}, {}], "membrane_bending": {"error": "x"}, "membrane": None}, (0.010, 0.018), L.allowable())
    assert broken["verdict"]["status"] == C.UNVERIFIED and broken["verdict"]["reason"] == "SCL_NOT_EVALUATED"
    # on a conforming plane at every level the nodal series join the verdict, and a nodal series that does not pass keeps the line open
    nodal = lambda values: [{"conforming": True, "membrane_bending_vm": v, "membrane_vm": 0.6 * v} for v in values]
    on_plane = L.scl_record(line, _item(mb, m, nodal=nodal(mb)), (0.010, 0.018), L.allowable())
    assert on_plane["nodal_plane"]["conforming"] and set(k for k in on_plane["verdict"] if isinstance(on_plane["verdict"][k], dict)) == {k for k, _ in L.VARIANTS}
    assert on_plane["verdict"]["status"] == C.PASS and on_plane["nodal_membrane_bending_vm_Pa"] == mb
    worse = L.scl_record(line, _item(mb, m, nodal=nodal([1.6 * x for x in mb])), (0.010, 0.018), L.allowable())
    assert worse["verdict"]["status"] in (C.UNVERIFIED, C.FAIL) and worse["verdict"]["conservative_Pa"] > inside["verdict"]["conservative_Pa"]
    partly = L.scl_record(line, _item(mb, m, nodal=nodal(mb)[:3] + [{"conforming": False}]), (0.010, 0.018), L.allowable())
    assert not partly["nodal_plane"]["conforming"] and "nodal_membrane" not in partly["verdict"]                         # conforming at EVERY level or no nodal series


def test_mesh_quality_goes_in_batches_and_aggregates_the_minimum_near_the_union():
    calls = []

    class Host:
        def data(self, name, **args):
            calls.append((name, len(args["lines"]) // 6, args["radius"], args["near_threshold"], args["far_threshold"]))
            k = len(calls)
            return {"elements": 1000, "lines": len(args["lines"]) // 6, "scaled_jacobian_min": 0.05, "near_elements": 100 * k, "near_scaled_jacobian_min": 0.3 - 0.01 * k,
                    "below_near_threshold_near": 1 if k == 3 else 0, "below_far_threshold": 0}
    lines = [{"start": [0.01, 0.0, 0.0], "end": [0.01, 0.0, 0.0014]} for _ in range(50)]
    out = L.mesh_quality(Host(), [11, 12], lines, 0.0014)
    assert [c[1] for c in calls] == [24, 24, 2, 24, 24, 2]                                           # 4095 bytes of arguments: batches of 24 lines
    assert all(abs(c[2] - 2 * 0.0014) < 1e-15 and c[3] == 0.2 and c[4] == 0.02 for c in calls)    # the radius is 2 t_max, the thresholds are the policy
    first, second = out
    assert first["lines"] == 50 and first["batches"] == 3 and abs(first["near_scaled_jacobian_min"] - 0.27) < 1e-12 and first["below_near_threshold_near"] == 1 and first["near_elements"] == 300
    assert second["below_near_threshold_near"] == 0 and abs(second["near_scaled_jacobian_min"] - 0.24) < 1e-12 or second["batches"] == 3


def test_near_zone_extent_covers_the_admitted_window_and_the_radius():
    for family, design in (("box", THIN_BOX), ("ibeam", IBEAM)):
        t = max(w["thickness"] for w in L.walls(family, design))
        for zone in L.ZONES:
            span = L.span_for(design, family, zone)
            window = L.admitted_x(zone, span, L.d_cut(design, family))
            reach = L.near_zone_extent(family, design, zone, window) * t
            assert reach >= (window[1] - L.PAD_M if zone == "support_zone" else (P.BOOM_LENGTH_M - L.PAD_M) - window[0]) + 2 * t - 1e-12
            assert reach >= (5 if zone == "support_zone" else 3) * t - 1e-12                         # the lines at 3 t (support) or 1 t (load) from the plane plus the radius 2 t of their neighbourhoods


# ------------------------------------------------------------------------------------------------------------- the real thing
# Memory requirement of the end-to-end zone run (Phase 24A, B4). The finest local T10 level (6 layers) is admitted against the host's solve memory budget (src/structural/budget.c,
# half of the available memory unless LAB_SOLVE_MEMORY_MB says otherwise) and is estimated at 10.4 GiB; the run therefore needs a budget of 10.5 GiB, which is about 21 GiB of free memory
# with the default fraction. On a 16 GB Mac the budget is 4 GiB and the solve is refused with MEMORY_BUDGET_EXCEEDED, after the coarse levels (minutes) had already been paid for; on the DGX
# (116 GiB free, budget 57 GiB) the workflow passes in about twenty minutes. The test now says so before it spends anything, and checks that the figure above still holds.
REQUIRED_SOLVE_BUDGET_GIB = 10.5


class Skip(Exception):
    """A requirement of the host that is not met: reported as an explicit, counted SKIP (never as a pass, never as a failure)."""
GIB = 2.0 ** 30


def require_solve_budget(host):
    memory = host.data("compute.inspect")["host_memory"]
    budget = memory["solve_budget_bytes"] / GIB
    if budget < REQUIRED_SOLVE_BUDGET_GIB:
        raise Skip(
            f"test_default_box_support_zone_end_to_end needs a solve memory budget of at least {REQUIRED_SOLVE_BUDGET_GIB} GiB (its finest local T10 level is estimated at 10.4 GiB), "
            f"and this host allows {budget:.2f} GiB (source: {memory['solve_budget_source']}, {memory['available_bytes'] / GIB:.1f} GiB of memory available). Raise the budget with "
            f"LAB_SOLVE_MEMORY_MB={int(REQUIRED_SOLVE_BUDGET_GIB * 1024) + 1} (that much memory must really be free), or run this workflow on a larger host (the DGX passes in about 20 minutes). Nothing was run.")


def test_default_box_support_zone_end_to_end():
    """The whole zone on the real API (GPU when the host has one, otherwise CPU: minutes to an hour): parent shell with the pad / sleeve fixture, the four graded thin-wall local T10 solves (2, 3, 4 and
    6 layers), 72 grid SCLs plus the hotspots on every level, the transfer gate, the per-SCL tables, the section equilibrium and the mesh quality of every
    level. The outcome (PASS or UNVERIFIED) is data; the structure is the test."""
    from bootstrap import bootstrap
    with tempfile.TemporaryDirectory(dir=ROOT / "tmp") as temp:
        ids, base = bootstrap(exe, P.FAMILIES["box"], Path(temp) / "base")
        with LabHost(exe, base, "budget-probe", request_timeout=60, solve_timeout=60, compute="cpu") as probe:
            probe.open_session("Read the solve memory budget of this host", permissions=5)
            require_solve_budget(probe)
        record = L.run_zone(exe, base, ids, BOX, "vertical", "support_zone", temp, tag="unit", compute="auto", timeout=7000)
        error = record.get("error")
        assert error is None, (error if "MEMORY_BUDGET_EXCEEDED" not in str(error) else f"{error} -- the declared requirement of this test is {REQUIRED_SOLVE_BUDGET_GIB} GiB of solve budget; the host admitted less than a level needs")
        assert record["policy_hash"] == L.policy_hash() and record["span_m"] == 0.04 and abs(record["d_cut_m"] - 0.012) < 1e-12
        assert len(record["levels"]) == 4 and [l["layers"] for l in record["levels"]] == list(L.LAYERS) == [2, 3, 4, 6]
        sizes = [l["elements"] for l in record["levels"]]
        assert sizes == sorted(sizes) and sizes[-1] > 3 * sizes[0]                               # a ladder of similar meshes: the element count grows with the layers
        for level in record["levels"]:
            mesh = level["mesh"]
            assert mesh["thin_layers"] == level["layers"] and mesh["dihedral_max_deg"] <= 90 + 1e-6 and mesh["dihedral_min_deg"] >= 5 and mesh["aspect_ratio_max"] <= 3 * L.THIN_WALL["max_factor"]
            quality = level["quality"]
            assert quality["below_near_threshold_near"] == 0 and quality["below_far_threshold"] == 0 and quality["near_scaled_jacobian_min"] >= 0.2 and quality["scaled_jacobian_min"] >= 0.02
            assert level["memory_estimate_bytes"] > 0 and level["memory_budget_bytes"] >= level["memory_estimate_bytes"] and level["seconds"] > 0
            assert level["memory_estimate_bytes"] <= REQUIRED_SOLVE_BUDGET_GIB * GIB, (level["memory_estimate_bytes"] / GIB, "GiB: the requirement declared above is out of date")
            assert len(level["section_equilibrium"]) == len(record["section_planes_m"]) >= 3
            for k, section in enumerate(level["section_equilibrium"]):
                assert section["area_m2"] > 0 and all(math.isfinite(section[key]) for key in ("shear_error", "axial_error", "moment_error", "force_error"))
                if k:                                                                       # away from the sleeve edge (a singular plane, large coarse-level deviation): evidence with a wide bound, the figures are data
                    assert section["shear_error"] < 0.5 and section["moment_error"] < 0.5 and section["axial_error"] < 1.0
        assert len(record["section_convergence"]) == len(record["section_planes_m"]) and all(len(r["force_change"]) == 3 for r in record["section_convergence"])
        assert record["transfer"]["measured_interfaces"] >= 1 and record["transfer"]["worst_discrepancy"] is not None
        grid_ids = {l["id"] for l in L.grid("box", BOX, "support_zone")}
        assert grid_ids <= {s["id"] for s in record["scls"]} and not record["cut_problem"]
        for scl in record["scls"]:
            assert scl["admitted"] and len(scl["levels"]) == 4 and all(l["pieces"] >= 1 and l["local_size"] > 0 and l["layers"] in L.LAYERS for l in scl["levels"]) and scl["peak"]["status"] == "NOT_ASSESSED"
            assert all(r is not None for r in scl["local_size_over_thickness"])
            assert all(c == 0 for c in scl["cut_pieces"]) and scl["verdict"]["status"] in (C.PASS, C.UNVERIFIED, C.FAIL)
        assert not record["quality_problem"] and record["status"] in (C.PASS, C.UNVERIFIED, C.FAIL) and record["verdict"]["governing"]["id"]
        on_plane = [s for s in record["scls"] if s["nodal_plane"]["conforming"]]
        assert on_plane and all("nodal_membrane_bending" in s["verdict"] for s in on_plane)                   # the lines at k t of the thinnest wall are on mesh planes at every level
        nodal_sections = [sec["nodal"] for level in record["levels"] for sec in level["section_equilibrium"] if sec["nodal"]["conforming"]]
        assert nodal_sections and all(n["identity_force"] < 1e-9 and n["identity_moment"] < 1e-9 for n in nodal_sections)   # the identity holds to round-off at the production tolerance
        # the per-level quantities satisfy their own definitions: bending is in-plane only, so the six-component diagnostic is never the verdict value
        for scl in record["scls"]:
            for level in scl["levels"]:
                assert level["membrane_bending_vm"] >= 0 and level["membrane_vm"] >= 0 and max(level["surface_vm"]) == level["membrane_bending_vm"]


if __name__ == "__main__":
    skipped = []
    for name, function in sorted(globals().items()):
        if name.startswith("test_") and callable(function):
            try:
                function()
            except Skip as reason:
                skipped.append(name)
                print("SKIP", name, "-", reason)
                continue
            print("PASS", name)
    print("Local linearized stress policy: PASS" + (f" ({len(skipped)} SKIPPED for the memory budget of this host: {', '.join(skipped)})" if skipped else ""))
