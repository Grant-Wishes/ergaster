"""Engineering API v2: arc-length path following of a nonlinear shell (Phase 23H).
A slender perfect cantilever strip under a dead axial force: the fundamental path crosses a SIMPLE_BIFURCATION at the Euler load,
the secondary branch is followed on request, the critical mode is retrievable, partial paths are published with their cause and the
settings that arc_length control does not support are refused with a clear error."""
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
 with LabHost(exe,base,'arc-length',compute='cpu') as host:
  host.open_session('Validate arc-length path following')
  host.call('draft.create')
  material=host.data('structural.material.inspect',id='7')
  young=float(material['items'][0]['young'])
  width,thickness,length=.02,.002,1.0
  euler=math.pi**2*young*width*thickness**3/12/(4*length**2)
  section=host.call('structural.section.set',family=0,width=width,height=thickness,web=0,flange=0,name='Slender strip')['result_id']
  host.call('structural.idealization.set',region='9',section=section,length=length,ox=0,oy=0,oz=0,ax=1,ay=0,az=0,yx=0,yy=1,yz=0)
  host.call('structural.study.set',id='8',type=2,idealization=2,size=.0625)
  host.call('structural.bc.set',id='10',generator='0',selector=1,axis=0,coordinate=0,mask=63)
  reference=1.0*euler
  host.call('structural.load.set',id='11',generator='0',selector=1,axis=0,coordinate=length,type=6,x=-reference,y=0,z=0)
  base_settings=dict(study='8',geometric=1,initial_step=.05,maximum_step=.05,minimum_step=1e-5,iterations=30,increments=1000,force_tolerance=1e-7,displacement_tolerance=1e-8,line_search=1)
  arc=dict(base_settings,control=1,arc_lambda_target=1.3,arc_branch_switch=1)
  cfg=host.call('structural.nonlinear.set',**arc)['result_id']
  r=host.data('structural.solve',id='8',compute='cpu');n=r['nonlinear']
  assert r['complete'] is True and r['termination']=='LAMBDA_TARGET' and n['control']=='arc_length',r
  a=n['arc_length'];assert a['final_branch']==1 and a['critical_point_count']==1 and a['load_scale']==1.3,a
  c=a['critical_points'][0]
  print('critical load %.6f x Euler (%s), rho %.2e, tests agree %s'%(c['load_factor'],c['type'],c['tests']['algebraic']['rho_lower'],c['tests_agree']))
  assert c['type']=='SIMPLE_BIFURCATION' and c['tests_agree'] and c['negative_eigenvalues_before']==0 and c['negative_eigenvalues_after']==1,c
  assert abs(c['load_factor']/1.0-1)<.02,c['load_factor']
  assert c['tests']['geometric']['sign_change_of_dlambda_ds'] is False and c['tests']['algebraic']['rho_lower']<1e-6 and c['localization']['tolerance_met'],c
  assert c['eigenvalues']['near_degenerate'] is False and c['mode']['stored'] is True,c
  assert [b['status'] for b in a['branches']]==['OK','OK'] and a['branches'][1]['role']=='secondary along +mode',a['branches']
  assert a['branches'][1]['switch']['negative_eigenvalues_observed']==0,a['branches'][1]
  stab=n['stability'];assert stab['critical_point']['nature']=='SIMPLE_BIFURCATION' and stab['solver']=='direct_skyline_ldlt',stab
  # the curve: both branches, the fundamental beyond the bifurcation UNSTABLE, the secondary STABLE, the final state exactly at the target
  pages=[];offset=0
  while True:
   page=host.data('structural.curve',id=r['id'],offset=offset,limit=64);pages+=page['increments'];offset=page['next']
   if offset>=page['total']:break
  accepted=[v for v in pages if v['accepted']]
  assert any(v['branch']==0 for v in accepted) and any(v['branch']==1 for v in accepted),accepted[:3]
  assert all(v['stability']=='STABLE' and v['negative_eigenvalues']==0 for v in accepted if v['branch']==1),'secondary branch must be stable'
  beyond=[v for v in accepted if v['branch']==0 and v['load_factor']>c['load_factor_upper']]
  assert beyond and all(v['stability']=='UNSTABLE' and v['negative_eigenvalues']==1 for v in beyond),'fundamental path beyond the bifurcation'
  assert abs(accepted[-1]['load_factor']-1.3)<1e-9 and all('arc_length' in v and 'dlambda_ds' in v and 'bordered_sign' in v for v in accepted)
  assert all(accepted[i]['arc_length']<accepted[i+1]['arc_length'] for i in range(len(accepted)-1) if accepted[i]['branch']==accepted[i+1]['branch'])
  # the stored critical mode: unit norm in the scaled metric, six values per node
  mode=host.data('structural.result.critical_mode',id=r['id'],index=0,offset=0,limit=256)
  assert mode['type']=='SIMPLE_BIFURCATION' and mode['nodes']>10 and len(mode['values'])==min(256,mode['nodes']) and all(len(v['u'])==6 for v in mode['values']),mode['nodes']
  try:
   host.data('structural.result.critical_mode',id=r['id'],index=7)
   raise AssertionError('index out of range must be refused')
  except LabError as err: assert 'index' in str(err).lower(),err
  stored=host.data('structural.result.store',id=r['id']);assert Path(stored['path'],'nonlinear.bin').read_bytes()[:8]==b'LABNL005'
  # NumericalEvidence of the path-following: sensitivity of the critical load to the arc length (verification kind 4 with arc_length control, metric 11)
  host.call('structural.nonlinear.set',id=cfg,**dict(arc,arc_branch_switch=0))
  study=host.call('verification.study.set',version=1,target='8',source='0',domain=0,kind=4,levels=3,metric=11,axis=0,initial=.2,ratio=2,duration=1,absolute_tolerance=1e-9,relative_tolerance=.01,name='Arc length sensitivity')['result_id']
  evidence=host.data('verification.study.run',id=study)
  values=[level['value'] for level in evidence['levels']]
  print('critical load factor at arc lengths 0.2, 0.1, 0.05:',values,'confidence',evidence['confidence'])
  assert len(values)==3 and all(abs(v/values[-1]-1)<1e-3 for v in values),values
  assert evidence['termination']=='COMPLETE' and evidence['path_complete'] is True and all(level['termination']=='LAMBDA_TARGET' for level in evidence['stability_evidence']['levels']),evidence['stability_evidence']
  assert all(level['stability']=='STABLE' for level in evidence['stability_evidence']['levels']),evidence['stability_evidence']
  host.call('draft.commit');host.open_session('Validate the surfaces of a partial arc-length path');host.call('draft.create')   # a fresh experiment budget
  # Phase 23H-close: a path that stops by a REQUESTED criterion and is stable is a stable complete path; one that is partial claims nothing, on every surface.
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
  host.call('structural.nonlinear.set',id=cfg,**dict(arc,arc_lambda_target=.5,arc_branch_switch=0))
  w=host.data('structural.solve',id='8',compute='cpu');ws=w['nonlinear']['stability']
  assert w['complete'] is True and w['termination']=='LAMBDA_TARGET' and ws['stable_path'] is True and ws['summary']=='ALL_ACCEPTED_INCREMENTS_STABLE' and w['nonlinear']['arc_length']['critical_point_count']==0,(w['termination'],ws)
  # a partial path: the attempted-increment capacity ends the run with a valid partial path, published with its cause
  host.call('structural.nonlinear.set',id=cfg,**dict(arc,increments=5,arc_branch_switch=0,arc_lambda_target=3.0))
  p=host.data('structural.solve',id='8',compute='cpu')
  summary=host.data('structural.result.summary',id=p['id']);nonlinear=host.data('structural.result.nonlinear',id=p['id'])
  for name,view in (('solve',p),('summary',summary),('result.nonlinear',nonlinear),('result.nonlinear.stability',nonlinear['stability'])):
   assert view['termination']=='ARC_CAPACITY',(name,view['termination'])
  assert p['complete'] is False and summary['complete'] is False and nonlinear['complete'] is False,'a partial path is not complete'
  assert nonlinear['stability']['stable_path'] is False and nonlinear['stability']['summary']=='PARTIAL_PATH',nonlinear['stability']
  for name,view in (('solve',p),('summary',summary),('result.nonlinear',nonlinear)):
   assert not claims(view),(name,claims(view))
  stored=host.data('structural.result.store',id=p['id']);assert Path(stored['path'],'nonlinear.bin').read_bytes()[:8]==b'LABNL005'
  # NumericalEvidence of levels that all end on a partial path: the termination is named at the top, never mistaken for a critical point or for a complete path
  study=host.call('verification.study.set',version=1,target='8',source='0',domain=0,kind=4,levels=3,metric=0,initial=.2,ratio=2,duration=1,absolute_tolerance=1e-9,relative_tolerance=.01,name='Partial path levels')['result_id']
  evidence=host.data('verification.study.run',id=study)
  assert evidence['termination']=='ARC_CAPACITY' and evidence['path_complete'] is False and evidence['evidence_verified'] is False,evidence
  assert evidence['confidence']=='POOR' and any(w.startswith('PARTIAL_PATH') for w in evidence['warnings']) and not any(w.startswith('CRITICAL_POINT') for w in evidence['warnings']),evidence['warnings']
  levels=evidence['stability_evidence']['levels']
  assert all(level['termination']=='ARC_CAPACITY' for level in levels) and evidence['stability_evidence']['partial_path_levels']==3 and evidence['stability_evidence']['critical_point_levels']==0,evidence['stability_evidence']
  assert not claims({key:value for key,value in evidence.items() if key not in ('levels','mode_tracking')}),claims(evidence)
  stored_evidence=host.data('verification.result.store',id=evidence['id']);assert (Path(stored_evidence['path'])/'evidence.bin').exists(),'the evidence of a partial path is stored with its termination code'
  # refusals: arc settings under path control, the iterative solver, no termination criterion, an invalid arc length, a structural.path in an arc-length study
  for bad,expect in ((dict(arc,solver=2),'direct LDLT'),(dict(arc,arc_lambda_target=0,arc_max_steps=0),'termination criterion'),(dict(base_settings,control=0,arc_initial=.1),'control is structural.path'),(dict(arc,arc_minimum=.5),'arc length')):
   try:
    host.call('structural.nonlinear.set',id=cfg,**bad);raise AssertionError('must be refused: '+str(bad))
   except LabError as err: assert expect in str(err) or expect in json.dumps(getattr(err,'data',{})),(bad,err)
  host.call('structural.nonlinear.set',id=cfg,**dict(arc,arc_branch_switch=0))
  try:
   host.call('structural.path.set',study='8',sequence=0,load=1,displacement=1,thermal=1);raise AssertionError('a structural.path must be refused under arc_length control')
  except LabError as err: assert 'structural.path' in str(err) or 'structural.path' in json.dumps(getattr(err,'data',{})),err
  host.call('draft.discard')
print('PASS arc-length API: bifurcation classified, secondary branch stable, critical mode, partial path with cause, refusals')
