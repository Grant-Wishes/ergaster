"""Phase 24A: the lifecycle of an Engineering API session, through the public socket only.

A session reviews one candidate. Open until its draft is applied, rejected or abandoned, finished afterwards: APPLIED, REJECTED, CANCELLED and ended (budget, audit limit, provider failure)
are terminal and nothing changes them. docs/AGENT_SESSIONS.md has the table; tests/test_agent_sessions.c checks it pair by pair; this file checks the same rules over a real socket with two
clients on one project and an audit package written to disk before and after a storm of refused operations.

    python3 tests/test_agent_sessions.py build/release/labctl            # asserts the rules
    python3 tests/test_agent_sessions.py build/release/labctl --observe FILE   # records what each operation did (works on any build; used for the before / after audit table)
"""
import atexit
import json
import os
import shutil
import socket
import subprocess
import sys
import tempfile
import time
from pathlib import Path

exe = sys.argv[1] if len(sys.argv) > 1 and not sys.argv[1].startswith('--') else 'build/release/labctl'
observe_path = sys.argv[sys.argv.index('--observe') + 1] if '--observe' in sys.argv else None
root = Path(__file__).resolve().parents[1]
(root / 'tmp').mkdir(exist_ok=True)
observations = {}


class Client:
    """One connection of the host's event loop (the host serves eight)."""
    def __init__(self, path):
        self.sock = path if isinstance(path, socket.socket) else socket.socket(socket.AF_UNIX)
        self.sock.settimeout(60)
        if self.sock is not path:
            self.sock.connect(path)
        self.buffer = b''
        self.next_id = 1

    def rpc(self, method, **params):
        request = {'jsonrpc': '2.0', 'id': self.next_id, 'method': method, 'params': {'api_version': 2, **params}}
        self.next_id += 1
        self.sock.sendall(json.dumps(request).encode() + b'\n')
        while b'\n' not in self.buffer:
            part = self.sock.recv(1 << 16)
            assert part, 'host closed the connection'
            self.buffer += part
        line, self.buffer = self.buffer.split(b'\n', 1)
        return json.loads(line)

    def session(self, goal='lifecycle test', **budget):
        reply = self.rpc('session.create', goal=goal, permissions=63, **budget)
        return Session(self, reply['result']['session'])

    def attach(self, token):
        """A second connection holding the same bearer token."""
        return Session(self, token)

    def close(self):
        self.sock.close()


class Session:
    def __init__(self, client, token):
        self.client, self.token = client, token

    def raw(self, tool, expected_revision=None, **arguments):
        params = {'session': self.token, 'name': tool, 'arguments': arguments}
        if expected_revision is not None:
            params['expected_revision'] = str(expected_revision)
        return self.client.rpc('tools.call', **params)

    def call(self, tool, **arguments):
        reply = self.raw(tool, **arguments)
        assert 'error' not in reply, (tool, reply)
        return reply['result']

    def refused(self, tool, code, **arguments):
        """The call must fail with this data.code, and say it."""
        reply = self.raw(tool, **arguments)
        assert 'error' in reply, (tool, 'was accepted', reply)
        assert reply['error']['data']['code'] == code, (tool, code, reply['error'])
        return reply['error']

    def inspect(self):
        return self.call('session.inspect')['data']

    @property
    def status(self):
        return self.inspect()['status']

    def live_revision(self):
        return self.inspect()['live_revision']


def immutable(summary):
    """The outcome a client can read back: everything of session.inspect except the clocks and the live revision of the project."""
    return {k: v for k, v in summary.items() if k not in ('elapsed', 'live_revision', 'revision')}


def observe(label, session, tool, **arguments):
    """Run one lifecycle operation and record what it did (accepted or the error code) and the status around it."""
    before = session.status
    reply = session.raw(tool, **arguments)
    record = dict(tool=tool, status_before=before, accepted='error' not in reply, error=reply.get('error', {}).get('data', {}).get('code'), status_after=session.status)
    observations.setdefault(label, []).append(record)
    return record


