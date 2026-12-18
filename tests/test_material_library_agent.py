#!/usr/bin/env python3
"""Phase 25B: material.library.list / .describe / .apply through the Engineering API v2.

    python3 tests/test_material_library_agent.py [build/release/labctl]

Lists the library (all, and by class), describes an entry, applies a steel and a fluid in a draft, checks the created
records through the record tools, commits, and checks the refusals (unknown key, apply without a draft)."""
import shutil
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "tools/autodesign"))
from labclient import LabHost, LabError  # noqa: E402

exe = sys.argv[1] if len(sys.argv) > 1 else str(ROOT / "build/release/labctl")
work = ROOT / "tmp/material-library-agent"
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


with LabHost(exe, work / "bracket.lab", "material-library", compute="cpu") as host:
    host.open_session("Check the built-in material library", permissions=31)
    listed = host.data("material.library.list", limit=64)
    keys = [item["key"] for item in listed["items"]]
    check(listed["total"] == len(keys) >= 20 and len(set(keys)) == len(keys), "the list pages every entry once")
    check({"S355JR", "EN-AW-6061-T6", "water-20C"} <= set(keys), "the main entries are listed")
    fluids = host.data("material.library.list", **{"class": "fluid"})
    check(fluids["items"] and all(item["class"] == "fluid" for item in fluids["items"]), "the class filter")
    page = host.data("material.library.list", offset=2, limit=3)
    check([item["key"] for item in page["items"]] == keys[2:5] and page["next_offset"] == 5, "pagination")
    steel = host.data("material.library.describe", key="S355JR")
    check(steel["yield_Pa"] == 355e6 and steel["basis"] == "minimum" and steel["standard"] == "EN 10025-2", "describe: values, basis, standard")
    check(len(steel["temperature_factors"]) >= 10 and steel["temperature_factors"][0] == {"celsius": 20, "young": 1, "yield": 1}, "describe: EN 1993-1-2 factors")
    try:
        host.call("material.library.describe", key="unobtainium")
        check(False, "unknown key refused")
    except LabError as error:
        check(error.code == "NOT_FOUND", f"unknown key is NOT_FOUND ({error.code})")
    try:
        host.call("material.library.apply", key="S355JR")
        check(False, "apply without a draft refused")
    except LabError as error:
        check("draft" in str(error), f"apply needs a draft ({error})")
    before = host.data("structural.material.list", limit=64)["total"]
    host.call("draft.create")
    made = host.data("material.library.apply", key="S355JR")
    check(made["material"] != "0" and made["structural_material"] != "0" and made["plastic"] != "0" and made["thermal_material"] != "0", "apply creates the records")
    check(made["temperature_points"] == 2 * len(steel["temperature_factors"]), "apply creates the E and yield tables")
    record = host.data("structural.material.inspect", id=made["structural_material"])
    record = record["items"][0]
    check(record["young"] == 210e9 and record["provenance"] == "Library 1 S355JR: EN 10025-2, minimum values", "the structural record carries the value and its source")
    water = host.data("material.library.apply", key="water-20C")
    check(water["fluid_medium"] != "0" and water["material"] == "0", "a fluid creates a medium")
    host.call("draft.commit")
    after = host.data("structural.material.list", limit=64)["total"]
    check(after == before + 1, "the committed project has the new material")
print(f"material library through API v2: {checks} checks PASS")
