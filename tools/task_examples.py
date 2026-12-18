#!/usr/bin/env python3
"""Records REAL responses of the task tools of the Engineering API v2 (Phase 24C) for the handoff of the Assistant interface: docs/PHASE24C_HANDOFF.md quotes them.

    python3 tools/task_examples.py --out tmp/phase24c/examples [--exe build/release/labctl]

The project is the beam strip of tests/fixtures/task (a solve takes a millisecond, a four-level study 0.15 s), so the whole recording takes a few seconds and can be regenerated after any change of the
model; the Box of the demo project (two runs of about three hours in all) is recorded by `examples/nonlinear-arc-length-demo.py --examples DIR`. Files written, one per call:

  task.set.json task.inspect.draft.json task.inspect.running.json task.attempts.running.json task.inspect.done.json task.attempts.done.json task.proposal.json task.accept.json task.inspect.accepted.json
  task.inspect.nosolution.json task.attempts.nosolution.json   task.inspect.band.json (an UNDETERMINED point)   task.point.json task.claim.json task.attempt.record.json task.propose.json
  task.inspect.external.json errors.json draft.diff.json
"""
import argparse
import json
import shutil
import sys
import tempfile
import time
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "tools" / "autodesign"))
from labclient import LabHost, LabError   # noqa: E402


def dump(out, name, value):
    (out / name).write_text(json.dumps(value, indent=2, ensure_ascii=False) + "\n")


def wait_for(host, task, states):
    while True:
        info = host.data("task.inspect", id=task)
        if info["state"] in states:
            return info
        time.sleep(0.01)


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
        with LabHost(args.exe, project, "task-examples", compute="cpu", solve_timeout=600) as host:
            host.open_session("Task examples")
            parameters = {p["name"]: p["id"] for p in host.data("parameter.list", limit=64)["items"]}
            requirements = {r["name"]: r for r in host.data("requirement.list", limit=64)["items"]}
            buckling, mass = requirements["Buckling factor at least 2"], requirements["Mass at most 1 kg"]
            definition = dict(name="Thinnest strip", sense="minimize", objective="mass", engine="local", max_evaluations=64,
                              variables=[dict(parameters=[parameters["t"]], lo="1.5 mm", hi="4 mm", step="0.05 mm", safer="up")], requirements=[buckling["id"], mass["id"]])

            def refused(label, tool, **arguments):
                try:
                    host.call(tool, **arguments)
                except LabError as e:
                    errors[label] = {"tool": tool, "arguments": arguments, "error": {"code": e.code, "message": e.message}}
                    return
                raise AssertionError(f"{tool} should have been refused")

            host.call("draft.create")
            refused("not_a_whole_number_of_steps", "task.set", **{**definition, "variables": [dict(parameters=[parameters["t"]], lo="1.5 mm", hi="4.03 mm", step="0.05 mm", safer="up")]})
            refused("a_single_solve_is_never_a_verdict", "task.set", **{**definition, "requirements": [requirements["Buckling factor at least 2, one solve"]["id"]]})
            made = host.call("task.set", **definition)
            dump(out, "task.set.json", made["data"])
            dump(out, "draft.diff.json", host.data("draft.diff"))
            task = made["result_id"]
            external = host.call("task.set", **{**definition, "name": "Thinnest strip, external agent", "engine": "external"})["result_id"]
            nothing = host.call("task.set", **{**definition, "name": "Strip nobody can make strong enough", "requirements": [requirements["Buckling factor at least 100"]["id"]]})["result_id"]
            banded = host.call("task.set", **{**definition, "name": "Strip with a limit at the factor of 2.5 mm", "requirements": [requirements["Buckling factor at least the value at 2.5 mm"]["id"]]})["result_id"]
            host.call("draft.commit")
            dump(out, "task.inspect.draft.json", host.data("task.inspect", id=task))
            dump(out, "task.list.json", host.data("task.list"))
            refused("a_task_for_an_external_agent_is_not_run_by_the_engine", "task.run", id=external)
            refused("nothing_to_accept_in_a_draft", "task.accept", id=task)

            # the local engine: a sample while it runs, the end, the attempts, the proposal
            host.data("task.run", id=task)
            running = None
            while True:
                info = host.data("task.inspect", id=task)
                if info["state"] == "RUNNING" and info["run"]["attempts"] >= 3 and running is None:
                    running = info
                    dump(out, "task.inspect.running.json", info)
                    dump(out, "task.attempts.running.json", host.data("task.attempts", id=task, limit=16))
                if info["state"] != "RUNNING":
                    break
                time.sleep(0.005)
            dump(out, "task.inspect.done.json", info)
            dump(out, "task.attempts.done.json", host.data("task.attempts", id=task, limit=16))
            dump(out, "task.proposal.json", host.data("task.proposal", id=task))
            refused("a_task_that_has_run_cannot_be_edited", "task.set", id=task, name="renamed")
            dump(out, "task.accept.json", host.data("task.accept", id=task))
            dump(out, "task.inspect.accepted.json", host.data("task.inspect", id=task))
            refused("accepting_twice", "task.accept", id=task)

            # no solution, and an undetermined point
            host.data("task.run", id=nothing)
            dump(out, "task.inspect.nosolution.json", wait_for(host, nothing, {"NO_SOLUTION", "PROPOSAL_READY"}))
            dump(out, "task.attempts.nosolution.json", host.data("task.attempts", id=nothing, limit=16))
            host.data("task.run", id=banded)
            dump(out, "task.inspect.band.json", wait_for(host, banded, {"PROPOSAL_READY", "NO_SOLUTION"}))
            dump(out, "task.attempts.band.json", host.data("task.attempts", id=banded, limit=16))
            host.call("project.save")

        with LabHost(args.exe, project, "task-examples-agent", compute="cpu", solve_timeout=600) as host:
            host.open_session("An external agent")
            ladder = requirements["Buckling factor at least 2"]["evidence"][0]
            claim = host.call("task.claim", id=external, client="scripted-bisection-agent", version="1.0")
            dump(out, "task.claim.json", claim["data"])
            identity = claim["data"]["client"]
            host.call("draft.create")
            point = host.data("task.point", id=external, index=[30])
            dump(out, "task.point.json", point)
            refused("nothing_to_judge_before_the_solve", "task.attempt.record", id=external, client=identity, index=[30])
            for override in point["overrides"]:
                host.call("parameter.set", id=override["parameter"], expression=override["expression"])
            host.data("verification.study.run", id=ladder, compute="cpu")
            recorded = host.data("task.attempt.record", id=external, client=identity, index=[30])
            dump(out, "task.attempt.record.json", recorded)
            refused("a_point_twice", "task.attempt.record", id=external, client=identity, index=[30])
            refused("another_client", "task.attempt.record", id=external, client="somebody else", index=[30])
            saved = host.call("draft.save_as_variant", name="Scripted agent proposal")["data"]
            host.call("draft.commit")
            dump(out, "task.propose.json", host.data("task.propose", id=external, client=identity, variant=saved["variant"]))
            dump(out, "task.inspect.external.json", host.data("task.inspect", id=external))
    dump(out, "errors.json", errors)
    print(f"wrote {len(list(out.glob('*.json')))} files to {out}")


if __name__ == "__main__":
    main()
