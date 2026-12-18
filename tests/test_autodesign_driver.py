"""The real AutoDesign driver, start to finish, on the real Engineering API with the evidence STUDIES replaced by stubs.

    python3 tests/test_autodesign_driver.py [build/release/labctl]

Every stage runs for real: ladder, calibration, NSGA-II searches (F1 beam / F2 shell with the true mode), promotion to the refined shell, the verification stage
(archive, certification chain, selective T10, cost-skip rule), the audit of the F2 bands, the Monte Carlo of the robust stage, the tightened search, and the
real final commit (draft -> diff -> commit -> save -> reopen). Only the numerical-evidence studies of ``certification`` (minutes each) and the T10 comparison are
stubbed, which is the part exercised on real solves by the bounded campaign. Then the same command is run again on the finished directory to check that a restart
is free (nothing re-evaluated, nothing re-committed, identical records) and that a campaign interrupted in the middle resumes.
"""
import json
import shutil
import sys
import tempfile
from pathlib import Path
from unittest.mock import patch

ROOT = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(ROOT / "tools" / "autodesign"))
sys.path.insert(0, str(ROOT / "tests"))
import campaign as CP        # noqa: E402
import ranking as R          # noqa: E402

exe = sys.argv[1] if len(sys.argv) > 1 else str(ROOT / "build/release/labctl")


def levels(values, mode="TRACKED"):
    out = [{"resolution": h, "value": v, "converged": True, "residual": 1e-10, "solver_tolerance": 1e-6, "raw_peak_Pa": v} for h, v in zip((.01, .005, .0025), values)]
    return {"ok": True, "evidence": {"criterion_met": True, "trend": "MONOTONIC", "levels": out, "GCI_absolute": 0.0, "stress_evidence": {"status": "CONVERGED", "peak_origin": "SUPPORT"},
                                     "mode_tracking": {"status": mode, "minimum_mac": .99, "order_switches": 0}, "dropped_levels": 0, "confidence": "GOOD", "evidence_verified": True}}


CALLS = []


def stub_study(*args, **kwargs):
    metric, tag = args[4], args[6]
    CALLS.append(tag)
    values = {"section_displacement": (-.00081, -.00080, -.00080), "stress_region": (50e6, 50.2e6, 50.3e6), "von_mises": (60e6, 80e6, 105e6), "energy": (.78, .79, .79),
              "frequency": (610., 601., 599.), "buckling": (12.5, 11.7, 11.5)}[metric]
    return levels(values)


def settings():
    s = CP.Settings.bounded()
    s.pop, s.gens, s.rounds, s.promote, s.calibrate_samples = 6, 1, 1, 3, 3
    s.verify_k = {"box": 1, "ibeam": 1, "channel": 1}
    s.robust_geometry, s.robust_scale, s.trap_pop, s.trap_gens, s.audit_rejections = 6, 20, 6, 1, 3
    return s


def run_campaign(out, stages=None, families=("box", "ibeam", "channel")):
    c = CP.Campaign(out, exe, workers=4, seed=11, compute="cpu", gpu_concurrency=2, solve_timeout=240, settings=settings(), log=lambda *a: None)
    try:
        for key in families:
            c.stage_search(key)
        c.stage_verify(list(families))
        c.stage_audit(list(families))
        c.stage_trap(list(families))
        c.stage_robust(list(families))
        c.stage_commit(list(families))
        summary = c.summarize()
    finally:
        c.close()
    return summary


