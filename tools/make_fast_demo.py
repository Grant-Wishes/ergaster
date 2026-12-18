#!/usr/bin/env python3
"""A copy of the arc-length demo whose buckling ladders are coarser, for the end-to-end scenario of the native acceptance and for screenshots (Phase UI-2).

    python3 tools/make_fast_demo.py [--out build/ui2-demo.lab] [--initial 0.009] [--levels 3]

The demo (examples/nonlinear-arc-length-demo.lab) judges the lateral buckling case with the real ladder of the Box: 10, 5, 2.5 and 1.25 mm shells, about seven minutes on the Mac for each definition. The copy
keeps everything else (parts, studies, loads, requirements, the variant) and changes only the refinement of the three buckling studies: three levels from `--initial`, so that the baseline fails and the
1.6 mm variant meets in about a minute. It is the same physics on a coarser ladder: the verdicts are the core's, whatever the ladder; the numbers differ from the real ones in the third digit.
"""
import argparse
import shutil
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "tools" / "autodesign"))
from labclient import LabHost  # noqa: E402

ap = argparse.ArgumentParser()
ap.add_argument("--out", default=str(ROOT / "build/ui2-demo.lab"))
ap.add_argument("--initial", type=float, default=0.009)
ap.add_argument("--levels", type=int, default=3)
ap.add_argument("--exe", default=str(ROOT / "build/release/labctl"))
a = ap.parse_args()
out = Path(a.out)
shutil.rmtree(out, ignore_errors=True)
Path(str(out) + ".writer.lock").unlink(missing_ok=True)
shutil.copytree(ROOT / "examples/nonlinear-arc-length-demo.lab", out, ignore=shutil.ignore_patterns("*.writer.lock"))
with LabHost(a.exe, out, "make-fast-demo", compute="cpu") as host:
    host.open_session("Coarser ladders for the end-to-end scenario")
    host.call("draft.create")
    for item in host.data("verification.study.list", limit=64)["items"]:
        if item["metric"] != 6:
            continue
        record = {k: v for k, v in item.items() if k not in ("id",)}
        record.update(levels=a.levels, initial=a.initial)
        host.call("verification.study.set", id=item["id"], **record)
    host.call("draft.commit")
    host.call("project.save")
print(f"wrote {out}: buckling ladders of {a.levels} levels from {a.initial * 1000:g} mm")
