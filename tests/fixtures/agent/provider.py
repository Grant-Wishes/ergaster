#!/usr/bin/env python3
"""Deterministic process fixture, never a production AI provider."""
import json
import sys
import time
turn=0
controller=None
for raw in sys.stdin:
    msg=json.loads(raw)
    if turn==0:
        goal=msg['goal']
        if goal=='timeout': time.sleep(10)
        if goal=='error': print(json.dumps({'type':'provider_error','code':'SYNTHETIC'}),flush=True);continue
    if goal=='malformed': print('{bad',flush=True);turn+=1;continue
    if goal=='forbidden':
        result={'type':'tool_calls','calls':[{'id':str(turn),'name':'draft.commit','arguments':{}}]} if turn==0 else {'type':'final','text':'Review was required.'}
    elif goal=='rover':
        if turn==1: controller=msg['results'][0]['result']['result']['data']['items'][0]['id']
        sequence=[
            [('controller.list',{}),('model_cards.list',{})],
            [('experiment.create',{'stride':5})],
            [('experiment.run',{'id':'1','steps':100})],
            [('controller.set',{'id':controller or '0','source':'pwm_set(1, 0.2); pwm_set(3, 0.2);'})],
            [('experiment.create',{'stride':5})],
            [('experiment.run',{'id':'2','steps':100})],
            [('experiment.compare',{'a':'1','b':'2','channel':1}),('draft.diff',{})]]
        result={'type':'tool_calls','calls':[{'id':str(turn)+'_'+str(i),'name':name,'arguments':args} for i,(name,args) in enumerate(sequence[turn])]} if turn<len(sequence) else {'type':'final','text':'Two short rover experiments were compared. Controller change is ready for review; this fixture makes no optimization claim.'}
    else:
        sequence=[[('project.inspect',{})],[('part.create',{'name':'Candidate'})],[('draft.diff',{})]]
        result={'type':'tool_calls','calls':[{'id':str(turn),'name':name,'arguments':args} for name,args in sequence[turn]]} if turn<len(sequence) else {'type':'final','text':'Candidate created for review.'}
    print(json.dumps(result),flush=True);turn+=1
