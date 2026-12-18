#!/usr/bin/env python3
"""Explicit audit export using only the documented local Engineering API."""
import argparse
import json
from pathlib import Path
import socket

parser=argparse.ArgumentParser()
parser.add_argument('--connected-fd',type=int)
parser.add_argument('socket',nargs='?');parser.add_argument('session');parser.add_argument('directory')
args=parser.parse_args()
if (args.socket is None) == (args.connected_fd is None):
    parser.error("provide a socket path or --connected-fd, exactly one")
def call(name,arguments):
    request={'jsonrpc':'2.0','id':1,'method':'tools.call','params':{'api_version':2,'session':args.session,'name':name,'arguments':arguments}}
    with (socket.socket(socket.AF_UNIX) if args.connected_fd is None else
          socket.fromfd(args.connected_fd, socket.AF_UNIX, socket.SOCK_STREAM)) as connection:
        connection.settimeout(10)
        if args.connected_fd is None: connection.connect(args.socket)
        connection.sendall(json.dumps(request).encode()+b'\n')
        data=b''
        while b'\n' not in data:
            part=connection.recv(65536)
            if not part or len(data)>262144: raise RuntimeError('invalid response')
            data+=part
    result=json.loads(data)
    if 'error' in result: raise RuntimeError(result['error']['message'])
    return result['result']['data']
summary=call('session.inspect',{});entries=[]
while True:
    page=call('session.audit',{'offset':len(entries),'limit':8});entries.extend(page['items'])
    if len(entries)>=page['total']:break
package={'engineering_api_version':2,'session':summary,'actions':entries}
if summary['draft']:
    changes=[]
    while True:
        diff=call('draft.diff',{'offset':len(changes),'limit':8});changes.extend(diff['changes'])
        if len(changes)>=diff['total']:break
    package['diff']={**diff,'changes':changes,'truncated':False}
out=Path(args.directory);out.mkdir(mode=0o700,parents=True,exist_ok=False)
with (out/'audit.json').open('x') as f:json.dump(package,f,indent=2);f.write('\n')
with (out/'README.txt').open('x') as f:
    f.write('Ergaster observable-action audit\nGoal: '+summary['goal']+'\nStatus: '+summary['status']+'\n')
    for i,entry in enumerate(entries):
        f.write(f"\n{i+1}. {entry['tool']} revision {entry['before']} -> {entry['after']} {'FAILED' if entry['failed'] else 'OK'}\n")
        f.write(json.dumps(entry['arguments'])+'\n'+json.dumps(entry['summary'])+'\n')
print(out)
