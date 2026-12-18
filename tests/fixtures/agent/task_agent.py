#!/usr/bin/env python3
"""A scripted external agent with no language model (UI-3 acceptance, scenario 4): through the public socket of the Engineering API it takes over the task that is waiting for an agent, tries two points of
its grid, has the core judge each one (it supplies solves, never verdicts), proposes the best admissible one, and leaves its own draft for the person to review. Usage: task_agent.py SOCKET [PACE_SECONDS] [--ask].
Its declared identity is what the window must show as "declared, not verified"."""
import json, os, socket, sys, time, traceback
path = sys.argv[1]
log = os.environ.get('LAB_TASK_AGENT_LOG')   # development: where a failure is written (the acceptance does not read the pipes of its child)
pace = float(sys.argv[2]) if len(sys.argv) > 2 else 0.0
def rpc(method, *, expect_denial=False, **params):
    with socket.socket(socket.AF_UNIX) as s:
        s.settimeout(60); s.connect(path)
        s.sendall(json.dumps({'jsonrpc': '2.0', 'id': 1, 'method': method, 'params': {'api_version': 2, **params}}).encode() + b'\n')
        out = b''
        while b'\n' not in out:
            part = s.recv(1 << 20)
            if not part: raise RuntimeError('disconnect')
            out += part
    response = json.loads(out)
    if expect_denial:
        if response.get('error', {}).get('data', {}).get('code') != 'PERMISSION_DENIED':
            raise AssertionError((params['name'], response))
        hint = response['error']['data'].get('hint', '')
        if 'task.proposal' not in hint or 'Do not retry' not in hint:
            raise AssertionError(hint)
        return
    if 'error' in response: raise AssertionError(response)
    return response['result']
def main():
    token = rpc('session.create', goal='Scripted bisection agent (no language model): take over a task, try two points, propose the better one', permissions=63)['session']
    def call(name, arguments=None): return rpc('tools.call', session=token, name=name, arguments=arguments or {})['data']
    def pause(): time.sleep(pace)
    tasks = call('task.list', {'limit': 32})['items']
    waiting = [t for t in tasks if t['state'] == 'DRAFT' and t['engine'] == 'external']
    if not waiting: raise AssertionError('no task is waiting for an agent')
    task = waiting[0]['id']
    claim = call('task.claim', {'id': task, 'client': 'scripted-bisection-agent', 'version': '1.0'})
    if '--ask' in sys.argv[3:] and ('task card' not in claim['how'] or 'task.propose' not in claim['how']):
        raise AssertionError(claim['how'])
    identity = claim['client']
    pause()
    definition = call('task.inspect', {'id': task})['definition']
    points = definition['variables'][0]['points']
    requirements = {r['id']: r for r in call('requirement.list', {'limit': 32})['items']}
    ladder = next(requirements[r['id']]['evidence'][0] for r in definition['requirements'] if requirements[r['id']].get('evidence'))
    call('draft.create'); pause()
    # the safe end of the grid first, then a point 92 % of the way along it: the core judges both
    for k in (points - 1, round(0.92 * (points - 1))):
        point = call('task.point', {'id': task, 'index': [k]})
        for override in point['overrides']: call('parameter.set', {'id': override['parameter'], 'expression': override['expression']})
        pause()
        call('verification.study.run', {'id': ladder, 'compute': 'cpu'})
        call('task.attempt.record', {'id': task, 'client': identity, 'index': [k]}); pause()
    attempts = call('task.attempts', {'id': task, 'limit': 16})['items']
    admissible = [a for a in attempts if a['admissible']]
    if admissible:
        best = min(admissible, key=lambda a: a['values'][0]['value'])
        submitted = call('task.propose', {'id': task, 'client': identity, 'attempt': best['index']})
    else:
        call('task.finish', {'id': task, 'client': identity, 'outcome': 'no_solution'})
    if '--ask' in sys.argv[3:]:
        for name in ('task.accept', 'task.reject'):
            rpc('tools.call', session=token, name=name, arguments={'id': task}, expect_denial=True)
        decision = call('task.proposal', {'id': task})
        if decision['state'] != 'PROPOSAL_READY' or not decision['proposal']['can_accept'] or decision['proposal']['variant'] is not None:
            raise AssertionError(decision)
        change = decision['proposal']['changes'][0]
        if change != submitted['proposal']['changes'][0] or change['current']['value'] == change['proposed']['value']:
            raise AssertionError(('proposal must compare with the baseline', change))
    print('PASS scripted agent: took over the task, tried 2 points, %s' % ('proposed attempt %d' % best['index'] if admissible else 'found none admissible'))

try:
    main()
except Exception:
    if log: open(log, 'a').write(traceback.format_exc())
    raise
