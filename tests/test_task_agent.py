"""Public protocol, Phase 24C: tasks through the Engineering API v2.

The project is the beam strip of tests/fixtures/task (buckling factor = (b t^3) / (20 mm (2 mm)^3), a four level refinement study of 0.15 s), so that REAL solves run in seconds. What is checked:
  * the tools exist with the right permissions and classification; a task is a template edited in a draft like any other record, the journal is read from the live project;
  * the local engine (task.run): a run billed to the task budget, progress, the proposal as a variant, accept (one undoable step; the task keeps saying ACCEPTED after the undo), reject, cancel (the
    attempts of a cancelled run are a prefix of the attempts of the full run), persistence, a run that was saved while running is INTERRUPTED at load;
  * the bridge (C2): a SCRIPTED agent, plain Python, no model, solves the task of the hard gate B3a only through the API: it claims the task, solves each point in its own sessions (a session admits
    two four level studies), has the core judge it (task.attempt.record), saves its answer with draft.save_as_variant and proposes it. It lands on the SAME point as the local engine, with the same
    attempts, and the core recorded the identity it declared, unverified;
  * honesty: results of another definition are never used, a requirement edited after the claim does not change a verdict, a client cannot write into a task another one claimed, no attempt
    is recorded when nothing could be judged, the journal never moves the revision (the agent's draft stays valid through every attempt it records);
  * C3: the core opens no socket and starts no process for a task (source check)."""
import json
import re
import shutil
import sys
import tempfile
import time
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools" / "autodesign"))
from labclient import LabHost, LabError   # noqa: E402

root = Path(__file__).resolve().parents[1]
exe = sys.argv[1] if len(sys.argv) > 1 else "build/release/labctl"
work_root = Path(tempfile.mkdtemp(prefix="task-agent-", dir=root / "build"))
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


def wait_for(host, task, states, seconds=120):
    deadline = time.time() + seconds
    while time.time() < deadline:
        info = host.data("task.inspect", id=task)
        if info["state"] in states:
            return info
        time.sleep(0.05)
    raise AssertionError(f"task {task} did not reach {states}: {host.data('task.inspect', id=task)['state']}")


def attempts_of(host, task):
    items, offset = [], 0
    while True:
        page = host.data("task.attempts", id=task, offset=offset, limit=16)
        items += page["items"]
        if not page["next_offset"]:
            return items
        offset = page["next_offset"]


def signature(items):
    return [(a["baseline"], tuple(a["grid"]), a["admissible"], a["failed"]) for a in items]


