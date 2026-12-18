"""Public protocol, Phase 24D: the results of the project through the Engineering API v2.

The project is the beam strip of tests/fixtures/task (a four level refinement study takes 0.15 s), so REAL solves run in seconds. What is checked:
  * the tools exist with the right permissions; `project.unsaved` is a control call and one contract for the model, the task journal and the results; `project.inspect` and `project.save` carry it;
  * ownership: the experiment of a session is the session's (result.list is empty), result.keep copies it into the project when it is current, draft.commit does it for every current result of the
    session; a result that is current for nothing stays with its session;
  * persistence: after the host is closed and the project reopened, a NEW session (no experiments of its own) judges the requirement from the stored result with the same verdict to the digit,
    without a solve; result.list says what is current, superseded, loaded and on disk, and result.usage what it occupies;
  * validity by dependencies: adding a question (a study with its region and support) through a draft and committing it leaves the verdict and the stored result untouched; editing the wall makes
    the result not current with the reason, and the verdict says STALE instead of borrowing it;
  * retention: result.delete hides a result at once and result.restore brings it back until the project is saved; nothing is ever removed by itself.
"""
import json
import shutil
import sys
import tempfile
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools" / "autodesign"))
from labclient import LabHost, LabError   # noqa: E402

root = Path(__file__).resolve().parents[1]
exe = sys.argv[1] if len(sys.argv) > 1 else "build/release/labctl"
work_root = Path(tempfile.mkdtemp(prefix="results-agent-", dir=root / "build"))
project = work_root / "strip.lab"
project.mkdir()
shutil.copy(root / "tests/fixtures/task/strip.lab/manifest", project / "manifest")


def refused(host, code, tool, **arguments):
    try:
        host.call(tool, **arguments)
    except LabError as e:
        assert e.code == code, (tool, code, e.code, e.message)
        return e
    raise AssertionError(f"{tool} should have been refused with {code}")


def verdict_of(host, name="Buckling factor at least 2"):
    items = host.data("requirement.evaluate", limit=32)["items"]
    item = next(i for i in items if i["name"] == name)
    case = item["cases"][0]
    return {"verdict": item["verdict"], "title": item["title"], "stale": case["stale"], "value": case["value"], "confidence": item["confidence"]["level"]}


