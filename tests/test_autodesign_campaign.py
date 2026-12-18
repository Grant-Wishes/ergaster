"""Phase 21 campaign-hardening tests that need no laboratory: dominance and fronts, evidence precedence, crash-safe persistence, the family cost skip.

    python3 tests/test_autodesign_campaign.py

Everything here is deterministic. The tests that drive a real `labctl` are in tests/test_autodesign_pool.py and the bounded campaign.
"""
import itertools
import json
import os
import random
import sys
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(ROOT / "tools" / "autodesign"))
import certification as C   # noqa: E402
import ranking as R         # noqa: E402
import store as S           # noqa: E402


def rec(family="box", status=R.SCREENED, mass=0.15, disp=1.0e-3, opt=None, cons=None, cv=0.0, design=None, **kw):
    design = design or {"W": 40.0 + mass * 100, "H": 30.0, "tw": 3.0, "tf": 3.0}
    return R.record(family, design, status, mass_kg=mass, disp_m=disp, disp_opt_m=opt, disp_cons_m=cons, cv=cv, **kw)


# ---- A-G: the dominance policy -------------------------------------------------------------------------------------------------------------
def test_a_certified_is_not_displaced_by_a_lighter_unverified_candidate():
    certified = rec(status=R.GLOBAL_PASS, mass=0.1391, disp=1.145e-3)
    lighter = rec(status=R.SCREENED, mass=0.120, disp=1.0e-3, attempted=True, reason="BUCKLING_UNVERIFIED")
    assert not R.dominates(lighter, certified), "missing evidence is not an advantage, whatever the mass"
    assert not R.dominates(certified, lighter), "the lighter hypothesis is not removed by a heavier certificate either"
    assert {r["id"] for r in R.certified_front([certified, lighter])} == {certified["id"]}
    assert {r["id"] for r in R.exploratory_front([certified, lighter])} == {certified["id"], lighter["id"]}


def test_a2_a_certified_candidate_removes_a_screened_one_only_on_interval_terms():
    certified = rec(status=R.GLOBAL_PASS, mass=0.140, disp=1.0e-3, cons=1.05e-3)
    heavier_worse = rec(status=R.SCREENED, mass=0.150, disp=1.2e-3, opt=1.1e-3)       # even its optimistic point is dominated
    heavier_but_maybe_stiffer = rec(status=R.SCREENED, mass=0.150, disp=1.2e-3, opt=0.9e-3)   # its optimistic deflection beats the certified bound
    assert R.dominates(certified, heavier_worse)
    assert not R.dominates(certified, heavier_but_maybe_stiffer), "the calibrated optimism keeps a possibly better point alive"
    assert {r["id"] for r in R.exploratory_front([certified, heavier_worse, heavier_but_maybe_stiffer])} == {certified["id"], heavier_but_maybe_stiffer["id"]}


def test_b_feasible_versus_physically_infeasible():
    for feasible in (rec(status=R.GLOBAL_PASS, mass=0.30, disp=1.0e-3), rec(status=R.SCREENED, mass=0.30, disp=1.0e-3)):
        infeasible = rec(status=R.INFEASIBLE, mass=0.10, disp=0.5e-3, cv=0.02)     # lighter and stiffer on paper, but it violates a limit
        assert R.dominates(feasible, infeasible) and not R.dominates(infeasible, feasible)
    assert not R.front([rec(status=R.INFEASIBLE, cv=0.1)], (R.GLOBAL_PASS, R.SCREENED))


def test_c_unverified_versus_solver_failed():
    unverified = rec(status=R.SCREENED, mass=0.2, attempted=True, reason="CLUSTER_TRUNCATED")
    failed = rec(status="SOLVER_FAILED", mass=0.1, disp=0.1e-3)
    assert not R.dominates(unverified, failed) and not R.dominates(failed, unverified)


def test_d_timeout_versus_infeasible():
    timeout = rec(status="TIMEOUT", mass=0.1)
    infeasible = rec(status=R.INFEASIBLE, mass=0.3, cv=0.5)
    for other in (infeasible, rec(status=R.GLOBAL_PASS), rec(status="MODEL_INVALID")):
        assert not R.dominates(timeout, other) and not R.dominates(other, timeout)
    assert R.certified_front([timeout]) == [] and R.exploratory_front([timeout]) == []
    assert R.censored_counts([timeout, rec(status="TIMEOUT", mass=0.2, family="channel")]) == {"box": {"TIMEOUT": 1}, "channel": {"TIMEOUT": 1}}


def test_e_two_feasible_candidates():
    a = rec(status=R.GLOBAL_PASS, mass=0.14, disp=1.2e-3)
    b = rec(status=R.GLOBAL_PASS, mass=0.23, disp=0.9e-3)
    c = rec(status=R.GLOBAL_PASS, mass=0.25, disp=1.3e-3)
    assert not R.dominates(a, b) and not R.dominates(b, a)       # different trade-off: both on the front
    assert R.dominates(a, c) and R.dominates(b, c)
    assert {r["id"] for r in R.certified_front([a, b, c])} == {a["id"], b["id"]}


def test_f_violations_of_different_severity():
    small, large = rec(status=R.INFEASIBLE, cv=0.01), rec(status=R.INFEASIBLE, cv=0.30, mass=0.05)
    assert R.dominates(small, large) and not R.dominates(large, small)       # the smaller violation wins whatever the mass


def test_g_missing_evidence_is_screened_not_certified_and_not_infeasible():
    for reason in ("BUCKLING_UNVERIFIED", "BUDGET_EXCEEDED_PREDICTED", "CLUSTER_TRUNCATED", "MODAL_OR_MESH_EVIDENCE_GATE"):
        r = rec(status=R.SCREENED, attempted=True, reason=reason)
        assert r["status"] == R.SCREENED and r["attempted"] and r["reason"] == reason
        assert r not in R.certified_front([r]) and r in R.exploratory_front([r])
    try:
        R.record("box", {"W": 1}, "FEASIBLE", mass_kg=1, disp_m=1)
    except ValueError:
        pass
    else:
        raise AssertionError("an unknown status must be refused: the vocabulary is closed")


