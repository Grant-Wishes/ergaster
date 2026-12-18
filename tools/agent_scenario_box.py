#!/usr/bin/env python3
"""An agent redesigns the wall thickness of the Box 139.104 g, using ONLY the Engineering API v2.

    python3 tools/agent_scenario_box.py --exe build/release/labctl                      # headless host on a COPY of the demo project
    python3 tools/agent_scenario_box.py --socket "$HOME/Library/Application Support/org.laboratory.development/agent/laboratory.sock"   # the running application

The scenario is what a coding agent does with the product, with no mouse and no file edit:

  1 inspect   the structure (parts, parameters, section properties), the studies, the results and the evidence that exist
  2 baseline  the committed design: linear buckling and arc-length path of the Box in axial compression (the control case of the demo)
  3 draft     draft.create, then a significant parameter changed in the draft: the wall thickness tw = tf of the Box section (the section follows its parameters)
  4 solve     the same two solves on the draft; the load-factor target of the arc-length study is moved with the geometry (1.5 x the linear factor)
  5 evidence  stability, critical points, how the path ended, and the NumericalEvidence of the path-following (sensitivity of the first critical load to the arc length)
  6 compare   draft against baseline: linear factor, first critical point (or its absence), mass, termination
  7 decide    a stated rule decides, from the numbers, between draft.commit and draft.discard; nothing else decides
  8 undo/redo the commit is undone and redone through project.undo / project.redo with the revision check, and the parameters are read back each time

The default candidates are 1.0 mm (a thinner wall: expected to fail the rule, the draft is DISCARDED) and 1.6 mm (expected to pass, the draft is COMMITTED). The rule
is an argument, not a secret: the candidate must raise the first critical load of the nonlinear path by at least `--min-gain` (default 1.15 x the baseline), keep the
mass within `--max-mass-gain` (default +20 %), and its arc-length path must end by a REQUESTED stop (complete), because a partial path is no evidence.

Concurrency (docs/AGENT_ARCHITECTURE.md): with the application open on the same project, every call goes through its authoritative thread. The agent edits a DRAFT
(its own candidate); the live project and the window change only when draft.commit publishes one history entry, which is checked against the base revision. A discard
leaves the live project untouched. `--on-step CMD` runs `CMD <step>` after every step, so that a screenshot of the window can be taken at that moment.

Output: one line per step on stdout, the full numbers in `--out` (JSON), a Markdown table in `--markdown`. Exit code 0 when the scenario behaved as designed (the
thin candidate discarded, the thick one committed, undo and redo restored the values), 1 otherwise.
"""
import argparse
import json
import math
import os
import shutil
import socket
import subprocess
import sys
import tempfile
import time
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "tools" / "autodesign"))
from labclient import LabHost, LabError, MAX_SESSIONS_PER_HOST   # noqa: E402

STUDY_ARC = "Box 139.104 g axial compression (control case), arc length"
STUDY_LINEAR = "Box 139.104 g axial compression, linear buckling"
PART = "Box 139.104 g"


class _SocketIO:
    """The few file-like and process-like methods LabHost uses, over a Unix socket."""

    def __init__(self, path):
        self.sock = socket.socket(socket.AF_UNIX, socket.SOCK_STREAM)
        self.sock.connect(path)
        self.stdin = self
        self.stdout = self

    def write(self, data):
        self.sock.sendall(data)

    def fileno(self):
        return self.sock.fileno()

    def close(self):
        try:
            self.sock.close()
        except OSError:
            pass

    def poll(self):
        return None

    def wait(self, timeout=None):
        return 0

    def kill(self):
        self.close()


class SocketHost(LabHost):
    """The same client as LabHost, attached to the socket of a running application instead of a process of its own."""

    def __init__(self, socket_path, name="scenario", request_timeout=600.0, compute="cpu", solve_timeout=900.0):
        self.exe, self.project, self.name = None, socket_path, name
        self.compute, self.solve_timeout, self.gpu_slots = compute, solve_timeout, None
        self.request_timeout, self.deadline = request_timeout, None
        self._stderr = tempfile.TemporaryFile()
        self.proc = _SocketIO(socket_path)
        self._fd = self.proc.fileno()
        self._buffer = b""
        self._id = 0
        import threading
        self._lock = threading.Lock()
        self.token = None
        self.sessions_opened = self.session_calls = self.session_experiments = self.total_calls = self.total_experiments = 0
        self.busy_seconds = 0.0
        self.audits = []

    def close(self):
        try:
            if self.token:
                self.close_session()
        finally:
            self.proc.close()


