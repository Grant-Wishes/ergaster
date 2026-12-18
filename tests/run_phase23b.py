#!/usr/bin/env python3
"""Bounded physical I-junction acceptance; use --verify for archived evidence."""
import argparse
import json
import math
from pathlib import Path
import subprocess
import time

p = argparse.ArgumentParser(description=__doc__)
p.add_argument('binary', help='built bench_phase23a_junction')
p.add_argument('output', type=Path)
p.add_argument('--verify', action='store_true', help='check existing JSON, without solves')
a = p.parse_args()
a.output.mkdir(parents=True, exist_ok=True)
cases = []
for name, dims in [('base', [.012, .016, .002, .002]),
                   ('wide', [.018, .016, .002, .002]),
                   ('variant', [.014, .020, .0015, .0025])]:
    for load in [0, 1]:
        for cut in [.018, .042]:
            cases.append((f'{name}-{load}-{cut}', [2, load, cut, .003, .003, *dims]))
for cut in [.018, .042]:
    cases.append((f'channel-{round(cut*1000)}', [3, 1, cut, .003, .003]))
cases.append(('analytic', [2, 0, .018, .003, .003, .012, .016, .002, .002, 0, 1]))
index = []
for name, args in cases:
    file = a.output / (name + '.json')
    start = time.monotonic()
    if not a.verify:
        with file.open('w') as out, (a.output / (name + '.err')).open('w') as err:
            subprocess.run([a.binary, *map(str, args)], stdout=out, stderr=err, check=True)
    d = json.loads(file.read_text())
    def check(condition, message):
        if not condition:
            raise RuntimeError(f'{name}: {message}')
    check(math.isfinite(d['moment_error']) and d['moment_error'] <= .05, '5% moment gate')
    check(math.isfinite(d['force_error']) and d['force_error'] <= .05, 'existing force gate')
    check(d['duplicate_cut_facets'] == 0, 'duplicate cut ownership')
    check(max(d['shell_shift_error'], d['solid_shift_error']) < 1e-12, 'moment shift identity')
    if args[0] == 2:
        w, h, tw, tf = args[5:9]
        clear = h-2*tf
        expected = [2*w*tf+tw*clear, (w*h**3-(w-tw)*clear**3)/12,
                    (2*tf*w**3+clear*tw**3)/12]
        for key, value in zip(['A', 'Iy_origin', 'Iz_origin'], expected):
            check(abs(d['geometry']['shell_'+key]/value-1) < 1e-12, 'physical '+key)
            check(abs(d['geometry']['solid_'+key]/value-1) < 1e-12, 'solid '+key)
    index.append(dict(name=name, args=args, code=0, seconds=time.monotonic()-start,
                      moment_error=d['moment_error'], force_error=d['force_error']))
    print(f'{name}: moment {100*d["moment_error"]:.6f}% force {100*d["force_error"]:.6f}% PASS', flush=True)
if not a.verify:
    (a.output/'fixture-index.json').write_text(json.dumps(index, indent=2)+'\n')
print('Phase 23B bounded junction gate: PASS (hotspot certification remains separate)')
