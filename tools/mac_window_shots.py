#!/usr/bin/env python3
"""Screenshots of the Ergaster WINDOW (never the whole screen) at the points where the native acceptance holds, for the manual appearance gates.

    python3 tools/mac_window_shots.py OUTDIR -- build/release/lab --study-acceptance

The acceptance harness (tools/run_native_macos.py) is run with LAB_ACCEPTANCE_HOLD_DIR set; at every `lab_acceptance_hold(app, name)` the application writes
OUTDIR/hold-<name> and waits for OUTDIR/go-<name>. This tool captures the application window with `screencapture -l <window id>` (the window id comes from
tools/mac_window_id.swift, compiled once into OUTDIR), saves OUTDIR/<name>.png and releases the application. Needs a logged-in graphical session and the
Screen Recording permission of the terminal that runs it. Exit code: that of the acceptance run (1 when no window could be captured).
"""
import os
import subprocess
import sys
import time
from pathlib import Path
sys.path.insert(0, str(__import__('pathlib').Path(__file__).resolve().parent))
from keep_awake import keep_awake
keep_awake()   # a window that is being photographed must not lose its display (tools/keep_awake.py)

root = Path(__file__).resolve().parents[1]
if len(sys.argv) < 4 or sys.argv[2] != "--":
    sys.exit(__doc__)
out = Path(sys.argv[1]).resolve()
command = sys.argv[3:]
out.mkdir(parents=True, exist_ok=True)
for old in out.glob("hold-*"):
    old.unlink()
for old in out.glob("go-*"):
    old.unlink()
helper = out / "windowid"
source = root / "tools/mac_window_id.swift"
if not helper.exists() or helper.stat().st_mtime_ns < source.stat().st_mtime_ns:
    subprocess.run(["swiftc", "-O", str(source), "-o", str(helper)], check=True)
env = dict(os.environ, LAB_ACCEPTANCE_HOLD_DIR=str(out))
process = subprocess.Popen([sys.executable, str(root / "tools/run_native_macos.py")] + command, cwd=root, env=env)
captured, failed, seen = [], 0, set()
while process.poll() is None or any(p.name not in seen for p in out.glob("hold-*")):
    for marker in sorted(out.glob("hold-*")):
        if marker.name in seen:
            continue
        seen.add(marker.name)
        name = marker.name[len("hold-"):]
        time.sleep(0.4)                       # the presented frame is already the one after the last state change; let the compositor settle
        window = subprocess.run([str(helper), "Ergaster"], capture_output=True, text=True).stdout.strip()
        if window.isdigit():
            shot = out / f"{name}.png"
            subprocess.run(["screencapture", "-x", "-o", f"-l{window}", str(shot)], check=False)
            if shot.exists() and shot.stat().st_size > 2000:
                captured.append(name)
            else:
                failed += 1
        else:
            failed += 1
        (out / f"go-{name}").write_text("go\n")
    time.sleep(0.1)
code = process.wait()
print(f"captured {len(captured)}: {', '.join(captured)}; failed {failed}")
sys.exit(code if not failed else (code or 1))