class Scenario:
    def __init__(self, host, args):
        self.host, self.args = host, args
        self.report = dict(steps=[], candidates=[], rule=dict(min_gain=args.min_gain, max_mass_gain=args.max_mass_gain))
        self.t0 = time.monotonic()

    def step(self, name, text, data=None):
        line = f"[{time.monotonic() - self.t0:6.1f}s] {name:9s} {text}"
        print(line, flush=True)
        self.report["steps"].append(dict(step=name, text=text, data=data))
        if self.args.on_step:
            subprocess.run(f"{self.args.on_step} {name}", shell=True, check=False)
        if self.args.pause:
            time.sleep(self.args.pause)

    # -- helpers ---------------------------------------------------------------------------
    def listing(self, tool, **arguments):
        items, offset = [], 0
        while True:
            page = self.host.data(tool, offset=offset, limit=64, **arguments)
            items += page["items"]
            offset = page.get("next_offset", len(items))
            if offset >= page["total"] or not page["items"]:
                return items

    def session(self, goal):
        if self.host.token:
            self.host.close_session()
        self.host.open_session(goal, permissions=31)       # READ EDIT SIMULATE EXPERIMENT RUNTIME: no SAVE, the scenario never writes a file

    def parameters(self):
        part = {p["name"]: p["id"] for p in self.listing("part.list")}[PART]
        return {p["name"]: p for p in self.listing("parameter.list") if p["part"] == part}

    def study_ids(self):
        return {s["name"]: s["id"] for s in self.listing("structural.study.list")}

    def set_size(self, ids):
        if self.args.size_mm:
            for sid in ids:
                self.host.call("structural.study.set", id=sid, size=self.args.size_mm / 1000)

    def solve_linear(self, study):
        solved = self.host.data("structural.solve", id=study, compute="cpu")
        modes = self.host.data("structural.mode.list", id=solved["id"])
        return dict(result=solved["id"], factor=modes["buckling_factors"][0], factors=modes["buckling_factors"][:3], mass_kg=solved.get("mass_kg"),
                    nodes=solved.get("nodes"), dofs=solved.get("dofs"), warnings=solved.get("warnings"), eigen_residual=(modes.get("eigen_residuals") or [None])[0])

    def solve_arc(self, study, target):
        nonlinear = next(n for n in self.listing("structural.nonlinear.list") if n["study"] == study)
        self.host.call("structural.nonlinear.set", id=nonlinear["id"], arc_lambda_target=target)
        solved = self.host.data("structural.solve", id=study, compute="cpu")
        n = solved["nonlinear"]
        arc = n["arc_length"]
        points = arc["critical_points"]
        return dict(result=solved["id"], complete=solved["complete"], termination=solved["termination"], target=target, mass_kg=solved.get("mass_kg"),
                    stability=n["stability"]["summary"], stable_path=n["stability"]["stable_path"], unstable_increments=n["stability"].get("unstable_increments"),
                    critical=[dict(type=p["type"], load_factor=p["load_factor"], lower=p["load_factor_lower"], upper=p["load_factor_upper"], tests_agree=p["tests_agree"],
                                   near_degenerate=p["eigenvalues"]["near_degenerate"]) for p in points],
                    branches=[b["status"] for b in arc["branches"]], accepted=n.get("accepted"), rejected=n.get("rejected"))

    def evidence(self, study):
        self.host.call("verification.study.set", version=1, target=study, source="0", domain=0, kind=4, levels=3, metric=11, axis=0, initial=self.args.evidence_arc,
                       ratio=2, duration=1, absolute_tolerance=1e-9, relative_tolerance=.01, name="Arc length sensitivity of the first critical load")
        study_id = next(v for v in self.listing("verification.study.list") if v["name"].startswith("Arc length sensitivity"))["id"]
        e = self.host.data("verification.study.run", id=study_id)
        return dict(values=[l["value"] for l in e["levels"]], confidence=e["confidence"], termination=e["termination"], path_complete=e["path_complete"],
                    evidence_verified=e["evidence_verified"], warnings=e["warnings"], trend=e.get("trend"))

    def read_wall(self):
        p = self.parameters()
        return p["tw"]["expression"], p["tf"]["expression"], p["tw"]["value_SI"]

    # -- the rule --------------------------------------------------------------------------
    def decide(self, base, cand):
        why = []
        base_cap = base["arc"]["critical"][0]["load_factor"] if base["arc"]["critical"] else base["arc"]["target"]
        cand_cap = cand["arc"]["critical"][0]["load_factor"] if cand["arc"]["critical"] else cand["arc"]["target"]
        gain = cand_cap / base_cap
        mass_gain = cand["linear"]["mass_kg"] / base["linear"]["mass_kg"] - 1
        ok = True
        if gain < self.args.min_gain:
            ok = False
            why.append(f"first critical load {cand_cap:.4g} is {gain:.3f} x the baseline {base_cap:.4g}, below the required {self.args.min_gain}")
        else:
            why.append(f"first critical load {cand_cap:.4g} = {gain:.3f} x the baseline {base_cap:.4g} (required {self.args.min_gain})")
        if mass_gain > self.args.max_mass_gain:
            ok = False
            why.append(f"mass {cand['linear']['mass_kg'] * 1000:.2f} g is {100 * mass_gain:+.1f} % (limit +{100 * self.args.max_mass_gain:.0f} %)")
        else:
            why.append(f"mass {cand['linear']['mass_kg'] * 1000:.2f} g, {100 * mass_gain:+.1f} % (limit +{100 * self.args.max_mass_gain:.0f} %)")
        if not cand["arc"]["complete"]:
            ok = False
            why.append(f"the arc-length path is PARTIAL ({cand['arc']['termination']}): no evidence")
        if "evidence" in cand and cand["evidence"] is not None:
            e = cand["evidence"]
            spread = (max(e["values"]) - min(e["values"])) / abs(e["values"][-1]) if e["values"] else math.inf
            if spread > 0.01 or not e["path_complete"]:
                ok = False
                why.append(f"the critical load changes by {100 * spread:.2f} % with the arc length, path complete {e['path_complete']}: not converged")
            else:
                why.append(f"the critical load changes by {100 * spread:.3f} % over three arc lengths (confidence {e['confidence']}), path complete {e['path_complete']}, evidence_verified {e['evidence_verified']}: "
                           "the decision rests on the rule above, it is not a certification")
        return ok, why, gain, mass_gain

    # -- the scenario ----------------------------------------------------------------------
    def run(self):
        a, host = self.args, self.host
        info = host.rpc("api.info")
        self.session("Inspect the Box 139.104 g and propose a thicker wall")
        inspect = host.data("project.inspect")
        studies = self.study_ids()
        arc_id, lin_id = studies[STUDY_ARC], studies[STUDY_LINEAR]
        params = self.parameters()
        section = next(s for s in self.listing("structural.section.list") if s["name"].startswith("Box"))
        props = host.data("structural.section.properties", id=section["id"])
        results = host.data("structural.result.list")["items"]     # immutable results of THIS session (session-local IDs): none before the first solve
        evidence_existing = self.listing("verification.study.list")
        self.step("inspect", f"Engineering API v{info['engineering_api_version']} · document format {info['document_version']} · project revision {inspect['revision']} · {len(studies)} studies · Box wall {params['tw']['expression']} / {params['tf']['expression']} · "
                  f"section area {props.get('area_m2', props.get('area', float('nan'))) * 1e6:.1f} mm2 · {len(results)} results · {len(evidence_existing)} evidence studies",
                  dict(revision=inspect["revision"], studies=studies, parameters={k: v["expression"] for k, v in params.items()}, section=props))
        base_revision = inspect["revision"]
        baseline = None
        for index, thickness in enumerate(a.candidates):
            self.session(f"Candidate {thickness} mm for the wall of the Box 139.104 g")
            host.call("draft.create")
            self.set_size([lin_id, arc_id])
            if baseline is None:
                lin = self.solve_linear(lin_id)
                arc = self.solve_arc(arc_id, round(1.5 * lin["factor"], 3))
                baseline = dict(linear=lin, arc=arc)
                first = arc["critical"][0] if arc["critical"] else None
                self.step("baseline", f"committed design tw = tf = {params['tw']['expression']}: linear factor {lin['factor']:.5g} · arc length {arc['termination']} "
                          f"{'(complete)' if arc['complete'] else '(PARTIAL)'} · " + (f"first critical point {first['type']} at {first['load_factor']:.5g}" if first else "no critical point") +
                          f" · mass {lin['mass_kg'] * 1000:.2f} g", baseline)
                self.report["baseline"] = baseline
            tw, tf = params["tw"]["id"], params["tf"]["id"]
            expression = f"{thickness:g} mm"
            host.call("parameter.set", id=tw, expression=expression)
            host.call("parameter.set", id=tf, expression=expression)
            diff = host.data("draft.diff")
            self.step("draft", f"draft open on revision {base_revision}: tw = tf = {expression} · {diff.get('total', len(diff.get('items', [])))} change record(s) in draft.diff", diff)
            lin = self.solve_linear(lin_id)
            arc = self.solve_arc(arc_id, round(1.5 * lin["factor"], 3))
            cand = dict(thickness_mm=thickness, linear=lin, arc=arc, evidence=None)
            first = arc["critical"][0] if arc["critical"] else None
            self.step("solve", f"draft tw = tf = {expression}: linear factor {lin['factor']:.5g} ({lin['factor'] / baseline['linear']['factor']:.3f} x) · arc length {arc['termination']} "
                      f"{'(complete)' if arc['complete'] else '(PARTIAL)'} · " + (f"first critical point {first['type']} at {first['load_factor']:.5g}" if first else "no critical point") +
                      f" · mass {lin['mass_kg'] * 1000:.2f} g", dict(linear=lin, arc=arc))
            screening = (first["load_factor"] if first else arc["target"]) / (baseline["arc"]["critical"][0]["load_factor"] if baseline["arc"]["critical"] else baseline["arc"]["target"])
            if screening >= a.min_gain and not a.no_evidence and arc["complete"]:
                cand["evidence"] = self.evidence(arc_id)
                e = cand["evidence"]
                self.step("evidence", f"first critical load at three arc lengths {', '.join(f'{v:.6g}' for v in e['values'])} · confidence {e['confidence']} · path_complete {e['path_complete']} · "
                          f"evidence_verified {e['evidence_verified']} · stability {arc['stability']} · {len(arc['critical'])} critical point(s), branches {arc['branches']}", e)
            else:
                self.step("evidence", f"stability {arc['stability']} · {len(arc['critical'])} critical point(s) · termination {arc['termination']} · NumericalEvidence "
                          f"{'skipped (screening failed: the heavy study is not spent on a rejected design)' if screening < a.min_gain else 'skipped'}", dict(arc=arc))
            ok, why, gain, mass_gain = self.decide(baseline, cand)
            table = [("linear buckling factor", baseline["linear"]["factor"], lin["factor"]),
                     ("first critical load (path)", baseline["arc"]["critical"][0]["load_factor"] if baseline["arc"]["critical"] else None, first["load_factor"] if first else None),
                     ("mass kg", baseline["linear"]["mass_kg"], lin["mass_kg"])]
            compare = None
            try:
                compare = host.data("structural.result.compare", a=baseline["linear"]["result"], b=lin["result"])
            except LabError as error:
                compare = dict(error=str(error))
            self.step("compare", "draft against baseline: " + " · ".join(f"{n} {x:.5g} -> {y:.5g}" if x is not None and y is not None else f"{n} {x} -> {y}" for n, x, y in table) +
                      f" · API compare identity {json.dumps({k: v for k, v in (compare or {}).items() if 'identity' in k or 'same' in k})[:120]}", dict(table=table, compare=compare))
            cand.update(decision="COMMIT" if ok else "DISCARD", reasons=why, gain=gain, mass_gain=mass_gain)
            self.report["candidates"].append(cand)
            if not ok:
                host.call("draft.discard")
                live = self.read_wall()
                self.step("decide", f"DISCARD {expression}: " + "; ".join(why) + f" · live wall after the discard {live[0]} / {live[1]} (unchanged: {live[0] == params['tw']['expression']})", cand)
                cand["live_after"] = live
                continue
            committed = host.call("draft.commit")
            revision = committed["current_revision"] if "current_revision" in committed else committed.get("revision")
            live = self.read_wall()
            self.step("decide", f"COMMIT {expression}: " + "; ".join(why) + f" · live revision {revision}, wall {live[0]} / {live[1]}", cand)
            cand["live_after"] = live
            # undo / redo with the revision check
            now = host.data("project.inspect")["revision"]
            host.call("project.undo", expected_revision=now)
            undone = self.read_wall()
            now = host.data("project.inspect")["revision"]
            host.call("project.redo", expected_revision=now)
            redone = self.read_wall()
            ok_undo = undone[0] == params["tw"]["expression"] and redone[0] == expression
            self.step("undo/redo", f"project.undo -> wall {undone[0]} / {undone[1]} (baseline {params['tw']['expression']}) · project.redo -> {redone[0]} / {redone[1]} · restored as expected: {ok_undo}",
                      dict(undone=undone, redone=redone))
            cand["undo_redo_ok"] = ok_undo
            if a.save:
                self.session("Save the accepted design")
        outcome = [c["decision"] for c in self.report["candidates"]]
        self.report["outcome"] = outcome
        expected = [("COMMIT" if c["thickness_mm"] >= a.accept_from_mm else "DISCARD") for c in self.report["candidates"]]
        self.report["as_designed"] = outcome == expected and all(c.get("undo_redo_ok", True) for c in self.report["candidates"])
        host.close_session()
        return self.report["as_designed"]


