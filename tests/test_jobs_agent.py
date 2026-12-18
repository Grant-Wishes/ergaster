"""Public protocol, Phase 24B-E: solves that do not block the host. solve.start / solve.status / solve.cancel through the Engineering API v2: progress, cooperative cancellation, the reservation
of the experiment budget, publication into the session, staleness decided at read time, the relation to the session state machine of Phase 24A, variants, refinement studies, deadlines."""
import json
import subprocess
import sys
import time
from pathlib import Path

exe = sys.argv[1] if len(sys.argv) > 1 else 'build/release/labctl'
subprocess.run([exe, '--script', 'examples/structural-bracket.labscript'], check=True, stdout=subprocess.DEVNULL)
audit = []
host = subprocess.Popen([exe, 'serve', '--load', 'build/structural-bracket.lab', '--stdio'], stdin=subprocess.PIPE, stdout=subprocess.PIPE, text=True)


def raw(method, **params):
    request = {'jsonrpc': '2.0', 'id': len(audit) + 1, 'method': method, 'params': {'api_version': 2, **params}}
    host.stdin.write(json.dumps(request) + '\n'); host.stdin.flush()
    response = json.loads(host.stdout.readline()); audit.append((request, response)); return response


def rpc(method, **params):
    response = raw(method, **params); assert 'error' not in response, response; return response['result']


def session(goal, **budgets):
    return rpc('session.create', goal=goal, permissions=63, max_calls=400, max_experiments=budgets.pop('experiments', 8), max_steps=budgets.pop('steps', 100000), timeout=1200)['session']


def caller(token):
    def call(tool, **arguments):
        return rpc('tools.call', session=token, name=tool, arguments=arguments)

    def refused(tool, code, **arguments):
        response = raw('tools.call', session=token, name=tool, arguments=arguments)
        assert 'error' in response and response['error']['data']['code'] == code, response
        return response['error']
    return call, refused


def wait(call, job, states=('SUCCEEDED', 'FAILED', 'CANCELLED'), seconds=300):
    deadline = time.monotonic() + seconds
    last = -1.0
    while True:
        status = call('solve.status', job=job)['data']
        assert status['progress']['fraction'] >= last - 1e-12 and status['progress']['fraction'] <= 1.0, status
        last = status['progress']['fraction']
        if status['state'] in states:
            return status
        assert time.monotonic() < deadline, status
        time.sleep(0.02)


# ---- discovery
for name, permission in (('solve.start', 8), ('solve.status', 1), ('solve.cancel', 0)):
    d = rpc('tools.describe', name=name)
    assert d['permissions'] == permission and not d['mutating'], (name, d)

token = session('Async solves of the bracket')
call, refused = caller(token)
study = call('structural.study.list')['data']['items'][0]['id']

# ---- one job: start returns at once, the state and the stage move, the result joins the session, equal to a synchronous solve
started = call('solve.start', kind='structural', id=study)['data']
assert started['state'] in ('RUNNING', 'QUEUED') and started['reserved_experiments'] == 1 and started['kind'] == 'structural'
done = wait(call, started['job'])
assert done['state'] == 'SUCCEEDED' and done['progress']['fraction'] == 1.0 and done['result']['kind'] == 'structural' and not done['stale'] and done['polls'] >= 0
asynchronous = call('structural.result.summary', id=done['result']['id'])['data']
synchronous = call('structural.solve', id=study)['data']
for key in ('mass_kg', 'maximum_displacement_m', 'maximum_von_mises_Pa', 'strain_energy_J', 'dofs', 'nodes', 'elements', 'mesh_hash'):
    assert asynchronous[key] == synchronous[key], (key, asynchronous[key], synchronous[key])
assert call('solve.status')['data']['jobs'][0]['job'] == started['job'] and call('solve.status')['data']['running'] == 0
assert call('session.inspect')['data']['status'] == 'READY'                                          # starting a solve is not a lifecycle event
refused('solve.status', 'NOT_FOUND', job='999')
refused('solve.start', 'INVALID_ARGUMENT', kind='nonsense', id=study)
refused('solve.start', 'NOT_FOUND', kind='structural', id='424242')

# ---- the experiment budget: running jobs reserve, ends give back; a failure or a cancellation consumes nothing
small = session('Budget of two experiments', experiments=2)
call, refused = caller(small)
call('draft.create')
call('structural.study.set', id=study, size=0.004)
first = call('solve.start', kind='structural', id=study)['data']['job']
second = call('solve.start', kind='structural', id=study)['data']['job']
refused('solve.start', 'CONFLICT', kind='structural', id=study)    # a third would exceed max_experiments = 2 while the two run
assert call('solve.status')['data']['pending_experiments'] == 2
call('solve.cancel', job=first); call('solve.cancel', job=second)
a, b = wait(call, first), wait(call, second)
assert a['state'] in ('CANCELLED', 'SUCCEEDED') and b['state'] in ('CANCELLED', 'SUCCEEDED')
cancelled = [s for s in (a, b) if s['state'] == 'CANCELLED']
for s in cancelled:
    assert s['error']['code'] == 'CANCELLED' and 'result' not in s and s['cancel_requested']
