"""Small stdio latency baseline, no model/network service."""
import json,subprocess,sys,time,statistics
exe=sys.argv[1] if len(sys.argv)>1 else 'build/release/labctl'
with subprocess.Popen([exe,'serve','--stdio'],stdin=subprocess.PIPE,stdout=subprocess.PIPE,text=True,bufsize=1) as process:
    def ask(method,**params):
        process.stdin.write(json.dumps({'jsonrpc':'2.0','id':1,'method':method,'params':{'api_version':2,**params}})+'\n');process.stdin.flush()
        result=json.loads(process.stdout.readline());assert 'error' not in result;return result['result']
    token=ask('session.create',goal='protocol benchmark',permissions=1)['session']
    durations=[]
    for _ in range(100):
        begin=time.perf_counter();ask('tools.call',session=token,name='project.inspect',arguments={});durations.append(time.perf_counter()-begin)
    process.stdin.close();assert process.wait(timeout=5)==0
print(f'Stdio public API: 100 sequential calls {sum(durations):.6f} s; median {statistics.median(durations)*1e6:.3f} us; maximum {max(durations)*1e6:.3f} us (Python JSON + pipes + C dispatch, blank-project summary)')
