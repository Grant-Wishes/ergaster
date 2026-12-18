"""API v2 lower-dimensional workflow, section oracles and conservative gates."""
import sys
import tempfile
from pathlib import Path
ROOT=Path(__file__).resolve().parents[1]
sys.path.insert(0,str(ROOT/'tools/autodesign'))
from bootstrap import bootstrap
from evaluator import Evaluator, LEVELS
from labclient import LabHost, LabError
from certification import conservative
import problem as P
import theory
exe=sys.argv[1] if len(sys.argv)>1 else 'build/release/labctl'
(ROOT/'tmp').mkdir(exist_ok=True)
with tempfile.TemporaryDirectory(dir=ROOT/'tmp') as directory:
 for family in P.FAMILIES.values():
  ids,base=bootstrap(exe,family,Path(directory)/family.key)
  design=dict(W=40,H=30,tw=3,tf=3) if family.key=='box' else dict(bf=40 if family.key=='ibeam' else 30,H=40,tw=3,tf=3)
  with LabHost(exe,base,'reduced-agent',compute='cpu') as host:
   ev=Evaluator(host,ids);ev._set_parameters(design)
   cards={c['name']:c for c in host.data('model_cards.list')['items']}
   assert {'TimoshenkoBeam','MITC4Shell','LinearBuckling','ShellSurfaceStress','StructuralIdealization'} <= cards.keys()
   assert 'collapse' in cards['LinearBuckling']['validity']
   props=host.data('structural.section.properties',id=ids['section'])
   oracle=theory.section_properties(family.section(design))
   for field,ref,scale in [('area_m2','A_mm2',1e-6),('Iy_m4','Iy_mm4',1e-12),('Iz_m4','Iz_mm4',1e-12)]:
    assert abs(props[field]/(oracle[ref]*scale)-1)<1e-10,(family.key,field,props,oracle)
   expected_cy=oracle['cy_mm']*1e-3-(design['bf']*.0005 if family.key=='channel' else 0)
   assert abs(props['centroid_y_m']-expected_cy)<1e-12
   before=host.data('structural.section.inspect',id=ids['section'])
   try:host.call('structural.section.set',id=ids['section'],web_parameter='0',web=-.01)
   except LabError:pass
   else:raise AssertionError('negative thickness accepted')
   assert host.data('structural.section.inspect',id=ids['section'])==before
   a=ev._solve(ids['static_study'],LEVELS['F1'])
   b=ev._solve(ids['static_study'],LEVELS['F2'])
   comparison=host.data('structural.result.compare',a=a['id'],b=b['id'])
   assert comparison['same_CAD_material_section'] and comparison['equivalent_load_support_definition']
   assert not comparison['idealization_applicability_verified']
   changed=dict(design);changed['H']+=1;ev._set_parameters(changed)
   c=ev._solve(ids['static_study'],LEVELS['F2'])
   assert not host.data('structural.result.compare',a=b['id'],b=c['id'])['same_CAD_material_section']
   ev._configure(ids['modal_study'],LEVELS['F1'],modes=1)
   definition=host.call('verification.study.set',version=1,target=ids['modal_study'],source='0',domain=0,kind=0,levels=3,metric=2,initial=.05,ratio=2,duration=1,absolute_tolerance=1e-9,relative_tolerance=.03,name='Beam length refinement')
   refined=host.data('verification.study.run',id=definition['result_id'])
   assert refined['criterion_met'] and all(level['converged'] for level in refined['levels']),refined
   if family.key=='box':
    buckling=ev._solve(ids['buckling_study'],LEVELS['F2'],modes=1)
    modes=host.data('structural.mode.list',id=buckling['id'])
    assert modes['preload_residual']<=1e-8 and abs(modes['reference_resultant_N']-1000)<1e-8
    assert abs(modes['critical_resultant_N'][0]/(1000*modes['buckling_factors'][0])-1)<1e-12
   # Agent discards the candidate; immutable earlier results retain their definition.
   host.call('draft.discard')
   print('PASS API section oracle, invalid edit rollback, cross-model identity and draft discard',family.key)
assert conservative({'ok':True,'evidence':{'criterion_met':False,'levels':[]}},False)[0] is None
print('PASS current beam/shell Engineering API v2')