def host_in(directory):
    if os.getenv("LAB_TEST_SOCKETPAIR"):
        from peer_transport import peers
        return peers(exe)
    path = str(Path(directory) / 'host.sock')
    if len(path) > 90:   # the path of a unix socket is limited (104 bytes on macOS): the lanes of `make verify` live deep in the tree
        short = tempfile.mkdtemp(prefix='hs-', dir='/tmp')   # not TMPDIR: the Makefile points it at the tree
        atexit.register(shutil.rmtree, short, True)
        path = str(Path(short) / 'host.sock')
    process = subprocess.Popen([exe, 'serve', '--socket', path], stdout=subprocess.DEVNULL, stderr=subprocess.PIPE, cwd=root)
    for _ in range(200):
        if os.path.exists(path):
            break
        assert process.poll() is None, process.stderr.read()
        time.sleep(0.02)
    else:
        raise AssertionError('host did not start')
    return process, path


def draft_with_part(session, name='plate'):
    session.call('draft.create')
    session.call('part.create', name=name)


def check(label, session, tool, status, code, **arguments):
    """One operation on a session: the error it must give (None: it must be accepted) and the status that must follow."""
    record = observe(label, session, tool, **arguments)
    if observe_path:
        return record
    if code is None:
        assert record['accepted'], (label, record)
    else:
        assert not record['accepted'] and record['error'] == code, (label, record)
    assert record['status_after'] == status, (label, record)
    return record


def hosted(section):
    """Every section gets its own host (a host admits eight sessions for its whole life) and two connections."""
    with tempfile.TemporaryDirectory(prefix='sessions-', dir=root / 'tmp') as work:
        host, path = host_in(work)
        try:
            one, two, audit = path if isinstance(path, tuple) else (path, path, path)
            a, b = Client(one), Client(two)
            section(a, b, work, audit)
            if isinstance(path, tuple):
                audit.close()
            a.close(); b.close()
        finally:
            host.terminate()
            host.wait(timeout=10)


