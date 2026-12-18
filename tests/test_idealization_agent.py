"""Public protocol, Phase 24D-D: the idealization of a study through the Engineering API v2.

The beam strip of tests/fixtures/task (1 m long, 20 mm across, a beam). What is checked: the rule of the core is available (structural.idealization.assess: beam above 8 times, beam for a buckling
question, otherwise solid); a study states its assumptions (structural.study.assumptions) and the idealization row says what is used, which rule chose it and, for a stocky member, the warning with the
numbers; the idealization is overridable per study (structural.study.set records the change as the person's own, rule 1, and answers with the warning of a choice outside its range); the scope of a
verdict carries the idealization and the rule."""
import shutil
import sys
import tempfile
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools" / "autodesign"))
from labclient import LabHost, LabError   # noqa: E402

root = Path(__file__).resolve().parents[1]
exe = sys.argv[1] if len(sys.argv) > 1 else "build/release/labctl"
work_root = Path(tempfile.mkdtemp(prefix="idealization-agent-", dir=root / "build"))
project = work_root / "strip.lab"
project.mkdir()
shutil.copy(root / "tests/fixtures/task/strip.lab/manifest", project / "manifest")


def refused(host, code, tool, **arguments):
    try:
        host.call(tool, **arguments)
    except LabError as e:
        assert e.code == code, (tool, code, e.code, e.message)
        return
    raise AssertionError(f"{tool} should have been refused with {code}")


with LabHost(exe, project, "idealization-agent", compute="cpu") as host:
    host.open_session("The idealization of a study")
    study = host.data("structural.study.list", limit=16)["items"][0]
    region = next(r for r in host.data("structural.region.list", limit=16)["items"] if r["study"] == study["id"])
    part = region["part"]
    assert study["idealization"] == 1 and study["idealization_rule"] == 0

    # ---- the rule of the core
    static = host.data("structural.idealization.assess", part=part, question="static")
    assert static["suggested"] == "beam" and static["rule_applied"] == "slender" and static["member"]["ratio"] == 50 and static["rule"]["slender_above"] == 8
    assert "Beam" in static["text"] and "50" in static["text"]
    buckling = host.data("structural.idealization.assess", part=part, question="buckling")
    assert buckling["suggested"] == "beam" and buckling["rule_applied"] == "buckling"
    refused(host, "NOT_FOUND", "structural.idealization.assess", part="987654")
    refused(host, "INVALID_ARGUMENT", "structural.idealization.assess", part=part, question="thermal")

    # ---- the assumptions of the study
    rows = host.data("structural.study.assumptions", id=study["id"])
    assert [r["key"] for r in rows["rows"]] == ["material", "supports", "loads", "idealization", "mesh", "evidence"]
    ideal = next(r for r in rows["rows"] if r["key"] == "idealization")
    assert ideal["text"].startswith("Beam idealization, no rule recorded") and ideal["warning"] == ""
    assert rows["idealization"]["kind"] == "beam" and rows["idealization"]["rule"] == "none" and rows["idealization"]["in_range"] is True and rows["idealization"]["member"]["ratio"] == 50
    assert "Steel" in next(r for r in rows["rows"] if r["key"] == "material")["text"]
    assert "convergence stud" in next(r for r in rows["rows"] if r["key"] == "evidence")["text"]

    # ---- the verdict says it: the scope of a requirement names the idealization and the rule
    item = next(i for i in host.data("requirement.evaluate", limit=32)["items"] if i["name"] == "Buckling factor at least 2")
    scope = item["cases"][0]["scope"]
    assert scope["idealization"]["kind"] == "beam" and scope["idealization"]["rule"] == "none" and scope["idealization"]["in_range"] is True
    assert any(v["code"] == "idealization" and v["text"].startswith("Beam idealization") for v in scope["verified"])
    mass = next(i for i in host.data("requirement.evaluate", limit=32)["items"] if i["name"] == "Mass at most 1 kg")
    assert "idealization" not in mass["cases"][0]["scope"]

    # ---- the override: an edit of `idealization` is the person's own choice, and a stocky member earns a warning
    host.call("draft.create")
    length = next(p for p in host.data("parameter.list", limit=16)["items"] if p["name"] == "L")
    host.call("parameter.set", id=length["id"], expression="50 mm")
    def edit(**changes):
        current = host.data("structural.study.list", limit=16)["items"][0]       # a record is edited as a whole: the one just read, with the change
        return host.call("structural.study.set", **(current | changes))["data"]
    changed = edit(idealization=2)
    assert changed["idealization"]["rule"] == "user" and changed["idealization"]["kind"] == "shell"
    back = edit(idealization=1)
    assert back["idealization"]["rule"] == "user" and back["idealization"]["kind"] == "beam"
    assert back["idealization"]["in_range"] is False and "Outside the range of the beam idealization" in back["idealization"]["warning"] and "not a beam at all" in back["idealization"]["warning"]
    stated = edit(idealization=1, idealization_rule=2)
    assert stated["idealization"]["rule"] == "slender"                                  # a rule that is stated is kept
    host.data("draft.commit")
    host.open_session("After the commit")
    row = next(r for r in host.data("structural.study.assumptions", id=study["id"])["rows"] if r["key"] == "idealization")
    assert "Outside the range of the beam idealization" in row["warning"] and "2.5 times" in row["warning"] or "2.5" in row["warning"]
    item = next(i for i in host.data("requirement.evaluate", limit=32)["items"] if i["name"] == "Buckling factor at least 2")
    assert item["cases"][0]["scope"]["idealization"]["in_range"] is False and item["cases"][0]["scope"]["idealization"]["rule"] == "slender"

shutil.rmtree(work_root, ignore_errors=True)
print("PASS idealization through the Engineering API v2: the rule of the core, the assumptions of a study, the scope of a verdict, the override recorded as the person's own and the warning of a stocky beam")
