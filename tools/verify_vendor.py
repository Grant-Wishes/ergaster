#!/usr/bin/env python3
"""Offline integrity check for the exact vendored Sokol files."""
import hashlib
import json
from pathlib import Path
root = Path(__file__).resolve().parents[1] / "third_party/sokol"
for name, expected in json.loads((root / "SHA256.json").read_text()).items():
    if hashlib.sha256((root / name).read_bytes()).hexdigest() != expected:
        raise SystemExit(f"Vendored file modified: {name}")
print("PASS: vendored Sokol revision and file hashes")

for item in json.loads((root.parent/'typography.json').read_text()):
    if hashlib.sha256((root.parent.parent/item['file']).read_bytes()).hexdigest()!=item['sha256']:
        raise SystemExit(f"Typography asset modified: {item['file']}")
print("PASS: pinned typography sources, font assets and licenses")
