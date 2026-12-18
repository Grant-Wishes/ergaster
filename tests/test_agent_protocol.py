"""Public process boundary regression. No model or cloud credentials required."""
import json
import errno
import os
from pathlib import Path
import socket
import stat
import subprocess
import sys
import time

EXE = sys.argv[1] if len(sys.argv)>1 else 'build/release/labctl'
info=json.loads(subprocess.check_output([EXE,'system-info'],text=True))
current=int((Path('include/lab/core.h').read_text().split('#define LAB_DOCUMENT_VERSION ',1)[1]).split()[0])
assert info['document_write_version']==current and info['document_read_versions']==[current],info
ROOT=Path('.local/agent'); ROOT.mkdir(parents=True,exist_ok=True)
SOCKET=str(ROOT/'protocol-test.sock')
def request(method, **params):
    return {'jsonrpc':'2.0','id':1,'method':method,'params':{'api_version':2,**params}}
def exchange(obj, conn=None):
    own=conn is None
    if own:
        conn=socket.socket(socket.AF_UNIX); conn.connect(SOCKET)
    conn.settimeout(10); conn.sendall(json.dumps(obj).encode()+b'\n')
    buf=b''
    while b'\n' not in buf: buf+=conn.recv(262144)
    if own: conn.close()
    return json.loads(buf)
def call(token,name,arguments=None,**kwargs):
    return exchange(request('tools.call',session=token,name=name,arguments=arguments or {},**kwargs))
if Path(SOCKET).exists(): raise RuntimeError('test socket already exists')
server=subprocess.Popen([EXE,'serve','--socket',SOCKET])
try:
    for _ in range(100):
        if Path(SOCKET).exists(): break
        time.sleep(.02)
    assert stat.S_IMODE(os.stat(SOCKET).st_mode)==0o600
    assert exchange(request('api.info'))['result']['engineering_api_version']==2
    assert 'error' in exchange({'jsonrpc':'2.0','id':1,'method':'api.info','params':{'api_version':99}})
    all_tools=[]; offset=0
    while True:
        page=exchange(request('tools.list',offset=offset,limit=8))['result'];all_tools+=page['items'];offset=page['next_offset']
        if offset>=page['total']: break
    assert len({t['name'] for t in all_tools})==len(all_tools)
    assert all(t['input_schema']['type']=='object' for t in all_tools)
    token=exchange(request('session.create',goal='public protocol',permissions=63))['result']['session']
    assert 'result' in call(token,'draft.create')
    assert 'result' in call(token,'part.create',{'name':'public part'})
    # An old reader disconnect must not roll back another connection's transaction.
    reader=socket.socket(socket.AF_UNIX);reader.connect(SOCKET)
    assert 'result' in exchange(request('tools.call',session=token,name='project.inspect',arguments={}),reader)
    conn=socket.socket(socket.AF_UNIX);conn.connect(SOCKET)
    assert 'result' in exchange(request('tools.call',session=token,name='transaction.begin',arguments={}),conn)
    reader.close();time.sleep(.03)
    assert 'CONFLICT' in json.dumps(call(token,'transaction.commit'))
    assert 'result' in exchange(request('tools.call',session=token,name='entity.rename',arguments={'id':'1','name':'rollback me'}),conn)
    conn.close()
    # Disconnect rollback is serviced by the host event loop, not by this client
    # sleeping for a presumed scheduler latency. Bound the observable wait.
    deadline=time.monotonic()+5
    while True:
        restored=call(token,'entity.inspect',{'id':'1'})
        if 'public part' in json.dumps(restored):break
        assert time.monotonic()<deadline,restored
        time.sleep(.01)
    assert 'result' in call(token,'draft.commit')
    assert 'PROJECT_REVISION_CONFLICT' in json.dumps(call(token,'project.undo',expected_revision='9999'))
    # Broken frames, binary NUL, deep nesting and oversized messages must not kill host.
    for payload in [b'{\n',b'['*100+b']'*100+b'\n',b'\x00\n',b'x'*65536+b'\n']:
        with socket.socket(socket.AF_UNIX) as c:
            c.connect(SOCKET)
            try:
                c.sendall(payload)
            except OSError as error:
                # Darwin may report the server's intentional malformed-frame
                # disconnect before sendall finishes. Still verify host health.
                if error.errno not in (errno.EPIPE,errno.ECONNRESET,errno.ENOTCONN):
                    raise
    assert 'result' in exchange(request('api.info'))
    cli=subprocess.run([EXE,'api-info',SOCKET,'--json'],capture_output=True,text=True,check=True)
    assert json.loads(cli.stdout)['result']['engineering_api_version']==2
    print(f'Unix protocol: {len(all_tools)} tools; discovery, permissions, disconnect rollback, conflicts, framing, CLI PASS')
