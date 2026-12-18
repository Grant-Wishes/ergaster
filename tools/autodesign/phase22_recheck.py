#!/usr/bin/env python3
"""Bounded, explicit-pad re-evaluation of archived finalists; never declares feasibility from a screen."""
import argparse,json,shutil,time
from pathlib import Path
from bootstrap import bootstrap
from evaluator import Evaluator,LEVELS
from labclient import LabHost,LabError
from local_verification import configure_fixture,certificate,MODEL
import problem as P

def main():
    parser=argparse.ArgumentParser();parser.add_argument('--exe',default='build/cuda/labctl');parser.add_argument('--output',required=True);parser.add_argument('--minutes',type=float,default=40);parser.add_argument('--replay-locals-from');args=parser.parse_args()
    exe=str(Path(args.exe).resolve());out=Path(args.output);out.mkdir(parents=True,exist_ok=False);start=time.monotonic();deadline=start+60*args.minutes
    archive=json.loads(Path('build/autodesign/campaign1/archive.json').read_text())['candidates']
    names=('box-6b61a8cc','ibeam-bb742b49','channel-f33907c7')
    prior_report=json.loads(Path(args.replay_locals_from).read_text()) if args.replay_locals_from else None
    if prior_report and prior_report['model']!=MODEL:raise ValueError('fixture identity differs')
    cases=[dict(id='box139',family='box',design=dict(W=25,H=51.4,tw=1.4,tf=1.4),reason='Phase 21 certified nominal scope',mass_kg=.139104)]+[next(c for c in archive if c['id']==name) for name in names]
    report=dict(model=MODEL,starting_commit='6a7cc26ddfb9957a21433006dadc8c8b3685a4b3',budget_minutes=args.minutes,cases=[],scope='new boundary assumption; screening and local resolution evidence, not a complete recertification')
    bases={f:bootstrap(exe,P.FAMILIES[f],out/f) for f in ('box','ibeam','channel')}
    def save():
        report['elapsed_seconds']=time.monotonic()-start;(out/'results.json').write_text(json.dumps(report,indent=2)+'\n')
    for candidate in cases:
      for key in (('static','lateral') if candidate['family']=='box' else ('lateral',)):
        if time.monotonic()>=deadline:break
        case=dict(candidate=candidate,case=key,global_levels=[],local={},buckling={});report['cases'].append(case);ids,base=bases[candidate['family']];tag=candidate['id']+'-'+key;design=candidate['design']
        def host_for(suffix):
            path=out/(tag+'-'+suffix+'.lab');shutil.copytree(base,path);return LabHost(exe,path,tag,request_timeout=200,solve_timeout=120,deadline=deadline)
        def prepare(h):
            e=Evaluator(h,ids);e._set_parameters(design);e._configure(ids[key+'_study'],LEVELS['F3']);configure_fixture(h,ids,design,key);return e
        prior=next((c for c in prior_report['cases'] if c['candidate']['design']==design and c['candidate']['family']==candidate['family'] and c['case']==key),None) if prior_report else None
        if prior:
            for field in ('global_levels','global_convergence','buckling','global_error'):
                if field in prior:case[field]=prior[field]
            case['global_evidence_reused_from']=args.replay_locals_from
        else:
            try:
              with host_for('global') as h:
                e=prepare(h)
                for size in (.01,.005,.0025):
                    h.call('structural.study.set',id=ids[key+'_study'],size=size);g=h.solve(ids[key+'_study']);row=dict(mesh_m=size,result=g,regions=e._regions(g,design,key=='lateral'),zones=h.data('structural.result.zones',id=g['id']));case['global_levels'].append(row);print(tag,'global',size,g['maximum_displacement_m'],g['maximum_von_mises_Pa'],flush=True);save()
                case['global_convergence']=h.data('structural.convergence',ids=[r['result']['id'] for r in case['global_levels']],threshold=.03)
                # Same Phase 20 cluster/eigenspace tracking, all low modes retained, four refinement levels.
                bkey='buckling_lateral' if key=='lateral' else 'buckling';e._configure(ids[bkey+'_study'],LEVELS['F3'],modes=4);configure_fixture(h,ids,design,bkey)
                v=h.call('verification.study.set',version=1,target=ids[bkey+'_study'],source='0',domain=0,kind=0,levels=3,metric=6,initial=.01,ratio=2,duration=1,absolute_tolerance=1e-9,relative_tolerance=.03,name=tag+' pad buckling')['result_id']
                try:case['buckling']=h.call('verification.study.run',id=v,timeout_s=240,_timeout=255)['data']
                except LabError as err:case['buckling']=dict(error=str(err),code=err.code)
                save()
            except (LabError,ValueError) as err:case['global_error']=str(err);save()
        # Bounded engineering investigation: retain unverified global status, never promote a certain displacement failure.
        rows=case['global_levels'];screen=bool(rows and (key=='lateral' or rows[-1]['regions']['section_displacement_m']<P.DELTA_MAX_M))
        case['promotion']=dict(investigation=screen,automatic_certification=False,reason='selected Phase 22 boundary investigation' if screen else 'obvious global displacement failure or missing global result')
        if screen:
          for zone in ('load','support'):
            if time.monotonic()>=deadline:break
            data=dict(levels=[]);case['local'][zone]=data
            try:
              with host_for(zone) as h:
                e=prepare(h);h.call('structural.study.set',id=ids[key+'_study'],size=.0025);g=h.solve(ids[key+'_study'])
                cached=case['global_levels'][-1]['result'];data['global_replay_relative_change']={name:abs(g[name]-cached[name])/max(abs(cached[name]),1e-30) for name in ('maximum_displacement_m','maximum_von_mises_Pa')}
                if max(data['global_replay_relative_change'].values())>1e-5:raise ValueError('changed global response invalidates reused evidence')
                local=h.call('structural.study.set',version=1,type=0,iterations=40000,modes=3,size=.008,minimum_size=1e-7,tolerance=1e-8,element_order=2,preconditioner=4,name=tag+' '+zone)['result_id']
                region=h.call('structural.region.set',study=local,part=ids['part'],material=ids['structural_material'],temperature=293.15)['result_id']
                begin,end=(.88,1) if zone=='load' else (0,.12)
                sub=h.call('structural.submodel.set',study=local,region=region,global_study=ids[key+'_study'],global_region=ids[key+'_region'],begin=begin,end=end,mapping_tolerance=1e-8,name=zone+' 30 mm span')['result_id']
                if zone=='load':
                    for spec in P.load_specs(ids['family'],design,key=='lateral'):
                        ref=(.25,spec['py'],spec['pz']);spec.update(px=.245,hx=.005+P.EPS_M)
                        load=h.call('structural.load.set',study=local,region=region,**spec)['result_id'];h.call('structural.boundary.set',source=load,kind=1,surface=0,ox=ref[0],oy=ref[1],oz=ref[2],zone=P.section_extent_m(design),provenance=MODEL)
                else:
                    bc=h.call('structural.bc.set',study=local,region=region,selector=4,axis=0,px=.005,hx=.005+P.EPS_M,hy=1,hz=1,mask=7,tolerance=1e-6)['result_id'];h.call('structural.boundary.set',source=bc,kind=6,zone=P.section_extent_m(design),provenance=MODEL)
                lo=[.24 if zone=='load' else .01,-1,-1];hi=[.2500001 if zone=='load' else .02,1,1]
                for size in (.012,.006,.003):
                    h.call('structural.study.set',id=local,size=size)
                    r=h.call('structural.submodel.solve',id=sub,**{'global':g['id']},compute='auto',timeout_s=118,_timeout=135)['data'];transfer=h.data('structural.submodel.result.inspect',id=r['id']);stress=h.data('structural.result.region',id=r['id'],lo=lo,hi=hi,axis=3,statistic=1)
                    data['levels'].append(dict(mesh_m=size,result=r,transfer=transfer,stress=stress));print(tag,zone,size,r['maximum_von_mises_Pa'],transfer['status'],flush=True);save()
                data['evidence']=h.data('structural.submodel.evidence',ids=[r['result']['id'] for r in data['levels']],lo=lo,hi=hi,metric=0,tolerance=.03)
            except (LabError,ValueError) as err:data['error']=str(err)
            save()
        case['certificate']=certificate('UNVERIFIED');save()
    save();print('Bounded Phase 22 recheck finished',report['elapsed_seconds'],flush=True)
if __name__=='__main__':main()
