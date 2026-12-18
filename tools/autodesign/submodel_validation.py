"""Phase 23 bounded validation budget. No combined accuracy percentage.

Consumes independently recorded canonical studies; this is an offline validation
ledger, not an acceptance bypass for arbitrary user results or singular peaks.
"""
import argparse
import hashlib
import json
import math
from pathlib import Path


def relative(a, b):
    return abs(a-b)/max(abs(b), 1e-30)


def displacement_change(a, b):
    return sum((x-y)**2 for x, y in zip(a, b))**.5/max(sum(x*x for x in b)**.5, 1e-30)


def assess(rows, role, tolerance=.03):
    full=[r for r in rows if r['kind']=='full' and r['role']==role]
    local=[r for r in rows if r['kind']=='local' and r['role']==role]
    evidence=[r for r in rows if r['kind']=='evidence' and r['role']==role]
    if (len(full)!=3 or len(local)!=18 or
        {(r.get('parent'),r.get('cut')) for r in local}!={(p,c) for p in range(2) for c in range(3)} or
        len({r.get('h') for r in full})!=3 or
        any(len({r.get('h') for r in local if r.get('parent')==p and r.get('cut')==c})!=3 for p in range(2) for c in range(3))):
        return {'status':'LOCAL_REFINEMENT_UNVERIFIED','reason':'complete reference and 2 x 3 x 3 local matrix required'}
    required=('h','stress','raw_peak','stress_reference_error','u_reference_error','force_error','moment_error','mapping_jump_m','junction_nodes')
    if any(any(k not in r or not isinstance(r[k],(int,float)) or not math.isfinite(r[k]) for k in required)
           or len(r.get('u',[]))!=3 or any(not math.isfinite(x) for x in r.get('u',[]))
           or 'discrete_interface' not in r for r in local):
        return {'status':'LOCAL_REFINEMENT_UNVERIFIED','reason':'finite complete transfer diagnostics required'}
    if len({tuple(sorted(r['h'] for r in local if r['parent']==p and r['cut']==c)) for p in range(2) for c in range(3)})!=1:
        return {'status':'LOCAL_REFINEMENT_UNVERIFIED','reason':'matching local mesh ladders required across comparison axes'}
    full.sort(key=lambda r:-r['h'])
    h=min(r['h'] for r in local)
    fine=[r for r in local if r['h']==h and r['parent']==1]
    coarse=[r for r in local if r['h']==h and r['parent']==0]
    fine.sort(key=lambda r:r['cut']);coarse.sort(key=lambda r:r['cut'])
    global_stress=max(relative(a['stress'],b['stress']) for a,b in zip(coarse,fine))
    global_u=max(displacement_change(a['u'],b['u']) for a,b in zip(coarse,fine))
    cut_stress=max(relative(r['stress'],fine[-1]['stress']) for r in fine)
    cut_u=max(displacement_change(r['u'],fine[-1]['u']) for r in fine)
    reference_change=relative(full[-2]['stress'],full[-1]['stress'])
    reference_error=max(r['stress_reference_error'] for r in fine)
    equilibrium=max(max(r['force_error'],r['moment_error']) for r in fine)
    local_verified=all(r['ok'] and r['verified'] for r in evidence if r['parent']==1) and len([r for r in evidence if r['parent']==1])==3
    junction=max(r.get('junction_nodes',0) for r in fine)
    budget={
        'global_model_discretization':{'stress_change':global_stress,'displacement_change':global_u,'resolutions_m':[.006,.003],'passed':max(global_stress,global_u)<=tolerance},
        'transfer':{'maximum_equilibrium_discrepancy':equilibrium,'junction_nodes':junction,'maximum_competing_wall_displacement_m':max(r.get('mapping_jump_m',0) for r in fine),'all_discrete_sections':all(r.get('discrete_interface',False) for r in fine),'equilibrium_passed':equilibrium<=.05,'junction_verified':not junction},
        'cut_location':{'stress_spread':cut_stress,'displacement_spread':cut_u,'spans_m':[.018,.030,.042],'passed':max(cut_stress,cut_u)<=tolerance},
        'local_T10_discretization':{'numerical_evidence_verified_all_cuts':local_verified,'raw_peak_sequences':[[r['raw_peak'] for r in local if r['parent']==1 and r['cut']==cut] for cut in range(3)]},
        'full_solid_reference':{'last_stress_change':reference_change,'maximum_selected_stress_discrepancy':reference_error,'maximum_displacement_discrepancy':max(r['u_reference_error'] for r in fine),'passed':reference_change<=tolerance and reference_error<=.05},
        'hotspot_uncertainty':{'status':'RAW_PEAK_NOT_CERTIFIED','scope':'selected through-thickness linearized path away from sharp corner; raw cut/support peak not substituted or waived'},
    }
    status=('JUNCTION_MAPPING_UNVERIFIED' if junction else
            'TRANSFER_EQUILIBRIUM_FAILED' if equilibrium>.05 else
            'GLOBAL_BOUNDARY_UNCONVERGED' if not budget['global_model_discretization']['passed'] else
            'CUT_LOCATION_SENSITIVE' if not budget['cut_location']['passed'] else
            'LOCAL_REFINEMENT_UNVERIFIED' if not local_verified else
            'FULL_SOLID_REFERENCE_UNVERIFIED' if not budget['full_solid_reference']['passed'] else 'SUBMODEL_VERIFIED')
    return {'status':status,'scope':'this fixture and selected path only; not a design or peak-stress certificate','tolerance':tolerance,'error_budget':budget,'finest_levels':fine}


def main():
    parser=argparse.ArgumentParser();parser.add_argument('inputs',nargs='+');parser.add_argument('--output',required=True);args=parser.parse_args()
    cases=[]
    for name in args.inputs:
        path=Path(name);rows=[json.loads(line) for line in path.read_text().splitlines() if line.startswith('{')]
        cases.append({'family':rows[0]['family'],'case':rows[0]['case'],'source':str(path),'sha256':hashlib.sha256(path.read_bytes()).hexdigest(),'roles':{'load':assess(rows,0),'support':assess(rows,1)}})
    coverage={(c['family'],c['case']) for c in cases}>={(0,0),(0,1),(1,1)}
    report={'required_fixture_coverage':coverage,'transfer_version':2,'cases':cases,'submodel_validation_ready':coverage and all(r['status']=='SUBMODEL_VERIFIED' for c in cases for r in c['roles'].values()),'scientific_gate':'Requires bending, combined load and junction fixtures, both end regions, and independent junction kinematics tests. Single selected-path agreement cannot establish general-use readiness.'}
    Path(args.output).write_text(json.dumps(report,indent=2)+'\n')
    print('SUBMODEL VALIDATION READY:', 'YES' if report['submodel_validation_ready'] else 'NO')

if __name__=='__main__':main()