finally:
    server.terminate();server.wait(timeout=10)
assert not Path(SOCKET).exists()
with subprocess.Popen([EXE,'serve','--stdio'],stdin=subprocess.PIPE,stdout=subprocess.PIPE,text=True) as host:
    for _ in range(2): host.stdin.write(json.dumps(request('api.info'))+'\n')
    host.stdin.flush()
    for _ in range(2): assert json.loads(host.stdout.readline())['result']['engineering_api_version']==2
    host.stdin.close();assert host.wait(timeout=10)==0
print('Stdio pipelined framing PASS')

# Ownership survives an explicit owner save and rejects both reopen and blind save.
project=ROOT/'ownership.lab'
subprocess.run([EXE],input=f'save {project}\n',text=True,capture_output=True,check=True)
with subprocess.Popen([EXE,'serve','--load',str(project),'--stdio'],stdin=subprocess.PIPE,stdout=subprocess.PIPE,text=True) as owner:
    def ask(obj):
        owner.stdin.write(json.dumps(obj)+'\n');owner.stdin.flush();return json.loads(owner.stdout.readline())
    token=ask(request('session.create',goal='ownership',permissions=63))['result']['session']
    assert 'result' in ask(request('tools.call',session=token,name='project.save',arguments={}))
    denied=subprocess.run([EXE,'--load',str(project.resolve())],input='',text=True,capture_output=True)
    assert denied.returncode and 'PROJECT_BUSY' in denied.stderr
    denied=subprocess.run([EXE],input=f'save {project}\n',text=True,capture_output=True)
    assert denied.returncode and 'CONFLICT' in denied.stdout
    owner.stdin.close();assert owner.wait(timeout=5)==0
subprocess.run([EXE,'--load',str(project)],input='',text=True,capture_output=True,check=True)
print('Single writer: canonical aliases, owner save retains lock, competing load/save rejected, close releases PASS')

# Socket recovery must preserve live listeners, regular files and symlinks.
recovery=str(ROOT/'recovery-test.sock')
def start_recovery():
    return subprocess.Popen([EXE,'serve','--socket',recovery],stdout=subprocess.PIPE,stderr=subprocess.PIPE)
def wait_recovery(process):
    for _ in range(100):
        assert process.poll() is None,process.communicate()
        try:
            with socket.socket(socket.AF_UNIX) as connection:
                connection.connect(recovery)
            return
        except OSError:time.sleep(.02)
    raise AssertionError('recovery socket did not start')
assert not os.path.lexists(recovery)
first=start_recovery()
try:
    wait_recovery(first)
    refused=start_recovery();assert refused.wait(timeout=5)!=0
    wait_recovery(first)
    first.kill();first.wait(timeout=5)
    assert stat.S_ISSOCK(os.lstat(recovery).st_mode)
    second=start_recovery()
    try:wait_recovery(second)
    finally:second.terminate();second.wait(timeout=5)
finally:
    if first.poll() is None:first.terminate();first.wait(timeout=5)
Path(recovery).unlink(missing_ok=True)
Path(recovery).write_text('preserve me')
refused=start_recovery();assert refused.wait(timeout=5)!=0
assert Path(recovery).read_text()=='preserve me'
Path(recovery).unlink()
target=ROOT/'recovery-target';target.write_text('preserve target')
os.symlink(target.resolve(),recovery)
refused=start_recovery();assert refused.wait(timeout=5)!=0
assert Path(recovery).is_symlink() and target.read_text()=='preserve target'
Path(recovery).unlink();target.unlink()
print('Socket lifecycle: active listener preserved, SIGKILL orphan recovered, files/symlinks preserved PASS')