def lifecycle(a, b, work, path):
    # --- the transitions the machine allows ----------------------------------------------------------------------------------------------
    s = a.session()
    assert s.status == 'READY'
    check('discard_without_draft', s, 'draft.discard', 'READY', 'CONFLICT')            # nothing to discard is not a rejection
    check('commit_without_draft', s, 'draft.commit', 'READY', 'CONFLICT')
    if observe_path:
        s = a.session()                                                                 # an older build may have moved this one; continue on a clean session
    s.call('draft.create')
    check('draft_create_twice', s, 'draft.create', 'READY', 'CONFLICT')
    s.call('part.create', name='plate')
    check('commit', s, 'draft.commit', 'APPLIED', None)
    s_applied = s

    s = a.session(); draft_with_part(s)
    check('discard', s, 'draft.discard', 'REJECTED', None)
    s_rejected = s

    s = a.session(); draft_with_part(s, 'never')
    check('cancel_open', s, 'session.cancel', 'CANCELLED', None)
    s_cancelled = s
    if not observe_path:
        assert s.inspect()['draft'] is True                                             # the draft is kept, frozen, for inspection
        assert 'never' in json.dumps(s.call('draft.diff')['data'])

    s = a.session()
    check('cancel_without_draft', s, 'session.cancel', 'CANCELLED', None)

    # --- the transitions it refuses: explicit error, same status ------------------------------------------------------------------------
    for label, finished, status in (('apply', s_applied, 'APPLIED'), ('reject', s_rejected, 'REJECTED')):
        check(f'cancel_after_{label}', finished, 'session.cancel', status, 'INVALID_SESSION_STATE')
        check(f'discard_after_{label}', finished, 'draft.discard', status, 'INVALID_SESSION_STATE')
        check(f'commit_after_{label}', finished, 'draft.commit', status, 'INVALID_SESSION_STATE')
        check(f'draft_create_after_{label}', finished, 'draft.create', status, 'INVALID_SESSION_STATE')
        check(f'edit_after_{label}', finished, 'part.create', status, 'INVALID_SESSION_STATE', name='late')
        check(f'transaction_after_{label}', finished, 'transaction.begin', status, 'INVALID_SESSION_STATE')
    check('commit_on_cancelled', s_cancelled, 'draft.commit', 'CANCELLED', 'CANCELLED')
    check('discard_on_cancelled', s_cancelled, 'draft.discard', 'CANCELLED', 'INVALID_SESSION_STATE')
    check('cancel_twice', s_cancelled, 'session.cancel', 'CANCELLED', 'INVALID_SESSION_STATE')
    check('draft_create_after_cancel', s_cancelled, 'draft.create', 'CANCELLED', 'CANCELLED')
    check('edit_after_cancel', s_cancelled, 'part.create', 'CANCELLED', 'CANCELLED', name='late')
    if not observe_path:
        assert s_cancelled.inspect()['draft'] is True and 'never' in json.dumps(s_cancelled.call('draft.diff')['data'])
        # reads, solves, save and project history are not lifecycle events: a finished session still serves them
        s_applied.call('project.inspect'); s_applied.call('session.audit'); s_rejected.call('entity.list')

    # --- the persisted outcome: an audit package on disk, before and after a storm of refused operations --------------------------------------
    if observe_path:
        return

    def export(name, session):
        target = Path(work) / name
        connected = isinstance(path, socket.socket)
        address = ['--connected-fd', str(path.fileno())] if connected else [path]
        subprocess.run([sys.executable, str(root / 'tools/agent_audit.py'), *address, session.token, str(target)],
                       pass_fds=(path.fileno(),) if connected else (), check=True, stdout=subprocess.DEVNULL, cwd=root)
        return json.loads((target / 'audit.json').read_text()), (target / 'README.txt').read_text()

    for name, finished in (('applied', s_applied), ('rejected', s_rejected), ('cancelled', s_cancelled)):
        first_package, first_readme = export(name + '-1', finished)
        mirror = b.attach(finished.token)
        for _ in range(3):
            for client_session in (finished, mirror):
                for tool, arguments in (('draft.create', {}), ('draft.commit', {}), ('draft.discard', {}), ('session.cancel', {}), ('part.create', {'name': 'late'}), ('transaction.begin', {}), ('transaction.rollback', {}), ('session.permissions', {'permissions': 1})):
                    reply = client_session.raw(tool, **arguments)
                    assert 'error' in reply, (name, tool, reply)
        second_package, second_readme = export(name + '-2', finished)
        assert immutable(first_package['session']) == immutable(second_package['session']), (name, first_package['session'], second_package['session'])
        assert first_package.get('diff') == second_package.get('diff')
        n = len(first_package['actions'])
        assert second_package['actions'][:n] == first_package['actions'], name                       # the recorded history is append-only
        assert all(action['failed'] or action['tool'] == 'draft.diff' for action in second_package['actions'][n:]), name   # what was added: the refused attempts, and the exporter's own reads of the frozen draft
        assert first_readme.splitlines()[:3] == second_readme.splitlines()[:3]                      # goal and status as written to README.txt
        assert first_package['session']['status'] == name.upper() and f'Status: {name.upper()}' in second_readme


def timer(a, b, work, path):
    """The budget timer never rewrites a finished session; an open one ends, and that is final."""
    timed = [a.session(timeout=2) for _ in range(4)]            # two-second budgets: the setup must fit in them even on a loaded host
    draft_with_part(timed[0]); timed[0].call('draft.commit')
    timed[1].call('draft.create'); timed[1].call('draft.discard')
    timed[2].call('session.cancel')
    timed[3].call('draft.create')
    time.sleep(2.6)
    outcome = [t.status for t in timed]
    observations['timer'] = [dict(tool='tick after the session timeout', status_after=outcome)]
    if not observe_path:
        assert outcome == ['APPLIED', 'REJECTED', 'CANCELLED', 'BUDGET_EXHAUSTED'], outcome
        timed[3].refused('session.cancel', 'INVALID_SESSION_STATE')
        timed[3].refused('draft.discard', 'INVALID_SESSION_STATE')
        assert timed[3].status == 'BUDGET_EXHAUSTED'


