"""Grouped Engineering API v2: bounded nonlinear shell configure/solve/evidence."""
import json,subprocess,sys,tempfile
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
 with LabHost(exe,base,'nonlinear-shell',compute='cpu') as host:
  host.open_session('Validate bounded nonlinear shell API')
  host.call('draft.create')
  section=host.call('structural.section.set',family=0,width=.01,height=.015,web=0,flange=0,name='API plate strip')['result_id']
  host.call('structural.idealization.set',region='9',section=section,length=.15,ox=0,oy=.005,oz=.0075,ax=1,ay=0,az=0,yx=0,yy=1,yz=0)
  host.call('structural.study.set',id='8',type=2,idealization=2,size=.03)
  host.call('structural.bc.set',id='10',generator='0',selector=1,axis=0,coordinate=0,mask=63)
  host.call('structural.load.set',id='11',generator='0',selector=1,axis=0,coordinate=.15,type=6,z=-50)
  cfg_id=host.call('structural.nonlinear.set',study='8',geometric=1,initial_step=.25,maximum_step=.25,minimum_step=1e-5,iterations=30,increments=1000,force_tolerance=1e-7,displacement_tolerance=1e-8,line_search=1)['result_id']
  cards={c['name'] for c in host.data('model_cards.list')['items']};assert 'CorotationalMITC4Shell' in cards
  r=host.data('structural.solve',id='8',compute='cpu');n=host.data('structural.result.nonlinear',id=r['id'])
  assert n['formulation_version']==1 and n['geometry']=='corotational MITC4 v1' and n['complete'],n
  assert n['force_residual']<1e-7 and n['displacement_correction']<1e-8,n
  energies=sum(n[k] for k in ('membrane_energy_J','bending_energy_J','shear_energy_J','drilling_energy_J'))
  assert abs(energies-r['strain_energy_J'])<1e-12
  curve=host.data('structural.curve',id=r['id'])['increments'];assert curve
  # Phase 23D-B: direct skyline LDLT with inertia is the default for shells; every accepted equilibrium is classified.
  st=n['stability']
  assert st['solver']=='direct_skyline_ldlt' and st['inertia_available'] and st['stability_verified'] and st['stable_path'],st
  assert st['summary']=='ALL_ACCEPTED_INCREMENTS_STABLE' and st['termination']=='COMPLETE' and st['critical_point'] is None and st['policy']=='stop_at_critical',st
  assert st['direct_profile_entries']>0 and st['direct_bytes']>0 and st['unstable_increments']==0 and st['unknown_increments']==0,st
  assert all(c['stability']=='STABLE' and c['negative_eigenvalues']==0 and c['minimum_scaled_pivot']>0 for c in curve if c['accepted']),curve
  assert r['complete'] is True and r['termination']=='COMPLETE',r
  nonlinear_settings=dict(id=cfg_id,study='8',geometric=1,initial_step=.25,maximum_step=.25,minimum_step=1e-5,iterations=30,increments=1000,force_tolerance=1e-7,displacement_tolerance=1e-8,line_search=1)
  host.call('structural.nonlinear.set',solver=2,**nonlinear_settings)
  iterative=host.data('structural.solve',id='8',compute='cpu')['nonlinear']['stability']
  assert iterative['solver']=='iterative_minres_ic0' and not iterative['inertia_available'] and not iterative['stability_verified'] and iterative['summary']=='UNVERIFIED',iterative
  assert iterative['unknown_increments']>0 and 'not available' in iterative['solver_note'],iterative
  it_id=host.data('structural.solve',id='8',compute='cpu')['id']
  assert all(c['stability']=='UNKNOWN' and c['negative_eigenvalues'] is None for c in host.data('structural.curve',id=it_id)['increments'] if c['accepted'])
  host.call('structural.nonlinear.set',solver=1,stability_policy=1,critical_tolerance=1e-4,direct_memory_mb=64,**nonlinear_settings)
  forced=host.data('structural.solve',id='8',compute='cpu')['nonlinear']['stability']
  assert forced['solver']=='direct_skyline_ldlt' and forced['solver_requested']=='direct_skyline_ldlt' and forced['policy']=='continue_flagged',forced
  tiny=dict(nonlinear_settings,direct_memory_mb=1)
  host.call('structural.nonlinear.set',solver=0,**tiny)  # budget large enough for this small plate
  for bad in (dict(solver=3),dict(stability_policy=2),dict(critical_tolerance=2.0)):
   try:host.call('structural.nonlinear.set',**dict(nonlinear_settings,**bad))
   except LabError as error:assert 'invalid nonlinear solver' in str(error),error
   else:raise AssertionError('invalid solver settings accepted: %s'%bad)
  host.call('structural.nonlinear.set',**nonlinear_settings)
  probe=host.data('structural.result.probe',id=r['id'],element=0)
  assert probe['stress_frame_configuration']=='current corotating'
  frame=[probe['stress_semantics'][key] for key in ('frame_x','frame_y','frame_normal')]
  assert abs(frame[0][2])>1e-10,frame
  for i in range(3):
   for j in range(3):assert abs(sum(x*y for x,y in zip(frame[i],frame[j]))-(i==j))<1e-12
  node=host.data('structural.result.probe',id=r['id'],node=0)
  assert 'rotation_vector_conjugate_reaction_Nm' in node
  try:host.call('structural.result.probe',id=r['id'],element=0,recovered=True)
  except LabError as error:assert 'current-frame' in str(error),error
  else:raise AssertionError('unvalidated nonlinear tensor recovery accepted')
  stored=host.data('structural.result.store',id=r['id']);assert Path(stored['path'],'nonlinear.bin').read_bytes()[:8]==b'LABNL005'
  response=[]
  for kind,traction,pressure in ((1,-100,0),(2,0,100),(3,-100/(7800*.015),0)):
   host.call('structural.load.set',id='11',selector=2,type=kind,z=traction,pressure=pressure)
   value=host.data('structural.solve',id='8',compute='cpu')
   assert value['nonlinear']['complete'];response.append(value['maximum_displacement_m'])
  assert max(response)/min(response)-1<1e-9,response
  print('PASS reference pressure / distributed traction / gravity equivalence',response)
  host.call('structural.plastic.set',material='7',**{'yield':250e6,'hardening':1e9,'plastic_limit':.1,'heat_fraction':0})   # Phase 25A: the shell has layered J2, the record is accepted (what stays refused is in test_nonlinear_shell_failures and test_plastic_shell_agent)
  assert host.data('structural.result.nonlinear',id=r['id'])==n
  host.call('draft.discard')
  print(json.dumps(dict(formulation=n['geometry'],steps=n['accepted'],residual=n['force_residual'],energy=energies)))
print('PASS nonlinear shell Engineering API v2, immutable evidence, storage, plastic material record accepted')
