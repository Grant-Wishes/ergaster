#!/usr/bin/env python3
"""Real Cocoa/Metal frame acceptance, intentionally no Xvfb or synthetic SDK."""
from pathlib import Path
import os,platform,subprocess,sys
if platform.system()!='Darwin' or platform.machine()!='arm64':sys.exit('Native Mac harness requires Darwin/arm64; not run.')
from keep_awake import keep_awake
keep_awake()
root=Path(__file__).resolve().parents[1];os.chdir(root)
for p in ('.local','tmp','build'):(root/p).mkdir(exist_ok=True)
env=os.environ.copy();env.update(LAB_STATE_DIR=str(root/'.local'),LAB_RESOURCE_DIR=str(root),TMPDIR=str(root/'tmp'))
# Short relative socket name also exercises Darwin's smaller sun_path capacity.
env.setdefault('LAB_WINDOW_DISPLAY','secondary');env['LAB_AGENT_SOCKET']='.local/agent/mac-validation.sock'
# the end-to-end scenario of the Study chapter runs solves in the background (minutes); the other families take seconds
limit=1800 if '--study-acceptance' in sys.argv else 240
result=subprocess.run(sys.argv[1:] or ['build/release/lab','--acceptance'],env=env,timeout=limit)
sys.exit(result.returncode)
