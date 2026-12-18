"""Public stdio Engineering API: bounded cooling design iteration, no private hooks."""
from pathlib import Path
import json,subprocess,sys,time
exe=sys.argv[1] if len(sys.argv)>1 else 'build/release/labctl'
subprocess.run([exe,'--script','examples/thermal-motor.labscript'],check=True,stdout=subprocess.DEVNULL)
audit=[]
with subprocess.Popen([exe,'serve','--load','build/thermal-motor.lab','--stdio'],stdin=subprocess.PIPE,stdout=subprocess.PIPE,text=True) as host:
    def rpc(method,error=None,**params):
        request={'jsonrpc':'2.0','id':len(audit)+1,'method':method,'params':{'api_version':2,**params}}
        host.stdin.write(json.dumps(request)+'\n');host.stdin.flush();r=json.loads(host.stdout.readline());audit.append({'request':request,'response':r})
        if error:
            assert r['error']['data']['code']==error,r
            return r['error']
        assert 'error' not in r,r
        return r['result']
    assert rpc('api.info')['document_version']==20
    registry=rpc('tools.list');print('Registry response keys',registry.keys())
    token=rpc('session.create',goal='Keep winding below 300 K over 4 seconds while tracking the 0.3 rad arm target',permissions=63,max_calls=512)['session']
    def call(name,expected=None,**args):
        params=dict(session=token,name=name,arguments=args)
        if expected is not None:params['expected_revision']=expected
        return rpc('tools.call',**params)
    for args in ({'offset':1e300},{'limit':0},{'offset':-1}):
        rpc('tools.call',session=token,name='thermal.inspect',arguments=args,error='INVALID_ARGUMENT')
    initial=call('thermal.inspect')['data'];assert initial['total']==3 and initial['items'][1]['derived']
    call('draft.create');call('thermal.connection.inspect',id='50')
    def run():
        rid=call('experiment.create',stride=40)['result_id'];call('experiment.run',id=rid,steps=8000)
        for _ in range(200):
            state=call('experiment.status',id=rid)['data']
            if state['complete']:break
            time.sleep(.5)
        else:raise AssertionError('experiment timeout')
        assert state['status']=='OK',state
        channels=[]
        while True:
            page=call('experiment.channels',id=rid,offset=len(channels),limit=64)['data'];channels+=page['items']
            if len(channels)==page['total']:break
        def find(source,kind):return next(c['channel'] for c in channels if c['source']==str(source) and c['kind']==kind)
        metrics={label:call('experiment.measure',id=rid,channel=find(source,kind))['data'] for label,source,kind in [('temperature',48,210),('angle',17,30),('current',30,111),('energy_balance',0,204)]}
        return rid,metrics,find(48,210)
    first,a,ch=run()
    assert not call('candidate.evaluate',id=first,channel=ch,objective='minimize',peak_limit=300)['data']['feasible']
    call('thermal.connection.set',id='50',conductance=1)
    second,b,ch2=run();assert ch==ch2
    assert call('candidate.evaluate',id=second,channel=ch,objective='minimize',peak_limit=300)['data']['feasible']
    print('A',json.dumps(a));print('B',json.dumps(b))
    assert b['temperature']['max']<a['temperature']['max']-.05,(a,b)
    assert abs(b['angle']['final']-.3)<.05,b
    old=call('experiment.measure',id=first,channel=ch)['data'];assert old==a['temperature']
    comparison=call('experiment.compare',a=first,b=second,channel=ch)['data'];print('Comparison',comparison)
    diff=call('draft.diff')['data'];assert 'thermal.connection' in json.dumps(diff),diff
    before=call('session.inspect')['data']['live_revision'];committed=call('draft.commit',expected=before)
    assert call('thermal.connection.inspect',id='50')['data']['items'][0]['conductance']==1
    revision=committed['current_revision'];undone=call('project.undo',expected=revision)
    assert call('thermal.connection.inspect',id='50')['data']['items'][0]['conductance']==.2
    call('project.redo',expected=undone['current_revision'])
    assert call('thermal.connection.inspect',id='50')['data']['items'][0]['conductance']==1
    call('project.save');host.stdin.close();assert host.wait(timeout=10)==0
Path('build/thermal-agent-audit.json').write_text(json.dumps(audit,indent=2)+'\n')
print('PASS public thermal agent: inspect/draft/experiment/edit/rerun/compare/commit/undo/redo/save; immutable A')