def test_dominance_is_a_strict_partial_order():
    rng = random.Random(21)
    pool = []
    for i in range(60):
        status = rng.choice([R.GLOBAL_PASS, R.SCREENED, R.INFEASIBLE, R.SCREENED, R.GLOBAL_PASS, "TIMEOUT"])
        mass, disp = rng.uniform(0.1, 0.4), rng.uniform(0.5e-3, 2.5e-3)
        band = rng.uniform(0, 0.15)
        pool.append(rec(status=status, mass=mass, disp=disp, opt=disp * (1 - band), cons=disp * (1 + band / 2), cv=rng.uniform(0, 1) if status == R.INFEASIBLE else 0.0,
                        design={"W": i, "H": 30.0, "tw": 3.0, "tf": 3.0}))
    for a in pool:
        assert not R.dominates(a, a)
    for a, b in itertools.permutations(pool, 2):
        if R.dominates(a, b):
            assert not R.dominates(b, a), "asymmetry"
    for a, b, c in itertools.permutations(pool, 3):
        if R.dominates(a, b) and R.dominates(b, c):
            assert R.dominates(a, c), ("transitivity", a["status"], b["status"], c["status"])
    ex = R.exploratory_front(pool)
    assert all(r["status"] in (R.GLOBAL_PASS, R.SCREENED) for r in ex)
    assert all(any(r is e for e in ex) for r in pool if r["status"] == R.GLOBAL_PASS and not any(R.dominates(o, r) for o in pool if o["status"] == R.GLOBAL_PASS)), \
        "a certified candidate that no certified candidate dominates stays on the exploratory front"


# ---- the Phase 20 family rule --------------------------------------------------------------------------------------------------------------
def test_family_skip_needs_a_certified_leader_and_looks_at_both_objectives():
    box_screened = rec("box", R.SCREENED, mass=0.139, disp=1.145e-3, opt=1.09e-3, design={"W": 40.0, "H": 30.0, "tw": 3.0, "tf": 3.0})
    ibeam = [rec("ibeam", R.SCREENED, mass=0.225, disp=0.89e-3, opt=0.89e-3, design={"bf": 40.0 + i, "H": 40.0, "tw": 3.0, "tf": 3.0}) for i in range(3)]
    # Phase 20 reproduction: the box mass was only a SCREENING value (nothing certified) and the I-beam is 62 % heavier -> the old rule skipped the I-beam
    assert 0.225 > 0.139 * 1.15
    decision = R.cost_skip([box_screened] + ibeam, "ibeam")
    assert decision == {**decision, "skip": False, "reason": "NO_CERTIFIED_LEADER"}, decision
    box_certified = rec("box", R.GLOBAL_PASS, mass=0.139104, disp=1.145e-3, cons=1.18e-3, design={"W": 40.0, "H": 30.0, "tw": 3.0, "tf": 3.0})
    decision = R.cost_skip([box_certified] + ibeam, "ibeam")
    assert not decision["skip"] and decision["reason"] == "NOT_DOMINATED", "the I-beam is stiffer (0.89 against 1.145 mm): not dominated in (mass, deflection)"
    stiff_enough = rec("box", R.GLOBAL_PASS, mass=0.139104, disp=0.80e-3, cons=0.82e-3, design={"W": 50.0, "H": 50.0, "tw": 3.0, "tf": 3.0})
    decision = R.cost_skip([stiff_enough] + ibeam, "ibeam")
    assert decision["skip"] and decision["reason"] == "COST_SKIP" and decision["leader"] == stiff_enough["id"], decision
    assert "never" in decision["note"] or "not a finding" in decision["note"]
    assert R.cost_skip([box_certified], "channel")["reason"] == "NO_SCREENED_CANDIDATE"


# ---- identity and the archive -------------------------------------------------------------------------------------------------------------
def test_candidate_identity_is_stable_and_independent_of_order():
    a = R.candidate_id("ibeam", {"bf": 40.0, "H": 40.0, "tw": 3.0, "tf": 3.0})
    b = R.candidate_id("ibeam", {"tf": 3.0, "tw": 3.0, "H": 40.0, "bf": 40.0 + 1e-9})
    assert a == b and a.startswith("ibeam-") and len(a) == len("ibeam-") + 8
    assert a != R.candidate_id("channel", {"bf": 40.0, "H": 40.0, "tw": 3.0, "tf": 3.0})
    assert a != R.candidate_id("ibeam", {"bf": 40.01, "H": 40.0, "tw": 3.0, "tf": 3.0})
    assert R.candidate_name("ibeam", {"bf": 40.0, "H": 40.0, "tw": 3.0, "tf": 3.0}) == "ibeam bf40.0 H40.0 tw3.00 tf3.00"


def test_archive_merges_evidence_persists_atomically_and_keeps_provenance():
    with tempfile.TemporaryDirectory() as tmp:
        path = Path(tmp) / "archive.json"
        archive = R.Archive(path)
        screened = rec("ibeam", R.SCREENED, mass=0.23, disp=0.9e-3, level="F2", design={"bf": 40.0, "H": 40.0, "tw": 3.0, "tf": 3.0}, screening={"decision": "PROMOTE_LIKELY"})
        archive.put(screened, "screened")
        certified = dict(screened, status=R.GLOBAL_PASS, level="GLOBAL_PASS", attempted=True, reason="ALL_EXPLICIT_GATES_PASSED")
        archive.put(certified, "certified")
        archive.save()
        again = R.Archive(path)
        merged = again.get(screened["id"])
        assert merged["status"] == R.GLOBAL_PASS and merged["screening"] == {"decision": "PROMOTE_LIKELY"} and [h["event"] for h in merged["history"]] == ["screened", "certified"]
        assert again.counts() == {"ibeam": {R.GLOBAL_PASS: 1}} and again.fronts()["certified"] == [screened["id"]]
        assert not [p for p in Path(tmp).iterdir() if p.name.startswith(".")], "no temporary file survives a save"


