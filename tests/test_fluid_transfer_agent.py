"""One-way CFD -> T10 and thermal FEM via the current Engineering API only."""
import json, os, shutil, subprocess, sys, time
from pathlib import Path
exe=sys.argv[1] if len(sys.argv)>1 else 'build/release/labctl'
project=Path(f'build/fluid-transfer-agent-{os.getpid()}.lab')
shutil.copytree('examples/cfd-wall-transfer.lab',project)
audit=[]
with subprocess.Popen([exe,'serve','--load',str(project),'--stdio'],stdin=subprocess.PIPE,stdout=subprocess.PIPE,text=True) as host:
 def rpc(method,**params):
  request={'jsonrpc':'2.0','id':len(audit)+1,'method':method,'params':{'api_version':2,**params}}
  host.stdin.write(json.dumps(request)+'\n');host.stdin.flush();response=json.loads(host.stdout.readline());audit.append({'request':request,'response':response});assert 'error' not in response,response;return response['result']
 session=rpc('session.create',goal='Verify a CAD wall under CFD-derived load and preserve source evidence.',permissions=63,max_steps=1000,max_experiments=4,timeout=1800)['session']
 def call(name,**arguments):return rpc('tools.call',session=session,name=name,arguments=arguments)
 source=call('fluid.cfd.run',id='14',steps=12)['data']
 print('source',source,flush=True)
 assert source['pressure_residual']<1e-9 and source['divergence_s_inv']<1e-8
 wall=call('fluid.result.wall_thermal',id=source['id'],face=5,reference_temperature_K=310,reference_length_m=.1,reference_speed_m_s=1)['data']
 assert wall['coefficient_defined'] and abs(wall['Nu']-7.99969280811)<1e-7 and wall['Pr']==100
 preview=call('fluid.interface.preview',id=source['id'],interface='21')['data']['transfer']
 assert abs(preview['force_N'][2]-100)<1e-6 and preview['force_mapping_error_N']<1e-10
 transfer=call('fluid.interface.transfer',id=source['id'],interface='21')['data']
 structural=call('structural.result.summary',id=transfer['result'])['data']
 assert structural['equilibrium']<1e-8 and .00009<structural['maximum_displacement_m']<.00012
 assert structural['fluid_source']['grid_hash']==source['grid_hash']
 thermal=call('fluid.interface.transfer',id=source['id'],interface='22')['data']
 heat=call('thermal_fem.result.summary',id=thermal['result'])['data']
 assert heat['balance']<1e-7 and 307.9<heat['maximum_K']<308.2
 assert abs(heat['fluid_source']['heat_W']-7.99969280811)<1e-7
 print('mapped',preview,'structural',structural['maximum_displacement_m'],'thermal',heat['maximum_K'])
 host.stdin.close();assert host.wait(timeout=10)==0
Path('build/fluid-transfer-agent.json').write_text(json.dumps(audit,indent=2)+'\n')
print('PASS API v2 one-way CFD traction/heat mapping, T10 response and provenance')

# Additional, independent physical acceptance. The hydrostatic and thermal
# reference assertions above are retained unchanged. This case drives a square
# duct with a 1 Pa pressure difference and transfers its upper-wall loads.
with subprocess.Popen([exe,'serve','--load',str(project),'--stdio'],stdin=subprocess.PIPE,stdout=subprocess.PIPE,text=True) as flow_host:
 def flow_rpc(method,**params):
  request={'jsonrpc':'2.0','id':len(audit)+1,'method':method,'params':{'api_version':2,**params}}
  flow_host.stdin.write(json.dumps(request)+'\n');flow_host.stdin.flush();response=json.loads(flow_host.stdout.readline());audit.append({'request':request,'response':response});assert 'error' not in response,response;return response['result']
 flow_session=flow_rpc('session.create',goal='Additional driven-duct acceptance: conserve pressure and viscous wall load through T10 transfer.',permissions=63,max_steps=5000,max_experiments=8,timeout=3600)['session']
 def flow_call(name,**arguments):return flow_rpc('tools.call',session=flow_session,name=name,arguments=arguments)
 flow_call('draft.create')
 flow_call('fluid.study.set',id='14',nx=32,ny=16,nz=16,dt=.001)
 flow_call('fluid.bc.set',id='15',pressure=101)
 flow_call('fluid.bc.set',id='16',pressure=100)
 flow_call('fluid.interface.set',id='21',reference_pressure=100)
 # Preserve all 2000 physical steps while exercising immutable continuation.
 # Bounded snapshots report progress during expensive sanitizer execution.
 duct=None
 started=time.monotonic()
 for _ in range(4):
  continuation={'initial_result':duct['id']} if duct else {}
  duct=flow_call('fluid.cfd.run',id='14',steps=500,**continuation)['data']
  print('DRIVEN DUCT progress',duct['steps'],'steps',round(time.monotonic()-started,2),'s',flush=True)
 assert duct['steps']==2000
 load=flow_call('fluid.interface.preview',id=duct['id'],interface='21')['data']['transfer']
 print('DRIVEN DUCT',json.dumps({'source':duct,'load':load}),flush=True)
 # Pressure varies linearly between end faces: mean excess .5 Pa on .1 m2.
 # Four identical walls share the .01 N axial pressure force equally.
 assert abs(load['force_N'][2]-.05)<1e-7,load
 assert abs(load['force_N'][0]/.0025-1)<.05,load
 assert load['force_mapping_error_N']<1e-10 and load['moment_mapping_error_N_m']<1e-10
 assert duct['pressure_residual']<1e-9 and duct['divergence_s_inv']<1e-8
 target=flow_call('fluid.interface.transfer',id=duct['id'],interface='21')['data']
 response=flow_call('structural.result.summary',id=target['result'])['data']
 assert response['equilibrium']<1e-8 and 0<response['maximum_displacement_m']<1e-6
 assert response['fluid_source']['grid_hash']==duct['grid_hash']
 flow_call('draft.discard')
 flow_host.stdin.close();assert flow_host.wait(timeout=10)==0
Path('build/fluid-transfer-agent.json').write_text(json.dumps(audit,indent=2)+'\n')
print('PASS additional driven-duct -> T10 pressure/shear acceptance')
