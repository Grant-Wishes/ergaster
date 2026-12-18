#!/usr/bin/env python3
"""Phase 25A, part D: one elastoplastic arc-length solve of the Box 139.104 g under a tip load, on a copy of the demo project.
usage: box_collapse_explore.py CASE WALL_MM SIZE_MM [HARDENING_GPA] [TARGET] [LAYERS] [MAX_CRITICAL]     (CASE lateral|vertical)

The copy gets the wall (tw = tf = WALL_MM), an Al 6061-T6 structural material with a plastic record (yield from `problem.YIELD`, bilinear hardening, plastic strain limit 5 %), the load of the case, and one arc-length study with layered J2 in the shell
(LAYERS, default 11); it prints the collapse of the path (event, load factor, first yield, strains, shear ratio), the critical points, and where the plastic zone is (centroids of the elements above 10 % of the peak plastic strain). The curve and the
plastic field go to tmp/box-collapse/. The numbers of docs/PHASE25A_REPORT.md section D were obtained with it (meshes 10, 5 and 2.5 mm; hardening 0, 0.72 and 1.5 GPa; 11 and 21 layers)."""
import json, math, shutil, subprocess, sys, time
from pathlib import Path
ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / 'tools' / 'autodesign'))
from labclient import LabHost, LabError
import problem as P
case = sys.argv[1]; wall = float(sys.argv[2]); size = float(sys.argv[3]) / 1000
hardening = float(sys.argv[4]) * 1e9 if len(sys.argv) > 4 else 0.72e9
target = float(sys.argv[5]) if len(sys.argv) > 5 else 6.0
layers = int(sys.argv[6]) if len(sys.argv) > 6 else 11
exe = str(ROOT / 'build/release/labctl')
work = ROOT / 'tmp/box-collapse'; work.mkdir(parents=True, exist_ok=True)
project = work / f'box-{case}-{wall}-{size*1000:g}.lab'
if project.exists(): shutil.rmtree(project)
shutil.copytree(ROOT / 'examples/nonlinear-arc-length-demo.lab', project)
for lock in work.glob('*.writer.lock'): lock.unlink()
BOX = {'W': 25.0, 'H': 51.4, 'tw': wall, 'tf': wall}
t0 = time.time()
with LabHost(exe, project, 'box-explore', compute='cpu', max_experiments=24) as host:
    host.open_session('Box elastoplastic exploration')
    host.call('draft.create')
    parts = {i['name']: i['id'] for i in host.data('part.list')['items']}
    params = host.data('parameter.list', limit=64)['items'][3:8]
    box = dict(zip(('L', 'W', 'H', 'tw', 'tf'), [i['id'] for i in params]))
    for k in ('tw', 'tf'): host.call('parameter.set', id=box[k], expression=f'{wall} mm')
    alu = host.call('material.set', name='Aluminium 6061-T6 elastoplastic', density=P.DENSITY)['result_id']
    mat = host.call('structural.material.set', material=alu, version=1, young=P.YOUNG, poisson=P.POISSON, expansion=23.6e-6, reference_temperature=293.15,
                    provenance='Al 6061-T6: Fty 276 MPa, bilinear H 0.72 GPa from Ftu 310 MPa at 4.7 %; typical, synthetic')['result_id']
    section = host.call('structural.section.set', family=1, name='Box section', width=.025, height=.0514, web=wall / 1000, flange=wall / 1000, width_parameter=box['W'], height_parameter=box['H'], web_parameter=box['tw'], flange_parameter=box['tf'])['result_id']
    sid = host.call('structural.study.set', version=1, type=2, iterations=40000, modes=1, refinement=0, size=size, minimum_size=1e-7, tolerance=1e-8, name=f'Box {case} elastoplastic', element_order=2, preconditioner=4, idealization=2)['result_id']
    region = host.call('structural.region.set', study=sid, part=parts['Box 139.104 g'], material=mat, temperature=293.15)['result_id']
    host.call('structural.idealization.set', region=region, section=section, length=P.BOOM_LENGTH_M, length_parameter=box['L'], ax=1, yy=1, ox=0, oy=0, oz=0)
    host.call('structural.bc.set', study=sid, region=region, selector=1, axis=0, coordinate=0.0, tolerance=1e-6, mask=63)
    for spec in P.load_specs('box', BOX, case == 'lateral'):
        host.call('structural.load.set', study=sid, region=region, **spec)
    host.call('structural.plastic.set', material=mat, hardening=hardening, plastic_limit=.05, heat_fraction=0, **{'yield': P.YIELD})
    nl = dict(geometric=1, iterations=30, increments=3000, line_search=1, initial_step=.1, minimum_step=1e-5, maximum_step=.25, force_tolerance=1e-7, displacement_tolerance=1e-8,
              solver=0, stability_policy=0, critical_tolerance=1e-3, direct_memory_mb=4096, shell_layers=layers)
    host.call('structural.nonlinear.set', study=sid, control=1, arc_lambda_target=target, arc_initial=.002, arc_maximum=.05, arc_load_scale=target, arc_max_critical=int(sys.argv[7]) if len(sys.argv)>7 else 0, **nl)
    t1 = time.time()
    r = host.call('structural.solve', id=sid, compute='cpu', _timeout=14400)['data']
    n = r['nonlinear']
    print(f'case {case} wall {wall} size {size*1000:g} mm: {time.time()-t1:.1f} s; termination {n["termination"]} complete {n["complete"]}')
    p = n['plasticity']; c = p['collapse']
    print(json.dumps({k: c[k] for k in ('event', 'event_confirmed', 'collapse_load_factor', 'lower_bound', 'first_yield_load_factor', 'load_factor_reached', 'load_factor_stable', 'plastic_strain_at_collapse', 'total_strain_at_collapse', 'transverse_shear_ratio_at_collapse', 'energy_balance', 'path_complete', 'stalled')}, indent=1))
    print('layers', p['layers'], 'max kappa', p['maximum_equivalent_plastic_strain'], 'total strain', p['maximum_total_strain'], 'shear ratio', p['transverse_shear_ratio'], 'corner', p['corner_points'], 'planes', p['displacement_planes'])
    a = n['arc_length']
    print('critical points', [(x['type'], round(x['load_factor'], 5), x['negative_eigenvalues_before'], x['negative_eigenvalues_after']) for x in a['critical_points']])
    pages = []; off = 0
    while True:
        pg = host.data('structural.curve', id=r['id'], offset=off, limit=64); pages += pg['increments']; off = pg['next']
        if off >= pg['total']: break
    acc = [v for v in pages if v['accepted']]
    out = work / f'curve-{project.stem}.csv'
    out.write_text('load_factor,max_displacement_m,reaction_N,plastic_strain,plastic_work_J,yield_ratio,negative_eigenvalues,stability,branch\n' + '\n'.join(
        f"{v['load_factor']},{v['maximum_displacement_m']},{v['reaction_N']},{v['plastic_strain']},{v['plastic_work_J']},{v['yield_ratio']},{v['negative_eigenvalues']},{v['stability']},{v['branch']}" for v in acc))
    print('accepted', len(acc), 'curve ->', out)
    zones = host.data('structural.result.plastic', id=r['id'], offset=0, limit=256)
    print('plastic elements', zones['plastic_elements'], 'of', zones['elements'], 'max', zones['maximum_equivalent_plastic_strain'])
    # where: collect all pages, summarise by distance from the root
    vals = []; off = 0
    while True:
        z = host.data('structural.result.plastic', id=r['id'], offset=off, limit=256); vals += z['values']; off = z['next']
        if off >= z['elements']: break
    hot = sorted([v for v in vals if v['plastic_strain'] > 0.1 * zones['maximum_equivalent_plastic_strain']], key=lambda v: -v['plastic_strain'])
    if hot:
        xs = [v['centroid_m'][0] for v in hot]; ys = [v['centroid_m'][1] for v in hot]; zs = [v['centroid_m'][2] for v in hot]
        print('elements above 10 % of the peak:', len(hot), ' x range %.1f..%.1f mm, y %.1f..%.1f, z %.1f..%.1f' % (min(xs) * 1e3, max(xs) * 1e3, min(ys) * 1e3, max(ys) * 1e3, min(zs) * 1e3, max(zs) * 1e3))
        print('peak element at', [round(1e3 * x, 2) for x in hot[0]['centroid_m']], 'kappa', hot[0]['plastic_strain'])
    (work / f'zones-{project.stem}.json').write_text(json.dumps(vals))
print('total', round(time.time() - t0, 1), 's')
