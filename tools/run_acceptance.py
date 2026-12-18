#!/usr/bin/env python3
"""Run native GPU acceptance without a desktop or files outside the repository."""
import os
from pathlib import Path
import secrets
import socket
import subprocess
import sys
import struct
import time

from keep_awake import keep_awake
keep_awake()
root = Path(__file__).resolve().parents[1]
os.chdir(root)
for directory in ["tmp", ".x", ".local/cache", ".local/runtime", "build"]:
    (root / directory).mkdir(exist_ok=True, parents=True)
env = os.environ.copy()
env.update(LAB_STATE_DIR=str(root / ".local"), LAB_RESOURCE_DIR=str(root), TMPDIR=str(root / "tmp"), XDG_CACHE_HOME=str(root / ".local/cache"),
           XDG_RUNTIME_DIR=str(root / ".local/runtime"),
           MESA_SHADER_CACHE_DIR=str(root / ".local/cache/mesa"), LIBGL_ALWAYS_SOFTWARE="1")
# Ubuntu Xvfb hardcodes its XKB output fallbacks. Relocate just these NUL-terminated
# strings in our ignored local copy; never patch a system executable. This avoids
# XKB-generated files escaping the repository. Byte lengths are unchanged.
source = root / ".local/sysroot/usr/bin/Xvfb"
if not source.exists():
    sys.exit("Run tools/bootstrap_platform.py first (or run lab --acceptance on your own DISPLAY).")
binary = source.read_bytes()
# The XKB output directory must be relocated. The two /tmp strings (the XKB fallback "/tmp/" and the lock directory "/tmp") are relocated when they exist as
# separate strings, as in the arm64 build of the DGX. The amd64 noble build (3 Dec 2026, an x86-64 RunPod container) has neither as a separate string (most likely the short strcpy of
# "/tmp/" became immediate stores and "/tmp" was merged into the tail of "/var/tmp"), so there is nothing to patch in place. There the
# XKB fallback is never taken (the relocated directory below is writable) and only the Xvfb lock file, a few bytes, goes to the system /tmp; it is said.
for old, new, required in [(b"/var/lib/xkb/\0", b"/data/lab/.x/\0", True), (b"/tmp/\0", b"tmp/\0", False), (b"\0/tmp\0", b"\0tmp\0", False)]:
    if old not in binary:
        if required:
            sys.exit("Unexpected Xvfb binary: cannot safely relocate XKB output")
        print(f"NOTE: this Xvfb build has no separate {old!r} string (inlined or merged by the compiler); its lock file stays in the system /tmp")
        continue
    binary = binary.replace(old, new.ljust(len(old), b"\0"))
xvfb = root / ".local/Xvfb-contained"
xvfb.write_bytes(binary)
xvfb.chmod(0o700)
with socket.socket() as probe:
    probe.bind(("127.0.0.1", 0))
    port = probe.getsockname()[1]
display = port - 6000
if display < 1:
    sys.exit("No suitable TCP display port")
auth = root / ".local/acceptance.xauth"
auth.touch(mode=0o600)
fields = [b"", str(display).encode(), b"MIT-MAGIC-COOKIE-1", secrets.token_bytes(16)]
auth.write_bytes(struct.pack(">H", 65535) + b"".join(struct.pack(">H", len(v)) + v for v in fields))
env.update(DISPLAY=f"127.0.0.1:{display}", XAUTHORITY=str(auth))
with (root / "build/xvfb.log").open("w") as log:
    server = subprocess.Popen([str(xvfb), f":{display}", "-screen", "0", "1280x800x24",
                               "-nolisten", "unix", "-listen", "tcp", "-auth", str(auth)],
                              env=env, stdout=log, stderr=log, cwd=root)
    try:
        for _ in range(100):
            if server.poll() is not None:
                sys.exit("Xvfb failed: inspect build/xvfb.log")
            try:
                with socket.create_connection(("127.0.0.1", port), timeout=0.1):
                    break
            except OSError:
                time.sleep(0.05)
        time.sleep(0.3)
        executable = sys.argv[1] if len(sys.argv) > 1 else "build/release/lab"
        completed = subprocess.run([executable, sys.argv[2] if len(sys.argv)>2 else "--cad-acceptance"], env=env, cwd=root, timeout=1800 if len(sys.argv)>2 and sys.argv[2]=='--study-acceptance' else 180)
    finally:
        server.terminate()
        server.wait(timeout=10)
sys.exit(completed.returncode)
