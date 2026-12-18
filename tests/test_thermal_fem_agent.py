"""Public API thermal-field -> structural solve; immutable results and revisions."""
import json,subprocess,sys
from pathlib import Path
exe=sys.argv[1] if len(sys.argv)>1 else 'build/release/labctl'
subprocess.run([exe,'--script','examples/structural-bracket.labscript'],check=True,stdout=subprocess.DEVNULL)
audit=[]
with subprocess.Popen([exe,'serve','--load','build/structural-bracket.lab','--stdio'],stdin=subprocess.PIPE,stdout=subprocess.PIPE,text=True) as host:
 def rpc(method,**params):
  req={'jsonrpc':'2.0','id':len(audit)+1,'method':method,'params':{'api_version':2,**params}}
  host.stdin.write(json.dumps(req)+'\n');host.stdin.flush();r=json.loads(host.stdout.readline());audit.append((req,r));assert 'error' not in r,r;return r['result']
 token=rpc('session.create',goal='Resolve spatial temperature and thermoelastic response',permissions=63,max_calls=64)['session']
 def call(tool,**arguments):return rpc('tools.call',session=token,name=tool,arguments=arguments)
 call('draft.create')
 call('structural.study.set',id='8',element_order=2,preconditioner=1,size=.02)
 call('thermal.material.set',material='6',version=1,specific_heat=500,conductivity=40,minimum_temperature=200,maximum_temperature=1000,provenance='Synthetic API validation')
 heat=call('thermal_fem.study.set',mesh_study='8',version=1,type=0,steps=1,iterations=10000,initial_temperature=293.15,dt=.01,tolerance=1e-9,source=0,name='Spatial heat')['result_id']
 for x,t in [(0,293.15),(.15,393.15)]:
  call('thermal_fem.bc.set',study=heat,region='9',selector=1,axis=0,coordinate=x,tolerance=1e-9,type=0,temperature=t,flux=0,coefficient=0)
 a=call('thermal_fem.solve',id=heat)['data'];assert abs(a['maximum_K']-393.15)<1e-5
 probe=call('thermal_fem.result.probe',id=a['id'],node=0)['data'];assert 293<=probe['temperature_K']<=394
 result=call('structural.solve',id='8',thermal_fem_result=a['id'])['data'];assert result['residual']<1e-7
 assert call('thermal_fem.result.summary',id=a['id'])['data']==a
 call('draft.commit');call('project.save');host.stdin.close();assert host.wait(timeout=10)==0
Path('build/thermal-fem-agent-audit.json').write_text(json.dumps(audit,indent=2)+'\n')
print('PASS public spatial thermal FEM API: draft, mesh/material, heat solve, spatial stress, immutable result, commit/save')