# ---- evidence precedence ---------------------------------------------------------------------------------------------------------------------
def test_a_certain_fail_is_not_hidden_by_a_later_timeout():
    gates = {"geometry": {"status": "PASS"}, "displacement_vertical": {"status": "FAIL"}, "modal": {"status": "TIMEOUT"}}
    assert C.overall(gates) == ("INFEASIBLE", "displacement_vertical")
    assert C.overall({"modal": {"status": "TIMEOUT"}, "buckling_vertical": {"status": "UNVERIFIED"}}) == ("TIMEOUT", "modal")
    assert C.overall({"modal": {"status": "SOLVER_FAILED"}, "buckling_vertical": {"status": "UNVERIFIED"}}) == ("SOLVER_FAILED", "modal")
    assert C.overall({"buckling_vertical": {"status": "UNVERIFIED"}, "modal": {"status": "PASS"}}) == ("UNVERIFIED", "buckling_vertical")
    assert C.overall({"modal": {"status": "PASS"}, "t10": {"status": "NOT_REQUIRED"}})[0] == "GLOBAL_PASS"
    assert C.status_summary(gates) == {"displacement_vertical": "FAIL", "modal": "TIMEOUT"}


# ---- crash-safe persistence --------------------------------------------------------------------------------------------------------------------
def test_atomic_write_leaves_the_old_file_when_the_write_dies():
    with tempfile.TemporaryDirectory() as tmp:
        path = Path(tmp) / "state.json"
        S.atomic_json(path, {"v": 1})
        orig_replace = os.replace
        os.replace = lambda *a, **k: (_ for _ in ()).throw(KeyboardInterrupt())      # the process dies between the temporary file and the rename
        try:
            try:
                S.atomic_json(path, {"v": 2})
            except KeyboardInterrupt:
                pass
        finally:
            os.replace = orig_replace
        assert json.loads(path.read_text()) == {"v": 1}, "a reader still sees the last complete file"
        # a truncated file (a writer that was not atomic) is quarantined and read as missing
        path.write_text('{"v": 3, "pa')
        assert S.read_json(path, default="MISSING") == "MISSING" and (Path(tmp) / "state.json.corrupt").exists() and not path.exists()


def test_study_cache_reuses_completed_studies_and_respects_the_budget_of_censored_ones():
    with tempfile.TemporaryDirectory() as tmp:
        cache = S.StudyCache(tmp, "code-a")
        k = cache.key(family="channel", metric="buckling", lateral=True, design={"bf": 32.5})
        assert cache.get(k) is None
        cache.put(k, {"ok": True, "evidence": {"levels": [1, 2, 3]}}, budget_s=900, seconds=412.0)
        hit = cache.get(k, budget_s=3600)
        assert hit["cached"] and hit["cached_seconds"] == 412.0 and hit["evidence"]["levels"] == [1, 2, 3]
        timeout = cache.key(family="channel", metric="buckling", lateral=True, design={"bf": 40.0})
        cache.put(timeout, {"ok": False, "outcome": "TIMEOUT", "error": "no reply"}, budget_s=900, seconds=902.0)
        assert cache.get(timeout, budget_s=900)["outcome"] == "TIMEOUT", "the same budget would only repeat the censoring"
        assert cache.get(timeout, budget_s=600)["outcome"] == "TIMEOUT"
        assert cache.get(timeout, budget_s=1800) is None, "a larger budget is new information: the study is run again"
        failed = cache.key(family="channel", metric="stress", design={"bf": 1})
        cache.put(failed, {"ok": False, "outcome": "SOLVER_FAILED"}, budget_s=300)
        assert cache.get(failed, budget_s=300) is None, "a solver failure may be transient: never replayed as evidence"
        assert cache.stats["hits"] == 1 and cache.stats["censored_reused"] == 2 and cache.stats["censored_retried"] == 1
        assert S.StudyCache(tmp, "code-b").key(family="channel", metric="buckling", lateral=True, design={"bf": 32.5}) != k, "another solver binary is another experiment"


def test_journal_survives_a_line_cut_by_a_kill():
    with tempfile.TemporaryDirectory() as tmp:
        journal = S.Journal(Path(tmp) / "journal.jsonl")
        journal.add("stage_start", stage="search")
        journal.add("candidate", id="box-1", status="SCREENED")
        with open(journal.path, "a") as handle:
            handle.write('{"t": 1, "event": "stage_en')           # killed in the middle of a write
        events = journal.events()
        assert [e["event"] for e in events] == ["stage_start", "candidate"]


