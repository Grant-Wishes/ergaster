#!/usr/bin/env python3
"""Launch from the repository with graphics caches confined to .local."""
import os
from pathlib import Path
import sys
root = Path(__file__).resolve().parents[1]
os.chdir(root)
for name in [".local/cache/mesa", ".local/runtime", "tmp"]:
    (root / name).mkdir(parents=True, exist_ok=True)
os.environ.update(LAB_STATE_DIR=str(root / ".local"), LAB_RESOURCE_DIR=str(root), XDG_CACHE_HOME=str(root / ".local/cache"),
                  MESA_SHADER_CACHE_DIR=str(root / ".local/cache/mesa"),
                  XDG_RUNTIME_DIR=str(root / ".local/runtime"), TMPDIR=str(root / "tmp"))
os.environ.setdefault("LAB_AGENT_SOCKET", ".local/agent/laboratory.sock")
os.execv(str(root / "build/release/lab"), ["lab", *sys.argv[1:]])
