"""Beam / Shell / T10 on one design revision: equivalence, classified differences, raw vs recovered stress.

    python3 tests/test_fidelity_agent.py [build/release/labctl]
"""
import sys
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(ROOT / "tools" / "autodesign"))
import problem as P                      # noqa: E402
from bootstrap import bootstrap          # noqa: E402
from evaluator import Evaluator          # noqa: E402
from labclient import LabHost, LabError  # noqa: E402

exe = sys.argv[1] if len(sys.argv) > 1 else str(ROOT / "build/release/labctl")
CLASSES = {"AGREEMENT", "DISCRETIZATION_DIFFERENCE", "EXPECTED_MODEL_DIFFERENCE", "IDEALIZATION_MISMATCH", "UNEXPLAINED", "NOT_APPLICABLE"}


def compare(host, ids, design, beam, shell, solid, lateral=False):
    reg = P.certified_regions(design)
    return host.data("structural.fidelity.compare", beam=str(beam), shell=str(shell), solid=str(solid), axis=1 if lateral else 2,
                     stress_axis=0, section_lo=reg["section"][0], section_hi=reg["section"][1],
                     stress_lo=reg["free_field"][0], stress_hi=reg["free_field"][1])


with tempfile.TemporaryDirectory(dir=ROOT / "tmp") as tmp:
    ids, base = bootstrap(exe, P.BOX, tmp)
    design = dict(W=40, H=30, tw=3, tf=3)
    with LabHost(exe, base, "fidelity", request_timeout=300, solve_timeout=300, compute="cpu") as host:
        ev = Evaluator(host, ids)
        beam = ev.evaluate(design, "F1")["result_ids"]["vertical"]
        shell = ev.evaluate(design, "F3")["result_ids"]["vertical"]
        solid = ev.evaluate(design, "F4")["result_ids"]["vertical"]
        report = compare(host, ids, design, beam, shell, solid)
        rows = {row["name"]: row for row in report["quantities"]}
        assert report["equivalence_preconditions_satisfied"] and report["idealization_mismatches"] == 0, report
        assert "no correction factor" in report["statement"]
        for name in ("mass", "applied_resultant", "support_reaction", "centroid_y", "centroid_z", "second_moment_about_y",
                     "end_section_displacement", "strain_energy", "free_field_axial_stress", "solve_seconds"):
            assert name in rows, name
            for pair in rows[name]["pairs"].values():
                assert pair["classification"] in CLASSES
        # Equal resultant and reaction for all three models: the load is the same physical load.
        for name in ("applied_resultant", "support_reaction"):
            values = rows[name]["values"]
            assert all(abs(abs(values[k]) / 1000 - 1) < 1e-8 for k in ("beam", "shell", "solid")), values
        # Thin-wall idealization differs from the exact box inertia by the documented corner term (A: 0.72 %).
        inertia = rows["second_moment_about_y"]["pairs"]["shell_vs_beam"]
        assert inertia["classification"] == "EXPECTED_MODEL_DIFFERENCE" and abs(inertia["relative_difference"] + .0072) < 5e-4, inertia
        # The section displacement is consistent across models with a stated reason for any residual.
        disp = rows["end_section_displacement"]["pairs"]
        assert all(pair["classification"] in ("AGREEMENT", "DISCRETIZATION_DIFFERENCE", "EXPECTED_MODEL_DIFFERENCE") for pair in disp.values()), disp
        assert report["unexplained_differences"] == 0, report
        # RAW stress region versus recovered indicator: separate quantities, raw peak always reported.
        reg = P.certified_regions(design)
        region = host.data("structural.result.region", id=str(shell), lo=reg["free_field"][0], hi=reg["free_field"][1], axis=0, statistic=0)
        assert region["semantics"].startswith("RAW") and region["global_raw_peak"]["Pa"] >= region["value_Pa"]
        assert 0 <= region["recovery_error_indicator"] < .2 and region["region"]["elements"] >= 20
        zone = host.data("structural.result.region", id=str(shell), lo=reg["load_zone"][0], hi=reg["load_zone"][1], axis=3, statistic=2, percentile=95)
        assert zone["region"]["elements"] > 0
        probe = host.data("structural.result.probe", id=str(shell), element=40, recovered=True)
        assert "RECOVERED" in probe["recovered"]["semantics"] and len(probe["recovered"]["corners"]) == 4 and probe["stress_semantics"]["frame_normal"]
        assert probe["top_Pa"] and "recovered" in probe                                # raw stays alongside recovered
        # A mismatched design revision is an IDEALIZATION_MISMATCH, not an unexplained model difference.
        thicker = dict(design, tw=4, tf=4)
        shell2 = ev.evaluate(thicker, "F3")["result_ids"]["vertical"]
        bad = compare(host, ids, thicker, beam, shell2, solid)
        mass = {row["name"]: row for row in bad["quantities"]}["mass"]["pairs"]["shell_vs_beam"]
        assert mass["classification"] == "IDEALIZATION_MISMATCH" and not bad["equivalence_preconditions_satisfied"], mass
        # Input validation: boxes are mandatory and must be finite.
        for kwargs in ({}, {"section_lo": [0, 0, 0]}):
            try:
                host.data("structural.fidelity.compare", beam=str(beam), shell=str(shell), **kwargs)
            except LabError:
                pass
            else:
                raise AssertionError("fidelity comparison accepted missing boxes")
        try:
            host.data("structural.result.region", id=str(shell), lo=[0, 0, 0], hi=[0, 1, 1])
        except LabError:
            pass
        else:
            raise AssertionError("empty region accepted")
        # Cooperative per-call deadline: a clean CANCELLED, the host and session survive and keep answering.
        # Policy 3 (robust incomplete factor, PCG) keeps the solve iterative and long: since Phase 25B, AUTO (4) takes the direct
        # Cholesky, which finishes this 125k-DOF shell inside the second on an Apple M4, so the deadline had nothing to cancel.
        # The cancellation of the direct factor itself is tested deterministically in tests/test_cholesky.c.
        import time
        ev._fresh_session()                       # the previous session spent its eight experiments
        host.call("structural.study.set", id=ids["static_study"], idealization=2, size=0.00125, element_order=2, preconditioner=3)
        began = time.monotonic()
        try:
            host.call("structural.solve", id=ids["static_study"], timeout_s=1.0)
        except LabError as err:
            assert err.code == "CANCELLED" and time.monotonic() - began < 60 and host.alive, err.code
        else:
            raise AssertionError("a one second deadline did not cancel a 125k-DOF shell solve")
        assert host.data("structural.mesh.inspect", id=ids["static_study"])["dofs"] > 100000
        host.close_session()
print("PASS Beam/Shell/T10 classified cross-fidelity comparison, explicit regions, raw versus recovered stress")