def boundaries(a, b, work, path):
    # --- undo and redo cross session boundaries without touching any session ---------------------------------------------------------------
    first = a.session(); draft_with_part(first, 'first'); first.call('draft.commit')
    rival = b.session(); rival.call('draft.create'); rival.call('part.create', name='rival')
    operator = a.session('history operator')                                         # undo and redo belong to the live project: another session performs them
    before = immutable(first.inspect())
    operator.call('project.undo', expected_revision=operator.live_revision())
    undone_status = first.status
    undone_summary = immutable(first.inspect())
    record = observe('stale_commit_after_undo', rival, 'draft.commit')
    operator.call('project.redo', expected_revision=operator.live_revision())
    record2 = observe('stale_commit_after_redo', rival, 'draft.commit')
    observations['undo_across_sessions'] = [dict(tool='project.undo / project.redo', status_before='APPLIED', accepted=True, error=None, status_after=first.status)]
    if not observe_path:
        assert undone_status == 'APPLIED' and undone_summary == before and immutable(first.inspect()) == before
        assert not record['accepted'] and record['error'] == 'PROJECT_REVISION_CONFLICT' and record['status_after'] == 'READY'
        assert not record2['accepted'] and record2['error'] == 'PROJECT_REVISION_CONFLICT'
        assert rival.inspect()['draft'] is True                                           # stale is not finished: it can still be rejected
        rival.call('draft.discard'); assert rival.status == 'REJECTED'

    # --- two clients, one project, two sessions: the first commit wins, the other is refused with its draft intact ---------------------------
    one, two = a.session(), b.session()
    one.call('draft.create'); two.call('draft.create')
    one.call('part.create', name='from-a'); two.call('part.create', name='from-b')
    one.call('draft.commit')
    record = observe('second_candidate_commit', two, 'draft.commit')
    if not observe_path:
        assert not record['accepted'] and record['error'] == 'PROJECT_REVISION_CONFLICT' and record['status_after'] == 'READY'
        two.call('draft.discard')
        names = [item['name'] for item in one.call('entity.list')['data']['items']]
        assert 'from-a' in names and 'from-b' not in names, names


def races(a, b, work, path):
    """Two clients holding one session token: whichever lands first decides, the other gets an explicit refusal and the outcome stands."""
    for first_op, second_op, status, error in (('session.cancel', 'draft.commit', 'CANCELLED', 'CANCELLED'), ('draft.commit', 'session.cancel', 'APPLIED', 'INVALID_SESSION_STATE'),
                                               ('draft.discard', 'session.cancel', 'REJECTED', 'INVALID_SESSION_STATE'), ('draft.commit', 'draft.discard', 'APPLIED', 'INVALID_SESSION_STATE')):
        x = a.session(); draft_with_part(x, 'shared'); y = b.attach(x.token)
        x.call(first_op)
        record = observe(f'race_{first_op}_then_{second_op}', y, second_op)
        if not observe_path:
            assert not record['accepted'] and record['error'] == error and record['status_after'] == status, record
            assert x.status == status
    x = a.session(); y = b.attach(x.token); x.call('draft.create')
    record = observe('race_draft_create_twice', y, 'draft.create')
    if not observe_path:
        assert not record['accepted'] and record['error'] == 'CONFLICT' and y.status == 'READY'


MATRIX_TOOLS = (('draft.create', {}), ('part.create', {'name': 'late'}), ('transaction.begin', {}), ('draft.commit', {}), ('draft.discard', {}), ('session.cancel', {}))
# (state, tool) -> (error the call must give or None when accepted, status after). INVALID_SESSION_STATE is the machine; CANCELLED / BUDGET_EXHAUSTED are the budget gate that already stood in front of it;
# CONFLICT is a precondition of the call itself (a draft to create, to edit, to commit).
MATRIX = {
    'READY with draft': dict(zip(('draft.create', 'part.create', 'transaction.begin', 'draft.commit', 'draft.discard', 'session.cancel'),
                                 (('CONFLICT', 'READY'), (None, 'READY'), (None, 'READY'), (None, 'APPLIED'), (None, 'REJECTED'), (None, 'CANCELLED')))),
    'READY no draft': dict(zip(('draft.create', 'part.create', 'transaction.begin', 'draft.commit', 'draft.discard', 'session.cancel'),
                               ((None, 'READY'), ('CONFLICT', 'READY'), ('CONFLICT', 'READY'), ('CONFLICT', 'READY'), ('CONFLICT', 'READY'), (None, 'CANCELLED')))),
    'APPLIED': {tool: ('INVALID_SESSION_STATE', 'APPLIED') for tool, _ in MATRIX_TOOLS},
    'REJECTED': {tool: ('INVALID_SESSION_STATE', 'REJECTED') for tool, _ in MATRIX_TOOLS},
    'CANCELLED': dict(zip(('draft.create', 'part.create', 'transaction.begin', 'draft.commit', 'draft.discard', 'session.cancel'),
                          (('CANCELLED', 'CANCELLED'), ('CANCELLED', 'CANCELLED'), ('CANCELLED', 'CANCELLED'), ('CANCELLED', 'CANCELLED'), ('INVALID_SESSION_STATE', 'CANCELLED'), ('INVALID_SESSION_STATE', 'CANCELLED')))),
    'ENDED (budget)': dict(zip(('draft.create', 'part.create', 'transaction.begin', 'draft.commit', 'draft.discard', 'session.cancel'),
                               (('BUDGET_EXHAUSTED', 'BUDGET_EXHAUSTED'), ('BUDGET_EXHAUSTED', 'BUDGET_EXHAUSTED'), ('BUDGET_EXHAUSTED', 'BUDGET_EXHAUSTED'),
                                ('BUDGET_EXHAUSTED', 'BUDGET_EXHAUSTED'), ('INVALID_SESSION_STATE', 'BUDGET_EXHAUSTED'), ('INVALID_SESSION_STATE', 'BUDGET_EXHAUSTED')))),
}


