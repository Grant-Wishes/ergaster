"""Frozen API v2 request/error corpus and canonical schema digest."""
import hashlib,json,subprocess,sys
from pathlib import Path
exe=sys.argv[1] if len(sys.argv)>1 else 'build/release/labctl'
with subprocess.Popen([exe,'serve','--stdio'],stdin=subprocess.PIPE,stdout=subprocess.PIPE,text=True) as host:
    def ask(request):
        host.stdin.write(json.dumps(request)+'\n');host.stdin.flush();return json.loads(host.stdout.readline())
    cases=json.loads(Path('tests/fixtures/agent/api-v2-requests.json').read_text())
    for case in cases:
        response=ask(case['request']);expected=case['expect'];assert response['id']==case['request']['id']
        if 'error' in expected: assert response['error']['data']['code']==expected['error']
        if 'version' in expected:assert response['result']['engineering_api_version']==expected['version'] and response['result']['tools']>=expected['tools']
        if 'tool' in expected: assert response['result']['name']==expected['tool'] and response['result']['permissions']==expected['permission']
    tools=[]
    while True:
        result=ask({'jsonrpc':'2.0','id':1,'method':'tools.list','params':{'api_version':2,'offset':len(tools),'limit':8}})['result']
        tools+=result['items']
        if len(tools)>=result['total']:break
    digest=hashlib.sha256(json.dumps(tools,sort_keys=True,separators=(',',':')).encode()).hexdigest()
    verification=next(t for t in tools if t['name']=='verification.study.set')
    assert verification['input_schema']['properties']['kind']['description']=='0 mesh, 1 time, 2 tolerance, 3 coupling, 4 nonlinear load step (arc_length control: the arc length)'
    path=Path('tests/fixtures/agent/api-v2-schema.sha256')
    if '--freeze' in sys.argv:path.write_text(digest+'\n')
    assert digest==path.read_text().strip(), 'the API v2 schema differs from the frozen digest: if the change is intentional, review it and run  python3 tests/test_agent_schema.py '+exe+' --freeze  (commit the digest with the change)'
    host.stdin.close();assert host.wait(timeout=5)==0
print(f'API v2 schema: {len(cases)} fixed requests and {len(tools)} schema digest PASS')