# ---- robustness ------------------------------------------------------------------------------------------------------------------------
def test_robust_statement_counts_what_the_sample_can_support():
    import robust as ROB
    # Clopper-Pearson against known values: 0 failures in 40 at 95 % -> 0.05^(1/40); 299 samples are needed for 0.99
    assert abs(ROB.clopper_pearson_lower(40, 40) - 0.05 ** (1 / 40)) < 1e-9 and abs(ROB.clopper_pearson_lower(40, 40) - 0.9278) < 1e-3
    assert ROB.clopper_pearson_lower(0, 40) == 0.0 and ROB.clopper_pearson_upper(40, 40) == 1.0 and 0.05 < ROB.clopper_pearson_upper(0, 40) < 0.09
    import math
    assert math.ceil(math.log(0.05) / math.log(0.99)) == 299
    limits = {"delta_max": 2e-3, "f_min": 400.0, "sigma_allow": 184e6}
    nominal = {"disp_z_m": 1.0e-3, "nominal_stress_z_Pa": 100e6, "nominal_stress_y_Pa": 100e6, "f1_modal_Hz": 450.0}
    anchor = {"disp": 1.1e-3, "f1": 440.0, "stress_v": 110e6, "stress_l": 110e6}
    freq = lambda m: m["f1_modal_Hz"]
    ok = [{"ok": True, "metrics": dict(nominal, disp_z_m=1.0e-3 * (1 + .002 * i), f1_modal_Hz=450.0 * (1 - .0005 * i))} for i in range(40)]
    r = ROB.assess(ok, nominal, limits, random.Random(1), anchor=anchor, frequency_of=freq, n_scale=50)
    assert r["evaluated"] == 40 and r["physical_failures"] == 0 and r["numerical_failures"] == 0 and abs(r["geometry"]["lower_bound_numerical_as_failure"] - 0.9278) < 1e-3
    assert r["status"] in ("ROBUST_FAILED", "ROBUST_NOT_ASSESSED", "ROBUST_DEMONSTRATED") and "299" in r["statement"] and "model estimate" in r["statement"]
    # reproducible: the same seed, the same statement; a different seed changes only the model draws, never the geometry counts
    again = ROB.assess(ok, nominal, limits, random.Random(1), anchor=anchor, frequency_of=freq, n_scale=50)
    assert again["model"]["estimate"] == r["model"]["estimate"] and again["statement"] == r["statement"]
    # numerical failures are separate from physical ones, never dropped, and widen the interval in the honest direction
    mixed = ok[:30] + [{"ok": False, "outcome": "TIMEOUT", "error": "no reply"}] * 4 + [{"ok": False, "outcome": "SOLVER_FAILED"}] * 2 + ok[30:34]
    m = ROB.assess(mixed, nominal, limits, random.Random(1), anchor=anchor, frequency_of=freq, n_scale=50)
    assert m["numerical_failures"] == 6 and m["physical_failures"] == 0 and m["geometry_samples"] == 40 and m["evaluated"] == 34
    assert {x["outcome"] for x in m["numerical_failure_list"]} == {"TIMEOUT", "SOLVER_FAILED"}
    assert m["geometry"]["lower_bound_numerical_as_failure"] < m["geometry"]["upper_bound_numerical_as_pass"] and "6 further samples failed numerically" in m["statement"]
    assert m["geometry"]["lower_bound_numerical_as_failure"] == ROB.clopper_pearson_lower(34, 40), "numerical failures count as failures in the lower bound"
    assert m["model"]["estimate_numerical_as_failure"] < m["model"]["estimate"] < m["model"]["estimate_numerical_as_pass"] + 1e-12
    # a physical failure is a physical failure: the geometry that violates a limit at nominal scale
    bad = ok[:39] + [{"ok": True, "metrics": dict(nominal, disp_z_m=2.5e-3)}]
    b = ROB.assess(bad, nominal, limits, random.Random(1), anchor=anchor, frequency_of=freq, n_scale=50)
    assert b["physical_failures"] == 1 and b["status"] == "ROBUST_FAILED" and b["worst_margin"]["deflection"] < 0
    # nothing evaluated: UNVERIFIED, not a pass
    n = ROB.assess([{"ok": False, "outcome": "SOLVER_FAILED"}] * 5, nominal, limits, random.Random(1), anchor=anchor, frequency_of=freq)
    assert n["status"] == "ROBUST_NOT_ASSESSED" and not n["demonstrated"] and n["evaluated"] == 0


def test_a_damaged_state_file_never_corrupts_a_campaign():
    with tempfile.TemporaryDirectory() as tmp:
        path = Path(tmp) / "archive.json"
        archive = R.Archive(path)
        archive.put(rec("box", R.SCREENED, mass=.2, design={"W": 40.0, "H": 30.0, "tw": 3.0, "tf": 3.0}), "screen")
        archive.save()
        path.write_text(path.read_text()[:100])                       # truncated by a dying writer that was not atomic
        again = R.Archive(path)
        assert again.all() == [] and (Path(tmp) / "archive.json.corrupt").exists(), "quarantined, read as empty, never raised"


def test_a_published_parameter_is_the_design_as_its_cad_expression():
    import problem as P
    design = {"W": 36.89628414880779, "H": 46.75205187646823, "tw": 1.512652143795471, "tf": 1.9351694644438202}
    assert P.fmt_mm(design["W"]) == "36.8963 mm" and abs(P.expression_value_m(design["W"]) - 0.0368963) < 1e-15
    assert all(abs(P.expression_value_m(v) - v * 1e-3) < 5e-8 for v in design.values()), "six significant digits: below 0.05 micrometre"
    assert P.expression_value_m(3.0) == 3.0 * 1e-3


# ---- the time budget -----------------------------------------------------------------------------------------------------------------------
LHS7 = dict(bf=32.543868980558145, H=55.755088600268074, tw=5.938207669049872, tf=3.6980006977284594)


def test_cost_model_brackets_the_measured_ladders():
    import budget as B
    ladder = B.predict_ladder("channel", LHS7, "cuda")
    assert [round(l["size_m"] * 1e3, 2) for l in ladder["levels"]] == [10.0, 5.0, 2.5, 1.25]
    for level, measured in zip(ladder["levels"], (2028, 7344, 27876, 109746)):
        assert 0.9 < level["dofs"] / measured < 1.2, (level["dofs"], measured)          # DOFs of the real meshes within 20 %
    assert ladder["low_s"] <= 964.1 <= ladder["high_s"], ladder       # measured: the lhs7 lateral ladder, 4.6 + 18.7 + 80.6 + 419.2 + the 8-mode re-solve
    assert 0.5 < ladder["central_s"] / 964.1 < 1.5
    vertical = 1.5 + 6.5 + 38.6 + 217.4          # the same candidate, vertical case: the spectrum is complete, no cluster re-solve, 3.6 times cheaper
    assert ladder["low_s"] <= vertical <= ladder["high_s"], (ladder["low_s"], vertical, ladder["high_s"])
    # measured single solves of the references (Phase 20, CUDA): the model never UNDER-estimates by more than its stated range
    for family, design, dofs, size_mm, measured in (("channel", dict(bf=30, H=40, tw=3, tf=3), 24240, 2.5, 37.1), ("ibeam", dict(bf=40, H=40, tw=3, tf=3), 29088, 2.5, 33.6),
                                                      ("channel", dict(bf=30, H=40, tw=3, tf=3), 6426, 5.0, 5.3)):
        predicted = B.solve_seconds(dofs, size_mm * 1e-3, "cuda")
        assert predicted * B.COST["range"][1] >= measured >= predicted * B.COST["range"][0] * 0.9, (family, size_mm, predicted, measured)


