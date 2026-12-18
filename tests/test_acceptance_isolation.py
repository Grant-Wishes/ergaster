#!/usr/bin/env python3
"""A scripted session must not see the real world (Phase UI-2, 0.2). The thermal acceptance used to fail now and then at "unit-aware edit through Command Core": a real BLUR (focus taken away from
the window) dropped the focused field between the step that focused it and the step that typed into it. This test is the reproduction: it takes the focus away from the application over and over
(`open -a Finder`, a few times a second) while the acceptance runs, and the acceptance must pass every time. Before the correction two of six runs failed.
Opt-in (it flashes Finder on the display for about ten seconds): `make test-acceptance-isolation`. macOS only."""
import os
import subprocess
import sys
import time
from pathlib import Path

root = Path(__file__).resolve().parents[1]
if sys.platform != 'darwin' or not (root / 'build/release/lab').exists():
    print('SKIP acceptance isolation: needs macOS and build/release/lab')
    sys.exit(0)
runs = int(sys.argv[1]) if len(sys.argv) > 1 else 8
thief = subprocess.Popen(['sh', '-c', 'while true; do open -a Finder; sleep 0.2; done'])
failed = []
try:
    time.sleep(0.5)
    for i in range(runs):
        done = subprocess.run([sys.executable, 'tools/run_native_macos.py', 'build/release/lab', '--thermal-acceptance'], cwd=root, capture_output=True, text=True, timeout=240)
        if done.returncode:
            failed.append((i, [l for l in (done.stdout + done.stderr).splitlines() if l.startswith('FAIL')][:2]))
finally:
    thief.terminate()
    thief.wait()
for i, lines in failed:
    print('FAIL acceptance isolation: run', i, lines)
print('%s acceptance isolation: %d runs with the focus taken away, %d failed' % ('FAIL' if failed else 'PASS', runs, len(failed)))
sys.exit(1 if failed else 0)
