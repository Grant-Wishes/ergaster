"""Synthetic HTTP contracts. No real API endpoint, model or credential is used."""
import http.server
import importlib.util
import json
import os
from pathlib import Path
import subprocess
import sys
import threading
import time
sys.dont_write_bytecode=True
spec=importlib.util.spec_from_file_location('provider',Path('tools/agent_provider.py'))
p=importlib.util.module_from_spec(spec);spec.loader.exec_module(p)
seen=[];reply={};status=200;delay=0
class Handler(http.server.BaseHTTPRequestHandler):
    def log_message(self,*args): pass
    def do_POST(self):
        global seen
        seen.append((self.path,dict(self.headers),json.loads(self.rfile.read(int(self.headers['Content-Length'])))))
        time.sleep(delay)
        self.send_response(status);self.end_headers()
        try: self.wfile.write(reply if isinstance(reply,bytes) else json.dumps(reply).encode())
        except BrokenPipeError: pass
server=http.server.ThreadingHTTPServer(('127.0.0.1',0),Handler)
thread=threading.Thread(target=server.serve_forever,daemon=True);thread.start()
endpoint=f'http://127.0.0.1:{server.server_port}/api'
os.environ['LAB_TEST_SECRET']='synthetic-secret-only'
tool={'name':'project.inspect','description':'Inspect','input_schema':{'type':'object','properties':{},'additionalProperties':False}}
try:
    for mode in ('openai','anthropic'):
        config={'version':1,'provider':mode,'model':'contract-model','endpoint':endpoint,'key_environment':'LAB_TEST_SECRET','timeout':1,'instructions':'Inspect first','goal':'test','summary':{},'tools':[tool]}
        adapter=p.Provider(config)
        if mode=='openai':
            reply={'status':'completed','output':[{'type':'reasoning','id':'r','summary':[]},{'type':'function_call','call_id':'call_1','name':'project__inspect','arguments':'{}'},{'type':'function_call','call_id':'call_2','name':'project__inspect','arguments':'{}'}]}
        else:
            reply={'stop_reason':'tool_use','content':[{'type':'tool_use','id':'call_1','name':'project__inspect','input':{}},{'type':'tool_use','id':'call_2','name':'project__inspect','input':{}}]}
        result=adapter.request(config);assert len(result['calls'])==2
        path,headers,body=seen[-1]
        assert body['model']=='contract-model' and body['tools'][0]['name']=='project__inspect'
        if mode=='openai':
            assert body['tools'][0]['parameters']==tool['input_schema'] and body['store'] is False
            assert headers['Authorization']=='Bearer synthetic-secret-only'
            reply={'status':'completed','output':[{'type':'message','content':[{'type':'output_text','text':'Measured result'}]}]}
        else:
            assert body['tools'][0]['input_schema']==tool['input_schema'] and body['system']=='Inspect first'
            assert headers['Anthropic-Version']=='2023-06-01'
            reply={'stop_reason':'end_turn','content':[{'type':'text','text':'Measured result'}]}
        assert adapter.request({'results':[{'id':x,'result':{'revision':'1'}} for x in ('call_1','call_2')]})=={'type':'final','text':'Measured result'}
        continuation=seen[-1][2]
        if mode=='openai':
            assert continuation['input'][1]['type']=='reasoning'
            assert continuation['input'][-1]['type']=='function_call_output'
        else: assert continuation['messages'][-1]['content'][0]['type']=='tool_result'
        for fixture in ({},b'{broken',{'error':{'message':'synthetic-secret-only'}}):
            reply=fixture
            try: p.Provider(config).request(config);raise AssertionError('malformed accepted')
            except (p.ContractError,json.JSONDecodeError): pass
        status=401;reply={'secret':'synthetic-secret-only'}
        try: p.Provider(config).request(config);raise AssertionError('HTTP accepted')
        except p.ContractError as error: assert str(error)=='HTTP_401'
        status=200;delay=.1;short={**config,'timeout':.05}
        try: p.Provider(short).request(short);raise AssertionError('timeout accepted')
        except p.ContractError as error: assert str(error)=='TRANSPORT_FAILURE'
        delay=0
        # Actual helper process, including sanitized failure with no credentials.
        empty_env={**os.environ,'LAB_TEST_SECRET':''}
        proc=subprocess.run([sys.executable,'tools/agent_provider.py'],input=json.dumps(config)+'\n',text=True,capture_output=True,env=empty_env,check=True)
        assert json.loads(proc.stdout)['code']=='CREDENTIALS_NOT_CONFIGURED'
        assert not proc.stderr
        # Cancellation terminates the optional transport process without host mutation.
        delay=.5
        proc=subprocess.Popen([sys.executable,'tools/agent_provider.py'],stdin=subprocess.PIPE,stdout=subprocess.PIPE,text=True)
        proc.stdin.write(json.dumps(config)+'\n');proc.stdin.flush();time.sleep(.05);proc.terminate();proc.wait(timeout=2);proc.stdin.close();proc.stdout.close();delay=0
        print(mode.upper()+': request schemas, multi-tool normalization/continuation, text, malformed, HTTP error, timeout, cancellation and missing credentials CONTRACT PASS; LIVE NOT TESTED')
    try:p.strict_json('{"x":1,"x":2}');raise AssertionError()
    except p.ContractError:pass
    try:p.strict_json('{"x":NaN}');raise AssertionError()
    except p.ContractError:pass
finally:
    server.shutdown();server.server_close();thread.join()
