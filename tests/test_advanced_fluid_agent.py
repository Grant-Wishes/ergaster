"""API v2 advanced-fluid safety and bounded cooling comparison.
--full performs long converged SST candidate runs on the release reference.
Default exercises short runs, immutable continuation and rejection of unverified candidates.
"""
from pathlib import Path
import json, os, subprocess, sys
exe=sys.argv[1] if len(sys.argv)>1 else 'build/release/labctl'
full='--full' in sys.argv
project=f'build/advanced-fluid-agent-{os.getpid()}.lab'
script=Path(f'build/advanced-fluid-agent-{os.getpid()}.labscript')
script.write_text(Path('examples/cfd-sst-channel.labscript').read_text().replace('build/cfd-sst-channel.lab',project))
subprocess.run([exe,'--script',str(script)],check=True,stdout=subprocess.DEVNULL)
audit=[]
with subprocess.Popen([exe,'serve','--load',project,'--stdio'],stdin=subprocess.PIPE,stdout=subprocess.PIPE,text=True) as host:
 def rpc(method,**params):
  request={'jsonrpc':'2.0','id':len(audit)+1,'method':method,'params':{'api_version':2,**params}}
  host.stdin.write(json.dumps(request)+'\n');host.stdin.flush();response=json.loads(host.stdout.readline());audit.append({'request':request,'response':response});assert 'error' not in response,response;return response['result']
 token=rpc('session.create',goal='For a 5300 W isothermal component, use constant-property CFD conductance to keep equilibrium below 320 K with pump power below 34 W. Reject wall-invalid, out-of-regime or unconverged candidates.',permissions=63,max_calls=512,max_steps=1000000,max_experiments=8,timeout=3600)['session']
 def call(name,**arguments):return rpc('tools.call',session=token,name=name,arguments=arguments)
 call('draft.create')
 # Keep nu, thermal diffusivity and Pr fixed while making viscous/pumping
 # heating small relative to the transported heat (passive-scalar assumption).
 heat_scale=10000
 call('fluid.medium.set',id='1',specific_heat=heat_scale,conductivity=.01*heat_scale)
 if not full:call('fluid.study.set',id='2',ny=16)
 results=[]
 for acceleration in (.8,1):
  call('fluid.study.set',id='2',ax=acceleration)
  result=call('fluid.cfd.run',id='2',steps=20)['data'];assert not result['steady'] and not result['sst']['transport_converged']
  original=call('fluid.result.probe',id=result['id'],i=1,j=1)['data']
  if full:
   for _ in range(3):
    result=call('fluid.cfd.run',id='2',initial_result=result['id'],steps=100000)['data']
    print('candidate',acceleration,'time',result['time_s'],'steady',result['steady'],'SST',result['sst'],flush=True)
    if result['steady'] and result['sst']['transport_converged']:break
  else:
   result=call('fluid.cfd.run',id='2',initial_result=result['id'],steps=20)['data'];assert result['steps']==40
  # Continuations must not mutate the earlier immutable snapshot.
  first_id=str(int(result['id'])-(1 if not full else _+1))
  assert call('fluid.result.probe',id=first_id,i=1,j=1)['data']==original
  valid=result['steady'] and result['sst']['transport_converged'] and result['sst']['wall_valid'] and abs(result['energy_residual_J'])<1e-8 and result['warnings']==0
  if full:
   assert valid,result
   profile=[call('fluid.result.probe',id=result['id'],i=1,j=j)['data'] for j in range(96)]
   bulk=sum(p['u_m_s'] for p in profile)/96
   heat=2*.01*heat_scale*(320-profile[-1]['temperature_K'])/(2/96)
   power=acceleration*bulk*2
   # For constant properties/no buoyancy the scalar problem is linear.
   # Uniform isothermal solid + 300 K sink: Q=G*(Twall-300).
   # This is a CFD-derived lumped equilibrium estimate, not spatial CHT.
   component_temperature=300+(.53*heat_scale)/(heat/20)
   results.append({'acceleration':acceleration,'heat_W':heat,'pump_power_W':power,'component_equilibrium_K':component_temperature,'heat_input_W':.53*heat_scale,'thermal_model':'isothermal solid; constant-property CFD conductance','result':result})
  else:assert not valid
 if full:
  assert results[1]['heat_W']>results[0]['heat_W'] and results[1]['pump_power_W']>results[0]['pump_power_W'],results
  assert results[0]['component_equilibrium_K']>320 and results[1]['component_equilibrium_K']<320 and results[1]['pump_power_W']<34
  print('VALIDATED CANDIDATE COMPARISON',json.dumps(results),flush=True)
 call('draft.discard')
 host.stdin.close();assert host.wait(timeout=10)==0
Path('build/advanced-fluid-agent-full.json' if full else 'build/advanced-fluid-agent.json').write_text(json.dumps(audit,indent=2)+'\n')
print('PASS API v2 advanced-fluid continuation, convergence/wall evidence and '+('valid cooling design comparison' if full else 'unverified-candidate rejection'))
