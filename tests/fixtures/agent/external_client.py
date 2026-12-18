#!/usr/bin/env python3
"""Separate-process native acceptance client: public socket only."""
import json,socket,sys,time
path=sys.argv[1]
def check(condition, message):
    # Discovery and experiment creation must run even under python -O.
    if not condition:
        raise AssertionError(message)

def rpc(method,*,expect_denial=False,**params):
    with socket.socket(socket.AF_UNIX) as s:
        s.settimeout(10);s.connect(path);s.sendall(json.dumps({'jsonrpc':'2.0','id':1,'method':method,'params':{'api_version':2,**params}}).encode()+b'\n')
        out=b''
        while b'\n' not in out:
            part=s.recv(65536)
            if not part:raise RuntimeError('disconnect')
            out+=part
    response=json.loads(out)
    if expect_denial:
        if response.get('error',{}).get('data',{}).get('code') != 'PERMISSION_DENIED':
            raise AssertionError(f"{params['name']} must be refused in Ask mode: {response}")
        hint=response['error']['data'].get('hint','')
        check('Do not retry' in hint and ('draft.diff' if params['name']=='draft.commit' else 'Save') in hint,hint)
        return
    check('error' not in response,response)
    return response['result']
check(rpc('api.info')['engineering_api_version']==2,'expected API v2')
check(rpc('tools.describe',name='part.create')['name']=='part.create','missing part.create')
token=rpc('session.create',goal='Native external-client engineering acceptance',permissions=63)['session']
def call(name,arguments=None):return rpc('tools.call',session=token,name=name,arguments=arguments or {})
call('project.inspect');call('draft.create')
entity=call('part.create',{'name':'External API Part'})['result_id']
call('entity.transform',{'id':entity,'position':[.1,.2,.3]})
for number in ('1','2'):
    check(call('experiment.create',{'stride':5})['result_id']==number,'unexpected experiment ID')
    call('experiment.run',{'id':number,'steps':20})
    for _ in range(100):
        if call('experiment.status',{'id':number})['data']['complete']:break
        time.sleep(.02)
    else:raise AssertionError('experiment did not finish')
call('experiment.compare',{'a':'1','b':'2','channel':1})
# Negative checks for this acceptance fixture only. In normal use, leave the
# finished draft with the reviewer and never request commit or save in Ask.
for tool in ('draft.commit','project.save'):
    rpc('tools.call',session=token,name=tool,arguments={},expect_denial=True)
session=call('session.inspect')['data']
check(session['status']=='READY' and session['draft'],session)
draft=call('draft.inspect')['data']
check(draft['draft'] and draft['base_revision']==draft['live_revision'],draft)
diff=call('draft.diff')['data']
check(any(change['operation']=='SET_TRANSFORM' and change['id']==entity and
           change['new'][:3]==[.1,.2,.3] for change in diff['changes']),diff)
check(call('entity.inspect',{'id':entity})['data']['items'][0]['name']=='External API Part','draft lost the part')
print('PASS separate external client: two experiments compared, commit and save denied, draft ready for review')
