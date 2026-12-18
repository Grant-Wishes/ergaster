#!/usr/bin/env python3
"""Phase 25B: transient structural dynamics through the Engineering API v2.

    python3 tests/test_structural_dynamics_agent.py [build/release/labctl]

Turns the static study of the bracket example into a transient one (structural.study.set type 4 and a structural.dynamic
record), solves it, and checks the dynamic summary, the paged history, its energy balance and the record refusals."""
import shutil
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "tools/autodesign"))
from labclient import LabHost, LabError  # noqa: E402

exe = sys.argv[1] if len(sys.argv) > 1 else str(ROOT / "build/release/labctl")
work = ROOT / "tmp/structural-dynamics-agent"
shutil.rmtree(work, ignore_errors=True)
work.mkdir(parents=True)
script = (ROOT / "examples/structural-bracket.labscript").read_text().replace('"build/structural-bracket.lab"', f'"{work}/bracket.lab"')
(work / "bracket.labscript").write_text(script)
subprocess.run([exe, "--script", str(work / "bracket.labscript")], check=True, capture_output=True)
checks = 0


def check(condition, what):
    global checks
    checks += 1
    if not condition:
        raise SystemExit(f"FAIL {what}")


with LabHost(exe, work / "bracket.lab", "structural-dynamics", compute="cpu", solve_timeout=600) as host:
    host.open_session("Run a transient study of the bracket", permissions=31)
    study = host.data("structural.study.list", limit=8)["items"][0]
    host.call("draft.create")
    try:
        host.call("structural.dynamic.set", study=study["id"], version=1, steps=10, function=0, dt=1e-5)
        check(False, "a dynamic record needs a type-4 study")
    except LabError as error:
        check(error.code in ("INVALID", "FEM_INVALID_DYNAMIC") or "type-4" in str(error), f"refused on a static study ({error.code})")
    host.call("structural.study.set", id=study["id"], type=4)
    host.call("structural.dynamic.set", study=study["id"], version=1, steps=60, function=1, dt=2e-6, duration=2e-5)
    records = host.data("structural.dynamic.list", limit=8)["items"]
    check(len(records) == 1 and records[0]["steps"] == 60 and records[0]["function"] == 1, "the record is listed")
    solved = host.solve(study["id"], compute="cpu")
    result_id = solved.get("result_id") or solved.get("id")
    summary = host.data("structural.result.summary", id=result_id)
    summary = summary.get("data", summary)
    dyn = summary.get("dynamic")
    check(dyn and dyn["steps"] == 60 and dyn["method"] == "Newmark average acceleration", "the summary carries the transient block")
    check(dyn["energy_residual"] < 1e-6 and dyn["peak_displacement_m"] > 0, f"energy balance {dyn['energy_residual']:.2e}")
    page = host.data("structural.result.dynamic", id=result_id, offset=0, limit=64)
    items = page["items"]
    check(page["steps"] == 61 and len(items) == 61 and items[0]["time_s"] == 0 and abs(items[-1]["time_s"] - 60 * 2e-6) < 1e-15, "the history pages every step")
    check(items[0]["load_factor"] == 0 and abs(items[10]["load_factor"] - 1) < 1e-12 and items[20]["load_factor"] == 1 and abs(items[5]["load_factor"] - .5) < 1e-12, "the ramp reaches 1 at its duration")
    worst = max(abs(i["work_J"] - i["kinetic_J"] - i["strain_J"] - i["dissipated_J"]) for i in items)
    scale = max(max(i["work_J"], i["kinetic_J"] + i["strain_J"]) for i in items)
    check(worst <= 1e-6 * scale, "work = kinetic + strain + dissipated at every step")
    try:
        host.call("structural.result.dynamic", id=result_id, offset=1000, limit=8)
        check(False, "offset beyond the history refused")
    except LabError as error:
        check("beyond" in str(error), f"offset beyond the history refused ({error.code})")
    host.call("draft.discard")
print(f"transient dynamics through API v2: {checks} checks PASS")
