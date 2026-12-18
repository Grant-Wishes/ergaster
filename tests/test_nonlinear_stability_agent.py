"""Engineering API v2: stability evidence of a load-controlled nonlinear shell column.
A slender perfect cantilever strip loaded by a dead axial force beyond its Euler load: the solve must not report a
converged load path. stop_at_critical returns the last stable equilibrium with the inertia-change bracket;
continue_flagged completes the path with every increment beyond the bracket marked UNSTABLE."""
import json,math,subprocess,sys,tempfile
from pathlib import Path
ROOT=Path(__file__).resolve().parents[1]
sys.path.insert(0,str(ROOT/'tools/autodesign'))
from labclient import LabHost,LabError
exe=sys.argv[1] if len(sys.argv)>1 else 'build/release/labctl'
(ROOT/'tmp').mkdir(exist_ok=True)
with tempfile.TemporaryDirectory(dir=ROOT/'tmp') as temp:
 base=Path(temp)/'project';script=Path(temp)/'fixture.labscript'
 lines=[line for line in (ROOT/'examples/structural-bracket.labscript').read_text().splitlines() if not line.startswith('save ')]
 script.write_text('\n'.join(lines)+'\nsave '+json.dumps(str(base))+'\n')
 subprocess.run([exe,'--script',str(script)],check=True,stdout=subprocess.DEVNULL)
 with LabHost(exe,base,'nonlinear-stability',compute='cpu') as host:
  host.open_session('Validate nonlinear shell stability evidence')
  host.call('draft.create')
  material=host.data('structural.material.inspect',id='7')
  young=float(material['items'][0]['young'])
  width,thickness,length=.02,.002,1.0
  euler=math.pi**2*young*width*thickness**3/12/(4*length**2)
  section=host.call('structural.section.set',family=0,width=width,height=thickness,web=0,flange=0,name='Slender strip')['result_id']
  host.call('structural.idealization.set',region='9',section=section,length=length,ox=0,oy=0,oz=0,ax=1,ay=0,az=0,yx=0,yy=1,yz=0)
  host.call('structural.study.set',id='8',type=2,idealization=2,size=.025)
  host.call('structural.bc.set',id='10',generator='0',selector=1,axis=0,coordinate=0,mask=63)
  reference=1.3*euler
  host.call('structural.load.set',id='11',generator='0',selector=1,axis=0,coordinate=length,type=6,x=-reference,y=0,z=0)
  settings=dict(study='8',geometric=1,initial_step=.05,maximum_step=.05,minimum_step=1e-5,iterations=30,increments=1000,force_tolerance=1e-7,displacement_tolerance=1e-8,line_search=1)
  cfg=host.call('structural.nonlinear.set',**settings)['result_id']
  # stop_at_critical (default): not a converged path, a bracket of the inertia change, the last stable equilibrium.
  r=host.data('structural.solve',id='8',compute='cpu');n=r['nonlinear'];st=n['stability']
  assert r['complete'] is False and r['termination']=='CRITICAL_POINT' and n['complete'] is False,r
  assert st['summary']=='STOPPED_AT_CRITICAL_POINT' and not st['stable_path'] and st['stability_verified'] and st['termination']=='CRITICAL_POINT',st
  assert st['inertia_changes']==1,st
  c=st['critical_point'];assert c['kind']=='inertia_change' and 'not classified' in c['nature'],c
  assert c['negative_eigenvalues_lower']==0 and c['negative_eigenvalues_upper']==1 and c['tolerance_met'] and c['unconverged_probes']==0,c
  lo,hi=c['load_factor_lower'],c['load_factor_upper'];critical=reference*(lo+hi)/2
  print('critical axial load bracket [%.4f, %.4f] N, Euler %.4f N, deviation %.3f %%'%(reference*lo,reference*hi,euler,100*(critical/euler-1)))
  assert reference*lo<=euler*1.01 and reference*hi>=euler*0.99 and abs(critical/euler-1)<.01,(critical,euler)
  # Phase 23E-0: the outcome cannot be mistaken for a converged or complete run, on any surface.
  summary=host.data('structural.result.summary',id=r['id']);nonlinear=host.data('structural.result.nonlinear',id=r['id'])
  for name,view in (('solve',r),('summary',summary),('result.nonlinear',nonlinear),('result.nonlinear.stability',nonlinear['stability'])):
   assert view['termination']=='CRITICAL_POINT',(name,view['termination'])
  def claims(value,path=''):
   """Every key that would mean converged / ok / complete / verified, wherever it sits in a response."""
   found=[]
   if isinstance(value,dict):
    for key,item in value.items():
     if key in ('complete','converged','ok','model_verified','evidence_verified','path_complete','stable_path') and item is True: found.append(path+'/'+key)
     found+=claims(item,path+'/'+key)
   elif isinstance(value,list):
    for index,item in enumerate(value): found+=claims(item,path+'/'+str(index))
   return found
  for name,view in (('solve',r),('summary',summary),('result.nonlinear',nonlinear)):
   assert not claims(view),(name,claims(view))
  # NumericalEvidence of a load-step study whose every level stops at the critical point: CRITICAL_POINT at the top level, never verified.
  study=host.call('verification.study.set',version=1,target='8',source='0',domain=0,kind=4,levels=3,metric=0,initial=.1,ratio=2,duration=1,absolute_tolerance=1e-9,relative_tolerance=.05,name='Critical-point load-step levels')['result_id']
  evidence=host.data('verification.study.run',id=study)
  assert evidence['termination']=='CRITICAL_POINT' and evidence['path_complete'] is False and evidence['evidence_verified'] is False,evidence
  assert evidence['confidence']=='POOR' and any(w.startswith('CRITICAL_POINT') for w in evidence['warnings']),evidence
  assert all(level['termination']=='CRITICAL_POINT' for level in evidence['stability_evidence']['levels']) and evidence['stability_evidence']['critical_point_levels']==3,evidence['stability_evidence']
  # (mode_tracking.cluster.complete is the completeness of an eigen-spectrum, trivially true for a stress/displacement study.)
  assert not claims({key:value for key,value in evidence.items() if key not in ('levels','mode_tracking')}),claims(evidence)
  curve=host.data('structural.curve',id=r['id'])['increments']
  accepted=[v for v in curve if v['accepted']];assert accepted and max(v['load_factor'] for v in accepted)<=lo+1e-12
  assert all(v['stability']=='STABLE' and v['negative_eigenvalues']==0 for v in accepted)
  stored=host.data('structural.result.store',id=r['id']);assert Path(stored['path'],'nonlinear.bin').read_bytes()[:8]==b'LABNL005'
  # continue_flagged: the same bracket, the path completes, every increment beyond it is UNSTABLE with one negative eigenvalue.
  host.call('structural.nonlinear.set',id=cfg,stability_policy=1,**settings)
  f=host.data('structural.solve',id='8',compute='cpu');fs=f['nonlinear']['stability']
  assert f['complete'] is True and f['termination']=='COMPLETE' and fs['summary']=='UNSTABLE_INCREMENTS_PRESENT' and not fs['stable_path'],fs
  assert fs['inertia_changes']==1,fs
  fc=fs['critical_point'];assert abs(fc['load_factor_lower']-lo)<1e-12 and abs(fc['load_factor_upper']-hi)<1e-12,fc
  beyond=[v for v in host.data('structural.curve',id=f['id'])['increments'] if v['accepted'] and v['load_factor']>hi-1e-12]
  assert beyond and all(v['stability']=='UNSTABLE' and v['negative_eigenvalues']==1 for v in beyond) and fs['unstable_increments']==len(beyond),(len(beyond),fs)
  # An explicitly requested iterative solver cannot classify anything: the result says so.
  host.call('structural.nonlinear.set',id=cfg,solver=2,**settings)
  it=host.data('structural.solve',id='8',compute='cpu')['nonlinear']['stability']
  assert it['summary']=='UNVERIFIED' and not it['stability_verified'] and not it['inertia_available'] and it['critical_point'] is None,it
  # STEP_TOO_SMALL is an ending without a result: it names itself in the error, publishes nothing, claims nothing and says it is not a capacity.
  published=len(host.data('structural.result.list')['items'])
  host.call('structural.nonlinear.set',id=cfg,**dict(settings,iterations=2,initial_step=.5,maximum_step=.5,minimum_step=.3,force_tolerance=1e-12,displacement_tolerance=1e-12))
  try:
   host.data('structural.solve',id='8',compute='cpu');raise AssertionError('the run must not reach its target')
  except LabError as err:
   assert err.code=='NONLINEAR_STEP_TOO_SMALL' and err.data['termination']=='STEP_TOO_SMALL' and err.data['complete'] is False and err.data['result'] is None,err.data
   assert 'not an estimate of the capacity' in err.data['hint'] and not claims({key:value for key,value in err.data.items()}),err.data
  assert len(host.data('structural.result.list')['items'])==published
  host.call('draft.discard')
print('PASS nonlinear shell stability API: critical point bracket, stable partial result, flagged continuation, unverified iterative path')
