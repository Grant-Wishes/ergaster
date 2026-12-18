"""Public protocol, Phase 24D-E: the limits of a host are configurable and the memory held by results is accounted.

Why 8 sessions and 8 experiments existed, and what replaced them, is in src/agent/resources.c and docs/AGENT_SESSIONS.md ("Limits and resources"). What is checked on the strip of tests/fixtures/task:
  * the defaults are the documented ones and host.resources reports them (sessions, experiments per session, memory budget a quarter of the available memory);
  * a host started with larger limits admits more sessions and more experiments per session, up to the capacity of 64, and refuses beyond; a host with the defaults still stops at 8 sessions;
  * the memory the results of the sessions occupy is counted per session and per host (session.inspect, host.resources); an experiment that would start above the budget is refused with RESOURCE_BUDGET,
    which says what to do; result.unload frees the stored results that are on disk and keeps them in the project;
  * the Python client reads its limits from the host it started."""
import shutil
import sys
import tempfile
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools" / "autodesign"))
from labclient import LabHost, LabError   # noqa: E402

root = Path(__file__).resolve().parents[1]
exe = sys.argv[1] if len(sys.argv) > 1 else "build/release/labctl"
work_root = Path(tempfile.mkdtemp(prefix="resources-agent-", dir=root / "build"))


def project_copy(name):
    p = work_root / name
    p.mkdir()
    shutil.copy(root / "tests/fixtures/task/strip.lab/manifest", p / "manifest")
    return p


def refused(host, code, tool, **arguments):
    try:
        host.call(tool, **arguments)
    except LabError as e:
        assert e.code == code, (tool, code, e.code, e.message)
        return e
    raise AssertionError(f"{tool} should have been refused with {code}")


# ---- the defaults
with LabHost(exe, project_copy("defaults.lab"), "resources-defaults", compute="cpu") as host:
    assert host.max_sessions == 8 and host.max_experiments == 8
    host.open_session("Defaults")
    r = host.data("host.resources")
    assert r["sessions"] == {"used": 1, "max": 8, "capacity": 64, "default": 8}
    assert r["experiments_per_session"]["max"] == 8 and r["experiments_per_session"]["capacity"] == 64
    assert r["memory"]["budget_bytes"] > 0 and r["memory"]["available_bytes"] > 0 and abs(r["memory"]["budget_bytes"] / r["memory"]["available_bytes"] - 0.25) < 0.2
    assert r["memory"]["retained_bytes"] == 0 and r["disk"]["limit"] == 512 and "Defaults" in r["policy"]
    status = host.data("session.inspect")
    assert status["max_experiments"] == 8 and status["retained_bytes"] == 0
    # the sessions of the defaults: eight, and then the host says what to do
    for _ in range(7):
        host.open_session("Another")
    e = refused(host, "CONFLICT", "session.inspect") if False else None
    try:
        host.rpc("session.create", goal="one too many", permissions=63, max_calls=16, max_experiments=8, timeout=60)
    except LabError as error:
        assert "session limit reached" in error.message and "--max-sessions" in error.message
    else:
        raise AssertionError("the ninth session should be refused")

# ---- larger limits
with LabHost(exe, project_copy("larger.lab"), "resources-larger", compute="cpu", max_sessions=20, max_experiments=40) as host:
    assert host.max_sessions == 20 and host.max_experiments == 40
    host.open_session("Larger")
    assert host.data("session.inspect")["max_experiments"] == 40
    r = host.data("host.resources")
    assert r["sessions"]["max"] == 20 and r["experiments_per_session"]["max"] == 40
    for _ in range(11):
        host.open_session("More")
    assert host.data("host.resources")["sessions"]["used"] == 12
    try:
        host.rpc("session.create", goal="too many experiments", permissions=63, max_calls=16, max_experiments=41, timeout=60)
    except LabError as error:
        assert error.code == "INVALID_ARGUMENT" or "invalid" in error.message.lower()
    else:
        raise AssertionError("41 experiments exceed the limit of this host")

# ---- the capacity is the capacity: the host refuses to start with 65 sessions
import subprocess
refusal = subprocess.run([exe, "serve", "--load", str(project_copy("too-large.lab")), "--stdio", "--max-sessions", "65"], stdin=subprocess.DEVNULL, capture_output=True, timeout=30)
assert refusal.returncode != 0, "65 sessions exceed the capacity of 64"

# ---- the memory budget
budget_mb = 0.02     # 20 KB: one ladder of the strip is already above it
with LabHost(exe, project_copy("budget.lab"), "resources-budget", compute="cpu", results_memory_mb=budget_mb) as host:
    host.open_session("Memory")
    ladder = next(i for i in host.data("verification.study.list", limit=16)["items"] if i["name"].startswith("Strip ladder"))["id"]
    assert abs(host.data("host.resources")["memory"]["budget_bytes"] - budget_mb * 1048576.0) <= 1
    host.data("verification.study.run", id=ladder, compute="cpu")
    held = host.data("host.resources")
    assert held["memory"]["retained_bytes"] > held["memory"]["budget_bytes"] and held["memory"]["sessions"][0]["retained_bytes"] > 0
    assert host.data("session.inspect")["retained_bytes"] == held["memory"]["sessions"][0]["retained_bytes"]
    error = refused(host, "RESOURCE_BUDGET", "verification.study.run", id=ladder, compute="cpu")
    assert "host.resources" in error.message and "--results-memory-mb" in error.message
    # the stored results of the project are part of the count, and the ones on disk can be given back
    host.data("result.keep", kind="verification", id="1")
    host.data("project.save")
    before = host.data("host.resources")["memory"]["project_results_in_memory_bytes"]
    assert before > 0
    freed = host.data("result.unload")
    assert freed["freed_bytes"] > 0 and host.data("host.resources")["memory"]["project_results_in_memory_bytes"] == 0
    # the result is still in the project and is loaded again when it is needed
    assert host.data("result.list")["total"] == 1
    items = host.data("requirement.evaluate", limit=32)["items"]
    assert next(i for i in items if i["name"] == "Buckling factor at least 2")["verdict"] != "NOT_EVALUATED"

shutil.rmtree(work_root, ignore_errors=True)
print("PASS limits and resources of the Engineering API v2: documented defaults, configurable sessions and experiments up to the capacity, memory of the results accounted per session and host, RESOURCE_BUDGET with its remedy, result.unload")
