#!/usr/bin/env python3
"""Fetch/extract pinned Ubuntu (arm64 or amd64) development prerequisites into .local only.
Use --offline to rebuild the local sysroot from previously downloaded packages.
No package installation, sudo, apt update or system writes.
"""
import argparse
import hashlib
import json
from pathlib import Path
import subprocess

root = Path(__file__).resolve().parents[1]
parser = argparse.ArgumentParser()
parser.add_argument("--offline", action="store_true")
args = parser.parse_args()
packages = root / ".local/packages"
sysroot = root / ".local/sysroot"
packages.mkdir(parents=True, exist_ok=True)
sysroot.mkdir(parents=True, exist_ok=True)
arch = subprocess.run(["dpkg", "--print-architecture"], capture_output=True, text=True, check=True).stdout.strip()
entries = [e for e in json.loads((root / "third_party/platform-packages.json").read_text())["packages"] if e["architecture"] in (arch, "all")]
if not any(e["architecture"] == arch for e in entries):
    raise SystemExit(f"No pinned packages for the {arch} architecture (third_party/platform-packages.json pins arm64 and amd64)")
for entry in entries:
    archive = packages / entry["file"]
    if not archive.exists():
        if args.offline:
            raise SystemExit(f"Missing offline package: {archive}")
        subprocess.run(["apt-get", "download", f'{entry["package"]}:{entry["architecture"]}={entry["version"]}'],
                       cwd=packages, check=True)
    if hashlib.sha256(archive.read_bytes()).hexdigest() != entry["sha256"]:
        raise SystemExit(f"Checksum mismatch: {archive}")
    subprocess.run(["dpkg-deb", "-x", str(archive), str(sysroot)], check=True)
print("Pinned local graphics headers and Xvfb ready; system installation unchanged.")
