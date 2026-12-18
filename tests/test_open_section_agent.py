"""Open-section (I and channel) Beam / Shell / T10 comparison through the Engineering API.

    python3 tests/test_open_section_agent.py [build/release/labctl]

The Beam omits warping torsion and shear-centre kinematics. This workflow checks that the classified comparison

  * keeps its equivalence preconditions exact for open sections (the shell walls are compared with the DECLARED idealization),
  * explains the load that misses the shear centre of a channel with the closed-form Vlasov twist (and only then),
  * pairs beam and shell modes by shape and explains the first beam mode (torsion without warping / coupled bending-torsion),
  * still reports a load, mass or reaction mismatch as IDEALIZATION_MISMATCH: an open-section explanation never hides one.
"""
import math
import sys
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(ROOT / "tools" / "autodesign"))
import policy as POL                     # noqa: E402
import problem as P                      # noqa: E402
import vlasov                            # noqa: E402
from bootstrap import bootstrap          # noqa: E402
from evaluator import Evaluator          # noqa: E402
from labclient import LabHost            # noqa: E402

exe = sys.argv[1] if len(sys.argv) > 1 else str(ROOT / "build/release/labctl")


def compare(host, design, beam, shell, solid=None, lateral=False, **extra):
    reg = P.certified_regions(design)
    args = dict(beam=str(beam), shell=str(shell), axis=1 if lateral else 2, stress_axis=0, section_lo=reg["section"][0], section_hi=reg["section"][1],
                stress_lo=reg["free_field"][0], stress_hi=reg["free_field"][1], **extra)
    if solid is not None:
        args["solid"] = str(solid)
    return host.data("structural.fidelity.compare", **args)


def rows(report):
    return {row["name"]: row for row in report["quantities"]}


def pair(report, name, which="shell_vs_beam"):
    return rows(report)[name]["pairs"][which]["classification"]


def section_properties(host, ids):
    return host.data("structural.section.properties", id=ids["section"])


