#!/usr/bin/env python3
"""Part A only: 139.104 g Box with Phase 22 pad/sleeve, cuts and local meshes.
Each cut uses an isolated API host: one global plus three local solves stay
inside the established eight-experiment session budget. No certification bypass.
"""
import argparse
import json
import shutil
import subprocess
import time
from pathlib import Path
from bootstrap import bootstrap
from evaluator import Evaluator, LEVELS
from labclient import LabHost, LabError
from local_verification import configure_fixture, MODEL
import problem as P


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument('--exe', default='build/cuda/labctl')
    parser.add_argument('--output', required=True)
    parser.add_argument('--minutes', type=float, default=25)
    parser.add_argument('--support-only', action='store_true')
    parser.add_argument('--probe-only', action='store_true', help='bounded 30 mm / 8 mm corner probes and modal values')
    parser.add_argument('--cut-policy', type=int, choices=(0,1,2), default=0)
    parser.add_argument('--spans-mm', type=float, nargs='+', default=[30, 60, 100], help='bounded retained spans, not mesh nodes')
    parser.add_argument('--sizes-mm', type=float, nargs='+', default=[12, 8, 6], help='local mesh ladder, coarse to fine')
    args = parser.parse_args()
    if not all(20 <= x <= 100 for x in args.spans_mm) or not all(0 < x <= 20 for x in args.sizes_mm) or any(a <= b for a, b in zip(args.sizes_mm, args.sizes_mm[1:])):
        parser.error('invalid physical spans or decreasing local mesh ladder')
    out = Path(args.output)
    out.mkdir(parents=True, exist_ok=False)
    exe = str(Path(args.exe).resolve())
    start = time.monotonic()
    deadline = start + args.minutes * 60
    design = dict(W=25, H=51.4, tw=1.4, tf=1.4)
    ids, base = bootstrap(exe, P.FAMILIES['box'], out/'base')
    report = dict(starting_commit=subprocess.check_output(['git', 'rev-parse', 'HEAD'], text=True).strip(),
                  model=MODEL, cut_policy=args.cut_policy, design=design, mass_kg=.139104, cases=[],
                  scope='Part A investigation; nonlinear work forbidden until validation gate passes')

    def save():
        report['elapsed_seconds'] = time.monotonic() - start
        (out/'results.json').write_text(json.dumps(report, indent=2)+'\n')

    def host_for(key, suffix):
        path = out/(key+'-'+suffix+'.lab')
        shutil.copytree(base, path)
        return LabHost(exe, path, key, request_timeout=200, solve_timeout=120, deadline=deadline)

    def prepare(host, key):
        ev = Evaluator(host, ids)
        ev._set_parameters(design)
        ev._configure(ids[key+'_study'], LEVELS['F3'])
        configure_fixture(host, ids, design, key)
        return ev

    for key in ('static', 'lateral'):
        case = dict(case=key, global_levels=[], local=[], buckling={})
        report['cases'].append(case)
        try:
            with host_for(key, 'global') as h:
                ev = prepare(h, key)
                for size in (.005, .0025):
                    h.call('structural.study.set', id=ids[key+'_study'], size=size)
                    g = h.solve(ids[key+'_study'])
                    case['global_levels'].append(dict(size=size, result=g, regions=ev._regions(g, design, key=='lateral'), zones=h.data('structural.result.zones', id=g['id'])))
                    save()
                if not args.probe_only:
                    bkey = 'buckling_lateral' if key=='lateral' else 'buckling'
                    ev._configure(ids[bkey+'_study'], LEVELS['F3'], modes=4)
                    configure_fixture(h, ids, design, bkey)
                    v = h.call('verification.study.set', version=1, target=ids[bkey+'_study'], source='0', domain=0,
                               kind=0, levels=3, metric=6, initial=.01, ratio=2, duration=1,
                               absolute_tolerance=1e-9, relative_tolerance=.03, name=key+' Phase 23 pad buckling')['result_id']
                    case['buckling'] = h.call('verification.study.run', id=v, timeout_s=240, _timeout=255)['data']
        except LabError as err:
            case['global_error'] = str(err)
        save()
        # Isolate modal solves to retain the existing per-session experiment budget.
        try:
            with host_for(key, 'modal') as h:
                prepare(h, key)
                h.call('structural.study.set', id=ids[key+'_study'], type=1, modes=4, size=.0025)
                case['modal'] = h.solve(ids[key+'_study'])
                case['modal_modes'] = h.data('structural.mode.list', id=case['modal']['id'])
        except LabError as err:
            case['modal_error'] = str(err)
        save()
        for zone in (('support',) if args.support_only else ('load', 'support')):
            for span in ((.12,) if args.probe_only else tuple(x/250 for x in args.spans_mm)):
                row = dict(zone=zone, span_m=.25*span, levels=[])
                case['local'].append(row)
                if time.monotonic() >= deadline:
                    row['error'] = 'investigation budget'
                    save()
                    continue
                try:
                    with host_for(key, zone+'-'+str(span)) as h:
                        prepare(h, key)
                        h.call('structural.study.set', id=ids[key+'_study'], size=.0025)
                        g = h.solve(ids[key+'_study'])
                        row['parent'] = g
                        cached = case['global_levels'][-1]['result']
                        row['parent_replay_relative_change'] = {
                            name: abs(g[name]-cached[name])/max(abs(cached[name]), 1e-30)
                            for name in ('maximum_displacement_m', 'maximum_von_mises_Pa')}
                        if max(row['parent_replay_relative_change'].values()) > 1e-5:
                            raise ValueError('parent replay differs')
                        local = h.call('structural.study.set', version=1, type=0, iterations=40000, modes=3,
                                       size=.012, minimum_size=1e-7, tolerance=1e-8, element_order=2,
                                       preconditioner=4, name=key+' '+zone)['result_id']
                        region = h.call('structural.region.set', study=local, part=ids['part'],
                                        material=ids['structural_material'], temperature=293.15)['result_id']
                        sub = h.call('structural.submodel.set', study=local, region=region,
                                     global_study=ids[key+'_study'], global_region=ids[key+'_region'],
                                     begin=1-span if zone=='load' else 0, end=1 if zone=='load' else span,
                                     mapping_tolerance=1e-8, cut_policy=1 if args.cut_policy==2 and zone=='load' else args.cut_policy, name=zone+' cut study')['result_id']
                        if zone=='load':
                            for spec in P.load_specs(ids['family'], design, key=='lateral'):
                                ref = (.25, spec['py'], spec['pz'])
                                spec.update(px=.245, hx=.005+P.EPS_M)
                                load = h.call('structural.load.set', study=local, region=region, **spec)['result_id']
                                h.call('structural.boundary.set', source=load, kind=1, surface=0,
                                       ox=ref[0], oy=ref[1], oz=ref[2], zone=P.section_extent_m(design), provenance=MODEL)
                        else:
                            bc = h.call('structural.bc.set', study=local, region=region, selector=4, axis=0,
                                        px=.005, hx=.005+P.EPS_M, hy=1, hz=1, mask=7, tolerance=1e-6)['result_id']
                            h.call('structural.boundary.set', source=bc, kind=6, zone=P.section_extent_m(design), provenance=MODEL)
                        lo = [.24 if zone=='load' else .01, -1, -1]
                        hi = [.2500001 if zone=='load' else .02, 1, 1]
                        for size in ((.008,) if args.probe_only else tuple(x/1000 for x in args.sizes_mm)):
                            if time.monotonic() >= deadline:
                                row['error'] = 'investigation budget'
                                break
                            h.call('structural.study.set', id=local, size=size)
                            r = h.call('structural.submodel.solve', id=sub, **{'global': g['id']},
                                       compute='auto', timeout_s=118, _timeout=135)['data']
                            transfer = h.data('structural.submodel.result.inspect', id=r['id'])
                            stress = h.data('structural.result.region', id=r['id'], lo=lo, hi=hi, axis=3, statistic=1)
                            corner_lo = [lo[0], (design['W']/2-design['tw'])*.001,
                                         (design['H']/2-design['tf'])*.001]
                            corner_hi = [hi[0], design['W']*.0005, design['H']*.0005]
                            junction = h.data('structural.result.region', id=r['id'], lo=corner_lo,
                                              hi=corner_hi, axis=3, statistic=1)
                            x = .245 if zone=='load' else .015
                            start_path = [x, .0111, .0229] if key=='lateral' else [x, 0, .0243]
                            end_path = [x, .0125, .0229] if key=='lateral' else [x, 0, .0257]
                            path = h.data('structural.stress.linearize', id=r['id'], start=start_path, end=end_path, intervals=64)
                            row['path_definition'] = dict(start=start_path, end=end_path, semantics='fixed physical through-thickness membrane plus bending; raw peaks retained')
                            row['levels'].append(dict(size=size, result=r, transfer=transfer, stress=stress, path=path,
                                                      zones=h.data('structural.result.zones', id=r['id']),
                                                      junction=junction, junction_lo=corner_lo, junction_hi=corner_hi))
                            print(key, zone, span, size, transfer['diagnostic_status'], flush=True)
                            save()
                        if len(row['levels'])>=3:
                            row['evidence'] = h.data('structural.submodel.evidence',
                                                    ids=[x['result']['id'] for x in row['levels']],
                                                    lo=lo, hi=hi, metric=0, tolerance=.03)
                            row['path_evidence'] = h.data('structural.submodel.evidence', ids=[x['result']['id'] for x in row['levels']], lo=start_path, hi=end_path, metric=3, tolerance=.03)
                except (LabError, ValueError, IndexError) as err:
                    row['error'] = str(err)
                save()
    save()
    print('Part A Box investigation completed', report['elapsed_seconds'], flush=True)


if __name__=='__main__':
    main()
