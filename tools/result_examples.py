#!/usr/bin/env python3
"""Records REAL responses of the Phase 24D tools of the Engineering API v2 for the handoff of the interface (docs/PHASE24D_HANDOFF.md quotes them).

    python3 tools/result_examples.py --out tmp/phase24d/examples [--exe build/release/labctl]

The project is the beam strip of tests/fixtures/task (a four level refinement study takes 0.15 s), so the whole recording takes a few seconds. One file per call:

  project.unsaved.clean.json project.unsaved.results.json project.inspect.json project.save.json
  result.keep.json result.list.json result.list.after_wall.json result.inspect.json result.usage.json result.delete.json result.restore.json result.unload.json
  requirement.evaluate.json requirement.evaluate.reopened.json requirement.evaluate.stale.json
  structural.idealization.assess.json structural.study.assumptions.json structural.study.set.json structural.study.assumptions.stocky.json
  host.resources.json session.inspect.json errors.json
"""
import argparse
import json
import shutil
import sys
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "tools" / "autodesign"))
from labclient import LabHost, LabError   # noqa: E402


def dump(out, name, value):
    (out / name).write_text(json.dumps(value, indent=2, ensure_ascii=False) + "\n")


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--exe", default=str(ROOT / "build/release/labctl"))
    parser.add_argument("--out", required=True)
    args = parser.parse_args()
    out = Path(args.out)
    out.mkdir(parents=True, exist_ok=True)
    errors = {}
    with tempfile.TemporaryDirectory(dir=ROOT / "build") as temp:
        project = Path(temp) / "strip.lab"
        project.mkdir()
        shutil.copy(ROOT / "tests/fixtures/task/strip.lab/manifest", project / "manifest")

        def evaluate(host, name="Buckling factor at least 2"):
            return next(i for i in host.data("requirement.evaluate", limit=32)["items"] if i["name"] == name)

        with LabHost(args.exe, project, "result-examples", compute="cpu") as host:
            host.open_session("Result examples")
            ladder = next(i for i in host.data("verification.study.list", limit=16)["items"] if i["name"].startswith("Strip ladder"))["id"]
            dump(out, "project.unsaved.clean.json", host.data("project.unsaved"))
            host.data("verification.study.run", id=ladder, compute="cpu")
            dump(out, "session.inspect.json", host.data("session.inspect"))
            dump(out, "requirement.evaluate.json", evaluate(host))
            dump(out, "result.keep.json", host.data("result.keep", kind="verification", id="1"))
            dump(out, "project.unsaved.results.json", host.data("project.unsaved"))
            dump(out, "project.inspect.json", host.data("project.inspect"))
            dump(out, "result.list.json", host.data("result.list"))
            dump(out, "project.save.json", host.data("project.save"))
            first = host.data("result.list")["items"][0]
            dump(out, "result.inspect.json", host.data("result.inspect", id=first["id"]))
            dump(out, "result.usage.json", host.data("result.usage"))

            # ---- the idealization
            study = host.data("structural.study.list", limit=16)["items"][0]
            region = next(r for r in host.data("structural.region.list", limit=16)["items"] if r["study"] == study["id"])
            dump(out, "structural.idealization.assess.json", host.data("structural.idealization.assess", part=region["part"], question="buckling"))
            dump(out, "structural.study.assumptions.json", host.data("structural.study.assumptions", id=study["id"]))

            # ---- a new wall: the stored result is not current, a new one is kept by draft.commit
            host.open_session("Thicker wall")
            host.call("draft.create")
            t = next(p for p in host.data("parameter.list", limit=16)["items"] if p["name"] == "t")
            host.call("parameter.set", id=t["id"], expression="2.4 mm")
            stale = evaluate(host)                                 # this session has no experiments of its own: only the project answers (the draft is not the live project yet)
            host.data("verification.study.run", id=ladder, compute="cpu")
            committed = host.data("draft.commit")
            dump(out, "draft.commit.json", committed)
            dump(out, "result.list.after_wall.json", host.data("result.list"))
            host.open_session("After the wall")
            dump(out, "requirement.evaluate.after_wall.json", evaluate(host))
            host.call("project.undo", expected_revision=host.data("project.inspect")["revision"])
            host.open_session("Back to 2 mm")
            dump(out, "requirement.evaluate.undone.json", evaluate(host))
            host.call("project.redo", expected_revision=host.data("project.inspect")["revision"])

            # ---- the stocky member, the override
            host.open_session("Stocky")
            host.call("draft.create")
            length = next(p for p in host.data("parameter.list", limit=16)["items"] if p["name"] == "L")
            host.call("parameter.set", id=length["id"], expression="50 mm")
            current = host.data("structural.study.list", limit=16)["items"][0]
            dump(out, "structural.study.set.json", host.call("structural.study.set", **(current | {"idealization": 1}))["data"])
            host.data("draft.commit")
            host.open_session("Stocky judged")
            dump(out, "structural.study.assumptions.stocky.json", host.data("structural.study.assumptions", id=study["id"]))
            dump(out, "requirement.evaluate.stale.json", evaluate(host))

            # ---- retention
            host.open_session("Retention")
            victim = host.data("result.list")["items"][0]["id"]
            dump(out, "result.delete.json", host.data("result.delete", id=victim))
            dump(out, "result.restore.json", host.data("result.restore", id=victim))
            dump(out, "result.unload.json", host.data("result.unload"))
            dump(out, "host.resources.json", host.data("host.resources"))

            def refused(label, tool, **arguments):
                try:
                    host.call(tool, **arguments)
                except LabError as e:
                    errors[label] = {"tool": tool, "arguments": arguments, "error": {"code": e.code, "message": e.message}}
                    return
                raise AssertionError(f"{tool} should have been refused")
            refused("a_result_that_is_not_in_the_session", "result.keep", kind="verification", id="9")
            refused("no_such_result", "result.delete", id="999")

        # ---- a budget that the results of a session already reach
        small = Path(temp) / "small.lab"
        small.mkdir()
        shutil.copy(ROOT / "tests/fixtures/task/strip.lab/manifest", small / "manifest")
        with LabHost(args.exe, small, "result-examples-budget", compute="cpu", results_memory_mb=0.02) as host:
            host.open_session("Budget")
            host.data("verification.study.run", id=next(i for i in host.data("verification.study.list", limit=16)["items"] if i["name"].startswith("Strip ladder"))["id"], compute="cpu")
            try:
                host.call("verification.study.run", id=next(i for i in host.data("verification.study.list", limit=16)["items"] if i["name"].startswith("Strip ladder"))["id"], compute="cpu")
            except LabError as e:
                errors["the_memory_budget_is_reached"] = {"tool": "verification.study.run", "error": {"code": e.code, "message": e.message}}
            dump(out, "host.resources.budget.json", host.data("host.resources"))
    dump(out, "errors.json", errors)
    print(f"wrote {len(list(out.glob('*.json')))} files to {out}")


if __name__ == "__main__":
    main()
