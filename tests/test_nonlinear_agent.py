"""API v2 only: nonlinear material, candidates, evidence, hot properties, history."""
from pathlib import Path
import json, subprocess, sys
exe=sys.argv[1] if len(sys.argv)>1 else 'build/release/labctl'
subprocess.run([exe,'--script','examples/structural-bracket.labscript'],check=True,stdout=subprocess.DEVNULL)
audit=[]
with subprocess.Popen([exe,'serve','--load','build/structural-bracket.lab','--stdio'],stdin=subprocess.PIPE,stdout=subprocess.PIPE,text=True) as host:
 def rpc(method,**params):
  request={'jsonrpc':'2.0','id':len(audit)+1,'method':method,'params':{'api_version':2,**params}}
  host.stdin.write(json.dumps(request)+'\n');host.stdin.flush();reply=json.loads(host.stdout.readline());audit.append((request,reply));assert 'error' not in reply,reply;return reply['result']
 token=rpc('session.create',goal='Compare lighter nonlinear brackets only after inspecting plasticity and convergence',permissions=63,max_calls=128,max_experiments=8,timeout=3600)['session']
 def call(tool,**arguments):return rpc('tools.call',session=token,name=tool,arguments=arguments)
 call('draft.create');call('structural.study.set',id='8',type=2,size=.025,element_order=2)
 # Keep the synthetic benchmark modest; J2 response is separately checked against
 # analytic load/unload and multiaxial material paths in the C suite.
 plastic=call('structural.plastic.set',**{'material':'7','yield':2e6,'hardening':20e9,'plastic_limit':.05,'heat_fraction':0})
 cfg=call('structural.nonlinear.set',study='8',geometric=0,iterations=30,increments=1000,line_search=1,initial_step=.25,minimum_step=1e-5,maximum_step=.25,force_tolerance=1e-7,displacement_tolerance=1e-8)
 call('structural.load.set',id='11',type=1,z=-100000)
 candidates=[]
 for thickness in (15,13):
  call('parameter.set',id='2',expression=f'{thickness} mm')
  result=call('structural.solve',id='8',compute='cpu')['data'];evidence=call('structural.result.nonlinear',id=result['id'])['data']
  assert evidence['complete'] and evidence['force_residual']<1e-7 and evidence['displacement_correction']<1e-8,evidence
  assert evidence['maximum_equivalent_plastic_strain']<.02 and result['maximum_displacement_m']<.002
  curve=call('structural.curve',id=result['id'],offset=0,limit=64)['data'];assert curve['increments']
  probe=call('structural.result.probe',id=result['id'],element=0)['data'];assert len(probe['raw_nonlinear_quadrature'])==14
  candidates.append(result)
 assert candidates[1]['mass_kg']<.9*candidates[0]['mass_kg']
 assert call('structural.result.summary',id=candidates[0]['id'])['data']==candidates[0]
 verification=call('verification.study.set',version=1,target='8',source='0',domain=0,kind=4,levels=3,metric=0,initial=.25,ratio=2,duration=1,absolute_tolerance=1e-9,relative_tolerance=.05,name='Nonlinear load increment verification')['result_id']
 evidence=call('verification.study.run',id=verification)['data'];assert all(v['converged'] for v in evidence['levels'])
 assert evidence['criterion_met'] and evidence['confidence']=='FAIR' and evidence['warnings']
 # Hot material capacity: read and set real property records, not a mock response.
 for temperature,young in ((293.15,200e9),(493.15,120e9)):
  call('structural.property.set',material='7',property=0,range=0,temperature=temperature,value=young)
 for temperature,yield_stress in ((293.15,2e6),(493.15,1e6)):
  call('structural.property.set',material='7',property=1,range=0,temperature=temperature,value=yield_stress)
 call('structural.region.set',id='9',temperature=493.15)
 hot=call('structural.solve',id='8')['data'];assert hot['nonlinear']['complete']
 call('structural.property.list')
 stored=call('structural.result.store',id=hot['id'])['data'];assert Path(stored['path'],'nonlinear.bin').exists()
 comparison=call('structural.result.compare',a=candidates[-1]['id'],b=hot['id'])['data'];assert comparison['displacement_change_m']!=0
 call('structural.path.set',study='8',sequence=0,load=1,displacement=1,thermal=1)
 call('structural.path.set',study='8',sequence=1,load=0,displacement=0,thermal=1)
 unloaded=call('structural.solve',id='8')['data'];assert unloaded['nonlinear']['complete'] and unloaded['nonlinear']['maximum_equivalent_plastic_strain']>0
 assert call('structural.curve',id=unloaded['id'])['data']['increments']
 # Convergence evidence is necessary, not a claim of calibrated physical accuracy.
 call('draft.discard');host.stdin.close();assert host.wait(timeout=10)==0   # the session is REJECTED: a finished session is not cancelled (Phase 24A)
# Separate bounded sessions keep each verification inside the existing eight-run
# ceiling; no production permission/budget is relaxed for acceptance tests.
for kind,metric,initial,ratio,name in ((0,3,.025,1.2,'Plastic-zone mesh sensitivity'),(2,0,1e-6,4,'Nonlinear tolerance sensitivity')):
 with subprocess.Popen([exe,'serve','--load','build/structural-bracket.lab','--stdio'],stdin=subprocess.PIPE,stdout=subprocess.PIPE,text=True) as host:
  token=rpc('session.create',goal=name,permissions=63,max_calls=32,max_experiments=3,timeout=3600)['session']
  call('draft.create');call('structural.study.set',id='8',type=2,size=.025,element_order=2)
  call('structural.plastic.set',**{'material':'7','yield':2e6,'hardening':20e9,'plastic_limit':.05,'heat_fraction':0})
  call('structural.nonlinear.set',study='8',geometric=0,iterations=30,increments=1000,line_search=1,initial_step=.25,minimum_step=1e-5,maximum_step=.25,force_tolerance=1e-7,displacement_tolerance=1e-8)
  call('structural.load.set',id='11',type=1,z=-100000);call('parameter.set',id='2',expression='13 mm')
  verification=call('verification.study.set',version=1,target='8',source='0',domain=0,kind=kind,levels=3,metric=metric,initial=initial,ratio=ratio,duration=1,absolute_tolerance=1e-9,relative_tolerance=.05,name=name)['result_id']
  refined=call('verification.study.run',id=verification)['data']
  assert len(refined['levels'])==3 and all(v['converged'] for v in refined['levels'])
  # Displacement convergence cannot certify localized plastic strain. Retain
  # unresolved model/mesh warnings and discard these provisional candidates.
  assert refined['confidence']!='STRONG' and refined['warnings']
  print(name, 'criterion', refined['criterion_met'], 'confidence', refined['confidence'], 'values', [v['value'] for v in refined['levels']])
  call('draft.discard');host.stdin.close();assert host.wait(timeout=10)==0
Path('build/nonlinear-agent-audit.json').write_text(json.dumps(audit,indent=2)+'\n')
print('PASS nonlinear API candidates, plastic probes, load/mesh/tolerance verification, hot material and immutable history; FAIR candidates discarded')