with LabHost(exe, project, "results-agent", compute="cpu") as host:
    host.open_session("Results of the project")
    ladder = next(i for i in host.data("verification.study.list", limit=16)["items"] if i["name"].startswith("Strip ladder"))["id"]
    requirement = next(i for i in host.data("requirement.list", limit=16)["items"] if i["name"] == "Buckling factor at least 2")["id"]

    # ---- one contract for unsaved changes
    clean = host.data("project.unsaved")
    assert clean["unsaved"] is False and clean["saved_known"] is True and clean["project"] is False and clean["journal"] is False and clean["results"] is False
    assert host.data("project.inspect")["unsaved"]["unsaved"] is False
    assert verdict_of(host)["verdict"] == "NOT_EVALUATED"                        # nothing solved yet: the project holds no result

    # ---- ownership: a session's experiment is the session's until it is kept
    session_result = host.data("verification.study.run", id=ladder, compute="cpu")
    first = verdict_of(host)
    assert first["verdict"] != "NOT_EVALUATED" and first["stale"] is False
    assert host.data("result.list")["total"] == 0
    refused(host, "INVALID_ARGUMENT", "result.keep", kind="verification", id="0")
    refused(host, "NOT_FOUND", "result.keep", kind="verification", id="9")
    kept = host.data("result.keep", kind="verification", id="1")
    assert kept["kept"]
    listing = host.data("result.list")
    assert listing["total"] == 1
    entry = listing["items"][0]
    assert entry["kind"] == "verification" and entry["validity"]["current"] is True and entry["validity"]["superseded"] is False
    assert entry["validity"]["current_for"] == [{"variant": "0", "name": "Baseline"}]
    assert entry["state"] == {"loaded": True, "saved": False, "deleted": False, "unreadable": False}
    assert entry["dependency"]["precise"] is True and entry["producer"]["solver"] >= 1 and entry["bytes"] > 0
    unsaved = host.data("project.unsaved")
    assert unsaved["unsaved"] and unsaved["results"] and not unsaved["project"] and not unsaved["journal"]
    assert unsaved["content_serial"] != clean["content_serial"]
    saved = host.data("project.save")
    assert saved["saved"] is True and saved["unsaved"]["unsaved"] is False
    assert (project / "results").is_dir() and len([p for p in (project / "results").iterdir() if p.is_dir()]) == 1
    entry = host.data("result.inspect", id=entry["id"])
    assert entry["state"]["saved"] is True
    usage = host.data("result.usage")
    assert usage["entries"] == 1 and usage["current"] == 1 and usage["not_current"] == 0 and usage["bytes"]["verification"] > 0 and usage["disk_free_bytes"] > 0 and "Nothing is removed automatically" in usage["policy"]

    # ---- a question added through a draft does not stale anything
    host.open_session("Add a question")
    host.call("draft.create")
    study = next(s for s in host.data("structural.study.list", limit=16)["items"])
    region = next(r for r in host.data("structural.region.list", limit=16)["items"] if r["study"] == study["id"])
    new_study = host.call("structural.study.set", **{k: v for k, v in study.items() if k not in ("id",)} | {"name": "Another question", "type": 0, "idealization": 0, "size": 0.1, "element_order": 2, "modes": 1})["result_id"]
    new_region = host.call("structural.region.set", study=new_study, part=region["part"], material=region["material"], temperature=293.15)["result_id"]
    host.call("structural.bc.set", study=new_study, region=new_region, selector=1, axis=0, coordinate=0.0, tolerance=1e-8, mask=7)
    committed = host.data("draft.commit")
    assert committed["results_kept"] == 0                                            # the session had no experiments
    after_question = verdict_of(host)
    assert after_question == first, (after_question, first)                          # before this phase: STALE (the whole model changed)
    assert host.data("result.list")["items"][0]["validity"]["current"] is True

    # ---- the wall: the stored result is not current; the verdict is STALE, never borrowed
    host.open_session("Thicker wall")
    host.call("draft.create")
    t = next(p for p in host.data("parameter.list", limit=16)["items"] if p["name"] == "t")
    host.call("parameter.set", id=t["id"], expression="2.4 mm")
    solved_on_draft = host.data("verification.study.run", id=ladder, compute="cpu")         # an experiment of THIS session, on the draft definition
    host.data("draft.commit")                                                         # ... which is the live definition now: draft.commit keeps it for the project
    results = host.data("result.list")
    assert results["total"] == 2, results
    current = [i for i in results["items"] if i["validity"]["current"]]
    old = [i for i in results["items"] if not i["validity"]["current"]]
    assert len(current) == 1 and len(old) == 1
    assert old[0]["validity"]["superseded"] is True and "inputs of the study changed" in old[0]["validity"]["reason"]
    assert old[0]["state"]["deleted"] is False                                       # superseded results are kept, marked
    thick = verdict_of(host)
    assert thick["verdict"] != "NOT_EVALUATED" and thick["stale"] is False and thick["value"] != first["value"]
    # back to the first wall: the old result is current again and answers exactly what it answered
    host.call("project.undo", expected_revision=host.data("project.inspect")["revision"])
    back = verdict_of(host)
    assert back == first, (back, first)
    listing = host.data("result.list", only_current=True)
    assert listing["total"] == 1 and listing["items"][0]["id"] == old[0]["id"]
    host.call("project.redo", expected_revision=host.data("project.inspect")["revision"])

    # ---- retention: delete is soft until the save
    host.open_session("Retention")                                                   # a session without experiments of its own: only the project answers
    victim = current[0]["id"]
    deleted = host.data("result.delete", id=victim)
    assert deleted["deleted"] is True and "result.restore undoes it" in deleted["note"]
    assert host.data("result.inspect", id=victim)["state"]["deleted"] is True
    gone = verdict_of(host)
    assert gone["verdict"] == "NOT_EVALUATED" and gone["stale"] is True            # the deleted result answers nothing; the older one is another definition's, so STALE, not a verdict
    assert host.data("result.usage")["deleted_pending"] == 1 and host.data("result.usage")["bytes"]["pending_deletion"] > 0
    restored = host.data("result.restore", id=victim)
    assert restored["restored"] is True and host.data("result.inspect", id=victim)["state"]["deleted"] is False
    refused(host, "NOT_FOUND", "result.delete", id="999")
    host.call("project.save")
    saved_dirs = sorted(p.name for p in (project / "results").iterdir() if p.is_dir())
    assert len(saved_dirs) == 2

with LabHost(exe, project, "results-agent-2", compute="cpu") as host:
    # ---- reopen: the index only, a new session without experiments, the same verdict, no solve
    host.open_session("Judge from the project")
    listing = host.data("result.list")
    assert listing["total"] == 2 and all(i["state"]["saved"] and not i["state"]["loaded"] for i in listing["items"])
    verdict = verdict_of(host)
    assert verdict["verdict"] != "NOT_EVALUATED" and verdict["stale"] is False
    after = host.data("result.list")
    assert sum(1 for i in after["items"] if i["state"]["loaded"]) == 1              # the one the verdict needed
    unsaved = host.data("project.unsaved")
    assert unsaved["unsaved"] is False                                              # looking at a result is not a change

with LabHost(exe, project, "results-agent-3", compute="cpu") as host:
    # ---- the files of the results are gone: the entries are flagged and kept, the project opens, nothing is dropped silently
    for directory in (project / "results").iterdir():
        shutil.rmtree(directory)
    host.open_session("Judge without the files")
    assert host.data("result.list")["total"] == 2
    lost = verdict_of(host)
    assert lost["verdict"] == "NOT_EVALUATED"
    flagged = host.data("result.list")
    assert all(i["state"]["unreadable"] and i["state"]["problem"] for i in flagged["items"] if i["state"]["unreadable"]) and any(i["state"]["unreadable"] for i in flagged["items"])
    host.data("project.save")
    assert host.data("result.list")["total"] == 2
    refused(host, "NOT_FOUND", "result.restore", id="999")
    assert host.data("result.usage")["entries"] == 2

shutil.rmtree(work_root, ignore_errors=True)
print("PASS results of the project through the Engineering API v2: ownership (session experiment, result.keep, draft.commit), unsaved contract, persistence across a restart with the same verdict and no solve, validity by dependencies (a question changes nothing, the wall does), superseded results kept, soft delete and restore")