def test_dof_estimate_matches_the_measured_shell_dofs():
    import budget as B
    data = json.loads((ROOT / "docs/evidence/phase20-f2-calibration.json").read_text())
    ratios = []
    for family, fam in data["families"].items():
        for row in fam["rows"]:
            for level in ("F2", "REF"):
                ratios.append(B.shell_dofs(family, row["design"], row[level]["mesh_size_m"]) / row[level]["dofs"])
    assert len(ratios) >= 180 and 0.75 < min(ratios) and max(ratios) < 1.2, (min(ratios), max(ratios))


def test_budget_decisions_are_deterministic_and_bounded():
    import budget as B
    budget = B.Budget()
    small = dict(bf=40, H=40, tw=3, tf=3)
    plan = budget.plan("c-static", "ibeam", small, B.STATIC, "section_vertical")
    assert plan["decision"] == B.RUN and plan["granted_s"] == 600
    plan = budget.plan("lhs7", "channel", LHS7, B.BUCKLING, "buckling_lateral")
    assert plan["decision"] == B.EXTENDED and 900 < plan["granted_s"] <= 2400 and plan["granted_s"] > plan["prediction"]["central_s"], plan
    assert budget.plan("lhs7", "channel", LHS7, B.BUCKLING, "buckling_lateral") == plan, "same design and constants, same decision"
    # a design whose OPTIMISTIC cost exceeds the maximum is refused before any solve
    tight = B.Budget(scale=0.05)
    refused = tight.plan("lhs7", "channel", LHS7, B.BUCKLING, "buckling_lateral")
    assert refused["decision"] == B.REFUSED and refused["granted_s"] is None and B.BUDGET_EXCEEDED in refused["reason"], refused
    # the campaign deadline: a study that cannot even start inside the remaining time is not started
    late = budget.plan("lhs7", "channel", LHS7, B.BUCKLING, "buckling_lateral", remaining_s=20.0)
    assert late["decision"] == B.REFUSED and late["reason"].startswith("CAMPAIGN_TIME_BUDGET") and late["granted_s"] is None
    shortened = budget.plan("lhs7", "channel", LHS7, B.BUCKLING, "buckling_lateral", remaining_s=600.0)
    assert shortened["granted_s"] == 600.0 and shortened["decision"] == B.EXTENDED, "never more than the campaign has left"
    # progress evidence of the candidate itself: a slow host lengthens the grant of the next study, never shortens it
    slow = B.Budget()
    first = slow.plan("slow", "channel", LHS7, B.BUCKLING, "buckling_vertical")
    slow.finish(first, 2.0 * first["prediction"]["central_s"], "COMPLETED", mode_status="TRACKED")
    second = slow.plan("slow", "channel", LHS7, B.BUCKLING, "buckling_lateral")
    assert second["speed"] == 2.0 and second["granted_s"] >= first["granted_s"] and second["granted_s"] <= 2400
    fast = B.Budget()
    f1 = fast.plan("fast", "channel", LHS7, B.BUCKLING, "buckling_vertical")
    fast.finish(f1, 0.1 * f1["prediction"]["central_s"], "COMPLETED", mode_status="TRACKED")
    assert fast.plan("fast", "channel", LHS7, B.BUCKLING, "buckling_lateral")["granted_s"] == f1["granted_s"]
    # a truncated cluster: the candidate cannot be certified, so its remaining ladder is not run at all
    denied = B.Budget()
    d1 = denied.plan("trunc", "channel", LHS7, B.BUCKLING, "buckling_vertical")
    denied.finish(d1, 900.0, "COMPLETED", mode_status="CLUSTER_TRUNCATED")
    d2 = denied.plan("trunc", "channel", LHS7, B.BUCKLING, "buckling_lateral")
    assert d2["decision"] == B.SKIPPED and d2["granted_s"] is None and "cannot be certified" in d2["reason"]
    assert denied.plan("trunc", "channel", LHS7, B.STATIC, "nominal_lateral")["decision"] == B.RUN, "only the buckling ladder is skipped"
    denied.finish(d2, 0.0, "SKIPPED")
    # the pathology is correlated in a region: after two candidates of a family, the family gets no extension (normal budget only), another family is unaffected
    other = dict(LHS7, tw=LHS7["tw"] + 0.1)
    third = dict(LHS7, tw=LHS7["tw"] + 0.2)
    denied.finish(denied.plan("trunc2", "channel", other, B.BUCKLING, "buckling_vertical"), 900.0, "COMPLETED", mode_status="CLUSTER_CORRELATION_UNCERTAIN")
    family = denied.plan("fresh", "channel", third, B.BUCKLING, "buckling_vertical")
    assert family["decision"] == B.DENIED and family["granted_s"] == 900.0 and "family" in family["reason"], family
    assert denied.plan("fresh-i", "ibeam", dict(bf=40, H=40, tw=3, tf=3), B.BUCKLING, "buckling_vertical")["decision"] == B.EXTENDED
    # a timeout is recorded with its grant; the summary lists every extension, denial, skip and refusal
    ext = denied.plan("late", "box", dict(W=40, H=30, tw=3, tf=3), B.BUCKLING, "buckling_vertical")
    denied.finish(ext, 1800.0, "TIMEOUT")
    summary = denied.summary()
    assert summary["timeouts"] == 1 and {e["decision"] for e in summary["extensions"]} >= {B.EXTENDED, B.SKIPPED}


# ---- certification with the store and the budget ----------------------------------------------------------------------------------------
def _levels(values, mode="TRACKED"):
    levels = [{"resolution": h, "value": v, "converged": True, "residual": 1e-10, "solver_tolerance": 1e-6, "raw_peak_Pa": v} for h, v in zip((.01, .005, .0025), values)]
    return {"ok": True, "evidence": {"criterion_met": True, "trend": "MONOTONIC", "levels": levels, "GCI_absolute": 0.0, "stress_evidence": {"status": "CONVERGED", "peak_origin": "SUPPORT"},
                                     "mode_tracking": {"status": mode, "minimum_mac": .99, "order_switches": 0}, "dropped_levels": 0, "confidence": "GOOD", "evidence_verified": True}}


