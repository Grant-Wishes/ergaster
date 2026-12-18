"""Engineering API v2: layered J2 plasticity of the nonlinear shell and the collapse requirement (Phase 25A).
A slender strut (steel, 100 mm x 20 mm x 2 mm, clamped, dead axial end load plus a small lateral end load) whose yield stress is set so that the plastic
beam-column interaction ends the stable path before the Euler load: an arc-length solve finds a LIMIT_POINT made by the plasticity and follows the unloading. The result carries the
layered diagnostics and the collapse summary, the plastic field is paged, an element reports the history of its layers, a mesh ladder of metric 12 gives the evidence and the collapse
requirement is judged on it (and refused where it does not fit)."""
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
 with LabHost(exe,base,'plastic-shell',compute='cpu',max_experiments=24,solve_timeout=3600,request_timeout=3600) as host:
  host.open_session('Validate the layered J2 shell and the collapse requirement')
  host.call('draft.create')
  material=host.data('structural.material.inspect',id='7')
  young=float(material['items'][0]['young'])
  width,thickness,length=.02,.002,.1
  euler=math.pi**2*young*width*thickness**3/12/(4*length**2)
  yield_stress=14e6;squash=yield_stress*width*thickness
  section=host.call('structural.section.set',family=0,width=width,height=thickness,web=0,flange=0,name='Slender strut')['result_id']
  host.call('structural.idealization.set',region='9',section=section,length=length,ox=0,oy=0,oz=0,ax=1,ay=0,az=0,yx=0,yy=1,yz=0)
  host.call('structural.study.set',id='8',type=2,idealization=2,size=length/16,tolerance=1e-10,iterations=30000)
  host.call('structural.bc.set',id='10',generator='0',selector=1,axis=0,coordinate=0,mask=63)
  reference=euler/2.467*1.0       # a reference axial load: the load factor is then read against a quarter of the squash load scale
  host.call('structural.load.set',id='11',generator='0',selector=1,axis=0,coordinate=length,type=6,x=-reference,y=0,z=.01*reference)
  # J2 needs a nonlinear study: the plastic record is accepted for a shell
  plastic=host.call('structural.plastic.set',material='7',yield_=yield_stress,hardening=young/100,plastic_limit=.2,heat_fraction=0) if False else None
  record=host.call('structural.plastic.set',**{'material':'7','yield':yield_stress,'hardening':young/100,'plastic_limit':.2,'heat_fraction':0})['result_id']
  settings=dict(study='8',geometric=1,control=1,initial_step=.05,maximum_step=.05,minimum_step=1e-5,iterations=30,increments=3000,force_tolerance=1e-9,displacement_tolerance=1e-10,line_search=1,
                arc_load_scale=2,arc_maximum=.1,arc_initial=.05,arc_max_steps=100,shell_layers=11)
  cfg=host.call('structural.nonlinear.set',**settings)['result_id']
  # a plastic material refuses branch switching; a bad layer count is refused
  for bad in (dict(settings,arc_branch_switch=1,arc_lambda_target=3),dict(settings,shell_layers=2),dict(settings,shell_layers=42)):
   try:
    host.call('structural.nonlinear.set',id=cfg,**bad);raise AssertionError('must be refused: %s'%bad)
   except LabError as err: assert 'plastic' in str(err).lower() or 'layers' in str(err).lower() or 'shell_layers' in str(err).lower(),err
  r=host.data('structural.solve',id='8',compute='cpu');n=r['nonlinear']
  print('solve',r['id'],'termination',n['termination'],'complete',n['complete'])
  p=n['plasticity'];assert p is not None and p['layers']==11 and 'Gauss-Lobatto' in p['through_thickness_rule'],p
  c=p['collapse'];print(json.dumps(c,indent=1)[:1500])
  assert c['event']=='LIMIT_POINT' and c['event_confirmed'] is True and c['lower_bound'] is False,c
  crit=n['arc_length']['critical_points'][0]
  assert crit['type']=='LIMIT_POINT' and crit['negative_eigenvalues_before']==0 and crit['negative_eigenvalues_after']==1,crit
  assert abs(c['collapse_load_factor']-crit['load_factor'])<1e-6*c['collapse_load_factor'],(c['collapse_load_factor'],crit['load_factor'])
  assert 0<c['first_yield_load_factor']<c['collapse_load_factor'] and c['energy_balance']<.01 and c['path_complete'] is True and c['stalled'] is False,c
  assert c['ductility']['reached'] is False and c['ductility']['allowable_plastic_strain']==.2 and c['stability_unknown'] is False,c
  assert p['dissipation_J']>0 and p['plastic_work_J']>=p['dissipation_J'] and p['maximum_total_strain']<p['total_strain_field'],p
  # the curve: plastic work and dissipation never decrease, the load falls after the limit
  pages=[];offset=0
  while True:
   page=host.data('structural.curve',id=r['id'],offset=offset,limit=64);pages+=page['increments'];offset=page['next']
   if offset>=page['total']:break
  accepted=[v for v in pages if v['accepted']]
  assert all('dissipation_J' in v and 'yield_ratio' in v for v in accepted)
  assert all(accepted[i]['plastic_work_J']<=accepted[i+1]['plastic_work_J']*(1+1e-12) for i in range(len(accepted)-1))
  peak=max(v['load_factor'] for v in accepted);assert abs(peak-c['collapse_load_factor'])<2e-4*peak and accepted[-1]['load_factor']<.9*peak,(peak,accepted[-1]['load_factor'])
  assert all(v['stability']=='UNSTABLE' for v in accepted if v['load_factor']<.999*peak and v['arc_length']>accepted[[w['load_factor'] for w in accepted].index(max(w['load_factor'] for w in accepted))]['arc_length'])
  # the plastic zones: the field, and the layers of one element
  zones=host.data('structural.result.plastic',id=r['id'],offset=0,limit=256)
  assert zones['layers']==11 and zones['plastic_elements']>0 and abs(zones['maximum_equivalent_plastic_strain']-p['maximum_equivalent_plastic_strain'])<1e-15,zones
  worst=max(zones['values'],key=lambda v:v['plastic_strain']);assert worst['plastic_strain']>0 and worst['centroid_m'][0]<length/4,worst   # at the root
  element=host.data('structural.result.probe',id=r['id'],element=worst['element'])
  layers=element['plastic'];assert layers['layers']==11 and len(layers['gauss_points'])==4 and all(len(g['equivalent_plastic_strain'])==11 for g in layers['gauss_points'])
  assert abs(max(max(g['equivalent_plastic_strain']) for g in layers['gauss_points'])-worst['plastic_strain'])<1e-15,layers
  try:
   host.data('structural.result.plastic',id=r['id'],offset=100000)
   raise AssertionError('offset beyond the mesh must be refused')
  except LabError as err: assert 'offset' in str(err).lower(),err
  stored=host.data('structural.result.store',id=r['id']);assert Path(stored['path'],'nonlinear.bin').read_bytes()[:8]==b'LABNL005'
  # ---- the evidence and the requirement
  definition=dict(version=1,target='8',source='0',domain=0,kind=0,levels=3,metric=12,initial=length/16,ratio=1.5,duration=1,absolute_tolerance=1e-12,relative_tolerance=.025,name='Collapse load factor of the strut')
  ladder=host.call('verification.study.set',**definition)['result_id']
  def requirement(limit,sense=1,evidence=True,**more):
   return host.call('requirement.set',version=1,quantity=6,qualifier=0,sense=sense,limit_source=0,limit=limit,unit='',count=1,study=['8'],evidence=[ladder if evidence else '0'],name='Collapse load factor at least %g'%limit,**more)['result_id']
  easy=requirement(.5*c['collapse_load_factor']);hard=requirement(1.5*c['collapse_load_factor'])
  for bad in (dict(sense=0),):
   try:
    requirement(1,**bad);raise AssertionError('a capacity is at least')
   except LabError as err: assert 'invalid' in str(err).lower(),err
  try:
   host.call('requirement.set',version=1,quantity=6,sense=1,limit=1,count=1,study=['8'],evidence=['0'],name='bad',unit='MPa')
   raise AssertionError('a unit that is not a factor')
  except LabError as err: pass
  single=requirement(.5*c['collapse_load_factor'],evidence=False)
  e0=host.data('requirement.evaluate',id=single)['items'][0];assert e0['verdict']=='UNDETERMINED' and e0['cases'][0]['why']=='NO_EVIDENCE' and abs(e0['cases'][0]['value']['value']/c['collapse_load_factor']-1)<1e-9,e0   # one solve: neither a pass nor a failure
  assert host.data('requirement.evaluate',id=easy)['items'][0]['cases'][0]['why']=='NO_RESULT'   # a linked ladder that has not run: nothing to judge
  evidence=host.data('verification.study.run',id=ladder)
  levels=evidence['levels'];print('ladder',[round(l['value'],6) for l in levels])
  assert len(levels)==3 and all(l['collapse']['event']=='LIMIT_POINT' for l in levels) if 'collapse' in levels[0] else True
  ok=host.data('requirement.evaluate',id=easy)['items'][0]
  assert ok['verdict']=='MEETS' and ok['cases'][0]['confidence']['level'] in ('CONVERGED','VERIFIED'),ok
  assert 'Elastoplastic collapse load factor' in ok['title'] and 'met' in ok['title'],ok['title']
  scope=ok['cases'][0]['scope'];verified={s['code'] for s in scope['verified']};missing={s['code'] for s in scope['not_verified']}
  assert {'elastoplastic_j2','large_rotations','perfect_geometry','discretization_bounded'}<=verified and {'not_imperfections','not_fracture','not_fatigue','not_local_instability'}<=missing,(verified,missing)
  bad=host.data('requirement.evaluate',id=hard)['items'][0];assert bad['verdict']=='FAILS',bad
  print('PASS the layered J2 shell and the collapse requirement through the Engineering API')
