"""API v2 remote-boundary/local-result lifecycle, including stale parent rejection."""
import sys, tempfile
from pathlib import Path
sys.path.insert(0, str(Path(__file__).resolve().parents[1] / 'tools/autodesign'))
from bootstrap import bootstrap
from labclient import LabHost, LabError
from evaluator import Evaluator, LEVELS
from local_verification import configure_fixture
import problem as P
exe=str(Path(sys.argv[1]).resolve())
with tempfile.TemporaryDirectory(prefix='phase22-api-',dir='tmp') as directory:
    ids,base=bootstrap(exe,P.BOX,Path(directory))
    with LabHost(exe,base) as h:
        e=Evaluator(h,ids);design=dict(W=40,H=30,tw=3,tf=3);e._set_parameters(design)
        e._configure(ids['static_study'],LEVELS['F2']);configure_fixture(h,ids,design,'static')
        g=h.solve(ids['static_study']);assert h.data('structural.result.zones',id=g['id'])['load_zone_gate']=='LOAD_ZONE_UNVERIFIED'
        for b in h.data('structural.boundary.list')['items']:
            v=h.data('structural.boundary.resultants',id=g['id'],boundary=b['id']);assert v['force_error']<1e-10 and v['moment_error']<1e-10
            if b['kind']>=3:
                reactions=h.data('structural.boundary.reactions',id=g['id'],boundary=b['id'],limit=3);assert reactions['total']>3 and len(reactions['items'])==3
        local=h.call('structural.study.set',version=1,iterations=40000,modes=3,element_order=2,size=.01,minimum_size=1e-7,tolerance=1e-8,preconditioner=4,name='Local API study')['result_id']
        region=h.call('structural.region.set',study=local,part=ids['part'],material=ids['structural_material'],temperature=293.15)['result_id']
        sub=h.call('structural.submodel.set',study=local,region=region,global_study=ids['static_study'],global_region=ids['static_region'],begin=.4,end=.6,mapping_tolerance=1e-8,name='API central span')['result_id']
        r=h.call('structural.submodel.solve',id=sub,**{'global':g['id']},timeout_s=90)['data']
        v=h.data('structural.submodel.result.inspect',id=r['id']);assert v['mapped_nodes']>0 and not v['certified']
        assert v['diagnostic_status'] in ('JUNCTION_MAPPING_UNVERIFIED','JUNCTION_PROJECTION_UNVERIFIED','TRANSFER_EQUILIBRIUM_FAILED','CUT_LOCATION_SENSITIVE','LOCAL_REFINEMENT_UNVERIFIED')
        assert 'cut_quality' in v and 'error_budget' in v
        runs=[r['id']]
        for size in (.008,.006):
            h.call('structural.study.set',id=local,size=size)
            r=h.call('structural.submodel.solve',id=sub,**{'global':g['id']},timeout_s=90)['data'];runs.append(r['id'])
        evidence=h.data('structural.submodel.evidence',ids=runs,lo=[.11,-1,-1],hi=[.14,1,1],metric=0,tolerance=.03)
        assert evidence['transfer']['global_study']==ids['static_study'] and len(evidence['levels'])==3 and evidence['metric']==0
        h.call('structural.submodel.set',id=sub,end=.7)
        assert h.data('structural.submodel.result.inspect',id=r['id'])['status']=='SUBMODEL_STALE'
        h.call('structural.submodel.set',id=sub,end=.6)
        h.call('structural.load.set',id=ids['static_loads'][0],z=-501)
        assert h.data('structural.submodel.result.inspect',id=r['id'])['status']=='SUBMODEL_STALE'
        try:h.call('structural.submodel.solve',id=sub,**{'global':g['id']})
        except LabError as err:assert 'SUBMODEL_STALE' in str(err)
        else:raise AssertionError('stale parent accepted')
print('Phase 22 boundary/submodel API: PASS')