def _passing_study(calls, overrides=None):
    overrides = overrides or {}

    def run(*args, **kwargs):
        metric, tag = args[4], args[6]
        calls.append(tag)
        for pattern, record in overrides.items():
            if pattern in tag:
                return record
        values = {"section_displacement": (-.00081, -.00080, -.00080), "stress_region": (50e6, 50.2e6, 50.3e6), "von_mises": (60e6, 80e6, 105e6), "energy": (.78, .79, .79),
                  "frequency": (610., 601., 599.), "buckling": (12.5, 11.7, 11.5)}[metric]
        return _levels(values)
    return run


def test_certify_reuses_completed_studies_and_never_repeats_a_censored_one():
    import budget as B
    from unittest.mock import patch
    design = dict(bf=40, H=40, tw=3, tf=3)
    ids = {"family": "ibeam"}
    with tempfile.TemporaryDirectory() as tmp:
        store = S.StudyCache(tmp, "code-x")
        calls = []
        with patch("certification.evidence.run_study", side_effect=_passing_study(calls)):
            first = C.certify("labctl", "unused", ids, design, Path(tmp), "ibeam-1", regions=False, store=store, budget=B.Budget(), solid="never")
        assert first["verified"] and first["outcome"] == "GLOBAL_PASS" and len(calls) >= 10 and first["budget"]["cached_studies"] == []
        ran = len(calls)
        # the process dies and the campaign resumes: the same certification costs no study at all and reaches the same record
        calls.clear()
        with patch("certification.evidence.run_study", side_effect=_passing_study(calls)):
            again = C.certify("labctl", "unused", ids, design, Path(tmp), "ibeam-1", regions=False, store=store, budget=B.Budget(), solid="never")
        assert calls == [] and len(again["budget"]["cached_studies"]) == ran
        assert again["outcome"] == first["outcome"] and again["gates"]["buckling_lateral"]["conservative"] == first["gates"]["buckling_lateral"]["conservative"]
        # a lateral ladder that times out is censored: reported as TIMEOUT, not infeasible, not repeated for the same budget, repeated for a larger one
        design2 = dict(bf=41, H=40, tw=3, tf=3)
        timeout = {"ok": False, "outcome": "TIMEOUT", "error": "TIMEOUT: no reply"}
        calls.clear()
        with patch("certification.evidence.run_study", side_effect=_passing_study(calls, {"buckling_lateral": timeout})):
            censored = C.certify("labctl", "unused", ids, design2, Path(tmp), "ibeam-2", regions=False, store=store, budget=B.Budget(), solid="never")
        assert censored["outcome"] == "TIMEOUT" and censored["gates"]["buckling_lateral"]["status"] == "TIMEOUT" and not censored["verified"]
        assert censored["gates"]["buckling_vertical"]["status"] == "PASS", "the vertical case is real evidence and stays"
        calls.clear()
        with patch("certification.evidence.run_study", side_effect=_passing_study(calls, {"buckling_lateral": timeout})):
            same = C.certify("labctl", "unused", ids, design2, Path(tmp), "ibeam-2", regions=False, store=store, budget=B.Budget(), solid="never")
        assert calls == [] and same["outcome"] == "TIMEOUT", "the same budget would only repeat the censoring"
        calls.clear()
        with patch("certification.evidence.run_study", side_effect=_passing_study(calls)):
            bigger = C.certify("labctl", "unused", ids, design2, Path(tmp), "ibeam-2", regions=False, store=store, budget=B.Budget(scale=3.0), solid="never")
        assert calls == ["ibeam-2-buckling_lateral"] and bigger["verified"], calls


def test_a_budget_refusal_is_missing_evidence_not_an_execution_failure():
    import budget as B
    from unittest.mock import patch
    calls = []
    with tempfile.TemporaryDirectory() as tmp, patch("certification.evidence.run_study", side_effect=_passing_study(calls)):
        out = C.certify("labctl", "unused", {"family": "channel"}, LHS7, Path(tmp), "channel-lhs7", regions=False, store=S.StudyCache(tmp, "c"), budget=B.Budget(scale=0.05), solid="never")
    assert not any("buckling" in c for c in calls), "a refused study is never started"
    gate = out["gates"]["buckling_vertical"]
    assert gate["status"] == "UNVERIFIED" and gate["detail"] == B.BUDGET_EXCEEDED and out["outcome"] == "UNVERIFIED" and out["reason"] == "BUCKLING_BUDGET_EXCEEDED", (gate, out["outcome"], out["reason"])
    assert out["open_gates"]["buckling_vertical"] == "UNVERIFIED" and not out["verified"]
    assert any(d["decision"] == B.REFUSED for d in out["budget"]["decisions"])


def test_a_campaign_directory_has_one_owner_and_a_killed_owner_is_recognised():
    import subprocess
    import campaign as CP
    with tempfile.TemporaryDirectory() as tmp:
        quiet = lambda *a: None
        first = CP.Campaign(tmp, sys.executable, log=quiet)
        first.close("completed")
        manifest = json.loads((Path(tmp) / "campaign.json").read_text())
        assert manifest["invocations"][0]["status"] == "completed"
        # another LIVE process claims the directory: a second campaign must refuse and must not touch it
        manifest["invocations"].append({"pid": os.getppid(), "started": 1.0, "ended": None, "status": "running"})
        (Path(tmp) / "campaign.json").write_text(json.dumps(manifest))
        try:
            CP.Campaign(tmp, sys.executable, log=quiet)
        except RuntimeError as err:
            assert "in use" in str(err)
        else:
            raise AssertionError("two campaigns on one directory")
        # the owner died without cleaning up (SIGKILL): the invocation is marked killed and the campaign proceeds
        dead = subprocess.Popen([sys.executable, "-c", "pass"])
        dead.wait()
        manifest["invocations"][-1]["pid"] = dead.pid
        (Path(tmp) / "campaign.json").write_text(json.dumps(manifest))
        resumed = CP.Campaign(tmp, sys.executable, log=quiet)
        resumed.close("completed")
        final = json.loads((Path(tmp) / "campaign.json").read_text())
        assert [i["status"] for i in final["invocations"]] == ["completed", "killed", "completed"], final["invocations"]
        # the read-only view (report) neither claims the directory nor records an invocation
        viewer = CP.Campaign(tmp, sys.executable, log=quiet, readonly=True)
        viewer.close()
        assert len(json.loads((Path(tmp) / "campaign.json").read_text())["invocations"]) == 3


