"""Current portable fixture + public API stateful corpus + binary result wire check.
Run on Linux now and Darwin later. Expected scalars use tolerances, not host FP
bit identity. --record deliberately regenerates the reviewed scalar baseline.
"""
from pathlib import Path
import json,math,shutil,struct,subprocess,sys,time
exe=sys.argv[1] if len(sys.argv)>1 and not sys.argv[1].startswith('--') else 'build/release/labctl'
fixture=Path('tests/fixtures/portable');work=Path('build/portable-golden.lab')
if work.exists():shutil.rmtree(work)
shutil.copytree(fixture/'arm.lab',work)
with subprocess.Popen([exe,'serve','--load',str(work),'--stdio'],stdin=subprocess.PIPE,stdout=subprocess.PIPE,text=True,encoding='utf-8') as host:
    def rpc(method,**params):
        host.stdin.write(json.dumps({'jsonrpc':'2.0','id':1,'method':method,'params':{'api_version':2,**params}})+'\n');host.stdin.flush()
        response=json.loads(host.stdout.readline());assert 'error' not in response,response
        return response['result']
    assert rpc('api.info')['engineering_api_version']==2
    token=rpc('session.create',goal='Cross-platform golden arm',permissions=63,max_tool_calls=512)['session']
    def call(tool,**args):return rpc('tools.call',session=token,name=tool,arguments=args)
    info=call('entity.inspect',id='9');assert info['data']['items'][0]['name']=='Bras μ — 工程'
    call('project.save');saved=(work/'manifest').read_bytes()
    expected_manifest=(fixture/'arm.lab/manifest').read_bytes()
    assert saved==expected_manifest
    call('project.save');assert (work/'manifest').read_bytes()==saved
    call('draft.create');call('entity.rename',id='9',name='Bras μ — candidate');call('transaction.validate')
    run=call('experiment.create',stride=10)['result_id'];call('experiment.run',id=run,steps=200)
    for _ in range(500):
        status=call('experiment.status',id=run)['data']
        if status['complete']:break
        time.sleep(.005)
    else:raise AssertionError('golden run timeout')
    assert status['status']=='OK' and status['warnings']==0,status
    channels=[]
    while True:
        page=call('experiment.channels',id=run,offset=len(channels),limit=64)['data'];channels+=page['items']
        if len(channels)==page['total']:break
    # Stable engineering source/kind identities, never transient array positions.
    wanted=[('17',30),('17',31),('30',111),('30',115),('25',110)]
    values={}
    for source,kind in wanted:
        matches=[c for c in channels if c['source']==source and c['kind']==kind]
        assert len(matches)==1,(source,kind,channels)
        c=matches[0];metrics=call('experiment.measure',id=run,channel=c['channel'])['data']
        values[f'{source}:{kind}']={'name':c['name'],'unit':c['unit'],'statistics':metrics}
    baseline=fixture/'expected.json'
    if '--record' in sys.argv:baseline.write_text(json.dumps({'steps':200,'stride':10,'relative_tolerance':0.002,'absolute_tolerance':1e-5,'channels':values},indent=2)+'\n')
    expected=json.loads(baseline.read_text())
    for key,value in values.items():
        target=expected['channels'][key];assert value['name']==target['name'] and value['unit']==target['unit']
        for field,number in value['statistics'].items():
            if isinstance(number,(float,int)):
                assert math.isfinite(number) and math.isclose(number,target['statistics'][field],rel_tol=expected['relative_tolerance'],abs_tol=expected['absolute_tolerance']),(key,field,number,target)
    call('experiment.store',id=run)
    call('draft.commit');assert call('entity.inspect',id='9')['data']['items'][0]['name']=='Bras μ — candidate'
    host.stdin.close();assert host.wait(timeout=10)==0
# Verify independent Python LE decoding, no C packing/endian assumptions.
series=list((work/'runs').glob('*/series.bin'));assert len(series)==1,series
raw=series[0].read_bytes();assert raw[:8]==b'LABTS001'
nc,ns=struct.unpack_from('<QQ',raw,8);assert nc==len(channels) and ns==21 and len(raw)==24+nc*ns*8
samples=struct.unpack_from('<'+'d'*(nc*ns),raw,24);assert all(math.isfinite(v) for v in samples)
for row in range(ns):assert math.isclose(samples[row*nc],row*.005,rel_tol=1e-12,abs_tol=1e-12)
print(f'Portable golden/API corpus PASS: Unicode and byte-stable current save, draft/edit/experiment/commit, {nc} channels, {ns} LE binary64 samples; scalar tolerance 0.2% + 1e-5; native Mac NOT implied')
