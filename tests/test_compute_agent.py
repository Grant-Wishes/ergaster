"""Public protocol compute discovery, draft solve, provenance and verification."""
import json,subprocess,sys
from pathlib import Path
exe=sys.argv[1] if len(sys.argv)>1 else 'build/release/labctl'
require_cuda='--cuda' in sys.argv
subprocess.run([exe,'--script','examples/structural-bracket.labscript'],check=True,stdout=subprocess.DEVNULL)
audit=[]
with subprocess.Popen([exe,'serve','--load','build/structural-bracket.lab','--stdio'],stdin=subprocess.PIPE,stdout=subprocess.PIPE,text=True) as host:
 def rpc(method,allow_error=False,**params):
  request={'jsonrpc':'2.0','id':len(audit)+1,'method':method,'params':{'api_version':2,**params}}
  host.stdin.write(json.dumps(request)+'\n');host.stdin.flush();response=json.loads(host.stdout.readline());audit.append((request,response))
  if not allow_error:assert 'error' not in response,response
  return response if allow_error else response['result']
 token=rpc('session.create',goal='Select verified execution backend for bracket study',permissions=63,max_calls=64,max_experiments=8,timeout=600)['session']
 def call(tool,allow_error=False,**args):return rpc('tools.call',allow_error,session=token,name=tool,arguments=args)
 for name in ('compute.inspect','compute.inspect','compute.inspect','compute.backend.set'):
  assert rpc('tools.describe',name=name)['input_schema']['type']=='object'
 capability=call('compute.inspect')['data'];assert capability['cpu_available'] and capability['precision_bits']==64
 memory=capability['host_memory'];assert memory['solve_budget_bytes']>0 and memory['available_bytes']>0 and memory['solve_budget_source'] in ('fraction','environment','api')   # the budget a structural solve is admitted against (Phase 24A)
 if require_cuda:assert capability['cuda_available']
 invalid=call('compute.backend.set',True,compute='metal');assert 'error' in invalid
 before=call('project.inspect')['current_revision']
 if not capability['cuda_available']:
  unavailable=call('compute.backend.set',True,compute='cuda');assert unavailable['error']['data']['code']=='COMPUTE_BACKEND_UNAVAILABLE'
 selected='cuda' if require_cuda else 'cpu';result=call('compute.backend.set',compute=selected);assert result['current_revision']==before
 call('draft.create');call('structural.study.set',id='8',size=.02,element_order=2,preconditioner=1,iterations=30000)
 cpu=call('structural.solve',id='8',compute='cpu')['data'];chosen=call('structural.solve',id='8',compute=selected)['data']
 assert chosen['compute']['backend']==selected.upper() and chosen['compute']['precision_bits']==64
 assert abs(cpu['maximum_displacement_m']-chosen['maximum_displacement_m'])<1e-10
 path=call('structural.result.store',id=chosen['id'])['data']['path'];assert Path(path,'compute.bin').exists()
 v=call('verification.study.set',version=1,target='8',source='0',domain=0,kind=0,levels=3,metric=0,initial=.02,ratio=2,duration=1,absolute_tolerance=1e-12,relative_tolerance=.025,name='Backend refinement')['result_id']
 evidence=call('verification.study.run',id=v,compute=selected)['data'];assert evidence['compute']['backend']==selected.upper() and all(level['converged'] for level in evidence['levels'])
 assert evidence['criterion_met'] and not evidence['backend_equivalence']['measured']
 reference=call('verification.study.run',id=v,compute='cpu')['data']
 assert reference['extrapolation_available']==evidence['extrapolation_available']
 if reference['extrapolation_available']:
  assert abs(reference['observed_order']-evidence['observed_order'])<1e-5
  assert abs(reference['richardson_value']-evidence['richardson_value'])<1e-10
  assert abs(reference['GCI_absolute']-evidence['GCI_absolute'])<1e-10
 comparison=call('verification.result.compare',a=reference['id'],b=evidence['id'])['data'];assert comparison['same_engineering_design'] and comparison['equally_qualified']
 call('draft.discard');assert call('project.inspect')['current_revision']==before
 read_only=rpc('session.create',goal='Read capabilities only',permissions=1)['session']
 denied=rpc('tools.call',True,session=read_only,name='compute.backend.set',arguments={'compute':'cpu'});assert denied['error']['data']['code']=='PERMISSION_DENIED'
 host.stdin.close();assert host.wait(timeout=10)==0
Path('build/compute-agent-'+('cuda' if require_cuda else 'cpu')+'-audit.json').write_text(json.dumps(audit,indent=2)+'\n')
print('PASS public compute discovery, permissions, selection, solve, provenance, immutable verification and discard')