def test_regression_fixtures_are_compared_with_their_phase20_bounds():
    import campaign as CP
    spec = json.loads((ROOT / "tests/fixtures/autodesign_regression.json").read_text())
    assert set(spec["fixtures"]) == {"box_C", "ibeam_reference", "channel_lhs2", "channel_lhs7"}
    box = spec["fixtures"]["box_C"]
    assert abs(box["mass_kg_cad"] - 0.139104) < 1e-9, "the 139.104 g regression candidate"
    gates = {"outcome": "GLOBAL_PASS", "reason": "ALL_EXPLICIT_GATES_PASSED", "gates": {n: {"conservative": v * 1.001} for n, v in box["expected"]["bounds"].items()}}
    assert CP.Campaign.compare_fixture(box["expected"], gates, 0.005)["match"]
    gates["gates"]["modal"]["conservative"] *= 1.02
    result = CP.Campaign.compare_fixture(box["expected"], gates, 0.005)
    assert not result["match"] and not result["bounds"]["modal"]["match"] and result["outcome_match"], "a deviation is reported, never accepted silently"
    lhs7 = spec["fixtures"]["channel_lhs7"]["expected"]
    assert lhs7["outcome"] == "UNVERIFIED" and lhs7["gate_mode_status"] == {"buckling_lateral": "CLUSTER_TRUNCATED"}
    truncated = {"outcome": "UNVERIFIED", "reason": "BUCKLING_UNVERIFIED", "gates": {n: {"conservative": v} for n, v in lhs7["bounds"].items()}}
    truncated["gates"]["buckling_lateral"] = {"mode_status": "CLUSTER_TRUNCATED"}
    assert CP.Campaign.compare_fixture(lhs7, truncated, 0.005)["match"]
    truncated["gates"]["buckling_lateral"] = {"mode_status": "TRACKED"}
    assert not CP.Campaign.compare_fixture(lhs7, truncated, 0.005)["match"], "a truncated cluster that became 'tracked' must be noticed"


def test_a_skipped_ladder_is_missing_evidence_and_never_started():
    import budget as B
    from unittest.mock import patch
    calls = []
    truncated = _levels((12.5, 11.7, 11.5), mode="CLUSTER_TRUNCATED")
    with tempfile.TemporaryDirectory() as tmp, patch("certification.evidence.run_study", side_effect=_passing_study(calls, {"buckling_vertical": truncated})):
        out = C.certify("labctl", "unused", {"family": "channel"}, LHS7, Path(tmp), "channel-trunc", regions=False, store=S.StudyCache(tmp, "c"), budget=B.Budget(), solid="never")
    assert "channel-trunc-buckling_vertical" in calls and "channel-trunc-buckling_lateral" not in calls, "the second ladder of a non-certifiable candidate is not run"
    assert out["gates"]["buckling_vertical"]["status"] == "UNVERIFIED" and out["gates"]["buckling_lateral"]["status"] == "UNVERIFIED"
    assert out["gates"]["buckling_lateral"]["detail"] == B.NOT_RUN and out["outcome"] == "UNVERIFIED" and out["reason"] == "BUCKLING_UNVERIFIED" and not out["verified"]
    assert out["open_gates"] == {"buckling_vertical": "UNVERIFIED", "buckling_lateral": "UNVERIFIED"}


def test_a_candidate_outside_the_calibrated_range_neither_dominates_nor_is_dominated():
    leader = rec("box", R.GLOBAL_PASS, mass=0.186, disp=0.85e-3, cons=0.85e-3, design={"W": 40.0, "H": 30.0, "tw": 3.0, "tf": 3.0})
    inside = [rec("channel", R.SCREENED, mass=0.40, disp=1.2e-3, opt=1.18e-3, design={"bf": 30.0 + i, "H": 40.0, "tw": 3.0, "tf": 3.0}) for i in range(2)]
    assert R.cost_skip([leader] + inside, "channel")["skip"], "inside the calibrated range the family is dominated in mass and deflection"
    outside = rec("channel", R.SCREENED, mass=0.40, disp=1.2e-3, opt=R.UNSUPPORTED_LOW, cons=R.UNSUPPORTED_HIGH, design={"bf": 90.0, "H": 40.0, "tw": 3.0, "tf": 3.0})
    decision = R.cost_skip([leader] + inside + [outside], "channel")
    assert not decision["skip"] and decision["reason"] == "NOT_DOMINATED", "an unsupported band makes the optimistic point unbounded: no skip"
    assert not R.dominates(leader, outside) and not R.dominates(outside, leader)
    assert outside in R.exploratory_front([leader, outside]) and leader in R.exploratory_front([leader, outside])


def _verification_campaign(feasible_specs, verified_ids, censored_ids=(), certified_leader=None, **settings):
    """A Campaign whose certification is replaced by a table: exercises the round logic of verify_candidates alone."""
    import campaign as CP
    c = object.__new__(CP.Campaign)
    c.settings = CP.Settings.bounded()
    for key, value in settings.items():
        setattr(c.settings, key, value)
    c.archive = R.Archive()
    c.log = lambda *a: None
    c.event = lambda *a, **k: None
    c.selective_t10 = lambda key, row, lim: None
    batches = []

    def assess(key, batch, lim, tag):
        batches.append([p["id"] for p in batch])
        return [{"id": p["id"], "mass_cad_kg": p["mass_cad_kg"], "verified": p["id"] in verified_ids, "censored": p["id"] in censored_ids, "outcome": "TIMEOUT" if p["id"] in censored_ids else "FEASIBLE",
                 **({} if p["id"] in censored_ids else {"evidence_factor": 1.02})} for p in batch]
    c.assess = assess
    promoted = [{"x": [float(i)], "design": {"bf": 30.0 + i, "H": 40.0, "tw": 3.0, "tf": 3.0}, "id": f"p{i}", "mass_cad_kg": mass, "F3": {"disp_z_m": 0.8e-3}, "feasible_F3": True, "buckling_screen_factor": factor}
                for i, (mass, factor) in enumerate(feasible_specs)]
    return c, {"rounds": [{"promoted": promoted}]}, batches


