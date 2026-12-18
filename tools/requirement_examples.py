#!/usr/bin/env python3
"""Real responses of the Phase 24B requirement API, recorded from the demo project (examples/nonlinear-arc-length-demo.lab).

Opens a COPY of the demo in `labctl serve`, evaluates its requirements before anything is solved, starts the convergence study of the lateral buckling case as two asynchronous jobs at once
(the baseline and the variant "Box 1.6 mm walls"; solve.start, polling solve.status for the progress), evaluates the requirements again and compares baseline and variant; a second session
does the same for the nominal support stress. Every response of interest is written to
<out>/examples.json under a short name; docs/PHASE24B_HANDOFF.md quotes those files.

The solves are the real ones: the tracked local-buckling ladder of the Box 139.104 g down to 1.25 mm shell elements. Plan for tens of minutes on a loaded machine.

    python3 tools/requirement_examples.py --out tmp/phase24b/examples
"""
import argparse
import json
import shutil
import subprocess
import sys
import time
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]


class Host:
    def __init__(self, exe, project):
        self.process = subprocess.Popen([exe, "serve", "--load", str(project), "--stdio"], stdin=subprocess.PIPE, stdout=subprocess.PIPE, text=True)
        self.sequence = 0
        self.token = None

    def rpc(self, method, **params):
        self.sequence += 1
        request = {"jsonrpc": "2.0", "id": self.sequence, "method": method, "params": {"api_version": 2, **params}}
        self.process.stdin.write(json.dumps(request) + "\n")
        self.process.stdin.flush()
        response = json.loads(self.process.stdout.readline())
        if "error" in response:
            raise SystemExit(f"{method}: {json.dumps(response['error'])}")
        return response["result"]

    def session(self, goal, experiments):
        self.token = self.rpc("session.create", goal=goal, permissions=63, max_calls=500, max_experiments=experiments, max_steps=1000000, timeout=14400)["session"]
        return self.token

    def call(self, tool, **arguments):
        return self.rpc("tools.call", session=self.token, name=tool, arguments=arguments)

    def close(self):
        self.process.stdin.close()
        self.process.wait(timeout=60)


def run_jobs(host, requests, record, label):
    """Start the jobs together, poll until every one has ended, keep a few progress snapshots. Returns {study: status}."""
    started = {name: host.call("solve.start", **request)["data"] for name, request in requests.items()}
    record(f"{label}.solve.start", next(iter(started.values())))
    pending, last, done, snapshots = dict(started), 0.0, {}, 0
    while pending:
        for name in list(pending):
            status = host.call("solve.status", job=pending[name]["job"])["data"]
            if status["state"] in ("SUCCEEDED", "FAILED", "CANCELLED"):
                done[name] = status
                del pending[name]
        if time.monotonic() - last > 90 and pending:
            last = time.monotonic()
            snapshots += 1
            running = host.call("solve.status")["data"]
            record(f"{label}.solve.status.running.{snapshots}", running)
            print(f"{label}: {len(pending)} running; " + ", ".join(f"{j['kind']}#{j['target']} {j['phase']} level {j['progress']['level']}/{j['progress']['levels']} {100 * j['progress']['fraction']:.0f} %"
                                                                    for j in running["jobs"] if j["state"] == "RUNNING"), flush=True)
        time.sleep(1.0)
    record(f"{label}.solve.status.finished", next(iter(done.values())))
    return done


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--exe", default=str(ROOT / "build/release/labctl"))
    parser.add_argument("--project", default=str(ROOT / "examples/nonlinear-arc-length-demo.lab"))
    parser.add_argument("--out", required=True)
    parser.add_argument("--memory-mb", type=float, default=16000, help="memory budget of each job (jobs do not share one)")
    parser.add_argument("--no-stress", action="store_true")
    args = parser.parse_args()
    out = Path(args.out)
    out.mkdir(parents=True, exist_ok=True)
    work = out / "project.lab"
    if work.exists():
        shutil.rmtree(work)
    shutil.copytree(args.project, work)
    examples = {}

    def record(name, value):
        examples[name] = value
        (out / "examples.json").write_text(json.dumps(examples, indent=1) + "\n")

    host = Host(args.exe, work)
    try:
        # A session admits eight experiments (Phase 24A): a ladder of four levels takes four, so the story is told in two sessions. Evidence belongs to the session that computed it.
        host.session("Lateral buckling of the Box: baseline and the 1.6 mm variant", experiments=8)
        verifications = {v["name"]: v["id"] for v in host.call("verification.study.list")["data"]["items"]}
        record("requirement.list", host.call("requirement.list")["data"])
        requirements = {r["name"]: r["id"] for r in host.call("requirement.list")["data"]["items"]}
        record("variant.list", host.call("variant.list")["data"])
        variant = host.call("variant.list")["data"]["items"][0]
        lateral = next(v for name, v in verifications.items() if "lateral" in name)
        lateral_requirement = next(i for name, i in requirements.items() if "lateral" in name)
        for name, rid in requirements.items():
            record(f"before.requirement.evaluate.{rid}", host.call("requirement.evaluate", id=rid)["data"])
        record("before.requirement.attention", host.call("requirement.attention")["data"])
        run_jobs(host, {"baseline": dict(kind="verification", id=lateral, memory_budget_mb=args.memory_mb),
                        "variant": dict(kind="verification", id=lateral, variant=variant["id"], memory_budget_mb=args.memory_mb)}, record, "lateral")
        record("after.requirement.evaluate.lateral", host.call("requirement.evaluate", id=lateral_requirement)["data"])
        record("after.requirement.evaluate.lateral.variant", host.call("requirement.evaluate", id=lateral_requirement, variant=variant["id"])["data"])
        record("after.requirement.attention", host.call("requirement.attention")["data"])
        record("variant.compare", host.call("variant.compare", variants=[variant["id"]])["data"])
        record("session.lateral", host.call("session.inspect")["data"])
        if not args.no_stress:
            host.session("Nominal support stress of the Box", experiments=8)
            stress = next(v for name, v in verifications.items() if "stress" in name)
            run_jobs(host, {"stress": dict(kind="verification", id=stress, memory_budget_mb=args.memory_mb)}, record, "stress")
            for name, rid in requirements.items():
                record(f"stress.requirement.evaluate.{rid}", host.call("requirement.evaluate", id=rid)["data"])
            record("stress.requirement.attention", host.call("requirement.attention")["data"])
    finally:
        host.close()
    print(f"wrote {out / 'examples.json'}: {len(examples)} responses")


if __name__ == "__main__":
    sys.exit(main())
