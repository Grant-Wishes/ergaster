#!/usr/bin/env python3
"""Bounded global/local acceptance; transfer validity is distinct from peak certification."""
import argparse
import json
import math
from pathlib import Path
import subprocess

p = argparse.ArgumentParser(description=__doc__)
p.add_argument('build', type=Path)
p.add_argument('output', type=Path)
p.add_argument('--verify', action='store_true')
p.add_argument('--legacy-meshes', action='store_true', help='local levels on the uniform sweep sizes of Phase 23C instead of the graded thin-wall meshes of Phase 23F')
a = p.parse_args()
a.output.mkdir(parents=True, exist_ok=True)
if not a.verify:
    for name in ('test_submodel_closure', 'test_submodel_transfer', 'test_shell_offsets'):
        with (a.output/(name+'.log')).open('w') as log:
            subprocess.run([str(a.build/name)], stdout=log, stderr=subprocess.STDOUT, check=True)
    for family, name in [(1, 'box-small'), (2, 'ibeam'), (3, 'channel')]:
        cmd = [str(a.build/'bench_phase23c_local'), str(family)]
        if family != 3:
            cmd.append('compact')
        if not a.legacy_meshes:
            cmd.append('thin')
        with (a.output/(name+'.jsonl')).open('w') as out:
            subprocess.run(cmd, stdout=out, check=True)
for name in ('test_submodel_closure', 'test_submodel_transfer', 'test_shell_offsets'):
    if 'PASS' not in (a.output/(name+'.log')).read_text():
        raise RuntimeError(f'{name}: missing successful patch/transfer record')
report = {'scope': 'fixed native fixtures, physical probes and cuts; not arbitrary hotspot certification',
          'transfer_version': 4, 'force_moment_bound': .05, 'selected_reference_cut_bound': .05,
          'cases': [], 'ready': True}
def change(x, y):
    return abs(x-y)/max(abs(y), 1e-30)
def vector_change(x, y):
    return math.sqrt(sum((u-v)**2 for u,v in zip(x,y)))/max(math.sqrt(sum(v*v for v in y)),1e-30)
for family, name in [(1, 'box-small'), (2, 'ibeam'), (3, 'channel')]:
    rows = [json.loads(line) for line in (a.output/(name+'.jsonl')).read_text().splitlines() if line.startswith('{')]
    if {r['role'] for r in rows if r['kind']=='stale' and r['rejected']} != {0,1}:
        raise RuntimeError(name+': stale source invalidation missing')
    case = dict(family=family, name=name, roles=[], stale_invalidation=True)
    for role in (0,1):
        levels = [r for r in rows if r['kind']=='local' and r['role']==role]
        fine_h = min(r['h'] for r in levels)
        fine = sorted([r for r in levels if r['h']==fine_h], key=lambda r:r['cut'])
        if len(fine)!=2 or {r['cut'] for r in levels}!={0,1} or any(len([r for r in levels if r['cut']==c])<2 for c in (0,1)):
            raise RuntimeError(name+': incomplete two-cut/two-local-level coverage')
        fields = ('force_error','moment_error','stress_reference_error','u_reference_error')
        if any(not math.isfinite(r[k]) for r in levels for k in fields):
            raise RuntimeError(name+': nonfinite measurements')
        values={k:max(r[k] for r in fine) for k in fields}
        values.update(cut_stress_change=change(fine[0]['stress'],fine[1]['stress']),
                      cut_displacement_change=vector_change(fine[0]['u'],fine[1]['u']))
        passed=all(v<=.05 for v in values.values())
        case['roles'].append(dict(role=role,passed=passed,**values))
        report['ready'] &= passed
    report['cases'].append(case)
(a.output/'acceptance.json').write_text(json.dumps(report,indent=2)+'\n')
print(json.dumps(report,indent=2))
if not report['ready']:
    raise SystemExit('Local acceptance failed: retain measured discrepancy; do not loosen bounds')
print('Box/I/Channel transfer, cut, selected metric, rigid motion and stale-result suite: PASS')
