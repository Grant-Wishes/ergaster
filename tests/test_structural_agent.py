"""Public API only: bounded CAD -> FEM -> compare -> publish/undo design loop."""
from pathlib import Path
import json,subprocess,sys
exe=sys.argv[1] if len(sys.argv)>1 else 'build/release/labctl'
subprocess.run([exe,'--script','examples/structural-bracket.labscript'],check=True,stdout=subprocess.DEVNULL)
audit=[]
with subprocess.Popen([exe,'serve','--load','build/structural-bracket.lab','--stdio'],stdin=subprocess.PIPE,stdout=subprocess.PIPE,text=True) as host:
    def rpc(method,**params):
        req={'jsonrpc':'2.0','id':len(audit)+1,'method':method,'params':{'api_version':2,**params}}
        host.stdin.write(json.dumps(req)+'\n');host.stdin.flush();reply=json.loads(host.stdout.readline());audit.append({'request':req,'response':reply});assert 'error' not in reply,reply;return reply['result']
    assert rpc('api.info')['document_version']==20
    assert rpc('tools.describe',name='structural.solve')['permissions']
    token=rpc('session.create',goal='Reduce bracket mass at least 10% while displacement remains below 6 um; verify mesh sensitivity',permissions=63,max_calls=128)['session']
    def call(name,expected=None,**arguments):
        params=dict(session=token,name=name,arguments=arguments)
        if expected is not None:params['expected_revision']=expected
        return rpc('tools.call',**params)
    call('project.inspect');call('structural.study.inspect',id='8');call('draft.create')
    candidates=[]
    for thickness in (15,14,13):
        call('parameter.set',id='2',expression=f'{thickness} mm')
        mesh=call('structural.mesh.inspect',id='8')['data'];assert not mesh['bad_elements']
        result=call('structural.solve',id='8')['data'];assert result['residual']<1e-7 and result['equilibrium']<1e-6
        assert result['mesher_version']==5
        candidates.append(result);call('structural.result.probe',id=result['id'],element=0)
    a,b=candidates[0],candidates[-1]
    assert b['mass_kg']<a['mass_kg']*.9 and b['maximum_displacement_m']<3e-6,(a,b)
    comparison=call('structural.result.compare',a=a['id'],b=b['id'])['data'];assert comparison['mass_change_kg']<0
    assert call('structural.result.summary',id=a['id'])['data']==a
    # Independent refinement: same geometry, different derived mesh. Never claim
    # a single coarse T4 result constitutes mesh convergence.
    call('structural.study.set',id='8',size=.0045)
    refined=call('structural.solve',id='8')['data'];assert refined['elements']>b['elements'] and refined['mass_kg']>0
    print('Candidate summaries',json.dumps(candidates));print('Refined',json.dumps(refined))
    assert refined['maximum_displacement_m']<6e-6
    assert 'parameter' in json.dumps(call('draft.diff')['data'])
    session=call('session.inspect')['data'];assert session['experiments']==4
    live=session['live_revision'];committed=call('draft.commit',expected=live)
    undo=call('project.undo',expected=committed['current_revision']);assert call('parameter.inspect',id='2')['data']['items'][0]['expression']=='15 mm'
    call('project.redo',expected=undo['current_revision']);assert call('parameter.inspect',id='2')['data']['items'][0]['expression']=='13 mm'
    stored=call('structural.result.store',id=a['id'])['data'];assert Path(stored['path'],'metadata.txt').exists()
    call('project.save');host.stdin.close();assert host.wait(timeout=10)==0
Path('build/structural-agent-audit.json').write_text(json.dumps(audit,indent=2)+'\n')
print('PASS public structural agent: inspect, 3 CAD candidates, remesh/solve/probe/compare, refinement, immutable A, commit/undo/redo/save')