def markdown(report):
    rows = ["| candidate | linear factor | first critical load | mass g | arc length | decision |", "|---|---:|---:|---:|---|---|"]
    b = report["baseline"]
    first = b["arc"]["critical"][0]["load_factor"] if b["arc"]["critical"] else None
    rows.append(f"| baseline 1.4 mm | {b['linear']['factor']:.5g} | {first if first is None else format(first, '.5g')} | {b['linear']['mass_kg'] * 1000:.2f} | {b['arc']['termination']} | — |")
    for c in report["candidates"]:
        f = c["arc"]["critical"][0]["load_factor"] if c["arc"]["critical"] else None
        rows.append(f"| {c['thickness_mm']:g} mm | {c['linear']['factor']:.5g} ({c['linear']['factor'] / b['linear']['factor']:.3f} x) | {f if f is None else format(f, '.5g')} ({c['gain']:.3f} x) | "
                    f"{c['linear']['mass_kg'] * 1000:.2f} ({100 * c['mass_gain']:+.1f} %) | {c['arc']['termination']} | **{c['decision']}** |")
    return "\n".join(rows) + "\n"


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--exe", default=str(ROOT / "build/release/labctl"))
    parser.add_argument("--project", default=str(ROOT / "examples/nonlinear-arc-length-demo.lab"), help="the project; a COPY is opened, never the file itself")
    parser.add_argument("--socket", help="the socket of a running application that has the project open (then --exe and --project are not used)")
    parser.add_argument("--candidates", type=lambda s: [float(x) for x in s.split(",")], default=[1.0, 1.6], help="wall thickness in mm, comma separated")
    parser.add_argument("--accept-from-mm", type=float, default=1.5, help="the design expectation: candidates from this thickness up are expected to be committed")
    parser.add_argument("--min-gain", type=float, default=1.15)
    parser.add_argument("--max-mass-gain", type=float, default=.20)
    parser.add_argument("--size-mm", type=float, default=0, help="change the mesh size of the two studies (tests only; it is part of what is committed)")
    parser.add_argument("--evidence-arc", type=float, default=.1, help="the coarsest arc length of the evidence study (halved twice)")
    parser.add_argument("--no-evidence", action="store_true")
    parser.add_argument("--save", action="store_true", help="not used by the default scenario (it never saves)")
    parser.add_argument("--on-step", help="shell command run as `CMD <step>` after every step (screenshots)")
    parser.add_argument("--pause", type=float, default=0, help="seconds to wait after every step (to look at the window)")
    parser.add_argument("--out", help="JSON with every number")
    parser.add_argument("--markdown", help="Markdown table")
    args = parser.parse_args()
    work = None
    try:
        if args.socket:
            host = SocketHost(args.socket)
        else:
            work = Path(tempfile.mkdtemp(prefix="scenario-", dir=ROOT / "tmp"))
            copy = work / "project.lab"
            shutil.copytree(args.project, copy)
            host = LabHost(args.exe, copy, "scenario", compute="cpu", solve_timeout=900)
        with host:
            scenario = Scenario(host, args)
            try:
                ok = scenario.run()
            except LabError as error:
                print("API error:", error, json.dumps(error.data)[:400], file=sys.stderr)
                ok = False
        if args.out:
            Path(args.out).write_text(json.dumps(scenario.report, indent=1, default=str) + "\n")
        if args.markdown and "baseline" in scenario.report:
            Path(args.markdown).write_text(markdown(scenario.report))
        print("AS DESIGNED" if ok else "NOT AS DESIGNED", scenario.report.get("outcome"), flush=True)
        return 0 if ok else 1
    finally:
        if work:
            shutil.rmtree(work, ignore_errors=True)


if __name__ == "__main__":
    sys.exit(main())
