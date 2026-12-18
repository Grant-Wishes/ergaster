"""Public Engineering API only: bounded motor cooling design + CFD snapshots."""
from pathlib import Path
import json,subprocess,sys,time
exe=sys.argv[1] if len(sys.argv)>1 else 'build/release/labctl'
subprocess.run([exe,'--script','examples/fluid-motor.labscript'],check=True,stdout=subprocess.DEVNULL)
audit=[]
with subprocess.Popen([exe,'serve','--load','build/fluid-motor.lab','--stdio'],stdin=subprocess.PIPE,stdout=subprocess.PIPE,text=True) as host:
 def rpc(method,**params):
  request={'jsonrpc':'2.0','id':len(audit)+1,'method':method,'params':{'api_version':2,**params}}
  host.stdin.write(json.dumps(request)+'\n');host.stdin.flush();r=json.loads(host.stdout.readline());audit.append({'request':request,'response':r});assert 'error' not in r,r;return r['result']
 assert rpc('api.info')['document_version']==20
 schema=rpc('tools.describe',name='fluid.component.set');assert 'diameter' in schema['input_schema']['properties']
 token=rpc('session.create',goal='Reduce winding temperature with an explicit pump-power tradeoff; compare three diameters',permissions=63,max_calls=512,max_steps=100000,max_experiments=8,timeout=1200)['session']
 def call(tool,expected=None,**args):
  params=dict(session=token,name=tool,arguments=args)
  if expected is not None:params['expected_revision']=expected
  return rpc('tools.call',**params)
 assert call('fluid.network.inspect')['data']['components']==3
 call('draft.create');call('thermal.connection.set',id='50',conductance=1)
 results=[]
 for diameter in [.002,.004,.006]:
  call('fluid.component.set',id='64',diameter=diameter)
  hydraulic=call('fluid.network.solve')['data'];assert hydraulic['residual']<1e-10
  run=call('experiment.create',stride=200)['result_id'];call('experiment.run',id=run,steps=20000)
  for _ in range(450):
   status=call('experiment.status',id=run)['data']
   if status['complete']:break
   time.sleep(2)  # Preserve the 512-call budget on instrumented hosts; do not busy-poll.
  else:raise AssertionError('coupled experiment timeout')
  assert status['status']=='OK',status
  channels=[]
  while True:
   page=call('experiment.channels',id=run,offset=len(channels),limit=64)['data'];channels+=page['items']
   if len(channels)>=page['total']:break
  def metric(source,kind):
   ch=next(c['channel'] for c in channels if c['source']==str(source) and c['kind']==kind)
   return call('experiment.measure',id=run,channel=ch)['data'],ch
  metrics={}
  for label,source,kind in [('winding',48,210),('case',49,210),('current',30,111),('speed',17,31),('cold_plate',61,311),('flow',64,320),('pump',63,325),('fluid_energy',0,302),('solid_energy',0,204)]:metrics[label],_=metric(source,kind)
  _,channel=metric(48,210)
  evaluated=call('candidate.evaluate',id=run,channel=channel,objective='minimize',peak_limit=296.706)['data'];assert evaluated['feasible']==(diameter==.006)
  print('diameter',diameter,json.dumps(metrics),flush=True);results.append((run,metrics,channel))
 a,b,c=results
 assert c[1]['winding']['final']<a[1]['winding']['final']-1e-4,results
 assert c[1]['pump']['final']>a[1]['pump']['final']
 assert abs(c[1]['fluid_energy']['final'])<1e-5
 assert call('experiment.measure',id=a[0],channel=a[2])['data']==a[1]['winding']
 comparison=call('experiment.compare',a=a[0],b=c[0],channel=a[2]);print('comparison',json.dumps(comparison),flush=True)
 call('transaction.validate');committed=call('draft.commit');assert call('fluid.component.inspect',id='64')['data']['items'][0]['diameter']==.006
 undone=call('project.undo',expected=committed['current_revision']);assert call('fluid.component.inspect',id='64')['data']['items'][0]['diameter']==.002
 call('project.redo',expected=undone['current_revision']);assert call('fluid.component.inspect',id='64')['data']['items'][0]['diameter']==.006
 # Same public interface creates/runs/probes two CFD candidates; no private hooks. The first session is APPLIED and finished (Phase 24A): the CFD candidates get their own session.
 token=rpc('session.create',goal='Two CFD candidates through the same public interface',permissions=63,max_calls=512,max_steps=100000,max_experiments=8,timeout=1200)['session']
 call('draft.create')
 medium=call('fluid.medium.set',id='0',version=1,density=1,viscosity=.1,specific_heat=1,conductivity=.01,temperature=300,name='API Couette medium',provenance='Synthetic validation')['result_id']
 study=call('fluid.study.set',id='0',medium=medium,obstacle='0',version=1,nx=8,ny=8,iterations=1000,x=0,y=0,z=0,width=1,height=1,depth=1,dt=.01,tolerance=1e-9,temperature=300,u=0,v=0,ax=0,ay=0,name='API Couette')['result_id']
 for face,kind,u in [(0,4,0),(1,4,0),(3,0,1)]:call('fluid.bc.set',id='0',study=study,thermal_node='0',face=face,type=kind,thermal=0,u=u,v=0,pressure=0,temperature=300,flux=0,coefficient=0)
 first=call('fluid.cfd.run',id=study,steps=1000)['data'];assert first['divergence_s_inv']<1e-8
 probe=call('fluid.result.probe',id=first['id'],i=4,j=4)['data'];assert .54<probe['u_m_s']<.58,probe
 call('fluid.study.set',id=study,nx=16,ny=16)
 second=call('fluid.cfd.run',id=study,steps=1000)['data'];assert second['grid_hash']!=first['grid_hash']
 assert call('fluid.result.summary',id=first['id'])['data']['stale']
 call('fluid.result.compare',a=first['id'],b=second['id'])
 call('draft.discard');host.stdin.close();assert host.wait(timeout=5)==0
Path('build/fluid-agent-audit.json').write_text(json.dumps(audit,indent=2)+'\n')
print('PASS public fluid agent: inspect, three cooling candidates, coupled measurements/comparison, draft commit/undo/redo, CFD remesh/results/probe')