def matrix_state(state, a):
    """Every lifecycle tool on a fresh session in one state: what the call answers and what the status is afterwards (six sessions: one host)."""
    row = MATRIX[state]
    if True:
        # the budget timer is part of the state ENDED, so those sessions are created with a one-second budget and the host is given time to end them
        sessions = []
        for tool, arguments in MATRIX_TOOLS:
            s = a.session(timeout=2 if state.startswith('ENDED') else 600)
            if state == 'READY no draft':
                pass
            elif state == 'CANCELLED':
                draft_with_part(s); s.call('session.cancel')
            else:
                draft_with_part(s)
                if state == 'APPLIED':
                    s.call('draft.commit')
                elif state == 'REJECTED':
                    s.call('draft.discard')
            sessions.append((s, tool, arguments))
        if state.startswith('ENDED'):
            time.sleep(2.6)
        for s, tool, arguments in sessions:
            if state.startswith('ENDED') and not observe_path:
                assert s.status == 'BUDGET_EXHAUSTED', s.status
            record = observe(f'{state} / {tool}', s, tool, **arguments)
            if tool == 'transaction.begin' and record['accepted']:
                s.call('transaction.rollback')                                           # a connection that owns a transaction may not talk to another session
            if observe_path:
                continue
            error, status = row[tool]
            if error is None:
                assert record['accepted'], (state, tool, record)
            else:
                assert not record['accepted'] and record['error'] == error, (state, tool, record)
            assert record['status_after'] == status, (state, tool, record)


def single_writer():
    """The state of a session has one writer: src/agent/session_state.c. Nothing else in the source may assign `status`, `reason`, `state`, `notice` or `cancelled` of a session (the window only reads them)."""
    import re
    write = re.compile(r"(?:strcpy|strncpy|snprintf|memcpy|memset)\s*\(\s*(?:\w+->)*(?:s|session)->(?:status|reason)\b|\b(?:s|session)->(?:cancelled|state|notice)\s*(?:=[^=]|\+\+|--)")
    offenders = []
    for path in sorted((root / 'src').rglob('*.[ch]')):
        if path.name == 'session_state.c':
            continue
        for number, line in enumerate(path.read_text(errors='replace').splitlines(), 1):
            if write.search(line):
                offenders.append(f'{path.relative_to(root)}:{number}: {line.strip()[:120]}')
    assert not offenders, 'a session state is written outside src/agent/session_state.c:\n' + '\n'.join(offenders)
    assert (root / 'src/agent/session_state.c').exists()


single_writer()
for state in MATRIX:
    hosted(lambda a, b, work, path, state=state: matrix_state(state, a))
for section in (lifecycle, timer, boundaries, races):
    hosted(section)

if observe_path:
    Path(observe_path).write_text(json.dumps(observations, indent=1, sort_keys=True) + '\n')
    print(f'observed {sum(len(v) for v in observations.values())} operations -> {observe_path}')
else:
    print(f'PASS session lifecycle over the socket: {sum(len(v) for v in observations.values())} lifecycle operations on APPLIED / REJECTED / CANCELLED / ended sessions, refusals with INVALID_SESSION_STATE and the status unchanged; '
          'timer, undo/redo across sessions, two candidates from one base, two clients on one session, audit package on disk identical before and after')
