#!/usr/bin/env python3
"""Fetch a pinned optional validation oracle (Ubuntu noble ngspice, arm64 or amd64); no system installation."""
import hashlib, platform, subprocess, urllib.request
from pathlib import Path
root=Path(__file__).resolve().parents[2]
PINS={'arm64':('https://ports.ubuntu.com/ubuntu-ports/pool/universe/n/ngspice/ngspice_42+ds-3build1_arm64.deb','48a5c269dcb0bb014cba2937edede0d2551008d98a166e4ce329a5c0d820938c'),
      'amd64':('https://archive.ubuntu.com/ubuntu/pool/universe/n/ngspice/ngspice_42+ds-3build1_amd64.deb','466c4c06418107ceaa9c9457065b3bb71a9d9dc5ec6fef186d7de9d5208ce8db')}
arch={'aarch64':'arm64','arm64':'arm64','x86_64':'amd64','amd64':'amd64'}.get(platform.machine())
if arch is None:
    raise SystemExit('This pinned validation binary exists for arm64 and amd64 only. Ergaster itself is portable.')
url,expected=PINS[arch]
target=root/'.local/validation/ngspice';target.mkdir(parents=True,exist_ok=True)
archive=target/url.rsplit('/',1)[1]
if not archive.exists():
    with urllib.request.urlopen(url,timeout=60) as response:
        data=response.read(8*1024*1024)
    if hashlib.sha256(data).hexdigest()!=expected:raise SystemExit('Oracle checksum mismatch')
    archive.write_bytes(data)
if hashlib.sha256(archive.read_bytes()).hexdigest()!=expected:raise SystemExit('Oracle checksum mismatch')
subprocess.run(['dpkg-deb','-x',str(archive),str(target/'root')],check=True,cwd=root)
print(target/'root/usr/bin/ngspice')