assert call('solve.status')['data']['pending_experiments'] == 0                                       # the reservations are back
survivors = len(call('structural.result.list')['data']['items'])
assert survivors == sum(1 for s in (a, b) if s['state'] == 'SUCCEEDED')                                # a cancelled job published nothing
third = call('solve.start', kind='structural', id=study)['data']['job']                                  # a slot is free again
call('solve.cancel', job=third); wait(call, third)

# ---- the project is the user's while a solve runs; staleness is read now, the result keeps its own frozen definition
big = session('Edits during a solve')
call, refused = caller(big)
call('draft.create')
call('structural.study.set', id=study, size=0.0035)
job = call('solve.start', kind='structural', id=study)['data']['job']
call('parameter.set', id='2', expression='12 mm')                                                       # the draft changes under the running job
status = call('solve.status', job=job)['data']
assert status['stale'] is True
ended = wait(call, job)
assert ended['state'] == 'SUCCEEDED' and ended['stale'] is True and ended['result']['id']
frozen = call('structural.result.summary', id=ended['result']['id'])['data']
call('parameter.set', id='2', expression='15 mm')
assert call('solve.status', job=job)['data']['stale'] is False                                         # back to the definition it was computed on: the result is valid again
sync15 = call('structural.solve', id=study)['data']
assert frozen['maximum_displacement_m'] == sync15['maximum_displacement_m'] and frozen['mass_kg'] == sync15['mass_kg']

# ---- a variant is solved on its own definition; the requirement machinery finds the result by hash
variant = call('variant.set', version=1, count=1, parameter=['2'], expression=['12 mm'], name='12 mm arm')['result_id']
vjob = call('solve.start', kind='structural', id=study, variant=variant)['data']
assert vjob['variant'] == variant
vdone = wait(call, vjob['job'])
assert vdone['state'] == 'SUCCEEDED' and vdone['variant'] == variant and vdone['stale'] is False and vdone['definition_hash'] != done['definition_hash']
vsummary = call('structural.result.summary', id=vdone['result']['id'])['data']
assert abs(vsummary['mass_kg'] / sync15['mass_kg'] - 12 / 15) < 1e-9                                  # 12 mm instead of 15 mm: 0.8 of the mass

# ---- a refinement study reports its levels
call('structural.study.set', id=study, size=0.02, preconditioner=1)
verification = call('verification.study.set', version=1, target=study, source='0', domain=0, kind=0, levels=3, metric=0, initial=.02, ratio=2, duration=1, absolute_tolerance=1e-12, relative_tolerance=.025,
                    name='Bracket displacement')['result_id']
levels_seen = set()
vstart = call('solve.start', kind='verification', id=verification)['data']
assert vstart['reserved_experiments'] == 3
while True:
    s = call('solve.status', job=vstart['job'])['data']
    if s['progress']['levels']:
        levels_seen.add((s['progress']['level'], s['progress']['levels']))
    if s['state'] in ('SUCCEEDED', 'FAILED', 'CANCELLED'):
        break
    time.sleep(0.02)
assert s['state'] == 'SUCCEEDED' and s['result']['kind'] == 'verification' and all(total == 3 for _, total in levels_seen), (s, levels_seen)
evidence = call('verification.result.inspect', id=s['result']['id'])['data']
assert len(evidence['levels']) == 3 and evidence['definition_hash'] == s['definition_hash']

# ---- a deadline is a failure with its reason, not a cancellation
call('structural.study.set', id=study, size=0.0016)
slow = call('solve.start', kind='structural', id=study, timeout_s=1)['data']['job']
slow_status = wait(call, slow)
assert slow_status['state'] == 'FAILED' and slow_status['deadline_exceeded'] and 'deadline' in slow_status['error']['message'], slow_status

# ---- the session state machine of Phase 24A: a finished session keeps its results and can still solve; a cancelled one drops its jobs and still answers solve.status
call('structural.study.set', id=study, size=0.02)
call('draft.commit')
assert call('session.inspect')['data']['status'] == 'APPLIED'
after = call('solve.start', kind='structural', id=study)['data']['job']
fin = wait(call, after)
assert fin['state'] == 'SUCCEEDED' and call('session.inspect')['data']['status'] == 'APPLIED'           # an applied session is final, a solve does not change its outcome

doomed = session('Cancelled with a job in flight')
call, refused = caller(doomed)
job = call('solve.start', kind='structural', id=study)['data']['job']
call('session.cancel')
assert call('session.inspect')['data']['status'] == 'CANCELLED'
refused('structural.result.list', 'CANCELLED')                                                          # everything but the control calls is refused now
final = wait(call, job)                                                                                  # ... and solve.status is a control call: the client can still learn what happened
assert final['state'] in ('CANCELLED', 'SUCCEEDED') and final['cancel_requested'] and 'result' not in final
refused('solve.start', 'CANCELLED', kind='structural', id=study)

host.stdin.close()
assert host.wait(timeout=30) == 0
Path('build/jobs-agent-audit.json').write_text(json.dumps(audit, indent=2) + '\n')
print('PASS asynchronous solves through the Engineering API v2: progress, atomic publication, equal to the synchronous result, reservation of the budget, cancellation, staleness read at the moment of asking, variants, refinement levels, deadline, session states')