def main():
    out = Path(tempfile.mkdtemp(prefix="driver-", dir=ROOT / "tmp"))
    try:
        with patch("certification.evidence.run_study", side_effect=stub_study), patch("certification.t10_gate", return_value={"status": "PASS", "reasons": []}):
            c = CP.Campaign(out, exe, workers=4, seed=11, compute="cpu", gpu_concurrency=2, solve_timeout=240, settings=settings(), log=lambda *a: None)
            try:
                c.stage_ladder(levels=("F1", "F2", "F3"))
                c.stage_calibrate()
            finally:
                c.close()
            first = run_campaign(out)
        for key in ("box", "ibeam", "channel"):
            fam = first["families"][key]
            assert fam["generated"] >= 6 and fam["promoted_to_F3"] >= 1, (key, fam)
        assert first["families"]["box"]["certified"] >= 1 and first["families"]["ibeam"]["certified"] >= 1 and first["totals"]["certified"] >= 2, first["totals"]
        archive = json.loads((out / "archive.json").read_text())
        assert archive["fronts"]["certified"] and set(archive["fronts"]["certified"]) <= set(archive["fronts"]["exploratory"])
        assert all(c["id"] == R.candidate_id(c["family"], c["design"]) for c in archive["candidates"]), "identities are the stable ones"
        commit = json.loads((out / "commit.json").read_text())
        assert commit["committed_model"]["idealization"] == ("beam" if commit["family"] == "box" else "shell"), commit["committed_model"]
        assert commit["verification"]["consistent"] and commit["baseline_untouched"] and Path(commit["project"]).name.startswith(commit["candidate"]), commit.get("verification")
        robust = json.loads((out / "robust.json").read_text())
        assert robust["family_winners"] and robust["robust"]["mc"]["statement"] and "tightened_search" in robust, list(robust)
        assert (out / "audit.json").exists() and (out / "journal.jsonl").exists() and (out / "campaign.json").exists()
        studies_first = len(CALLS)
        # --- a restart on the finished directory is free: no study, no evaluation, no second commit
        before = {p.name: p.stat().st_mtime_ns for p in (out / "final").iterdir()}
        CALLS.clear()
        with patch("certification.evidence.run_study", side_effect=stub_study), patch("certification.t10_gate", return_value={"status": "PASS", "reasons": []}):
            again = run_campaign(out)
        assert CALLS == [] and before == {p.name: p.stat().st_mtime_ns for p in (out / "final").iterdir()}, "a restart must not re-run a study or re-commit"
        assert again["families"]["box"]["best_certified"] == first["families"]["box"]["best_certified"]
        manifest = json.loads((out / "campaign.json").read_text())
        assert len(manifest["invocations"]) >= 3 and all(v["status"] == "done" for v in manifest["stages"].values()), manifest["stages"]
        # --- an interruption in the middle of the verification stage, then a resume: the studies that finished are not repeated
        out2 = Path(tempfile.mkdtemp(prefix="driver-int-", dir=ROOT / "tmp"))
        CALLS.clear()
        with patch("certification.evidence.run_study", side_effect=stub_study), patch("certification.t10_gate", return_value={"status": "PASS", "reasons": []}):
            c = CP.Campaign(out2, exe, workers=4, seed=11, compute="cpu", gpu_concurrency=2, solve_timeout=240, settings=settings(), log=lambda *a: None)
            c.stage_ladder(levels=("F1", "F2", "F3"))
            c.stage_calibrate()
            c.stage_search("box")
            seen = []

            def dying(*args, **kwargs):
                seen.append(args[6])
                if len(seen) == 7:
                    raise KeyboardInterrupt            # the user stops the campaign in the middle of the evidence chain
                return stub_study(*args, **kwargs)
            try:
                with patch("certification.evidence.run_study", side_effect=dying):
                    c.stage_verify(["box"])
            except KeyboardInterrupt:
                pass
            finally:
                c.interrupted = True
                c.close("interrupted")
            done_before = len(seen) - 1
            CALLS.clear()
            c2 = CP.Campaign(out2, exe, workers=4, seed=11, compute="cpu", gpu_concurrency=2, solve_timeout=240, settings=settings(), log=lambda *a: None)
            try:
                c2.stage_search("box")
                c2.stage_verify(["box"])
            finally:
                c2.close()
        assert done_before == 6 and not any(t in seen[:6] for t in CALLS), (seen[:6], CALLS[:3])        # the six finished studies were not repeated
        assert (out2 / "verify-box.json").exists()
        shutil.rmtree(out2, ignore_errors=True)
        print(f"PASS driver smoke: {studies_first} stubbed studies, certified {[(k, v['certified']) for k, v in first['families'].items()]}, restart free, interrupted run resumed")
    finally:
        shutil.rmtree(out, ignore_errors=True)


main()