def test_verification_rounds_completion_cost_skip_and_censoring():
    import campaign as CP
    # (1) the first round stops at a winner; the completion round proves the UNTESTED lighter designs that the buckling ordering had postponed
    c, search, batches = _verification_campaign([(0.20, 5.0), (0.15, 1.0), (0.16, 1.2)], {"p0", "p1"}, completion_rounds=1, verify_rounds=3)
    result = CP.Campaign.verify_candidates(c, "ibeam", search, k=1)
    assert batches == [["p0"], ["p1"]], batches                       # ordered: comfortable buckling first; completion: the lightest untested design lighter than the winner
    assert result["winner"]["id"] == "p1" and [r["round"] for r in result["rounds"]] == [0, "completion0"]
    # without completion the winner of the first round stands
    c, search, batches = _verification_campaign([(0.20, 5.0), (0.15, 1.0)], {"p0", "p1"}, completion_rounds=0)
    assert CP.Campaign.verify_candidates(c, "ibeam", search, k=1)["winner"]["id"] == "p0" and batches == [["p0"]]
    # (2) the cost skip fires only for rounds beyond the family floor, with a GLOBAL_PASS leader that dominates the optimistic ideal point
    c, search, batches = _verification_campaign([(0.30, 5.0), (0.31, 5.0), (0.32, 5.0)], set(), verify_rounds=3, family_floor=1, completion_rounds=0)
    c.archive.put(rec("box", R.GLOBAL_PASS, mass=0.186, disp=0.7e-3, cons=0.7e-3, design={"W": 40.0, "H": 30.0, "tw": 3.0, "tf": 3.0}, level="GLOBAL_PASS"))
    c.archive.put(rec("ibeam", R.SCREENED, mass=0.30, disp=0.8e-3, opt=0.8e-3, design={"bf": 31.0, "H": 40.0, "tw": 3.0, "tf": 3.0}))
    result = CP.Campaign.verify_candidates(c, "ibeam", search, k=1)
    assert batches == [["p0"]] and result["cost_skip"]["skip"] and result["cost_skip"]["reason"] == "COST_SKIP" and result["winner"] is None, (batches, result["cost_skip"])
    c, search, batches = _verification_campaign([(0.30, 5.0), (0.31, 5.0), (0.32, 5.0)], set(), verify_rounds=3, family_floor=1, completion_rounds=0)
    result = CP.Campaign.verify_candidates(c, "ibeam", search, k=1)            # no certified leader: every round runs
    assert batches == [["p0"], ["p1"], ["p2"]] and result["cost_skip"] is None
    # (3) survivor bias: with 25 % or more of the candidates censored the learned factor is the largest, not the median
    c, search, batches = _verification_campaign([(0.30, 5.0), (0.31, 5.0), (0.32, 5.0)], set(), censored_ids={"p0"}, verify_rounds=3, completion_rounds=0)
    result = CP.Campaign.verify_candidates(c, "ibeam", search, k=1)
    assert result["rounds"][0]["factor_rule"].startswith("max") and result["rounds"][0]["censored_so_far"] == 1


# ---- screening range and the guard band ---------------------------------------------------------------------------------------------------
def test_out_of_range_designs_are_never_rejected_and_the_guard_disables_rejection():
    import screening as SC
    import problem as P
    inside = [dict(bf=bf, H=h, tw=tw, tf=tf) for bf in (15, 37.5, 60) for h in (20, 45, 70) for tw in (1.2, 3.6, 6.0) for tf in (1.2, 3.6, 6.0)]
    domain = SC.domain_of("ibeam", inside)
    assert domain["bf"] == [15.0, 60.0] and domain["tw"][0] == 1.2
    limits = {"delta_max": P.DELTA_MAX_M, "f_min": P.F1_MIN_HZ, "sigma_allow": P.SIGMA_ALLOW}
    bands = {q: {"pessimism": 0.0, "optimism": 0.05} for q in ("disp_v", "stress_v", "stress_l", "f1")}
    bad = {"disp_z_m": 3.0e-3, "nominal_stress_z_Pa": 1e7, "nominal_stress_y_Pa": 1e7, "f1_modal_Hz": 900.0}       # 3 mm against 2 mm: a certain violation
    design = dict(bf=40, H=40, tw=3, tf=3)
    assert SC.screen(bad, "ibeam", design, limits, bands, domain=domain)["decision"] == SC.REJECT
    wide = dict(design, bf=75.0)                                                            # outside the box the bands were fitted on
    out = SC.screen(bad, "ibeam", wide, limits, bands, domain=domain)
    assert out["decision"] == SC.UNCERTAIN and SC.OUT_OF_RANGE in out["flags"] and out["reasons"] == [] and out["withheld_rejection"], out
    assert out["out_of_range"][0]["feature"] in ("bf", "f2_size_mm", "size_over_tmin", "flange_slenderness")
    guard = SC.GuardBand()
    for i in range(9):
        guard.add("rejected", False)
    assert guard.rejection_enabled(), "fewer than min_checks: no verdict"
    guard.add("rejected", True)                                                             # 1 false rejection in 10: P(X>=1 | n=10, 0.1) = 0.65: noise
    assert guard.rejection_enabled()
    for i in range(3):
        guard.add("rejected", True)                                                         # 4 in 13: tail 0.034 < 0.05
    status = guard.status()["rejected"]
    assert status["tripped"] and status["checks"] == 13 and status["misses"] == 4 and not guard.rejection_enabled()
    out = SC.screen(bad, "ibeam", design, limits, bands, domain=domain, guard=guard)
    assert out["decision"] == SC.UNCERTAIN and SC.REJECTION_DISABLED in out["flags"] and out["withheld_rejection"]
    assert abs(SC.GuardBand.tail(10, 1, .1) - 0.6513215599) < 1e-9


for name, fn in list(globals().items()):
    if name.startswith("test_") and callable(fn):
        fn()
        print("PASS", name)
print("PASS AutoDesign campaign hardening: dominance, fronts, precedence, persistence")
