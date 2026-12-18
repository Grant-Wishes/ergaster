#!/usr/bin/env python3
"""Run the real application with a UI script (src/app/ui_driver.c) and capture ONLY the Ergaster window at every `shot` of the script, plus <name>.ui.json (controls, texts, audit).

    python3 tools/ui_shots.py SCRIPT OUTDIR [--project examples/foo.lab] [--size 1280x800] [--binary build/release/lab] [--timeout 240]

The window is found by the process id of the application that was started (tools/mac_window_id.swift): nothing else is ever captured. Needs a logged-in graphical session and the Screen Recording
permission of the terminal that runs it. The project is copied into a scratch state directory first, so the example is never modified.
"""
import argparse, os, shutil, signal, subprocess, sys, time
from pathlib import Path
sys.path.insert(0, str(__import__('pathlib').Path(__file__).resolve().parent))
from keep_awake import keep_awake
keep_awake()   # a window that is being photographed must not lose its display (tools/keep_awake.py)
ap = argparse.ArgumentParser()
ap.add_argument("script"); ap.add_argument("out")
ap.add_argument("--project"); ap.add_argument("--size", default="1280x800"); ap.add_argument("--binary", default="build/release/lab")
ap.add_argument("--timeout", type=int, default=240); ap.add_argument("--ws", default=None)
a = ap.parse_args()
root = Path(__file__).resolve().parents[1]
out = Path(a.out).resolve(); out.mkdir(parents=True, exist_ok=True)
for old in list(out.glob("hold-*")) + list(out.glob("go-*")):
    old.unlink()
helper = out / "windowid"
source = root / "tools/mac_window_id.swift"
if not helper.exists() or helper.stat().st_mtime_ns < source.stat().st_mtime_ns:
    subprocess.run(["swiftc", "-O", str(source), "-o", str(helper)], check=True)
run = root / "tmp" / f"ui_shots-{os.getpid()}"
shutil.rmtree(run, ignore_errors=True); (run / "state").mkdir(parents=True)
env = dict(os.environ, LAB_ACCEPTANCE_HOLD_DIR=str(out), LAB_UX_SCRIPT=str(Path(a.script).resolve()), LAB_UX_SIZE=a.size,
           LAB_STATE_DIR=str(run / "state"), LAB_RESOURCE_DIR=str(root), TMPDIR=str(run), LAB_AGENT_SOCKET="lab.sock", LAB_WINDOW_DISPLAY=os.environ.get("LAB_WINDOW_DISPLAY", "secondary"))
if a.ws is not None: env["LAB_PROFILE_WORKSPACE"] = a.ws
cmd = [str((root / a.binary).resolve())]
if a.project:
    src = Path(a.project); src = src if src.is_absolute() else root / src
    dst = run / src.name
    if src.is_dir(): shutil.copytree(src, dst, ignore=shutil.ignore_patterns("*.writer.lock"))
    else: shutil.copy(src, dst)
    cmd.append(str(dst))
log = open(out / "app.log", "w")
p = subprocess.Popen(cmd, cwd=run / "state", env=env, stdout=log, stderr=subprocess.STDOUT)
seen, captured, failed = set(), [], []
start = time.time()
while p.poll() is None and time.time() - start < a.timeout:
    for m in sorted(out.glob("hold-*")):
        if m.name in seen: continue
        seen.add(m.name); name = m.name[5:]
        time.sleep(0.35)
        wid = subprocess.run([str(helper), "Ergaster", str(p.pid)], capture_output=True, text=True).stdout.strip()
        shot = out / f"{name}.png"
        if wid.isdigit() and int(wid) > 0:
            subprocess.run(["screencapture", "-x", "-o", f"-l{wid}", str(shot)])
        (captured if shot.exists() and shot.stat().st_size > 2000 else failed).append(name)
        (out / f"go-{name}").write_text("go\n")
    time.sleep(0.05)
if p.poll() is None:
    p.send_signal(signal.SIGTERM); time.sleep(1)
    if p.poll() is None: p.kill()
for pat in ("hold-*", "go-*"):
    for f in out.glob(pat): f.unlink()
shutil.rmtree(run, ignore_errors=True)
print(f"captured {len(captured)}: {', '.join(captured)}; failed {len(failed)}: {', '.join(failed)}; exit {p.returncode}")
sys.exit(0 if not failed and p.returncode in (0, None) else 1)
