#!/usr/bin/env python3
"""Exercise the live app exclusively through labctl/Engineering API v2.
Leaves a reviewable draft and two immutable experiment results for visual QA.
No provider model, credentials, model internals or GUI test hook is used.
"""
from pathlib import Path
import json, subprocess, sys, time
root=Path(__file__).resolve().parents[1];sock=sys.argv[1];exe=root/'build/release/labctl';transcript=[]
def rpc(method,**params):
    req={'jsonrpc':'2.0','id':1,'method':method,'params':{'api_version':2,**params}}
    r=subprocess.run([str(exe),'request',sock,json.dumps(req)],cwd=root,capture_output=True,text=True,check=True)
    data=json.loads(r.stdout);assert 'error' not in data,data;transcript.append({'request':req,'response':data});return data['result']
rpc('tools.list');token=rpc('session.create',goal='Compare a 280 mm arm with the 300 mm baseline',provider='Codex external',permissions=63,max_calls=512,max_steps=10000,timeout=3600)['session']
def call(name,**args):return rpc('tools.call',session=token,name=name,arguments=args)
def run():
    rid=call('experiment.create',stride=5)['result_id'];call('experiment.run',id=rid,steps=1000)
    for _ in range(250):
        status=call('experiment.status',id=rid)['data']
        if status['complete']:break
        time.sleep(.1)
    else:raise RuntimeError('Experiment did not complete')
    assert status['status']=='OK',status
    call('experiment.store',id=rid);return rid
call('project.inspect');call('draft.create');baseline=run();call('parameter.set',id='10',expression='280 mm');call('transaction.validate');candidate=run();channels=[]
while True:
    page=call('experiment.channels',id=candidate,offset=len(channels),limit=64)['data'];channels+=page['items']
    if len(channels)==page['total']:break
current=next(c['channel'] for c in channels if c['source']=='30' and c['kind']==111)
comparison=call('experiment.compare',a=baseline,b=candidate,channel=current)['data'];call('draft.diff')
output=root/'.local/visual-review/agent-public-interface.json';output.write_text(json.dumps({'session':token,'comparison':comparison,'transcript':transcript},indent=2)+'\n')
print(json.dumps({'session':token,'baseline':baseline,'candidate':candidate,'motor_current':comparison,'review':'Draft deliberately remains unapplied for screenshot review'},indent=2))
