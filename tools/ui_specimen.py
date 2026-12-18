#!/usr/bin/env python3
"""The type specimen: the same contexts of the application (src/app/specimen.c) drawn by the real renderer in several variants, each captured as the window of its own process (tools/ui_shots.py)
and joined side by side. No imaging library: a PNG reader and writer are included.

    python3 tools/ui_specimen.py OUTDIR [--before-binary PATH_TO_OLD_lab] [--size 480x1000]

Variants: A the tree before the typography phase (needs --before-binary, a build of that tree with the specimen hook), B Inter with the corrections, C the same with the Large text size. Result: OUTDIR/specimen.png (and one PNG per variant)."""
import argparse, os, struct, subprocess, sys, zlib
from pathlib import Path
sys.path.insert(0, str(__import__('pathlib').Path(__file__).resolve().parent))
from keep_awake import keep_awake
keep_awake()   # a window that is being photographed must not lose its display (tools/keep_awake.py)
root = Path(__file__).resolve().parents[1]

def read_png(path):
    d = Path(path).read_bytes(); i = 8; idat = b""
    while i < len(d):
        n, t = struct.unpack(">I4s", d[i:i + 8]); c = d[i + 8:i + 8 + n]; i += 12 + n
        if t == b"IHDR": w, h, bd, ct, _, _, il = struct.unpack(">IIBBBBB", c)
        elif t == b"IDAT": idat += c
    assert bd == 8 and il == 0
    ch = {0: 1, 2: 3, 4: 2, 6: 4}[ct]; raw = zlib.decompress(idat); st = w * ch; rows = []; prev = bytearray(st); p = 0
    for _ in range(h):
        f = raw[p]; line = bytearray(raw[p + 1:p + 1 + st]); p += 1 + st
        for x in range(st):
            a = line[x - ch] if x >= ch else 0; b = prev[x]; c_ = prev[x - ch] if x >= ch else 0
            if f == 1: line[x] = (line[x] + a) & 255
            elif f == 2: line[x] = (line[x] + b) & 255
            elif f == 3: line[x] = (line[x] + ((a + b) >> 1)) & 255
            elif f == 4:
                pa, pb, pc = abs(b - c_), abs(a - c_), abs(a + b - 2 * c_)
                line[x] = (line[x] + (a if pa <= pb and pa <= pc else (b if pb <= pc else c_))) & 255
        rows.append(line); prev = line
    return w, h, ch, rows

def write_png(path, w, h, rows):
    def chunk(t, c): return struct.pack(">I", len(c)) + t + c + struct.pack(">I", zlib.crc32(t + c) & 0xffffffff)
    Path(path).write_bytes(b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", w, h, 8, 2, 0, 0, 0)) +
                           chunk(b"IDAT", zlib.compress(b"".join(b"\x00" + bytes(r) for r in rows), 6)) + chunk(b"IEND", b""))

def join(paths, out):
    imgs = [read_png(p) for p in paths]; height = max(i[1] for i in imgs); rows = []
    for y in range(height):
        line = bytearray()
        for w, h, ch, r in imgs:
            line += (b"".join(bytes(r[y][x * ch:x * ch + 3]) for x in range(w)) if y < h else bytes([128, 128, 128]) * w)
        rows.append(line)
    write_png(out, sum(i[0] for i in imgs), height, rows)

ap = argparse.ArgumentParser(); ap.add_argument("out"); ap.add_argument("--before-binary"); ap.add_argument("--size", default="480x1000")
a = ap.parse_args(); out = Path(a.out).resolve(); out.mkdir(parents=True, exist_ok=True)
(out / "std.txt").write_text("wait 12\nshot specimen\nquit\n"); (out / "large.txt").write_text("textsize large\nwait 12\nshot specimen\nquit\n")
variants = []
if a.before_binary: variants.append(("a", "A · Before (the tree at the start of the phase)", "std.txt", a.before_binary, {}))
variants += [("b", "B · Inter, corrected", "std.txt", "build/release/lab", {}),
             ("c", "C · Inter, corrected, Large text", "large.txt", "build/release/lab", {})]
shots = []
for key, title, script, binary, extra in variants:
    env = dict(os.environ, LAB_UX_SPECIMEN=title, **extra)
    subprocess.run([sys.executable, str(root / "tools/ui_shots.py"), str(out / script), str(out / key), "--size", a.size, "--binary", binary], check=True, env=env, stdout=subprocess.DEVNULL)
    shots.append(out / key / "specimen.png")
join(shots, out / "specimen.png"); print(out / "specimen.png")