with tempfile.TemporaryDirectory(dir=ROOT / "tmp") as tmp:
    # ---------------------------------------------------------------- I section: symmetric, load through the shear centre
    ids, base = bootstrap(exe, P.IBEAM, Path(tmp) / "i")
    design = dict(bf=40, H=40, tw=3, tf=3)
    with LabHost(exe, base, "open-i", request_timeout=300, solve_timeout=300, compute="cpu") as host:
        ev = Evaluator(host, ids)
        ev._set_parameters(design)
        props = section_properties(host, ids)
        oracle = vlasov.open_section("ibeam", design)
        assert props["open_section"]["used_by_beam_element"] is False and props["beam_element_models_warping"] is False
        assert abs(props["open_section"]["shear_center_offset_y_m"]) < 1e-15 and abs(props["open_section"]["warping_constant_m6"] * 1e12 / oracle["warping_constant_mm6"] - 1) < 1e-9
        beam = ev.evaluate(design, "F1")
        beam_modal = ev.modal(ev.level_for(design, "F1"), modes=4)
        shell = ev.evaluate(design, "F3")
        shell_modal = ev.modal(ev.level_for(design, "F3"), modes=4)
        report = compare(host, design, beam["result_ids"]["vertical"], shell["result_ids"]["vertical"],
                         beam_modal=beam_modal["modal_result_id"], shell_modal=shell_modal["modal_result_id"])
        assert report["equivalence_preconditions_satisfied"] and report["idealization_mismatches"] == 0 and report["unexplained_differences"] == 0, report
        r = rows(report)
        # Phase 24A (B3). This used to assert EXPECTED_MODEL_DIFFERENCE with +3.08 % about y: the shell idealization drew the web from flange midline to flange midline, so the web-flange overlap
        # tw*tf per junction was counted twice. Commit 14cad5a ("Model physical I-section clear web with work-conjugate shell offsets", docs/STRUCTURAL_IDEALIZATION.md) gave the shell the
        # physical clear web H-2tf with full flanges at +-(H-tf)/2, which is exactly the sharp-corner I section, so the shell now AGREES with the beam record to rounding. The expectation was
        # stale, not the code: both numbers are derived here from the dimensions, not read from the report.
        bf, H, tw, tf = (design[k] for k in ("bf", "H", "tw", "tf"))
        i_sharp = (bf * H ** 3 - (bf - tw) * (H - 2 * tf) ** 3) / 12                                   # mm^4, sharp-corner I about the strong axis
        i_midline = 2 * bf * tf * ((H - tf) / 2) ** 2 + 2 * bf * tf ** 3 / 12 + tw * (H - tf) ** 3 / 12   # the old drawing: web between flange midlines
        assert abs(props["Iy_m4"] * 1e12 / i_sharp - 1) < 1e-12, (props["Iy_m4"], i_sharp)               # the beam record is the sharp-corner section
        assert abs(i_midline / i_sharp - 1 - 0.0308) < 2e-4, (i_midline, i_sharp)                          # and the old expectation was exactly the double-counted overlap
        inertia = r["second_moment_about_y"]["pairs"]["shell_vs_beam"]
        assert inertia["classification"] == "AGREEMENT" and abs(inertia["relative_difference"]) < 1e-9, inertia
        # Phase 24B (0.2). The open item of 24A is closed: cross_fidelity.c declared() draws the same clear web as the mesh (lab_reduced_clear_web), so the declared walls ARE the sharp-corner section and the
        # allowance of the model difference is the exact |ideal - exact| = round-off (it was 0.0308 for the old midline walls, i.e. a 3 % shell/beam inertia error would still have been called an expected model
        # difference). Mass and both second moments, shell against beam.
        for name in ("mass", "second_moment_about_y", "second_moment_about_z"):
            allowance = r[name]["pairs"]["shell_vs_beam"]["allowance_model"]
            assert allowance < 2e-6, (name, allowance)
        # Symmetric I: the load passes through the shear centre, no torque, no twist, the displacement difference is an ordinary model difference.
        op = report["open_section"]
        assert abs(op["torque_about_shear_centre_Nm"]) < 1e-9 and op["tip_twist_rad"] == 0
        assert pair(report, "end_section_displacement") in ("EXPECTED_MODEL_DIFFERENCE", "DISCRETIZATION_DIFFERENCE"), r["end_section_displacement"]
        assert pair(report, "load_torque_about_shear_centre") == "AGREEMENT"
        # Modes paired by shape: the beam's first mode is Saint-Venant torsion (282 Hz); the shell torsion mode is stiffened by warping.
        pairs = report["mode_pairs"]
        assert pairs[0]["torsion_fraction"] > .99 and abs(pairs[0]["beam_Hz"] / oracle["frequencies_Hz"]["torsion_saint_venant_only"] - 1) < .01, pairs[0]
        assert pairs[0]["paired"] and pairs[0]["shell_Hz"] > 1.5 * pairs[0]["beam_Hz"] and pairs[0]["classification"] == "EXPECTED_OPEN_SECTION_BEAM_LIMITATION", pairs[0]
        assert abs(pairs[0]["shell_Hz"] / oracle["frequencies_Hz"]["torsion_vlasov_uncoupled"][0] - 1) < .08, (pairs[0], oracle)    # Vlasov reproduces the shell torsion mode
        assert pairs[1]["paired"] and pairs[1]["shell_mode"] == 0 and pairs[1]["classification"] in ("AGREEMENT", "DISCRETIZATION_DIFFERENCE", "EXPECTED_MODEL_DIFFERENCE"), pairs[1]
        assert pairs[1]["torsion_fraction"] < .01                                                   # the shell's FIRST mode is the lateral bending the beam has as its second
        assert pair(report, "first_frequency") == "EXPECTED_OPEN_SECTION_BEAM_LIMITATION"
        # Semantic regions partition the free-field elements exactly (web, flange_top, flange_bottom): reported, never certified.
        reg = P.certified_regions(design)
        whole = host.data("structural.result.region", id=str(shell["result_ids"]["vertical"]), lo=reg["free_field"][0], hi=reg["free_field"][1], axis=0, statistic=0)["region"]["elements"]
        parts = {name: host.data("structural.result.region", id=str(shell["result_ids"]["vertical"]), lo=lo, hi=hi, axis=0, statistic=0)["region"]["elements"]
                 for name, (lo, hi) in P.region_boxes("ibeam", design).items()}
        assert set(parts) == {"web", "flange_top", "flange_bottom"} and all(parts.values()) and sum(parts.values()) == whole, (parts, whole)
        assert parts["flange_top"] == parts["flange_bottom"]
        # Negative control 1: the lateral beam result against the vertical shell result is a different load, not an open-section effect.
        wrong = compare(host, design, beam["result_ids"]["lateral"], shell["result_ids"]["vertical"])
        assert not wrong["equivalence_preconditions_satisfied"] and pair(wrong, "applied_resultant") == "IDEALIZATION_MISMATCH", rows(wrong)["applied_resultant"]
        # Negative control 2: a shell of other wall thicknesses is a mismatched revision whatever the section family.
        thicker = dict(design, tw=4, tf=4)
        shell2 = ev.evaluate(thicker, "F3")["result_ids"]["vertical"]
        bad = compare(host, thicker, beam["result_ids"]["vertical"], shell2)
        assert pair(bad, "mass") == "IDEALIZATION_MISMATCH" and not bad["equivalence_preconditions_satisfied"]

    # ---------------------------------------------------------------- Channel: the web load misses the shear centre
    ids, base = bootstrap(exe, P.CHANNEL, Path(tmp) / "c")
    design = dict(bf=30, H=40, tw=3, tf=3)
    with LabHost(exe, base, "open-c", request_timeout=300, solve_timeout=300, compute="cpu") as host:
        ev = Evaluator(host, ids)
        ev._set_parameters(design)
        oracle = vlasov.open_section("channel", design)
        props = section_properties(host, ids)
        assert abs(props["open_section"]["shear_center_offset_y_m"] * 1e3 + oracle["centroid_to_shear_centre_mm"]) < 1e-6
        beam = ev.evaluate(design, "F1")
        beam_modal = ev.modal(ev.level_for(design, "F1"), modes=4)
        shell = ev.evaluate(design, "F3")
        shell_modal = ev.modal(ev.level_for(design, "F3"), modes=4)
        report = compare(host, design, beam["result_ids"]["vertical"], shell["result_ids"]["vertical"],
                         beam_modal=beam_modal["modal_result_id"], shell_modal=shell_modal["modal_result_id"])
        assert report["equivalence_preconditions_satisfied"] and report["idealization_mismatches"] == 0 and report["unexplained_differences"] == 0, report
        op = report["open_section"]
        # The torque of the 1000 N web load about the shear centre is F*e (11.715 mm), the Vlasov twist 0.0635 rad, the centroid moves 1.29 mm.
        assert abs(abs(op["torque_about_shear_centre_Nm"]) / oracle["torque_about_shear_centre_Nm"] - 1) < 1e-6, op
        assert abs(abs(op["tip_twist_rad"]) / oracle["tip_twist_rad_vlasov"] - 1) < 1e-6, op
        assert abs(abs(op["twist_displacement_at_centroid_m"]) * 1e3 / oracle["centroid_displacement_from_twist_mm"] - 1) < 1e-6, op
        assert .85 < op["observed_over_predicted"] < 1.15, op                                    # the shell shows what Vlasov predicts (within the 15 % tolerance)
        r = rows(report)
        assert r["end_section_displacement"]["pairs"]["shell_vs_beam"]["classification"] == "EXPECTED_OPEN_SECTION_BEAM_LIMITATION", r["end_section_displacement"]
        assert abs(r["end_section_displacement"]["values"]["shell"] / r["end_section_displacement"]["values"]["beam"]) > 1.9    # beam 1.17 mm, shell 2.44 mm
        for name in ("strain_energy", "free_field_axial_stress", "load_torque_about_shear_centre", "first_frequency"):
            assert pair(report, name) == "EXPECTED_OPEN_SECTION_BEAM_LIMITATION", (name, r[name])
        # The first beam mode is torsion about the centroid axis; the shell's lowest mode is the coupled bending-torsion mode the closed form predicts.
        first = report["mode_pairs"][0]
        assert first["torsion_fraction"] > .99 and not first["paired"] and first["classification"] == "EXPECTED_OPEN_SECTION_BEAM_LIMITATION", first
        assert abs(first["shell_Hz"] / first["vlasov_uncoupled_Hz"] - 1) < .15 and first["shell_Hz"] > first["beam_Hz"], first
        lateral = report["mode_pairs"][1]
        assert lateral["paired"] and lateral["classification"] in ("AGREEMENT", "DISCRETIZATION_DIFFERENCE") and abs(lateral["relative_difference"]) < .02, lateral
        # Lateral load: it acts through the shear centre (the line z = 0 is the symmetry axis), so no open-section effect is claimed.
        lat = compare(host, design, beam["result_ids"]["lateral"], shell["result_ids"]["lateral"], lateral=True)
        assert lat["equivalence_preconditions_satisfied"] and abs(lat["open_section"]["torque_about_shear_centre_Nm"]) < 1e-6
        assert pair(lat, "end_section_displacement") in ("AGREEMENT", "DISCRETIZATION_DIFFERENCE", "EXPECTED_MODEL_DIFFERENCE")
        # Negative control: the same twist cannot excuse a load mismatch.
        wrong = compare(host, design, beam["result_ids"]["lateral"], shell["result_ids"]["vertical"])
        assert not wrong["equivalence_preconditions_satisfied"] and pair(wrong, "applied_resultant") == "IDEALIZATION_MISMATCH"
        # Negative control: if the displacement difference is NOT the predicted twist it is not called a limitation. A vertical shell result of the
        # channel against a beam result of a much stiffer design has a different mass, hence a mismatch; the explanation is reserved for equivalent models.
        stiffer = dict(design, tw=5, tf=5)
        beam2 = ev.evaluate(stiffer, "F1")["result_ids"]["vertical"]
        bad = compare(host, design, beam2, shell["result_ids"]["vertical"])
        assert pair(bad, "mass") == "IDEALIZATION_MISMATCH"
        reg = P.certified_regions(design)
        whole = host.data("structural.result.region", id=str(shell["result_ids"]["vertical"]), lo=reg["free_field"][0], hi=reg["free_field"][1], axis=0, statistic=0)["region"]["elements"]
        parts = {name: host.data("structural.result.region", id=str(shell["result_ids"]["vertical"]), lo=lo, hi=hi, axis=0, statistic=0)["region"]["elements"]
                 for name, (lo, hi) in P.region_boxes("channel", design).items()}
        assert sum(parts.values()) == whole and all(parts.values()), (parts, whole)
        # The family policy table is what the campaign reads.
        assert POL.policy_for("channel").beam_role == POL.ADVISORY and POL.policy_for("ibeam").screening_level == "F2" and POL.policy_for("box").beam_role == POL.SCREEN
print("PASS open-section classified comparison: declared idealization, Vlasov explanation of the channel twist, shape-paired modes, load mismatches never hidden")