try:
    with LabHost(exe, project, "task-api", compute="cpu", solve_timeout=600) as host:
        host.open_session("Tasks through the Engineering API v2")

        # ---- discovery: the tools, their permissions, their classification
        for name, permission, mutating in (("task.set", 2, True), ("task.list", 1, False), ("task.inspect", 1, False), ("task.attempts", 1, False), ("task.proposal", 1, False), ("task.point", 1, False),
                                           ("task.run", 10, False), ("task.cancel", 2, False), ("task.claim", 2, False), ("task.attempt.record", 2, False), ("task.propose", 2, False),
                                           ("task.finish", 2, False), ("task.accept", 2, False), ("task.reject", 2, False), ("task.clone", 2, True), ("task.delete", 2, True)):
            d = host.rpc("tools.describe", name=name)
            assert d["permissions"] == permission and d["mutating"] == mutating, (name, d)
        assert "INVALID_TASK_STATE" in host.rpc("tools.describe", name="task.set")["errors"]
        assert host.rpc("api.info")["document_version"] == 20

        parameters = {p["name"]: p["id"] for p in host.data("parameter.list", limit=64)["items"]}
        requirements = {r["name"]: r for r in host.data("requirement.list", limit=64)["items"]}
        buckling, mass = requirements["Buckling factor at least 2"], requirements["Mass at most 1 kg"]
        ladder = buckling["evidence"][0]
        assert ladder != "0" and mass["count"] == 0

        # ---- a task is a template in the project: edited in a draft, validated by the core
        host.call("draft.create")
        definition = dict(name="Thinnest strip", sense="minimize", objective="mass", engine="local", max_evaluations=64,
                          variables=[dict(parameters=[parameters["t"]], lo="1.5 mm", hi="4 mm", step="0.05 mm", safer="up")], requirements=[buckling["id"], mass["id"]])
        v = lambda **kw: [dict(parameters=[parameters["t"]], **{**dict(lo="1.5 mm", hi="4 mm", step="0.05 mm", safer="up"), **kw})]
        for override, code in ((dict(variables=v(hi="4.03 mm")), "INVALID_ARGUMENT"),                                        # not a whole number of steps
                               (dict(variables=v(safer=None)), "INVALID_ARGUMENT"),                                          # the safe direction is the person's to state
                               (dict(variables=v(step="0.05 s")), "INVALID_ARGUMENT"),                                       # a unit that does not fit
                               (dict(requirements=[requirements["Buckling factor at least 2, one solve"]["id"]]), "INVALID_ARGUMENT"),   # a single solve is never a verdict
                               (dict(requirements=["99999"]), "REFERENCE_MISSING"), (dict(sense="sideways"), "INVALID_ARGUMENT"), (dict(max_evaluations=300), "INVALID_ARGUMENT")):
            bad = {**definition, **override}
            if "variables" in override and override["variables"][0].get("safer", 1) is None:
                del bad["variables"][0]["safer"]
            refused(host, code, "task.set", **bad)
        made = host.call("task.set", **definition)
        diff = host.data("draft.diff")["changes"]                                          # a task created in a draft is a change the person reviews, like every other record
        assert [(c["operation"], c["record"]) for c in diff] == [("CREATE", "task")] and diff[0]["new"]["name"] == "Thinnest strip" and diff[0]["old"] is None, diff
        task = made["result_id"]
        shown = made["data"]["task"]
        assert shown["name"] == "Thinnest strip" and shown["variables"][0]["points"] == 51 and shown["variables"][0]["safer"] == "up" and shown["variables"][0]["kind"] == "length"
        assert abs(shown["variables"][0]["step"]["value"] - 5e-05) < 1e-15 and shown["budget"]["max_evaluations"] == 64
        external = host.call("task.set", **{**definition, "name": "Thinnest strip, external agent", "engine": "external"})["result_id"]
        clone = host.call("task.clone", id=task, name="Thinnest strip, second run")["result_id"]
        throw_away = host.call("task.clone", id=task)["result_id"]
        host.call("task.delete", id=throw_away)
        host.call("draft.commit")                      # the session is APPLIED: the calls below are not edits of it
        host.call("project.save")

        listing = host.data("task.list")
        assert listing["total"] == 3 and {t["state"] for t in listing["items"]} == {"DRAFT"}
        before = host.data("task.inspect", id=task)
        assert before["state"] == "DRAFT" and before["run"] is None and before["definition"]["engine"] == "local" and before["definition"]["requirements"][0]["name"] == buckling["name"]

        # ---- permissions and preconditions of the calls
        refused(host, "CONFLICT", "task.claim", id=task, client="x")                   # a local task cannot be claimed
        refused(host, "CONFLICT", "task.run", id=external)                              # an external one is not run by the engine
        refused(host, "NOT_FOUND", "task.inspect", id="424242")
        refused(host, "INVALID_TASK_STATE", "task.accept", id=task)                     # nothing to accept in a DRAFT
        refused(host, "INVALID_TASK_STATE", "task.cancel", id=task)
        host.token = host.rpc("session.create", goal="Read only", permissions=1, max_calls=64, max_experiments=1, timeout=600)["session"]   # no compute.backend.set: that needs RUN_SIMULATION
        assert host.data("task.list")["total"] == 3
        refused(host, "PERMISSION_DENIED", "task.run", id=task)
        refused(host, "PERMISSION_DENIED", "task.claim", id=external, client="x")

    # ================= the local engine =================
    with LabHost(exe, project, "task-api-run", compute="cpu", solve_timeout=600) as host:
        host.open_session("Run the local engine")
        revision = host.data("project.inspect")["revision"]
        started = host.data("task.run", id=task)
        assert started["engine"] == "local-deterministic-v1" and started["task"] == task
        refused(host, "CONFLICT", "task.run", id=clone)                                 # one local run per host
        host.call("draft.create")
        refused(host, "INVALID_TASK_STATE", "task.set", id=task, name="renamed while running")   # a started task cannot be edited
        refused(host, "INVALID_TASK_STATE", "task.delete", id=task)                     # nor deleted while it runs
        host.call("draft.discard")
        info = wait_for(host, task, {"PROPOSAL_READY"})
        run = info["run"]
        assert run["engine"] == "local" and run["client"] == "local-deterministic-v1" and run["client_declared"] is False and "no model" in run["identity_note"]
        assert run["evaluations"] == 8 and run["attempts"] == 9 and run["reason"] == "SEARCH_COMPLETE" and run["search_end"] == "BRACKETED" and run["monotone_violated"] is False
        assert run["stale"] is False and "Assumes the requirements do not get harder" in run["summary"] or "do not get harder" in run["assumption"]
        full = attempts_of(host, task)
        assert len(full) == 9 and full[0]["baseline"] and not full[0]["admissible"] and full[0]["results"][0]["verdict"] == "FAILS"
        # Phase 25A: time in the history. The core stamped the start, every attempt and the end; they never decrease along the run; the decision is not yet there
        t = run["times"]
        assert t["started"]["epoch_s"] > 1.7e9 and t["started"]["utc"].endswith("Z") and t["finished"]["epoch_s"] >= t["started"]["epoch_s"] and t["decided"] is None, t
        stamps = [t["started"]["epoch_s"]] + [a["at"]["epoch_s"] for a in full] + [t["finished"]["epoch_s"]]
        assert stamps == sorted(stamps) and all(a["at"]["utc"][:4].isdigit() for a in full), stamps
        for a in full:                                                                  # every attempt says why, with its verdict, confidence, scope and a margin
            assert a["reason"] and a["results"][0]["confidence"] in ("CONVERGED", "VERIFIED") and a["results"][0]["scope"]["not_verified"]
            if a["admissible"]:
                assert all(r["verdict"] == "MEETS" for r in a["results"])
        proposal = host.data("task.proposal", id=task)["proposal"]
        assert proposal["variant"]["exists"] and proposal["in_baseline"] is False and proposal["can_accept"] is True and proposal["stale"] is False
        assert abs(proposal["values"][0]["value"] - 0.00255) < 1e-12 and proposal["changes"][0]["expression"] == "2.55 mm" and proposal["changes"][0]["name"] == "t"
        assert proposal["evidence"]["admissible"] and proposal["evidence"]["results"][0]["margin"]["value"]["value"] > 1
        assert host.data("project.inspect")["revision"] != revision                    # the proposal variant is an ordinary edit
        # the proposal is a variant of the project: the baseline is untouched
        variants = host.data("variant.list")["items"]
        assert [v["name"] for v in variants] == ["Proposal: Thinnest strip"] and variants[0]["expression"][0] == "2.55 mm"
        assert host.data("parameter.inspect", id=parameters["t"])["items"][0]["expression"] == "2 mm"
        local_signature = signature(full)

        # accept: one undoable step; the former baseline stays as a variant; the task keeps saying ACCEPTED after the undo
        revision = host.data("project.inspect")["revision"]
        accepted = host.data("task.accept", id=task)
        assert accepted["state"] == "ACCEPTED" and accepted["proposal_variant_kept"] is False
        assert host.data("parameter.inspect", id=parameters["t"])["items"][0]["expression"] == "2.55 mm"
        assert sorted(v["name"] for v in host.data("variant.list")["items"])[0].startswith("Baseline r")
        info = host.data("task.inspect", id=task)
        assert info["state"] == "ACCEPTED" and info["run"]["proposal"]["in_baseline"] is True and info["run"]["stale"] is True      # the model moved on: its evidence is about the previous definition
        refused(host, "INVALID_TASK_STATE", "task.accept", id=task)
        refused(host, "INVALID_TASK_STATE", "task.reject", id=task)
        current = host.data("project.inspect")["revision"]
        host.call("project.undo", expected_revision=current)
        assert host.data("parameter.inspect", id=parameters["t"])["items"][0]["expression"] == "2 mm"
        info = host.data("task.inspect", id=task)
        assert info["state"] == "ACCEPTED" and info["run"]["proposal"]["in_baseline"] is False and info["run"]["stale"] is False   # edit it back: the run is valid again

        # a second run of the same definition (a copy): identical attempts; this one is rejected, and the variant stays
        host.data("task.run", id=clone)
        again = wait_for(host, clone, {"PROPOSAL_READY"})
        assert signature(attempts_of(host, clone)) == local_signature
        rejected = host.data("task.reject", id=clone)
        assert rejected["state"] == "REJECTED" and rejected["proposal_variant_kept"] is True
        assert len(host.data("variant.list")["items"]) == 2

        # persistence: the journal is saved with the project and read back
        host.call("project.save")
    with LabHost(exe, project, "task-api-reload", compute="cpu", solve_timeout=600) as host:
        host.open_session("Reload")
        listing = {t["id"]: t for t in host.data("task.list")["items"]}
        assert listing[task]["state"] == "ACCEPTED" and listing[clone]["state"] == "REJECTED" and listing[external]["state"] == "DRAFT"
        assert signature(attempts_of(host, task)) == local_signature
        info = host.data("task.inspect", id=task)
        assert info["run"]["summary"] and info["run"]["evaluations"] == 8

        # ---- a poll is not an action: 600 polls of one session never fill the 512-entry trail, and a cancelled session can still see how its task ended
        for _ in range(600):
            host.data("task.inspect", id=task)
        host.data("task.attempts", id=task, limit=2)
        host.call("session.cancel")
        assert host.data("task.inspect", id=task)["state"] == "ACCEPTED" and host.data("task.list")["total"] >= 3
        refused(host, "CANCELLED", "task.attempts", id=task)
        host.open_session("A new session for what follows")

        # ---- cancellation: the attempts of a cancelled run are a PREFIX of the attempts of the full run; the project stays consistent
        host.open_session("A copy to cancel")
        host.call("draft.create")
        cancel_me = host.call("task.clone", id=clone, name="Cancelled run")["result_id"]
        host.call("draft.commit")
        host.data("task.run", id=cancel_me)
        deadline = time.time() + 300                       # a sanitized build is ten times slower: wait for the event, not for a count of polls
        while time.time() < deadline and host.data("task.inspect", id=cancel_me)["run"]["attempts"] < 1:
            time.sleep(0.002)
        host.data("task.cancel", id=cancel_me)
        cancelled = wait_for(host, cancel_me, {"CANCELLED", "PROPOSAL_READY"})
        assert cancelled["state"] == "CANCELLED", "the run ended before it could be cancelled"
        part = attempts_of(host, cancel_me)
        assert 1 <= len(part) < len(local_signature) and cancelled["run"]["reason"] == "CANCELLED_BY_USER" and cancelled["run"]["proposal"] is None and signature(part) == local_signature[:len(part)]
        assert len(host.data("variant.list")["items"]) == 2                                # no variant for a cancelled run (the two of the runs above)
        refused(host, "INVALID_TASK_STATE", "task.cancel", id=cancel_me)
        host.call("project.save")

        # ---- a run outlives its template: listed with template_present false, decided on if need be, and purged (the only way the journal gives room back)
        host.open_session("Delete a finished task")
        host.call("draft.create")
        host.call("task.delete", id=cancel_me)
        host.call("draft.commit")
        listing = {t["id"]: t for t in host.data("task.list")["items"]}
        assert listing[cancel_me]["template_present"] is False and listing[cancel_me]["state"] == "CANCELLED" and listing[task]["template_present"] is True
        assert host.data("task.inspect", id=cancel_me)["template_present"] is False
        assert len(attempts_of(host, cancel_me)) >= 1
        refused(host, "CONFLICT", "task.purge", id=task)                                # its template still exists: it keeps its history
        host.data("task.purge", id=cancel_me)
        assert cancel_me not in {t["id"] for t in host.data("task.list")["items"]}
        refused(host, "NOT_FOUND", "task.purge", id=cancel_me)
        host.call("project.save")
        host.open_session("A session for the interruption")

        # ---- a run saved while it is running is closed at load: INTERRUPTED, the attempts kept
        host.open_session("A copy to interrupt")
        host.call("draft.create")
        interrupted = host.call("task.clone", id=clone, name="Interrupted run")["result_id"]
        host.call("draft.commit")
        host.data("task.run", id=interrupted)
        deadline = time.time() + 300
        while time.time() < deadline and host.data("task.inspect", id=interrupted)["run"]["attempts"] < 2:
            time.sleep(0.002)
        mid = host.data("task.inspect", id=interrupted)
        assert mid["state"] == "RUNNING", "the run ended before the project could be saved"
        host.call("project.save")
        kept = mid["run"]["attempts"]
        host.kill()
    with LabHost(exe, project, "task-api-interrupted", compute="cpu", solve_timeout=600) as host:
        host.open_session("Reload after an interruption")
        info = host.data("task.inspect", id=interrupted)
        assert info["state"] == "CANCELLED" and info["run"]["reason"] == "INTERRUPTED" and info["run"]["attempts"] >= kept and info["run"]["proposal"] is None, info["run"]["reason"]
        assert "interrupted" in info["run"]["note"]

    # ================= the bridge: a scripted agent, no model, only the API =================
    name = "scripted-bisection-agent"
    with LabHost(exe, project, "task-api-agent", compute="cpu", solve_timeout=600) as host:
        host.open_session("Scripted agent")
        out = host.call("task.claim", id=external, client=name, version="1.0")
        claim = out["data"]
        assert claim["client"] == f"{name} 1.0" and claim["variables"][0]["points"] == 51 and "does not authenticate" in claim["identity_note"]
        identity = claim["client"]
        refused(host, "INVALID_TASK_STATE", "task.claim", id=external, client="somebody else")       # a second claim: the task is RUNNING
        refused(host, "CONFLICT", "task.attempt.record", id=external, client="somebody else", index=[3])   # a client that is not the one that claimed it
        refused(host, "INVALID_TASK_STATE", "task.run", id=external)
        variable = host.data("task.inspect", id=external)["definition"]["variables"][0]
        points, t_id = variable["points"], variable["parameters"][0]["id"]
        assert variable["safer"] == "up" and points == 51

        sessions = {"count": 0, "used": 0}

        def fresh_session():
            host.open_session(f"{name}: points of task {external}")
            host.call("draft.create")
            sessions["count"] += 1
            sessions["used"] = 0

        fresh_session()
        cache, order = {}, []

        def evaluate(k, baseline=False):
            """Solve the point in the agent's own draft and let the core judge it."""
            if k in cache and not baseline:
                return cache[k]
            if sessions["used"] >= 2:                       # a session admits eight experiments: two ladders of four levels
                fresh_session()
            point = host.data("task.point", id=external, index=[k])
            for override in point["overrides"]:
                host.call("parameter.set", id=override["parameter"], expression=override["expression"])
            host.data("verification.study.run", id=ladder, compute="cpu")
            sessions["used"] += 1
            recorded = host.data("task.attempt.record", id=external, client=identity, index=[k])
            inspect = host.data("session.inspect")                      # the journal never moves the revision: the draft of the agent stays valid through every attempt it records
            assert inspect["base_revision"] == inspect["live_revision"], inspect
            cache[k] = recorded["attempt"]["admissible"]
            order.append((k, cache[k]))
            return cache[k]

        # the baseline: the design as it stands, solved in an unmodified draft; the core records it as the first attempt, not as an evaluation of the search
        baseline = host.data("verification.study.run", id=ladder, compute="cpu")
        sessions["used"] += 1
        recorded = host.data("task.attempt.record", id=external, client=identity, baseline=True)
        assert recorded["attempt"]["baseline"] is True and recorded["attempt"]["admissible"] is False and recorded["attempt"]["index"] == 0

        # the policy of the core, written again in plain Python: the best end of the range first, the safe end, then bisection
        assert evaluate(0) is False                           # P: the thinnest
        assert evaluate(points - 1) is True                   # S: the thickest, the safe end
        bad, good = 0, points - 1
        while good - bad > 1:
            mid = bad + (good - bad) // 2
            if evaluate(mid):
                good = mid
            else:
                bad = mid
        # refused: nothing could be judged for a point that was never solved; the same point twice
        refused(host, "CONFLICT", "task.attempt.record", id=external, client=identity, index=[5])
        refused(host, "CONFLICT", "task.attempt.record", id=external, client=identity, index=[good])
        refused(host, "INVALID_ARGUMENT", "task.attempt.record", id=external, client=identity, index=[999])

        # propose: the agent's own proposal, saved as a variant with draft.save_as_variant (the draft holds the best point) and committed
        point = host.data("task.point", id=external, index=[good])
        fresh_session()
        for override in point["overrides"]:
            host.call("parameter.set", id=override["parameter"], expression=override["expression"])
        saved = host.call("draft.save_as_variant", name="Scripted agent proposal", note="the thinnest strip that meets the requirements")["data"]
        host.call("draft.commit")                              # the draft adds a variant; the baseline is not touched: the session is APPLIED, the task tools still work
        refused(host, "NOT_FOUND", "task.propose", id=external, client=identity, variant="1")           # no such variant
        refused(host, "CONFLICT", "task.propose", id=external, client=identity, attempt=0)              # attempt 0 failed: only an admissible attempt backs a proposal
        refused(host, "CONFLICT", "task.propose", id=external, client="somebody else", attempt=0)
        proposed = host.data("task.propose", id=external, client=identity, variant=saved["variant"])
        assert proposed["state"] == "PROPOSAL_READY" and proposed["proposal"]["variant"]["id"] == saved["variant"]
        assert f"Proposed by the client {identity}" in proposed["summary"] and "computed every verdict itself" in proposed["summary"]
        info = host.data("task.inspect", id=external)
        run = info["run"]
        assert run["engine"] == "external" and run["client"] == identity and run["client_declared"] is True and "not verified" in run["identity_note"] and run["session_provider"] == "external"
        agent_signature = [(True, (10,), False, False)] + [(False, (k,), adm, False) for k, adm in order]
        got = attempts_of(host, external)
        assert [(a["baseline"], tuple(a["grid"]), a["admissible"], a["failed"]) for a in got] == agent_signature
        # the same point, the same decisions as the local engine, attempt for attempt, the baseline included
        assert agent_signature == local_signature, (agent_signature, local_signature)
        assert run["proposal"]["values"][0]["value"] == proposal["values"][0]["value"]
        assert sessions["count"] >= 5 and len(got) == 9
        # accepted like any proposal
        host.data("task.accept", id=external)
        assert host.data("task.inspect", id=external)["state"] == "ACCEPTED"
finally:
    shutil.rmtree(work_root, ignore_errors=True)

# ---- C3: the core opens no socket and starts no process on behalf of a task
for path in ["src/numerics/task_engine.c", "src/numerics/task_context.c", "src/numerics/task_journal.c", "src/numerics/task_model.c", "src/numerics/task_persistence.c", "src/numerics/task_proposal.c",
             "src/numerics/task_search.c", "src/numerics/task_state.c", "src/numerics/task_summary.c", "src/agent/task.c"]:
    text = (root / path).read_text()
    for forbidden in ("sys/socket.h", "netdb.h", "curl", "popen(", "system(", "fork(", "execv", "execl", "posix_spawn", "getaddrinfo", "connect("):
        assert forbidden not in text, (path, forbidden)

print("PASS tasks through the Engineering API v2: local engine (run, progress, proposal, accept and undo, reject, cancel prefix, persistence, interruption) and a scripted external agent that lands on the same point")
