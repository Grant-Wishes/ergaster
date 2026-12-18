"""Public protocol: demand numerical evidence before accepting a lighter design."""
import json,subprocess,sys
from pathlib import Path
exe=sys.argv[1] if len(sys.argv)>1 else 'build/release/labctl'
subprocess.run([exe,'--script','examples/structural-bracket.labscript'],check=True,stdout=subprocess.DEVNULL)
audit=[]
with subprocess.Popen([exe,'serve','--load','build/structural-bracket.lab','--stdio'],stdin=subprocess.PIPE,stdout=subprocess.PIPE,text=True) as host:
 def rpc(method,**params):
  req={'jsonrpc':'2.0','id':len(audit)+1,'method':method,'params':{'api_version':2,**params}}
  host.stdin.write(json.dumps(req)+'\n');host.stdin.flush();r=json.loads(host.stdout.readline());audit.append((req,r));assert 'error' not in r,r;return r['result']
 token=rpc('session.create',goal='Reject under-resolved bracket evidence; verify before comparing lighter design',permissions=63,max_calls=64,max_experiments=8,timeout=600)['session']
 def call(tool,expected=None,**arguments):
  params=dict(session=token,name=tool,arguments=arguments)
  if expected is not None:params['expected_revision']=expected
  return rpc('tools.call',**params)
 assert rpc('tools.describe',name='verification.study.run')['permissions']
 call('draft.create')
 call('structural.study.set',id='8',size=.02,preconditioner=1)
 call('structural.load.set',id='11',type=1,z=-10000)
 definition=dict(version=1,target='8',source='0',domain=0,kind=0,levels=3,metric=0,initial=.02,ratio=2,duration=1,absolute_tolerance=1e-12,relative_tolerance=.025,name='Bracket displacement verification')
 study=call('verification.study.set',**definition)['result_id']
 coarse=call('verification.study.run',id=study)['data']
 assert coarse['relative_tolerance']==.025 and coarse['absolute_tolerance']==1e-12 and coarse['refinement_kind']==0
 assert not coarse['criterion_met'] and coarse['confidence'] in ('FAIR','POOR'),coarse
 # Use the quadratic formulation for the same design before changing geometry.
 call('structural.study.set',id='8',element_order=2)
 call('parameter.set',id='2',expression='13 mm')
 refined=call('verification.study.run',id=study)['data']
 assert refined['criterion_met'] and refined['confidence'] in ('GOOD','STRONG'),refined
 assert refined['levels'][-1]['value']<6e-6
 comparison=call('verification.result.compare',a=coarse['id'],b=refined['id'])['data']
 assert not comparison['equally_qualified'] and not comparison['same_definition']
 assert call('verification.result.inspect',id=coarse['id'])['data']==coarse
 path=call('verification.result.store',id=refined['id'])['data']['path'];assert Path(path,'evidence.bin').exists()
 committed=call('draft.commit');undone=call('project.undo',expected=committed['current_revision']);assert call('parameter.inspect',id='2')['data']['items'][0]['expression']=='15 mm'
 call('project.redo',expected=undone['current_revision']);call('project.save');host.stdin.close();assert host.wait(timeout=10)==0
Path('build/verification-agent-audit.json').write_text(json.dumps(audit,indent=2)+'\n')
print('PASS convergence-aware public Agent loop: coarse rejected, T10 refinement, lighter design, qualified comparison, immutable evidence, store, commit/undo/redo')
