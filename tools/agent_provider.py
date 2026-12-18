#!/usr/bin/env python3
"""Optional standard-library transport adapter; no Engineering Model access.
One persistent process per session. Secrets are read only from named environment
variables and never appear in protocol replies, argv, log files or exceptions.
"""
import json
import os
import sys
import urllib.error
import urllib.parse
import urllib.request

LIMIT = 262144
class ContractError(Exception): pass

def strict_json(text):
    def pairs(items):
        result = {}
        for key, value in items:
            if key in result: raise ContractError('DUPLICATE_KEY')
            result[key] = value
        return result
    def constant(value): raise ContractError('NONFINITE_JSON')
    return json.loads(text, object_pairs_hook=pairs, parse_constant=constant)

class NoRedirect(urllib.request.HTTPRedirectHandler):
    def redirect_request(self, *args, **kwargs): raise ContractError('REDIRECT_REJECTED')

class Provider:
    def __init__(self, config):
        self.config = config
        self.mode = config['provider']
        if self.mode not in ('openai', 'anthropic'): raise ContractError('UNSUPPORTED_PROVIDER')
        self.model = config.get('model')
        if not self.model: raise ContractError('MODEL_NOT_CONFIGURED')
        self.endpoint = config.get('endpoint') or ('https://api.openai.com/v1/responses' if self.mode=='openai' else 'https://api.anthropic.com/v1/messages')
        url = urllib.parse.urlsplit(self.endpoint)
        if url.username or url.password or url.fragment or (url.scheme!='https' and not(url.scheme=='http' and url.hostname in ('127.0.0.1','localhost','::1'))):
            raise ContractError('ENDPOINT_REJECTED')
        key_name = config.get('key_environment') or ('OPENAI_API_KEY' if self.mode=='openai' else 'ANTHROPIC_API_KEY')
        self.key = os.environ.get(key_name, '')
        if not self.key: raise ContractError('CREDENTIALS_NOT_CONFIGURED')
        self.names = {t['name'].replace('.', '__'):t['name'] for t in config['tools']}
        if len(self.names)!=len(config['tools']): raise ContractError('TOOL_NAME_COLLISION')
        self.tools=[]
        for tool in config['tools']:
            name=tool['name'].replace('.', '__')
            if self.mode=='openai':
                self.tools.append({'type':'function','name':name,'description':tool['description'],'parameters':tool['input_schema'],'strict':False})
            else:
                self.tools.append({'name':name,'description':tool['description'],'input_schema':tool['input_schema']})
        self.instructions=config['instructions']
        self.messages=[{'role':'user','content':config['goal']+'\nProject summary: '+json.dumps(config['summary'])}]
        self.pending={}
        self.timeout=min(120,max(.05,float(config.get('timeout',30))))

    def request(self, turn):
        results=turn.get('results',[])
        if self.pending:
            if {r['id'] for r in results}!=set(self.pending): raise ContractError('TOOL_RESULT_MISMATCH')
            if self.mode=='openai':
                self.messages.extend({'type':'function_call_output','call_id':r['id'],'output':json.dumps(r['result'],allow_nan=False)} for r in results)
            else:
                self.messages.append({'role':'user','content':[{'type':'tool_result','tool_use_id':r['id'],'content':json.dumps(r['result'],allow_nan=False),'is_error':'error' in r['result']} for r in results]})
            self.pending={}
        elif results: raise ContractError('UNEXPECTED_TOOL_RESULT')
        if turn.get('correction'): self.messages.append({'role':'user','content':turn['correction']})
        if self.mode=='openai':
            body={'model':self.model,'instructions':self.instructions,'input':self.messages,'tools':self.tools,'store':False,'max_output_tokens':2048}
            headers={'Authorization':'Bearer '+self.key}
        else:
            body={'model':self.model,'system':self.instructions,'messages':self.messages,'tools':self.tools,'max_tokens':2048}
            headers={'x-api-key':self.key,'anthropic-version':'2023-06-01'}
        raw=json.dumps(body,allow_nan=False).encode()
        if len(raw)>LIMIT: raise ContractError('CONTEXT_LIMIT')
        headers['Content-Type']='application/json'
        request=urllib.request.Request(self.endpoint,raw,headers)
        try:
            with urllib.request.build_opener(NoRedirect).open(request,timeout=self.timeout) as response:
                data=response.read(LIMIT+1)
            if len(data)>LIMIT: raise ContractError('RESPONSE_LIMIT')
            return self.normalize(strict_json(data))
        except urllib.error.HTTPError as error:
            # Never return a body/header which may echo a credential.
            raise ContractError('HTTP_'+str(error.code)) from None
        except (TimeoutError, OSError): raise ContractError('TRANSPORT_FAILURE') from None

    def normalize(self, response):
        if not isinstance(response,dict) or 'error' in response: raise ContractError('PROVIDER_ERROR')
        calls=[]; texts=[]
        if self.mode=='openai':
            if response.get('status') not in ('completed',None): raise ContractError('INCOMPLETE_RESPONSE')
            blocks=response.get('output')
            if not isinstance(blocks,list): raise ContractError('MALFORMED_RESPONSE')
            for block in blocks:
                if block.get('type')=='function_call':
                    calls.append(self.call(block.get('call_id'),block.get('name'),strict_json(block.get('arguments',''))))
                elif block.get('type')=='message':
                    for item in block.get('content',[]):
                        if item.get('type')=='output_text': texts.append(item['text'])
                elif block.get('type')!='reasoning': raise ContractError('UNSUPPORTED_OUTPUT')
            # Preserve all reasoning/output items exactly for Responses continuation.
            self.messages.extend(blocks)
        else:
            blocks=response.get('content')
            if not isinstance(blocks,list) or response.get('stop_reason') not in ('end_turn','tool_use'): raise ContractError('INCOMPLETE_RESPONSE')
            for block in blocks:
                if block.get('type')=='tool_use': calls.append(self.call(block.get('id'),block.get('name'),block.get('input')))
                elif block.get('type')=='text': texts.append(block['text'])
                elif block.get('type') not in ('thinking','redacted_thinking'): raise ContractError('UNSUPPORTED_OUTPUT')
            self.messages.append({'role':'assistant','content':blocks})
        if calls:
            if len(calls)>8 or len({c['id'] for c in calls})!=len(calls): raise ContractError('TOOL_CALL_LIMIT_OR_DUPLICATE')
            self.pending={c['id']:c['name'] for c in calls}
            return {'type':'tool_calls','calls':calls}
        if not texts: raise ContractError('EMPTY_RESPONSE')
        text='\n'.join(texts)
        if len(text.encode())>=2048: raise ContractError('FINAL_TEXT_LIMIT')
        return {'type':'final','text':text.replace(self.key,'[REDACTED]')}

    def call(self, ident, name, arguments):
        if not isinstance(ident,str) or not ident or len(ident)>96 or name not in self.names or not isinstance(arguments,dict): raise ContractError('MALFORMED_TOOL_CALL')
        encoded=json.dumps(arguments,allow_nan=False)
        if self.key in encoded: raise ContractError('SECRET_IN_TOOL_ARGUMENTS')
        return {'id':ident,'name':self.names[name],'arguments':arguments}

def main():
    provider=None
    while True:
        raw=sys.stdin.buffer.readline(LIMIT+1)
        if not raw: return
        try:
            if len(raw)>LIMIT or not raw.endswith(b'\n'): raise ContractError('REQUEST_LIMIT')
            turn=strict_json(raw)
            if turn.get('version')!=1: raise ContractError('PROTOCOL_VERSION')
            if provider is None: provider=Provider(turn)
            result=provider.request(turn)
        except ContractError as error: result={'type':'provider_error','code':str(error)}
        except Exception: result={'type':'provider_error','code':'MALFORMED_RESPONSE'}
        print(json.dumps(result,allow_nan=False),flush=True)
if __name__=='__main__': main()
